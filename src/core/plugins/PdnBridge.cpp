#include "core/plugins/PdnBridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QDateTime>
#include <QJsonDocument>
#include <QPolygonF>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QStandardPaths>

#include <algorithm>
#include <cstring>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

// macOS (y algunos BSD) no tienen SOCK_CLOEXEC ni MSG_NOSIGNAL: el par de sockets se crea sin la
// marca y se le pone FD_CLOEXEC con fcntl(), y SIGPIPE se evita con SO_NOSIGPIPE.
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#endif

namespace {

// KAINT_PDN_SYSTEM=dotnet, mono (u opend2d) o wine elige uno al empezar (pruebas); si no, -1: el de
// fábrica, que se decide al pedirlo (.NET si está; si no, OpenD2D).
int initialRuntime()
{
    const QString env = qEnvironmentVariable("KAINT_PDN_SYSTEM").toLower();
    if (env == QLatin1String("wine"))
        return int(PdnBridge::Runtime::Wine);
    if (env == QLatin1String("mono") || env == QLatin1String("opend2d"))
        return int(PdnBridge::Runtime::OpenD2D);
    if (env == QLatin1String("dotnet") || env == QLatin1String(".net"))
        return int(PdnBridge::Runtime::DotNet);
    return -1;
}

std::atomic_int g_runtime{initialRuntime()};

#ifndef Q_OS_WIN
int makeSocketPair(int fds[2])
{
    int rc = -1;
#ifdef SOCK_CLOEXEC
    rc = socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds);
#endif
    if (rc != 0) {
        rc = socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
        if (rc != 0)
            return rc;
        for (int i = 0; i < 2; ++i)
            fcntl(fds[i], F_SETFD, fcntl(fds[i], F_GETFD) | FD_CLOEXEC);
    }
#ifdef SO_NOSIGPIPE
    const int one = 1;
    setsockopt(fds[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    return 0;
}

// Nombre de una biblioteca de OpenD2D en este sistema (libd2d1.so, libd2d1.dylib...).
QString openD2DLibrary(const char* name)
{
#ifdef Q_OS_MACOS
    return QStringLiteral("lib%1.dylib").arg(QLatin1String(name));
#else
    return QStringLiteral("lib%1.so").arg(QLatin1String(name));
#endif
}

// mono busca las bibliotecas nativas por el nombre del DllImport ("d2d1.dll"): un archivo de
// configuración (MONO_CONFIG) con el de mono y, además, a qué biblioteca de OpenD2D lleva cada
// nombre de Windows. Sin el de mono (las de libgdiplus...) no se toca: entonces OpenD2D se
// encuentra solo por LD_LIBRARY_PATH (mono también prueba "libd2d1.so" para "d2d1.dll").
QString monoConfigFor(const QString& openD2D)
{
    const QString mono = PdnBridge::monoPath();
    const QString prefix = mono.isEmpty() ? QString() : QFileInfo(QFileInfo(mono).canonicalFilePath()).absolutePath() + QStringLiteral("/..");
    const QStringList candidates{
        qEnvironmentVariable("MONO_CONFIG"),
        QStringLiteral("/etc/mono/config"),
        prefix + QStringLiteral("/etc/mono/config"),
        QStringLiteral("/usr/local/etc/mono/config"),
        QStringLiteral("/opt/homebrew/etc/mono/config"),
        QStringLiteral("/Library/Frameworks/Mono.framework/Versions/Current/etc/mono/config"),
    };
    QByteArray base;
    for (const QString& c : candidates) {
        QFile f(c);
        if (!c.isEmpty() && f.open(QIODevice::ReadOnly)) {
            base = f.readAll();
            if (base.contains("</configuration>"))
                break;
            base.clear();
        }
    }
    if (base.isEmpty())
        return {};
    QByteArray maps = "\n\t<!-- Kaint: OpenD2D en lugar de Direct2D, DirectWrite y WIC de Windows -->\n";
    for (const char* lib : {"d2d1", "dwrite", "windowscodecs"}) {
        const QString target = QDir(openD2D).absoluteFilePath(openD2DLibrary(lib));
        if (!QFileInfo::exists(target))
            continue;
        for (const QString& name : {QString::fromLatin1(lib), QString::fromLatin1(lib) + QStringLiteral(".dll")})
            maps += QStringLiteral("\t<dllmap dll=\"%1\" target=\"%2\" />\n").arg(name, target.toHtmlEscaped()).toUtf8();
    }
    base.replace("</configuration>", maps + "</configuration>");
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir))
        return {};
    const QString path = dir + QStringLiteral("/opend2d-mono.config");
    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && current.readAll() == base)
        return path;
    current.close();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(base) != base.size() || !out.commit())
        return {};
    return path;
}

// El entorno del proceso auxiliar: el de Kaint con algunas variables cambiadas.
class SpawnEnvironment {
public:
    SpawnEnvironment()
    {
        for (char** e = environ; e && *e; ++e)
            m_vars.append(QByteArray(*e));
    }
    QByteArray value(const QByteArray& name) const
    {
        for (const QByteArray& v : m_vars)
            if (v.startsWith(name + '='))
                return v.mid(name.size() + 1);
        return {};
    }
    void set(const QByteArray& name, const QByteArray& value)
    {
        m_vars.removeIf([&](const QByteArray& v) { return v.startsWith(name + '='); });
        m_vars.append(name + '=' + value);
    }
    // Una carpeta delante de una lista separada por ':'.
    void prepend(const QByteArray& name, const QByteArray& dir)
    {
        const QByteArray old = value(name);
        set(name, old.isEmpty() ? dir : dir + ':' + old);
    }
    char** data()
    {
        m_pointers.clear();
        for (QByteArray& v : m_vars)
            m_pointers.push_back(v.data());
        m_pointers.push_back(nullptr);
        return m_pointers.data();
    }

private:
    QList<QByteArray> m_vars;
    std::vector<char*> m_pointers;
};
#endif

// Tiempo que se espera a que un complemento atienda la cancelación antes de terminar el
// proceso auxiliar.
constexpr int kCancelGraceMs = 3000;
constexpr int kInspectTimeoutMs = 60000;

qint64 toArgb(const QColor& c)
{
    return qint64(c.rgba());
}

// Paleta para IPalettesService (vacía: el proceso usa la de Paint.NET).
QJsonArray paletteJson(const EffectContext& ctx)
{
    QJsonArray list;
    for (const QColor& c : ctx.palette)
        list.append(toArgb(c));
    return list;
}

#ifdef Q_OS_WIN
QString windowsError(DWORD code = GetLastError())
{
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    const QString message = text ? QString::fromWCharArray(text).trimmed() : QString::number(code);
    LocalFree(text);
    return message;
}
#endif

} // namespace

PdnBridge& PdnBridge::instance()
{
    return forRuntime(runtime());
}

PdnBridge& PdnBridge::forRuntime(Runtime runtime)
{
    static PdnBridge openD2D(Runtime::OpenD2D);
    static PdnBridge dotnet(Runtime::DotNet);
#ifdef Q_OS_WIN
    // En Windows no hay Wine: el proceso de .NET Framework hace de respaldo.
    return runtime == Runtime::DotNet ? dotnet : openD2D;
#else
    static PdnBridge wine(Runtime::Wine);
    return runtime == Runtime::Wine ? wine : runtime == Runtime::DotNet ? dotnet : openD2D;
#endif
}

namespace {
std::atomic_bool g_wineFallback{true};
std::mutex g_wineEffectsMutex;
} // namespace

void PdnBridge::setWineFallback(bool on)
{
    g_wineFallback = on;
}

bool PdnBridge::wineFallback()
{
#ifdef Q_OS_WIN
    return false;
#else
    return g_wineFallback && runtime() != Runtime::Wine && !winePath().isEmpty() && !hostPath().isEmpty();
#endif
}

QList<PdnBridge::Runtime> PdnBridge::chain()
{
    QList<Runtime> list{runtime()};
    if (runtime() == Runtime::DotNet && availableFor(Runtime::OpenD2D))
        list << Runtime::OpenD2D;
    if (wineFallback())
        list << Runtime::Wine;
    return list;
}

QString PdnBridge::cacheTag()
{
    QStringList names;
    for (Runtime r : chain())
        names << runtimeName(r);
    return names.join(QLatin1Char('+'));
}

QString PdnBridge::hostStamp()
{
    QStringList parts;
    for (const QString& path : {hostPath(), dotnetHostPath()}) {
        const QFileInfo f(path);
        parts << (path.isEmpty() ? QString() : QStringLiteral("%1:%2").arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch()));
    }
    return parts.join(QLatin1Char('|'));
}

QString PdnBridge::runtimeKey(Runtime runtime)
{
    switch (runtime) {
    case Runtime::DotNet: return QStringLiteral("dotnet");
    case Runtime::Wine: return QStringLiteral("wine");
    default: return QStringLiteral("mono");
    }
}

PdnBridge::Runtime PdnBridge::runtimeFromKey(const QString& key, Runtime fallback)
{
    if (key == QLatin1String("dotnet"))
        return Runtime::DotNet;
    if (key == QLatin1String("wine") || key == QLatin1String("Wine"))
        return Runtime::Wine;
    if (key == QLatin1String("mono") || key == QLatin1String("OpenD2D"))
        return Runtime::OpenD2D;
    return fallback;
}

int PdnBridge::rememberedRuntime(const QString& effectId)
{
    std::lock_guard lock(g_wineEffectsMutex);
    QSettings settings;
    const QString key = settings.value(QStringLiteral("plugins/effectRuntimes")).toMap().value(effectId).toString();
    if (!key.isEmpty())
        return int(runtimeFromKey(key, Runtime::DotNet));
    if (settings.value(QStringLiteral("plugins/wineEffects")).toStringList().contains(effectId))
        return int(Runtime::Wine);
    return -1;
}

void PdnBridge::rememberEffectRuntime(const QString& effectId, Runtime runtime)
{
    if (runtime == Runtime::Wine) {
        rememberWineEffect(effectId);
        return;
    }
    std::lock_guard lock(g_wineEffectsMutex);
    QSettings settings;
    QVariantMap map = settings.value(QStringLiteral("plugins/effectRuntimes")).toMap();
    if (map.value(effectId).toString() == runtimeKey(runtime))
        return;
    map.insert(effectId, runtimeKey(runtime));
    settings.setValue(QStringLiteral("plugins/effectRuntimes"), map);
}

bool PdnBridge::effectNeedsWine(const QString& effectId)
{
    return rememberedRuntime(effectId) == int(Runtime::Wine);
}

void PdnBridge::rememberWineEffect(const QString& effectId)
{
    std::lock_guard lock(g_wineEffectsMutex);
    QSettings settings;
    QStringList list = settings.value(QStringLiteral("plugins/wineEffects")).toStringList();
    if (!list.contains(effectId)) {
        list << effectId;
        settings.setValue(QStringLiteral("plugins/wineEffects"), list);
    }
}

void PdnBridge::shutdownAll()
{
    forRuntime(Runtime::DotNet).shutdown();
    forRuntime(Runtime::OpenD2D).shutdown();
#ifndef Q_OS_WIN
    forRuntime(Runtime::Wine).shutdown();
#endif
}

void PdnBridge::abortAll()
{
    forRuntime(Runtime::DotNet).abort();
    forRuntime(Runtime::OpenD2D).abort();
#ifndef Q_OS_WIN
    forRuntime(Runtime::Wine).abort();
#endif
}

PdnBridge::~PdnBridge()
{
    stop();
}

namespace {

std::mutex& effectsFolderMutex()
{
    static std::mutex m;
    return m;
}

QStringList& effectsFolderList()
{
    static QStringList list;
    return list;
}

#ifndef Q_OS_WIN
// Como en Paint.NET, algunos complementos buscan los demás efectos en la carpeta Effects junto al
// programa (Random Effect de pyrochild elige uno al azar entre ellos): el proceso auxiliar se
// ejecuta desde una copia en la caché del usuario (mono no sigue un enlace simbólico al decir dónde
// está el programa) con enlaces a sus bibliotecas, y él llena allí Effects con los complementos
// activados. Si no se puede, el de siempre.
QString launchHostPath(const QString& real)
{
    if (real.isEmpty())
        return real;
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cache.isEmpty())
        return real;
    const QString dir = cache + QStringLiteral("/pdnhost");
    if (!QDir().mkpath(dir + QStringLiteral("/Effects")))
        return real;
    const QDir source = QFileInfo(real).absoluteDir();
    for (const QFileInfo& f : source.entryInfoList(QDir::Files)) {
        const QString dest = dir + QLatin1Char('/') + f.fileName();
        const QFileInfo d(dest);
        if (f.fileName().endsWith(QLatin1String(".exe")) || f.fileName().endsWith(QLatin1String(".config"))) {
            // El programa (y su configuración), copiados si cambiaron; con un archivo temporal
            // que se renombra, por si hay otro Kaint abierto.
            QFile in(f.absoluteFilePath());
            if (!in.open(QIODevice::ReadOnly))
                return real;
            const QByteArray data = in.readAll();
            QFile current(dest);
            if (!d.isSymLink() && current.open(QIODevice::ReadOnly) && current.readAll() == data)
                continue;
            current.close();
            QSaveFile out(dest);
            if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit())
                return real;
            QFile::setPermissions(dest, f.permissions());
        } else if (d.symLinkTarget() != f.absoluteFilePath()) {
            QFile::remove(dest);
            if (!QFile::link(f.absoluteFilePath(), dest))
                return real;
        }
    }
    return dir + QStringLiteral("/kaint-pdn-host.exe");
}
#endif

} // namespace

void PdnBridge::setEffectsFolder(const QStringList& assemblies)
{
    std::lock_guard lock(effectsFolderMutex());
    effectsFolderList() = assemblies;
}

QString PdnBridge::hostPath()
{
    const QString env = qEnvironmentVariable("KAINT_PDN_HOST");
    if (!env.isEmpty() && QFileInfo::exists(env))
        return env;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates{
        appDir + QStringLiteral("/pdnbridge/kaint-pdn-host.exe"),
        appDir + QStringLiteral("/../share/kaint/pdnbridge/kaint-pdn-host.exe"),
        appDir + QStringLiteral("/../lib/kaint/pdnbridge/kaint-pdn-host.exe"),
    };
    for (const QString& c : candidates)
        if (QFileInfo::exists(c))
            return QFileInfo(c).canonicalFilePath();
    return {};
}

QString PdnBridge::monoPath()
{
    return QStandardPaths::findExecutable(QStringLiteral("mono"));
}

QString PdnBridge::winePrefix()
{
#ifdef Q_OS_WIN
    return {};
#else
    // KAINT_WINEPREFIX manda; si no, el WINEPREFIX de quien abre Kaint, y si no, ~/.wine si ya
    // existe (puede tener cosas instaladas para los complementos: .NET con winetricks...). Si no
    // hay ninguno, uno propio de Kaint, en vez de crear ~/.wine.
    const QString own = qEnvironmentVariable("KAINT_WINEPREFIX");
    if (!own.isEmpty())
        return own;
    if (!qEnvironmentVariableIsEmpty("WINEPREFIX"))
        return {};
    if (QFileInfo::exists(QDir::homePath() + QStringLiteral("/.wine/system.reg")))
        return {};
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return data.isEmpty() ? QString() : data + QStringLiteral("/wine");
#endif
}

QString PdnBridge::dotnetPath()
{
    QString dotnet = QStandardPaths::findExecutable(QStringLiteral("dotnet"));
    if (!dotnet.isEmpty())
        return dotnet;
    QStringList candidates;
    const QString root = qEnvironmentVariable("DOTNET_ROOT");
    if (!root.isEmpty())
        candidates << root + QStringLiteral("/dotnet");
#ifdef Q_OS_WIN
    candidates << qEnvironmentVariable("ProgramFiles") + QStringLiteral("/dotnet/dotnet.exe");
#else
    candidates << QDir::homePath() + QStringLiteral("/.dotnet/dotnet") << QStringLiteral("/usr/share/dotnet/dotnet")
               << QStringLiteral("/usr/lib/dotnet/dotnet") << QStringLiteral("/usr/local/share/dotnet/dotnet")
               << QStringLiteral("/opt/dotnet/dotnet");
#endif
    for (const QString& c : candidates)
        if (QFileInfo(c).isExecutable())
            return c;
    return {};
}

QString PdnBridge::dotnetHostPath()
{
    const QString env = qEnvironmentVariable("KAINT_PDN5_HOST");
    if (!env.isEmpty() && QFileInfo::exists(env))
        return env;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates{
        appDir + QStringLiteral("/pdnhost5/PdnBridge.dll"),
        appDir + QStringLiteral("/../share/kaint/pdnhost5/PdnBridge.dll"),
        appDir + QStringLiteral("/../lib/kaint/pdnhost5/PdnBridge.dll"),
    };
    for (const QString& c : candidates)
        if (QFileInfo::exists(c))
            return QFileInfo(c).canonicalFilePath();
    return {};
}

namespace {

// El ejecutable del proceso auxiliar de .NET (PdnBridge.exe, o PdnBridge fuera de Windows) junto a
// PdnBridge.dll; vacío si no está.
QString dotnetHostExecutable()
{
    const QString dll = PdnBridge::dotnetHostPath();
    if (dll.isEmpty())
        return {};
    const QFileInfo info(dll);
#ifdef Q_OS_WIN
    const QString exe = info.absolutePath() + QLatin1Char('/') + info.completeBaseName() + QStringLiteral(".exe");
#else
    const QString exe = info.absolutePath() + QLatin1Char('/') + info.completeBaseName();
#endif
    return QFileInfo(exe).isExecutable() ? exe : QString();
}

} // namespace

bool PdnBridge::dotnetHostSelfContained()
{
    const QString exe = dotnetHostExecutable();
    if (exe.isEmpty())
        return false;
    // Publicado con su .NET: hostfxr está junto al ejecutable.
    const QDir dir = QFileInfo(exe).absoluteDir();
#if defined(Q_OS_WIN)
    return dir.exists(QStringLiteral("hostfxr.dll"));
#elif defined(Q_OS_MACOS)
    return dir.exists(QStringLiteral("libhostfxr.dylib"));
#else
    return dir.exists(QStringLiteral("libhostfxr.so"));
#endif
}

QStringList PdnBridge::dotnetRuntimes()
{
    const QString dotnet = dotnetPath();
    if (dotnet.isEmpty())
        return {};
    // /usr/bin/dotnet suele ser un enlace a /usr/share/dotnet/dotnet (o /usr/lib/dotnet/dotnet).
    const QFileInfo info(dotnet);
    const QString real = info.isSymLink() ? info.canonicalFilePath() : info.absoluteFilePath();
    QDir shared(QFileInfo(real).absolutePath() + QStringLiteral("/shared/Microsoft.NETCore.App"));
    QStringList versions = shared.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const auto key = [](const QString& v) {
        const QStringList parts = v.section(QLatin1Char('-'), 0, 0).split(QLatin1Char('.'));
        QList<int> n;
        for (const QString& part : parts)
            n << part.toInt();
        while (n.size() < 3)
            n << 0;
        return n;
    };
    std::sort(versions.begin(), versions.end(), [&](const QString& a, const QString& b) { return key(a) > key(b); });
    return versions;
}

QString PdnBridge::winePath()
{
    QString wine = QStandardPaths::findExecutable(QStringLiteral("wine"));
    if (wine.isEmpty())
        wine = QStandardPaths::findExecutable(QStringLiteral("wine64"));
#ifdef Q_OS_MACOS
    // Wine de Homebrew (wine-stable, wine@devel...) o el de CrossOver.
    for (const QString& c : {QStringLiteral("/opt/homebrew/bin/wine"), QStringLiteral("/usr/local/bin/wine"),
                             QStringLiteral("/Applications/Wine Stable.app/Contents/Resources/wine/bin/wine")})
        if (wine.isEmpty() && QFileInfo(c).isExecutable())
            wine = c;
#endif
    return wine;
}

QString PdnBridge::openD2DPath()
{
#ifdef Q_OS_WIN
    return {};
#else
    const QString lib = openD2DLibrary("d2d1");
    const QString env = qEnvironmentVariable("KAINT_OPEND2D");
    if (!env.isEmpty() && QFileInfo::exists(env + QLatin1Char('/') + lib))
        return QFileInfo(env).canonicalFilePath();
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef KAINT_INSTALL_LIBDIR
    const QString installed = appDir + QStringLiteral("/../" KAINT_INSTALL_LIBDIR "/kaint/opend2d");
#else
    const QString installed = appDir + QStringLiteral("/../lib/kaint/opend2d");
#endif
    for (const QString& c : {appDir + QStringLiteral("/opend2d"), installed, appDir + QStringLiteral("/../lib/kaint/opend2d"),
                             appDir + QStringLiteral("/../Frameworks/opend2d")})
        if (QFileInfo::exists(c + QLatin1Char('/') + lib))
            return QFileInfo(c).canonicalFilePath();
    return {};
#endif
}

QString PdnBridge::openD2DVersion()
{
    const QString dir = openD2DPath();
    QFile f(dir + QStringLiteral("/VERSION"));
    if (dir.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

bool PdnBridge::runtimeSelectable()
{
    // (En Android no hay ninguno: ni .NET, ni mono, ni Wine.)
#if defined(Q_OS_WIN) || defined(Q_OS_ANDROID)
    return false;
#else
    return true;
#endif
}

void PdnBridge::setRuntime(Runtime runtime)
{
    const int previous = g_runtime.exchange(int(runtime));
    const auto before = Runtime(previous);
    if (previous < 0 || before == runtime)
        return;
    // El proceso del sistema de antes ya no hace falta (salvo si sigue de respaldo).
    if (!chain().contains(before))
        forRuntime(before).shutdown();
}

PdnBridge::Runtime PdnBridge::runtime()
{
    int r = g_runtime.load();
    if (r < 0) {
        // El de fábrica: .NET si está; si no, OpenD2D (mono).
        r = int(availableFor(Runtime::DotNet) ? Runtime::DotNet : Runtime::OpenD2D);
        int expected = -1;
        g_runtime.compare_exchange_strong(expected, r);
        r = g_runtime.load();
    }
    return Runtime(r);
}

QString PdnBridge::runtimeName(Runtime runtime)
{
    switch (runtime) {
    case Runtime::DotNet: return QStringLiteral(".NET");
    case Runtime::Wine: return QStringLiteral("Wine");
#ifdef Q_OS_WIN
    default: return QStringLiteral(".NET Framework");
#else
    default: return QStringLiteral("OpenD2D");
#endif
    }
}

bool PdnBridge::available(QString* why)
{
    return availableFor(runtime(), why);
}

bool PdnBridge::availableFor(Runtime runtime, QString* why)
{
#ifdef Q_OS_ANDROID
    // kaint.app: los complementos de Paint.NET son programas de .NET para el escritorio.
    Q_UNUSED(runtime);
    if (why)
        *why = QCoreApplication::translate("PdnBridge", "Los complementos de Paint.NET (.dll) necesitan .NET, que no hay en "
                                                        "Android. En kaint.app funcionan los de PhotoCraft (.wasm), los looks "
                                                        "de LightCraft (.cube, .3dl y .xmp) y los de paint.js (.paintjs).");
    return false;
#endif
    if (runtime == Runtime::DotNet) {
        if (dotnetHostPath().isEmpty()) {
            if (why)
                *why = QCoreApplication::translate("PdnBridge", "Kaint se compiló sin el sistema de complementos .NET "
                                                                "(hace falta el SDK de .NET al compilar).");
            return false;
        }
        // Publicado con su propio .NET (Windows): no hace falta nada más.
        if (dotnetHostSelfContained())
            return true;
        if (dotnetPath().isEmpty()) {
            if (why)
                *why = QCoreApplication::translate("PdnBridge", "El sistema de complementos .NET necesita el runtime de "
                                                                ".NET 10 o posterior (sudo pacman -S dotnet-runtime o sudo "
                                                                "apt install dotnet-runtime-10.0).");
            return false;
        }
        // El proceso auxiliar es de .NET 10 y se abre también con uno más nuevo (DOTNET_ROLL_FORWARD):
        // solo los anteriores no sirven. Si no se encuentra la carpeta de las versiones, se intenta.
        const QStringList versions = dotnetRuntimes();
        if (!versions.isEmpty() && versions.first().section(QLatin1Char('.'), 0, 0).toInt() < 10) {
            if (why)
                *why = QCoreApplication::translate("PdnBridge", "El sistema de complementos .NET necesita .NET 10 o "
                                                                "posterior, y solo está instalado .NET %1 (sudo pacman -S "
                                                                "dotnet-runtime o sudo apt install dotnet-runtime-10.0).")
                           .arg(versions.first());
            return false;
        }
        return true;
    }
#ifdef Q_OS_WIN
    Q_UNUSED(runtime);
#else
    if (runtime == Runtime::Wine) {
        if (winePath().isEmpty()) {
            if (why)
                *why = QCoreApplication::translate("PdnBridge", "El sistema de complementos Wine necesita wine "
                                                                "(sudo pacman -S wine o sudo apt install wine). "
                                                                "También puedes elegir OpenD2D en Configuración → "
                                                                "Complementos.");
            return false;
        }
    } else if (monoPath().isEmpty()) {
        if (why)
            *why = QCoreApplication::translate("PdnBridge", "Los complementos de Paint.NET necesitan mono "
                                                            "(sudo pacman -S mono libgdiplus).");
        return false;
    }
#endif
    if (hostPath().isEmpty()) {
        if (why)
            *why = QCoreApplication::translate("PdnBridge", "Kaint se compiló sin la capa de compatibilidad con "
                                                            "Paint.NET (hace falta un compilador de C# al compilar).");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Proceso auxiliar, comunicación y memoria compartida, según el sistema
// ---------------------------------------------------------------------------

#ifndef Q_OS_WIN
bool PdnBridge::ensureStarted(QString* error)
{
    if (m_pid > 0) {
        int status = 0;
        if (waitpid(m_pid, &status, WNOHANG) == 0)
            return true;
        m_pid = -1;
        stop();
    }
    QString why;
    if (!availableFor(m_runtime, &why)) {
        if (error)
            *error = why;
        return false;
    }
    int fds[2];
    if (makeSocketPair(fds) != 0) {
        if (error)
            *error = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
    const bool debug = !qEnvironmentVariableIsEmpty("KAINT_PDN_DEBUG");
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    // Su salida de errores, a un archivo: si se cierra de repente, de ahí sale el motivo.
    const Runtime chosen = m_runtime;
    m_startedWith = chosen;
    const QByteArray errorLog = QFile::encodeName(errorLogPath());
    if (!debug)
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errorLog.isEmpty() ? "/dev/null" : errorLog.constData(),
                                         O_WRONLY | O_CREAT | O_TRUNC, 0600);
    SpawnEnvironment env;
    // .NET publicado con su propio runtime: su ejecutable, sin dotnet.
    const bool selfContained = chosen == Runtime::DotNet && dotnetHostSelfContained();
    const QByteArray runner = QFile::encodeName(selfContained                ? dotnetHostExecutable()
                                                : chosen == Runtime::Wine   ? winePath()
                                                : chosen == Runtime::DotNet ? dotnetPath()
                                                                            : monoPath());
    const QByteArray host = QFile::encodeName(chosen == Runtime::DotNet ? dotnetHostPath() : launchHostPath(hostPath()));
    // El proceso auxiliar es de .NET 10: con un .NET más nuevo y sin el 10 (Arch ya trae .NET 11), dotnet
    // se negaba a abrirlo y solo se veía «terminó inesperadamente» (1.3.1).
    if (chosen == Runtime::DotNet && env.value("DOTNET_ROLL_FORWARD").isEmpty())
        env.set("DOTNET_ROLL_FORWARD", "Major");
    {
        // Los complementos de la carpeta Effects (como los ve el proceso auxiliar), uno por línea.
        std::lock_guard lock(effectsFolderMutex());
        QStringList paths;
        for (const QString& a : std::as_const(effectsFolderList()))
            paths << hostSidePath(a);
        if (!paths.isEmpty())
            env.set("KAINT_PDN_EFFECTS", paths.join(QLatin1Char('\n')).toUtf8());
    }
    const QString openD2D = openD2DPath();
    if (chosen == Runtime::Wine) {
        // Wine, sin sus mensajes de depuración (salvo con KAINT_PDN_DEBUG), y con las DLL de
        // OpenD2D para Windows si se compilaron junto al proceso auxiliar.
        if (!debug)
            env.set("WINEDEBUG", "-all");
        const QString prefix = winePrefix();
        if (!prefix.isEmpty()) {
            QDir().mkpath(QFileInfo(prefix).absolutePath());
            env.set("WINEPREFIX", QFile::encodeName(prefix));
        }
        const QDir hostDir = QFileInfo(hostPath()).absoluteDir();
        QStringList native;
        for (const char* dll : {"d2d1", "dwrite"})
            if (hostDir.exists(QLatin1String(dll) + QStringLiteral(".dll")))
                native << QString::fromLatin1(dll);
        // winemenubuilder desactivado: Wine no crea accesos directos ni asociaciones de archivos en
        // el escritorio por los programas de los complementos.
        QByteArray overrides = "winemenubuilder.exe=d";
        if (!native.isEmpty())
            overrides += ';' + native.join(QLatin1Char(',')).toUtf8() + "=n,b";
        env.set("WINEDLLOVERRIDES", overrides);
    } else if (!openD2D.isEmpty()) {
        // OpenD2D: sus bibliotecas, antes que nada, para los DllImport de d2d1, dwrite y windowscodecs.
#ifdef Q_OS_MACOS
        env.prepend("DYLD_LIBRARY_PATH", QFile::encodeName(openD2D));
#else
        env.prepend("LD_LIBRARY_PATH", QFile::encodeName(openD2D));
#endif
        if (chosen != Runtime::DotNet) {
            const QString config = monoConfigFor(openD2D);
            if (!config.isEmpty())
                env.set("MONO_CONFIG", QFile::encodeName(config));
        }
        env.set("KAINT_OPEND2D", QFile::encodeName(openD2D));
        const QString version = openD2DVersion();
        if (!version.isEmpty())
            env.set("KAINT_OPEND2D_VERSION", version.toUtf8());
    }
    env.set("KAINT_PDN_RUNTIME", runtimeName(chosen).toUtf8());
    char* argv[] = {const_cast<char*>(runner.constData()), selfContained ? nullptr : const_cast<char*>(host.constData()),
                    nullptr};
    pid_t pid = -1;
    const int rc = posix_spawn(&pid, runner.constData(), &actions, nullptr, argv, env.data());
    posix_spawn_file_actions_destroy(&actions);
    ::close(fds[1]);
    if (rc != 0) {
        ::close(fds[0]);
        if (error)
            *error = QString::fromLocal8Bit(strerror(rc));
        return false;
    }
    m_pid = pid;
    m_socket = fds[0];
    m_startedWith = chosen;
    m_buffer.clear();
    // Un archivo de memoria compartida de otra sesión no sirve (la ruta cambia dentro de Wine).
    m_srcKey = 0;
    return true;
}

void PdnBridge::stop()
{
    if (m_socket >= 0) {
        ::close(m_socket);
        m_socket = -1;
    }
    if (m_pid > 0) {
        const pid_t pid = m_pid.exchange(-1);
        int status = 0;
        pid_t done = 0;
        for (int i = 0; i < 20 && (done = waitpid(pid, &status, WNOHANG)) == 0; ++i)
            usleep(10000);
        if (done == 0) {
            ::kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
        }
    }
    if (m_shm) {
        munmap(m_shm, m_shmSize);
        m_shm = nullptr;
    }
    if (m_shmFd >= 0) {
        ::close(m_shmFd);
        m_shmFd = -1;
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        shm_unlink(QFile::encodeName(m_shmPath.mid(int(qstrlen("/dev/shm")))).constData());
#else
        ::unlink(QFile::encodeName(m_shmPath).constData());
#endif
    }
    m_shmSize = 0;
    m_srcKey = 0;
}

void PdnBridge::abort()
{
    const int pid = m_pid.load();
    if (pid > 0)
        ::kill(pid, SIGKILL);
}

bool PdnBridge::writeLine(const QByteArray& line)
{
    QByteArray data = line;
    data.append('\n');
    qsizetype done = 0;
    while (done < data.size()) {
        const ssize_t n = ::send(m_socket, data.constData() + done, size_t(data.size() - done), MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        done += n;
    }
    return true;
}

int PdnBridge::readChunk(int timeoutMs)
{
    pollfd pfd{m_socket, POLLIN, 0};
    const int rc = ::poll(&pfd, 1, timeoutMs);
    if (rc < 0)
        return errno == EINTR ? 0 : -1;
    if (rc == 0)
        return 0;
    char chunk[65536];
    const ssize_t n = ::recv(m_socket, chunk, sizeof chunk, 0);
    if (n <= 0)
        return -1;
    m_buffer.append(chunk, n);
    return 1;
}

bool PdnBridge::mapShared(size_t needed, QString* error)
{
    if (m_shm) {
        munmap(m_shm, m_shmSize);
        m_shm = nullptr;
    }
    if (m_shmFd < 0) {
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        // En Linux, /dev/shm (Android no tiene shm_open: allí, como en macOS): el proceso auxiliar abre el mismo archivo por su ruta.
        static std::atomic_int counter{0};
        const QString name = QStringLiteral("/kaint-pdn-%1-%2").arg(getpid()).arg(++counter);
        m_shmFd = shm_open(QFile::encodeName(name).constData(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (m_shmFd < 0) {
            if (error)
                *error = QString::fromLocal8Bit(strerror(errno));
            return false;
        }
        m_shmPath = QStringLiteral("/dev/shm") + name;
#else
        // macOS y FreeBSD no tienen /dev/shm (sus objetos de shm_open no son archivos): un
        // archivo temporal, proyectado en memoria por los dos procesos.
        QByteArray path = QFile::encodeName(QDir::tempPath() + QStringLiteral("/kaint-pdn-XXXXXX"));
        m_shmFd = mkstemp(path.data());
        if (m_shmFd < 0) {
            if (error)
                *error = QString::fromLocal8Bit(strerror(errno));
            return false;
        }
        fcntl(m_shmFd, F_SETFD, fcntl(m_shmFd, F_GETFD) | FD_CLOEXEC);
        m_shmPath = QFile::decodeName(path);
#endif
    }
    if (ftruncate(m_shmFd, off_t(needed)) != 0) {
        if (error)
            *error = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
    void* p = mmap(nullptr, needed, PROT_READ | PROT_WRITE, MAP_SHARED, m_shmFd, 0);
    if (p == MAP_FAILED) {
        if (error)
            *error = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
    m_shm = static_cast<uchar*>(p);
    m_shmSize = needed;
    return true;
}

void PdnBridge::allowDialogFocus() {}

#else
// Windows: el proceso auxiliar es un programa de .NET Framework (viene con Windows); se habla
// con él por tuberías anónimas y los píxeles van por memoria compartida con nombre.

bool PdnBridge::ensureStarted(QString* error)
{
    if (HANDLE process = m_process.load()) {
        if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT)
            return true;
        stop();
    }
    QString why;
    if (!availableFor(m_runtime, &why)) {
        if (error)
            *error = why;
        return false;
    }
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE childIn = nullptr, toHost = nullptr, fromHost = nullptr, childOut = nullptr;
    if (!CreatePipe(&childIn, &toHost, &inherit, 0)) {
        if (error)
            *error = windowsError();
        return false;
    }
    if (!CreatePipe(&fromHost, &childOut, &inherit, 0)) {
        if (error)
            *error = windowsError();
        CloseHandle(childIn);
        CloseHandle(toHost);
        return false;
    }
    SetHandleInformation(toHost, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(fromHost, HANDLE_FLAG_INHERIT, 0);
    // Su salida de errores, a un archivo: si se cierra de repente, de ahí sale el motivo.
    const std::wstring errorLog = QDir::toNativeSeparators(errorLogPath()).toStdWString();
    HANDLE errors = !qEnvironmentVariableIsEmpty("KAINT_PDN_DEBUG") ? GetStdHandle(STD_ERROR_HANDLE)
                    : errorLog.empty()
                        ? CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr)
                        : CreateFileW(errorLog.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = childIn;
    startup.hStdOutput = childOut;
    startup.hStdError = errors;
    PROCESS_INFORMATION info{};
    // .NET: el ejecutable del proceso auxiliar si lleva su propio .NET (así se publica en Windows);
    // si no, dotnet PdnBridge.dll con el .NET instalado.
    const bool selfContained = m_runtime == Runtime::DotNet && dotnetHostSelfContained();
    std::wstring command = selfContained ? L"\"" + QDir::toNativeSeparators(dotnetHostExecutable()).toStdWString() + L"\""
                           : m_runtime == Runtime::DotNet
                               ? L"\"" + QDir::toNativeSeparators(dotnetPath()).toStdWString() + L"\" \""
                                     + QDir::toNativeSeparators(dotnetHostPath()).toStdWString() + L"\""
                               : L"\"" + QDir::toNativeSeparators(hostPath()).toStdWString() + L"\"";
    // Como en los demás sistemas, los complementos activados para la carpeta Effects junto al
    // proceso auxiliar (Random Effect elige allí): el entorno de Kaint con KAINT_PDN_EFFECTS.
    std::wstring environment;
    {
        std::lock_guard lock(effectsFolderMutex());
        QString list;
        for (const QString& a : std::as_const(effectsFolderList())) {
            const QString path = QDir::toNativeSeparators(a);
            // Una variable de Windows admite hasta 32767 caracteres: los que no quepan, fuera.
            if (list.size() + path.size() + 1 > 32000)
                break;
            if (!list.isEmpty())
                list += QLatin1Char('\n');
            list += path;
        }
        // .NET instalado más nuevo que el 10 (sin el 10): que lo use igual.
        const bool rollForward = m_runtime == Runtime::DotNet && !selfContained
                                 && qEnvironmentVariableIsEmpty("DOTNET_ROLL_FORWARD");
        if (!list.isEmpty() || rollForward) {
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            if (!list.isEmpty())
                env.insert(QStringLiteral("KAINT_PDN_EFFECTS"), list);
            if (rollForward)
                env.insert(QStringLiteral("DOTNET_ROLL_FORWARD"), QStringLiteral("Major"));
            for (const QString& entry : env.toStringList())
                environment += entry.toStdWString() + L'\0';
            environment += L'\0';
        }
    }
    const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                                        environment.empty() ? nullptr : environment.data(), nullptr, &startup, &info);
    const DWORD code = GetLastError();
    CloseHandle(childIn);
    CloseHandle(childOut);
    if (qEnvironmentVariableIsEmpty("KAINT_PDN_DEBUG") && errors != INVALID_HANDLE_VALUE)
        CloseHandle(errors);
    if (!started) {
        CloseHandle(toHost);
        CloseHandle(fromHost);
        if (error)
            *error = windowsError(code);
        return false;
    }
    CloseHandle(info.hThread);
    m_process = info.hProcess;
    m_toHost = toHost;
    m_fromHost = fromHost;
    m_buffer.clear();
    return true;
}

void PdnBridge::stop()
{
    // Al cerrar su entrada el proceso termina solo; si no, se termina a la fuerza.
    if (m_toHost) {
        CloseHandle(m_toHost);
        m_toHost = nullptr;
    }
    if (m_fromHost) {
        CloseHandle(m_fromHost);
        m_fromHost = nullptr;
    }
    if (HANDLE process = m_process.exchange(nullptr)) {
        if (WaitForSingleObject(process, 200) != WAIT_OBJECT_0) {
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 2000);
        }
        CloseHandle(process);
    }
    if (m_shm) {
        UnmapViewOfFile(m_shm);
        m_shm = nullptr;
    }
    if (m_mapping) {
        CloseHandle(m_mapping);
        m_mapping = nullptr;
    }
    m_shmSize = 0;
    m_srcKey = 0;
}

void PdnBridge::abort()
{
    if (HANDLE process = m_process.load())
        TerminateProcess(process, 1);
}

bool PdnBridge::writeLine(const QByteArray& line)
{
    QByteArray data = line;
    data.append('\n');
    qsizetype done = 0;
    while (done < data.size()) {
        DWORD written = 0;
        if (!WriteFile(m_toHost, data.constData() + done, DWORD(data.size() - done), &written, nullptr))
            return false;
        done += written;
    }
    return true;
}

int PdnBridge::readChunk(int timeoutMs)
{
    // Las tuberías anónimas no admiten espera con plazo: se mira cada pocos milisegundos.
    for (int waited = 0;; waited += 5) {
        DWORD available = 0;
        if (!PeekNamedPipe(m_fromHost, nullptr, 0, nullptr, &available, nullptr))
            return -1;
        if (available > 0) {
            char chunk[65536];
            DWORD n = 0;
            if (!ReadFile(m_fromHost, chunk, std::min<DWORD>(available, sizeof chunk), &n, nullptr) || n == 0)
                return -1;
            m_buffer.append(chunk, qsizetype(n));
            return 1;
        }
        if (waited >= timeoutMs)
            return 0;
        Sleep(5);
    }
}

bool PdnBridge::mapShared(size_t needed, QString* error)
{
    // Una memoria con nombre por tamaño (no se puede agrandar): el proceso la abre por su nombre.
    if (m_shm) {
        UnmapViewOfFile(m_shm);
        m_shm = nullptr;
    }
    if (m_mapping) {
        CloseHandle(m_mapping);
        m_mapping = nullptr;
    }
    static std::atomic_int counter{0};
    const QString name = QStringLiteral("Local\\kaint-pdn-%1-%2").arg(GetCurrentProcessId()).arg(++counter);
    const quint64 size = needed;
    m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, DWORD(size >> 32),
                                   DWORD(size & 0xffffffffu), reinterpret_cast<const wchar_t*>(name.utf16()));
    if (!m_mapping) {
        if (error)
            *error = windowsError();
        return false;
    }
    void* p = MapViewOfFile(m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, needed);
    if (!p) {
        if (error)
            *error = windowsError();
        CloseHandle(m_mapping);
        m_mapping = nullptr;
        return false;
    }
    m_shm = static_cast<uchar*>(p);
    m_shmSize = needed;
    m_shmPath = name;
    return true;
}

void PdnBridge::allowDialogFocus()
{
    // El diálogo del complemento lo abre el otro proceso: se le deja pasar al frente.
    if (HANDLE process = m_process.load())
        AllowSetForegroundWindow(GetProcessId(process));
}
#endif

// ---------------------------------------------------------------------------
// Peticiones (comunes)
// ---------------------------------------------------------------------------

QString PdnBridge::hostSidePath(const QString& path) const
{
#ifdef Q_OS_WIN
    return path;
#else
    // Dentro de Wine, la raíz del sistema es la unidad Z:.
    if (m_startedWith != Runtime::Wine || !path.startsWith(QLatin1Char('/')))
        return path;
    return QStringLiteral("Z:") + QString(path).replace(QLatin1Char('/'), QLatin1Char('\\'));
#endif
}

int PdnBridge::startTimeoutMs() const
{
#ifndef Q_OS_WIN
    // La primera vez, Wine crea su prefijo (y wine-mono): puede tardar bastante más.
    if (m_runtime == Runtime::Wine) {
        QString prefix = winePrefix();
        if (prefix.isEmpty())
            prefix = qEnvironmentVariableIsEmpty("WINEPREFIX") ? QDir::homePath() + QStringLiteral("/.wine")
                                                               : qEnvironmentVariable("WINEPREFIX");
        if (!QFileInfo::exists(prefix + QStringLiteral("/system.reg")))
            return 4 * kInspectTimeoutMs;
    }
#endif
    return kInspectTimeoutMs;
}

QJsonObject PdnBridge::hello(QString* error)
{
    std::lock_guard lock(m_mutex);
    return request(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("hello")}}, startTimeoutMs(), error);
}

void PdnBridge::shutdown()
{
    std::lock_guard lock(m_mutex);
    stop();
}

bool PdnBridge::readResponse(QJsonObject* out, int timeoutMs, const std::atomic_bool* cancel,
                             EffectProgress* progress, int progressTotal, QString* error,
                             const std::function<void()>& onPreview)
{
    bool cancelSent = false;
    qint64 waited = 0;
    qint64 sinceCancel = 0;
    while (true) {
        const qsizetype nl = m_buffer.indexOf('\n');
        if (nl >= 0) {
            const QByteArray line = m_buffer.left(nl);
            m_buffer.remove(0, nl + 1);
            const QJsonObject obj = QJsonDocument::fromJson(line).object();
            if (obj.contains(QStringLiteral("ok"))) {
                *out = obj;
                return true;
            }
            // La vista previa de la ventana propia del complemento ya está en la memoria compartida.
            if (onPreview && obj.contains(QStringLiteral("preview"))) {
                onPreview();
                continue;
            }
            if (progress && obj.contains(QStringLiteral("progress"))) {
                const double total = std::max(1.0, obj.value(QStringLiteral("total")).toDouble());
                progress->done = qint64(obj.value(QStringLiteral("progress")).toDouble() / total * progressTotal);
            }
            continue;
        }
        if (cancel && cancel->load() && !cancelSent) {
            cancelSent = true;
            writeLine(QByteArrayLiteral("{\"cmd\":\"cancel\"}"));
        }
        const int slice = 50;
        const int got = readChunk(slice);
        if (got < 0)
            break;
        if (got > 0)
            continue;
        waited += slice;
        if (cancelSent)
            sinceCancel += slice;
        if ((timeoutMs >= 0 && waited > timeoutMs) || sinceCancel > kCancelGraceMs) {
            if (error && !cancelSent)
                *error = QCoreApplication::translate("PdnBridge", "El complemento no responde.");
            stop();
            return false;
        }
    }
    if (error) {
        *error = QCoreApplication::translate("PdnBridge", "El proceso de compatibilidad con Paint.NET terminó "
                                                          "inesperadamente.");
        // Lo que dijo al cerrarse (después de que termine del todo, para que lo haya escrito).
        stop();
        const QString reason = crashReason();
        if (!reason.isEmpty())
            *error += QLatin1Char(' ') + QCoreApplication::translate("PdnBridge", "Motivo: %1").arg(reason);
        return false;
    }
    stop();
    return false;
}

QString PdnBridge::errorLogPath() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath();
    if (!QDir().mkpath(dir))
        return {};
#ifdef Q_OS_WIN
    const Runtime runtime = m_runtime;
#else
    const Runtime runtime = m_startedWith;
#endif
    return dir + QStringLiteral("/pdn-host-") + runtimeKey(runtime) + QStringLiteral(".log");
}

QString PdnBridge::crashReason() const
{
    QFile f(errorLogPath());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    // Lo último que escribió (las trazas de una excepción pueden ser largas).
    if (f.size() > 64 * 1024)
        f.seek(f.size() - 64 * 1024);
    const QStringList lines = QString::fromLocal8Bit(f.readAll()).split(QLatin1Char('\n'));
    QStringList text;
    for (const QString& line : lines)
        if (!line.trimmed().isEmpty())
            text << line.trimmed();
    if (text.isEmpty())
        return {};
    // La línea que explica: dotnet sin la versión que pide («You must install or update .NET...» y
    // la versión que falta), una excepción sin capturar o un error; si no, la última.
    QString reason;
    for (int i = 0; i < text.size() && reason.isEmpty(); ++i) {
        const QString& line = text.at(i);
        if (line.contains(QLatin1String("must install"), Qt::CaseInsensitive)
            || (line.contains(QLatin1String("framework"), Qt::CaseInsensitive)
                && line.contains(QLatin1String("not found"), Qt::CaseInsensitive))) {
            reason = line;
            for (int j = i + 1; j < std::min<int>(i + 4, text.size()); ++j)
                if (text.at(j).startsWith(QLatin1String("Framework:"), Qt::CaseInsensitive)
                    || text.at(j).contains(QLatin1String("version"), Qt::CaseInsensitive)) {
                    reason += QLatin1Char(' ') + text.at(j);
                    break;
                }
        }
    }
    for (int i = 0; i < text.size() && reason.isEmpty(); ++i)
        if (text.at(i).startsWith(QLatin1String("Unhandled exception"), Qt::CaseInsensitive)
            || text.at(i).contains(QLatin1String("Exception:")))
            reason = text.at(i);
    for (int i = 0; i < text.size() && reason.isEmpty(); ++i)
        if (text.at(i).contains(QLatin1String("error"), Qt::CaseInsensitive))
            reason = text.at(i);
    if (reason.isEmpty())
        reason = text.last();
    if (reason.size() > 400)
        reason = reason.left(400) + QStringLiteral("…");
    return reason;
}

QJsonObject PdnBridge::request(const QJsonObject& req, int timeoutMs, QString* error)
{
    if (!ensureStarted(error))
        return {};
    if (!writeLine(QJsonDocument(req).toJson(QJsonDocument::Compact))) {
        stop();
        if (!ensureStarted(error) || !writeLine(QJsonDocument(req).toJson(QJsonDocument::Compact))) {
            if (error && error->isEmpty())
                *error = QCoreApplication::translate("PdnBridge", "No se pudo comunicar con el proceso de "
                                                                  "compatibilidad.");
            return {};
        }
    }
    QJsonObject reply;
    if (!readResponse(&reply, timeoutMs, nullptr, nullptr, 0, error))
        return {};
    return reply;
}

QJsonObject PdnBridge::inspect(const QString& path, QString* error)
{
    std::lock_guard lock(m_mutex);
    if (!ensureStarted(error))
        return {};
    QJsonObject req{{QStringLiteral("cmd"), QStringLiteral("inspect")}, {QStringLiteral("path"), hostSidePath(path)}};
    const QJsonObject reply = request(req, startTimeoutMs(), error);
    if (!reply.isEmpty() && !reply.value(QStringLiteral("ok")).toBool() && error)
        *error = reply.value(QStringLiteral("error")).toString();
    return reply;
}

QImage PdnBridge::openFile(const QString& assembly, int index, const QString& file, QString* error)
{
    std::lock_guard lock(m_mutex);
    // Los píxeles, en un archivo normal de una carpeta temporal: en Windows, un QTemporaryFile sigue
    // abierto después de close() y el sistema de complementos no podía escribirlo ni leerlo («being used
    // by another process»), así que abrir y guardar con un formato de Paint.NET fallaban siempre.
    QTemporaryDir rawDir(QDir::tempPath() + QStringLiteral("/kaint-pdn-XXXXXX"));
    if (!rawDir.isValid()) {
        if (error)
            *error = rawDir.errorString();
        return {};
    }
    const QString rawPath = rawDir.filePath(QStringLiteral("pixels.bgra"));
    const QJsonObject req{{QStringLiteral("cmd"), QStringLiteral("fileOpen")}, {QStringLiteral("path"), hostSidePath(assembly)},
                          {QStringLiteral("index"), index}, {QStringLiteral("file"), hostSidePath(file)},
                          {QStringLiteral("out"), hostSidePath(rawPath)}};
    const QJsonObject reply = request(req, startTimeoutMs(), error);
    if (reply.isEmpty())
        return {};
    if (!reply.value(QStringLiteral("ok")).toBool()) {
        if (error)
            *error = reply.value(QStringLiteral("error")).toString();
        return {};
    }
    const int w = reply.value(QStringLiteral("width")).toInt();
    const int h = reply.value(QStringLiteral("height")).toInt();
    QFile in(rawPath);
    if (w <= 0 || h <= 0 || !in.open(QIODevice::ReadOnly) || in.size() < qint64(w) * h * 4) {
        if (error)
            *error = QCoreApplication::translate("PdnBridge", "El complemento no devolvió una imagen.");
        return {};
    }
    QImage image(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y)
        in.read(reinterpret_cast<char*>(image.scanLine(y)), qint64(w) * 4);
    return image;
}

bool PdnBridge::saveFile(const QString& assembly, int index, const QImage& image, const QString& file, QString* error)
{
    std::lock_guard lock(m_mutex);
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    // (Un archivo normal y no un QTemporaryFile: ver openFile.)
    QTemporaryDir rawDir(QDir::tempPath() + QStringLiteral("/kaint-pdn-XXXXXX"));
    QFile raw(rawDir.filePath(QStringLiteral("pixels.bgra")));
    if (!rawDir.isValid() || !raw.open(QIODevice::WriteOnly)) {
        if (error)
            *error = rawDir.isValid() ? raw.errorString() : rawDir.errorString();
        return false;
    }
    for (int y = 0; y < argb.height(); ++y)
        raw.write(reinterpret_cast<const char*>(argb.constScanLine(y)), qint64(argb.width()) * 4);
    raw.close();
    const QJsonObject req{{QStringLiteral("cmd"), QStringLiteral("fileSave")}, {QStringLiteral("path"), hostSidePath(assembly)},
                          {QStringLiteral("index"), index}, {QStringLiteral("raw"), hostSidePath(raw.fileName())},
                          {QStringLiteral("width"), argb.width()}, {QStringLiteral("height"), argb.height()},
                          {QStringLiteral("file"), hostSidePath(file)}};
    const QJsonObject reply = request(req, startTimeoutMs(), error);
    if (reply.isEmpty())
        return false;
    if (!reply.value(QStringLiteral("ok")).toBool()) {
        if (error)
            *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    return true;
}

bool PdnBridge::prepareShared(const QImage& src, QString* error)
{
    const size_t layerBytes = size_t(src.width()) * size_t(src.height()) * 4;
    const size_t needed = layerBytes * 2;
    if (!m_shm || m_shmSize < needed) {
        if (!mapShared(needed, error))
            return false;
        m_srcKey = 0;
    }
    if (m_srcKey != src.cacheKey() || m_srcSize != src.size()) {
        const int rowBytes = src.width() * 4;
        for (int y = 0; y < src.height(); ++y)
            std::memcpy(m_shm + size_t(y) * size_t(rowBytes), src.constScanLine(y), size_t(rowBytes));
        m_srcKey = src.cacheKey();
        m_srcSize = src.size();
    }
    return true;
}

bool PdnBridge::render(const QString& assembly, const QString& effectId, const QJsonObject& values, const QImage& src,
                       QImage& dst, const QRect& roi, const EffectContext& ctx, const std::atomic_bool& cancel,
                       QString* error, const Selection* selection)
{
    std::lock_guard lock(m_mutex);
    if (!ensureStarted(error) || !prepareShared(src, error))
        return false;
    QJsonObject req{
        {QStringLiteral("cmd"), QStringLiteral("render")},
        {QStringLiteral("path"), hostSidePath(assembly)},
        {QStringLiteral("effect"), effectId},
        {QStringLiteral("shm"), hostSidePath(m_shmPath)},
        {QStringLiteral("width"), src.width()},
        {QStringLiteral("height"), src.height()},
        {QStringLiteral("roi"), QJsonArray{roi.x(), roi.y(), roi.width(), roi.height()}},
        {QStringLiteral("primary"), toArgb(ctx.primary)},
        {QStringLiteral("secondary"), toArgb(ctx.secondary)},
        {QStringLiteral("palette"), paletteJson(ctx)},
        {QStringLiteral("values"), values},
    };
    // La forma de la selección (polígonos par-impar en píxeles de la imagen): con .NET, los efectos
    // la ven como en Paint.NET (su PdnRegion y, los de GPU, su geometría).
    if (selection && !selection->isEmpty() && selection->isPathBased() && !selection->isRectangular()) {
        QJsonArray polygons;
        for (const QPolygonF& poly : selection->path().toSubpathPolygons()) {
            QJsonArray points;
            for (const QPointF& pt : poly)
                points << pt.x() << pt.y();
            if (points.size() >= 6)
                polygons.append(points);
        }
        if (!polygons.isEmpty())
            req.insert(QStringLiteral("selection"), polygons);
    }
    if (!writeLine(QJsonDocument(req).toJson(QJsonDocument::Compact))) {
        stop();
        if (error)
            *error = QCoreApplication::translate("PdnBridge", "No se pudo comunicar con el proceso de compatibilidad.");
        return false;
    }
    QJsonObject reply;
    if (!readResponse(&reply, -1, &cancel, ctx.progress, roi.height(), error))
        return false;
    if (!reply.value(QStringLiteral("ok")).toBool()) {
        if (error && !reply.value(QStringLiteral("cancelled")).toBool())
            *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    if (cancel)
        return false;
    const uchar* out = m_shm + size_t(src.width()) * size_t(src.height()) * 4;
    const int rowBytes = src.width() * 4;
    for (int y = roi.top(); y <= roi.bottom(); ++y)
        std::memcpy(dst.scanLine(y) + roi.left() * 4, out + size_t(y) * size_t(rowBytes) + size_t(roi.left()) * 4,
                    size_t(roi.width()) * 4);
    return true;
}

bool PdnBridge::showDialog(const QString& assembly, const QString& effectId, const QString& title, const QImage& src,
                           const QRect& roi, const EffectContext& ctx, bool* accepted, QString* error)
{
    std::lock_guard lock(m_mutex);
    *accepted = false;
    if (!ensureStarted(error) || !prepareShared(src, error))
        return false;
    allowDialogFocus();
    const QJsonObject req{
        {QStringLiteral("cmd"), QStringLiteral("dialog")},
        {QStringLiteral("path"), hostSidePath(assembly)},
        {QStringLiteral("effect"), effectId},
        {QStringLiteral("title"), title},
        {QStringLiteral("shm"), hostSidePath(m_shmPath)},
        {QStringLiteral("width"), src.width()},
        {QStringLiteral("height"), src.height()},
        {QStringLiteral("roi"), QJsonArray{roi.x(), roi.y(), roi.width(), roi.height()}},
        {QStringLiteral("primary"), toArgb(ctx.primary)},
        {QStringLiteral("secondary"), toArgb(ctx.secondary)},
        {QStringLiteral("palette"), paletteJson(ctx)},
        {QStringLiteral("preview"), bool(ctx.dialogPreview)},
    };
    if (!writeLine(QJsonDocument(req).toJson(QJsonDocument::Compact))) {
        stop();
        if (error)
            *error = QCoreApplication::translate("PdnBridge", "No se pudo comunicar con el proceso de compatibilidad.");
        return false;
    }
    // Cada vista previa: la imagen con la zona calculada (la mitad de destino de la memoria
    // compartida) para el lienzo.
    std::function<void()> onPreview;
    if (ctx.dialogPreview)
        onPreview = [&] {
            QImage shown = src.copy();
            const uchar* out = m_shm + size_t(src.width()) * size_t(src.height()) * 4;
            const int rowBytes = src.width() * 4;
            for (int y = roi.top(); y <= roi.bottom(); ++y)
                std::memcpy(shown.scanLine(y) + roi.left() * 4,
                            out + size_t(y) * size_t(rowBytes) + size_t(roi.left()) * 4, size_t(roi.width()) * 4);
            ctx.dialogPreview(shown);
        };
    QJsonObject reply;
    if (!readResponse(&reply, -1, nullptr, nullptr, 0, error, onPreview))
        return false;
    if (!reply.value(QStringLiteral("ok")).toBool()) {
        if (error)
            *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    *accepted = reply.value(QStringLiteral("accepted")).toBool();
    return true;
}

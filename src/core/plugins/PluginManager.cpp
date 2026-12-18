#include "core/plugins/PluginManager.h"

#include "core/effects/Effect.h"
#include "core/plugins/CraftPlugins.h"
#include "core/plugins/KaintPlugin.h"
#include "core/Document.h"
#include "core/plugins/PaintJs.h"
#include "core/plugins/PdnBridge.h"
#include "core/plugins/PluginEffects.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibrary>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

struct PluginManager::Loaded {
    QString id;
    QLibrary* library = nullptr;
    QList<Effect*> effects;
    bool fileTypes = false;
};

namespace {

// Examina un .dll de Paint.NET con los sistemas de PdnBridge::chain(), en orden: con el primero y,
// si no carga, algún efecto falla o tiene una ventana que ese sistema no muestra, también con los
// siguientes. Cada efecto queda marcado con el sistema que lo ejecuta ("runtime": "dotnet", "mono"
// o "wine"; los de Wine, también "wine": true), así solo esa parte usa el de respaldo.
QJsonObject inspectWithFallback(const QString& path, QString* error)
{
    using Runtime = PdnBridge::Runtime;
    const QList<Runtime> chain = PdnBridge::chain();
    auto mark = [](QJsonObject o, Runtime r) {
        o.insert(QStringLiteral("runtime"), PdnBridge::runtimeKey(r));
        if (r == Runtime::Wine)
            o.insert(QStringLiteral("wine"), true);
        return o;
    };
    auto failedReply = [](const QJsonObject& r) {
        return r.isEmpty() || !r.value(QStringLiteral("ok")).toBool(true) || r.value(QStringLiteral("effects")).toArray().isEmpty();
    };
    QJsonObject reply = PdnBridge::forRuntime(chain.first()).inspect(path, error);
    {
        QJsonArray marked;
        for (const QJsonValue& e : reply.value(QStringLiteral("effects")).toArray())
            marked.append(mark(e.toObject(), chain.first()));
        if (!reply.isEmpty())
            reply.insert(QStringLiteral("effects"), marked);
    }
    for (qsizetype step = 1; step < chain.size(); ++step) {
        if (reply.value(QStringLiteral("library")).toBool())
            break;
        const Runtime next = chain[step];
        const QJsonArray effects = reply.value(QStringLiteral("effects")).toArray();
        const bool failed = failedReply(reply);
        // Ventanas que este sistema no puede mostrar (las del proceso de .NET que Kaint no sabe
        // dibujar): con el siguiente, que las abre de verdad.
        bool needsWindow = false;
        for (const QJsonValue& e : effects)
            needsWindow = needsWindow || e.toObject().value(QStringLiteral("needsWindow")).toBool();
        if (!failed && !needsWindow && reply.value(QStringLiteral("errors")).toArray().isEmpty())
            break;
        QString otherError;
        QJsonObject other = PdnBridge::forRuntime(next).inspect(path, &otherError);
        const QJsonArray otherEffects = other.value(QStringLiteral("effects")).toArray();
        if (failedReply(other))
            continue;
        if (failed) {
            // Con el anterior no carga: todo con este.
            QJsonArray marked;
            for (const QJsonValue& e : otherEffects)
                marked.append(mark(e.toObject(), next));
            other.insert(QStringLiteral("effects"), marked);
            if (error)
                error->clear();
            reply = other;
            continue;
        }
        // Carga, pero algún efecto no (o no puede mostrar su ventana): esos, con este.
        QHash<QString, QJsonObject> byId;
        for (const QJsonValue& e : otherEffects)
            byId.insert(e.toObject().value(QStringLiteral("id")).toString(), e.toObject());
        QSet<QString> known;
        QJsonArray merged;
        bool changed = false;
        for (const QJsonValue& e : effects) {
            QJsonObject o = e.toObject();
            const QString id = o.value(QStringLiteral("id")).toString();
            known.insert(id);
            if (o.value(QStringLiteral("needsWindow")).toBool() && byId.contains(id)) {
                o = mark(byId.value(id), next);
                changed = true;
            }
            merged.append(o);
        }
        for (const QJsonValue& e : otherEffects) {
            const QJsonObject o = e.toObject();
            if (known.contains(o.value(QStringLiteral("id")).toString()))
                continue;
            merged.append(mark(o, next));
            changed = true;
        }
        if (changed) {
            reply.insert(QStringLiteral("effects"), merged);
            // Lo que tampoco funciona con este.
            reply.insert(QStringLiteral("errors"), other.value(QStringLiteral("errors")).toArray());
        }
    }
    return reply;
}

} // namespace

namespace {

#ifdef Q_OS_WIN
// Ensamblado de .NET (complemento de Paint.NET): un PE con la cabecera CLI rellena. Se lee la
// cabecera en vez de cargar el archivo, que podría ejecutar código.
bool isManagedAssembly(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.read(4096);
    auto u32 = [&head](qsizetype at, int bytes = 4) {
        quint32 v = 0;
        for (int i = bytes - 1; i >= 0; --i)
            v = (v << 8) | (at >= 0 && at + i < head.size() ? uchar(head.at(at + i)) : 0u);
        return v;
    };
    auto u16 = [&u32](qsizetype at) { return u32(at, 2); };
    if (!head.startsWith("MZ"))
        return false;
    const qsizetype pe = u32(0x3c);
    if (u32(pe) != 0x00004550)
        return false;
    const qsizetype optional = pe + 24;
    const qsizetype directories = optional + (u16(optional) == 0x20b ? 112 : 96);
    return u32(directories + 14 * 8) != 0;
}
#endif

// Complemento nativo de Kaint: un .so en Linux; en Windows, un .dll que no es de .NET (los de
// Paint.NET también son .dll).
bool isNativePlugin(const QString& path)
{
#ifdef Q_OS_WIN
    return path.endsWith(QLatin1String(".dll"), Qt::CaseInsensitive) && !isManagedAssembly(path);
#else
    return path.endsWith(QLatin1String(".so"));
#endif
}

// Versión del formato de la caché: al cambiarla se vuelven a examinar todos.
constexpr int kCacheVersion = 2;

QStringList pluginFiles(const QString& dir)
{
    return QDir(dir).entryList(QStringList{QStringLiteral("*.so"), QStringLiteral("*.dll"), QStringLiteral("*.paintjs")}
                                   + CraftPlugins::fileFilters(),
                               QDir::Files, QDir::Name);
}

// Firma del archivo para saber si la caché sigue valiendo.
QString fileStamp(const QString& path)
{
    const QFileInfo fi(path);
    return QStringLiteral("%1:%2").arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch());
}

} // namespace

PluginManager* PluginManager::instance()
{
    static PluginManager* manager = new PluginManager;
    return manager;
}

PluginManager::PluginManager(QObject* parent)
    : QObject(parent)
{
    if (QCoreApplication::instance())
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &PluginManager::shutdown);
    // Los complementos de Paint.NET activados, para la carpeta Effects del proceso auxiliar (Random
    // Effect elige entre ellos, como en Paint.NET).
    connect(this, &PluginManager::changed, this, [this] {
        QStringList assemblies;
        for (const PluginInfo& p : std::as_const(m_plugins))
            if (p.kind == QLatin1String("Paint.NET") && p.enabled && !p.effectIds.isEmpty())
                assemblies << p.id;
        PdnBridge::setEffectsFolder(assemblies);
    });
}

PluginManager::~PluginManager()
{
    shutdown();
}

QString PluginManager::userPath() const
{
    if (m_testing && !m_testUserPaths.isEmpty())
        return m_testUserPaths.first();
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Kaint/Effects");
}

QStringList PluginManager::searchPaths() const
{
    return m_testing ? m_testUserPaths : QStringList{userPath()};
}

QString PluginManager::displayFileName(const QString& path)
{
    if (!path.startsWith(QLatin1String("content:")))
        return QFileInfo(path).fileName();
    // kaint.app (1.3.1): con el nombre de la ruta («msf%3A1234», «primary%3ADownload%2Fx.wasm»), los
    // complementos elegidos con el selector de Android se copiaban sin su extensión y no se cargaban.
    QString name;
#ifdef Q_OS_ANDROID
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    const QJniObject uri = QJniObject::callStaticObjectMethod("android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;",
                                                              QJniObject::fromString(path).object<jstring>());
    const QJniObject resolver = context.isValid()
                                    ? context.callObjectMethod("getContentResolver", "()Landroid/content/ContentResolver;")
                                    : QJniObject();
    if (resolver.isValid() && uri.isValid()) {
        QJniEnvironment env;
        const QJniObject column = QJniObject::fromString(QStringLiteral("_display_name"));
        jobjectArray projection = env->NewObjectArray(1, env.findClass("java/lang/String"), column.object<jstring>());
        const QJniObject cursor = resolver.callObjectMethod(
            "query", "(Landroid/net/Uri;[Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;)Landroid/database/Cursor;",
            uri.object(), projection, nullptr, nullptr, nullptr);
        env->DeleteLocalRef(projection);
        if (cursor.isValid()) {
            if (cursor.callMethod<jboolean>("moveToFirst"))
                name = cursor.callObjectMethod("getString", "(I)Ljava/lang/String;", jint(0)).toString();
            cursor.callMethod<void>("close");
        }
        env.checkAndClearExceptions();
    }
#endif
    if (name.isEmpty()) {
        // Sin el nombre visible: lo que haya tras la última barra de la ruta descodificada.
        name = QFileInfo(QUrl::fromPercentEncoding(path.toUtf8()).section(QLatin1Char(':'), -1)).fileName();
    }
    // (Sin barras ni dos puntos: va a ser el nombre de un archivo de la carpeta de complementos.)
    name.replace(QLatin1Char('/'), QLatin1Char('_')).replace(QLatin1Char(':'), QLatin1Char('_'));
    return name;
}

QStringList PluginManager::installedAlready(const QStringList& files) const
{
    QStringList found;
    for (const QString& f : files)
        if (QFileInfo::exists(userPath() + QLatin1Char('/') + displayFileName(f)))
            found << f;
    return found;
}

QStringList PluginManager::install(const QStringList& files, bool replace, QStringList* errors)
{
    QStringList copied;
    const QString dir = userPath();
    QDir().mkpath(dir);
    for (const QString& f : files) {
        const QString dest = dir + QLatin1Char('/') + displayFileName(f);
        if (!f.startsWith(QLatin1String("content:")) && QFileInfo(f).absoluteFilePath() == QFileInfo(dest).absoluteFilePath())
            continue;
        if (QFileInfo::exists(dest) && !replace)
            continue;
        const QString tmp = dest + QStringLiteral(".part");
        QFile::remove(tmp);
        if (!QFile::copy(f, tmp) || (QFileInfo::exists(dest) && !QFile::remove(dest)) || !QFile::rename(tmp, dest)) {
            QFile::remove(tmp);
            if (errors)
                *errors << displayFileName(f);
            continue;
        }
        copied << dest;
    }
    return copied;
}

// --- Arrastrar archivos y carpetas ----------------------------------------------

namespace {

bool hasPluginExtension(const QString& path)
{
    return QDir::match(QStringList{QStringLiteral("*.so"), QStringLiteral("*.dll"), QStringLiteral("*.paintjs")} + CraftPlugins::fileFilters(),
                       QFileInfo(path).fileName());
}

// Los archivos de una carpeta arrastrada (con un límite, por si se suelta una carpeta enorme).
QStringList filesUnder(const QString& dir)
{
    constexpr int kMaxDepth = 6, kMaxFiles = 5000;
    QStringList out;
    QList<QPair<QString, int>> pending{{dir, 0}};
    while (!pending.isEmpty() && out.size() < kMaxFiles) {
        const auto [path, depth] = pending.takeFirst();
        const QDir d(path);
        for (const QFileInfo& fi : d.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
            if (fi.isDir()) {
                if (depth + 1 < kMaxDepth)
                    pending.append({fi.absoluteFilePath(), depth + 1});
            } else if (out.size() < kMaxFiles) {
                out << fi.absoluteFilePath();
            }
        }
    }
    return out;
}

} // namespace

bool PluginManager::isSlowCheck(const QString& path)
{
    return !CraftPlugins::isCraftFile(path) && !PaintJs::isPackage(path) && !isNativePlugin(path);
}

QStringList PluginManager::dropCandidates(const QStringList& paths)
{
    QStringList out;
    for (const QString& p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            for (const QString& f : filesUnder(fi.absoluteFilePath()))
                if (hasPluginExtension(f))
                    out << f;
        } else if (fi.isFile() && hasPluginExtension(p)) {
            out << fi.absoluteFilePath();
        }
    }
    out.removeDuplicates();
    return out;
}

PluginManager::Check PluginManager::check(const QString& path) const
{
    if (CraftPlugins::isCraftFile(path)) {
        CraftPlugins::Info craft = CraftPlugins::load(path);
        const bool ok = !craft.effects.isEmpty();
        qDeleteAll(craft.effects);
        return ok ? Check::Compatible : Check::Incompatible;
    }
    if (PaintJs::isPackage(path)) {
        PaintJs::Info pj = PaintJs::load(path);
        const bool ok = !pj.effects.isEmpty() || !pj.fileTypes.isEmpty() || !pj.browserOnly.isEmpty();
        qDeleteAll(pj.effects);
        return ok ? Check::Compatible : Check::Incompatible;
    }
    if (isNativePlugin(path)) {
        QLibrary library(path);
        if (!library.load())
            return Check::Incompatible;
        auto entry = reinterpret_cast<KaintPluginInfoFunction>(library.resolve(KAINT_PLUGIN_ENTRY));
        // Sin la función de Kaint: una biblioteca que necesita otro complemento.
        Check result = Check::Library;
        if (entry) {
            const KaintPluginInfo* pi = entry();
            result = pi && pi->api_version >= 1 && pi->api_version <= KAINT_PLUGIN_API_VERSION && pi->effect_count > 0
                         ? Check::Compatible
                         : Check::Incompatible;
        }
        library.unload();
        return result;
    }
    // Paint.NET: lo examina el proceso auxiliar (y, si con mono no carga, Wine).
    if (!PdnBridge::available())
        return Check::Incompatible;
    QString error;
    const QJsonObject reply = inspectWithFallback(path, &error);
    if (reply.isEmpty())
        return Check::Incompatible;
    if (reply.value(QStringLiteral("library")).toBool())
        return Check::Library;
    return reply.value(QStringLiteral("effects")).toArray().isEmpty() && pdnFileTypes(path, reply).isEmpty()
               ? Check::Incompatible
               : Check::Compatible;
}

PluginManager::DropPlan PluginManager::planDrop(const QStringList& paths, const QHash<QString, Check>& checked) const
{
    DropPlan plan;
    QSet<QString> targets;
    auto add = [&](const QString& source, const QString& target, bool plugin) {
        if (targets.contains(target.toLower()))
            return;
        targets.insert(target.toLower());
        plan.copy.append({source, target, plugin});
    };
    auto result = [&](const QString& f) { return checked.value(QFileInfo(f).absoluteFilePath(), Check::Incompatible); };
    // Archivos sueltos: los compatibles van a la carpeta de complementos; las bibliotecas, solo si
    // llegan junto con algún complemento.
    QStringList libraries;
    bool anyLoose = false;
    for (const QString& p : paths) {
        const QFileInfo fi(p);
        if (!fi.isFile())
            continue;
        if (!hasPluginExtension(p)) {
            plan.rejected << fi.fileName();
            continue;
        }
        switch (result(p)) {
        case Check::Compatible:
            add(fi.absoluteFilePath(), fi.fileName(), true);
            anyLoose = true;
            break;
        case Check::Library: libraries << fi.absoluteFilePath(); break;
        case Check::Incompatible: plan.rejected << fi.fileName(); break;
        }
    }
    for (const QString& lib : std::as_const(libraries)) {
        if (anyLoose)
            add(lib, QFileInfo(lib).fileName(), false);
        else
            plan.rejected << QFileInfo(lib).fileName();
    }
    // Carpetas: cada carpeta con complementos compatibles va a su propia subcarpeta (así quedan a
    // un nivel, donde Kaint los busca), con sus bibliotecas y archivos de apoyo y las subcarpetas
    // que no son de otro grupo; los incompatibles no se copian.
    for (const QString& p : paths) {
        const QFileInfo fi(p);
        if (!fi.isDir())
            continue;
        const QStringList files = filesUnder(fi.absoluteFilePath());
        QStringList groups;
        for (const QString& f : files)
            if (hasPluginExtension(f) && result(f) == Check::Compatible) {
                const QString dir = QFileInfo(f).absolutePath();
                if (!groups.contains(dir))
                    groups << dir;
            }
        for (const QString& f : files)
            if (hasPluginExtension(f) && result(f) == Check::Incompatible)
                plan.rejected << QFileInfo(f).fileName();
        if (groups.isEmpty())
            continue;
        QSet<QString> used;
        for (const QString& group : std::as_const(groups)) {
            QString name = QFileInfo(group).fileName();
            for (int n = 2; used.contains(name.toLower()); ++n)
                name = QStringLiteral("%1 (%2)").arg(QFileInfo(group).fileName()).arg(n);
            used.insert(name.toLower());
            const QDir base(group);
            for (const QString& f : files) {
                if (!f.startsWith(group + QLatin1Char('/')))
                    continue;
                // Lo de una subcarpeta que es otro grupo va con ese grupo.
                bool other = false;
                for (const QString& g : std::as_const(groups))
                    other = other || (g != group && g.startsWith(group + QLatin1Char('/')) && f.startsWith(g + QLatin1Char('/')));
                if (other)
                    continue;
                const bool plugin = hasPluginExtension(f);
                if (plugin && result(f) == Check::Incompatible)
                    continue;
                // Los complementos, solo los de la carpeta del grupo (los de más abajo no se buscan).
                if (plugin && result(f) == Check::Compatible && QFileInfo(f).absolutePath() != group)
                    continue;
                add(f, name + QLatin1Char('/') + base.relativeFilePath(f), plugin && result(f) == Check::Compatible);
            }
        }
    }
    plan.rejected.removeDuplicates();
    return plan;
}

QStringList PluginManager::planConflicts(const DropPlan& plan) const
{
    QStringList found;
    for (const DropPlan::Item& item : plan.copy)
        if (item.plugin && QFileInfo::exists(userPath() + QLatin1Char('/') + item.target))
            found << item.target;
    return found;
}

QStringList PluginManager::installPlan(const DropPlan& plan, bool replace, QStringList* errors)
{
    QStringList copied;
    const QString root = userPath();
    for (const DropPlan::Item& item : plan.copy) {
        const QString dest = QDir(root).filePath(item.target);
        if (QFileInfo(item.source).absoluteFilePath() == QFileInfo(dest).absoluteFilePath())
            continue;
        if (QFileInfo::exists(dest) && !replace) {
            if (item.plugin)
                copied << QFileInfo(dest).absoluteFilePath();
            continue;
        }
        QDir().mkpath(QFileInfo(dest).absolutePath());
        const QString tmp = dest + QStringLiteral(".part");
        QFile::remove(tmp);
        if (!QFile::copy(item.source, tmp) || (QFileInfo::exists(dest) && !QFile::remove(dest)) || !QFile::rename(tmp, dest)) {
            QFile::remove(tmp);
            if (errors)
                *errors << item.target;
            continue;
        }
        if (item.plugin)
            copied << QFileInfo(dest).absoluteFilePath();
    }
    return copied;
}

void PluginManager::setPathsForTesting(const QStringList& userPaths, const QString& cacheFile)
{
    m_testing = true;
    m_testUserPaths = userPaths;
    m_testCache = cacheFile;
    m_cacheLoaded = false;
}

QList<PluginManager::Candidate> PluginManager::findCandidates() const
{
    // Cada carpeta y un nivel de subcarpetas (una por complemento); las bibliotecas de apoyo
    // más profundas no se listan.
    QList<Candidate> found;
    QSet<QString> names;
    for (const QString& root : searchPaths()) {
        if (!QFileInfo(root).isDir())
            continue;
        QStringList dirs{root};
        for (const QString& sub : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
            dirs << root + QLatin1Char('/') + sub;
        for (const QString& dir : std::as_const(dirs)) {
            for (const QString& file : pluginFiles(dir)) {
                if (names.contains(file.toLower()))
                    continue;
                names.insert(file.toLower());
                Candidate c;
                c.path = QFileInfo(dir + QLatin1Char('/') + file).absoluteFilePath();
                c.root = root;
                found << c;
            }
        }
    }
    return found;
}

QString PluginManager::settingsKey(const PluginInfo& info) const
{
    // Ruta relativa a su carpeta: no cambia si Kaint se instala en otro sitio.
    const QString relative = QDir(m_roots.value(info.id)).relativeFilePath(info.id);
    const QByteArray encoded = (QStringLiteral("u:") + relative)
                                   .toUtf8()
                                   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QStringLiteral("plugins/enabled/") + QString::fromLatin1(encoded);
}

QString PluginManager::effectsKey(const PluginInfo& info) const
{
    QString key = settingsKey(info);
    return key.replace(QLatin1String("plugins/enabled/"), QLatin1String("plugins/disabledEffects/"));
}

void PluginManager::registerEffects(const PluginInfo& info, const QList<Effect*>& effects) const
{
    for (Effect* e : effects)
        if (info.effectEnabled(e->id()))
            Effects::addExternal(e);
}

// --- Caché de descripciones de Paint.NET ------------------------------------

QString PluginManager::cacheFile() const
{
    if (m_testing)
        return m_testCache;
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/pdn-plugins.json");
}

void PluginManager::loadCache()
{
    if (m_cacheLoaded)
        return;
    m_cacheLoaded = true;
    m_cache = {};
    QFile f(cacheFile());
    if (cacheFile().isEmpty() || !f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value(QStringLiteral("version")).toInt() != kCacheVersion
        || root.value(QStringLiteral("host")).toString() != PdnBridge::hostStamp()
        || root.value(QStringLiteral("runtime")).toString() != PdnBridge::cacheTag()
        || root.value(QStringLiteral("lang")).toString() != qEnvironmentVariable("KAINT_LANG"))
        return;
    m_cache = root.value(QStringLiteral("plugins")).toObject();
}

void PluginManager::saveCache() const
{
    if (cacheFile().isEmpty())
        return;
    QDir().mkpath(QFileInfo(cacheFile()).absolutePath());
    QSaveFile f(cacheFile());
    if (!f.open(QIODevice::WriteOnly))
        return;
    const QJsonObject root{{QStringLiteral("version"), kCacheVersion},
                           {QStringLiteral("host"), PdnBridge::hostStamp()},
                           // Un complemento puede cargar con Wine y no con OpenD2D (o al revés).
                           {QStringLiteral("runtime"), PdnBridge::cacheTag()},
                           {QStringLiteral("lang"), qEnvironmentVariable("KAINT_LANG")},
                           {QStringLiteral("plugins"), m_cache}};
    f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    f.commit();
}

QJsonObject PluginManager::cachedReply(const QString& path) const
{
    const QJsonObject entry = m_cache.value(path).toObject();
    if (entry.value(QStringLiteral("stamp")).toString() != fileStamp(path))
        return {};
    return entry.value(QStringLiteral("reply")).toObject();
}

void PluginManager::storeReply(const QString& path, const QJsonObject& reply)
{
    m_cache.insert(path, QJsonObject{{QStringLiteral("stamp"), fileStamp(path)}, {QStringLiteral("reply"), reply}});
}

// --- Búsqueda ----------------------------------------------------------------

void PluginManager::runtimeChanged()
{
    m_cacheLoaded = false;
    m_cache = {};
    if (m_scanned)
        scan();
}

void PluginManager::scan()
{
    m_scanned = true;
    loadCache();
    const QList<Candidate> candidates = findCandidates();
    QSet<QString> present;
    for (const Candidate& c : candidates)
        present.insert(c.path);

    // Los que ya no están se descargan.
    for (PluginInfo& p : m_plugins)
        if (!present.contains(p.id) && p.loaded)
            unload(p);

    QList<PluginInfo> plugins;
    QStringList toInspect;
    QString unavailable;
    const bool pdnAvailable = PdnBridge::available(&unavailable);
    for (const Candidate& c : candidates) {
        auto existing = std::find_if(m_plugins.begin(), m_plugins.end(), [&](const PluginInfo& p) { return p.id == c.path; });
        if (existing != m_plugins.end() && (existing->loaded || existing->pending)) {
            plugins << *existing;
            continue;
        }
        PluginInfo info;
        info.id = c.path;
        info.file = QFileInfo(c.path).fileName();
        m_roots.insert(info.id, c.root);
        info.enabled = QSettings().value(settingsKey(info), true).toBool();
        info.disabledEffects = QSettings().value(effectsKey(info)).toStringList();
        if (CraftPlugins::isCraftFile(c.path)) {
            // Filtros de PhotoCraft, looks y ajustes de LightCraft: se leen aquí mismo (si están
            // activados, ya cargados).
            readCraft(info, info.enabled);
        } else if (PaintJs::isPackage(c.path)) {
            // Paquetes de paint.js: igual, aquí mismo.
            readPaintJs(info, info.enabled);
        } else if (isNativePlugin(c.path)) {
            info.kind = QStringLiteral("Kaint");
            readNative(info, false);
        } else {
            info.kind = QStringLiteral("Paint.NET");
            const QJsonObject reply = cachedReply(c.path);
            if (!reply.isEmpty()) {
                if (reply.value(QStringLiteral("library")).toBool())
                    continue;
                fillFromInspection(info, reply);
            } else if (pdnAvailable) {
                info.pending = true;
                toInspect << c.path;
            } else {
                info.errors << unavailable;
            }
        }
        if (info.name.isEmpty())
            info.name = QFileInfo(c.path).completeBaseName();
        plugins << info;
    }
    m_plugins = plugins;
    for (PluginInfo& p : m_plugins)
        if (p.enabled && !p.loaded && !p.pending)
            load(p);
    if (!toInspect.isEmpty())
        startInspection(toInspect);
    emit changed();
}

void PluginManager::readNative(PluginInfo& info, bool keepLoaded)
{
    auto* library = new QLibrary(info.id);
    if (!library->load()) {
        info.errors << library->errorString();
        delete library;
        return;
    }
    auto entry = reinterpret_cast<KaintPluginInfoFunction>(library->resolve(KAINT_PLUGIN_ENTRY));
    const KaintPluginInfo* pi = entry ? entry() : nullptr;
    if (!pi) {
        info.errors << tr("No exporta la función %1: no es un complemento de Kaint.").arg(QLatin1String(KAINT_PLUGIN_ENTRY));
    } else if (pi->api_version < 1 || pi->api_version > KAINT_PLUGIN_API_VERSION) {
        info.errors << tr("Usa la versión %1 de la API de complementos; Kaint admite de la 1 a la %2.")
                           .arg(pi->api_version)
                           .arg(KAINT_PLUGIN_API_VERSION);
    } else {
        auto str = [](const char* s) { return s ? QString::fromUtf8(s) : QString(); };
        info.name = str(pi->name);
        info.version = str(pi->version);
        info.author = str(pi->author);
        info.description = str(pi->description);
        info.website = str(pi->website);
        info.effects.clear();
        info.effectIds.clear();
        info.effectIcons.clear();
        auto* loaded = keepLoaded ? new Loaded : nullptr;
        const QString folder = QFileInfo(info.id).absolutePath();
        for (int i = 0; i < pi->effect_count && pi->effects; ++i) {
            // Con la versión 1 de la API, la tabla de efectos tiene la estructura antigua (sin
            // icono): se recorre con su tamaño.
            const KaintEffectInfo& e = nativeEffectAt(pi, i);
            const NativeEffect effect(e, folder, QString());
            info.effects << effect.name();
            info.effectIds << effect.id();
            info.effectIcons << effect.iconImage();
            if (loaded)
                loaded->effects << new NativeEffect(e, folder, info.name.isEmpty() ? info.file : info.name);
        }
        if (loaded) {
            loaded->id = info.id;
            loaded->library = library;
            registerEffects(info, loaded->effects);
            m_loaded << loaded;
            info.loaded = true;
            return;
        }
    }
    library->unload();
    delete library;
}

void PluginManager::readCraft(PluginInfo& info, bool keepLoaded)
{
    CraftPlugins::Info craft = CraftPlugins::load(info.id);
    info.kind = craft.kind;
    info.name = craft.name;
    info.version = craft.version;
    info.author = craft.author;
    info.description = craft.description;
    info.errors = craft.errors;
    info.effects.clear();
    info.effectIds.clear();
    info.effectIcons.clear();
    for (const Effect* e : std::as_const(craft.effects)) {
        info.effects << e->name();
        info.effectIds << e->id();
        info.effectIcons << e->iconImage();
    }
    if (!keepLoaded || craft.effects.isEmpty()) {
        qDeleteAll(craft.effects);
        return;
    }
    auto* loaded = new Loaded;
    loaded->id = info.id;
    loaded->effects = craft.effects;
    registerEffects(info, loaded->effects);
    m_loaded << loaded;
    info.loaded = true;
}

void PluginManager::readPaintJs(PluginInfo& info, bool keepLoaded)
{
    PaintJs::Info pj = PaintJs::load(info.id);
    info.kind = QStringLiteral("paint.js");
    info.packageId = pj.id;
    info.name = pj.name;
    info.version = pj.version;
    info.author = pj.author;
    info.copyright = pj.copyright;
    info.website = pj.website;
    info.description = pj.description;
    info.license = pj.license;
    info.errors = pj.errors;
    info.effects.clear();
    info.effectIds.clear();
    info.effectIcons.clear();
    for (const Effect* e : std::as_const(pj.effects)) {
        info.effects << e->name();
        info.effectIds << e->id();
        info.effectIcons << e->iconImage();
    }
    info.webOnlyEffects = pj.browserOnly;
    info.webOnlyIcons = pj.browserOnlyIcons;
    info.fileTypes.clear();
    for (const PaintJs::FileType& t : std::as_const(pj.fileTypes))
        info.fileTypes << t.filter();
    // Dos paquetes con el mismo identificador (dos copias del mismo complemento) darían los
    // mismos efectos: se carga el primero.
    bool duplicate = false;
    for (const PluginInfo& other : std::as_const(m_plugins))
        duplicate = duplicate || (other.id != info.id && other.loaded && !pj.id.isEmpty() && other.packageId == pj.id);
    for (const Effect* e : std::as_const(pj.effects))
        duplicate = duplicate || (keepLoaded && Effects::find(e->id()) != nullptr);
    if (duplicate)
        info.errors << tr("Ya hay otro complemento cargado con el identificador %1.").arg(pj.id);
    if (!keepLoaded || duplicate || (pj.effects.isEmpty() && pj.fileTypes.isEmpty())) {
        qDeleteAll(pj.effects);
        return;
    }
    auto* loaded = new Loaded;
    loaded->id = info.id;
    loaded->effects = pj.effects;
    QString conflict;
    if (!pj.fileTypes.isEmpty()) {
        if (PaintJs::registerFileTypes(info.id, pj.fileTypes, &conflict))
            loaded->fileTypes = true;
        else
            info.errors << tr("Otro complemento ya abre los archivos %1.").arg(conflict);
    }
    registerEffects(info, loaded->effects);
    m_loaded << loaded;
    info.loaded = true;
}

// Los formatos de archivo de un complemento de Paint.NET que examinó el sistema .NET.
QList<PaintJs::FileType> PluginManager::pdnFileTypes(const QString& assembly, const QJsonObject& reply)
{
    QList<PaintJs::FileType> types;
    if (reply.value(QStringLiteral("runtime")).toString() != QLatin1String("dotnet"))
        return types;
    const QJsonArray list = reply.value(QStringLiteral("fileTypes")).toArray();
    for (qsizetype i = 0; i < list.size(); ++i) {
        const QJsonObject o = list[i].toObject();
        PaintJs::FileType t;
        t.plugin = assembly;
        t.id = QString::number(i);
        t.name = o.value(QStringLiteral("name")).toString();
        auto exts = [&](const char* key) {
            QStringList out;
            for (const QJsonValue& e : o.value(QLatin1String(key)).toArray()) {
                QString ext = e.toString().toLower();
                if (!ext.startsWith(QLatin1Char('.')))
                    ext.prepend(QLatin1Char('.'));
                out << ext;
            }
            return out;
        };
        const QStringList load = exts("loadExtensions");
        const QStringList save = exts("saveExtensions");
        t.canRead = !load.isEmpty();
        t.canWrite = !save.isEmpty();
        t.extensions = load;
        for (const QString& e : save)
            if (!t.extensions.contains(e))
                t.extensions << e;
        if (!t.extensions.isEmpty())
            types << t;
    }
    return types;
}

void PluginManager::fillFromInspection(PluginInfo& info, const QJsonObject& reply)
{
    auto str = [&](const char* key) { return reply.value(QLatin1String(key)).toString(); };
    info.name = str("name").simplified();
    info.version = str("version");
    info.author = str("author");
    info.copyright = str("copyright");
    info.website = str("website");
    info.description = str("description");
    info.effects.clear();
    info.effectIds.clear();
    info.effectIcons.clear();
    info.wineEffectIds.clear();
    for (const QJsonValue& e : reply.value(QStringLiteral("effects")).toArray()) {
        const QJsonObject o = e.toObject();
        info.effects << o.value(QStringLiteral("name")).toString().simplified();
        info.effectIds << PdnEffect::makeId(info.id, o.value(QStringLiteral("id")).toString());
        if (o.value(QStringLiteral("wine")).toBool())
            info.wineEffectIds << info.effectIds.last();
        QImage icon;
        const QByteArray png = QByteArray::fromBase64(o.value(QStringLiteral("icon")).toString().toLatin1());
        if (!png.isEmpty())
            icon.loadFromData(png, "PNG");
        info.effectIcons << icon;
    }
    if (info.kind == QLatin1String("Paint.NET")) {
        info.fileTypes.clear();
        for (const PaintJs::FileType& t : pdnFileTypes(info.id, reply))
            info.fileTypes << t.filter();
    }
    info.errors.clear();
    for (const QJsonValue& e : reply.value(QStringLiteral("errors")).toArray())
        info.errors << e.toString();
    if (!reply.value(QStringLiteral("ok")).toBool(true) && reply.contains(QStringLiteral("error")))
        info.errors << str("error");
}

void PluginManager::load(PluginInfo& info)
{
    if (info.loaded)
        return;
    if (info.kind == QLatin1String("Kaint")) {
        info.errors.clear();
        readNative(info, true);
        return;
    }
    if (CraftPlugins::isCraftFile(info.id)) {
        readCraft(info, true);
        return;
    }
    if (PaintJs::isPackage(info.id)) {
        readPaintJs(info, true);
        return;
    }
    const QJsonObject reply = cachedReply(info.id);
    if (reply.isEmpty())
        return;
    QString why;
    if (!PdnBridge::available(&why)) {
        if (!info.errors.contains(why))
            info.errors << why;
        return;
    }
    auto* loaded = new Loaded;
    loaded->id = info.id;
    const QString pluginName = info.name.isEmpty() ? info.file : info.name;
    for (const QJsonValue& e : reply.value(QStringLiteral("effects")).toArray())
        loaded->effects << new PdnEffect(info.id, pluginName, e.toObject());
    // Sus formatos de archivo (FileType, con el sistema .NET): en Abrir y Guardar como, para las
    // extensiones que Kaint no lee ni escribe por sí mismo.
    const QList<PaintJs::FileType> types = pdnFileTypes(info.id, reply);
    if (!types.isEmpty()) {
        const QString assembly = info.id;
        PaintJs::ExternalCodec codec;
        codec.decode = [assembly](const PaintJs::FileType& type, const QString& path, QString* error) -> Document* {
            const QImage image = PdnBridge::forRuntime(PdnBridge::Runtime::DotNet).openFile(assembly, type.id.toInt(), path, error);
            return image.isNull() ? nullptr : Document::createFromImage(image, QFileInfo(path).completeBaseName());
        };
        codec.encode = [assembly](const PaintJs::FileType& type, const Document* doc, const QString& path, QString* error) {
            return PdnBridge::forRuntime(PdnBridge::Runtime::DotNet).saveFile(assembly, type.id.toInt(), doc->flattened(), path, error);
        };
        QString conflict;
        if (PaintJs::registerExternalFileTypes(info.id, types, codec, &conflict))
            loaded->fileTypes = true;
        else
            info.errors << tr("Otro complemento ya abre los archivos %1.").arg(conflict);
    }
    registerEffects(info, loaded->effects);
    m_loaded << loaded;
    info.loaded = !loaded->effects.isEmpty() || loaded->fileTypes;
}

void PluginManager::unload(PluginInfo& info)
{
    for (int i = int(m_loaded.size()) - 1; i >= 0; --i) {
        Loaded* l = m_loaded[i];
        if (l->id != info.id)
            continue;
        for (Effect* e : std::as_const(l->effects)) {
            Effects::removeExternal(e);
            delete e;
        }
        if (l->library) {
            l->library->unload();
            delete l->library;
        }
        if (l->fileTypes)
            PaintJs::unregisterFileTypes(l->id);
        delete l;
        m_loaded.removeAt(i);
    }
    info.loaded = false;
}

void PluginManager::setEnabled(const QString& id, bool on)
{
    for (PluginInfo& p : m_plugins) {
        if (p.id != id || p.enabled == on)
            continue;
        p.enabled = on;
        QSettings().setValue(settingsKey(p), on);
        if (on)
            load(p);
        else
            unload(p);
        emit changed();
        return;
    }
}

void PluginManager::reload(const QString& id)
{
    for (PluginInfo& p : m_plugins) {
        if (p.id != id)
            continue;
        unload(p);
        p.errors.clear();
        if (PaintJs::isPackage(id))
            readPaintJs(p, p.enabled);
        else if (CraftPlugins::isCraftFile(id))
            readCraft(p, p.enabled);
        else if (p.enabled)
            load(p);
        emit changed();
        return;
    }
}

void PluginManager::setEffectEnabled(const QString& pluginId, const QString& effectId, bool on)
{
    for (PluginInfo& p : m_plugins) {
        if (p.id != pluginId)
            continue;
        if (p.effectEnabled(effectId) == on)
            return;
        if (on)
            p.disabledEffects.removeAll(effectId);
        else
            p.disabledEffects << effectId;
        QSettings settings;
        if (p.disabledEffects.isEmpty())
            settings.remove(effectsKey(p));
        else
            settings.setValue(effectsKey(p), p.disabledEffects);
        for (const Loaded* l : std::as_const(m_loaded)) {
            if (l->id != pluginId)
                continue;
            for (Effect* e : l->effects)
                if (e->id() == effectId) {
                    if (on)
                        Effects::addExternal(e);
                    else
                        Effects::removeExternal(e);
                }
        }
        emit changed();
        return;
    }
}

// --- Examen en segundo plano ---------------------------------------------------

void PluginManager::startInspection(const QStringList& paths)
{
    if (m_inspecting) {
        for (const QString& p : paths)
            if (!m_queued.contains(p))
                m_queued << p;
        return;
    }
    if (m_inspector.joinable())
        m_inspector.join();
    m_inspecting = true;
    m_stopInspection = false;
    m_inspector = std::thread([this, paths] {
        for (const QString& path : paths) {
            if (m_stopInspection)
                break;
            QString error;
            const QJsonObject reply = inspectWithFallback(path, &error);
            if (m_stopInspection)
                break;
            QMetaObject::invokeMethod(this, [this, path, reply, error] { onInspected(path, reply, error); },
                                      Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_inspecting = false;
                saveCache();
                emit changed();
                if (!m_queued.isEmpty()) {
                    const QStringList next = m_queued;
                    m_queued.clear();
                    startInspection(next);
                }
            },
            Qt::QueuedConnection);
    });
}

void PluginManager::onInspected(const QString& path, const QJsonObject& reply, const QString& error)
{
    QJsonObject stored = reply;
    if (stored.isEmpty())
        stored = QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), error}};
    if (!reply.isEmpty())
        storeReply(path, stored);
    for (int i = 0; i < m_plugins.size(); ++i) {
        PluginInfo& p = m_plugins[i];
        if (p.id != path)
            continue;
        p.pending = false;
        if (stored.value(QStringLiteral("library")).toBool()) {
            m_plugins.removeAt(i);
            break;
        }
        fillFromInspection(p, stored);
        if (p.name.isEmpty())
            p.name = QFileInfo(path).completeBaseName();
        if (p.enabled)
            load(p);
        break;
    }
    static QTimer* coalesce = nullptr;
    if (!coalesce) {
        coalesce = new QTimer(this);
        coalesce->setSingleShot(true);
        coalesce->setInterval(250);
        connect(coalesce, &QTimer::timeout, this, [this] {
            saveCache();
            emit changed();
        });
    }
    coalesce->start();
}

void PluginManager::waitForInspection()
{
    while (m_inspecting) {
        if (m_inspector.joinable())
            m_inspector.join();
        QCoreApplication::processEvents();
    }
    QCoreApplication::processEvents();
}

void PluginManager::shutdown()
{
    m_stopInspection = true;
    PdnBridge::abortAll();
    if (m_inspector.joinable())
        m_inspector.join();
    PdnBridge::shutdownAll();
}

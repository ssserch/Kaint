#include "app/Updater.h"

#include <QApplication>
#include <QCoreApplication>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

#ifdef Q_OS_UNIX
#include <csignal>
#include <unistd.h>
#endif

namespace Updater {

namespace {

// Los textos, en el contexto «Updater» de las traducciones. (1.3.2: lupdate solo los encuentra con
// tr(); con la función propia de antes no los leía y salían siempre en español.)
struct UpdaterText {
    Q_DECLARE_TR_FUNCTIONS(Updater)
};

// Cómo se actualiza esta copia de Kaint:
// · Source: el código de la versión nueva, compilado con CMake (Linux, FreeBSD, macOS).
// · AppImage: el AppImage nuevo en lugar del actual.
// · Installer: Windows, el instalador (setup.exe) o, en la versión portable, el .zip.
enum class Method { Source, AppImage, Installer };

Method method()
{
#ifdef Q_OS_WIN
    return Method::Installer;
#else
    return qEnvironmentVariableIsSet("APPIMAGE") ? Method::AppImage : Method::Source;
#endif
}

// 1.3.2: instalado con el paquete del sistema (el .pkg.tar.zst de Arch o el .deb de Debian y
// Ubuntu, que se publican con cada versión), se instala primero el paquete nuevo: no hace falta
// compilar nada. Si falla (o no hay paquete para este sistema), se compila como antes.
enum class Package { None, Pacman, Deb };

Package package()
{
#if defined(Q_OS_LINUX)
    if (method() != Method::Source)
        return Package::None;
    // Solo el Kaint del sistema (/usr/bin/kaint, el que instala el paquete): uno compilado en otra
    // carpeta seguiría igual después de instalar el paquete.
    if (QDir::cleanPath(QCoreApplication::applicationDirPath()) != QLatin1String("/usr/bin"))
        return Package::None;
    if (QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty())
        return Package::None;
    if (!QStandardPaths::findExecutable(QStringLiteral("pacman")).isEmpty())
        return Package::Pacman;
    if (!QStandardPaths::findExecutable(QStringLiteral("apt-get")).isEmpty()
        || !QStandardPaths::findExecutable(QStringLiteral("dpkg")).isEmpty())
        return Package::Deb;
#endif
    return Package::None;
}

bool canCompile()
{
    return !QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()
        && !QStandardPaths::findExecutable(QStringLiteral("cmake")).isEmpty();
}

// Windows: instalado con el instalador (al lado de bin\ queda su Uninstall.exe) o la versión
// portable (el .zip descomprimido en cualquier carpeta).
bool installedWithSetup()
{
    return QFileInfo::exists(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../Uninstall.exe")));
}

bool g_running = false;

// "v1.3.0" y "1.3.0" son la misma.
QString bare(QString v)
{
    while (!v.isEmpty() && !v.front().isDigit())
        v.remove(0, 1);
    return v;
}

// Los nombres de la arquitectura de este Kaint en los archivos publicados (x86_64, x64, amd64...).
QStringList archNames()
{
    const QString arch = QSysInfo::buildCpuArchitecture();
    if (arch == QLatin1String("arm64") || arch == QLatin1String("aarch64"))
        return {QStringLiteral("aarch64"), QStringLiteral("arm64")};
    return {QStringLiteral("x86_64"), QStringLiteral("x64"), QStringLiteral("amd64")};
}

bool nameHasArch(const QString& name, const QStringList& arches)
{
    for (const QString& a : arches) {
        // Como palabra entera: «x64» no debe encajar dentro de «x86_64» ni al revés.
        const QRegularExpression word(QStringLiteral("(^|[-_.])%1([-_.]|$)").arg(QRegularExpression::escape(a)),
                                      QRegularExpression::CaseInsensitiveOption);
        if (word.match(name).hasMatch())
            return true;
    }
    return false;
}

QString elapsedText(qint64 ms)
{
    const qint64 s = ms / 1000;
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

// El aviso «Actualizando». La X pregunta si de verdad se quiere cancelar (mientras se instala, ya
// no se puede: se avisa).
class Busy : public QDialog {
public:
    explicit Busy(QWidget* parent)
        : QDialog(parent, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint)
    {
        setWindowTitle(UpdaterText::tr("Actualizando"));
        setWindowModality(Qt::WindowModal);
        auto* layout = new QVBoxLayout(this);
        // El aviso se ajusta a lo que se ve: al ocultar el registro, vuelve a su alto (antes quedaba
        // el hueco).
        layout->setSizeConstraint(QLayout::SetMinAndMaxSize);
        title = new QLabel(this);
        QFont f = title->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 1.2);
        title->setFont(f);
        step = new QLabel(this);
        step->setWordWrap(true);
        step->setTextInteractionFlags(Qt::TextSelectableByMouse);
        bar = new QProgressBar(this);
        bar->setRange(0, 0);
        bar->setTextVisible(false);
        // Cuánto lleva y si sigue trabajando (un paso largo, como el sistema de complementos .NET, no
        // escribe nada en el registro hasta terminar).
        activity = new QLabel(this);
        activity->setWordWrap(true);
        QPalette pal = activity->palette();
        pal.setColor(QPalette::WindowText, pal.color(QPalette::PlaceholderText));
        activity->setPalette(pal);
        auto* show = new QPushButton(UpdaterText::tr("Ver el registro"), this);
        show->setCheckable(true);
        log = new QPlainTextEdit(this);
        log->setReadOnly(true);
        log->setMinimumSize(560, 240);
        log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        // Las rutas largas (sin espacios) también se parten: el registro se lee entero sin
        // desplazarse a la derecha.
        log->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        log->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        log->hide();
        connect(show, &QPushButton::toggled, this, [this](bool on) {
            log->setVisible(on);
            if (on)
                log->moveCursor(QTextCursor::End);
            // Con el registro, más ancho; sin él, como antes de abrirlo.
            QTimer::singleShot(0, this, [this] { adjustSize(); });
        });
        layout->addWidget(title);
        layout->addWidget(step);
        layout->addWidget(bar);
        auto* row = new QHBoxLayout;
        row->addWidget(activity, 1);
        row->addWidget(show, 0, Qt::AlignTop);
        layout->addLayout(row);
        layout->addWidget(log, 1);
        setMinimumWidth(460);
    }
    void reject() override { askCancel(); }

    QLabel* title = nullptr;
    QLabel* step = nullptr;
    QLabel* activity = nullptr;
    QProgressBar* bar = nullptr;
    QPlainTextEdit* log = nullptr;
    // Lo da Job: si se puede cancelar ahora y qué hacer al cancelar.
    std::function<bool()> canCancel;
    std::function<void()> onCancel;

protected:
    void closeEvent(QCloseEvent* e) override
    {
        e->ignore();
        askCancel();
    }

public:
    // La pregunta de cancelar, mientras está abierta (se cierra si la actualización termina antes).
    QPointer<QMessageBox> question;

private:
    void askCancel()
    {
        if (!onCancel || question)
            return;
        // Las preguntas van sobre la ventana de Kaint, no sobre este aviso: si la actualización
        // termina (o falla) mientras se pregunta, el aviso se borra.
        QPointer<Busy> self(this);
        QWidget* owner = parentWidget();
        if (canCancel && !canCancel()) {
            QMessageBox::information(owner, UpdaterText::tr("Actualizar Kaint"),
                                     UpdaterText::tr("Kaint se está instalando: ya no se puede cancelar. Espera a que termine."));
            return;
        }
        auto* box = new QMessageBox(QMessageBox::Question, UpdaterText::tr("Cancelar la actualización"),
                                    UpdaterText::tr("¿Quieres cancelar la actualización?"), QMessageBox::NoButton, owner);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setInformativeText(UpdaterText::tr("Kaint se quedará en la versión %1, como estaba, y se borrará lo descargado.")
                                    .arg(QStringLiteral(KAINT_VERSION)));
        QPushButton* stop = box->addButton(UpdaterText::tr("Cancelar la actualización"), QMessageBox::DestructiveRole);
        QPushButton* keep = box->addButton(UpdaterText::tr("Seguir actualizando"), QMessageBox::RejectRole);
        box->setDefaultButton(keep);
        box->setEscapeButton(keep);
        question = box;
        connect(box, &QMessageBox::buttonClicked, this, [self, stop](QAbstractButton* clicked) {
            // (Puede haber terminado mientras se preguntaba.)
            if (self && clicked == stop && self->onCancel && (!self->canCancel || self->canCancel()))
                QTimer::singleShot(0, self, [self] {
                    if (self && self->onCancel)
                        self->onCancel();
                });
        });
        box->open();
    }
};

// Mientras dura: tapa la ventana de gris y no deja cerrarla.
class Shade : public QWidget {
public:
    explicit Shade(QWidget* window)
        : QWidget(window)
        , m_window(window)
    {
        setAttribute(Qt::WA_NoSystemBackground);
        setStyleSheet(QStringLiteral("background: rgba(70, 70, 70, 150);"));
        setAttribute(Qt::WA_StyledBackground);
        setGeometry(window->rect());
        window->installEventFilter(this);
        show();
        raise();
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (o == m_window && e->type() == QEvent::Close) {
            e->ignore();
            return true;
        }
        if (o == m_window && e->type() == QEvent::Resize)
            setGeometry(m_window->rect());
        return QWidget::eventFilter(o, e);
    }

private:
    QWidget* m_window;
};

struct Asset {
    QString name;
    QUrl url;
    QByteArray sha256;
    bool isValid() const { return url.isValid() && !url.isEmpty(); }
};

struct Job : QObject {
    QPointer<QWidget> window;
    QString tag;
    QString log;
    Busy* busy = nullptr;
    Shade* shade = nullptr;
    QString source;
    QStringList temporary;
    QNetworkAccessManager* net = nullptr;
    QPointer<QProcess> process;
    QPointer<QNetworkReply> reply;
    bool cancelled = false;
    // Mientras se instala (o se cambia el ejecutable), cancelar dejaría Kaint a medias.
    bool installing = false;
    QJsonArray assets;
    bool assetsLoaded = false;

    // Cuánto lleva el paso y la última salida (para avisar si un paso largo no escribe nada).
    QElapsedTimer stepClock;
    QElapsedTimer quietClock;
    QTimer* ticker = nullptr;
    QString stepText;
    QString buildDir;
    int buildTotal = 0;

    void say(const QString& line)
    {
        log += line + QLatin1Char('\n');
        if (busy) {
            busy->log->appendPlainText(line);
            busy->step->setText(line);
        }
        stepText = line;
        stepClock.restart();
        quietClock.restart();
    }
    void output(const QString& text)
    {
        if (text.isEmpty())
            return;
        log += text;
        quietClock.restart();
        // «[12/218] …» (Ninja): la barra muestra cuánto falta.
        static const QRegularExpression progress(QStringLiteral("\\[(\\d+)/(\\d+)\\]"));
        QRegularExpressionMatchIterator it = progress.globalMatch(text);
        int done = -1, total = 0;
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            done = m.captured(1).toInt();
            total = m.captured(2).toInt();
        }
        if (busy && done >= 0 && total > 2) {
            buildTotal = total;
            busy->bar->setRange(0, total);
            busy->bar->setValue(std::max(busy->bar->value(), done));
        }
        if (busy) {
            busy->log->moveCursor(QTextCursor::End);
            busy->log->insertPlainText(text);
            busy->log->moveCursor(QTextCursor::End);
        }
    }

    // Una vez por segundo: el tiempo del paso y, si lleva un rato sin escribir, una señal de que
    // sigue trabajando. Ninja no escribe nada mientras corre un paso que usa la terminal (el sistema
    // de complementos .NET), aunque el resto siga compilando: los pasos terminados se cuentan en su
    // registro (.ninja_log).
    void tick()
    {
        if (!busy)
            return;
        QString text = UpdaterText::tr("Lleva %1").arg(elapsedText(stepClock.elapsed()));
        if (!buildDir.isEmpty()) {
            QFile ninjaLog(QDir(buildDir).filePath(QStringLiteral(".ninja_log")));
            if (ninjaLog.open(QIODevice::ReadOnly)) {
                int done = 0;
                const QByteArray all = ninjaLog.readAll();
                for (const QByteArray& line : all.split('\n'))
                    if (!line.isEmpty() && !line.startsWith('#'))
                        ++done;
                if (done > 0) {
                    if (buildTotal > 2) {
                        busy->bar->setRange(0, buildTotal);
                        busy->bar->setValue(std::clamp(std::max(busy->bar->value(), done), 0, buildTotal));
                    }
                    text += QStringLiteral(" · ") + UpdaterText::tr("%n pasos terminados", nullptr, done);
                }
            }
        }
        if (quietClock.elapsed() > 15000)
            text += QStringLiteral(" · ") + UpdaterText::tr("sigue trabajando (este paso no escribe nada hasta terminar)");
        busy->activity->setText(text);
    }

    // Una orden; al terminar bien, 'next'; si falla, 'failed' (por defecto, el aviso de error).
    void run(const QString& program, const QStringList& args, const QString& dir, std::function<void()> next,
             std::function<void(const QString&)> failed = {})
    {
        if (cancelled)
            return;
        say(QStringLiteral("$ %1 %2").arg(program, args.join(QLatin1Char(' '))));
        if (!failed)
            failed = [this](const QString& why) { fail(why); };
        auto* p = new QProcess(this);
        process = p;
        p->setProcessChannelMode(QProcess::MergedChannels);
        if (!dir.isEmpty())
            p->setWorkingDirectory(dir);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
        // Ninja: los pasos terminados (no los empezados) y sin colores.
        env.insert(QStringLiteral("NINJA_STATUS"), QStringLiteral("[%f/%t] "));
        env.insert(QStringLiteral("CLICOLOR_FORCE"), QStringLiteral("0"));
        // dotnet: sin la presentación de la primera vez ni la telemetría (escribe mucho y tarda).
        env.insert(QStringLiteral("DOTNET_NOLOGO"), QStringLiteral("1"));
        env.insert(QStringLiteral("DOTNET_SKIP_FIRST_TIME_EXPERIENCE"), QStringLiteral("1"));
        env.insert(QStringLiteral("DOTNET_CLI_TELEMETRY_OPTOUT"), QStringLiteral("1"));
        p->setProcessEnvironment(env);
#ifdef Q_OS_UNIX
        // Su propio grupo de procesos: al cancelar se paran también los que lance (ninja, el
        // compilador, dotnet).
        p->setChildProcessModifier([] { ::setpgid(0, 0); });
#endif
        connect(p, &QProcess::readyRead, this, [this, p] { output(QString::fromLocal8Bit(p->readAll())); });
        connect(p, &QProcess::errorOccurred, this, [this, p, program, failed](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart && !cancelled) {
                p->deleteLater();
                failed(UpdaterText::tr("No se pudo ejecutar %1.").arg(program));
            }
        });
        connect(p, &QProcess::finished, this, [this, p, next, failed](int code, QProcess::ExitStatus status) {
            output(QString::fromLocal8Bit(p->readAll()));
            p->deleteLater();
            if (cancelled)
                return;
            if (status != QProcess::NormalExit || code != 0)
                failed(UpdaterText::tr("La orden terminó con el código %1.").arg(code));
            else
                next();
        });
        p->start(program, args);
    }

    void stopProcess()
    {
        if (!process || process->state() == QProcess::NotRunning)
            return;
#ifdef Q_OS_UNIX
        const qint64 pid = process->processId();
        if (pid > 0)
            ::kill(-pid_t(pid), SIGTERM);
        if (!process->waitForFinished(4000) && pid > 0)
            ::kill(-pid_t(pid), SIGKILL);
#else
        QProcess::execute(QStringLiteral("taskkill"), {QStringLiteral("/T"), QStringLiteral("/F"), QStringLiteral("/PID"),
                                                       QString::number(process->processId())});
#endif
        process->kill();
        process->waitForFinished(2000);
    }

    void cleanUp()
    {
        if (!source.isEmpty())
            QDir(source).removeRecursively();
        source.clear();
        for (const QString& f : std::as_const(temporary)) {
            if (QFileInfo(f).isDir())
                QDir(f).removeRecursively();
            else
                QFile::remove(f);
        }
        temporary.clear();
    }

    void cancel()
    {
        if (cancelled || installing)
            return;
        cancelled = true;
        say(UpdaterText::tr("Cancelando…"));
        if (reply)
            reply->abort();
        stopProcess();
        cleanUp();
        QSettings s;
        s.remove(QStringLiteral("updater"));
        finish();
        QMessageBox::information(window, UpdaterText::tr("Actualizar Kaint"),
                                 UpdaterText::tr("Se canceló la actualización. Kaint sigue en la versión %1.").arg(QStringLiteral(KAINT_VERSION)));
        deleteLater();
    }

    void finish()
    {
        g_running = false;
        if (ticker)
            ticker->stop();
        if (busy) {
            if (busy->question)
                busy->question->close();
            busy->canCancel = [] { return false; };
            busy->hide();
            busy->deleteLater();
            busy = nullptr;
        }
        if (shade) {
            if (window)
                window->removeEventFilter(shade);
            shade->deleteLater();
            shade = nullptr;
        }
    }

    void fail(const QString& why)
    {
        if (cancelled)
            return;
        say(UpdaterText::tr("Error: %1").arg(why));
        cleanUp();
        QSettings s;
        s.remove(QStringLiteral("updater"));
        finish();
        QMessageBox box(QMessageBox::Critical, UpdaterText::tr("Actualizar Kaint"),
                        UpdaterText::tr("No se pudo actualizar Kaint a la versión %1.").arg(bare(tag)), QMessageBox::Ok, window);
        box.setInformativeText(why + QStringLiteral("\n\n") + UpdaterText::tr("Kaint sigue en la versión %1. El registro está en los detalles.")
                                                                  .arg(QStringLiteral(KAINT_VERSION)));
        box.setDetailedText(log.right(60000));
        box.exec();
        deleteLater();
    }

    // Bien: se guarda para el aviso de la versión nueva y se reinicia Kaint con 'program'.
    void restart(const QString& program, const QStringList& args = {})
    {
        QSettings s;
        s.setValue(QStringLiteral("updater/pending"), tag);
        s.setValue(QStringLiteral("updater/log"), log.right(60000));
        s.sync();
        finish();
        QProcess::startDetached(program, args);
        // (closeEvent ya no lo impide: pregunta por lo que haya sin guardar antes de empezar.)
        if (window)
            window->close();
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        deleteLater();
    }

    // --- Los archivos publicados de la versión ------------------------------------------------------

    void loadAssets(std::function<void()> next, std::function<void(const QString&)> failed)
    {
        if (assetsLoaded) {
            next();
            return;
        }
        if (!net)
            net = new QNetworkAccessManager(this);
        say(UpdaterText::tr("Buscando los archivos de la versión %1…").arg(bare(tag)));
        QNetworkRequest req(QUrl(QStringLiteral("https://api.github.com/repos/" KAINT_GITHUB "/releases/tags/%1").arg(tag)));
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Kaint/" KAINT_VERSION));
        req.setRawHeader("Accept", "application/vnd.github+json");
        req.setTransferTimeout(20000);
        QNetworkReply* r = net->get(req);
        reply = r;
        connect(r, &QNetworkReply::finished, this, [this, r, next, failed] {
            r->deleteLater();
            if (cancelled)
                return;
            if (r->error() != QNetworkReply::NoError) {
                failed(r->errorString());
                return;
            }
            assets = QJsonDocument::fromJson(r->readAll()).object().value(QLatin1String("assets")).toArray();
            assetsLoaded = true;
            next();
        });
    }

    Asset findAsset(const std::function<bool(const QString&)>& fits) const
    {
        for (const QJsonValue& v : assets) {
            const QJsonObject a = v.toObject();
            const QString n = a.value(QLatin1String("name")).toString();
            if (!fits(n))
                continue;
            Asset asset;
            asset.name = n;
            asset.url = QUrl(a.value(QLatin1String("browser_download_url")).toString());
            // GitHub da la suma SHA-256 de cada archivo («sha256:…»): se comprueba lo descargado.
            const QString digest = a.value(QLatin1String("digest")).toString();
            if (digest.startsWith(QLatin1String("sha256:"), Qt::CaseInsensitive))
                asset.sha256 = digest.mid(7).toLatin1().toLower();
            return asset;
        }
        return {};
    }

    // Descarga 'asset' a 'path' (comprobando su suma) y sigue con 'next'.
    void download(const Asset& asset, const QString& path, std::function<void()> next,
                  std::function<void(const QString&)> failed = {})
    {
        if (!failed)
            failed = [this](const QString& why) { fail(why); };
        if (!net)
            net = new QNetworkAccessManager(this);
        say(UpdaterText::tr("Descargando %1…").arg(asset.name));
        QNetworkRequest req(asset.url);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Kaint/" KAINT_VERSION));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply* r = net->get(req);
        reply = r;
        const QString name = asset.name;
        connect(r, &QNetworkReply::downloadProgress, this, [this, name](qint64 got, qint64 total) {
            if (!busy || total <= 0)
                return;
            busy->step->setText(UpdaterText::tr("Descargando %1… %2%").arg(name).arg(got * 100 / total));
            busy->bar->setRange(0, 1000);
            busy->bar->setValue(int(got * 1000 / total));
            quietClock.restart();
        });
        connect(r, &QNetworkReply::finished, this, [this, r, asset, path, next, failed] {
            r->deleteLater();
            if (cancelled)
                return;
            if (busy)
                busy->bar->setRange(0, 0);
            if (r->error() != QNetworkReply::NoError) {
                failed(r->errorString());
                return;
            }
            const QByteArray data = r->readAll();
            if (!asset.sha256.isEmpty()) {
                const QByteArray got = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
                if (got != asset.sha256) {
                    failed(UpdaterText::tr("%1 no es el archivo publicado (su suma SHA-256 no coincide).").arg(asset.name));
                    return;
                }
                say(UpdaterText::tr("Suma SHA-256 comprobada."));
            }
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
                failed(UpdaterText::tr("No se pudo guardar %1 (%2).").arg(QDir::toNativeSeparators(path), f.errorString()));
                return;
            }
            f.close();
            next();
        });
    }

    // --- Con el paquete del sistema (Arch, Debian) ----------------------------------------------------

    void fromPackage()
    {
        const Package kind = package();
        const QStringList arches = archNames();
        loadAssets(
            [this, kind, arches] {
                const Asset asset = findAsset([&](const QString& n) {
                    if (kind == Package::Pacman)
                        return n.startsWith(QLatin1String("kaint-")) && n.endsWith(QLatin1String(".pkg.tar.zst"))
                            && nameHasArch(n.chopped(int(qstrlen(".pkg.tar.zst"))), arches);
                    return n.startsWith(QLatin1String("kaint_")) && n.endsWith(QLatin1String(".deb"))
                        && nameHasArch(n.chopped(4), arches);
                });
                if (!asset.isValid()) {
                    packageFailed(UpdaterText::tr("La versión %1 no tiene un paquete para este sistema.").arg(bare(tag)));
                    return;
                }
                const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("kaint-update-pkg"));
                QDir(dir).removeRecursively();
                temporary << dir;
                const QString file = QDir(dir).filePath(asset.name);
                download(asset, file, [this, kind, file] {
                    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
                    say(UpdaterText::tr("Instalando el paquete (pide la contraseña de administrador)…"));
                    installing = true;
                    QStringList args;
                    if (kind == Package::Pacman) {
                        args << QStandardPaths::findExecutable(QStringLiteral("pacman")) << QStringLiteral("-U")
                             << QStringLiteral("--noconfirm") << file;
                    } else if (const QString apt = QStandardPaths::findExecutable(QStringLiteral("apt-get")); !apt.isEmpty()) {
                        // apt-get instala también lo que le falte (dpkg -i, no).
                        args << apt << QStringLiteral("install") << QStringLiteral("-y") << QStringLiteral("--allow-downgrades") << file;
                    } else {
                        args << QStandardPaths::findExecutable(QStringLiteral("dpkg")) << QStringLiteral("-i") << file;
                    }
                    run(pkexec, args, QString(),
                        [this] {
                            installing = false;
                            cleanUp();
                            say(UpdaterText::tr("Reiniciando Kaint…"));
                            restart(QCoreApplication::applicationFilePath());
                        },
                        [this](const QString& why) {
                            installing = false;
                            packageFailed(why);
                        });
                }, [this](const QString& why) { packageFailed(why); });
            },
            [this](const QString& why) { packageFailed(why); });
    }

    // Sin paquete (o si no se pudo instalar): se compila, si se puede.
    void packageFailed(const QString& why)
    {
        if (cancelled)
            return;
        say(UpdaterText::tr("No se pudo actualizar con el paquete: %1").arg(why));
        cleanUp();
        if (!canCompile()) {
            fail(why);
            return;
        }
        say(UpdaterText::tr("Se compilará desde el código."));
        fromSource();
    }

    // --- Desde el código ---------------------------------------------------------------------------

    void fromSource()
    {
        const QString git = QStandardPaths::findExecutable(QStringLiteral("git"));
        const QString cmake = QStandardPaths::findExecutable(QStringLiteral("cmake"));
        const QString appDir = QCoreApplication::applicationDirPath();
        // En la carpeta de Kaint (como un git clone ahí) o, si no se puede escribir, en una temporal.
        const QString base = QFileInfo(appDir).isWritable() ? appDir : QStandardPaths::writableLocation(QStandardPaths::TempLocation);
        source = QDir(base).filePath(QStringLiteral("kaint-update-src"));
        QDir(source).removeRecursively();
        const QString build = QDir(source).filePath(QStringLiteral("build"));
        // Instalado (…/bin/kaint): se instala en su prefijo. Si no (la carpeta de compilación), se
        // cambia el ejecutable.
        const bool installed = QFileInfo(appDir).fileName() == QLatin1String("bin");
        const QString prefix = QDir::cleanPath(appDir + QStringLiteral("/.."));
        say(UpdaterText::tr("Descargando el código de Kaint %1…").arg(bare(tag)));
        run(git, {QStringLiteral("clone"), QStringLiteral("--depth"), QStringLiteral("1"), QStringLiteral("--branch"), tag,
                  QStringLiteral("https://github.com/" KAINT_GITHUB ".git"), source},
            QString(), [=, this] {
                say(UpdaterText::tr("Preparando la compilación…"));
                QStringList configure{QStringLiteral("-S"), source, QStringLiteral("-B"), build, QStringLiteral("-DCMAKE_BUILD_TYPE=Release"),
                                      // (1.3.2) Los pasos largos (.NET, OpenD2D) sin bloquear la
                                      // salida de los demás: el registro sigue avanzando.
                                      QStringLiteral("-DKAINT_CONSOLE_STEPS=OFF"), QStringLiteral("--no-warn-unused-cli")};
                if (!QStandardPaths::findExecutable(QStringLiteral("ninja")).isEmpty())
                    configure << QStringLiteral("-G") << QStringLiteral("Ninja");
                if (installed)
                    configure << QStringLiteral("-DCMAKE_INSTALL_PREFIX=") + prefix;
                run(cmake, configure, QString(), [=, this] {
                    say(UpdaterText::tr("Compilando Kaint %1 (puede tardar varios minutos)…").arg(bare(tag)));
                    buildDir = build;
                    const int jobs = std::max(1, QThread::idealThreadCount());
                    QStringList args{QStringLiteral("--build"), build, QStringLiteral("--parallel"), QString::number(jobs)};
                    if (!installed)
                        args << QStringLiteral("--target") << QStringLiteral("kaint");
                    run(cmake, args, QString(), [=, this] {
                        buildDir.clear();
                        if (busy)
                            busy->bar->setRange(0, 0);
                        install(cmake, build, installed, prefix);
                    });
                });
            });
    }

    void install(const QString& cmake, const QString& build, bool installed, const QString& prefix)
    {
        say(UpdaterText::tr("Instalando…"));
        installing = true;
        auto done = [this] {
            installing = false;
            say(UpdaterText::tr("Borrando el código descargado…"));
            cleanUp();
            say(UpdaterText::tr("Reiniciando Kaint…"));
            restart(QCoreApplication::applicationFilePath());
        };
        auto failed = [this](const QString& why) {
            installing = false;
            fail(why);
        };
        if (installed) {
            const QStringList args{QStringLiteral("--install"), build, QStringLiteral("--prefix"), prefix};
            // Una carpeta del sistema (/usr, /usr/local): con permiso de administrador.
            const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
            if (!QFileInfo(prefix).isWritable() && !pkexec.isEmpty())
                run(pkexec, QStringList{cmake} + args, QString(), done, failed);
            else
                run(cmake, args, QString(), done, failed);
            return;
        }
        // El ejecutable de la carpeta de compilación: se aparta el actual y se copia el nuevo.
        const QString current = QCoreApplication::applicationFilePath();
        const QString built = QDir(build).filePath(QFileInfo(current).fileName());
        const QString old = current + QStringLiteral(".old");
        QFile::remove(old);
        if (!QFileInfo::exists(built) || !QFile::rename(current, old)) {
            failed(UpdaterText::tr("No se pudo cambiar el ejecutable de Kaint (%1).").arg(QDir::toNativeSeparators(current)));
            return;
        }
        if (!QFile::copy(built, current)) {
            QFile::rename(old, current);
            failed(UpdaterText::tr("No se pudo copiar el ejecutable nuevo."));
            return;
        }
        QFile::setPermissions(current, QFile::permissions(old));
        QFile::remove(old);
        done();
    }

    // --- AppImage e instalador o .zip de Windows ---------------------------------------------------

    void fromRelease()
    {
        loadAssets([this] { chooseRelease(); }, [this](const QString& why) { fail(why); });
    }

    void chooseRelease()
    {
        const QStringList arches = archNames();
        if (method() == Method::AppImage) {
            const QString current = QFileInfo(qEnvironmentVariable("APPIMAGE")).fileName();
            const bool avx2 = current.contains(QLatin1String("avx2"), Qt::CaseInsensitive);
            const Asset asset = findAsset([&](const QString& n) {
                return n.endsWith(QLatin1String(".AppImage")) && nameHasArch(n.chopped(int(qstrlen(".AppImage"))), arches)
                    && n.contains(QLatin1String("avx2"), Qt::CaseInsensitive) == avx2
                    && n.contains(QLatin1String("compat"), Qt::CaseInsensitive) == current.contains(QLatin1String("compat"), Qt::CaseInsensitive);
            });
            if (!asset.isValid()) {
                fail(UpdaterText::tr("La versión %1 no tiene un archivo para este sistema.").arg(bare(tag)));
                return;
            }
            const QString next = qEnvironmentVariable("APPIMAGE") + QStringLiteral(".new");
            temporary << next;
            download(asset, next, [this, asset, next] { replaceAppImage(asset, next); });
            return;
        }
        // Windows. El instalador se llama «Kaint-1.3.1-windows-x64-setup.exe» (antes se buscaba
        // «x86_64» y no se encontraba: «la versión no tiene un archivo para este sistema»).
        const auto isSetup = [&](const QString& n) {
            return n.endsWith(QLatin1String("-setup.exe"), Qt::CaseInsensitive) && n.contains(QLatin1String("windows"), Qt::CaseInsensitive)
                && nameHasArch(n.chopped(int(qstrlen("-setup.exe"))), arches);
        };
        const auto isZip = [&](const QString& n) {
            return n.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive) && n.contains(QLatin1String("windows"), Qt::CaseInsensitive)
                && !n.contains(QLatin1String("avx2"), Qt::CaseInsensitive) && nameHasArch(n.chopped(4), arches);
        };
        const QString temp = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("kaint-update"));
        // Instalado con el instalador: el instalador nuevo (instala en la misma carpeta). La versión
        // portable (o ARM64, que solo tiene .zip): el .zip, en la misma carpeta.
        if (installedWithSetup()) {
            if (const Asset setup = findAsset(isSetup); setup.isValid()) {
                const QString path = QDir(temp).filePath(setup.name);
                download(setup, path, [this, path] {
                    say(UpdaterText::tr("Abriendo el instalador…"));
                    restart(path);
                });
                return;
            }
        }
        const Asset zip = findAsset(isZip);
        if (!zip.isValid()) {
            fail(UpdaterText::tr("La versión %1 no tiene un archivo para este sistema.").arg(bare(tag)));
            return;
        }
        // La carpeta que tiene bin\kaint.exe (la «Kaint» del .zip).
        const QString root = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/.."));
        if (!QFileInfo(root).isWritable()) {
            fail(UpdaterText::tr("No se puede escribir en %1. Descarga el instalador de la versión nueva desde GitHub.").arg(QDir::toNativeSeparators(root)));
            return;
        }
        const QString path = QDir(temp).filePath(zip.name);
        temporary << path;
        download(zip, path, [this, path, root, temp] { replaceFromZip(path, root, temp); });
    }

    void replaceAppImage(const Asset& asset, const QString& next)
    {
        installing = true;
        // El nuevo, al lado del actual; luego se cambia uno por otro (en Linux se puede aunque esté
        // abierto).
        const QString current = qEnvironmentVariable("APPIMAGE");
        QFile::setPermissions(next, QFile::permissions(current) | QFile::ExeOwner | QFile::ExeUser | QFile::ExeGroup | QFile::ExeOther);
        // Con otro nombre (el de la versión): el nuevo se queda con el del archivo descargado.
        const QString target = QFileInfo(current).dir().filePath(asset.name);
        if (target != current && QFileInfo::exists(target))
            QFile::remove(target);
        if (!QFile::rename(next, target)) {
            installing = false;
            fail(UpdaterText::tr("No se pudo poner el AppImage nuevo en %1.").arg(QDir::toNativeSeparators(target)));
            return;
        }
        temporary.removeAll(next);
        if (target != current)
            QFile::remove(current);
        say(UpdaterText::tr("Reiniciando Kaint…"));
        restart(target);
    }

    // La versión portable de Windows: un programa no puede cambiar sus propios archivos mientras
    // está abierto. Un script de PowerShell espera a que Kaint se cierre, descomprime el .zip encima
    // de la carpeta de Kaint (sin borrar nada más de ella) y lo abre de nuevo. Mientras tanto muestra un
    // aviso pequeño: descomprimir puede llevar un minuto y, sin nada a la vista, parecía que Kaint no
    // volvía.
    void replaceFromZip(const QString& zip, const QString& root, const QString& temp)
    {
        installing = true;
        temporary.removeAll(zip);
        // Entre comillas simples. Para PowerShell también lo son las tipográficas (‘ ’ ‚ ‛): se duplican
        // todas, o una ruta o una traducción con «’» cortaría el texto.
        auto quote = [](QString s) {
            static const QRegularExpression quotes(QStringLiteral("(['\u2018\u2019\u201A\u201B])"));
            return QLatin1Char('\'') + s.replace(quotes, QStringLiteral("\\1\\1")) + QLatin1Char('\'');
        };
        const QString work = QDir(temp).filePath(QStringLiteral("unpacked"));
        const QString script = QDir(temp).filePath(QStringLiteral("update-kaint.ps1"));
        const QString exe = QDir(root).filePath(QStringLiteral("bin/kaint.exe"));
        QString ps;
        ps += QStringLiteral("$ErrorActionPreference = 'Stop'\r\n");
        ps += QStringLiteral("$zip = %1\r\n$root = %2\r\n$work = %3\r\n$exe = %4\r\n")
                  .arg(quote(QDir::toNativeSeparators(zip)), quote(QDir::toNativeSeparators(root)), quote(QDir::toNativeSeparators(work)),
                       quote(QDir::toNativeSeparators(exe)));
        ps += QStringLiteral("$title = %1\r\n$text = %2\r\n")
                  .arg(quote(UpdaterText::tr("Actualizar Kaint")),
                       quote(UpdaterText::tr("Kaint se está actualizando a la versión %1. Puede tardar un minuto o más y se abrirá "
                                             "solo al terminar: no lo abras mientras tanto.")
                                 .arg(bare(tag))));
        // El aviso, en su propio hilo (el script está ocupado). No se puede cerrar: se cierra solo al
        // terminar. Si no se puede mostrar, la actualización sigue igual.
        ps += QStringLiteral("$ui = [hashtable]::Synchronized(@{ Done = $false; Title = $title; Text = $text; Exe = $exe })\r\n"
                             "$notice = $null\r\n"
                             "try {\r\n"
                             "  $space = [runspacefactory]::CreateRunspace()\r\n"
                             "  $space.ApartmentState = 'STA'\r\n"
                             "  $space.ThreadOptions = 'ReuseThread'\r\n"
                             "  $space.Open()\r\n"
                             "  $space.SessionStateProxy.SetVariable('ui', $ui)\r\n"
                             "  $notice = [powershell]::Create()\r\n"
                             "  $notice.Runspace = $space\r\n"
                             "  [void]$notice.AddScript({\r\n"
                             "    Add-Type -AssemblyName System.Windows.Forms, System.Drawing\r\n"
                             "    [Windows.Forms.Application]::EnableVisualStyles()\r\n"
                             "    $form = New-Object Windows.Forms.Form\r\n"
                             "    $form.Text = $ui.Title\r\n"
                             "    $form.Font = [Drawing.SystemFonts]::MessageBoxFont\r\n"
                             "    $form.FormBorderStyle = 'FixedSingle'\r\n"
                             "    $form.ControlBox = $false\r\n"
                             "    $form.StartPosition = 'CenterScreen'\r\n"
                             "    try { $form.Icon = [Drawing.Icon]::ExtractAssociatedIcon($ui.Exe) } catch {}\r\n"
                             "    $label = New-Object Windows.Forms.Label\r\n"
                             "    $label.Text = $ui.Text\r\n"
                             "    $label.MaximumSize = New-Object Drawing.Size(400, 0)\r\n"
                             "    $label.AutoSize = $true\r\n"
                             "    $label.Location = New-Object Drawing.Point(16, 16)\r\n"
                             "    $form.Controls.Add($label)\r\n"
                             "    $bar = New-Object Windows.Forms.ProgressBar\r\n"
                             "    $bar.Style = 'Marquee'\r\n"
                             "    $bar.SetBounds(16, $label.Bottom + 14, 400, 18)\r\n"
                             "    $form.Controls.Add($bar)\r\n"
                             "    $form.ClientSize = New-Object Drawing.Size(432, ($bar.Bottom + 18))\r\n"
                             "    $timer = New-Object Windows.Forms.Timer\r\n"
                             "    $timer.Interval = 200\r\n"
                             "    $timer.Add_Tick({ if ($ui.Done) { $timer.Stop(); $form.Close() } })\r\n"
                             "    $timer.Start()\r\n"
                             "    [Windows.Forms.Application]::Run($form)\r\n"
                             "  })\r\n"
                             "  $shown = $notice.BeginInvoke()\r\n"
                             "} catch { $notice = $null }\r\n");
        ps += QStringLiteral("try { Wait-Process -Id %1 -Timeout 120 -ErrorAction SilentlyContinue } catch {}\r\n")
                  .arg(QCoreApplication::applicationPid());
        ps += QStringLiteral("Start-Sleep -Milliseconds 500\r\n");
        ps += QStringLiteral("try {\r\n"
                             "  if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }\r\n"
                             "  Expand-Archive -LiteralPath $zip -DestinationPath $work -Force\r\n"
                             "  $src = Join-Path $work 'Kaint'\r\n"
                             "  if (-not (Test-Path -LiteralPath (Join-Path $src 'bin\\kaint.exe'))) {\r\n"
                             "    $found = Get-ChildItem -LiteralPath $work -Recurse -Filter 'kaint.exe' | Select-Object -First 1\r\n"
                             "    if ($found) { $src = Split-Path -Parent (Split-Path -Parent $found.FullName) }\r\n"
                             "  }\r\n"
                             "  & robocopy $src $root /E /R:10 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null\r\n"
                             "} catch {}\r\n"
                             "finally {\r\n"
                             "  $kaint = Start-Process -FilePath $exe -PassThru\r\n"
                             "  try {\r\n"
                             "    for ($i = 0; $i -lt 75 -and -not $kaint.HasExited -and $kaint.MainWindowHandle -eq 0; $i++) {\r\n"
                             "      Start-Sleep -Milliseconds 200\r\n"
                             "      $kaint.Refresh()\r\n"
                             "    }\r\n"
                             "  } catch {}\r\n"
                             "  $ui.Done = $true\r\n"
                             "  try { if ($notice) { [void]$shown.AsyncWaitHandle.WaitOne(5000); $notice.Dispose() } } catch {}\r\n"
                             "  Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue\r\n"
                             "  Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue\r\n"
                             "}\r\n");
        QFile f(script);
        // Con la marca UTF-8 (BOM): sin ella, Windows PowerShell 5.1 lee el script en la página de códigos
        // del sistema y, con tildes en la ruta, la versión nueva acababa en otra carpeta («Ã±» por «ñ»).
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(QByteArrayLiteral("\xEF\xBB\xBF") + ps.toUtf8()) < 0) {
            installing = false;
            QFile::remove(zip);
            fail(UpdaterText::tr("No se pudo guardar %1 (%2).").arg(QDir::toNativeSeparators(script), f.errorString()));
            return;
        }
        f.close();
        say(UpdaterText::tr("Kaint se cerrará, se actualizará y se abrirá de nuevo…"));
        restart(QStringLiteral("powershell.exe"), {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                                                   QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"), QStringLiteral("-File"),
                                                   QDir::toNativeSeparators(script)});
    }
};

} // namespace

QString unavailableReason()
{
#ifndef KAINT_UPDATE_CHECK
    return UpdaterText::tr("Kaint se actualiza desde el gestor de software del sistema.");
#else
    if (method() != Method::Source || package() != Package::None)
        return {};
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty())
        return UpdaterText::tr("Para actualizar desde Kaint hace falta git.");
    if (QStandardPaths::findExecutable(QStringLiteral("cmake")).isEmpty())
        return UpdaterText::tr("Para actualizar desde Kaint hace falta CMake (y lo necesario para compilar Kaint).");
    return {};
#endif
}

QPushButton* makeButton(QWidget* parent)
{
    auto* b = new QPushButton(UpdaterText::tr("Actualizar ahora"), parent);
    b->setObjectName(QStringLiteral("UpdateNowButton"));
    // Morado (#2B007F) con el texto blanco, en todos los temas.
    b->setStyleSheet(QStringLiteral("QPushButton#UpdateNowButton { background: #2B007F; color: white; border: 1px solid #1d0057;"
                                    " border-radius: 4px; padding: 5px 14px; font-weight: bold; }"
                                    "QPushButton#UpdateNowButton:hover { background: #3a00a8; }"
                                    "QPushButton#UpdateNowButton:pressed { background: #21005f; }"
                                    "QPushButton#UpdateNowButton:disabled { background: #5d4d80; color: #d0c8e0; }"));
    const QString why = unavailableReason();
    if (!why.isEmpty()) {
        b->setEnabled(false);
        b->setToolTip(why);
    } else if (package() != Package::None) {
        b->setToolTip(UpdaterText::tr("Descarga el paquete de la versión nueva, lo instala y reinicia Kaint. Si no se puede, compila el código."));
    } else {
        b->setToolTip(method() == Method::Source
                          ? UpdaterText::tr("Descarga el código de la versión nueva, lo compila, lo instala, borra el código y reinicia Kaint.")
                          : UpdaterText::tr("Descarga la versión nueva, la instala y reinicia Kaint."));
    }
    return b;
}

bool running()
{
    return g_running;
}

void start(QWidget* window, const QString& tag)
{
    if (g_running || !window || tag.isEmpty() || !unavailableReason().isEmpty())
        return;
    g_running = true;
    auto* job = new Job;
    job->setParent(qApp);
    job->window = window;
    job->tag = tag;
    job->shade = new Shade(window);
    job->busy = new Busy(window);
    job->busy->title->setText(UpdaterText::tr("Actualizando Kaint a la versión %1").arg(bare(tag)));
    job->busy->canCancel = [job] { return !job->installing; };
    job->busy->onCancel = [job] { job->cancel(); };
    job->ticker = new QTimer(job);
    job->ticker->setInterval(1000);
    QObject::connect(job->ticker, &QTimer::timeout, job, [job] { job->tick(); });
    job->ticker->start();
    job->busy->show();
    job->say(UpdaterText::tr("Kaint %1 → %2 (%3)").arg(QStringLiteral(KAINT_VERSION), bare(tag), QSysInfo::prettyProductName()));
    if (method() != Method::Source)
        job->fromRelease();
    else if (package() != Package::None)
        job->fromPackage();
    else
        job->fromSource();
}

void reportPrevious(QWidget* window)
{
    QSettings s;
    const QString tag = s.value(QStringLiteral("updater/pending")).toString();
    if (tag.isEmpty())
        return;
    const QString log = s.value(QStringLiteral("updater/log")).toString();
    s.remove(QStringLiteral("updater"));
    const bool ok = bare(tag) == QStringLiteral(KAINT_VERSION);
    QMessageBox box(ok ? QMessageBox::Information : QMessageBox::Warning, UpdaterText::tr("Actualizar Kaint"),
                    ok ? UpdaterText::tr("Kaint se actualizó con éxito a la versión %1.").arg(bare(tag))
                       : UpdaterText::tr("La actualización a la versión %1 no terminó: sigues en la %2.").arg(bare(tag), QStringLiteral(KAINT_VERSION)),
                    QMessageBox::Ok, window);
    if (!log.isEmpty())
        box.setDetailedText(log);
    box.exec();
}

} // namespace Updater

#include "app/Updater.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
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
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

namespace Updater {

namespace {

QString trU(const char* text)
{
    return QCoreApplication::translate("Updater", text);
}

enum class Method { Source, AppImage, Installer };

Method method()
{
#ifdef Q_OS_WIN
    return Method::Installer;
#else
    return qEnvironmentVariableIsSet("APPIMAGE") ? Method::AppImage : Method::Source;
#endif
}

bool g_running = false;

// "v1.3.0" y "1.3.0" son la misma.
QString bare(QString v)
{
    while (!v.isEmpty() && !v.front().isDigit())
        v.remove(0, 1);
    return v;
}

// La ventana gris y el aviso «Actualizando», que no se pueden cerrar.
class Busy : public QDialog {
public:
    explicit Busy(QWidget* parent)
        : QDialog(parent, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint)
    {
        setWindowTitle(trU("Actualizando"));
        setWindowModality(Qt::WindowModal);
        auto* layout = new QVBoxLayout(this);
        title = new QLabel(this);
        QFont f = title->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 1.2);
        title->setFont(f);
        step = new QLabel(this);
        step->setWordWrap(true);
        auto* bar = new QProgressBar(this);
        bar->setRange(0, 0);
        bar->setTextVisible(false);
        auto* show = new QPushButton(trU("Ver el registro"), this);
        show->setCheckable(true);
        log = new QPlainTextEdit(this);
        log->setReadOnly(true);
        log->setMinimumSize(520, 220);
        log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        log->hide();
        connect(show, &QPushButton::toggled, log, &QWidget::setVisible);
        layout->addWidget(title);
        layout->addWidget(step);
        layout->addWidget(bar);
        auto* row = new QHBoxLayout;
        row->addStretch(1);
        row->addWidget(show);
        layout->addLayout(row);
        layout->addWidget(log, 1);
        setMinimumWidth(420);
    }
    void reject() override {}

    QLabel* title = nullptr;
    QLabel* step = nullptr;
    QPlainTextEdit* log = nullptr;

protected:
    void closeEvent(QCloseEvent* e) override { e->ignore(); }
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

struct Job : QObject {
    QPointer<QWidget> window;
    QString tag;
    QString log;
    Busy* busy = nullptr;
    Shade* shade = nullptr;
    QString source;
    QNetworkAccessManager* net = nullptr;

    void say(const QString& line)
    {
        log += line + QLatin1Char('\n');
        if (busy) {
            busy->log->appendPlainText(line);
            busy->step->setText(line);
        }
    }
    void output(const QString& text)
    {
        log += text;
        if (busy) {
            busy->log->moveCursor(QTextCursor::End);
            busy->log->insertPlainText(text);
            busy->log->moveCursor(QTextCursor::End);
        }
    }

    // Una orden; al terminar bien, 'next'.
    void run(const QString& program, const QStringList& args, const QString& dir, std::function<void()> next)
    {
        say(QStringLiteral("$ %1 %2").arg(program, args.join(QLatin1Char(' '))));
        auto* p = new QProcess(this);
        p->setProcessChannelMode(QProcess::MergedChannels);
        if (!dir.isEmpty())
            p->setWorkingDirectory(dir);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
        p->setProcessEnvironment(env);
        connect(p, &QProcess::readyRead, this, [this, p] { output(QString::fromLocal8Bit(p->readAll())); });
        connect(p, &QProcess::errorOccurred, this, [this, p, program](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                p->deleteLater();
                fail(trU("No se pudo ejecutar %1.").arg(program));
            }
        });
        connect(p, &QProcess::finished, this, [this, p, next](int code, QProcess::ExitStatus status) {
            output(QString::fromLocal8Bit(p->readAll()));
            p->deleteLater();
            if (status != QProcess::NormalExit || code != 0)
                fail(trU("La orden terminó con el código %1.").arg(code));
            else
                next();
        });
        p->start(program, args);
    }

    void finish()
    {
        g_running = false;
        if (busy) {
            busy->hide();
            busy->deleteLater();
        }
        if (shade)
            shade->deleteLater();
    }

    void fail(const QString& why)
    {
        say(trU("Error: %1").arg(why));
        if (!source.isEmpty())
            QDir(source).removeRecursively();
        QSettings s;
        s.remove(QStringLiteral("updater"));
        finish();
        QMessageBox box(QMessageBox::Critical, trU("Actualizar Kaint"),
                        trU("No se pudo actualizar Kaint a la versión %1.").arg(bare(tag)), QMessageBox::Ok, window);
        box.setInformativeText(why + QStringLiteral("\n\n") + trU("Kaint sigue en la versión %1. El registro está en los detalles.")
                                                                  .arg(QStringLiteral(KAINT_VERSION)));
        box.setDetailedText(log.right(60000));
        box.exec();
        deleteLater();
    }

    // Bien: se guarda para el aviso de la versión nueva y se reinicia Kaint con 'program'.
    void restart(const QString& program)
    {
        QSettings s;
        s.setValue(QStringLiteral("updater/pending"), tag);
        s.setValue(QStringLiteral("updater/log"), log.right(60000));
        s.sync();
        finish();
        if (window)
            window->removeEventFilter(shade);
        QProcess::startDetached(program, {});
        // (closeEvent ya no lo impide: pregunta por lo que haya sin guardar antes de empezar.)
        if (window)
            window->close();
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        deleteLater();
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
        say(trU("Descargando el código de Kaint %1…").arg(bare(tag)));
        run(git, {QStringLiteral("clone"), QStringLiteral("--depth"), QStringLiteral("1"), QStringLiteral("--branch"), tag,
                  QStringLiteral("https://github.com/" KAINT_GITHUB ".git"), source},
            QString(), [=, this] {
                say(trU("Preparando la compilación…"));
                QStringList configure{QStringLiteral("-S"), source, QStringLiteral("-B"), build, QStringLiteral("-DCMAKE_BUILD_TYPE=Release")};
                if (!QStandardPaths::findExecutable(QStringLiteral("ninja")).isEmpty())
                    configure << QStringLiteral("-G") << QStringLiteral("Ninja");
                if (installed)
                    configure << QStringLiteral("-DCMAKE_INSTALL_PREFIX=") + prefix;
                run(cmake, configure, QString(), [=, this] {
                    say(trU("Compilando Kaint %1 (puede tardar varios minutos)…").arg(bare(tag)));
                    const int jobs = std::max(1, QThread::idealThreadCount());
                    QStringList args{QStringLiteral("--build"), build, QStringLiteral("--parallel"), QString::number(jobs)};
                    if (!installed)
                        args << QStringLiteral("--target") << QStringLiteral("kaint");
                    run(cmake, args, QString(), [=, this] { install(cmake, build, installed, prefix); });
                });
            });
    }

    void install(const QString& cmake, const QString& build, bool installed, const QString& prefix)
    {
        say(trU("Instalando…"));
        auto done = [this] {
            say(trU("Borrando el código descargado…"));
            QDir(source).removeRecursively();
            source.clear();
            say(trU("Reiniciando Kaint…"));
            restart(QCoreApplication::applicationFilePath());
        };
        if (installed) {
            const QStringList args{QStringLiteral("--install"), build, QStringLiteral("--prefix"), prefix};
            // Una carpeta del sistema (/usr, /usr/local): con permiso de administrador.
            const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
            if (!QFileInfo(prefix).isWritable() && !pkexec.isEmpty())
                run(pkexec, QStringList{cmake} + args, QString(), done);
            else
                run(cmake, args, QString(), done);
            return;
        }
        // El ejecutable de la carpeta de compilación: se aparta el actual y se copia el nuevo.
        const QString current = QCoreApplication::applicationFilePath();
        const QString built = QDir(build).filePath(QFileInfo(current).fileName());
        const QString old = current + QStringLiteral(".old");
        QFile::remove(old);
        if (!QFileInfo::exists(built) || !QFile::rename(current, old)) {
            fail(trU("No se pudo cambiar el ejecutable de Kaint (%1).").arg(QDir::toNativeSeparators(current)));
            return;
        }
        if (!QFile::copy(built, current)) {
            QFile::rename(old, current);
            fail(trU("No se pudo copiar el ejecutable nuevo."));
            return;
        }
        QFile::setPermissions(current, QFile::permissions(old));
        QFile::remove(old);
        done();
    }

    // --- AppImage e instalador de Windows ----------------------------------------------------------

    void fromRelease()
    {
        net = new QNetworkAccessManager(this);
        say(trU("Buscando los archivos de la versión %1…").arg(bare(tag)));
        QNetworkRequest req(QUrl(QStringLiteral("https://api.github.com/repos/" KAINT_GITHUB "/releases/tags/%1").arg(tag)));
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Kaint/" KAINT_VERSION));
        req.setRawHeader("Accept", "application/vnd.github+json");
        req.setTransferTimeout(20000);
        QNetworkReply* reply = net->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                fail(reply->errorString());
                return;
            }
            const bool appImage = method() == Method::AppImage;
            QString arch = QSysInfo::currentCpuArchitecture();
            if (arch == QLatin1String("arm64"))
                arch = QStringLiteral("aarch64");
            const QString current = QFileInfo(qEnvironmentVariable("APPIMAGE")).fileName();
            const bool avx2 = current.contains(QLatin1String("avx2"), Qt::CaseInsensitive);
            QUrl url;
            QString name;
            for (const QJsonValue& v : QJsonDocument::fromJson(reply->readAll()).object().value(QLatin1String("assets")).toArray()) {
                const QJsonObject a = v.toObject();
                const QString n = a.value(QLatin1String("name")).toString();
                const bool fits = appImage ? n.endsWith(QLatin1String(".AppImage")) && n.contains(arch)
                                                 && n.contains(QLatin1String("avx2"), Qt::CaseInsensitive) == avx2
                                           : n.endsWith(QLatin1String("setup.exe"), Qt::CaseInsensitive)
                                                 && n.contains(arch == QLatin1String("aarch64") ? QStringLiteral("arm64") : QStringLiteral("x86_64"));
                if (fits) {
                    url = QUrl(a.value(QLatin1String("browser_download_url")).toString());
                    name = n;
                    break;
                }
            }
            if (!url.isValid() || url.isEmpty()) {
                fail(trU("La versión %1 no tiene un archivo para este sistema.").arg(bare(tag)));
                return;
            }
            download(url, name);
        });
    }

    void download(const QUrl& url, const QString& name)
    {
        say(trU("Descargando %1…").arg(name));
        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Kaint/" KAINT_VERSION));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply* reply = net->get(req);
        connect(reply, &QNetworkReply::downloadProgress, this, [this, name](qint64 got, qint64 total) {
            if (busy && total > 0)
                busy->step->setText(trU("Descargando %1… %2%").arg(name).arg(got * 100 / total));
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, name] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                fail(reply->errorString());
                return;
            }
            const QByteArray data = reply->readAll();
            if (method() == Method::AppImage) {
                // El nuevo, al lado del actual; luego se cambia uno por otro (en Linux se puede
                // aunque esté abierto).
                const QString current = qEnvironmentVariable("APPIMAGE");
                const QString next = current + QStringLiteral(".new");
                QFile f(next);
                if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
                    fail(trU("No se pudo guardar %1 (%2).").arg(QDir::toNativeSeparators(next), f.errorString()));
                    return;
                }
                f.close();
                f.setPermissions(QFile::permissions(current) | QFile::ExeOwner | QFile::ExeUser | QFile::ExeGroup | QFile::ExeOther);
                // Con otro nombre (el de la versión): el nuevo se queda con el del archivo descargado.
                const QString target = QFileInfo(current).dir().filePath(name);
                if (target != current && QFileInfo::exists(target))
                    QFile::remove(target);
                if (!QFile::rename(next, target)) {
                    QFile::remove(next);
                    fail(trU("No se pudo poner el AppImage nuevo en %1.").arg(QDir::toNativeSeparators(target)));
                    return;
                }
                if (target != current)
                    QFile::remove(current);
                say(trU("Reiniciando Kaint…"));
                restart(target);
                return;
            }
            // Windows: el instalador, en la carpeta temporal; Kaint se cierra para que instale.
            const QString setup = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(name);
            QFile f(setup);
            if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
                fail(trU("No se pudo guardar %1 (%2).").arg(QDir::toNativeSeparators(setup), f.errorString()));
                return;
            }
            f.close();
            say(trU("Abriendo el instalador…"));
            restart(setup);
        });
    }
};

} // namespace

QString unavailableReason()
{
#ifndef KAINT_UPDATE_CHECK
    return trU("Kaint se actualiza desde el gestor de software del sistema.");
#else
    if (method() != Method::Source)
        return {};
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty())
        return trU("Para actualizar desde Kaint hace falta git.");
    if (QStandardPaths::findExecutable(QStringLiteral("cmake")).isEmpty())
        return trU("Para actualizar desde Kaint hace falta CMake (y lo necesario para compilar Kaint).");
    return {};
#endif
}

QPushButton* makeButton(QWidget* parent)
{
    auto* b = new QPushButton(trU("Actualizar ahora"), parent);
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
    } else {
        b->setToolTip(method() == Method::Source
                          ? trU("Descarga el código de la versión nueva, lo compila, lo instala, borra el código y reinicia Kaint.")
                          : trU("Descarga la versión nueva, la instala y reinicia Kaint."));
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
    job->busy->title->setText(trU("Actualizando Kaint a la versión %1").arg(bare(tag)));
    job->busy->show();
    job->say(trU("Kaint %1 → %2 (%3)").arg(QStringLiteral(KAINT_VERSION), bare(tag), QSysInfo::prettyProductName()));
    if (method() == Method::Source)
        job->fromSource();
    else
        job->fromRelease();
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
    QMessageBox box(ok ? QMessageBox::Information : QMessageBox::Warning, trU("Actualizar Kaint"),
                    ok ? trU("Kaint se actualizó con éxito a la versión %1.").arg(bare(tag))
                       : trU("La actualización a la versión %1 no terminó: sigues en la %2.").arg(bare(tag), QStringLiteral(KAINT_VERSION)),
                    QMessageBox::Ok, window);
    if (!log.isEmpty())
        box.setDetailedText(log);
    box.exec();
}

} // namespace Updater

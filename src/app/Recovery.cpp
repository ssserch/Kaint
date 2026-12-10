#include "app/Recovery.h"

#include "app/tools/TextTool.h"
#include "core/Document.h"
#include "core/Ora.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSet>
#include <QStandardPaths>
#include <QUndoStack>

#include <memory>
#include <mutex>
#include <thread>

namespace Recovery {

namespace {

QString g_root;
std::unique_ptr<QLockFile> g_lock;
// La copia se escribe en otro hilo (comprimir todas las capas en PNG tardaba lo bastante como para
// congelar la ventana cada pocos minutos, sobre todo en Windows). Uno solo a la vez.
std::thread g_writer;
std::mutex g_writerMutex;
bool g_writing = false;

void joinWriter()
{
    if (g_writer.joinable())
        g_writer.join();
}

// Lo que identifica el estado del historial de una imagen: si no cambió desde la última copia, no
// se vuelve a escribir.
QString historyStamp(const Document* doc)
{
    const QUndoStack* undo = doc->undoStack();
    const int index = undo->index();
    const void* top = index > 0 ? static_cast<const void*>(undo->command(index - 1)) : nullptr;
    return QStringLiteral("%1:%2:%3").arg(index).arg(undo->count()).arg(quintptr(top), 0, 16);
}

QString sessionDir(qint64 pid)
{
    return rootDir() + QLatin1Char('/') + QString::number(pid);
}

QString lockPath(const QString& dir)
{
    return dir + QStringLiteral("/session.lock");
}

// Mientras Kaint está abierto, su carpeta tiene un bloqueo; si se cierra de golpe, QLockFile lo
// da por abandonado (en Linux y en Windows).
bool sessionAlive(const QString& dir)
{
    if (g_lock && g_lock->isLocked() && lockPath(dir) == lockPath(sessionDir(QCoreApplication::applicationPid())))
        return true;
    QLockFile lock(lockPath(dir));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return true;
    lock.unlock();
    return false;
}

} // namespace

QString rootDir()
{
    if (!g_root.isEmpty())
        return g_root;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Recovery");
}

void setRootForTesting(const QString& dir)
{
    g_root = dir;
}

void save(const QList<Document*>& docs)
{
    {
        // Si la anterior todavía se está escribiendo, se deja para la próxima vez.
        std::lock_guard lock(g_writerMutex);
        if (g_writing)
            return;
    }
    joinWriter();
    const QString dir = sessionDir(QCoreApplication::applicationPid());
    QDir().mkpath(dir);
    if (!g_lock || !g_lock->isLocked()) {
        g_lock = std::make_unique<QLockFile>(lockPath(dir));
        g_lock->tryLock(0);
    }
    struct Job {
        std::unique_ptr<Document> doc;
        QString base;
        QByteArray meta;
    };
    std::vector<Job> jobs;
    QSet<QString> kept{QStringLiteral("session")};
    for (Document* doc : docs) {
        if (!doc || !doc->isModified())
            continue;
        // Número fijo por documento aunque cambie el orden de las pestañas.
        static int nextId = 1;
        if (!doc->property("kaintRecoveryId").isValid())
            doc->setProperty("kaintRecoveryId", nextId++);
        const QString base = QStringLiteral("%1/%2").arg(dir).arg(doc->property("kaintRecoveryId").toInt());
        kept << QFileInfo(base).fileName();
        const QString stamp = historyStamp(doc);
        if (doc->property("kaintRecoveryStamp").toString() == stamp && QFile::exists(base + QStringLiteral(".ora")))
            continue;
        doc->setProperty("kaintRecoveryStamp", stamp);
        TextTool::storeTexts(doc);
        jobs.push_back({doc->snapshot(), base,
                        QJsonDocument(QJsonObject{{QStringLiteral("path"), doc->filePath()},
                                                  {QStringLiteral("name"), doc->displayName()}})
                            .toJson(QJsonDocument::Compact)});
    }
    {
        std::lock_guard lock(g_writerMutex);
        g_writing = true;
    }
    g_writer = std::thread([jobs = std::move(jobs), kept, dir]() mutable {
        for (Job& job : jobs) {
            QString error;
            if (!Ora::save(job.doc.get(), job.base + QStringLiteral(".part"), &error))
                continue;
            QFile::remove(job.base + QStringLiteral(".ora"));
            QFile::rename(job.base + QStringLiteral(".part"), job.base + QStringLiteral(".ora"));
            QFile meta(job.base + QStringLiteral(".json"));
            if (meta.open(QIODevice::WriteOnly | QIODevice::Truncate))
                meta.write(job.meta);
            job.doc.reset();
        }
        for (const QFileInfo& f : QDir(dir).entryInfoList(QDir::Files))
            if (!kept.contains(f.completeBaseName()))
                QFile::remove(f.absoluteFilePath());
        std::lock_guard lock(g_writerMutex);
        g_writing = false;
    });
}

void wait()
{
    joinWriter();
}

void clear()
{
    joinWriter();
    if (g_lock)
        g_lock->unlock();
    g_lock.reset();
    QDir(sessionDir(QCoreApplication::applicationPid())).removeRecursively();
}

QList<Entry> orphaned()
{
    QList<Entry> entries;
    for (const QFileInfo& session : QDir(rootDir()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        session.fileName().toLongLong(&ok);
        if (!ok || sessionAlive(session.absoluteFilePath()))
            continue;
        for (const QFileInfo& f : QDir(session.absoluteFilePath()).entryInfoList({QStringLiteral("*.ora")}, QDir::Files)) {
            Entry e;
            e.file = f.absoluteFilePath();
            QFile meta(f.absolutePath() + QLatin1Char('/') + f.completeBaseName() + QStringLiteral(".json"));
            if (meta.open(QIODevice::ReadOnly)) {
                const QJsonObject o = QJsonDocument::fromJson(meta.readAll()).object();
                e.originalPath = o.value(QStringLiteral("path")).toString();
                e.name = o.value(QStringLiteral("name")).toString();
            }
            if (e.name.isEmpty())
                e.name = f.fileName();
            entries.append(e);
        }
    }
    return entries;
}

void discard(const QList<Entry>& entries)
{
    QSet<QString> dirs;
    for (const Entry& e : entries) {
        const QFileInfo f(e.file);
        QFile::remove(e.file);
        QFile::remove(f.absolutePath() + QLatin1Char('/') + f.completeBaseName() + QStringLiteral(".json"));
        dirs << f.absolutePath();
    }
    for (const QString& dir : dirs)
        if (QDir(dir).isEmpty())
            QDir().rmdir(dir);
}

} // namespace Recovery

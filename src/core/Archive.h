#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <utility>

// Archivos comprimidos con imágenes: abrir un ZIP, un tar o un tar.gz (eligiendo qué imágenes) y
// guardar varias imágenes en uno («Guardar todos» en un ZIP o un tar.gz).
namespace Archive {

enum class Kind { None, Zip, Tar, TarGz };

// Por la extensión: .zip, .tar, .tar.gz, .tgz (los .ora, .kra... son ZIP pero no cuentan).
Kind kindOf(const QString& path);
inline bool isArchive(const QString& path) { return kindOf(path) != Kind::None; }
// La extensión con que se guarda ("zip", "tar.gz"...).
QString suffixOf(Kind kind);

struct Entry {
    QString name;  // ruta dentro del archivo ("fotos/a.png")
    qint64 size = 0;
};

// Las entradas (solo archivos, sin carpetas ni los de __MACOSX).
bool list(const QString& path, QList<Entry>* entries, QString* error);
// El contenido de las entradas pedidas (nombre -> bytes).
bool extract(const QString& path, const QStringList& names, QHash<QString, QByteArray>* out, QString* error);

using Files = QList<std::pair<QString, QByteArray>>;
QByteArray write(Kind kind, const Files& files);

QByteArray gzip(const QByteArray& data);
// Vacío si no es gzip o está dañado (o pasa de 'maxSize').
QByteArray gunzip(const QByteArray& data, qint64 maxSize = 2LL * 1024 * 1024 * 1024);

} // namespace Archive

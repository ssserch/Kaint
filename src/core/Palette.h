#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

// Paletas de 96 colores en el formato de texto de Paint.NET: un color por línea en hexadecimal
// aarrggbb y comentarios que empiezan por ';'.
namespace Palette {

constexpr int kColorCount = 96;

QList<QColor> defaultColors();
// Paletas de muestra del menú de paletas: el arcoíris (16 tonos con 6 luminosidades) y la pequeña
// (los 32 primeros colores de la predeterminada y el resto en blanco).
QList<QColor> rainbowColors();
QList<QColor> smallColors();
QList<QColor> parse(const QString& text);
QString serialize(const QList<QColor>& colors);

// Por la extensión (o la firma): .txt de Paint.NET, .gpl de GIMP, .aco y .act de Photoshop y .ase
// (Adobe Swatch Exchange). Las que no son .txt no guardan la transparencia.
QList<QColor> load(const QString& path, QString* error = nullptr);
bool save(const QList<QColor>& colors, const QString& path, QString* error = nullptr);
QList<QColor> decode(const QByteArray& data, const QString& suffix);
QByteArray encode(const QList<QColor>& colors, const QString& suffix);
// Filtros de los diálogos de abrir y guardar.
QString openFilter();
QString saveFilter();

// Carpeta de paletas del usuario (~/.local/share/Kaint/Palettes).
QString userFolder();
QStringList available();

} // namespace Palette

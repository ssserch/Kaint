#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

// Formatos de imagen con el programa FFmpeg (el que va junto a Kaint en Windows o el del PATH),
// cuando ni Qt, ni los códecs propios (ModernFormats), ni los de Windows (WIC) pueden: AVIF y HEIC
// en un Windows sin las extensiones de Microsoft Store, JPEG XL en Windows 10, OpenEXR y JPEG 2000
// sin kimageformats... Paint.NET trae AVIF y JPEG XL de serie; así Kaint también.
// Leer: "avif", "heic", "jxl", "exr", "jp2". Escribir: "avif", "jxl", "exr", "jp2" (HEIC no: FFmpeg
// no lo escribe). Las extensiones van sin punto y unificadas, como las de ImageIO.
namespace FfmpegImage {

// La ruta de ffmpeg (junto a Kaint o en el PATH); vacía si no hay.
QString executable();

// Si este FFmpeg tiene lo necesario (lo pregunta una vez y lo recuerda).
bool canRead(const QString& suffix);
bool canWrite(const QString& suffix);

// La primera imagen del archivo (ARGB32 de alfa directo) o nula, con el porqué en 'error'.
QImage decode(const QString& suffix, const QByteArray& data, QString* error);
// 'quality' de 0 a 100 (AVIF y JPEG XL; con 100, sin pérdida o la máxima calidad). OpenEXR (en media
// precisión) y JPEG 2000 se guardan sin pérdida.
QByteArray encode(const QString& suffix, const QImage& image, int quality, QString* error);

} // namespace FfmpegImage

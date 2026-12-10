#pragma once

// Los formatos de los complementos de archivo de GIMP que Kaint no tenía, leídos y escritos por
// Kaint (sin bibliotecas): Sun Raster, X Window Dump, Alias PIX, pincel y patrón de GIMP, KISS CEL,
// MacPaint, cursor de X11, DCX (PCX de varias páginas), cursor animado de Windows (todos sus
// fotogramas), código C, cabecera C, tabla HTML, PostScript y (solo para guardar) DICOM.

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QString>

// Sun Raster (.ras, .sun, .im1, .im8, .im24, .im32, .rs): se leen 1, 8 (con o sin mapa de colores),
// 24 y 32 bits, con o sin RLE; se escribe con RLE, de 24 bits o de 32 con transparencia.
namespace SunRaster {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace SunRaster

// X Window Dump (.xwd), el volcado de xwd: ZPixmap de 1 a 32 bits (con máscaras o mapa de colores);
// se escribe de 24 bits en 32 (sin transparencia).
namespace Xwd {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace Xwd

// Alias/Wavefront PIX (.pix, .matte, .mask, .alpha, .als): RGB con RLE (y las máscaras, en grises).
namespace AliasPix {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace AliasPix

// Pincel de GIMP (.gbr): en grises (la máscara: lo negro pinta) o en color con transparencia.
namespace GimpBrush {
QByteArray encode(const QImage& image, const QString& name);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace GimpBrush

// Patrón de GIMP (.pat): grises o RGB, con o sin transparencia.
namespace GimpPattern {
QByteArray encode(const QImage& image, const QString& name);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace GimpPattern

// KISS CEL (.cel, de los muñecos de papel KiSS): 4 y 8 bits (en grises, sin su paleta .kcf) y 32
// bits con transparencia (como se escribe).
namespace KissCel {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace KissCel

// MacPaint (.mac, .pntg): 576 × 720 en blanco y negro. Al guardar, lo de fuera se recorta y los
// grises se tramean.
namespace MacPaint {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace MacPaint

// Cursor de X11 (.xmc, Xcursor): varias imágenes (tamaños o fotogramas, con su duración).
namespace XCursor {
QByteArray encode(const QList<QImage>& frames, const QList<int>& delays, QString* error = nullptr);
QList<QImage> decode(const QByteArray& data, QList<int>* delays, QString* error = nullptr);
} // namespace XCursor

// DCX: varias páginas PCX en un archivo (los faxes de antes).
namespace Dcx {
QByteArray encode(const QList<QImage>& pages);
QList<QImage> decode(const QByteArray& data, QString* error = nullptr);
} // namespace Dcx

// Cursor animado de Windows (.ani): cada paso (con su orden y su duración) es un fotograma.
namespace Ani {
QByteArray encode(const QList<QImage>& frames, const QList<int>& delays, QString* error = nullptr);
QList<QImage> decode(const QByteArray& data, QList<int>* delays, QString* error = nullptr);
} // namespace Ani

// La imagen como código C (.c, un struct con los píxeles RGB o RGBA), como cabecera C (.h, los
// píxeles RGB en texto con su macro HEADER_PIXEL), como tabla HTML (.html, una celda por píxel,
// juntando las del mismo color), como PostScript (.ps y .eps, a su resolución) y, solo para
// guardar, como DICOM (.dcm, una captura secundaria RGB).
//
// Se leen los que escriben Kaint y GIMP: el código C con o sin macros, con RLE, comentario y en
// RGB565; la cabecera, en RGB o indexada; cualquier tabla HTML (con colspan y rowspan, y el color
// en bgcolor o en el estilo); el PostScript, con Ghostscript si está instalado (cada página, una
// imagen) y, si no, la imagen que lleva dentro (image o colorimage en hexadecimal o ASCII85 con
// RunLength), que es lo que escriben Kaint y GIMP.
namespace CSource {
QByteArray encode(const QImage& image, const QString& name);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace CSource
namespace CHeader {
QByteArray encode(const QImage& image, const QString& name);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace CHeader
namespace HtmlTable {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
} // namespace HtmlTable
namespace PostScript {
QByteArray encode(const QImage& image, bool eps);
QList<QImage> decode(const QByteArray& data, QString* error = nullptr);
} // namespace PostScript
namespace DicomExport {
QByteArray encode(const QImage& image);
}

#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

// Más formatos que Kaint lee y escribe por su cuenta (los de photocraft que le faltaban): de cine
// (DPX y Cineon), de astronomía (FITS), de alto rango (PFM y Radiance HDR), de Amiga (IFF ILBM) y
// de medicina (DICOM, solo lectura). Los mismos que en la web (KaintHTML/js/core/MoreFormats.js).

// DPX (SMPTE 268M): se escribe RGB de 10 bits (el habitual) o RGBA de 8 si hay transparencia; se
// leen los de 8, 10 y 16 bits, RGB, RGBA y grises, en los dos órdenes de bytes.
namespace Dpx {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// Cineon (Kodak): RGB de 10 bits empaquetado (como lo escriben los escáneres de película).
namespace Cineon {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// FITS: se escribe con 8 bits por canal (tres planos de color, o uno en grises); se leen los de 8,
// 16 y 32 bits y los de coma flotante (ajustados del mínimo al máximo, como los visores de
// astronomía).
namespace Fits {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// PFM (Portable Float Map): coma flotante lineal (se pasa de sRGB a lineal al escribir y al revés al
// leer, como el HDR).
namespace Pfm {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// Radiance HDR (RGBE), con la compresión RLE de líneas nuevas al leer y escribir.
namespace Hdr {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// IFF de Amiga: ILBM de 24 bits comprimido (ByteRun1) al escribir; se leen ILBM de 1 a 8 planos con
// paleta (también EHB), de 24 y 32 bits, y PBM (de Deluxe Paint).
namespace Iff {
QByteArray encode(const QImage& image);
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// DICOM (imágenes médicas): sin comprimir (implícito o explícito, en los dos órdenes) o con JPEG
// básico; en grises (con la ventana del archivo) o en color. El primer fotograma.
namespace Dicom {
QImage decode(const QByteArray& data, QString* error = nullptr);
}

// PDF de una página con la imagen (a 'dpi' puntos por pulgada).
namespace PdfExport {
QByteArray encode(const QImage& image, int dpi = 96);
}

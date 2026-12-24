#pragma once
#include <functional>

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

#include "core/Gif.h"

class Document;

class QMimeData;

namespace ImageIO {

// La imagen de lo copiado o arrastrado: el PNG si lo trae (Kaint, Paint.NET, los navegadores,
// Discord...: conserva la transparencia) y, si no, la imagen de Qt (en Windows, el mapa de bits, sin
// transparencia). Nula si no trae ninguna.
QImage imageFromMimeData(const QMimeData* data);
// Pone 'image' en 'data' para el portapapeles: la imagen (en Windows, el mapa de bits) y un PNG, con
// la transparencia que entienden los demás programas.
void setClipboardImage(QMimeData* data, const QImage& image);
// Al cerrar Kaint: en Windows, lo copiado se pasa entero al portapapeles del sistema (OleFlushClipboard)
// para que siga ahí (y en el historial, Win+V) cuando Kaint ya no está. En los demás, nada (en X11
// lo hace Qt con el gestor del portapapeles; en Wayland, el gestor lo leyó al copiar).
void keepClipboardAfterExit();

QString openFilter();
QString saveFilter(QString* defaultFilter = nullptr);
QStringList supportedReadSuffixes();
// Kaint sabe abrir el archivo (por su extensión, con los alias: .pnm, .fit, .lbm...).
bool canOpen(const QString& path);

bool isLayered(const QString& path);
bool isWritable(const QString& path);
bool supportsQuality(const QString& path);
bool supportsAlpha(const QString& path);

// Opciones del diálogo "Opciones de guardado" de Paint.NET.
struct SaveOptions {
    int quality = 95;
    int bitDepth = 0;
    int dither = 7;
    int alphaThreshold = 128;
    // Paleta de 8 bits: 0 corte a la mediana, 1 octree (el de Paint.NET).
    int quantization = 1;
    // PNG entrelazado (Adam7).
    bool interlaced = false;
    bool animation = true;
    int frameDelay = 100;
    int loops = 0;
    // GIF animado, configuración avanzada (como ezgif): una paleta para todos los fotogramas,
    // apilarlos en vez de borrar el anterior, fundidos y el primero como fondo.
    bool gifGlobalPalette = false;
    bool gifStack = false;
    // Las capas ocultas también son fotogramas.
    bool gifHiddenLayers = false;
    Gif::Effects gifEffects;
    QList<int> icoSizes{16, 24, 32, 48, 64, 128, 256};
    // Con paleta (8 bits o menos): el orden de los colores elegido a mano (Reducir colores u
    // Opciones de guardado); los que no estén van detrás. El primero es el transparente de los
    // tiles de las consolas (el índice 0).
    QList<QRgb> paletteOrder;
    // BMP sin cabecera (RAW binario): solo los píxeles, de arriba abajo y sin relleno al final de
    // cada fila (con paleta, los índices de 1, 2, 4 u 8 bits juntos).
    bool rawPixels = false;
    // Animaciones: lo que va (fotogramas hechos de 'total'), desde el hilo que guarda.
    std::function<void(int done, int total)> progress;
};

bool isAnimation(const QString& path);
bool isIcon(const QString& path);
// Paleta de 8 bits óptima (255 colores y uno transparente si hace falta; con 'transparentSlot'
// siempre se reserva el transparente).
// 'maxColors': como mucho esos colores (2 a 256; los BMP de 1, 2 y 4 bits).
// La imagen con paleta con sus colores en el orden 'order' (los que no estén, detrás).
QImage reorderPalette(const QImage& indexed, const QList<QRgb>& order);
// Los píxeles sin cabecera (BMP «RAW»): ver SaveOptions::rawPixels.
QByteArray rawPixels(const QImage& prepared, int bitDepth);
QImage toIndexed8(const QImage& image, int dither, int alphaThreshold, bool transparentSlot = false, int algorithm = 1,
                  int maxColors = 256);
// Fotogramas de un GIF animado: las capas visibles, la de abajo primero. Con 'withHidden',
// también las ocultas (marcadas con Frame::hidden).
QList<Gif::Frame> animationFrames(const Document* doc, int defaultDelay, bool withHidden = false);
// GIF animado con las opciones: los fotogramas sin duración llevan la predeterminada, y luego
// los efectos, la paleta y las repeticiones.
QByteArray encodeAnimation(QList<Gif::Frame> frames, const SaveOptions& options, QString* error);
bool saveAnimation(const QList<Gif::Frame>& frames, const QString& path, const SaveOptions& options, QString* error);

bool hasBitDepth(const QString& path);
bool supportsInterlace(const QString& path);
int automaticBitDepth(const QImage& flattened);

// Propiedad (QString) del documento abierto cuando hubo que convertirlo al abrirlo (un PSB, un PSD
// de 16 bits o con grupos...): el aviso para el usuario. Ese documento se abre sin archivo, como una
// imagen nueva, para que guardar no pise el original.
inline constexpr char kImportWarningProperty[] = "kaintImportWarning";
// Propiedad (QVariantMap: clave → texto) del documento abierto de un PNG con textos (tEXt, zTXt o
// iTXt, como los «prompts» de Stable Diffusion): se vuelven a escribir al guardarlo como PNG (como
// en Paint.NET 5.2).
inline constexpr char kPngTextProperty[] = "kaintPngText";

Document* load(const QString& path, QString* error);
// Una imagen sola (acoplada) del archivo: con los lectores de Kaint (TGA, DDS, QOI) o los de Qt.
QImage readImage(const QString& path, QString* error = nullptr);
// Lo codificado con encode(), vuelto a leer (la vista previa de "Opciones de guardado").
QImage decode(const QByteArray& data, const QString& path);
// Imagen tal como se escribirá (acoplada, sin alfa si el formato no lo admite y con la
// profundidad elegida).
QImage prepare(const QImage& flattened, const QString& path, const SaveOptions& options);
// Codifica en memoria (vista previa y tamaño del archivo en el diálogo).
QByteArray encode(const QImage& prepared, const QString& path, const SaveOptions& options, QString* error);
bool save(const Document* doc, const QString& path, const SaveOptions& options, QString* error);
inline bool save(const Document* doc, const QString& path, int quality, QString* error)
{
    SaveOptions o;
    o.quality = quality;
    return save(doc, path, o, error);
}

} // namespace ImageIO

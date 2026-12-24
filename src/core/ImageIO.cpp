#include "core/ImageIO.h"

#include "core/GimpFormats.h"
#include "core/MoreFormats.h"
#include "core/BlendMode.h"
#include "core/ModernFormats.h"
#include "core/Motion.h"
#include "core/Raster.h"

#include "core/Document.h"
#include "core/ExtraFormats.h"
#include "core/FfmpegImage.h"
#include "core/Gif.h"
#include "core/Ora.h"
#include "core/PngWriter.h"
#include "core/Pdn.h"
#include "core/Psd.h"
#include "core/WicCodec.h"
#include "core/effects/Effect.h"
#include "core/plugins/PaintJs.h"

#include <algorithm>
#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QImageWriter>
#include <QMimeData>
#include <QObject>
#include <QPainter>
#ifdef Q_OS_WIN
#include <ole2.h>
#endif
#ifdef KAINT_HAVE_QTPDF
#include <QPdfDocument>
#elif defined(KAINT_HAVE_POPPLER)
#include <poppler-qt6.h>
#elif defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <QJniObject>
#endif
#if defined(KAINT_HAVE_QTPDF) || defined(KAINT_HAVE_POPPLER) || defined(Q_OS_ANDROID)
#define KAINT_OPENS_PDF
#endif
#include <QSaveFile>
#include <QDir>
#include <QTemporaryFile>

#include <cmath>

namespace {

// Extensión en minúsculas y con los alias unificados (.jpe/.jfif -> jpg, .tif -> tiff, .heif
// -> heic...), como las agrupa Paint.NET.
QString suffixOf(const QString& path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    static const QHash<QString, QString> aliases{
        {QStringLiteral("jpeg"), QStringLiteral("jpg")},  {QStringLiteral("jpe"), QStringLiteral("jpg")},
        {QStringLiteral("jfif"), QStringLiteral("jpg")},  {QStringLiteral("exif"), QStringLiteral("jpg")},
        {QStringLiteral("tif"), QStringLiteral("tiff")},  {QStringLiteral("heif"), QStringLiteral("heic")},
        {QStringLiteral("hif"), QStringLiteral("heic")},  {QStringLiteral("dib"), QStringLiteral("bmp")},
        {QStringLiteral("rle"), QStringLiteral("bmp")},   {QStringLiteral("wdp"), QStringLiteral("jxr")},
        {QStringLiteral("wmp"), QStringLiteral("jxr")},   {QStringLiteral("hdp"), QStringLiteral("jxr")},
        {QStringLiteral("rgb"), QStringLiteral("sgi")},   {QStringLiteral("rgba"), QStringLiteral("sgi")},
        {QStringLiteral("bw"), QStringLiteral("sgi")},    {QStringLiteral("sun"), QStringLiteral("ras")},
        {QStringLiteral("j2k"), QStringLiteral("jp2")},   {QStringLiteral("jpf"), QStringLiteral("jp2")},
        {QStringLiteral("fit"), QStringLiteral("fits")},  {QStringLiteral("fts"), QStringLiteral("fits")},
        {QStringLiteral("dicom"), QStringLiteral("dcm")}, {QStringLiteral("dc3"), QStringLiteral("dcm")},
        {QStringLiteral("ilbm"), QStringLiteral("iff")},  {QStringLiteral("lbm"), QStringLiteral("iff")},
        {QStringLiteral("pnm"), QStringLiteral("ppm")},
        // Los de los complementos de GIMP (GimpFormats).
        {QStringLiteral("im1"), QStringLiteral("ras")},   {QStringLiteral("im8"), QStringLiteral("ras")},
        {QStringLiteral("im24"), QStringLiteral("ras")},  {QStringLiteral("im32"), QStringLiteral("ras")},
        {QStringLiteral("rs"), QStringLiteral("ras")},    {QStringLiteral("matte"), QStringLiteral("pix")},
        {QStringLiteral("mask"), QStringLiteral("pix")},  {QStringLiteral("alpha"), QStringLiteral("pix")},
        {QStringLiteral("als"), QStringLiteral("pix")},   {QStringLiteral("pntg"), QStringLiteral("mac")},
        {QStringLiteral("htm"), QStringLiteral("html")},  {QStringLiteral("epsf"), QStringLiteral("eps")},
        {QStringLiteral("epsi"), QStringLiteral("eps")},
    };
    return aliases.value(s, s);
}

// Nombre del formato de Qt para escribir 'suffix' (HEIC puede llamarse "heif").
QByteArray writerFormat(const QString& suffix)
{
    const QList<QByteArray> writable = QImageWriter::supportedImageFormats();
    const QByteArray f = suffix.toLatin1();
    if (f == "heic" && !writable.contains(f) && writable.contains("heif"))
        return QByteArrayLiteral("heif");
    return f;
}

struct FormatInfo {
    const char* suffix;
    const char* label;
    const char* patterns;
};

// Tipos de los diálogos Abrir y Guardar como, en el orden de Paint.NET. Solo aparecen los que
// el sistema puede leer o escribir.
const FormatInfo kOpenFormats[] = {
    {"pdn", QT_TRANSLATE_NOOP("QObject", "Paint.NET"), "*.pdn"},
    {"ora", QT_TRANSLATE_NOOP("QObject", "OpenRaster"), "*.ora"},
    {"psd", QT_TRANSLATE_NOOP("QObject", "Photoshop"), "*.psd *.psb"},
    {"png", QT_TRANSLATE_NOOP("QObject", "PNG"), "*.png"},
    {"jpg", QT_TRANSLATE_NOOP("QObject", "JPEG"), "*.jpg *.jpeg *.jpe *.jfif *.exif"},
    {"jxl", QT_TRANSLATE_NOOP("QObject", "JPEG XL"), "*.jxl"},
    {"avif", QT_TRANSLATE_NOOP("QObject", "AV1 (AVIF)"), "*.avif"},
    {"heic", QT_TRANSLATE_NOOP("QObject", "HEIC"), "*.heic *.heif *.hif"},
    {"webp", QT_TRANSLATE_NOOP("QObject", "WebP"), "*.webp"},
    {"dds", QT_TRANSLATE_NOOP("QObject", "Superficie de DirectDraw (DDS)"), "*.dds"},
    {"tiff", QT_TRANSLATE_NOOP("QObject", "TIFF"), "*.tiff *.tif"},
    {"gif", QT_TRANSLATE_NOOP("QObject", "GIF"), "*.gif"},
    {"bmp", QT_TRANSLATE_NOOP("QObject", "BMP"), "*.bmp *.dib *.rle"},
    {"tga", QT_TRANSLATE_NOOP("QObject", "TGA"), "*.tga"},
    {"jxr", QT_TRANSLATE_NOOP("QObject", "JPEG XR"), "*.jxr *.wdp *.hdp *.wmp"},
    {"ico", QT_TRANSLATE_NOOP("QObject", "Icono de Windows"), "*.ico"},
    {"cur", QT_TRANSLATE_NOOP("QObject", "Cursor de Windows"), "*.cur"},
    {"qoi", QT_TRANSLATE_NOOP("QObject", "QOI"), "*.qoi"},
    {"ppm", QT_TRANSLATE_NOOP("QObject", "Netpbm"), "*.ppm *.pgm *.pbm *.pnm"},
    {"pam", QT_TRANSLATE_NOOP("QObject", "PAM (Netpbm con transparencia)"), "*.pam"},
    {"pcx", QT_TRANSLATE_NOOP("QObject", "PCX (Paintbrush)"), "*.pcx"},
    {"sgi", QT_TRANSLATE_NOOP("QObject", "SGI (Silicon Graphics)"), "*.sgi *.rgb *.rgba *.bw"},
    {"ff", QT_TRANSLATE_NOOP("QObject", "Farbfeld"), "*.ff"},
    {"dpx", QT_TRANSLATE_NOOP("QObject", "DPX (cine digital)"), "*.dpx"},
    {"cin", QT_TRANSLATE_NOOP("QObject", "Cineon"), "*.cin"},
    {"fits", QT_TRANSLATE_NOOP("QObject", "FITS (astronomía)"), "*.fits *.fit *.fts"},
    {"dcm", QT_TRANSLATE_NOOP("QObject", "DICOM (imagen médica)"), "*.dcm *.dicom *.dc3"},
    {"ras", QT_TRANSLATE_NOOP("QObject", "Sun Raster"), "*.ras *.sun *.im1 *.im8 *.im24 *.im32 *.rs"},
    {"xwd", QT_TRANSLATE_NOOP("QObject", "X Window Dump"), "*.xwd"},
    {"pix", QT_TRANSLATE_NOOP("QObject", "Alias PIX"), "*.pix *.matte *.mask *.alpha *.als"},
    {"gbr", QT_TRANSLATE_NOOP("QObject", "Pincel de GIMP"), "*.gbr"},
    {"pat", QT_TRANSLATE_NOOP("QObject", "Patrón de GIMP"), "*.pat"},
    {"cel", QT_TRANSLATE_NOOP("QObject", "KISS CEL"), "*.cel"},
    {"mac", QT_TRANSLATE_NOOP("QObject", "MacPaint"), "*.mac *.pntg"},
    {"xmc", QT_TRANSLATE_NOOP("QObject", "Cursor de X11"), "*.xmc"},
    {"dcx", QT_TRANSLATE_NOOP("QObject", "DCX (PCX de varias páginas)"), "*.dcx"},
    {"ani", QT_TRANSLATE_NOOP("QObject", "Cursor animado de Windows"), "*.ani"},
    {"ps", QT_TRANSLATE_NOOP("QObject", "PostScript"), "*.ps"},
    {"eps", QT_TRANSLATE_NOOP("QObject", "PostScript encapsulado"), "*.eps *.epsf *.epsi"},
    {"c", QT_TRANSLATE_NOOP("QObject", "Código fuente C"), "*.c"},
    {"h", QT_TRANSLATE_NOOP("QObject", "Cabecera C"), "*.h"},
    {"html", QT_TRANSLATE_NOOP("QObject", "Tabla HTML"), "*.html *.htm"},
#ifdef KAINT_OPENS_PDF
    {"pdf", QT_TRANSLATE_NOOP("QObject", "PDF (cada página en una capa)"), "*.pdf"},
#endif
    // Con los complementos de imagen de Qt (qt6-imageformats o kimageformats), si están.
    {"kra", QT_TRANSLATE_NOOP("QObject", "Krita (imagen combinada)"), "*.kra"},
    {"xcf", QT_TRANSLATE_NOOP("QObject", "GIMP (imagen combinada)"), "*.xcf"},
    {"exr", QT_TRANSLATE_NOOP("QObject", "OpenEXR"), "*.exr"},
    {"hdr", QT_TRANSLATE_NOOP("QObject", "Radiance HDR"), "*.hdr"},
    {"jp2", QT_TRANSLATE_NOOP("QObject", "JPEG 2000"), "*.jp2 *.j2k *.jpf"},
    {"icns", QT_TRANSLATE_NOOP("QObject", "Icono de macOS"), "*.icns"},
    {"pic", QT_TRANSLATE_NOOP("QObject", "Softimage PIC"), "*.pic"},
    {"pxr", QT_TRANSLATE_NOOP("QObject", "Pixar"), "*.pxr"},
    {"svg", QT_TRANSLATE_NOOP("QObject", "SVG (como imagen)"), "*.svg *.svgz"},
    {"iff", QT_TRANSLATE_NOOP("QObject", "Amiga IFF"), "*.iff *.ilbm *.lbm"},
    {"pfm", QT_TRANSLATE_NOOP("QObject", "PFM"), "*.pfm"},
    {"tim", QT_TRANSLATE_NOOP("QObject", "PlayStation TIM"), "*.tim"},
    {"dng", QT_TRANSLATE_NOOP("QObject", "RAW de cámara"), "*.dng *.cr2 *.cr3 *.nef *.arw *.orf *.rw2 *.raf *.pef *.srw"},
    {"xpm", QT_TRANSLATE_NOOP("QObject", "XPM"), "*.xpm"},
    {"xbm", QT_TRANSLATE_NOOP("QObject", "XBM"), "*.xbm"},
    {"wbmp", QT_TRANSLATE_NOOP("QObject", "WBMP"), "*.wbmp"},
};

const FormatInfo kSaveFormats[] = {
    {"pdn", QT_TRANSLATE_NOOP("QObject", "Paint.NET con capas"), "*.pdn"},
    {"ora", QT_TRANSLATE_NOOP("QObject", "OpenRaster con capas"), "*.ora"},
    {"psd", QT_TRANSLATE_NOOP("QObject", "Photoshop con capas"), "*.psd"},
    {"psb", QT_TRANSLATE_NOOP("QObject", "Documento grande de Photoshop con capas"), "*.psb"},
    {"png", QT_TRANSLATE_NOOP("QObject", "PNG"), "*.png"},
    {"jpg", QT_TRANSLATE_NOOP("QObject", "JPEG"), "*.jpg *.jpeg *.jpe *.jfif *.exif"},
    {"jxl", QT_TRANSLATE_NOOP("QObject", "JPEG XL"), "*.jxl"},
    {"avif", QT_TRANSLATE_NOOP("QObject", "AV1 (AVIF)"), "*.avif"},
    {"heic", QT_TRANSLATE_NOOP("QObject", "HEIC"), "*.heic *.heif"},
    {"webp", QT_TRANSLATE_NOOP("QObject", "WebP"), "*.webp"},
    {"dds", QT_TRANSLATE_NOOP("QObject", "Superficie de DirectDraw (DDS)"), "*.dds"},
    {"tiff", QT_TRANSLATE_NOOP("QObject", "TIFF"), "*.tiff *.tif"},
    {"gif", QT_TRANSLATE_NOOP("QObject", "GIF"), "*.gif"},
    {"bmp", QT_TRANSLATE_NOOP("QObject", "BMP"), "*.bmp *.dib *.rle"},
    {"tga", QT_TRANSLATE_NOOP("QObject", "TGA"), "*.tga"},
    {"jxr", QT_TRANSLATE_NOOP("QObject", "JPEG XR"), "*.jxr *.wdp *.hdp"},
    {"ico", QT_TRANSLATE_NOOP("QObject", "Icono de Windows"), "*.ico"},
    {"cur", QT_TRANSLATE_NOOP("QObject", "Cursor de Windows"), "*.cur"},
    {"qoi", QT_TRANSLATE_NOOP("QObject", "QOI"), "*.qoi"},
    {"ppm", QT_TRANSLATE_NOOP("QObject", "Netpbm"), "*.ppm *.pgm *.pbm *.pnm"},
    {"pam", QT_TRANSLATE_NOOP("QObject", "PAM (Netpbm con transparencia)"), "*.pam"},
    {"pcx", QT_TRANSLATE_NOOP("QObject", "PCX (Paintbrush)"), "*.pcx"},
    {"sgi", QT_TRANSLATE_NOOP("QObject", "SGI (Silicon Graphics)"), "*.sgi *.rgb"},
    {"ff", QT_TRANSLATE_NOOP("QObject", "Farbfeld"), "*.ff"},
    {"dpx", QT_TRANSLATE_NOOP("QObject", "DPX (cine digital)"), "*.dpx"},
    {"cin", QT_TRANSLATE_NOOP("QObject", "Cineon"), "*.cin"},
    {"fits", QT_TRANSLATE_NOOP("QObject", "FITS (astronomía)"), "*.fits *.fit"},
    {"pfm", QT_TRANSLATE_NOOP("QObject", "PFM"), "*.pfm"},
    {"hdr", QT_TRANSLATE_NOOP("QObject", "Radiance HDR"), "*.hdr"},
    {"iff", QT_TRANSLATE_NOOP("QObject", "Amiga IFF"), "*.iff *.ilbm"},
    {"pdf", QT_TRANSLATE_NOOP("QObject", "PDF"), "*.pdf"},
    {"ras", QT_TRANSLATE_NOOP("QObject", "Sun Raster"), "*.ras *.sun"},
    {"xwd", QT_TRANSLATE_NOOP("QObject", "X Window Dump"), "*.xwd"},
    {"pix", QT_TRANSLATE_NOOP("QObject", "Alias PIX"), "*.pix"},
    {"gbr", QT_TRANSLATE_NOOP("QObject", "Pincel de GIMP"), "*.gbr"},
    {"pat", QT_TRANSLATE_NOOP("QObject", "Patrón de GIMP"), "*.pat"},
    {"cel", QT_TRANSLATE_NOOP("QObject", "KISS CEL"), "*.cel"},
    {"mac", QT_TRANSLATE_NOOP("QObject", "MacPaint"), "*.mac"},
    {"xmc", QT_TRANSLATE_NOOP("QObject", "Cursor de X11"), "*.xmc"},
    {"dcx", QT_TRANSLATE_NOOP("QObject", "DCX (PCX de varias páginas)"), "*.dcx"},
    {"ani", QT_TRANSLATE_NOOP("QObject", "Cursor animado de Windows"), "*.ani"},
    {"dcm", QT_TRANSLATE_NOOP("QObject", "DICOM (imagen médica)"), "*.dcm"},
    {"ps", QT_TRANSLATE_NOOP("QObject", "PostScript"), "*.ps"},
    {"eps", QT_TRANSLATE_NOOP("QObject", "PostScript encapsulado"), "*.eps"},
    {"c", QT_TRANSLATE_NOOP("QObject", "Código fuente C"), "*.c"},
    {"h", QT_TRANSLATE_NOOP("QObject", "Cabecera C"), "*.h"},
    {"html", QT_TRANSLATE_NOOP("QObject", "Tabla HTML"), "*.html *.htm"},
    // Con los complementos de imagen de Qt, si los escriben.
    {"exr", QT_TRANSLATE_NOOP("QObject", "OpenEXR"), "*.exr"},
    {"jp2", QT_TRANSLATE_NOOP("QObject", "JPEG 2000"), "*.jp2"},
    {"icns", QT_TRANSLATE_NOOP("QObject", "Icono de macOS"), "*.icns"},
    {"pic", QT_TRANSLATE_NOOP("QObject", "Softimage PIC"), "*.pic"},
    {"xpm", QT_TRANSLATE_NOOP("QObject", "XPM"), "*.xpm"},
    {"xbm", QT_TRANSLATE_NOOP("QObject", "XBM"), "*.xbm"},
    {"wbmp", QT_TRANSLATE_NOOP("QObject", "WBMP"), "*.wbmp"},
};

// Los de los complementos de GIMP (GimpFormats.cpp): una imagen; varias (fotogramas o páginas, como
// capas; el PostScript, con Ghostscript, puede traer varias páginas); y los de texto (el código C, la
// cabecera C y la tabla HTML), que se leen y se escriben aparte.
bool gimpFormat(const QByteArray& suffix)
{
    return suffix == "ras" || suffix == "xwd" || suffix == "pix" || suffix == "gbr" || suffix == "pat" || suffix == "cel" || suffix == "mac";
}

bool gimpMulti(const QByteArray& suffix)
{
    return suffix == "xmc" || suffix == "dcx" || suffix == "ani";
}

bool gimpText(const QByteArray& suffix)
{
    return suffix == "c" || suffix == "h" || suffix == "html";
}

bool isPostScript(const QString& suffix)
{
    return suffix == QLatin1String("ps") || suffix == QLatin1String("eps");
}

bool gimpExport(const QByteArray& suffix)
{
    return suffix == "ps" || suffix == "eps" || suffix == "c" || suffix == "h" || suffix == "html" || suffix == "dcm";
}

// Formatos que escribe Kaint sin depender de los complementos de Qt (los de Netpbm los escribe
// siempre Qt). JPEG XL, AVIF, HEIC y JPEG XR aparecen si hay un complemento de Qt que los escriba
// (kimageformats).
bool ownWriter(const QByteArray& suffix)
{
    if (ModernFormats::canWrite(QString::fromLatin1(suffix)))
        return true;
    return suffix == "ora" || suffix == "pdn" || suffix == "psd" || suffix == "psb" || suffix == "gif" || suffix == "ico"
           || suffix == "cur" || suffix == "tga" || suffix == "dds" || suffix == "qoi" || suffix == "pcx" || suffix == "sgi"
           || suffix == "ff" || suffix == "pam" || suffix == "dpx" || suffix == "cin" || suffix == "fits" || suffix == "pfm"
           || suffix == "hdr" || suffix == "iff" || suffix == "pdf" || gimpFormat(suffix) || gimpMulti(suffix) || gimpExport(suffix);
}

// Photoshop: el PSD se lee y se escribe; el PSB (documento grande), solo se lee.
bool isPsd(const QString& suffix)
{
    return suffix == QLatin1String("psd") || suffix == QLatin1String("psb");
}

// Qt tiene un lector o un escritor para la extensión (los de kimageformats en Linux).
bool qtReads(const QString& suffix)
{
    return QImageReader::supportedImageFormats().contains(writerFormat(suffix));
}

bool qtWrites(const QString& suffix)
{
    return QImageWriter::supportedImageFormats().contains(writerFormat(suffix));
}

// Windows: JPEG XR, HEIC, AVIF y JPEG XL con los códecs del sistema cuando Qt no los trae.
bool wicReads(const QString& suffix)
{
    return !qtReads(suffix) && Wic::canRead(suffix);
}

bool wicWrites(const QString& suffix)
{
    static const QStringList formats{QStringLiteral("jxr"), QStringLiteral("heic"), QStringLiteral("avif"), QStringLiteral("jxl")};
    return formats.contains(suffix) && !qtWrites(suffix) && Wic::canWrite(suffix);
}

// Con el programa FFmpeg (el que va junto a Kaint en Windows), lo que no pueden ni Qt, ni los códecs
// propios, ni Windows: AVIF y JPEG XL en Windows 10, OpenEXR y JPEG 2000 sin kimageformats... Para leer,
// también cuando Windows dice que puede pero le falta el códec (AVIF sin la extensión AV1).
bool ffmpegReads(const QString& suffix)
{
    return !qtReads(suffix) && !ModernFormats::canRead(suffix) && FfmpegImage::canRead(suffix);
}

bool ffmpegWrites(const QString& suffix)
{
    return !ModernFormats::canWrite(suffix) && !qtWrites(suffix) && !wicWrites(suffix) && FfmpegImage::canWrite(suffix);
}

// Formatos que Kaint también lee por su cuenta (ExtraFormats), aunque Qt no pueda.
bool ownReader(const QString& suffix)
{
    static const QStringList own{QStringLiteral("tga"), QStringLiteral("dds"),  QStringLiteral("qoi"), QStringLiteral("pcx"),
                                 QStringLiteral("sgi"), QStringLiteral("ff"),   QStringLiteral("pam"), QStringLiteral("dpx"),
                                 QStringLiteral("cin"), QStringLiteral("fits"), QStringLiteral("pfm"), QStringLiteral("hdr"),
                                 QStringLiteral("iff"), QStringLiteral("dcm")};
    return own.contains(suffix) || gimpFormat(suffix.toLatin1()) || gimpText(suffix.toLatin1()) || isPostScript(suffix);
}

QImage decodeOwn(const QString& suffix, const QByteArray& data, QString* error)
{
    if (suffix == QLatin1String("tga"))
        return Tga::decode(data, error);
    if (suffix == QLatin1String("dds"))
        return Dds::decode(data, error);
    if (suffix == QLatin1String("pcx"))
        return Pcx::decode(data, error);
    if (suffix == QLatin1String("sgi"))
        return Sgi::decode(data, error);
    if (suffix == QLatin1String("ff"))
        return Farbfeld::decode(data, error);
    if (suffix == QLatin1String("pam"))
        return Pam::decode(data, error);
    if (suffix == QLatin1String("dpx"))
        return Dpx::decode(data, error);
    if (suffix == QLatin1String("cin"))
        return Cineon::decode(data, error);
    if (suffix == QLatin1String("fits"))
        return Fits::decode(data, error);
    if (suffix == QLatin1String("pfm"))
        return Pfm::decode(data, error);
    if (suffix == QLatin1String("hdr"))
        return Hdr::decode(data, error);
    if (suffix == QLatin1String("iff"))
        return Iff::decode(data, error);
    if (suffix == QLatin1String("dcm"))
        return Dicom::decode(data, error);
    if (suffix == QLatin1String("ras"))
        return SunRaster::decode(data, error);
    if (suffix == QLatin1String("xwd"))
        return Xwd::decode(data, error);
    if (suffix == QLatin1String("pix"))
        return AliasPix::decode(data, error);
    if (suffix == QLatin1String("gbr"))
        return GimpBrush::decode(data, error);
    if (suffix == QLatin1String("pat"))
        return GimpPattern::decode(data, error);
    if (suffix == QLatin1String("cel"))
        return KissCel::decode(data, error);
    if (suffix == QLatin1String("mac"))
        return MacPaint::decode(data, error);
    if (suffix == QLatin1String("c"))
        return CSource::decode(data, error);
    if (suffix == QLatin1String("h"))
        return CHeader::decode(data, error);
    if (suffix == QLatin1String("html"))
        return HtmlTable::decode(data, error);
    if (isPostScript(suffix))
        return PostScript::decode(data, error).value(0);
    return Qoi::decode(data, error);
}

QByteArray encodeOwn(const QString& suffix, const QImage& image, const QString& name = QString())
{
    if (suffix == QLatin1String("ras"))
        return SunRaster::encode(image);
    if (suffix == QLatin1String("xwd"))
        return Xwd::encode(image);
    if (suffix == QLatin1String("pix"))
        return AliasPix::encode(image);
    if (suffix == QLatin1String("gbr"))
        return GimpBrush::encode(image, name);
    if (suffix == QLatin1String("pat"))
        return GimpPattern::encode(image, name);
    if (suffix == QLatin1String("cel"))
        return KissCel::encode(image);
    if (suffix == QLatin1String("mac"))
        return MacPaint::encode(image);
    if (suffix == QLatin1String("xmc"))
        return XCursor::encode({image}, {0});
    if (suffix == QLatin1String("dcx"))
        return Dcx::encode({image});
    if (suffix == QLatin1String("ani"))
        return Ani::encode({image}, {100});
    if (suffix == QLatin1String("dcm"))
        return DicomExport::encode(image);
    if (suffix == QLatin1String("ps") || suffix == QLatin1String("eps"))
        return PostScript::encode(image, suffix == QLatin1String("eps"));
    if (suffix == QLatin1String("c"))
        return CSource::encode(image, name.isEmpty() ? QStringLiteral("image") : name);
    if (suffix == QLatin1String("h"))
        return CHeader::encode(image, name.isEmpty() ? QStringLiteral("image") : name);
    if (suffix == QLatin1String("html"))
        return HtmlTable::encode(image);
    if (suffix == QLatin1String("tga"))
        return Tga::encode(image);
    if (suffix == QLatin1String("dds"))
        return Dds::encode(image);
    if (suffix == QLatin1String("pcx"))
        return Pcx::encode(image);
    if (suffix == QLatin1String("sgi"))
        return Sgi::encode(image);
    if (suffix == QLatin1String("ff"))
        return Farbfeld::encode(image);
    if (suffix == QLatin1String("pam"))
        return Pam::encode(image);
    if (suffix == QLatin1String("dpx"))
        return Dpx::encode(image);
    if (suffix == QLatin1String("cin"))
        return Cineon::encode(image);
    if (suffix == QLatin1String("fits"))
        return Fits::encode(image);
    if (suffix == QLatin1String("pfm"))
        return Pfm::encode(image);
    if (suffix == QLatin1String("hdr"))
        return Hdr::encode(image);
    if (suffix == QLatin1String("iff"))
        return Iff::encode(image);
    if (suffix == QLatin1String("qoi"))
        return Qoi::encode(image);
    return {};
}

// Formato de un complemento de paint.js para el archivo. Los de las listas de arriba los lee y
// escribe siempre Kaint; los demás (PSD, por ejemplo), mejor el complemento que un lector de Qt
// sin capas.
std::optional<PaintJs::FileType> pluginType(const QString& path, bool writing)
{
    const QString suffix = suffixOf(path);
    if (isPsd(suffix))
        return std::nullopt;
    for (const FormatInfo& f : kOpenFormats)
        if (suffix == QLatin1String(f.suffix))
            return std::nullopt;
    for (const FormatInfo& f : kSaveFormats)
        if (suffix == QLatin1String(f.suffix))
            return std::nullopt;
    return PaintJs::fileTypeFor(path, writing);
}

// Se escribe a un archivo temporal y se renombra: un error no destruye el original.
bool writeFile(const QString& path, const QByteArray& data, QString* error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

} // namespace

namespace ImageIO {

QImage imageFromMimeData(const QMimeData* data)
{
    if (!data)
        return {};
    for (const QString& format : {QStringLiteral("image/png"), QStringLiteral("application/x-qt-windows-mime;value=\"PNG\"")}) {
        if (!data->hasFormat(format))
            continue;
        const QImage png = QImage::fromData(data->data(format), "PNG");
        if (!png.isNull())
            return png;
    }
    return data->hasImage() ? qvariant_cast<QImage>(data->imageData()) : QImage();
}

void setClipboardImage(QMimeData* data, const QImage& source)
{
    if (!data || source.isNull())
        return;
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
#ifdef Q_OS_WIN
    // El mapa de bits de Windows (CF_DIB) con los colores premultiplicados: Chromium (Discord, los
    // navegadores, WhatsApp, Teams...) lee ese y solo respeta el alfa si ningún color pasa de su
    // alfa; si no, lo toma por basura y pega la imagen opaca. Lo transparente de una capa es blanco
    // con alfa 0, y en Discord salía con fondo blanco. (Qt escribe los bytes de un ARGB32 tal cual:
    // se le dan los ya premultiplicados. Los programas que leen el PNG, como Kaint, no lo notan.)
    const QImage premultiplied = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    data->setImageData(QImage(premultiplied.constBits(), premultiplied.width(), premultiplied.height(),
                              premultiplied.bytesPerLine(), QImage::Format_ARGB32)
                           .copy());
#elif defined(Q_OS_MACOS)
    data->setImageData(image);
#endif
    // 1.3.2: en Linux y FreeBSD, solo el PNG. Con setImageData Qt ofrecía la imagen en todos los
    // formatos que sabe escribir (AVIF, JPEG XL, HEIF, TIFF...) y la convertía al pedirla: el gestor
    // del portapapeles (Klipper en KDE, o el de X11 al cerrar Kaint) tardaba o se rendía con los
    // lentos, y lo copiado desaparecía del historial al cerrar Kaint. El PNG ya está hecho y lo
    // leen todos los programas de imagen y los navegadores (Qt, en otro programa, lo convierte en
    // imagen). Dentro de Kaint, QMimeData::hasImage() no lo ve: se lee con imageFromMimeData().
    // Además, un PNG (con su alfa tal cual): lo leen los programas de imagen y el pegado de Kaint.
    QByteArray png;
    QBuffer buffer(&png);
    if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG")) {
        data->setData(QStringLiteral("image/png"), png);
#ifdef Q_OS_WIN
        data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"PNG\""), png);
#endif
    }
}

void keepClipboardAfterExit()
{
#ifdef Q_OS_WIN
    // Qt pone en el portapapeles un objeto que da los datos al pedirlos (CF_DIB, PNG): sin Kaint,
    // nadie los da, y Windows quitaba lo copiado (también de su historial).
    if (QClipboard* clipboard = QGuiApplication::clipboard(); clipboard && clipboard->ownsClipboard())
        OleFlushClipboard();
#endif
}

QStringList supportedReadSuffixes()
{
    QStringList list{QStringLiteral("ora"), QStringLiteral("pdn"),  QStringLiteral("psd"), QStringLiteral("psb"),
                     QStringLiteral("tga"), QStringLiteral("dds"),  QStringLiteral("qoi"), QStringLiteral("pcx"),
                     QStringLiteral("sgi"), QStringLiteral("ff"),   QStringLiteral("pam"), QStringLiteral("cur"),
                     QStringLiteral("dpx"), QStringLiteral("cin"),  QStringLiteral("fits"), QStringLiteral("pfm"),
                     QStringLiteral("hdr"), QStringLiteral("iff"),  QStringLiteral("dcm"), QStringLiteral("ras"),
                     QStringLiteral("xwd"), QStringLiteral("pix"),  QStringLiteral("gbr"), QStringLiteral("pat"),
                     QStringLiteral("cel"), QStringLiteral("mac"),  QStringLiteral("xmc"), QStringLiteral("dcx"),
                     QStringLiteral("ani"), QStringLiteral("ps"),   QStringLiteral("eps"), QStringLiteral("c"),
                     QStringLiteral("h"),   QStringLiteral("html")};
    for (const QByteArray& f : QImageReader::supportedImageFormats()) {
        const QString s = suffixOf(QStringLiteral("x.") + QString::fromLatin1(f));
        if (!list.contains(s))
            list.append(s);
    }
    for (const QString& s : Wic::readableSuffixes())
        if (!list.contains(s))
            list.append(s);
    // Los de los códecs propios (WebP, AVIF, JPEG XL, HEIC), aunque Qt no los tenga.
    for (const char* s : {"webp", "avif", "jxl", "heic", "heif"})
        if (ModernFormats::canRead(QLatin1String(s)) && !list.contains(QLatin1String(s)))
            list.append(QLatin1String(s));
    // Y con FFmpeg (solo se le pregunta por los que falten).
    for (const char* s : {"avif", "heic", "jxl", "exr", "jp2"})
        if (!list.contains(QLatin1String(s)) && FfmpegImage::canRead(QLatin1String(s)))
            list.append(QLatin1String(s));
    for (const PaintJs::FileType& t : PaintJs::fileTypes())
        if (t.canRead)
            for (const QString& e : t.extensions)
                if (!list.contains(e.mid(1)))
                    list.append(e.mid(1));
    return list;
}

QString openFilter()
{
    const QStringList readable = supportedReadSuffixes();
    QStringList all, filters;
    for (const FormatInfo& f : kOpenFormats) {
        if (!readable.contains(QLatin1String(f.suffix)))
            continue;
        const QString patterns = QLatin1String(f.patterns);
        all << patterns;
        filters << QStringLiteral("%1 (%2)").arg(QObject::tr(f.label), patterns);
    }
    // Los de los complementos de paint.js (Photoshop, por ejemplo).
    for (const PaintJs::FileType& t : PaintJs::fileTypes()) {
        if (!t.canRead)
            continue;
        QStringList patterns;
        for (const QString& e : t.extensions)
            patterns << QLatin1Char('*') + e;
        all << patterns;
        filters << t.filter();
    }
    for (const QString& s : readable) {
        const QString pattern = QStringLiteral("*.%1").arg(s);
        if (!all.join(QLatin1Char(' ')).split(QLatin1Char(' ')).contains(pattern))
            all << pattern;
    }
    // Los archivos comprimidos (se elige qué imágenes abrir).
    const QString archives = QStringLiteral("*.zip *.tar *.tar.gz *.tgz");
    all << archives;
    filters << QObject::tr("Archivos comprimidos (%1)").arg(archives);
    // Los modelos 3D (se abren en una capa 3D); el .mtl, para elegirlo junto con su .obj.
    const QString models = QStringLiteral("*.glb *.gltf *.obj *.fbx *.dae *.mtl");
    all << models;
    filters << QObject::tr("Modelos 3D (%1)").arg(models);
    filters.prepend(QObject::tr("Todos los tipos de imagen (%1)").arg(all.join(QLatin1Char(' '))));
    // Al abrir un paquete de paint.js, se instala (como en la web).
    filters << QObject::tr("Complementos de paint.js (*.paintjs)");
    filters << QObject::tr("Todos los archivos (*)");
    return filters.join(QStringLiteral(";;"));
}

QString saveFilter(QString* defaultFilter)
{
    const QList<QByteArray> writable = QImageWriter::supportedImageFormats();
    QStringList filters;
    for (const FormatInfo& f : kSaveFormats) {
        const QByteArray suffix(f.suffix);
        if (!ownWriter(suffix) && !writable.contains(writerFormat(QLatin1String(f.suffix))) && !wicWrites(QLatin1String(f.suffix))
            && !ffmpegWrites(QLatin1String(f.suffix)))
            continue;
        const QString filter = QStringLiteral("%1 (%2)").arg(QObject::tr(f.label), QLatin1String(f.patterns));
        if (suffix == "png" && defaultFilter)
            *defaultFilter = filter;
        filters << filter;
    }
    for (const PaintJs::FileType& t : PaintJs::fileTypes())
        if (t.canWrite && pluginType(QStringLiteral("x") + t.extensions.value(0), true))
            filters << t.filter();
    return filters.join(QStringLiteral(";;"));
}

bool isLayered(const QString& path)
{
    const QString suffix = suffixOf(path);
    if (const auto type = pluginType(path, true))
        return type->layers;
    return suffix == QLatin1String("ora") || suffix == QLatin1String("pdn") || suffix == QLatin1String("psd")
           || suffix == QLatin1String("psb");
}

bool isWritable(const QString& path)
{
    const QByteArray suffix = suffixOf(path).toLatin1();
    if (ownWriter(suffix) || pluginType(path, true))
        return true;
    return qtWrites(suffixOf(path)) || wicWrites(suffixOf(path)) || ffmpegWrites(suffixOf(path));
}

bool isAnimation(const QString& path)
{
    return suffixOf(path) == QLatin1String("gif");
}

bool isIcon(const QString& path)
{
    // (Los cursores .cur son iconos con el punto activo en lugar de los planos y los bits.)
    return suffixOf(path) == QLatin1String("ico") || suffixOf(path) == QLatin1String("cur");
}

bool supportsQuality(const QString& path)
{
    static const QStringList lossy{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp"),
                                   QStringLiteral("avif"), QStringLiteral("jxl"), QStringLiteral("heif"),
                                   QStringLiteral("heic"), QStringLiteral("jxr")};
    return lossy.contains(suffixOf(path));
}

bool supportsAlpha(const QString& path)
{
    static const QStringList opaque{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("bmp"), QStringLiteral("ppm"),
                                    QStringLiteral("pgm"), QStringLiteral("pbm"),  QStringLiteral("cin"), QStringLiteral("fits"),
                                    QStringLiteral("pfm"), QStringLiteral("hdr"),  QStringLiteral("iff"),
                                    QStringLiteral("xwd"), QStringLiteral("pix"),  QStringLiteral("mac"), QStringLiteral("ps"),
                                    QStringLiteral("eps"), QStringLiteral("h"),    QStringLiteral("dcm"),
                                    // Blanco y negro: lo transparente, sobre blanco (si no, salía negro).
                                    QStringLiteral("xbm"), QStringLiteral("wbmp")};
    return !opaque.contains(suffixOf(path));
}

QImage readImage(const QString& path, QString* error)
{
    // TGA, DDS y QOI: primero con lo de Kaint; si no puede (un DDS con BC7, por ejemplo), con el
    // complemento de Qt si lo hay.
    const QString suffix = suffixOf(path);
    // Photoshop: la imagen combinada.
    if (isPsd(suffix))
        return Psd::readComposite(path, error);
    QString ownError;
    // WebP, AVIF, JPEG XL y HEIC con los códecs propios (si no pueden, como un WebP animado, Qt).
    if (ModernFormats::canRead(suffix)) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            const QImage image = ModernFormats::decode(suffix, file.readAll(), &ownError);
            if (!image.isNull())
                return image;
        }
    }
    const bool wic = wicReads(suffix);
    if (ownReader(suffix) || wic) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = file.errorString();
            return {};
        }
        const QByteArray data = file.readAll();
        const QImage image = wic ? Wic::decode(data, &ownError) : decodeOwn(suffix, data, &ownError);
        if (!image.isNull())
            return image;
        if (wic) {
            // Windows tiene el lector, pero le falta el códec (un AVIF sin la extensión AV1, un HEIC sin
            // la de HEVC): con FFmpeg, si está.
            if (ffmpegReads(suffix)) {
                const QImage viaFfmpeg = FfmpegImage::decode(suffix, data, nullptr);
                if (!viaFfmpeg.isNull())
                    return viaFfmpeg;
            }
            if (error)
                *error = ownError;
            return {};
        }
    }
    if (ffmpegReads(suffix)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = file.errorString();
            return {};
        }
        const QImage image = FfmpegImage::decode(suffix, file.readAll(), &ownError);
        if (!image.isNull())
            return image;
        if (error)
            *error = ownError;
        return {};
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    // BMP de 2 bits por píxel (los escribe Kaint; Qt no los lee).
    if (image.isNull() && suffix == QLatin1String("bmp")) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            image = BmpLow::decode(file.readAll());
    }
    // «circle@2x.png»: Qt le pone devicePixelRatio 2 por el nombre; en Kaint, un píxel es un píxel.
    image.setDevicePixelRatio(1.0);
    // Lo que Qt no entiende (un HEIC llamado .jpg, por ejemplo): en Windows, con sus códecs, que
    // miran el contenido y no la extensión.
#ifdef Q_OS_WIN
    if (image.isNull()) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            image = Wic::decode(file.readAll(), nullptr);
    }
#endif
    if (image.isNull() && error) {
        *error = ownError.isEmpty() ? reader.errorString() : ownError;
        // Los formatos nuevos que dependen de los complementos del sistema: qué falta.
        static const QStringList modern{QStringLiteral("avif"), QStringLiteral("heic"), QStringLiteral("jxl"), QStringLiteral("jxr")};
        if (modern.contains(suffix) && !qtReads(suffix) && !Wic::canRead(suffix) && !FfmpegImage::canRead(suffix)) {
#ifdef Q_OS_WIN
            *error = QObject::tr("Windows no tiene el códec de este formato. Instala la extensión de imagen correspondiente "
                                 "desde Microsoft Store (HEIF, HEVC, AV1 o JPEG XL).");
#else
            *error = QObject::tr("Para abrir este formato hace falta kimageformats (el paquete de complementos de imagen de "
                                 "KDE para Qt 6).");
#endif
        }
    }
    return image;
}

QImage decode(const QByteArray& data, const QString& path)
{
    const QString suffix = suffixOf(path);
    if (isPsd(suffix))
        return Psd::decodeComposite(data);
    if (ownReader(suffix)) {
        const QImage own = decodeOwn(suffix, data, nullptr);
        if (!own.isNull() || suffix != QLatin1String("hdr"))
            return own;
    }
    if (ModernFormats::canRead(suffix)) {
        const QImage modern = ModernFormats::decode(suffix, data, nullptr);
        if (!modern.isNull())
            return modern;
    }
    if (wicReads(suffix)) {
        const QImage wic = Wic::decode(data, nullptr);
        if (!wic.isNull() || !ffmpegReads(suffix))
            return wic;
    }
    if (ffmpegReads(suffix))
        return FfmpegImage::decode(suffix, data, nullptr);
    QImage image;
    image.loadFromData(data, writerFormat(suffix).constData());
    if (image.isNull())
        image.loadFromData(data);
    if (image.isNull() && suffix == QLatin1String("bmp"))
        image = BmpLow::decode(data);
    return image;
}

namespace {

#ifdef KAINT_OPENS_PDF
// El tamaño en píxeles de una página de 'points' (1/72 de pulgada) a 'dpi', con 40 megapíxeles como mucho.
QSize pdfPagePixels(QSizeF points, double dpi)
{
    QSizeF size = points * dpi / 72.0;
    const double area = size.width() * size.height();
    if (area > 40e6)
        size *= std::sqrt(40e6 / area);
    return size.toSize().expandedTo(QSize(1, 1));
}
#endif

#if !defined(KAINT_HAVE_QTPDF) && !defined(KAINT_HAVE_POPPLER) && defined(Q_OS_ANDROID)
// Android (Kaint.APK en C++): no hay Qt PDF; las páginas las dibuja el PdfRenderer del sistema.
QList<QImage> androidPdfPages(const QString& path, double dpi, int maxPages, QString* error)
{
    QList<QImage> images;
    auto fail = [error](const QString& message) {
        if (error)
            *error = message;
        return QList<QImage>();
    };
    // PdfRenderer quiere un archivo: lo que da el selector (content://) se copia antes.
    QString local = path;
    QTemporaryFile copy(QDir::tempPath() + QStringLiteral("/kaint-pdf-XXXXXX.pdf"));
    if (path.startsWith(QLatin1String("content:"))) {
        QFile in(path);
        if (!in.open(QIODevice::ReadOnly) || !copy.open())
            return fail(QObject::tr("No se pudo leer el PDF."));
        while (!in.atEnd())
            copy.write(in.read(1 << 20));
        copy.flush();
        local = copy.fileName();
    }
    QJniEnvironment env;
    QJniObject file("java/io/File", "(Ljava/lang/String;)V", QJniObject::fromString(local).object<jstring>());
    QJniObject descriptor = QJniObject::callStaticObjectMethod("android/os/ParcelFileDescriptor", "open",
                                                               "(Ljava/io/File;I)Landroid/os/ParcelFileDescriptor;",
                                                               file.object(), jint(0x10000000) /* MODE_READ_ONLY */);
    if (env.checkAndClearExceptions() || !descriptor.isValid())
        return fail(QObject::tr("No se pudo leer el PDF."));
    QJniObject renderer("android/graphics/pdf/PdfRenderer", "(Landroid/os/ParcelFileDescriptor;)V", descriptor.object());
    // (Con contraseña lanza SecurityException.)
    if (env.checkAndClearExceptions() || !renderer.isValid()) {
        descriptor.callMethod<void>("close");
        env.checkAndClearExceptions();
        return fail(QObject::tr("No se pudo leer el PDF (puede que tenga contraseña)."));
    }
    const QJniObject config = QJniObject::getStaticObjectField("android/graphics/Bitmap$Config", "ARGB_8888",
                                                               "Landroid/graphics/Bitmap$Config;");
    const int pages = std::min(int(renderer.callMethod<jint>("getPageCount")), maxPages);
    for (int i = 0; i < pages; ++i) {
        QJniObject page = renderer.callObjectMethod("openPage", "(I)Landroid/graphics/pdf/PdfRenderer$Page;", jint(i));
        if (env.checkAndClearExceptions() || !page.isValid())
            break;
        const QSize px = pdfPagePixels(QSizeF(page.callMethod<jint>("getWidth"), page.callMethod<jint>("getHeight")), dpi);
        QJniObject bitmap = QJniObject::callStaticObjectMethod("android/graphics/Bitmap", "createBitmap",
                                                               "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;",
                                                               jint(px.width()), jint(px.height()), config.object());
        if (env.checkAndClearExceptions() || !bitmap.isValid()) {
            page.callMethod<void>("close");
            break;
        }
        bitmap.callMethod<void>("eraseColor", "(I)V", jint(0xFFFFFFFF));
        page.callMethod<void>("render", "(Landroid/graphics/Bitmap;Landroid/graphics/Rect;Landroid/graphics/Matrix;I)V",
                              bitmap.object(), jobject(nullptr), jobject(nullptr), jint(1) /* RENDER_MODE_FOR_DISPLAY */);
        page.callMethod<void>("close");
        // Los píxeles, de unas filas cada vez (ARGB en enteros: lo mismo que QImage::Format_ARGB32).
        QImage image(px, QImage::Format_ARGB32);
        const int rows = std::max(1, (1 << 20) / px.width());
        jintArray buffer = env->NewIntArray(jsize(px.width()) * rows);
        for (int y = 0; buffer && y < px.height(); y += rows) {
            const int n = std::min(rows, px.height() - y);
            bitmap.callMethod<void>("getPixels", "([IIIIIII)V", buffer, jint(0), jint(px.width()), jint(0), jint(y),
                                    jint(px.width()), jint(n));
            for (int r = 0; r < n; ++r)
                env->GetIntArrayRegion(buffer, jsize(r) * px.width(), px.width(), reinterpret_cast<jint*>(image.scanLine(y + r)));
        }
        if (buffer)
            env->DeleteLocalRef(buffer);
        bitmap.callMethod<void>("recycle");
        if (env.checkAndClearExceptions())
            break;
        images << image;
    }
    renderer.callMethod<void>("close");
    descriptor.callMethod<void>("close");
    env.checkAndClearExceptions();
    if (images.isEmpty())
        return fail(QObject::tr("No se pudo leer el PDF."));
    return images;
}
#endif

// PDF: cada página en una capa, a 150 ppp (como mucho 64 páginas y 40 megapíxeles cada una), sobre
// blanco; la primera, arriba y la única visible.
Document* loadPdf(const QString& path, QString* error)
{
#ifdef KAINT_OPENS_PDF
    constexpr double kDpi = 150;
    QList<QImage> images;
    QSize canvas;
#ifdef KAINT_HAVE_QTPDF
    QPdfDocument pdf;
    if (pdf.load(path) != QPdfDocument::Error::None || pdf.pageCount() <= 0) {
        if (error)
            *error = pdf.status() == QPdfDocument::Status::Error && pdf.error() == QPdfDocument::Error::IncorrectPassword
                         ? QObject::tr("El PDF tiene contraseña.")
                         : QObject::tr("No se pudo leer el PDF.");
        return nullptr;
    }
    const int pages = std::min(pdf.pageCount(), 64);
    for (int i = 0; i < pages; ++i) {
        const QSize px = pdfPagePixels(pdf.pagePointSize(i), kDpi);
        QImage page(px, QImage::Format_ARGB32_Premultiplied);
        page.fill(Qt::white);
        {
            QPainter p(&page);
            p.drawImage(0, 0, pdf.render(i, px));
        }
        images << page;
        canvas = canvas.expandedTo(px);
    }
#elif defined(KAINT_HAVE_POPPLER)
    // Poppler (donde no hay Qt PDF, como Gentoo).
    const std::unique_ptr<Poppler::Document> pdf = Poppler::Document::load(path);
    if (!pdf || pdf->isLocked() || pdf->numPages() <= 0) {
        if (error)
            *error = pdf && pdf->isLocked() ? QObject::tr("El PDF tiene contraseña.") : QObject::tr("No se pudo leer el PDF.");
        return nullptr;
    }
    pdf->setRenderHint(Poppler::Document::Antialiasing);
    pdf->setRenderHint(Poppler::Document::TextAntialiasing);
    const int pages = std::min(pdf->numPages(), 64);
    for (int i = 0; i < pages; ++i) {
        const std::unique_ptr<Poppler::Page> source = pdf->page(i);
        if (!source)
            break;
        const QSizeF points = source->pageSizeF();
        const QSize px = pdfPagePixels(points, kDpi);
        // Los ppp que dan ese tamaño (menos de 150 en las páginas de más de 40 megapíxeles).
        const QImage rendered = source->renderToImage(72.0 * px.width() / std::max(points.width(), 1.0),
                                                      72.0 * px.height() / std::max(points.height(), 1.0), 0, 0,
                                                      px.width(), px.height());
        if (rendered.isNull())
            break;
        QImage page(px, QImage::Format_ARGB32_Premultiplied);
        page.fill(Qt::white);
        {
            QPainter p(&page);
            p.drawImage(0, 0, rendered);
        }
        images << page;
        canvas = canvas.expandedTo(px);
    }
    if (images.isEmpty()) {
        if (error)
            *error = QObject::tr("No se pudo leer el PDF.");
        return nullptr;
    }
#else
    images = androidPdfPages(path, kDpi, 64, error);
    if (images.isEmpty())
        return nullptr;
    for (const QImage& page : std::as_const(images))
        canvas = canvas.expandedTo(page.size());
#endif
    QList<LayerPtr> layers;
    for (int i = int(images.size()) - 1; i >= 0; --i) {
        auto layer = std::make_shared<Layer>(QObject::tr("Página %1").arg(i + 1), canvas);
        Raster::blit(layer->image, images[i].convertToFormat(kLayerFormat), QPoint(0, 0));
        layer->props.visible = i == 0;
        layers << layer;
    }
    auto* doc = new Document(canvas);
    doc->replaceState(canvas, layers, int(layers.size()) - 1);
    doc->setDpi(kDpi);
    return doc;
#else
    Q_UNUSED(path);
    if (error)
        *error = QObject::tr("Esta versión de Kaint no abre PDF (se compiló sin Qt PDF).");
    return nullptr;
#endif
}

} // namespace

Document* load(const QString& path, QString* error)
{
    Document* doc = nullptr;
    QString warning;
    if (const auto type = pluginType(path, false)) {
        doc = PaintJs::decode(*type, path, error);
    } else if (isPsd(suffixOf(path))) {
        doc = Psd::load(path, error, &warning);
    } else if (suffixOf(path) == QLatin1String("ora")) {
        doc = Ora::load(path, error);
    } else if (suffixOf(path) == QLatin1String("pdn")) {
        doc = Pdn::load(path, error);
    } else if (suffixOf(path) == QLatin1String("pdf")) {
        doc = loadPdf(path, error);
    } else if (isAnimation(path)) {
        const Gif::Animation anim = Gif::read(path, error);
        if (anim.frames.isEmpty())
            return nullptr;
        if (anim.frames.size() == 1) {
            doc = Document::createFromImage(anim.frames.first().image, QObject::tr("Fondo"));
        } else {
            doc = Document::createFromImage(anim.frames.first().image,
                                            Gif::nameWithDelay(QObject::tr("Fotograma 1"), anim.frames.first().delayMs));
            for (int i = 1; i < anim.frames.size(); ++i) {
                const QString name = Gif::nameWithDelay(QObject::tr("Fotograma %1").arg(i + 1), anim.frames[i].delayMs);
                doc->insertLayer(i, std::make_shared<Layer>(name, anim.frames[i].image));
            }
            doc->setActiveIndex(0);
        }
        // Un GIF quieto no trae el bloque de repeticiones (y Qt lo da como «una sola vez»): si se
        // anima después (el editor de GIF), debe repetirse sin fin, como cualquier GIF nuevo; si no,
        // se veía una vez y se quedaba quieto.
        doc->setGifLoops(anim.frames.size() > 1 ? anim.loops : 0);
    } else if (gimpMulti(suffixOf(path).toLatin1()) || isPostScript(suffixOf(path))) {
        // Cursor de X11, cursor animado, DCX y PostScript: cada imagen, una capa (los fotogramas con su
        // duración en el nombre, como un GIF; las páginas, «Página 1»...), arriba a la izquierda.
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = file.errorString();
            return nullptr;
        }
        const QByteArray data = file.readAll();
        const QString suffix = suffixOf(path);
        QList<int> delays;
        const bool pages = suffix == QLatin1String("dcx") || isPostScript(suffix);
        const QList<QImage> images = isPostScript(suffix)            ? PostScript::decode(data, error)
                                     : suffix == QLatin1String("dcx") ? Dcx::decode(data, error)
                                     : suffix == QLatin1String("xmc") ? XCursor::decode(data, &delays, error)
                                                                      : Ani::decode(data, &delays, error);
        if (images.isEmpty())
            return nullptr;
        QSize canvas;
        for (const QImage& img : images)
            canvas = canvas.expandedTo(img.size());
        QList<LayerPtr> layers;
        for (int i = 0; i < images.size(); ++i) {
            const QString name = images.size() == 1 ? QObject::tr("Fondo")
                                 : pages ? QObject::tr("Página %1").arg(i + 1)
                                                                  : Gif::nameWithDelay(QObject::tr("Fotograma %1").arg(i + 1), delays.value(i, 100));
            auto layer = std::make_shared<Layer>(name, canvas);
            Raster::blit(layer->image, images[i].convertToFormat(kLayerFormat), QPoint(0, 0));
            layers << layer;
        }
        // (La primera página o el primer fotograma, arriba: como el GIF, el fotograma 1 es la capa de abajo.)
        if (pages)
            std::reverse(layers.begin(), layers.end());
        doc = new Document(canvas);
        doc->replaceState(canvas, layers, pages ? int(layers.size()) - 1 : 0);
        if (images.first().dotsPerMeterX() > 0)
            doc->setDpi(images.first().dotsPerMeterX() * 0.0254);
    } else if (isIcon(path) || suffixOf(path) == QLatin1String("cur")) {
        // Como GIMP: cada versión del icono (cada tamaño) es una capa, de la más pequeña (abajo) a la
        // más grande (arriba), arriba a la izquierda del lienzo del tamaño de la más grande.
        QList<QImage> images = Ico::readAll(path, error);
        if (images.isEmpty())
            return nullptr;
        std::sort(images.begin(), images.end(),
                  [](const QImage& a, const QImage& b) { return qint64(a.width()) * a.height() < qint64(b.width()) * b.height(); });
        if (images.size() == 1) {
            doc = Document::createFromImage(images.first(), QObject::tr("Fondo"));
        } else {
            QSize canvas;
            for (const QImage& img : std::as_const(images))
                canvas = canvas.expandedTo(img.size());
            QList<LayerPtr> layers;
            for (const QImage& img : std::as_const(images)) {
                auto layer = std::make_shared<Layer>(Ico::layerName(img.size()), canvas);
                Raster::blit(layer->image, img.convertToFormat(kLayerFormat), QPoint(0, 0));
                layers << layer;
            }
            doc = new Document(canvas);
            doc->replaceState(canvas, layers, int(layers.size()) - 1);
        }
    } else {
        const QImage image = readImage(path, error);
        if (image.isNull())
            return nullptr;
        doc = Document::createFromImage(image, QObject::tr("Fondo"));
        if (image.dotsPerMeterX() > 0)
            doc->setDpi(image.dotsPerMeterX() * 0.0254);
        if (image.colorSpace().isValid())
            doc->setColorSpace(image.colorSpace());
        if (suffixOf(path) == QLatin1String("png") && !image.textKeys().isEmpty()) {
            QVariantMap text;
            for (const QString& key : image.textKeys())
                text.insert(key, image.text(key));
            doc->setProperty(kPngTextProperty, text);
        }
    }
    if (doc) {
        doc->setFilePath(path);
        doc->undoStack()->setClean();
        // Convertido al abrir (un PSB, uno de 16 bits, con grupos...): una imagen nueva, para que
        // guardar no pise el original con menos cosas.
        if (!warning.isEmpty()) {
            doc->setFilePath(QString());
            doc->setUntitledName(QFileInfo(path).completeBaseName());
            doc->setProperty(kImportWarningProperty, warning);
        }
    }
    return doc;
}

bool canOpen(const QString& path)
{
    const QStringList readable = supportedReadSuffixes();
    return readable.contains(suffixOf(path)) || readable.contains(QFileInfo(path).suffix().toLower());
}

bool hasBitDepth(const QString& path)
{
    static const QStringList list{QStringLiteral("png"), QStringLiteral("bmp"), QStringLiteral("tga"), QStringLiteral("pcx")};
    return list.contains(suffixOf(path));
}

int automaticBitDepth(const QImage& image)
{
    for (int y = 0; y < image.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(row[x]) != 255)
                return 32;
    }
    return 24;
}

QImage toIndexed8(const QImage& image, int dither, int alphaThreshold, bool transparentSlot, int algorithm, int maxColors)
{
    maxColors = std::clamp(maxColors, 2, 256);
    // Paleta óptima con el mismo cuantificador que el efecto Cuantificar.
    const Effect* quantize = Effects::find(QStringLiteral("quantize"));
    QImage img = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < img.height(); ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(row[x]) < alphaThreshold)
                row[x] = 0;
            else
                row[x] = qUnpremultiply(row[x]) | 0xff000000u;
        }
    }
    bool transparent = false;
    for (int y = 0; y < img.height() && !transparent; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(row[x]) == 0) {
                transparent = true;
                break;
            }
    }
    if (quantize) {
        ParamValues v = Effects::defaults(*quantize);
        v.insert(QStringLiteral("colors"), transparent || transparentSlot ? maxColors - 1 : maxColors);
        v.insert(QStringLiteral("algorithm"), std::clamp(algorithm, 0, 1));
        v.insert(QStringLiteral("dither"), std::clamp(dither, 0, 8));
        const std::atomic_bool never{false};
        img = Effects::apply(*quantize, img, Selection(), v, EffectContext(), never);
    }
    QImage indexed = img.convertToFormat(transparent ? QImage::Format_ARGB32 : QImage::Format_RGB32)
                         .convertToFormat(QImage::Format_Indexed8, Qt::ThresholdDither | Qt::AvoidDither);
    if (transparentSlot && !transparent && indexed.colorCount() < 256) {
        QList<QRgb> table = indexed.colorTable();
        table << 0u;
        indexed.setColorTable(table);
    }
    return indexed;
}

QImage reorderPalette(const QImage& indexed, const QList<QRgb>& order)
{
    if (indexed.format() != QImage::Format_Indexed8 || order.isEmpty())
        return indexed;
    const QList<QRgb> table = indexed.colorTable();
    // El orden pedido (solo los colores que hay) y detrás los demás.
    QList<QRgb> sorted;
    for (QRgb c : order) {
        const QRgb want = qAlpha(c) == 0 ? 0u : c;
        for (QRgb t : table)
            if ((qAlpha(t) == 0 ? 0u : t) == want && !sorted.contains(t)) {
                sorted << t;
                break;
            }
    }
    for (QRgb t : table)
        if (!sorted.contains(t))
            sorted << t;
    if (sorted == table)
        return indexed;
    QList<uchar> map(table.size(), 0);
    for (int i = 0; i < table.size(); ++i)
        map[i] = uchar(sorted.indexOf(table[i]));
    QImage out = indexed.copy();
    out.setColorTable(sorted);
    for (int y = 0; y < out.height(); ++y) {
        uchar* row = out.scanLine(y);
        for (int x = 0; x < out.width(); ++x)
            row[x] = map.value(row[x], row[x]);
    }
    return out;
}

QByteArray rawPixels(const QImage& prepared, int bitDepth)
{
    QByteArray out;
    const int w = prepared.width(), h = prepared.height();
    if (prepared.format() == QImage::Format_Indexed8) {
        const int bits = bitDepth == 1 || bitDepth == 2 || bitDepth == 4 ? bitDepth : 8;
        const int perByte = 8 / bits;
        const int rowBytes = (w + perByte - 1) / perByte;
        out.resize(qsizetype(rowBytes) * h, '\0');
        for (int y = 0; y < h; ++y) {
            const uchar* src = prepared.constScanLine(y);
            uchar* dst = reinterpret_cast<uchar*>(out.data()) + qsizetype(rowBytes) * y;
            for (int x = 0; x < w; ++x) {
                const int shift = 8 - bits * (x % perByte + 1);
                dst[x / perByte] |= uchar((src[x] & ((1 << bits) - 1)) << shift);
            }
        }
        return out;
    }
    if (bitDepth == 16) {
        out.reserve(qsizetype(w) * h * 2);
        const QImage rgb = prepared.convertToFormat(QImage::Format_RGB32);
        for (int y = 0; y < h; ++y) {
            const QRgb* row = reinterpret_cast<const QRgb*>(rgb.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                const quint16 v = quint16(((qRed(row[x]) >> 3) << 10) | ((qGreen(row[x]) >> 3) << 5) | (qBlue(row[x]) >> 3));
                out.append(char(v & 0xff));
                out.append(char(v >> 8));
            }
        }
        return out;
    }
    // 24 y 32 bits: azul, verde, rojo (y alfa), como en el BMP.
    const bool alpha = bitDepth == 32 || (bitDepth == 0 && prepared.hasAlphaChannel());
    const QImage img = prepared.convertToFormat(QImage::Format_ARGB32);
    out.reserve(qsizetype(w) * h * (alpha ? 4 : 3));
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            out.append(char(qBlue(row[x])));
            out.append(char(qGreen(row[x])));
            out.append(char(qRed(row[x])));
            if (alpha)
                out.append(char(qAlpha(row[x])));
        }
    }
    return out;
}

bool supportsInterlace(const QString& path)
{
    return suffixOf(path) == QLatin1String("png");
}

QImage prepare(const QImage& flattened, const QString& path, const SaveOptions& options)
{
    // GIF e ICO se preparan al codificar (paleta por fotograma, varios tamaños).
    if (isAnimation(path) || isIcon(path))
        return flattened.convertToFormat(QImage::Format_ARGB32);
    const QString suffix = suffixOf(path);
    int depth = hasBitDepth(path) ? options.bitDepth : 32;
    if (depth == 0)
        depth = automaticBitDepth(flattened);
    // (BMP de 32 bits, con transparencia, solo si se pide; el automático sigue siendo de 24.)
    if (!supportsAlpha(path) && depth == 32 && !(suffix == QLatin1String("bmp") && options.bitDepth == 32))
        depth = 24;

    if (depth == 8)
        return reorderPalette(toIndexed8(flattened, options.dither, options.alphaThreshold, false, options.quantization),
                              options.paletteOrder);
    // XPM: transparencia de 1 bit, con el umbral de alfa, como el GIF (Qt solo dejaba transparente el
    // alfa 0: lo semitransparente salía opaco, con su color sin mezclar).
    if (suffix == QLatin1String("xpm")) {
        QImage out = flattened.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < out.height(); ++y) {
            QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
            for (int x = 0; x < out.width(); ++x)
                row[x] = qAlpha(row[x]) < options.alphaThreshold ? 0u : row[x] | 0xff000000u;
        }
        return out;
    }
    // Icono de macOS: solo cuadrados de 16 a 1024 píxeles de lado potencia de dos (Qt deformaba los
    // demás, y uno de 37 × 23 quedaba en 16 × 16): la imagen, centrada en el cuadrado más pequeño que
    // la contenga (y reducida si pasa de 1024).
    if (suffix == QLatin1String("icns")) {
        QImage image = flattened.convertToFormat(QImage::Format_ARGB32);
        if (std::max(image.width(), image.height()) > 1024)
            image = image.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
        int side = 16;
        while (side < std::max(image.width(), image.height()))
            side *= 2;
        if (image.size() == QSize(side, side))
            return image;
        QImage square(side, side, QImage::Format_ARGB32);
        square.fill(0u);
        const int left = (side - image.width()) / 2, top = (side - image.height()) / 2;
        for (int y = 0; y < image.height(); ++y)
            std::copy_n(reinterpret_cast<const QRgb*>(image.constScanLine(y)), image.width(),
                        reinterpret_cast<QRgb*>(square.scanLine(top + y)) + left);
        return square;
    }
    // BMP de 1, 2 y 4 bits (2, 4 y 16 colores, sin transparencia) y de 16 (X1R5G5B5).
    if (suffix == QLatin1String("bmp") && (depth == 1 || depth == 2 || depth == 4 || depth == 16)) {
        QImage opaque(flattened.size(), QImage::Format_RGB32);
        opaque.fill(Qt::white);
        QPainter p(&opaque);
        p.drawImage(0, 0, flattened);
        p.end();
        if (depth == 16)
            return opaque;
        return reorderPalette(toIndexed8(opaque, options.dither, options.alphaThreshold, false, options.quantization, 1 << depth),
                              options.paletteOrder);
    }
    if (depth == 24) {
        QImage opaque(flattened.size(), QImage::Format_RGB32);
        opaque.fill(Qt::white);
        QPainter p(&opaque);
        p.drawImage(0, 0, flattened);
        p.end();
        return suffix == QLatin1String("png") || suffix == QLatin1String("bmp") || suffix == QLatin1String("tga")
                   ? opaque.convertToFormat(QImage::Format_RGB888)
                   : opaque;
    }
    return flattened.convertToFormat(QImage::Format_ARGB32);
}

QByteArray encode(const QImage& prepared, const QString& path, const SaveOptions& options, QString* error)
{
    if (isAnimation(path))
        return encodeAnimation({Gif::Frame{prepared, options.frameDelay}}, options, error);
    if (isIcon(path)) {
        QByteArray icon = Ico::encode(prepared, options.icoSizes, error);
        // Cursor: tipo 2 y, en cada entrada, el punto activo (arriba a la izquierda) en lugar de los
        // planos y los bits por píxel.
        if (suffixOf(path) == QLatin1String("cur") && icon.size() >= 6) {
            icon[2] = 2;
            const int entries = uchar(icon[4]) | uchar(icon[5]) << 8;
            for (int i = 0; i < entries && 6 + i * 16 + 8 <= icon.size(); ++i)
                for (int k = 4; k < 8; ++k)
                    icon[6 + i * 16 + k] = 0;
        }
        return icon;
    }
    if (options.interlaced && supportsInterlace(path)) {
        QByteArray png = Png::encode(prepared, true);
        if (png.isEmpty() && error)
            *error = QObject::tr("No se pudo comprimir la imagen.");
        return png;
    }
    const QString format = suffixOf(path);
    // BMP con la profundidad elegida, tal cual (Qt escribía 4 bits si había pocos colores aunque se
    // pidieran 8, y 24 si no había transparencia aunque se pidieran 32).
    // Sin cabecera: solo los píxeles.
    if (format == QLatin1String("bmp") && options.rawPixels)
        return rawPixels(prepared, options.bitDepth);
    if (format == QLatin1String("bmp") && options.bitDepth > 0) {
        const QByteArray bmp = BmpLow::encode(prepared, options.bitDepth);
        if (bmp.isEmpty() && error)
            *error = QObject::tr("No se pudo comprimir la imagen.");
        return bmp;
    }
    if (format == QLatin1String("pdf")) {
        const QByteArray pdf = PdfExport::encode(prepared);
        if (pdf.isEmpty() && error)
            *error = QObject::tr("No se pudo crear el PDF.");
        return pdf;
    }
    if (ModernFormats::canWrite(format))
        return ModernFormats::encode(format, prepared, options.quality, error);
    if (wicWrites(format))
        return Wic::encode(prepared, format, options.quality, error);
    if (ffmpegWrites(format))
        return FfmpegImage::encode(format, prepared, options.quality, error);
    if (gimpMulti(format.toLatin1()) || gimpExport(format.toLatin1())) {
        const QByteArray own = encodeOwn(format, prepared, QFileInfo(path).completeBaseName());
        if (own.isEmpty() && error)
            *error = QObject::tr("No se pudo comprimir la imagen.");
        return own;
    }
    if (ownReader(format)) {
        if (format == QLatin1String("tga") && (prepared.width() > 0xffff || prepared.height() > 0xffff)) {
            if (error)
                *error = QObject::tr("TGA admite imágenes de hasta 65535 × 65535 píxeles.");
            return {};
        }
        if ((format == QLatin1String("pcx") || format == QLatin1String("sgi"))
            && (prepared.width() > 0xffff || prepared.height() > 0xffff)) {
            if (error)
                *error = QObject::tr("Este formato admite imágenes de hasta 65535 × 65535 píxeles.");
            return {};
        }
        const QByteArray own = encodeOwn(format, prepared, QFileInfo(path).completeBaseName());
        if (own.isEmpty() && error)
            *error = QObject::tr("No se pudo comprimir la imagen.");
        return own;
    }
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, writerFormat(format));
    if (supportsQuality(path))
        writer.setQuality(options.quality);
    if (format == QLatin1String("tiff"))
        writer.setCompression(1);
    if (!writer.write(prepared)) {
        if (error)
            *error = writer.errorString();
        return {};
    }
    return data;
}

bool save(const Document* doc, const QString& path, const SaveOptions& options, QString* error)
{
    if (const auto type = pluginType(path, true))
        return PaintJs::encode(*type, doc, path, error);
    if (suffixOf(path) == QLatin1String("pdn"))
        return Pdn::save(doc, path, error);
    if (isPsd(suffixOf(path)))
        return Psd::save(doc, path, error);
    if (isLayered(path))
        return Ora::save(doc, path, error);

    QByteArray data;
    // Un icono con una capa por versión (como al abrirlo, «32 × 32»...): cada capa, su tamaño.
    if (isIcon(path) && doc->layerCount() > 1) {
        QList<QImage> versions;
        for (const LayerPtr& layer : doc->layers()) {
            QSize size;
            if (!Ico::sizeFromLayerName(layer->props.name, &size)) {
                versions.clear();
                break;
            }
            if (layer->props.visible)
                versions << layer->image.copy(QRect(QPoint(0, 0), size));
        }
        if (!versions.isEmpty()) {
            data = Ico::encodeImages(versions, error);
            if (suffixOf(path) == QLatin1String("cur") && data.size() >= 6) {
                data[2] = 2;
                const int entries = uchar(data[4]) | uchar(data[5]) << 8;
                for (int i = 0; i < entries && 6 + i * 16 + 8 <= data.size(); ++i)
                    for (int k = 4; k < 8; ++k)
                        data[6 + i * 16 + k] = 0;
            }
            return !data.isEmpty() && writeFile(path, data, error);
        }
    }
    if (isAnimation(path) && options.animation && doc->layerCount() > 1)
        return saveAnimation(animationFrames(doc, options.frameDelay, options.gifHiddenLayers), path, options, error);
    // Cursores animados (cada capa, un fotograma, como en el GIF) y DCX (cada capa visible, una página,
    // de arriba abajo).
    if (gimpMulti(suffixOf(path).toLatin1()) && doc->layerCount() > 1) {
        const QString suffix = suffixOf(path);
        QList<QImage> images;
        QList<int> delays;
        if (suffix == QLatin1String("dcx")) {
            for (int i = doc->layerCount() - 1; i >= 0; --i)
                if (doc->layer(i)->props.visible)
                    images << doc->layer(i)->image;
        } else {
            for (const Gif::Frame& f : animationFrames(doc, options.frameDelay, options.gifHiddenLayers)) {
                images << f.image;
                delays << f.delayMs;
            }
        }
        if (!images.isEmpty()) {
            data = suffix == QLatin1String("dcx") ? Dcx::encode(images)
                   : suffix == QLatin1String("xmc") ? XCursor::encode(images, delays, error)
                                                    : Ani::encode(images, delays, error);
            return !data.isEmpty() && writeFile(path, data, error);
        }
    }
    QImage image = prepare(doc->flattened(), path, options);
    const int dpm = int(std::round(doc->dpi() / 0.0254));
    image.setDotsPerMeterX(dpm);
    image.setDotsPerMeterY(dpm);
    if (doc->colorSpace().isValid() && doc->colorSpace() != QColorSpace(QColorSpace::SRgb))
        image.setColorSpace(doc->colorSpace());
    if (suffixOf(path) == QLatin1String("png")) {
        const QVariantMap text = doc->property(kPngTextProperty).toMap();
        for (auto it = text.constBegin(); it != text.constEnd(); ++it)
            image.setText(it.key(), it.value().toString());
    }
    data = encode(image, path, options, error);
    if (data.isEmpty())
        return false;
    return writeFile(path, data, error);
}

QByteArray encodeAnimation(QList<Gif::Frame> frames, const SaveOptions& options, QString* error)
{
    for (Gif::Frame& f : frames)
        if (f.delayMs <= 0)
            f.delayMs = options.frameDelay;
    Gif::Options o;
    o.dither = options.dither;
    o.alphaThreshold = options.alphaThreshold;
    o.loops = options.loops;
    o.quantization = options.quantization;
    o.globalPalette = options.gifGlobalPalette;
    o.stack = options.gifStack;
    o.progress = options.progress;
    return Gif::encode(Gif::applyEffects(frames, options.gifEffects), o, error);
}

bool saveAnimation(const QList<Gif::Frame>& frames, const QString& path, const SaveOptions& options, QString* error)
{
    const QByteArray data = encodeAnimation(frames, options, error);
    return !data.isEmpty() && writeFile(path, data, error);
}

namespace {

// Con varias pistas (editor de GIF): en cada momento, el fotograma de cada pista que toca, uno
// encima de otro (las de número más alto, arriba), con sus puntos clave. Un fotograma nuevo cada
// vez que cambia alguno (o cada stepMs mientras alguno se mueve).
QList<Gif::Frame> trackFrames(const Document* doc, int defaultDelay, bool withHidden)
{
    struct Span {
        const Layer* layer;
        int start, end;
    };
    int tracks = 0;
    for (const LayerPtr& l : doc->layers())
        tracks = std::max(tracks, l->props.track + 1);
    QList<QList<Span>> byTrack(tracks);
    QList<int> ends(tracks, 0);
    QList<int> cuts{0};
    for (const LayerPtr& l : doc->layers()) {
        const int k = l->props.track;
        const int delay = std::max(Gif::kMinEditDelayMs, Gif::delayFromName(l->props.name, defaultDelay));
        const int start = ends[k] + std::max(0, l->props.gap);
        const Span span{l.get(), start, start + delay};
        ends[k] = span.end;
        if (!l->props.visible && !withHidden)
            continue;
        byTrack[k] << span;
        cuts << span.start << span.end;
        if (l->props.motion && l->props.motion->animated()) {
            const int step = std::max(10, l->props.motion->stepMs);
            for (int t = span.start + step; t < span.end; t += step)
                cuts << t;
        }
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    QList<Gif::Frame> frames;
    for (int c = 0; c + 1 < cuts.size(); ++c) {
        const int t = cuts[c];
        // (Con la opacidad y el modo de fusión de cada clip.)
        QImage canvas(doc->size(), kLayerFormat);
        canvas.fill(kTransparent);
        for (const QList<Span>& track : std::as_const(byTrack))
            for (const Span& s : track) {
                if (t < s.start || t >= s.end)
                    continue;
                QImage image = s.layer->image;
                if (s.layer->props.motion && !s.layer->props.motion->isEmpty())
                    image = Motion::render(image, s.layer->props.motion->sample(t - s.start));
                blendImage(canvas, QPoint(0, 0), image.convertToFormat(kLayerFormat), s.layer->props.blend, s.layer->props.opacity);
                break;
            }
        Gif::Frame f;
        f.image = canvas;
        f.delayMs = cuts[c + 1] - t;
        // Los que no cambian respecto al anterior se juntan (dura más).
        if (!frames.isEmpty() && frames.last().image == f.image)
            frames.last().delayMs += f.delayMs;
        else
            frames << f;
    }
    return frames;
}

} // namespace

QList<Gif::Frame> animationFrames(const Document* doc, int defaultDelay, bool withHidden)
{
    // Varias pistas del editor de GIF (o fotogramas con espacio delante): se combinan.
    for (const LayerPtr& l : doc->layers())
        if (l->props.track > 0 || l->props.gap > 0) {
            QList<Gif::Frame> frames = trackFrames(doc, defaultDelay, withHidden);
            if (frames.isEmpty())
                frames << Gif::Frame{doc->flattened(), defaultDelay};
            return frames;
        }
    // Las capas visibles (y las ocultas, si se piden) de abajo arriba, cada una con su opacidad.
    QList<Gif::Frame> frames;
    for (const LayerPtr& layer : doc->layers()) {
        if (!layer->props.visible && !withHidden)
            continue;
        const int delay = Gif::delayFromName(layer->props.name, defaultDelay);
        // Un fotograma con puntos clave (editor de GIF): varios, uno cada poco, con la imagen movida.
        QList<std::pair<QImage, int>> parts;
        if (layer->props.motion && !layer->props.motion->isEmpty())
            parts = Motion::expand(layer->image, *layer->props.motion, std::max(Gif::kMinEditDelayMs, delay));
        else
            parts.append({layer->image, delay});
        for (const auto& [image, length] : std::as_const(parts)) {
            Gif::Frame f;
            f.hidden = !layer->props.visible;
            f.delayMs = length;
            f.image = image;
            if (layer->props.opacity < 255) {
                f.image = image.copy();
                for (int y = 0; y < f.image.height(); ++y) {
                    QRgb* row = reinterpret_cast<QRgb*>(f.image.scanLine(y));
                    for (int x = 0; x < f.image.width(); ++x)
                        row[x] = (row[x] & 0x00ffffffu) | (quint32(qAlpha(row[x]) * layer->props.opacity / 255) << 24);
                }
            }
            frames << f;
        }
    }
    if (frames.isEmpty())
        frames << Gif::Frame{doc->flattened(), defaultDelay};
    return frames;
}

} // namespace ImageIO

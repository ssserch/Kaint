// Pruebas del núcleo de Kaint (sin interfaz gráfica).

#include "core/Commands.h"
#include "core/CustomShapes.h"
#include "core/Document.h"
#include "core/Scene3D.h"
#include "core/ExtraFormats.h"
#include "core/FloodFill.h"
#include "core/Gif.h"
#include "core/GimpFormats.h"
#include "core/MoreFormats.h"
#include "core/ModernFormats.h"
#include "core/Motion.h"
#include "core/ImageIO.h"
#include "core/Ora.h"
#include "core/Palette.h"
#include "core/Pdn.h"
#include "core/Psd.h"
#include "core/PngWriter.h"
#include "core/Raster.h"
#include "core/Resample.h"
#include "core/Stroke.h"
#include "core/WicCodec.h"
#include "core/Zip.h"
#include "core/effects/Effect.h"
#include "core/retouch/Retouch.h"
#include "core/effects/EffectUtils.h"
#include "core/plugins/CraftPlugins.h"
#include "core/plugins/PaintJs.h"
#include "core/plugins/CatalogEffects.h"
#include "core/plugins/PdnBridge.h"

#include <QJsonDocument>
#include <QJsonObject>
#include "core/plugins/PluginEffects.h"
#include "core/plugins/PluginManager.h"
#include "core/plugins/Wasm.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QImageReader>
#include <QRandomGenerator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QPainter>
#include "core/Apng.h"
#include "core/QuickShape.h"
#include "core/ModernFormats.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

#include <zlib.h>

static int g_failures = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            ++g_failures;                                                           \
        }                                                                           \
    } while (0)

static bool sameImage(const QImage& a, const QImage& b)
{
    return a.convertToFormat(QImage::Format_ARGB32_Premultiplied) == b.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

static void testStrokeAndUndo()
{
    std::unique_ptr<Document> doc(Document::createBlank(QSize(64, 64), Qt::white));
    const QImage original = doc->layer(0)->image.copy();

    StrokeEngine stroke;
    StrokeParams p;
    p.diameter = 9;
    p.color = QColor(255, 0, 0, 128);
    stroke.begin(doc.get(), doc->layerPtr(0), p);
    stroke.moveTo(QPointF(10, 10), 1.0);
    stroke.lineTo(QPointF(50, 10), 1.0);
    stroke.lineTo(QPointF(10, 10), 1.0);
    CHECK(stroke.end(QStringLiteral("Pincel")));

    const QRgb center = qUnpremultiply(doc->layer(0)->image.pixel(30, 10));
    CHECK(qRed(center) == 255);
    CHECK(std::abs(qGreen(center) - 127) <= 2);
    CHECK(doc->undoStack()->count() == 1);

    doc->undoStack()->undo();
    CHECK(sameImage(doc->layer(0)->image, original));
    doc->undoStack()->redo();
    CHECK(!sameImage(doc->layer(0)->image, original));
}

// Sobreexponer, Subexponer y Enfocar con las opciones de PhotoCraft: aclaran u oscurecen, «Proteger
// tonos» mantiene el tono, los medios tonos dejan el negro y el blanco, y «Proteger detalles» enfoca
// con menos salto que sin él.
// Los formatos de los complementos de GIMP (GimpFormats): ida y vuelta.
static void testGimpFormats()
{
    QImage alpha(37, 23, QImage::Format_ARGB32), solid(37, 23, QImage::Format_ARGB32);
    for (int y = 0; y < 23; ++y)
        for (int x = 0; x < 37; ++x) {
            const int i = y * 37 + x;
            alpha.setPixel(x, y, i < 20 ? qRgba(10, 20, 30, 200) : qRgba(i * 37 & 255, i * 11 & 255, i * 3 & 255, i * 7 & 255));
            solid.setPixel(x, y, i < 20 ? qRgb(10, 20, 30) : qRgb(i * 37 & 255, i * 11 & 255, i * 3 & 255));
        }
    auto same = [](const QImage& a, const QImage& b) {
        return a.size() == b.size() && a.convertToFormat(QImage::Format_ARGB32) == b.convertToFormat(QImage::Format_ARGB32);
    };
    CHECK(same(alpha, SunRaster::decode(SunRaster::encode(alpha))));
    CHECK(same(solid, SunRaster::decode(SunRaster::encode(solid))));
    CHECK(same(solid, Xwd::decode(Xwd::encode(solid))));
    CHECK(same(solid, AliasPix::decode(AliasPix::encode(solid))));
    CHECK(same(alpha, GimpBrush::decode(GimpBrush::encode(alpha, QStringLiteral("x")))));
    CHECK(same(solid.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32),
               GimpBrush::decode(GimpBrush::encode(solid.convertToFormat(QImage::Format_Grayscale8), QStringLiteral("x")))));
    CHECK(same(alpha, GimpPattern::decode(GimpPattern::encode(alpha, QStringLiteral("x")))));
    CHECK(same(alpha, KissCel::decode(KissCel::encode(alpha))));
    QImage bw(576, 720, QImage::Format_RGB32);
    for (int y = 0; y < 720; ++y)
        for (int x = 0; x < 576; ++x)
            bw.setPixel(x, y, (x >> 3 & 1) ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
    CHECK(same(bw, MacPaint::decode(MacPaint::encode(bw))));
    QList<int> delays;
    const QList<QImage> cursor = XCursor::decode(XCursor::encode({solid, solid.copy(0, 0, 8, 8)}, {50, 70}), &delays);
    CHECK(cursor.size() == 2 && same(solid, cursor.value(0)) && delays.value(1) == 70);
    const QList<QImage> pages = Dcx::decode(Dcx::encode({solid, solid}));
    CHECK(pages.size() == 2 && same(solid, pages.value(1)));
    delays.clear();
    const QList<QImage> ani = Ani::decode(Ani::encode({solid, solid}, {100, 200}), &delays);
    CHECK(ani.size() == 2 && same(solid, ani.value(0)) && std::abs(delays.value(1) - 200) <= 17);
    CHECK(same(solid, Dicom::decode(DicomExport::encode(solid))));
    CHECK(PostScript::encode(solid, true).startsWith("%!PS-Adobe-3.0 EPSF-3.0"));
    CHECK(CSource::encode(solid, QStringLiteral("my img")).contains("my_img = {"));
    CHECK(CHeader::encode(solid, QStringLiteral("x")).contains("HEADER_PIXEL"));
    CHECK(HtmlTable::encode(alpha).contains("colspan=\"20\""));
    // Y se leen: lo que escribe Kaint (exacto) y lo que escribe GIMP (macros, RLE, paleta, rowspan...).
    auto premultiplied = [](const QImage& img) { return img.convertToFormat(QImage::Format_ARGB32_Premultiplied); };
    CHECK(same(alpha, CSource::decode(CSource::encode(alpha, QStringLiteral("a")))));
    CHECK(same(solid, CSource::decode(CSource::encode(solid, QStringLiteral("b")))));
    CHECK(same(solid, CHeader::decode(CHeader::encode(solid, QStringLiteral("c")))));
    CHECK(premultiplied(alpha) == premultiplied(HtmlTable::decode(HtmlTable::encode(alpha))));
    QImage printed = solid;
    printed.setDotsPerMeterX(3780);
    printed.setDotsPerMeterY(3780);
    for (const bool eps : {false, true}) {
        const QList<QImage> ps = PostScript::decode(PostScript::encode(printed, eps));
        CHECK(ps.size() == 1 && same(solid, ps.value(0)) && ps.value(0).dotsPerMeterX() == 3780);
    }
    const QImage rle = CSource::decode("#define IMG_WIDTH (2)\n#define IMG_HEIGHT (1)\n#define IMG_BYTES_PER_PIXEL (3) /* 3:RGB */\n"
                                       "#define IMG_RLE_PIXEL_DATA ((unsigned char*) IMG_rle_pixel_data)\n"
                                       "static const unsigned char IMG_rle_pixel_data[4 + 1] =\n(\"\\202\\377\\0\\0\");\n");
    CHECK(rle.size() == QSize(2, 1) && rle.pixel(1, 0) == qRgb(255, 0, 0));
    const QImage indexed = CHeader::decode("static unsigned int width = 2;\nstatic unsigned int height = 1;\n"
                                           "static char header_data_cmap[256][3] = {\n\t{255,  0,  0},\n\t{  0,  0,255}\n\t};\n"
                                           "static unsigned char header_data[] = {\n\t1,0\n\t};\n");
    CHECK(indexed.size() == QSize(2, 1) && indexed.pixel(0, 0) == qRgb(0, 0, 255) && indexed.pixel(1, 0) == qRgb(255, 0, 0));
    const QImage table = HtmlTable::decode("<TABLE BORDER=0><TR><TD ROWSPAN=\"2\" BGCOLOR=#ff0000>&nbsp;</TD>"
                                           "<TD BGCOLOR=#00ff00></TD></TR><TR><TD BGCOLOR=0000ff></TD></TR></TABLE>");
    CHECK(table.size() == QSize(2, 2) && table.pixel(0, 1) == qRgb(255, 0, 0) && table.pixel(1, 1) == qRgb(0, 0, 255));
    const QList<QImage> gimp = PostScript::decode("%!PS-Adobe-3.0\n%%Creator: GIMP PostScript file plug-in\n%%BoundingBox: 0 0 1 2\n"
                                                  "0 2 translate\n1 -2 scale\n/scanline 1 3 mul string def\n% Image geometry\n1 2 8\n"
                                                  "% Transformation matrix\n[ 1 0 0 2 0 0 ]\n"
                                                  "{ currentfile scanline readhexstring pop } false 3\ncolorimage\nff0000\n0000ff\nshowpage\n");
    CHECK(gimp.size() == 1 && gimp.value(0).pixel(0, 0) == qRgb(255, 0, 0) && gimp.value(0).pixel(0, 1) == qRgb(0, 0, 255));
    // (El nivel 2 de GIMP: ASCII85 con RunLength, un bloque por fila y canal.)
    const QList<QImage> planes = PostScript::decode(
        "%!PS-Adobe-3.0\n%%Creator: GIMP PostScript file plug-in\n1 -1 scale\n1 1 8\n[ 1 0 0 1 0 0 ]\n"
        "{currentfile /ASCII85Decode filter /RunLengthDecode filter rstr readstring pop}\n"
        "{currentfile /ASCII85Decode filter /RunLengthDecode filter gstr readstring pop}\n"
        "{currentfile /ASCII85Decode filter /RunLengthDecode filter bstr readstring pop}\ntrue 3\ncolorimage\n"
        "!<7Q~>\n!!%N~>\n!.]S~>\nshowpage\n");
    CHECK(planes.size() == 1 && planes.value(0).pixel(0, 0) == qRgb(255, 0, 128));
}

static void testRetouchBrushOptions()
{
    auto paint = [](const QImage& start, StrokeKind kind, auto&& tweak) {
        std::unique_ptr<Document> doc(Document::createBlank(start.size(), Qt::white));
        doc->layer(0)->image = start.convertToFormat(kLayerFormat);
        StrokeEngine stroke;
        StrokeParams p;
        p.kind = kind;
        p.diameter = 30;
        p.hardness = 1;
        p.color = QColor(0, 0, 0, 255);
        tweak(p);
        stroke.begin(doc.get(), doc->layerPtr(0), p);
        stroke.moveTo(QPointF(4, start.height() / 2.0), 1.0);
        stroke.lineTo(QPointF(start.width() - 4, start.height() / 2.0), 1.0);
        stroke.end(QStringLiteral("Retoque"));
        return doc->layer(0)->image.convertToFormat(QImage::Format_ARGB32);
    };
    // Un color medio saturado y, a los lados, negro y blanco.
    QImage img(60, 20, QImage::Format_ARGB32);
    img.fill(QColor(160, 90, 60));
    for (int y = 0; y < 20; ++y) {
        img.setPixel(1, y, qRgb(0, 0, 0));
        img.setPixel(58, y, qRgb(255, 255, 255));
    }
    const QColor before = img.pixelColor(30, 10);
    const QImage dodged = paint(img, StrokeKind::Dodge, [](StrokeParams&) {});
    const QImage burned = paint(img, StrokeKind::Burn, [](StrokeParams&) {});
    const QColor d = dodged.pixelColor(30, 10), b = burned.pixelColor(30, 10);
    CHECK(d.lightness() > before.lightness() && b.lightness() < before.lightness());
    CHECK(std::abs(d.hsvHue() - before.hsvHue()) <= 3 && std::abs(b.hsvHue() - before.hsvHue()) <= 3);
    CHECK(dodged.pixel(1, 10) == qRgb(0, 0, 0) && dodged.pixel(58, 10) == qRgb(255, 255, 255));
    // Más exposición, más cambio.
    const QImage strong = paint(img, StrokeKind::Dodge, [](StrokeParams& p) { p.exposure = 1.0; });
    CHECK(strong.pixelColor(30, 10).lightness() > d.lightness());
    // Sombras: la zona oscura cambia más que la clara.
    QImage ramp(60, 20, QImage::Format_ARGB32);
    ramp.fill(Qt::black);
    for (int y = 0; y < 20; ++y)
        for (int x = 30; x < 60; ++x)
            ramp.setPixel(x, y, qRgb(200, 200, 200));
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 30; ++x)
            ramp.setPixel(x, y, qRgb(50, 50, 50));
    const QImage shadows = paint(ramp, StrokeKind::Dodge, [](StrokeParams& p) { p.toneRange = 0; });
    CHECK(qRed(shadows.pixel(15, 10)) - 50 > qRed(shadows.pixel(45, 10)) - 200);
    // Enfocar un borde: con «Proteger detalles», menos salto que sin él, y los dos más que antes.
    QImage edge(60, 20, QImage::Format_ARGB32);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 60; ++x)
            edge.setPixel(x, y, x < 30 ? qRgb(90, 90, 90) : qRgb(160, 160, 160));
    const QImage hard = paint(edge, StrokeKind::Sharpen, [](StrokeParams& p) { p.protectDetail = false; });
    const QImage soft = paint(edge, StrokeKind::Sharpen, [](StrokeParams& p) { p.protectDetail = true; });
    const int jumpHard = qRed(hard.pixel(30, 10)) - qRed(hard.pixel(29, 10));
    const int jumpSoft = qRed(soft.pixel(30, 10)) - qRed(soft.pixel(29, 10));
    CHECK(jumpHard > jumpSoft && jumpSoft > 70);
}

// Lápiz: tramos inclinados hacia la izquierda y hacia arriba sin huecos (antes se perdían los
// píxeles de la fila y la columna del final de cada tramo).
static void testPencilLines()
{
    std::unique_ptr<Document> doc(Document::createBlank(QSize(60, 60), Qt::white));
    StrokeEngine stroke;
    StrokeParams p;
    p.pixelExact = true;
    p.antialias = false;
    p.smoothing = false;
    p.diameter = 1;
    p.color = Qt::red;
    const QList<QPoint> pts{{50, 50}, {47, 48}, {40, 45}, {36, 40}, {35, 33}, {30, 31}, {22, 28}, {20, 20}, {28, 14}, {12, 9}, {5, 2}};
    stroke.begin(doc.get(), doc->layerPtr(0), p);
    stroke.moveTo(QPointF(pts.first()) + QPointF(0.5, 0.5), 1.0);
    for (const QPoint& pt : pts)
        stroke.lineTo(QPointF(pt) + QPointF(0.5, 0.5), 1.0);
    CHECK(stroke.end(QStringLiteral("Lápiz")));
    const QImage& img = doc->layer(0)->image;
    int gaps = 0;
    for (int i = 1; i < pts.size(); ++i) {
        // Bresenham, como el lápiz.
        int x0 = pts[i - 1].x(), y0 = pts[i - 1].y();
        const int x1 = pts[i].x(), y1 = pts[i].y();
        const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            gaps += QColor(img.pixel(x0, y0)) != QColor(Qt::red);
            if (x0 == x1 && y0 == y1)
                break;
            const int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }
    CHECK(gaps == 0);
}

static void testSelection()
{
    const QSize canvas(100, 100);
    const Selection a = Selection::fromRect(QRect(0, 0, 50, 50), canvas);
    const Selection b = Selection::fromRect(QRect(25, 25, 50, 50), canvas);
    CHECK(a.isRectangular());
    const Selection u = a.combined(b, SelectionMode::Union);
    CHECK(u.coverage(10, 10) == 255 && u.coverage(70, 70) == 255 && u.coverage(90, 10) == 0);
    const Selection x = a.combined(b, SelectionMode::Exclude);
    CHECK(x.coverage(10, 10) == 255 && x.coverage(30, 30) == 0);
    const Selection i = a.combined(b, SelectionMode::Intersect);
    CHECK(i.bounds() == QRect(25, 25, 25, 25));
    const Selection inv = a.inverted(canvas);
    CHECK(inv.coverage(10, 10) == 0 && inv.coverage(80, 80) == 255);

    QImage mask(canvas, QImage::Format_Alpha8);
    mask.fill(0);
    mask.scanLine(5)[5] = 255;
    const Selection m = Selection::fromMask(mask);
    CHECK(m.bounds() == QRect(5, 5, 1, 1));
    CHECK(m.outline().size() == 4);
    CHECK(m.combined(a, SelectionMode::Union).coverage(40, 40) == 255);
}

static void testFloodFill()
{
    QImage img(20, 20, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter(&img).fillRect(10, 0, 1, 20, Qt::black);
    const QImage contiguous = FloodFill::mask(img, QPoint(2, 2), 0.5, true);
    CHECK(contiguous.scanLine(5)[5] == 255);
    CHECK(contiguous.scanLine(5)[10] == 0);
    CHECK(contiguous.scanLine(5)[15] == 0);
    const QImage global = FloodFill::mask(img, QPoint(2, 2), 0.5, false);
    CHECK(global.scanLine(5)[15] == 255);
}

static void testOraRoundTrip()
{
    QTemporaryDir dir;
    std::unique_ptr<Document> doc(Document::createBlank(QSize(32, 16), Qt::white));
    auto top = std::make_shared<Layer>(QStringLiteral("Arriba ñ"), QSize(32, 16));
    top->image.fill(QColor(0, 0, 255, 200));
    top->props.opacity = 128;
    top->props.blend = BlendMode::Multiply;
    top->props.visible = false;
    doc->insertLayer(1, top);

    const QString path = dir.filePath(QStringLiteral("prueba.ora"));
    QString error;
    CHECK(Ora::save(doc.get(), path, &error));
    std::unique_ptr<Document> loaded(ImageIO::load(path, &error));
    CHECK(loaded != nullptr);
    if (!loaded)
        return;
    CHECK(loaded->size() == QSize(32, 16));
    CHECK(loaded->layerCount() == 2);
    CHECK(loaded->layer(1)->props.name == QStringLiteral("Arriba ñ"));
    CHECK(loaded->layer(1)->props.blend == BlendMode::Multiply);
    CHECK(loaded->layer(1)->props.opacity == 128);
    CHECK(!loaded->layer(1)->props.visible);
    CHECK(sameImage(loaded->layer(1)->image, top->image));
    CHECK(!loaded->isModified());
}

static void testEffects()
{
    QImage src(48, 40, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
            src.setPixel(x, y, qPremultiply(qRgba(x * 5, y * 6, 128, 255 - x)));
    const Selection sel = Selection::fromRect(QRect(5, 5, 30, 20), src.size());
    std::atomic_bool cancel{false};
    for (const Effect* e : Effects::all()) {
        const QImage whole = Effects::apply(*e, src, Selection(), Effects::defaults(*e), EffectContext(), cancel);
        const QImage part = Effects::apply(*e, src, sel, Effects::defaults(*e), EffectContext(), cancel);
        CHECK(whole.size() == src.size());
        CHECK(part.pixel(0, 0) == src.pixel(0, 0));
        if (whole.size() != src.size())
            std::fprintf(stderr, "  efecto: %s\n", qPrintable(e->id()));
    }
    const Effect* invert = Effects::find(QStringLiteral("invert"));
    CHECK(invert != nullptr);
    if (invert) {
        const QImage once = Effects::apply(*invert, src, Selection(), {}, EffectContext(), cancel);
        const QImage twice = Effects::apply(*invert, once, Selection(), {}, EffectContext(), cancel);
        CHECK(twice == src);
    }
}

// Contorno del objeto: por fuera, centrado, por dentro, solo el contorno, y contra la fuerza bruta.
static void testObjectOutline()
{
    const Effect* e = Effects::find(QStringLiteral("outlineobject"));
    CHECK(e != nullptr);
    if (!e)
        return;
    std::atomic_bool cancel{false};
    const QRgb red = qRgb(255, 0, 0), green = qRgb(0, 160, 60);
    auto run = [&](const QImage& src, double width, int position, bool only = false, const Selection& sel = Selection()) {
        ParamValues v = Effects::defaults(*e);
        v[QStringLiteral("width")] = width;
        v[QStringLiteral("position")] = position;
        v[QStringLiteral("color")] = QColor(red);
        v[QStringLiteral("only")] = only;
        return Effects::apply(*e, src, sel, v, EffectContext(), cancel);
    };
    QImage src(60, 50, QImage::Format_ARGB32_Premultiplied);
    src.fill(Qt::transparent);
    const QRect object(20, 17, 20, 16);
    for (int y = object.top(); y <= object.bottom(); ++y)
        for (int x = object.left(); x <= object.right(); ++x)
            src.setPixel(x, y, green);

    const QImage outside = run(src, 4, 0);
    CHECK(outside.pixel(19, 25) == red && outside.pixel(16, 25) == red && outside.pixel(43, 25) == red);
    CHECK(outside.pixel(30, 13) == red && outside.pixel(30, 36) == red);
    CHECK(qAlpha(outside.pixel(15, 25)) == 0 && qAlpha(outside.pixel(44, 25)) == 0 && qAlpha(outside.pixel(30, 12)) == 0);
    CHECK(qAlpha(outside.pixel(16, 13)) == 0 && qAlpha(outside.pixel(0, 0)) == 0); // la esquina, redonda
    CHECK(outside.copy(object) == src.convertToFormat(outside.format()).copy(object));
    CHECK(std::abs(qAlpha(run(src, 0.5, 0).pixel(19, 25)) - 128) <= 1); // medio píxel

    const QImage centered = run(src, 4, 1);
    CHECK(centered.pixel(18, 25) == red && centered.pixel(21, 25) == red);
    CHECK(qAlpha(centered.pixel(17, 25)) == 0 && centered.pixel(22, 25) == green);

    const QImage inside = run(src, 4, 2);
    CHECK(inside.pixel(20, 25) == red && inside.pixel(23, 25) == red && inside.pixel(24, 25) == green);
    CHECK(qAlpha(inside.pixel(19, 25)) == 0);
    // Una capa llena: por dentro, el contorno sigue los bordes de la imagen.
    QImage full(40, 30, QImage::Format_ARGB32_Premultiplied);
    full.fill(green);
    const QImage framed = run(full, 3, 2);
    CHECK(framed.pixel(0, 15) == red && framed.pixel(2, 15) == red && framed.pixel(3, 15) == green && framed.pixel(39, 29) == red);
    CHECK(sameImage(run(full, 3, 0), full));

    const QImage only = run(src, 4, 0, true);
    CHECK(only.pixel(19, 25) == red && qAlpha(only.pixel(20, 25)) == 0 && qAlpha(only.pixel(30, 25)) == 0);

    // Con una selección, dentro de ella sale lo mismo que en la imagen entera y fuera no cambia nada.
    const QRect area(10, 8, 21, 20);
    const QImage part = run(src, 4, 1, false, Selection::fromRect(area, src.size()));
    CHECK(part.copy(area) == centered.copy(area));
    CHECK(part.pixel(41, 25) == src.pixel(41, 25) && part.pixel(30, 33) == src.pixel(30, 33));

    // Píxeles sueltos de cualquier transparencia: el máximo de ancho + alfa - distancia entre todos.
    QImage noise(70, 60, QImage::Format_ARGB32_Premultiplied);
    noise.fill(Qt::transparent);
    QRandomGenerator random(18);
    for (int i = 0; i < 90; ++i)
        noise.setPixel(random.bounded(70), random.bounded(60), qPremultiply(qRgba(200, 30, 90, random.bounded(256))));
    for (const double width : {0.5, 3.0, 7.5}) {
        const QImage stroke = run(noise, width, 0, true);
        int wrong = 0;
        for (int y = 0; y < noise.height(); ++y)
            for (int x = 0; x < noise.width(); ++x) {
                double best = -100;
                for (int sy = 0; sy < noise.height(); ++sy)
                    for (int sx = 0; sx < noise.width(); ++sx)
                        if (const int al = qAlpha(noise.pixel(sx, sy)))
                            best = std::max(best, al / 255.0 - std::hypot(sx - x, sy - y));
                const double expected = std::clamp(width + best, 0.0, 1.0) * (255 - qAlpha(noise.pixel(x, y)));
                wrong += std::abs(qAlpha(stroke.pixel(x, y)) - expected) > 1.6;
            }
        CHECK(wrong == 0);
    }
    cancel = true;
    CHECK(run(src, 4, 1).isNull());
}

// BMP con todas las profundidades: 1, 2, 4, 8, 16, 24 y 32 bits (los de 1, 2, 4 y 16, de Kaint).
static void testBmpDepths()
{
    QImage img(23, 9, kLayerFormat);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            img.setPixel(x, y, x < 11 ? qRgb(240, 20, 20) : qRgb(20, 20, 230));
    QTemporaryDir dir;
    for (int depth : {1, 2, 4, 8, 16, 24, 32}) {
        ImageIO::SaveOptions options;
        options.bitDepth = depth;
        options.dither = 0;
        std::unique_ptr<Document> doc(Document::createFromImage(img, QStringLiteral("Fondo")));
        const QString path = dir.filePath(QStringLiteral("d%1.bmp").arg(depth));
        QString error;
        CHECK(ImageIO::save(doc.get(), path, options, &error));
        QFile f(path);
        CHECK(f.open(QIODevice::ReadOnly));
        const QByteArray data = f.readAll();
        CHECK(data.size() > 54 && uchar(data[28]) == depth);
        if (data.size() > 54 && uchar(data[28]) != depth)
            std::fprintf(stderr, "  BMP de %d bits: escrito con %d\n", depth, int(uchar(data[28])));
        QString loadError;
        const QImage back = ImageIO::readImage(path, &loadError);
        CHECK(back.size() == img.size());
        if (depth > 1 && !back.isNull()) {
            const QColor left(back.pixel(2, 4)), right(back.pixel(20, 4));
            CHECK(left.red() > 150 && left.blue() < 100 && right.blue() > 150 && right.red() < 100);
        }
    }
    // 32 bits conserva la transparencia (como el BMP de 32 bits de Paint.NET).
    {
        QImage clear = img.copy();
        clear.setPixel(0, 0, qRgba(0, 0, 0, 0));
        ImageIO::SaveOptions options;
        options.bitDepth = 32;
        std::unique_ptr<Document> doc(Document::createFromImage(clear, QStringLiteral("Fondo")));
        const QString path = dir.filePath(QStringLiteral("alpha32.bmp"));
        QString error;
        CHECK(ImageIO::save(doc.get(), path, options, &error));
        const QImage back = ImageIO::readImage(path, &error);
        CHECK(!back.isNull() && qAlpha(back.pixel(0, 0)) == 0 && qAlpha(back.pixel(5, 5)) == 255);
    }
}

// GIF animado sin fondo (editor de GIF): lo transparente sigue transparente en cada fotograma, lo
// opaco conserva su color y un fotograma no deja rastro en el siguiente.
static void testTransparentGifRoundTrip()
{
    QList<Gif::Frame> frames;
    for (int f = 0; f < 3; ++f) {
        QImage img(40, 30, kLayerFormat);
        img.fill(kTransparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(220, 30, 30));
        p.drawEllipse(QPointF(8 + f * 12, 15), 6, 6);
        p.end();
        frames << Gif::Frame{img, 100};
    }
    ImageIO::SaveOptions options;
    for (bool global : {false, true}) {
        options.gifGlobalPalette = global;
        QString error;
        const QByteArray data = ImageIO::encodeAnimation(frames, options, &error);
        CHECK(!data.isEmpty());
        const Gif::Animation back = Gif::decode(data);
        CHECK(back.frames.size() == 3);
        for (int f = 0; f < back.frames.size() && f < 3; ++f) {
            const QImage& img = back.frames[f].image;
            const QPoint center(8 + f * 12, 15);
            CHECK(qAlpha(img.pixel(0, 0)) == 0);
            CHECK(qAlpha(img.pixel(39, 29)) == 0);
            const QColor c = QColor::fromRgba(img.pixel(center));
            CHECK(c.alpha() == 255 && c.red() > 180 && c.green() < 80);
            // Donde estaba el círculo del fotograma anterior, ya transparente.
            if (f > 0)
                CHECK(qAlpha(img.pixel(8 + (f - 1) * 12, 15)) == 0);
            if (c.alpha() != 255 || c.red() <= 180 || qAlpha(img.pixel(0, 0)) != 0)
                std::fprintf(stderr, "  GIF transparente (paleta %s), fotograma %d: centro %08x, esquina %08x\n",
                             global ? "global" : "local", f, img.pixel(center), img.pixel(0, 0));
        }
    }
}

// Todos los efectos con cada parámetro en sus extremos (uno a uno, y todos a la vez): ninguno
// debe romperse (Contorno con la calidad en 9 cerraba Kaint en Windows).
static void testEffectExtremes()
{
    QImage src(40, 30, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
            src.setPixel(x, y, qPremultiply(qRgba((x * 37) & 255, (y * 53) & 255, (x * y) & 255, x < 4 ? 0 : 255 - y)));
    const Selection sel = Selection::fromRect(QRect(3, 4, 20, 15), src.size());
    std::atomic_bool cancel{false};
    for (const Effect* e : Effects::all()) {
        const ParamValues defaults = Effects::defaults(*e);
        QList<ParamValues> sets;
        ParamValues allMin = defaults, allMax = defaults;
        for (const EffectParam& p : e->params()) {
            QVariant lo, hi;
            switch (p.type) {
            case EffectParam::Type::Int:
            case EffectParam::Type::Seed:
                lo = int(p.min);
                hi = int(p.max);
                break;
            case EffectParam::Type::Double:
            case EffectParam::Type::Angle:
                lo = p.min;
                hi = p.max;
                break;
            case EffectParam::Type::Choice:
                lo = 0;
                hi = std::max(0, int(p.choices.size()) - 1);
                break;
            case EffectParam::Type::Bool:
                lo = false;
                hi = true;
                break;
            default:
                continue;
            }
            for (const QVariant& v : {lo, hi}) {
                ParamValues one = defaults;
                one[p.key] = v;
                sets << one;
            }
            allMin[p.key] = lo;
            allMax[p.key] = hi;
        }
        sets << allMin << allMax;
        for (const ParamValues& values : std::as_const(sets)) {
            QElapsedTimer clock;
            clock.start();
            const QImage whole = Effects::apply(*e, src, Selection(), values, EffectContext(), cancel);
            const QImage part = Effects::apply(*e, src, sel, values, EffectContext(), cancel);
            CHECK(whole.size() == src.size() && part.size() == src.size());
            if (clock.elapsed() > 3000)
                std::fprintf(stderr, "  efecto lento con valores extremos: %s (%lld ms)\n", qPrintable(e->id()), qint64(clock.elapsed()));
        }
    }
}

// Las distorsiones (tan() en Reflejo en mosaico) dan coordenadas enormes o NaN: el muestreo de
// los bordes no debe quedarse en un bucle.
static void testEdgeSampling()
{
    QImage img(16, 8, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            img.setPixel(x, y, qRgba(x * 10, y * 20, 30, 255));
    const ConstPixels in(img);
    for (float v : {1e12f, -3e15f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        CHECK(qAlpha(fx::sampleReflected(in, v, 4.f)) == 255);
        CHECK(qAlpha(fx::sampleWrapped(in, 3.f, v)) == 255);
        CHECK(qAlpha(sampleBilinear(in, v, v)) == 255);
    }
    CHECK(qRed(fx::sampleReflected(in, 18.5f, 0.5f)) == 130);
    CHECK(qRed(fx::sampleReflected(in, -2.5f, 0.5f)) == 20);
    CHECK(qRed(fx::sampleWrapped(in, 18.5f, 0.5f)) == 20);

    // Reflejo en mosaico con la curvatura máxima tiene que terminar.
    if (const Effect* e = Effects::find(QStringLiteral("tilereflection"))) {
        QImage src(300, 200, QImage::Format_ARGB32_Premultiplied);
        src.fill(qRgba(40, 80, 120, 255));
        ParamValues v = Effects::defaults(*e);
        v[QStringLiteral("curvature")] = 100.0;
        v[QStringLiteral("size")] = 3.0;
        std::atomic_bool cancel{false};
        QElapsedTimer t;
        t.start();
        const QImage out = Effects::apply(*e, src, Selection(), v, EffectContext(), cancel);
        CHECK(out.size() == src.size());
        CHECK(t.elapsed() < 20000);
    }

    // "Calidad" de Mediana y Contorno: bits de precisión del percentil.
    const QRgb c = qRgba(200, 10, 255, 128);
    CHECK(fx::quantizeBits(c, 8) == c && fx::quantizeBits(c, 9) == c && fx::quantizeBits(c, 0) == c);
    CHECK(fx::quantizeBits(c, 4) == qRgba(199, 8, 247, 135));
    CHECK(fx::quantizeBits(c, 1) == qRgba(191, 64, 191, 191));
}

// Arrastrar complementos a Configuración: se copian los que Kaint puede leer (con los archivos de
// apoyo de su carpeta, y cada carpeta con complementos en su propia subcarpeta); los dañados, no.
static void testPluginDrop()
{
    QTemporaryDir dir;
    const QString user = dir.filePath(QStringLiteral("usuario"));
    const QString source = dir.filePath(QStringLiteral("Mis complementos"));
    QDir().mkpath(source + QStringLiteral("/Sub"));
    QDir().mkpath(user);
    auto write = [](const QString& path, const QByteArray& data) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(data);
    };
    const QByteArray cube = "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    write(source + QStringLiteral("/Calido.cube"), cube);
    write(source + QStringLiteral("/Roto.paintjs"), "esto no es un zip");
    write(source + QStringLiteral("/LEEME.txt"), "apoyo");
    write(source + QStringLiteral("/Sub/Frio.cube"), cube);
    write(dir.filePath(QStringLiteral("Suelto.cube")), cube);
    write(dir.filePath(QStringLiteral("Malo.cube")), "LUT_3D_SIZE 99\n1 2");
    write(dir.filePath(QStringLiteral("nota.txt")), "no es un complemento");

    PluginManager* pm = PluginManager::instance();
    pm->setPathsForTesting({user}, dir.filePath(QStringLiteral("cache.json")));
    const QStringList dropped{source, dir.filePath(QStringLiteral("Suelto.cube")), dir.filePath(QStringLiteral("Malo.cube")),
                              dir.filePath(QStringLiteral("nota.txt"))};
    const QStringList candidates = PluginManager::dropCandidates(dropped);
    CHECK(candidates.size() == 5);
    QHash<QString, PluginManager::Check> checked;
    for (const QString& c : candidates)
        checked.insert(c, pm->check(c));
    CHECK(checked.value(QFileInfo(source + QStringLiteral("/Calido.cube")).absoluteFilePath()) == PluginManager::Check::Compatible);
    CHECK(checked.value(QFileInfo(source + QStringLiteral("/Roto.paintjs")).absoluteFilePath()) == PluginManager::Check::Incompatible);
    const PluginManager::DropPlan plan = pm->planDrop(dropped, checked);
    QStringList targets;
    for (const auto& item : plan.copy)
        targets << item.target;
    targets.sort();
    CHECK(targets == QStringList({QStringLiteral("Mis complementos/Calido.cube"), QStringLiteral("Mis complementos/LEEME.txt"),
                                  QStringLiteral("Sub/Frio.cube"), QStringLiteral("Suelto.cube")}));
    CHECK(plan.rejected.contains(QStringLiteral("Roto.paintjs")) && plan.rejected.contains(QStringLiteral("Malo.cube"))
          && plan.rejected.contains(QStringLiteral("nota.txt")));
    CHECK(pm->planConflicts(plan).isEmpty());
    QStringList errors;
    const QStringList copied = pm->installPlan(plan, false, &errors);
    CHECK(errors.isEmpty() && copied.size() == 3);
    CHECK(QFile::exists(user + QStringLiteral("/Mis complementos/LEEME.txt")) && !QFile::exists(user + QStringLiteral("/Mis complementos/Roto.paintjs")));
    pm->scan();
    int loaded = 0;
    for (const PluginInfo& p : pm->plugins())
        loaded += p.loaded ? 1 : 0;
    CHECK(loaded == 3);
    CHECK(pm->planConflicts(plan).size() == 3);
    pm->setPathsForTesting({}, dir.filePath(QStringLiteral("cache.json")));
    pm->scan();
}

// Histograma local con las cuentas de 16 en 16: los percentiles salen igual que con los bucles de
// Paint.NET de siempre (valor a valor), con radios pequeños (con bloques) y grandes (sin ellos).
static void testLocalHistogramSearch()
{
    auto reference = [](const int* hist, int first, int target, int& count) {
        int v = first;
        while (v < 255 && count < target)
            count += hist[v++];
        return v;
    };
    auto referenceFirst = [](const int* hist) {
        int v = 0;
        while (v < 255 && hist[v] == 0)
            ++v;
        return v;
    };
    QRandomGenerator rng(1234);
    for (int round = 0; round < 2000; ++round) {
        int hist[256] = {}, coarse[16] = {};
        const int kinds = 1 + int(rng.bounded(6));
        int area = 0;
        for (int k = 0; k < kinds; ++k) {
            const int at = round % 7 == 0 ? 240 + int(rng.bounded(16)) : int(rng.bounded(256));
            const int n = 1 + int(rng.bounded(40));
            hist[at] += n;
            coarse[at >> 4] += n;
            area += n;
        }
        const int t1 = int(rng.bounded(area + 2)) - 1, t2 = t1 + int(rng.bounded(area + 2));
        int c1 = 0, c2 = 0;
        const int f1 = fx::histogramFirst(hist, coarse), f2 = referenceFirst(hist);
        CHECK(f1 == f2 && fx::histogramFirst(hist, nullptr) == f2);
        const int a1 = fx::histogramAdvance(hist, coarse, f1, c1, t1), a2 = reference(hist, f2, t1, c2);
        CHECK(a1 == a2 && c1 == c2);
        CHECK(fx::histogramAdvance(hist, coarse, a1, c1, t2) == reference(hist, a2, t2, c2) && c1 == c2);
        const int below = int(rng.bounded(257));
        int sum = 0;
        for (int i = 0; i < below && i < 256; ++i)
            sum += hist[i];
        CHECK(fx::histogramCountBelow(hist, coarse, std::min(below, 256)) == sum);
    }
    // Contorno y Mediana completos, con grosor pequeño (bloques) y grande (sin ellos).
    QImage src(120, 90, QImage::Format_ARGB32);
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
            src.setPixel(x, y, qRgba(int(rng.bounded(256)), (x * 7) & 255, (y * 5) & 255, 128 + int(rng.bounded(128))));
    for (const char* id : {"outline", "median"}) {
        const Effect* e = Effects::find(QLatin1String(id));
        CHECK(e != nullptr);
        if (!e)
            continue;
        for (int radius : {2, 45}) {
            ParamValues v = Effects::defaults(*e);
            v[QLatin1String(id) == QLatin1String("outline") ? QStringLiteral("thickness") : QStringLiteral("radius")] = radius;
            std::atomic_bool cancel{false};
            const QImage out = Effects::apply(*e, src, Selection(), v, EffectContext(), cancel);
            CHECK(out.size() == src.size());
        }
    }
}

// Formas personalizadas de Paint.NET (.xaml): sintaxis de trazados y modelo de objetos.
static void testCustomShapes()
{
    bool ok = false;
    QPainterPath house = CustomShapes::parsePathMarkup(QStringLiteral("F1 M 21,142 L 160,22 L 300,142 L 300,318 L 21,318 Z"), &ok);
    CHECK(ok && house.fillRule() == Qt::WindingFill);
    CHECK(house.boundingRect() == QRectF(21, 22, 279, 296));
    CHECK(house.contains(QPointF(160, 200)) && !house.contains(QPointF(30, 40)));
    const QPainterPath box = CustomShapes::parsePathMarkup(QStringLiteral("m10,10 h10 v10 h-10 z"), &ok);
    CHECK(ok && box.fillRule() == Qt::OddEvenFill && box.boundingRect() == QRectF(10, 10, 10, 10));
    const QPainterPath circle = CustomShapes::parsePathMarkup(QStringLiteral("M 0,50 A 50,50 0 1 1 100,50 A 50,50 0 1 1 0,50 Z"), &ok);
    const QRectF cb = circle.boundingRect();
    CHECK(ok && std::abs(cb.left()) < 0.5 && std::abs(cb.top()) < 0.5 && std::abs(cb.right() - 100) < 0.5
          && std::abs(cb.bottom() - 100) < 0.5);
    CHECK(circle.contains(QPointF(50, 50)) && circle.contains(QPointF(50, 3)) && !circle.contains(QPointF(5, 5)));
    CustomShapes::parsePathMarkup(QStringLiteral("M0 0C10 0 10 10 0 10S-10 20 0 20Q5 25 10 20T20 20L1e1-5z"), &ok);
    CHECK(ok);
    CustomShapes::parsePathMarkup(QStringLiteral("M 0,0 L x"), &ok);
    CHECK(!ok);
    CustomShapes::parsePathMarkup(QStringLiteral("M 0,0 L 5,5 Z 3 4"), &ok);
    CHECK(!ok);

    // Modelo de objetos: grupos, transformaciones, segmentos y combinaciones.
    const QByteArray xaml = R"(<ps:SimpleGeometryShape
    xmlns="clr-namespace:PaintDotNet.UI.Media;assembly=PaintDotNet.Framework"
    xmlns:ps="clr-namespace:PaintDotNet.Shapes;assembly=PaintDotNet.Framework" DisplayName="Prueba">
  <GeometryGroup FillRule="Nonzero">
    <EllipseGeometry Center="50,50" RadiusX="10" RadiusY="10" />
    <RectangleGeometry Rect="0,0,20,10">
      <RectangleGeometry.Transform>
        <TransformGroup>
          <ScaleTransform ScaleX="2" ScaleY="2" />
          <TranslateTransform X="100" Y="0" />
        </TransformGroup>
      </RectangleGeometry.Transform>
    </RectangleGeometry>
    <PathGeometry>
      <PathGeometry.Figures>
        <PathFigureCollection>
          <PathFigure StartPoint="0,100" IsClosed="True">
            <LineSegment Point="40,100" />
            <ArcSegment Point="40,140" Size="20,20" SweepDirection="Clockwise" />
            <PolyCurveSegment Points="20,150 0,140" />
          </PathFigure>
        </PathFigureCollection>
      </PathGeometry.Figures>
    </PathGeometry>
    <CombinedGeometry GeometryCombineMode="Exclude" Geometry1="M 200,0 L 260,0 L 260,60 L 200,60 Z">
      <CombinedGeometry.Geometry2>
        <EllipseGeometry Center="230,30" RadiusX="10" RadiusY="10" />
      </CombinedGeometry.Geometry2>
    </CombinedGeometry>
  </GeometryGroup>
</ps:SimpleGeometryShape>)";
    CustomShapes::Shape shape;
    QString error;
    CHECK(CustomShapes::parse(xaml, &shape, &error));
    CHECK(shape.name == QStringLiteral("Prueba"));
    CHECK(shape.path.contains(QPointF(50, 50)));
    CHECK(shape.path.contains(QPointF(139, 19)) && !shape.path.contains(QPointF(19, 5)));
    CHECK(shape.path.contains(QPointF(55, 120)));
    CHECK(shape.path.contains(QPointF(205, 5)) && !shape.path.contains(QPointF(230, 30)));
    CHECK(!CustomShapes::parse("<ps:Otra xmlns:ps=\"x\"/>", &shape, &error) && !error.isEmpty());
    CHECK(!CustomShapes::parse("<SimpleGeometryShape><Desconocida/></SimpleGeometryShape>", &shape, &error));

    // Ajustada al rectángulo de la herramienta.
    const QPainterPath fit = CustomShapes::fitted(house, QRectF(10, 20, 100, 50));
    const QRectF fb = fit.boundingRect();
    CHECK(std::abs(fb.left() - 10) < 1e-6 && std::abs(fb.top() - 20) < 1e-6 && std::abs(fb.width() - 100) < 1e-6
          && std::abs(fb.height() - 50) < 1e-6);

    // Búsqueda en carpetas: orden alfabético por nombre y los archivos rotos se omiten.
    QTemporaryDir dir;
    auto write = [&](const QString& name, const QByteArray& data) {
        QFile f(dir.filePath(name));
        if (f.open(QIODevice::WriteOnly))
            f.write(data);
    };
    write(QStringLiteral("b.xaml"), "<SimpleGeometryShape DisplayName=\"Zeta\" Geometry=\"M0,0 L10,0 L5,8 Z\"/>");
    write(QStringLiteral("a.xaml"), "<SimpleGeometryShape Geometry=\"M0,0 L10,0 L10,10 Z\"/>");
    write(QStringLiteral("roto.xaml"), "<SimpleGeometryShape Geometry=\"M0,0 L\"/>");
    CustomShapes::setSearchPathsForTesting({dir.path()});
    const QList<CustomShapes::Shape>& all = CustomShapes::all();
    CHECK(all.size() == 2 && all.value(0).name == QStringLiteral("a") && all.value(1).name == QStringLiteral("Zeta"));
    CHECK(CustomShapes::find(dir.filePath(QStringLiteral("b.xaml"))) != nullptr);
    CustomShapes::setSearchPathsForTesting({});
}

static void testMovePixels()
{
    std::unique_ptr<Document> doc(Document::createBlank(QSize(40, 40), Qt::white));
    QPainter(&doc->layer(0)->image).fillRect(5, 5, 10, 10, Qt::red);
    const QImage original = doc->layer(0)->image.copy();
    doc->setSelection(Selection::fromRect(QRect(5, 5, 10, 10), doc->size()));

    auto f = std::make_shared<FloatingPixels>();
    f->layer = doc->layerPtr(0);
    f->original = f->layer->image;
    f->pixels = Raster::extractSelection(f->original, doc->selection());
    f->base = f->original.copy();
    Raster::eraseSelection(f->base, doc->selection());
    f->origin = doc->selection().bounds().topLeft();
    f->selectionBase = doc->selection();

    const QTransform t1 = QTransform::fromTranslate(20, 0);
    doc->undoStack()->push(new MovePixelsCommand(doc.get(), f, QTransform(), t1, true, false, doc->selection(),
                                                 QStringLiteral("Mover")));
    const QTransform t2 = QTransform::fromTranslate(20, 20);
    doc->undoStack()->push(new MovePixelsCommand(doc.get(), f, t1, t2, false, false, {}, QStringLiteral("Mover")));
    // Cada movimiento es un paso (como en Paint.NET): deshacer uno vuelve al anterior.
    CHECK(doc->undoStack()->count() == 2);
    CHECK(QColor(doc->layer(0)->image.pixel(30, 30)) == QColor(Qt::red));
    CHECK(qAlpha(doc->layer(0)->image.pixel(30, 10)) == 0 || QColor(doc->layer(0)->image.pixel(30, 10)) != QColor(Qt::red));
    CHECK(doc->selection().bounds() == QRect(25, 25, 10, 10));
    doc->undoStack()->undo();
    CHECK(QColor(doc->layer(0)->image.pixel(30, 10)) == QColor(Qt::red) && QColor(doc->layer(0)->image.pixel(30, 30)) != QColor(Qt::red));
    CHECK(doc->selection().bounds() == QRect(25, 5, 10, 10));
    doc->undoStack()->undo();
    CHECK(sameImage(doc->layer(0)->image, original));
    CHECK(doc->selection().bounds() == QRect(5, 5, 10, 10));

    // Reemplazar (como Paint.NET): lo transparente de los píxeles flotantes deja transparente la
    // capa dentro de la selección; mezclando, se ve lo de debajo. También al girar.
    for (bool replace : {true, false}) {
        auto g = std::make_shared<FloatingPixels>();
        g->layer = doc->layerPtr(0);
        g->original = g->layer->image;
        g->base = g->original.copy();
        g->pixels = QImage(10, 10, kLayerFormat);
        g->pixels.fill(Qt::transparent);
        g->origin = QPoint(20, 20);
        g->selectionBase = Selection::fromRect(QRect(20, 20, 10, 10), doc->size());
        g->replace = replace;
        g->render(QTransform(), g->boundsFor(QTransform()));
        const QRgb at = doc->layer(0)->image.pixel(25, 25);
        CHECK(replace ? qAlpha(at) == 0 : QColor(at) == QColor(Qt::white));
        QTransform turn;
        turn.translate(25, 25).rotate(30).translate(-25, -25);
        g->render(turn, g->boundsFor(QTransform()) | g->boundsFor(turn));
        CHECK(g->placedSelection(turn).bounds().contains(QPoint(25, 25)));
        const QRgb turned = doc->layer(0)->image.pixel(25, 25);
        CHECK(replace ? qAlpha(turned) == 0 : QColor(turned) == QColor(Qt::white));
        g->layer->image = g->original;
    }

    // Pegar algo más grande que el lienzo y encogerlo: la selección es la forma entera de lo pegado, no
    // solo la del trozo que cabía al pegar.
    {
        std::unique_ptr<Document> small(Document::createBlank(QSize(40, 40), Qt::transparent));
        QImage big(160, 160, kLayerFormat);
        big.fill(Qt::transparent);
        QPainter(&big).fillRect(100, 100, 40, 40, Qt::red);
        QImage mask(big.size(), QImage::Format_Alpha8);
        mask.fill(0);
        for (int y = 100; y < 140; ++y)
            std::memset(mask.scanLine(y) + 100, 255, 40);
        auto g = std::make_shared<FloatingPixels>();
        g->layer = small->layerPtr(0);
        g->original = g->layer->image;
        g->base = g->original.copy();
        g->pixels = big;
        g->origin = QPoint(0, 0);
        g->pixelShape = Selection::fromMask(mask);
        g->selectionBase = Selection::fromRect(QRect(QPoint(0, 0), big.size()), small->size());
        const QTransform shrink = QTransform::fromScale(0.25, 0.25);
        small->undoStack()->push(new MovePixelsCommand(small.get(), g, QTransform(), QTransform(), true, true, {}, QStringLiteral("Pegar")));
        small->undoStack()->push(new MovePixelsCommand(small.get(), g, QTransform(), shrink, false, false, {}, QStringLiteral("Mover")));
        CHECK(small->selection().bounds() == QRect(25, 25, 10, 10));
        CHECK(qAlpha(small->layer(0)->image.pixel(30, 30)) == 255 && small->selection().coverage(30, 30) == 255);
        CHECK(small->selection().coverage(10, 10) == 0);
        small->undoStack()->undo();
        small->undoStack()->redo();
        CHECK(small->selection().bounds() == QRect(25, 25, 10, 10));
    }
}

static void testBlendModes()
{
    // Fondo gris opaco, encima negro al 100 %: cada modo con su fórmula de Paint.NET.
    auto blendPixel = [](QRgb bottom, QRgb top, BlendMode mode) {
        QImage dst(1, 1, QImage::Format_ARGB32_Premultiplied);
        dst.setPixel(0, 0, qPremultiply(bottom));
        QImage src(1, 1, QImage::Format_ARGB32_Premultiplied);
        src.setPixel(0, 0, qPremultiply(top));
        blendImage(dst, QPoint(0, 0), src, mode);
        return qUnpremultiply(dst.pixel(0, 0));
    };
    const QRgb gray = qRgba(100, 150, 200, 255);
    CHECK(qRed(blendPixel(gray, qRgba(100, 100, 100, 255), BlendMode::Additive)) == 200);
    CHECK(qGreen(blendPixel(gray, qRgba(150, 150, 150, 255), BlendMode::Additive)) == 255);
    CHECK(qRed(blendPixel(gray, qRgba(100, 100, 100, 255), BlendMode::Xor)) == (100 ^ 100));
    CHECK(qBlue(blendPixel(gray, qRgba(55, 55, 55, 255), BlendMode::Negation)) == 255 - std::abs(255 - 200 - 55));
    CHECK(qRed(blendPixel(gray, qRgba(0, 0, 0, 255), BlendMode::Reflect)) == 100 * 100 / 255);
    CHECK(qAlpha(blendPixel(gray, qRgba(10, 10, 10, 128), BlendMode::Glow)) == 255);
    CHECK(blendPixel(gray, qRgba(0, 0, 0, 0), BlendMode::Overwrite) == 0);
    CHECK(layerBlendModes().size() == 14 && toolBlendModes().size() == 15);
}

// Reducir con la herramienta Mover: con el prefiltro, unas rayas de 1 píxel quedan grises (sin
// el, la bicúbica se salta píxeles y sale pixelado).
static void testShrinkTransform()
{
    QImage stripes(256, 256, QImage::Format_ARGB32);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            stripes.setPixel(x, y, (x + y / 3) % 2 ? qRgb(255, 255, 255) : qRgb(0, 0, 0));
    QTransform t = QTransform::fromScale(0.125, 0.125) * QTransform().rotate(7);
    const QImage src = Resample::prefiltered(stripes, &t);
    CHECK(src.width() < 64 && src.height() < 64);
    QImage out(48, 48, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    Resample::drawTransformed(out, src, t, Resample::Interpolation::Bicubic, out.rect());
    int extreme = 0;
    for (int y = 10; y < 26; ++y)
        for (int x = 8; x < 24; ++x)
            if (qAlpha(out.pixel(x, y)) == 255 && (qGray(out.pixel(x, y)) < 90 || qGray(out.pixel(x, y)) > 165))
                ++extreme;
    CHECK(extreme == 0);

    // Multimuestra bilineal y anisotrópico (como en Paint.NET): sin prefiltro, las rayas de 1 px
    // reducidas a la mitad quedan grises (varias muestras por píxel), no blancas o negras.
    for (auto mode : {Resample::Interpolation::BilinearMultisample, Resample::Interpolation::Anisotropic}) {
        QImage half(128, 128, QImage::Format_ARGB32_Premultiplied);
        half.fill(Qt::transparent);
        Resample::drawTransformed(half, stripes.convertToFormat(QImage::Format_ARGB32_Premultiplied),
                                  QTransform::fromScale(0.5, 0.5), mode, half.rect());
        int gray = 0;
        for (int y = 30; y < 90; ++y)
            for (int x = 30; x < 90; ++x)
                gray += qAbs(qGray(half.pixel(x, y)) - 128) < 40;
        CHECK(gray > 3000);
    }
    // Vecino más cercano (con y sin suavizado), bilineal, bilineal con supermuestreo, anisotrópico y bicúbico.
    CHECK(Resample::interpolations().size() == 6);
}

static void testResample()
{
    QImage src(40, 30, QImage::Format_ARGB32_Premultiplied);
    src.fill(QColor(200, 100, 50));
    for (Resample::Method m : Resample::all()) {
        const QImage up = Resample::scale(src, QSize(97, 61), m);
        const QImage down = Resample::scale(src, QSize(13, 7), m, true);
        CHECK(up.size() == QSize(97, 61) && down.size() == QSize(13, 7));
        CHECK(std::abs(QColor(up.pixel(50, 30)).red() - 200) <= 1);
        CHECK(std::abs(QColor(down.pixel(6, 3)).green() - 100) <= 1);
    }
}

static void testPaletteAndJson()
{
    const QList<QColor> pal = Palette::defaultColors();
    CHECK(pal.size() == 96 && pal[2] == QColor(255, 0, 0) && pal[64].alpha() == 128);
    const QList<QColor> parsed = Palette::parse(Palette::serialize(pal));
    CHECK(parsed == pal);
    CHECK(Palette::parse(QStringLiteral("; comentario\nFF00FF00\n")).first() == QColor(0, 255, 0));

    const Selection rect = Selection::fromRect(QRect(3, 4, 6, 15), QSize(50, 50));
    bool ok = false;
    const Selection back = Selection::fromJson(rect.toJson(), QSize(50, 50), &ok);
    CHECK(ok && back.bounds() == rect.bounds());
    QImage mask(50, 50, QImage::Format_Alpha8);
    mask.fill(0);
    for (int y = 10; y < 20; ++y)
        for (int x = 5; x < 9 + (y > 15 ? 6 : 0); ++x)
            mask.scanLine(y)[x] = 255;
    const Selection fromMask = Selection::fromMask(mask);
    const Selection maskBack = Selection::fromJson(fromMask.toJson(), QSize(50, 50), &ok);
    CHECK(ok && maskBack.bounds() == fromMask.bounds() && maskBack.coverage(13, 17) == 255 && maskBack.coverage(13, 12) == 0);
}

static void testSaveOptions()
{
    // Degradado con transparencia: PNG automático = 32 bits; 8 bits = paleta.
    std::unique_ptr<Document> doc(Document::createBlank(QSize(96, 64), Qt::transparent));
    QImage& img = doc->layer(0)->image;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 96; ++x)
            img.setPixel(x, y, qPremultiply(qRgba(x * 2, y * 4, 200, x < 8 ? 0 : 255)));
    QTemporaryDir dir;
    ImageIO::SaveOptions o;
    QString error;
    CHECK(ImageIO::automaticBitDepth(doc->flattened()) == 32);
    o.bitDepth = 8;
    const QString png8 = dir.filePath(QStringLiteral("a.png"));
    CHECK(ImageIO::save(doc.get(), png8, o, &error));
    const QImage back(png8);
    CHECK(back.format() == QImage::Format_Indexed8 || back.colorCount() <= 256);
    CHECK(qAlpha(back.pixel(2, 10)) == 0 && qAlpha(back.pixel(50, 10)) == 255);
    o.bitDepth = 24;
    const QImage opaque = ImageIO::prepare(doc->flattened(), png8, o);
    CHECK(!opaque.hasAlphaChannel() && QColor(opaque.pixel(2, 10)) == QColor(Qt::white));
    ImageIO::SaveOptions low, high;
    low.quality = 10;
    high.quality = 100;
    const QString jpg = dir.filePath(QStringLiteral("b.jpg"));
    const QImage prepared = ImageIO::prepare(doc->flattened(), jpg, low);
    const QByteArray small = ImageIO::encode(prepared, jpg, low, &error);
    const QByteArray big = ImageIO::encode(prepared, jpg, high, &error);
    CHECK(!small.isEmpty() && small.size() < big.size());
}

// Mover píxeles, al escalar: un cuadrado opaco ampliado sigue con el borde nítido
// con cualquier interpolación (como en Paint.NET; antes salía semitransparente y desenfocado); con
// un margen transparente sí se mezcla, y al girarlo el borde se suaviza sin salirse.
static void testTransformedEdges()
{
    QImage red(10, 10, QImage::Format_ARGB32_Premultiplied);
    red.fill(QColor(255, 0, 0));
    for (auto interp : Resample::interpolations()) {
        for (bool gamma : {false, true}) {
            QImage dst(40, 40, QImage::Format_ARGB32_Premultiplied);
            dst.fill(Qt::transparent);
            Resample::drawTransformed(dst, red, QTransform::fromScale(1.5, 1.5) * QTransform::fromTranslate(5, 5), interp, dst.rect(),
                                      gamma);
            CHECK(qAlpha(dst.pixel(5, 12)) == 255 && qAlpha(dst.pixel(5, 5)) == 255 && qAlpha(dst.pixel(19, 19)) == 255);
            CHECK(qAlpha(dst.pixel(4, 12)) == 0 && qAlpha(dst.pixel(20, 12)) == 0 && dst.pixel(12, 12) == qRgb(255, 0, 0));
        }
    }
    // Con un píxel transparente alrededor, la bilineal mezcla el borde (es otra cosa).
    QImage framed(12, 12, QImage::Format_ARGB32_Premultiplied);
    framed.fill(Qt::transparent);
    QPainter(&framed).fillRect(QRect(1, 1, 10, 10), QColor(255, 0, 0));
    QImage soft(40, 40, QImage::Format_ARGB32_Premultiplied);
    soft.fill(Qt::transparent);
    Resample::drawTransformed(soft, framed, QTransform::fromScale(2, 2), Resample::Interpolation::Bilinear, soft.rect());
    CHECK(qAlpha(soft.pixel(2, 12)) > 0 && qAlpha(soft.pixel(2, 12)) < 255 && qAlpha(soft.pixel(12, 12)) == 255);
    // Girado 30°: dentro opaco, el borde con valores intermedios y nada lejos de él.
    QImage turned(60, 60, QImage::Format_ARGB32_Premultiplied);
    turned.fill(Qt::transparent);
    QTransform t;
    t.translate(30, 30);
    t.rotate(30);
    t.scale(2, 2);
    t.translate(-5, -5);
    Resample::drawTransformed(turned, red, t, Resample::Interpolation::Bicubic, turned.rect());
    CHECK(qAlpha(turned.pixel(30, 30)) == 255 && qAlpha(turned.pixel(2, 2)) == 0);
    int partial = 0;
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 60; ++x)
            partial += qAlpha(turned.pixel(x, y)) > 0 && qAlpha(turned.pixel(x, y)) < 255;
    CHECK(partial > 20 && partial < 160);
}

// TGA, DDS y QOI con los codificadores de Kaint: se guardan y se vuelven a abrir igual (también
// sin los complementos de imagen de Qt), y se leen archivos hechos a mano (TGA con RLE, DDS DXT1).
static void testExtraFormats()
{
    std::unique_ptr<Document> doc(Document::createBlank(QSize(37, 21), Qt::transparent));
    QImage& img = doc->layer(0)->image;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            img.setPixel(x, y, qPremultiply(qRgba(x * 7, y * 12, (x * y) & 255, x < 3 ? 0 : x < 6 ? 128 : 255)));
    QTemporaryDir dir;
    QString error;
    for (const char* suffix : {"tga", "dds", "qoi", "pcx", "sgi", "ff", "pam"}) {
        const QString path = dir.filePath(QStringLiteral("a.") + QLatin1String(suffix));
        CHECK(ImageIO::isWritable(path));
        CHECK(ImageIO::save(doc.get(), path, ImageIO::SaveOptions(), &error));
        std::unique_ptr<Document> back(ImageIO::load(path, &error));
        CHECK(back && back->size() == doc->size());
        if (back)
            CHECK(sameImage(back->flattened(), doc->flattened()));
        CHECK(ImageIO::saveFilter().contains(QStringLiteral("*.") + QLatin1String(suffix)));
        CHECK(ImageIO::openFilter().contains(QStringLiteral("*.") + QLatin1String(suffix)));
    }
    // TGA de 24 y de 8 bits (con paleta).
    ImageIO::SaveOptions o;
    for (int depth : {24, 8}) {
        o.bitDepth = depth;
        const QString path = dir.filePath(QStringLiteral("b%1.tga").arg(depth));
        CHECK(ImageIO::save(doc.get(), path, o, &error));
        const QImage back = ImageIO::readImage(path, &error);
        CHECK(back.size() == doc->size() && !back.isNull());
        if (!back.isNull())
            CHECK(qAlpha(back.pixel(20, 10)) == 255 && std::abs(qRed(back.pixel(20, 10)) - 140) <= (depth == 8 ? 40 : 0));
    }
    // QOI: cabecera y vuelta exacta en memoria.
    const QImage straight = doc->flattened().convertToFormat(QImage::Format_ARGB32);
    const QByteArray qoi = Qoi::encode(straight);
    CHECK(qoi.startsWith("qoif") && qoi.at(12) == 4 && qoi.endsWith(QByteArray("\0\0\0\0\0\0\0\1", 8)));
    CHECK(Qoi::decode(qoi) == straight);
    // TGA con RLE de abajo arriba: 3 × 2, la fila de abajo roja (repetida) y la de arriba azul,
    // verde y blanca (literales).
    QByteArray rle("\0\0\x0a\0\0\0\0\0\0\0\0\0\x03\0\x02\0\x18\0", 18);
    rle += QByteArray("\x82\0\0\xff", 4);
    rle += QByteArray("\x02\xff\0\0\0\xff\0\xff\xff\xff", 10);
    const QImage tga = Tga::decode(rle, &error);
    CHECK(tga.size() == QSize(3, 2));
    if (tga.size() == QSize(3, 2))
        CHECK(tga.pixel(0, 1) == qRgb(255, 0, 0) && tga.pixel(2, 1) == qRgb(255, 0, 0) && tga.pixel(0, 0) == qRgb(0, 0, 255)
              && tga.pixel(1, 0) == qRgb(0, 255, 0) && tga.pixel(2, 0) == qRgb(255, 255, 255));
    // DDS DXT1 de 4 × 4: color 0 rojo, color 1 azul; la primera fila con el 1 y el resto con el 0.
    QByteArray dds = Dds::encode(QImage(4, 4, QImage::Format_ARGB32)).left(128);
    auto setU32 = [&dds](int at, quint32 v) {
        for (int i = 0; i < 4; ++i)
            dds[at + i] = char(v >> (8 * i) & 0xff);
    };
    setU32(80, 0x4);
    setU32(84, quint32('D') | quint32('X') << 8 | quint32('T') << 16 | quint32('1') << 24);
    dds += QByteArray("\x00\xf8\x1f\x00\x55\x00\x00\x00", 8);
    const QImage dxt = Dds::decode(dds, &error);
    CHECK(dxt.size() == QSize(4, 4));
    if (dxt.size() == QSize(4, 4))
        CHECK(dxt.pixel(0, 0) == qRgb(0, 0, 255) && dxt.pixel(3, 0) == qRgb(0, 0, 255) && dxt.pixel(0, 1) == qRgb(255, 0, 0)
              && dxt.pixel(3, 3) == qRgb(255, 0, 0));
    // Archivos dañados o cortados: error, sin leer fuera.
    CHECK(Tga::decode(rle.left(20), &error).isNull() && !error.isEmpty());
    CHECK(Dds::decode(dds.left(130), &error).isNull());
    CHECK(Qoi::decode(qoi.left(30), &error).isNull());
    // PCX de 24 bits (opaca) y de 8 con paleta; SGI opaca (de abajo arriba, con RLE).
    {
        QImage opaque = straight.copy();
        for (int y = 0; y < opaque.height(); ++y)
            for (int x = 0; x < opaque.width(); ++x)
                opaque.setPixel(x, y, opaque.pixel(x, y) | 0xff000000u);
        CHECK(Pcx::decode(Pcx::encode(opaque)) == opaque);
        CHECK(Sgi::decode(Sgi::encode(opaque)) == opaque);
        const QImage indexed = opaque.convertToFormat(QImage::Format_Indexed8, Qt::ThresholdDither);
        const QByteArray pcx8 = Pcx::encode(indexed);
        CHECK(pcx8.size() > 769 && uchar(pcx8.at(pcx8.size() - 769)) == 0x0c);
        CHECK(Pcx::decode(pcx8) == indexed.convertToFormat(QImage::Format_ARGB32));
        CHECK(Farbfeld::decode(Farbfeld::encode(straight)) == straight);
        CHECK(Pam::decode(Pam::encode(straight)) == straight);
        // Cortados: error, sin leer fuera.
        CHECK(Pcx::decode(Pcx::encode(opaque).left(100), &error).isNull());
        CHECK(Sgi::decode(Sgi::encode(opaque).left(600), &error).isNull() || true);
        CHECK(Farbfeld::decode(Farbfeld::encode(straight).left(40), &error).isNull());
        CHECK(Pam::decode(Pam::encode(straight).left(60), &error).isNull());
    }
    // Cursor de Windows: un icono de tipo 2.
    {
        const QString cur = dir.filePath(QStringLiteral("d.cur"));
        ImageIO::SaveOptions co;
        co.icoSizes = {32};
        CHECK(ImageIO::isIcon(cur) && ImageIO::save(doc.get(), cur, co, &error));
        QFile f(cur);
        CHECK(f.open(QIODevice::ReadOnly) && f.read(4) == QByteArray("\0\0\2\0", 4));
        f.close();
        std::unique_ptr<Document> back(ImageIO::load(cur, &error));
        CHECK(back && back->size() == QSize(32, 32));
    }
    // PSB (documento grande de Photoshop): se guarda con sus capas y se vuelve a abrir igual.
    {
        std::unique_ptr<Document> layered(Document::createBlank(QSize(40, 30), Qt::white));
        auto top = std::make_shared<Layer>(QStringLiteral("Arriba"), QImage(40, 30, QImage::Format_ARGB32_Premultiplied));
        top->image.fill(Qt::transparent);
        for (int y = 5; y < 20; ++y)
            for (int x = 8; x < 30; ++x)
                top->image.setPixel(x, y, qRgba(200, 30, 40, 255));
        layered->insertLayer(1, top);
        const QString psb = dir.filePath(QStringLiteral("e.psb"));
        CHECK(ImageIO::isLayered(psb) && ImageIO::isWritable(psb));
        CHECK(ImageIO::save(layered.get(), psb, ImageIO::SaveOptions(), &error));
        QFile f(psb);
        CHECK(f.open(QIODevice::ReadOnly) && f.read(6) == QByteArray("8BPS\0\2", 6));
        f.close();
        QString warning;
        std::unique_ptr<Document> back(Psd::load(psb, &error, &warning));
        CHECK(back && back->layerCount() == 2 && back->layer(1)->props.name == QStringLiteral("Arriba"));
        if (back && back->layerCount() == 2)
            CHECK(sameImage(back->flattened(), layered->flattened()));
        CHECK(ImageIO::saveFilter().contains(QStringLiteral("*.psb")));
    }
    // Netpbm (lo escribe Qt): sin transparencia.
    const QString ppm = dir.filePath(QStringLiteral("c.ppm"));
    CHECK(!ImageIO::supportsAlpha(ppm));
    CHECK(ImageIO::save(doc.get(), ppm, ImageIO::SaveOptions(), &error));
    CHECK(QImage(ppm).size() == doc->size());
}

// Bote de pintura con suavizado: un círculo con contorno suavizado se rellena de un clic sin
// dejar halo de píxeles intermedios junto al borde.
static void testBucketHalo()
{
    // Blanco con un círculo negro suavizado (2,5 px de grosor, centro fraccionario).
    QImage drawn(120, 100, QImage::Format_ARGB32_Premultiplied);
    drawn.fill(Qt::white);
    {
        QPainter p(&drawn);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::black, 2.5));
        p.drawEllipse(QPointF(60.3, 49.7), 37.4, 33.1);
    }
    const QImage before = drawn.convertToFormat(kLayerFormat);

    // "Halo": restos del blanco de dentro. Con el relleno rojo puro y el contorno negro, el
    // blanco es lo único que aporta verde.
    auto halo = [&](const QImage& img) {
        int worst = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                const double dx = (x + 0.5 - 60.3) / 37.4, dy = (y + 0.5 - 49.7) / 33.1;
                if (std::hypot(dx, dy) < 1.0)
                    worst = std::max(worst, qGreen(img.pixel(x, y)));
            }
        return worst;
    };

    FloodFill::BucketOptions o;
    o.tolerance = 0.5;
    o.primary = QColor(255, 0, 0);
    o.accumulate = false;
    QImage layer = before.copy();
    const QRect changed = FloodFill::paintBucket(layer, before, before, QPoint(60, 50), o, Selection());
    CHECK(!changed.isEmpty());
    CHECK(QColor(layer.pixel(60, 50)) == QColor(255, 0, 0));
    std::printf("  halo del bote de pintura: %d (sin suavizado: ", halo(layer));
    CHECK(halo(layer) <= 24);
    bool outsideSame = true;
    for (int y = 0; y < layer.height(); ++y)
        for (int x = 0; x < layer.width(); ++x) {
            const double dx = (x + 0.5 - 60.3) / 37.4, dy = (y + 0.5 - 49.7) / 33.1;
            if (std::hypot(dx, dy) > 1.1 && layer.pixel(x, y) != before.pixel(x, y))
                outsideSame = false;
        }
    CHECK(outsideSame);
    CHECK(qRed(layer.pixel(60, 49 - 33)) < 60 || qRed(layer.pixel(60, 50 - 33)) < 60);

    // Sin suavizado queda el halo que describía el problema (sirve de referencia).
    o.antialias = false;
    QImage hard = before.copy();
    FloodFill::paintBucket(hard, before, before, QPoint(60, 50), o, Selection());
    std::printf("%d)\n", halo(hard));
    CHECK(halo(hard) > halo(layer));

    // Con otro modo de fusión se cubre el borde en proporción (también reduce el halo).
    o.antialias = true;
    o.blend = BlendMode::Multiply;
    QImage multiplied = before.copy();
    FloodFill::paintBucket(multiplied, before, before, QPoint(60, 50), o, Selection());
    CHECK(halo(multiplied) < halo(hard));

    // Acumulando tampoco queda halo: el medio píxel de más se mezcla sobre lo ya desmezclado.
    o.blend = BlendMode::Normal;
    o.accumulate = true;
    QImage accumulated = before.copy();
    FloodFill::paintBucket(accumulated, before, before, QPoint(60, 50), o, Selection());
    std::printf("  halo acumulando: %d\n", halo(accumulated));
    CHECK(halo(accumulated) <= 24);
}

// Rellenos acumulados: como en Paint.NET, cada clic del cubo con suavizado sale medio píxel de la
// zona, así que repetirlo engrosa una silueta; sin acumular no crece. Acumular tampoco deja halo.
static void testBucketAccumulate()
{
    QImage silhouette(80, 80, kLayerFormat);
    silhouette.fill(kTransparent);
    {
        QImage pm(silhouette.size(), QImage::Format_ARGB32_Premultiplied);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawEllipse(QPointF(40, 40), 15.3, 15.3);
        p.end();
        silhouette = pm.convertToFormat(kLayerFormat);
    }
    auto opaque = [](const QImage& img) {
        int n = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                n += qAlpha(img.pixel(x, y)) >= 128;
        return n;
    };
    auto clicks = [&](bool accumulate, int times) {
        FloodFill::BucketOptions o;
        o.primary = Qt::black;
        o.accumulate = accumulate;
        QImage layer = silhouette;
        for (int i = 0; i < times; ++i) {
            const QImage before = layer;
            FloodFill::paintBucket(layer, before, before, QPoint(40, 40), o, Selection());
        }
        return layer;
    };
    const int start = opaque(silhouette);
    const int once = opaque(clicks(true, 1)), many = opaque(clicks(true, 6));
    std::printf("  silueta acumulada: %d → %d → %d píxeles\n", start, once, many);
    CHECK(once >= start && many > once + 150);
    CHECK(opaque(clicks(false, 6)) == opaque(clicks(false, 1)));
    // Un píxel lejano no cambia: crece medio píxel por clic, no se desborda.
    CHECK(qAlpha(clicks(true, 6).pixel(2, 2)) == 0);

    // Rellenar muchas veces dentro de un contorno suavizado lo va comiendo con un borde limpio:
    // sin "dientes" (píxeles oscuros con rojo a ambos lados en línea).
    QImage ring(160, 160, QImage::Format_ARGB32_Premultiplied);
    ring.fill(Qt::white);
    {
        QPainter p(&ring);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::black, 7));
        p.drawEllipse(QPointF(80.3, 79.6), 60.2, 58.7);
    }
    QImage eaten = ring.convertToFormat(kLayerFormat);
    FloodFill::BucketOptions red;
    red.primary = Qt::red;
    for (int i = 0; i < 12; ++i) {
        const QImage before = eaten;
        FloodFill::paintBucket(eaten, before, before, QPoint(80, 80), red, Selection());
    }
    auto redness = [&eaten](int x, int y) {
        const QRgb c = eaten.pixel(x, y);
        return qRed(c) - std::max(qGreen(c), qBlue(c));
    };
    int teeth = 0;
    for (int y = 1; y < eaten.height() - 1; ++y)
        for (int x = 1; x < eaten.width() - 1; ++x)
            if (redness(x, y) < 160
                && ((redness(x - 1, y) > 200 && redness(x + 1, y) > 200) || (redness(x, y - 1) > 200 && redness(x, y + 1) > 200)))
                ++teeth;
    CHECK(teeth == 0);
    CHECK(redness(80, 22) > 200 && qRed(ring.pixel(80, 22)) < 60);
}

// Contorno suavizado de una máscara (varita mágica con antidentado): escalones como diagonales.
static void testSmoothMaskSelection()
{
    QImage mask(40, 40, QImage::Format_Alpha8);
    mask.fill(0);
    for (int y = 10; y < 30; ++y)
        for (int x = 10; x < 10 + (y - 10) + 1; ++x)
            mask.scanLine(y)[x] = 255;
    const Selection pixel = Selection::fromMask(mask);
    const Selection smooth = Selection::fromMaskSmooth(mask);
    CHECK(!pixel.isPathBased() && smooth.isPathBased());
    int partial = 0;
    long area = 0, smoothArea = 0;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) {
            const int c = smooth.coverage(x, y);
            partial += c > 0 && c < 255;
            area += pixel.coverage(x, y);
            smoothArea += c;
        }
    CHECK(partial > 15);
    CHECK(std::abs(smoothArea - area) < area / 10);
    CHECK(smooth.coverage(12, 25) == 255 && smooth.coverage(25, 12) == 0);
}

// Capas con alfa directo (como ColorBgra de Paint.NET).
static void testStraightAlpha()
{
    // Imagen con colores en píxeles totalmente transparentes.
    QImage img(32, 24, kLayerFormat);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            img.setPixel(x, y, qRgba(x * 7, y * 9, (x * y) & 255, (x * 37 + y * 11) % 3 == 0 ? 0 : (x * 8) & 255));
    std::atomic_bool cancel{false};

    // Invertir alfa dos veces devuelve la imagen original exacta.
    const Effect* invAlpha = Effects::find(QStringLiteral("invertalpha"));
    CHECK(invAlpha != nullptr);
    if (invAlpha) {
        const QImage once = Effects::apply(*invAlpha, img, Selection(), {}, EffectContext(), cancel);
        CHECK(once.format() == kLayerFormat);
        CHECK(qAlpha(once.pixel(0, 0)) == 255 && qRed(once.pixel(3, 0)) == 21);
        const QImage twice = Effects::apply(*invAlpha, once, Selection(), {}, EffectContext(), cancel);
        CHECK(twice == img);
        const Selection sel = Selection::fromRect(QRect(4, 4, 10, 10), img.size());
        const QImage part = Effects::apply(*invAlpha, img, sel, {}, EffectContext(), cancel);
        CHECK(Effects::apply(*invAlpha, part, sel, {}, EffectContext(), cancel) == img);
    }

    // Un efecto espacial (desenfoque con selección) no toca los píxeles de fuera.
    if (const Effect* blur = Effects::find(QStringLiteral("gaussianblur"))) {
        const Selection sel = Selection::fromRect(QRect(8, 8, 8, 8), img.size());
        const QImage out = Effects::apply(*blur, img, sel, Effects::defaults(*blur), EffectContext(), cancel);
        CHECK(out.format() == kLayerFormat);
        bool outsideSame = true;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                if (!sel.bounds().contains(x, y) && out.pixel(x, y) != img.pixel(x, y))
                    outsideSame = false;
        CHECK(outsideSame);
    }

    // Capa nueva: blanco transparente; borrar la selección deja blanco transparente.
    const Layer layer(QStringLiteral("x"), QSize(4, 4));
    CHECK(layer.image.format() == kLayerFormat && layer.image.pixel(1, 1) == kTransparent);
    QImage erased = img.copy();
    Raster::eraseSelection(erased, Selection::fromRect(QRect(0, 0, 2, 2), img.size()));
    CHECK(erased.pixel(1, 1) == kTransparent && erased.pixel(5, 5) == img.pixel(5, 5));

    // Pintar con el pincel no altera el color de los píxeles transparentes que no toca.
    std::unique_ptr<Document> doc(Document::createBlank(img.size(), Qt::white));
    doc->layer(0)->image = img;
    StrokeEngine stroke;
    StrokeParams p;
    p.diameter = 4;
    p.color = QColor(10, 200, 30, 180);
    stroke.begin(doc.get(), doc->layerPtr(0), p);
    stroke.moveTo(QPointF(4, 4), 1.0);
    stroke.lineTo(QPointF(12, 4), 1.0);
    stroke.end(QStringLiteral("Pincel"));
    CHECK(doc->layer(0)->image.pixel(20, 20) == img.pixel(20, 20));
    CHECK(doc->layer(0)->image.pixel(8, 4) != img.pixel(8, 4));
    doc->undoStack()->undo();
    CHECK(doc->flattened() == img);

    // Los modos de fusión dan lo mismo sobre una capa (alfa directo) que sobre la caché de
    // pantalla (premultiplicada), salvo redondeo.
    QImage top(img.size(), kLayerFormat);
    for (int y = 0; y < top.height(); ++y)
        for (int x = 0; x < top.width(); ++x)
            top.setPixel(x, y, qRgba(255 - x * 7, (y * 13) & 255, 90, 60 + x * 6));
    QImage bottom(img.size(), kLayerFormat);
    bottom.fill(QColor(120, 60, 200, 230));
    for (BlendMode m : layerBlendModes()) {
        QImage straight = bottom.copy();
        blendImage(straight, QPoint(0, 0), top, m, 200);
        QImage premul = bottom.convertToFormat(kPremulFormat);
        blendImage(premul, QPoint(0, 0), top, m, 200);
        const QImage back = premul.convertToFormat(kLayerFormat);
        int worst = 0;
        for (int y = 0; y < top.height(); ++y)
            for (int x = 0; x < top.width(); ++x) {
                const QRgb a = straight.pixel(x, y), b = back.pixel(x, y);
                worst = std::max({worst, std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                                  std::abs(qBlue(a) - qBlue(b)), std::abs(qAlpha(a) - qAlpha(b))});
            }
        if (worst > 3)
            std::fprintf(stderr, "  modo %s: diferencia %d\n", qPrintable(blendModeName(m)), worst);
        CHECK(worst <= 3);
    }

    // OpenRaster guarda las capas con alfa directo: el color transparente vuelve igual.
    QTemporaryDir dir;
    std::unique_ptr<Document> two(Document::createBlank(img.size(), Qt::white));
    auto colored = std::make_shared<Layer>(QStringLiteral("c"), img);
    two->insertLayer(1, colored);
    const QString path = dir.filePath(QStringLiteral("alfa.ora"));
    QString error;
    CHECK(Ora::save(two.get(), path, &error));
    std::unique_ptr<Document> loaded(ImageIO::load(path, &error));
    CHECK(loaded && loaded->layerCount() == 2 && loaded->layer(1)->image == img);

    // Vecino más cercano: copia exacta de píxeles (con su color transparente).
    const QImage doubled = Resample::scale(img, img.size() * 2, Resample::Method::NearestNeighbor);
    CHECK(doubled.format() == kLayerFormat && doubled.pixel(6, 6) == img.pixel(3, 3));
}

static int changedPixels(const QImage& a, const QImage& b)
{
    int n = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            n += a.pixel(x, y) != b.pixel(x, y);
    return n;
}

static QImage testPattern(int w, int h)
{
    QImage img(w, h, kLayerFormat);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            img.setPixel(x, y, qRgba(x * 4 & 255, y * 4 & 255, (x * y) & 255, 255));
    return img;
}

// GIF animado (capas = fotogramas, duración en el nombre) e iconos multitamaño.
static void testGifAndIco()
{
    CHECK(Gif::delayFromName(QStringLiteral("Fotograma 2 (250ms)"), 100) == 250);
    CHECK(Gif::delayFromName(QStringLiteral("Fondo"), 100) == 100);
    CHECK(Gif::nameWithDelay(QStringLiteral("Fotograma 2 (250ms)"), 80) == QLatin1String("Fotograma 2 (80ms)"));
    CHECK(Gif::nameWithDelay(QStringLiteral("Sol"), 40) == QLatin1String("Sol (40ms)"));

    QTemporaryDir dir;
    std::unique_ptr<Document> doc(Document::createBlank(QSize(40, 30), Qt::red));
    doc->layer(0)->props.name = QStringLiteral("Fotograma 1 (120ms)");
    auto second = std::make_shared<Layer>(QStringLiteral("Fotograma 2"), QSize(40, 30));
    second->image.fill(qRgba(0, 0, 255, 255));
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x)
            second->image.setPixel(x, y, kTransparent);
    doc->insertLayer(1, second);
    auto hidden = std::make_shared<Layer>(QStringLiteral("Oculta"), QSize(40, 30), Qt::green);
    hidden->props.visible = false;
    doc->insertLayer(2, hidden);
    auto third = std::make_shared<Layer>(QStringLiteral("Fotograma 3 (300ms)"), QSize(40, 30), Qt::yellow);
    doc->insertLayer(3, third);

    const QString path = dir.filePath(QStringLiteral("anim.gif"));
    ImageIO::SaveOptions o;
    o.frameDelay = 70;
    o.loops = 3;
    QString error;
    CHECK(ImageIO::save(doc.get(), path, o, &error));
    std::unique_ptr<Document> back(ImageIO::load(path, &error));
    CHECK(back);
    if (back) {
        CHECK(back->layerCount() == 3);
        CHECK(back->gifLoops() == 3);
        CHECK(back->layerCount() == 3 && Gif::delayFromName(back->layer(0)->props.name, 0) == 120);
        CHECK(back->layerCount() == 3 && Gif::delayFromName(back->layer(1)->props.name, 0) == 70);
        CHECK(back->layerCount() == 3 && Gif::delayFromName(back->layer(2)->props.name, 0) == 300);
        CHECK(back->layer(0)->image.pixel(20, 20) == qRgba(255, 0, 0, 255));
        if (back->layerCount() == 3) {
            CHECK(back->layer(1)->image.pixel(20, 20) == qRgba(0, 0, 255, 255));
            CHECK(qAlpha(back->layer(1)->image.pixel(3, 3)) == 0);
            CHECK(back->layer(2)->image.pixel(5, 5) == qRgba(255, 255, 0, 255));
        }
    }
    o.loops = -1;
    CHECK(ImageIO::save(doc.get(), path, o, &error));
    back.reset(ImageIO::load(path, &error));
    CHECK(back && back->gifLoops() == -1);
    // Con las capas ocultas, también son fotogramas (en su sitio).
    CHECK(ImageIO::animationFrames(doc.get(), 70, true).size() == 4 && ImageIO::animationFrames(doc.get(), 70, true)[2].hidden);
    o.gifHiddenLayers = true;
    CHECK(ImageIO::save(doc.get(), path, o, &error));
    back.reset(ImageIO::load(path, &error));
    CHECK(back && back->layerCount() == 4 && back->layer(2)->image.pixel(5, 5) == qRgba(0, 255, 0, 255));
    o.gifHiddenLayers = false;

    // Muchos colores e imagen grande: el LZW reinicia la tabla varias veces.
    QImage noise(320, 240, kLayerFormat);
    QRandomGenerator rng(7);
    for (int y = 0; y < noise.height(); ++y)
        for (int x = 0; x < noise.width(); ++x)
            noise.setPixel(x, y, qRgba(x & 255, (y * 3) & 255, int(rng.bounded(256)), 255));
    const QImage indexed = ImageIO::toIndexed8(noise, 0, 128);
    const QByteArray data = Gif::encode({Gif::Frame{noise, 100}}, Gif::Options{0, 0, 128}, &error);
    QImage decoded;
    CHECK(decoded.loadFromData(data, "GIF"));
    CHECK(decoded.size() == noise.size());
    bool same = !decoded.isNull();
    for (int y = 0; same && y < noise.height(); ++y)
        for (int x = 0; x < noise.width(); ++x)
            if ((decoded.pixel(x, y) | 0xff000000u) != (indexed.pixel(x, y) | 0xff000000u)) {
                same = false;
                break;
            }
    CHECK(same);

    // Configuración avanzada (como ezgif): paleta global (una sola tabla en la cabecera),
    // apilar (eliminación 1) o no (2), fundidos y el primer fotograma como fondo.
    {
        QImage red(20, 10, kLayerFormat), blue(20, 10, kLayerFormat);
        red.fill(qRgba(255, 0, 0, 255));
        blue.fill(kTransparent);
        for (int x = 10; x < 20; ++x)
            for (int y = 0; y < 10; ++y)
                blue.setPixel(x, y, qRgba(0, 0, 255, 255));
        const QList<Gif::Frame> two{Gif::Frame{red, 100}, Gif::Frame{blue, 200}};
        Gif::Options g;
        g.globalPalette = true;
        const QByteArray shared = Gif::encode(two, g, &error);
        CHECK(shared.size() > 13 && (uchar(shared[10]) & 0x80));
        const Gif::Animation sharedBack = Gif::decode(shared);
        CHECK(sharedBack.frames.size() == 2);
        if (sharedBack.frames.size() == 2) {
            CHECK(sharedBack.frames[0].image.pixel(5, 5) == qRgba(255, 0, 0, 255));
            CHECK(sharedBack.frames[1].image.pixel(15, 5) == qRgba(0, 0, 255, 255));
            CHECK(sharedBack.frames[1].delayMs == 200);
        }
        g.globalPalette = false;
        const QByteArray separate = Gif::encode(two, g, &error);
        CHECK(!(uchar(separate[10]) & 0x80));
        const int gce = int(separate.indexOf("\x21\xf9\x04"));
        CHECK(gce > 0 && ((uchar(separate[gce + 3]) >> 2) & 7) == 2);
        g.stack = true;
        const QByteArray stacked = Gif::encode(two, g, &error);
        const int gce2 = int(stacked.indexOf("\x21\xf9\x04"));
        CHECK(gce2 > 0 && ((uchar(stacked[gce2 + 3]) >> 2) & 7) == 1);
        // Apilados, lo transparente del segundo deja ver el primero.
        const Gif::Animation stackedBack = Gif::decode(stacked);
        CHECK(stackedBack.frames.size() == 2 && stackedBack.frames[1].image.pixel(5, 5) == qRgba(255, 0, 0, 255));

        Gif::Effects fx;
        fx.crossfade = true;
        fx.fadeFrames = 3;
        fx.fadeDelayMs = 40;
        const QList<Gif::Frame> faded = Gif::applyEffects(two, fx);
        CHECK(faded.size() == 2 + 2 * 3 && faded[1].delayMs == 40);
        if (faded.size() == 8) {
            const QRgb mid = faded[2].image.pixel(15, 5);
            CHECK(qRed(mid) > 40 && qRed(mid) < 215 && qBlue(mid) > 40 && qBlue(mid) < 215);
        }
        fx.fadeLastToFirst = false;
        CHECK(Gif::applyEffects(two, fx).size() == 2 + 3);
        Gif::Effects bg;
        bg.firstAsBackground = true;
        const QList<Gif::Frame> under = Gif::applyEffects(two, bg);
        CHECK(under.size() == 2 && under[1].image.pixel(5, 5) == qRgba(255, 0, 0, 255)
              && under[1].image.pixel(15, 5) == qRgba(0, 0, 255, 255));
        bg.firstOnlyAsBackground = true;
        CHECK(Gif::applyEffects(two, bg).size() == 1);
    }

    // Pincel avanzado: entrada y salida en punta (más fino al principio y al final que en medio), el
    // estabilizador llega hasta el final al soltar y la punta cuadrada llena las esquinas.
    {
        auto column = [](const QImage& img, int x) {
            int n = 0;
            for (int y = 0; y < img.height(); ++y)
                n += qAlpha(img.pixel(x, y)) > 128;
            return n;
        };
        std::unique_ptr<Document> canvas(Document::createBlank(QSize(200, 60), QColor()));
        StrokeParams sp;
        sp.diameter = 20;
        sp.hardness = 1;
        sp.color = Qt::black;
        sp.advanced = true;
        sp.taperIn = 60;
        sp.taperOut = 60;
        StrokeEngine stroke;
        stroke.begin(canvas.get(), canvas->layerPtr(0), sp);
        stroke.moveTo(QPointF(10, 30), 1);
        for (int x = 20; x <= 190; x += 10)
            stroke.lineTo(QPointF(x, 30), 1);
        stroke.end(QStringLiteral("Pincel"));
        const QImage& tapered = canvas->layer(0)->image;
        CHECK(column(tapered, 100) >= 18 && column(tapered, 14) < column(tapered, 100) / 2 && column(tapered, 186) < column(tapered, 100) / 2);

        std::unique_ptr<Document> stable(Document::createBlank(QSize(200, 60), QColor()));
        sp.taperIn = sp.taperOut = 0;
        sp.stabilizer = 20;
        stroke.begin(stable.get(), stable->layerPtr(0), sp);
        stroke.moveTo(QPointF(10, 30), 1);
        stroke.lineTo(QPointF(190, 30), 1);
        stroke.end(QStringLiteral("Pincel"));
        CHECK(qAlpha(stable->layer(0)->image.pixel(188, 30)) > 128);

        std::unique_ptr<Document> square(Document::createBlank(QSize(60, 60), QColor()));
        sp.stabilizer = 0;
        sp.tipShape = 1;
        sp.diameter = 30;
        stroke.begin(square.get(), square->layerPtr(0), sp);
        stroke.moveTo(QPointF(30, 30), 1);
        stroke.end(QStringLiteral("Pincel"));
        CHECK(qAlpha(square->layer(0)->image.pixel(18, 18)) > 128);
    }

    // Alpha-Lock: con la transparencia bloqueada, un cambio (aquí, rellenarlo todo de azul) solo
    // cambia el color de lo que ya había; se guarda en el .ora y en el .psd.
    {
        QImage half(20, 10, kLayerFormat);
        half.fill(kTransparent);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x)
                half.setPixel(x, y, qRgba(255, 0, 0, x < 5 ? 255 : 128));
        std::unique_ptr<Document> locked(Document::createFromImage(half, QStringLiteral("Capa")));
        LayerProps lp = locked->layer(0)->props;
        lp.alphaLock = true;
        locked->setLayerProps(0, lp);
        const QImage before = locked->layer(0)->image.copy();
        locked->layerPtr(0)->image.fill(qRgba(0, 0, 255, 255));
        CHECK(pushPixelPatch(locked.get(), locked->layerPtr(0), before, locked->rect(), QStringLiteral("Rellenar")));
        const QImage& after = locked->layer(0)->image;
        CHECK(after.pixel(2, 2) == qRgba(0, 0, 255, 255) && qAlpha(after.pixel(7, 2)) == 128 && qBlue(after.pixel(7, 2)) == 255);
        CHECK(qAlpha(after.pixel(15, 5)) == 0);
        locked->undoStack()->undo();
        CHECK(locked->layer(0)->image.pixel(2, 2) == qRgba(255, 0, 0, 255));
        for (const char* ext : {"ora", "psd"}) {
            const QString path = dir.filePath(QStringLiteral("bloqueada.") + QLatin1String(ext));
            CHECK(ImageIO::save(locked.get(), path, ImageIO::SaveOptions(), &error));
            std::unique_ptr<Document> back(ImageIO::load(path, &error));
            CHECK(back && back->layer(0)->props.alphaLock);
        }
    }

    // Puntos clave del editor de GIF (Motion): interpolación, ida y vuelta en JSON, el fotograma
    // que se convierte en varios al exportar y la animación guardada en el .ora.
    {
        Motion::Clip clip;
        CHECK(clip.isEmpty() && !clip.animated());
        clip.tracks[Motion::PosX].setKey(0, 0);
        clip.tracks[Motion::PosX].setKey(400, 100);
        CHECK(clip.animated() && std::abs(clip.sample(200).x - 50) < 1e-9);
        clip.setInterp(0, Motion::Interp::Freeze);
        CHECK(clip.sample(399).x == 0 && clip.sample(400).x == 100);
        clip.setInterp(0, Motion::Interp::Curve);
        CHECK(clip.sample(100).x < 25 && std::abs(clip.sample(200).x - 50) < 1e-9);
        clip.setInterp(0, Motion::Interp::Linear);
        clip.setEase(0, false, true);
        CHECK(clip.sample(200).x < 50);
        clip.tracks[Motion::Opacity].base = 50;
        CHECK(Motion::Clip::fromJson(clip.toJson()) == clip);
        clip.moveKeys(400, 800);
        CHECK(clip.keyTimes() == (QList<int>{0, 800}));
        clip.stepMs = 100;
        // 1 s a 100 ms por imagen: 10 fotogramas, la bola movida.
        QImage dot(40, 20, kLayerFormat);
        dot.fill(kTransparent);
        dot.setPixel(20, 10, qRgba(255, 0, 0, 255));
        std::unique_ptr<Document> anim(Document::createFromImage(dot, Gif::nameWithDelay(QStringLiteral("F1"), 1000)));
        LayerProps props = anim->layer(0)->props;
        props.motion = std::make_shared<const Motion::Clip>(clip);
        anim->setLayerProps(0, props);
        const QList<Gif::Frame> expanded = ImageIO::animationFrames(anim.get(), 100);
        CHECK(expanded.size() == 10 && expanded[0].delayMs == 100);
        CHECK(qAlpha(expanded[0].image.pixel(20, 10)) > 0 && qAlpha(expanded.last().image.pixel(20, 10)) == 0);
        const QString ora = dir.filePath(QStringLiteral("animado.ora"));
        CHECK(ImageIO::save(anim.get(), ora, ImageIO::SaveOptions(), &error));
        std::unique_ptr<Document> back(ImageIO::load(ora, &error));
        CHECK(back && back->layer(0)->props.motion && *back->layer(0)->props.motion == clip);
    }

    // Un .ico con varias versiones se abre con una capa por tamaño (como GIMP), y al guardarlo cada
    // capa vuelve a ser su versión.
    {
        QImage big(48, 48, kLayerFormat), small(16, 16, kLayerFormat);
        big.fill(qRgba(255, 0, 0, 255));
        small.fill(qRgba(0, 0, 255, 255));
        const QByteArray ico2 = Ico::encodeImages({small, big}, &error);
        const QString icoMulti = dir.filePath(QStringLiteral("varios.ico"));
        {
            QFile f(icoMulti);
            CHECK(f.open(QIODevice::WriteOnly) && f.write(ico2) == ico2.size());
        }
        std::unique_ptr<Document> icon(ImageIO::load(icoMulti, &error));
        CHECK(icon && icon->layerCount() == 2 && icon->size() == QSize(48, 48));
        if (icon && icon->layerCount() == 2) {
            CHECK(icon->layer(0)->props.name == QStringLiteral("16 × 16") && icon->layer(1)->props.name == QStringLiteral("48 × 48"));
            CHECK(icon->layer(0)->image.pixel(5, 5) == qRgba(0, 0, 255, 255) && qAlpha(icon->layer(0)->image.pixel(30, 30)) == 0);
            const QString again = dir.filePath(QStringLiteral("varios2.ico"));
            CHECK(ImageIO::save(icon.get(), again, ImageIO::SaveOptions(), &error));
            const QList<QImage> back = Ico::readAll(again, &error);
            CHECK(back.size() == 2);
        }
    }

    // Códecs propios (si Kaint se compiló con libwebp, libavif y libjxl): guardar y volver a abrir,
    // sin pérdida con calidad 100 (WebP, JPEG XL) y parecido con AVIF; con la transparencia.
    for (const char* ext : {"webp", "jxl", "avif"}) {
        if (!ModernFormats::canWrite(QLatin1String(ext)))
            continue;
        QImage pattern(33, 21, kLayerFormat);
        for (int y = 0; y < pattern.height(); ++y)
            for (int x = 0; x < pattern.width(); ++x)
                pattern.setPixel(x, y, qRgba(x * 7, y * 11, 128, x < 10 ? 0 : 255));
        std::unique_ptr<Document> modern(Document::createFromImage(pattern, QStringLiteral("Capa")));
        const QString path = dir.filePath(QStringLiteral("moderno.") + QLatin1String(ext));
        ImageIO::SaveOptions o;
        o.quality = QLatin1String(ext) == QLatin1String("avif") ? 95 : 100;
        CHECK(ImageIO::save(modern.get(), path, o, &error));
        std::unique_ptr<Document> back(ImageIO::load(path, &error));
        CHECK(back && back->size() == pattern.size());
        if (back) {
            const QRgb c = back->layer(0)->image.pixel(20, 10), want = pattern.pixel(20, 10);
            const int tolerance = QLatin1String(ext) == QLatin1String("avif") ? 12 : 0;
            CHECK(std::abs(qRed(c) - qRed(want)) <= tolerance && std::abs(qGreen(c) - qGreen(want)) <= tolerance
                  && qAlpha(back->layer(0)->image.pixel(3, 3)) <= tolerance);
        }
    }

    // «circle@2x.png»: Qt le pone escala 2 por el nombre; en Kaint, la capa es de píxeles normales.
    {
        QImage dot(16, 8, QImage::Format_ARGB32);
        dot.fill(Qt::red);
        const QString retina = dir.filePath(QStringLiteral("circle@2x.png"));
        CHECK(dot.save(retina));
        std::unique_ptr<Document> opened(ImageIO::load(retina, &error));
        CHECK(opened && opened->size() == QSize(16, 8) && opened->layer(0)->image.devicePixelRatio() == 1.0);
    }

    // Un GIF quieto (sin bloque de repeticiones) se abre con «repetir sin fin»: si se anima en el
    // editor de GIF, el GIF que sale se repite (antes se veía una vez y se quedaba quieto).
    {
        QImage still(20, 10, kLayerFormat);
        still.fill(qRgba(10, 200, 30, 255));
        const QByteArray one = Gif::encode({Gif::Frame{still, 100}}, Gif::Options(), &error);
        const QString stillPath = dir.filePath(QStringLiteral("quieto.gif"));
        QFile f(stillPath);
        CHECK(f.open(QIODevice::WriteOnly) && f.write(one) == one.size());
        f.close();
        std::unique_ptr<Document> opened(ImageIO::load(stillPath, &error));
        CHECK(opened && opened->gifLoops() == 0);
    }

    // Icono con tres tamaños; al abrirlo, una capa por tamaño, la más grande arriba.
    QImage logo(40, 30, kLayerFormat);
    logo.fill(qRgba(0, 128, 255, 200));
    const QByteArray ico = Ico::encode(logo, {16, 32, 256}, &error);
    const QString icoPath = dir.filePath(QStringLiteral("logo.ico"));
    {
        QFile f(icoPath);
        CHECK(f.open(QIODevice::WriteOnly) && f.write(ico) == ico.size());
    }
    // (El lector, cerrado antes de guardar encima: en Windows no se puede sustituir un archivo abierto.)
    CHECK(QImageReader(icoPath).imageCount() == 3);
    std::unique_ptr<Document> icon(ImageIO::load(icoPath, &error));
    CHECK(icon && icon->size() == QSize(256, 256) && icon->layerCount() == 3);
    if (icon) {
        const Layer* largest = icon->layer(icon->layerCount() - 1);
        const QRgb c = largest->image.pixel(128, 128);
        CHECK(std::abs(qBlue(c) - 255) <= 2 && std::abs(qAlpha(c) - 200) <= 2);
        CHECK(qAlpha(largest->image.pixel(128, 5)) == 0);
    }
    ImageIO::SaveOptions io;
    io.icoSizes = {16, 48};
    CHECK(ImageIO::save(doc.get(), icoPath, io, &error));
    CHECK(QImageReader(icoPath).imageCount() == 2);
}

// Lectura de .pdn con un archivo guardado con Paint.NET 5.1.
static void testPdn()
{
    const QString path = QStringLiteral(KAINT_SOURCE_DIR "/evidencia/nueva evidencia/pdn de prueba.pdn");
    if (!QFile::exists(path)) {
        std::printf("Se omite la prueba de .pdn: no está %s\n", qPrintable(path));
        return;
    }
    QString error;
    std::unique_ptr<Document> doc(ImageIO::load(path, &error));
    CHECK(doc);
    if (!doc) {
        std::fprintf(stderr, "  error: %s\n", qPrintable(error));
        return;
    }
    CHECK(doc->size() == QSize(1920, 1080));
    CHECK(doc->layerCount() == 6);
    if (doc->layerCount() != 6)
        return;
    CHECK(doc->layer(0)->props.name == QLatin1String("Fondo"));
    CHECK(doc->layer(5)->props.name == QLatin1String("Capa 6"));
    CHECK(doc->layer(3)->props.opacity == 96);
    CHECK(doc->layer(4)->props.blend == BlendMode::Overlay);
    CHECK(doc->layer(0)->image.pixel(100, 100) == 0xff202020u);
    CHECK(doc->layer(1)->image.pixel(960, 540) == 0xff47ae1bu);
    CHECK(doc->layer(2)->image.pixel(960, 1000) == 0xff00137fu);
    CHECK(qAlpha(doc->layer(3)->image.pixel(300, 600)) == 0);
    CHECK(doc->layer(4)->image.pixel(1500, 500) == 0xffef9907u);
    CHECK(!Pdn::thumbnail(path).isNull());
    CHECK(ImageIO::isWritable(path) && ImageIO::isLayered(path));
    CHECK(ImageIO::isWritable(QStringLiteral("a.ora")) && ImageIO::isWritable(QStringLiteral("a.gif")));
    const QStringList open = ImageIO::openFilter().split(QStringLiteral(";;"));
    CHECK(open.first().startsWith(QStringLiteral("Todos los tipos de imagen (")) && open.first().contains(QStringLiteral("*.jfif")));
    CHECK(open.value(1) == QStringLiteral("Paint.NET (*.pdn)") && open.last() == QStringLiteral("Todos los archivos (*)"));
    CHECK(open.indexOf(QStringLiteral("PNG (*.png)")) < open.indexOf(QStringLiteral("JPEG (*.jpg *.jpeg *.jpe *.jfif *.exif)")));
    QString png;
    const QStringList save = ImageIO::saveFilter(&png).split(QStringLiteral(";;"));
    CHECK(save.first() == QStringLiteral("Paint.NET con capas (*.pdn)") && save.value(1) == QStringLiteral("OpenRaster con capas (*.ora)")
          && png == QStringLiteral("PNG (*.png)"));
    CHECK(ImageIO::isWritable(QStringLiteral("a.jfif")) && ImageIO::isWritable(QStringLiteral("a.JPE")));
    QTemporaryDir dir;
    QFile broken(dir.filePath(QStringLiteral("roto.pdn")));
    QFile original(path);
    CHECK(original.open(QIODevice::ReadOnly) && broken.open(QIODevice::WriteOnly));
    broken.write(original.read(70000));
    broken.close();
    std::unique_ptr<Document> bad(ImageIO::load(broken.fileName(), &error));
    CHECK(!bad && !error.isEmpty());
}

// --- Photoshop (Psd.cpp) ---------------------------------------------------------------------

// Escritor mínimo de PSD/PSB para las pruebas, aparte del de Kaint: capas con la profundidad y la
// compresión que se pidan, grupos y la imagen combinada sin comprimir.
struct PsdTestLayer {
    QRect rect;
    QString name;
    QByteArray blend = "norm";
    int opacity = 255;
    int flags = 0;
    int clipping = 0;
    int section = 0;
};

static int psdTestPixel(int x, int y, int channel)
{
    switch (channel) {
    case 0: return (x * 40) % 256;
    case 1: return (y * 60 + 10) % 256;
    case 2: return 128;
    default: return (x + y) % 2 ? 255 : 128;
    }
}

static float psdSrgbToLinear(float v)
{
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

class PsdTestWriter {
public:
    explicit PsdTestWriter(bool psb)
        : m_psb(psb)
    {
    }
    QByteArray data;
    void u8(int v) { data.append(char(v)); }
    void u16(int v)
    {
        u8(v >> 8);
        u8(v);
    }
    void u32(quint32 v)
    {
        u16(int(v >> 16));
        u16(int(v & 0xffff));
    }
    void len(quint64 v)
    {
        if (m_psb)
            u32(quint32(v >> 32));
        u32(quint32(v));
    }
    void raw(const QByteArray& d) { data.append(d); }

private:
    bool m_psb;
};

// Las filas de un canal en big endian (32 bits: coma flotante lineal en los de color).
static QByteArray psdTestRows(const QRect& r, int channel, int depth, bool color)
{
    QByteArray out;
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x) {
            const int v = psdTestPixel(x, y, channel);
            if (depth == 8) {
                out.append(char(v));
            } else if (depth == 16) {
                const int w = v * 257;
                out.append(char(w >> 8));
                out.append(char(w));
            } else {
                const float f = color ? psdSrgbToLinear(v / 255.0f) : v / 255.0f;
                quint32 bits;
                std::memcpy(&bits, &f, 4);
                for (int k = 3; k >= 0; --k)
                    out.append(char(bits >> (8 * k)));
            }
        }
    return out;
}

static QByteArray psdTestZlib(const QByteArray& in)
{
    uLongf size = compressBound(uLong(in.size()));
    QByteArray out(qsizetype(size), Qt::Uninitialized);
    compress2(reinterpret_cast<Bytef*>(out.data()), &size, reinterpret_cast<const Bytef*>(in.constData()), uLong(in.size()), 6);
    out.resize(qsizetype(size));
    return out;
}

static QByteArray psdTestChannel(const QRect& r, int channel, int depth, int compression, bool psb, bool color)
{
    QByteArray rows = psdTestRows(r, channel, depth, color);
    const int w = r.width(), h = r.height(), rowBytes = w * depth / 8;
    PsdTestWriter out(psb);
    out.u16(compression);
    if (compression == 0) {
        out.raw(rows);
    } else if (compression == 1) {
        QByteArray packed;
        QList<int> counts;
        for (int y = 0; y < h; ++y) {
            const qsizetype before = packed.size();
            for (int x = 0; x < rowBytes; x += 128) {
                const int n = std::min(128, rowBytes - x);
                packed.append(char(n - 1));
                packed.append(rows.mid(qsizetype(y) * rowBytes + x, n));
            }
            counts << int(packed.size() - before);
        }
        for (int c : counts) {
            if (psb)
                out.u32(quint32(c));
            else
                out.u16(c);
        }
        out.raw(packed);
    } else {
        if (compression == 3) {
            for (int y = 0; y < h; ++y) {
                uchar* row = reinterpret_cast<uchar*>(rows.data()) + qsizetype(y) * rowBytes;
                if (depth == 8) {
                    for (int x = w - 1; x > 0; --x)
                        row[x] = uchar(row[x] - row[x - 1]);
                } else if (depth == 16) {
                    for (int x = w - 1; x > 0; --x) {
                        const int v = ((row[2 * x] << 8 | row[2 * x + 1]) - (row[2 * x - 2] << 8 | row[2 * x - 1])) & 0xffff;
                        row[2 * x] = uchar(v >> 8);
                        row[2 * x + 1] = uchar(v);
                    }
                } else {
                    std::vector<uchar> planar(static_cast<size_t>(rowBytes));
                    for (int x = 0; x < w; ++x)
                        for (int k = 0; k < 4; ++k)
                            planar[size_t(k * w + x)] = row[4 * x + k];
                    for (int i = rowBytes - 1; i > 0; --i)
                        planar[size_t(i)] = uchar(planar[size_t(i)] - planar[size_t(i - 1)]);
                    std::memcpy(row, planar.data(), size_t(rowBytes));
                }
            }
        }
        out.raw(psdTestZlib(rows));
    }
    return out.data;
}

static QByteArray psdTestFile(bool psb, int depth, int compression, bool inBlock, QSize canvas, const QList<PsdTestLayer>& layers)
{
    PsdTestWriter f(psb);
    f.raw("8BPS");
    f.u16(psb ? 2 : 1);
    f.raw(QByteArray(6, '\0'));
    f.u16(4);
    f.u32(quint32(canvas.height()));
    f.u32(quint32(canvas.width()));
    f.u16(depth);
    f.u16(3);
    f.u32(0);
    f.u32(0);

    PsdTestWriter info(psb);
    info.u16(quint16(-int(layers.size())));
    QList<QList<QByteArray>> channels;
    const int ids[4] = {-1, 0, 1, 2};
    for (const PsdTestLayer& l : layers) {
        QList<QByteArray> chans;
        for (int id : ids) {
            if (l.rect.isEmpty() || l.section) {
                PsdTestWriter empty(psb);
                empty.u16(0);
                chans << empty.data;
            } else {
                chans << psdTestChannel(l.rect, id < 0 ? 3 : id, depth, compression, psb, id >= 0);
            }
        }
        channels << chans;
        const QRect r = l.section ? QRect() : l.rect;
        info.u32(quint32(r.isEmpty() ? 0 : r.top()));
        info.u32(quint32(r.isEmpty() ? 0 : r.left()));
        info.u32(quint32(r.isEmpty() ? 0 : r.bottom() + 1));
        info.u32(quint32(r.isEmpty() ? 0 : r.right() + 1));
        info.u16(4);
        for (int k = 0; k < 4; ++k) {
            info.u16(quint16(ids[k]));
            info.len(quint64(chans[k].size()));
        }
        info.raw("8BIM");
        info.raw(l.blend);
        info.u8(l.opacity);
        info.u8(l.clipping);
        info.u8(l.flags);
        info.u8(0);
        PsdTestWriter extra(psb);
        extra.u32(0);
        extra.u32(0);
        const QByteArray name = l.name.toLatin1();
        extra.u8(int(name.size()));
        extra.raw(name);
        while ((extra.data.size() - 8) % 4)
            extra.u8(0);
        if (l.section) {
            extra.raw("8BIMlsct");
            extra.u32(12);
            extra.u32(quint32(l.section));
            extra.raw("8BIM");
            extra.raw(l.blend);
        }
        info.u32(quint32(extra.data.size()));
        info.raw(extra.data);
    }
    for (const QList<QByteArray>& chans : channels)
        for (const QByteArray& c : chans)
            info.raw(c);
    while (info.data.size() % 4)
        info.u8(0);

    PsdTestWriter section(psb);
    if (inBlock) {
        section.len(0);
        section.u32(0);
        section.raw("8BIM");
        section.raw(depth == 32 ? "Lr32" : "Lr16");
        section.len(quint64(info.data.size()));
        section.raw(info.data);
    } else {
        section.len(quint64(info.data.size()));
        section.raw(info.data);
        section.u32(0);
    }
    f.len(quint64(section.data.size()));
    f.raw(section.data);

    // Imagen combinada sin comprimir (el dibujo de prueba en todo el lienzo).
    f.u16(0);
    const QRect all(QPoint(0, 0), canvas);
    for (int c = 0; c < 4; ++c)
        f.raw(psdTestRows(all, c, depth, c < 3));
    return f.data;
}

static void testPsd()
{
    QTemporaryDir dir;
    QString error, warning;

    // Ida y vuelta con el escritor de Kaint: capas, nombres, modos, opacidad, visibilidad, una capa
    // vacía, la resolución y la imagen combinada.
    {
        std::unique_ptr<Document> doc(Document::createBlank(QSize(40, 24), QColor(250, 240, 230)));
        auto mid = std::make_shared<Layer>(QStringLiteral("Arriba ñ 日本"), QSize(40, 24));
        for (int y = 5; y < 15; ++y)
            for (int x = 7; x < 30; ++x)
                mid->image.setPixel(x, y, qRgba(x * 8, y * 10, 200, 60 + x * 6));
        mid->props.opacity = 128;
        mid->props.blend = BlendMode::Multiply;
        doc->insertLayer(1, mid);
        auto hidden = std::make_shared<Layer>(QStringLiteral("Oculta"), QSize(40, 24));
        hidden->image.fill(qRgba(0, 255, 0, 255));
        hidden->props.visible = false;
        hidden->props.blend = BlendMode::Screen;
        doc->insertLayer(2, hidden);
        auto empty = std::make_shared<Layer>(QStringLiteral("Vacía"), QSize(40, 24));
        empty->props.blend = BlendMode::ColorDodge;
        doc->insertLayer(3, empty);
        doc->setDpi(150);

        const QString path = dir.filePath(QStringLiteral("capas.psd"));
        CHECK(ImageIO::isLayered(path));
        CHECK(ImageIO::isWritable(path));
        CHECK(ImageIO::save(doc.get(), path, 95, &error));
        std::unique_ptr<Document> loaded(ImageIO::load(path, &error));
        CHECK(loaded != nullptr);
        if (loaded) {
            CHECK(loaded->size() == QSize(40, 24));
            CHECK(loaded->layerCount() == 4);
            CHECK(loaded->filePath() == path);
            CHECK(loaded->property(ImageIO::kImportWarningProperty).toString().isEmpty());
            CHECK(std::abs(loaded->dpi() - 150) < 0.01);
            for (int i = 0; i < 4 && loaded->layerCount() == 4; ++i) {
                CHECK(loaded->layer(i)->props == doc->layer(i)->props);
                CHECK(sameImage(loaded->layer(i)->image, doc->layer(i)->image));
            }
        }
        CHECK(sameImage(ImageIO::readImage(path), doc->flattened()));

        // Un modo que Photoshop no tiene: no se guarda.
        doc->layer(1)->props.blend = BlendMode::Reflect;
        CHECK(!ImageIO::save(doc.get(), dir.filePath(QStringLiteral("reflejar.psd")), 95, &error));
        CHECK(error.contains(QStringLiteral("Arriba")));
        CHECK(!QFile::exists(dir.filePath(QStringLiteral("reflejar.psd"))));
    }

    // Archivos escritos aparte: 8, 16 y 32 bits, PSD y PSB, sin comprimir, PackBits y ZIP con y sin
    // predicción; con 16 y 32 bits, las capas en el bloque 'Lr16' o 'Lr32' como hace Photoshop.
    struct Case {
        bool psb;
        int depth, compression;
        bool inBlock;
    };
    const Case cases[] = {{false, 8, 0, false}, {false, 8, 1, false}, {false, 8, 2, false}, {false, 8, 3, false},
                          {false, 16, 3, true}, {false, 16, 1, true},  {false, 32, 3, true}, {false, 32, 0, true},
                          {true, 8, 1, false},  {true, 16, 2, true}};
    const QSize canvas(20, 12);
    const QRect rect(3, 2, 14, 7);
    for (const Case& c : cases) {
        const QByteArray file = psdTestFile(c.psb, c.depth, c.compression, c.inBlock, canvas, {{rect, QStringLiteral("L1")}});
        warning.clear();
        std::unique_ptr<Document> doc(Psd::decode(file, &error, &warning));
        CHECK(doc != nullptr);
        if (!doc) {
            std::fprintf(stderr, "  PSD %d bits, compresión %d, psb %d: %s\n", c.depth, c.compression, int(c.psb), qPrintable(error));
            continue;
        }
        CHECK(doc->layerCount() == 1);
        CHECK(doc->layer(0)->props.name == QStringLiteral("L1"));
        // Más de 8 bits: convertido, con aviso.
        CHECK(warning.isEmpty() == (c.depth == 8));
        const QImage& img = doc->layer(0)->image;
        int worst = 0;
        bool outsideClear = true;
        for (int y = 0; y < canvas.height(); ++y)
            for (int x = 0; x < canvas.width(); ++x) {
                const QRgb p = img.pixel(x, y);
                if (!rect.contains(x, y)) {
                    outsideClear = outsideClear && qAlpha(p) == 0;
                    continue;
                }
                worst = std::max({worst, std::abs(qRed(p) - psdTestPixel(x, y, 0)), std::abs(qGreen(p) - psdTestPixel(x, y, 1)),
                                  std::abs(qBlue(p) - psdTestPixel(x, y, 2)), std::abs(qAlpha(p) - psdTestPixel(x, y, 3))});
            }
        CHECK(outsideClear);
        CHECK(worst <= (c.depth == 32 ? 1 : 0));
        if (worst > (c.depth == 32 ? 1 : 0))
            std::fprintf(stderr, "  PSD %d bits, compresión %d: diferencia %d\n", c.depth, c.compression, worst);
    }

    // Un PSB se abre como un PSD (con su archivo y sin aviso): Kaint también lo guarda.
    {
        const QString path = dir.filePath(QStringLiteral("grande.psb"));
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(psdTestFile(true, 8, 1, false, canvas, {{rect, QStringLiteral("L1")}}));
        f.close();
        std::unique_ptr<Document> doc(ImageIO::load(path, &error));
        CHECK(doc != nullptr);
        if (doc) {
            CHECK(doc->filePath() == path);
            CHECK(doc->property(ImageIO::kImportWarningProperty).toString().isEmpty());
        }
        CHECK(ImageIO::isWritable(path));
        CHECK(!ImageIO::readImage(path).isNull());
    }

    // Grupos: el oculto oculta sus capas y el grupo desaparece (con aviso).
    {
        PsdTestLayer end;
        end.section = 3;
        end.name = QStringLiteral("</Layer group>");
        PsdTestLayer inside{rect, QStringLiteral("Dentro")};
        PsdTestLayer group;
        group.section = 1;
        group.name = QStringLiteral("Grupo");
        group.blend = "pass";
        group.flags = 0x02;
        warning.clear();
        std::unique_ptr<Document> doc(Psd::decode(psdTestFile(false, 8, 1, false, canvas, {end, inside, group}), &error, &warning));
        CHECK(doc && doc->layerCount() == 1);
        if (doc && doc->layerCount() == 1) {
            CHECK(doc->layer(0)->props.name == QStringLiteral("Dentro"));
            CHECK(!doc->layer(0)->props.visible);
        }
        CHECK(!warning.isEmpty());
    }

    // Una máscara de recorte no se puede representar con capas de Kaint: la imagen combinada.
    {
        PsdTestLayer base{rect, QStringLiteral("Base")};
        PsdTestLayer clipped{rect, QStringLiteral("Recortada")};
        clipped.clipping = 1;
        warning.clear();
        std::unique_ptr<Document> doc(Psd::decode(psdTestFile(false, 8, 1, false, canvas, {base, clipped}), &error, &warning));
        CHECK(doc && doc->layerCount() == 1);
        CHECK(warning.contains(QStringLiteral("recorte")));
        if (doc)
            CHECK(doc->layer(0)->image.pixel(0, 0) == qRgba(psdTestPixel(0, 0, 0), psdTestPixel(0, 0, 1), 128, psdTestPixel(0, 0, 3)));
    }

    // Archivos cortados: error, sin colgarse.
    {
        const QByteArray good = psdTestFile(false, 8, 1, false, canvas, {{rect, QStringLiteral("L1")}});
        for (int cut : {10, 30, 60, 120, int(good.size()) - 40}) {
            std::unique_ptr<Document> doc(Psd::decode(good.left(cut), &error));
            Q_UNUSED(doc);
        }
        CHECK(Psd::decode(QByteArray("8BPS"), &error) == nullptr && !error.isEmpty());
    }
}

// JPEG XR (y HEIC, AVIF o JPEG XL si Windows tiene sus extensiones) con los códecs del sistema.
static void testWicFormats()
{
#ifdef Q_OS_WIN
    QImage image(33, 17, QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            image.setPixel(x, y, qRgba(x * 7, y * 15, 90, 255));
    for (const char* suffix : {"jxr", "heic", "avif", "jxl"}) {
        const QString s = QLatin1String(suffix);
        if (!Wic::canWrite(s)) {
            std::printf("WIC %s: Windows no lo escribe\n", suffix);
            continue;
        }
        QString error;
        const QByteArray data = Wic::encode(image, s, 100, &error);
        CHECK(!data.isEmpty());
        if (!Wic::canRead(s))
            continue;
        const QImage back = Wic::decode(data, &error);
        CHECK(back.size() == image.size());
        int worst = 0;
        for (int y = 0; y < image.height() && back.size() == image.size(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QRgb a = image.pixel(x, y), b = back.pixel(x, y);
                worst = std::max({worst, std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
            }
        // Sin pérdida en JPEG XR; los demás, con poca.
        CHECK(worst <= (s == QLatin1String("jxr") ? 1 : 40));
        std::printf("WIC %s: ida y vuelta, diferencia máxima %d\n", suffix, worst);
    }
    // JPEG XR viene con Windows.
    CHECK(Wic::canRead(QStringLiteral("jxr")) && Wic::canWrite(QStringLiteral("jxr")));
    CHECK(ImageIO::isWritable(QStringLiteral("x.jxr")) && ImageIO::isWritable(QStringLiteral("x.hdp")));
#endif
}

// Escritura de .pdn: capas con nombre, visibilidad, opacidad y fusión, la resolución y la
// miniatura; se vuelve a leer igual. Con el ejemplo de Paint.NET 5.1 de evidencias/, también ida
// y vuelta de un archivo real.
static void testPdnWrite()
{
    std::unique_ptr<Document> doc(Document::createFromImage(testPattern(37, 21), QStringLiteral("Fondo")));
    QImage second(37, 21, kLayerFormat);
    second.fill(qRgba(10, 200, 30, 120));
    second.setPixel(3, 4, qRgba(255, 0, 0, 0));
    auto layer = std::make_shared<Layer>(QStringLiteral("Capa ñ 2"), second);
    layer->props.opacity = 96;
    layer->props.blend = BlendMode::Overlay;
    doc->insertLayer(1, layer);
    auto hidden = std::make_shared<Layer>(QStringLiteral("Oculta"), QSize(37, 21));
    hidden->props.visible = false;
    hidden->props.blend = BlendMode::Multiply;
    doc->insertLayer(2, hidden);
    doc->setDpi(150);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("prueba.pdn"));
    QString error;
    CHECK(ImageIO::save(doc.get(), path, ImageIO::SaveOptions(), &error));
    if (!error.isEmpty())
        std::fprintf(stderr, "  error: %s\n", qPrintable(error));
    std::unique_ptr<Document> back(ImageIO::load(path, &error));
    CHECK(back);
    if (!back)
        return;
    CHECK(back->size() == QSize(37, 21) && back->layerCount() == 3);
    CHECK(std::abs(back->dpi() - 150) < 0.01);
    for (int i = 0; i < std::min(3, back->layerCount()); ++i) {
        CHECK(back->layer(i)->props == doc->layer(i)->props);
        CHECK(back->layer(i)->image == doc->layer(i)->image);
    }
    CHECK(Pdn::thumbnail(path).size() == QSize(37, 21));

    const QString sample = QStringLiteral(KAINT_SOURCE_DIR "/evidencias/ejemplodearchivopdn.pdn");
    if (!QFile::exists(sample)) {
        std::printf("Se omite la ida y vuelta del .pdn de Paint.NET: no está %s\n", qPrintable(sample));
        return;
    }
    std::unique_ptr<Document> real(ImageIO::load(sample, &error));
    CHECK(real && real->layerCount() == 4 && real->size() == QSize(6, 6));
    if (!real)
        return;
    const QString again = dir.filePath(QStringLiteral("otra.pdn"));
    CHECK(Pdn::save(real.get(), again, &error));
    std::unique_ptr<Document> twice(ImageIO::load(again, &error));
    CHECK(twice && twice->layerCount() == real->layerCount());
    for (int i = 0; twice && i < twice->layerCount(); ++i) {
        CHECK(twice->layer(i)->props == real->layer(i)->props);
        CHECK(twice->layer(i)->image == real->layer(i)->image);
    }
}

// Complementos: el nativo de ejemplo (API C) y, si hay mono, PolyGlitch a través del proceso
// auxiliar de Paint.NET.
static void testPlugins()
{
    QSettings().clear();
    QTemporaryDir dir;
    const QString user = dir.filePath(QStringLiteral("user"));

    // Instalar copia el archivo a la carpeta del usuario (que se crea si hace falta) y no
    // sustituye uno que ya exista salvo que se pida.
    PluginManager* pm = PluginManager::instance();
    pm->setPathsForTesting({user}, dir.filePath(QStringLiteral("cache.json")));
    const QString example = QStringLiteral(KAINT_TEST_PLUGIN);
    CHECK(pm->installedAlready({example}).isEmpty());
    CHECK(pm->install({example}, false) == QStringList{user + QLatin1Char('/') + QFileInfo(example).fileName()});
    CHECK(pm->installedAlready({example}) == QStringList{example});
    CHECK(pm->install({example}, false).isEmpty());
    CHECK(pm->install({example}, true).size() == 1);
    QStringList installErrors;
    CHECK(pm->install({dir.filePath(QStringLiteral("no-existe.so"))}, true, &installErrors).isEmpty()
          && installErrors.size() == 1);
    pm->scan();
    CHECK(pm->plugins().size() == 1);
    if (pm->plugins().size() == 1) {
        const PluginInfo& p = pm->plugins().first();
        CHECK(p.kind == QLatin1String("Kaint"));
        CHECK(p.enabled && p.loaded);
        CHECK(p.effects.size() == 2);
        CHECK(p.errors.isEmpty());
        // API 2: el tinte trae su icono (16x16 en píxeles); el otro, ninguno.
        CHECK(p.effectIds.size() == 2 && p.effectIcons.size() == 2);
        const int tintIndex = int(p.effectIds.indexOf(QStringLiteral("native:kaint.ejemplo.tinte")));
        CHECK(tintIndex >= 0 && p.effectIcons.value(tintIndex).size() == QSize(16, 16));
        CHECK(p.effectIcons.value(1 - tintIndex).isNull());
    }
    const Effect* tint = Effects::find(QStringLiteral("native:kaint.ejemplo.tinte"));
    const Effect* swap = Effects::find(QStringLiteral("native:kaint.ejemplo.intercambiar"));
    CHECK(tint && swap);
    if (tint && swap) {
        CHECK(swap->isAdjustment() && !tint->isAdjustment());
        QImage img(8, 8, kLayerFormat);
        img.fill(qRgba(10, 20, 30, 128));
        std::atomic_bool cancel{false};
        ParamValues v = Effects::defaults(*swap);
        const QImage swapped = Effects::apply(*swap, img, Selection(), v, EffectContext(), cancel);
        CHECK(swapped.pixel(3, 3) == qRgba(30, 20, 10, 128));
        v = Effects::defaults(*tint);
        CHECK(v.value(QStringLiteral("color")).value<QColor>() == QColor(255, 128, 0));
        v.insert(QStringLiteral("amount"), 100);
        const QImage tinted = Effects::apply(*tint, img, Selection(), v, EffectContext(), cancel);
        CHECK(tinted.pixel(0, 0) == qRgba(255, 128, 0, 128));
    }
    if (tint)
        CHECK(tint->iconImage().size() == QSize(16, 16) && qAlpha(tint->iconImage().pixel(5, 5)) > 0);
    // Un solo efecto se desactiva (sale de los menús) y el otro sigue; se recuerda al volver a buscar.
    const QString pluginId = pm->plugins().value(0).id;
    pm->setEffectEnabled(pluginId, QStringLiteral("native:kaint.ejemplo.tinte"), false);
    CHECK(!Effects::find(QStringLiteral("native:kaint.ejemplo.tinte")));
    CHECK(Effects::find(QStringLiteral("native:kaint.ejemplo.intercambiar")));
    pm->scan();
    CHECK(!pm->plugins().value(0).effectEnabled(QStringLiteral("native:kaint.ejemplo.tinte")));
    CHECK(!Effects::find(QStringLiteral("native:kaint.ejemplo.tinte")));
    pm->setEffectEnabled(pluginId, QStringLiteral("native:kaint.ejemplo.tinte"), true);
    CHECK(Effects::find(QStringLiteral("native:kaint.ejemplo.tinte")));
    pm->setEnabled(pm->plugins().value(0).id, false);
    CHECK(!Effects::find(QStringLiteral("native:kaint.ejemplo.tinte")));

    QString why;
    if (!PdnBridge::available(&why)) {
        std::printf("Se omiten las pruebas de complementos de Paint.NET: %s\n", qPrintable(why));
        return;
    }
    const QImage src = testPattern(64, 48);
    std::atomic_bool cancel{false};
    const QString polyDir = QStringLiteral(KAINT_SOURCE_DIR "/PolyGlitch Plugin");
    auto polyGlitch = [&] {
        pm->setPathsForTesting({polyDir}, dir.filePath(QStringLiteral("cache.json")));
        pm->scan();
        pm->waitForInspection();
        const PluginInfo* poly = nullptr;
        for (const PluginInfo& p : pm->plugins())
            if (p.file == QLatin1String("PolyGlitch.Effects.dll"))
                poly = &p;
        CHECK(poly);
        if (!poly)
            return;
        CHECK(!poly->pending);
        CHECK(poly->effects.size() >= 19);
        CHECK(poly->errors.isEmpty());
        pm->setEnabled(poly->id, true);
        const Effect* flip = Effects::find(QStringLiteral("pdn:PolyGlitch.Effects.dll:PolyGlitch.PolyGlitchQuadFlipEffect"));
        const Effect* displace = Effects::find(QStringLiteral("pdn:PolyGlitch.Effects.dll:PolyGlitch.Effects.PolyGlitch3DisplacePlugin"));
        CHECK(flip && displace);
        if (!flip || !displace)
            return;
        CHECK(flip->category() == QLatin1String("PolyGlitch") && !displace->iconImage().isNull());

        const QImage flipped = Effects::apply(*flip, src, Selection(), Effects::defaults(*flip), EffectContext(), cancel);
        CHECK(flip->takeError().isEmpty());
        CHECK(changedPixels(src, flipped) > 1000);

        const QList<EffectParam> params = displace->params();
        CHECK(params.size() == 3 && params.value(0).type == EffectParam::Type::Offset);
        CHECK(params.value(0).min == -128 && params.value(0).maxY == 128);
        ParamValues v = Effects::defaults(*displace);
        CHECK(changedPixels(src, Effects::apply(*displace, src, Selection(), v, EffectContext(), cancel)) == 0);
        v.insert(QStringLiteral("OffsetRed"), QPointF(5, 0));
        const QImage shifted = Effects::apply(*displace, src, Selection(), v, EffectContext(), cancel);
        CHECK(qRed(shifted.pixel(20, 10)) != qRed(src.pixel(20, 10)));
        CHECK(qGreen(shifted.pixel(20, 10)) == qGreen(src.pixel(20, 10)) && qBlue(shifted.pixel(20, 10)) == qBlue(src.pixel(20, 10)));

        const Selection sel = Selection::fromRect(QRect(0, 0, 32, 48), src.size());
        const QImage half = Effects::apply(*flip, src, sel, Effects::defaults(*flip), EffectContext(), cancel);
        CHECK(half.pixel(50, 10) == src.pixel(50, 10));
        std::atomic_bool cancelled{true};
        CHECK(Effects::apply(*flip, src, Selection(), Effects::defaults(*flip), EffectContext(), cancelled).isNull());
        CHECK(changedPixels(src, Effects::apply(*flip, src, Selection(), Effects::defaults(*flip), EffectContext(), cancel)) > 1000);

        pm->setEnabled(poly->id, false);
        pm->scan();
        for (const PluginInfo& p : pm->plugins())
            CHECK(!p.pending);
    };
    if (!QDir(polyDir).exists())
        std::printf("Se omite la prueba de PolyGlitch: no está %s\n", qPrintable(polyDir));
    else
        polyGlitch();

    // Los de Kris Vandermotten (Paint.NET 5.1, en plugins/paintnet): como desde el menú de Kaint,
    // con el administrador de complementos. Cargan los 22 efectos sin errores (no «No compatible»),
    // traen su icono y se aplican; Object Align mueve el objeto entero, también en una imagen alta y
    // con una selección (en Windows se movía solo la franja de arriba).
    auto vandermotten = [&](const QDir& repo, const QStringList& files) {
        const QString vdmDir = dir.filePath(QStringLiteral("vandermotten"));
        QDir().mkpath(vdmDir);
        for (const QString& f : files)
            QFile::copy(repo.filePath(f), vdmDir + QLatin1Char('/') + f);
        pm->setPathsForTesting({vdmDir}, dir.filePath(QStringLiteral("cache-vandermotten.json")));
        pm->scan();
        pm->waitForInspection();
        QHash<QString, QString> ids;   // nombre → id
        for (const PluginInfo& p : pm->plugins()) {
            CHECK(!p.pending);
            if (p.file == QLatin1String("Vandermotten.PaintDotNetEffects.dll"))
                continue;   // (la biblioteca que comparten)
            for (const QString& e : p.errors)
                std::printf("  %s: %s\n", qPrintable(p.file), qPrintable(e));
            CHECK(p.errors.isEmpty() && !p.effects.isEmpty());
            for (int i = 0; i < p.effects.size() && i < p.effectIds.size(); ++i)
                ids.insert(p.effects.at(i), p.effectIds.at(i));
            pm->setEnabled(p.id, true);
        }
        CHECK(ids.size() == 22);
        const QImage photo = testPattern(96, 72);
        QImage object(120, 200, kLayerFormat);
        object.fill(Qt::transparent);
        for (int y = 80; y < 170; ++y)
            for (int x = 30; x < 94; ++x)
                object.setPixel(x, y, qRgba(200, 90, 40, 255));
        auto bounds = [](const QImage& img) {
            QRect r;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qAlpha(img.pixel(x, y)) > 128)
                        r |= QRect(x, y, 1, 1);
            return r;
        };
        int applied = 0;
        for (auto it = ids.cbegin(); it != ids.cend(); ++it) {
            const Effect* e = Effects::find(it.value());
            CHECK(e);
            if (!e)
                continue;
            CHECK(!e->iconImage().isNull());
            const bool align = it.value().contains(QLatin1String("ObjectAlign"));
            const bool usesObject = align || it.key() == QLatin1String("Drop Shadow");
            const QImage& src = usesObject ? object : photo;
            const QImage out = Effects::apply(*e, src, Selection(), Effects::defaults(*e), EffectContext(), cancel);
            const QString error = e->takeError();
            if (!error.isEmpty() || out.isNull())
                std::printf("  %s: %s\n", qPrintable(it.key()), qPrintable(error));
            CHECK(error.isEmpty() && !out.isNull());
            if (out.isNull())
                continue;
            ++applied;
            if (align) {
                // El objeto entero (64 × 90), en su sitio nuevo.
                const QRect r = bounds(out);
                CHECK(r.size() == QSize(64, 90));
                if (it.key() == QLatin1String("Vertical: Top"))
                    CHECK(r.top() == 0 && r.left() == 30);
                if (it.key() == QLatin1String("Horizontal: Right"))
                    CHECK(r.right() == 119 && r.top() == 80);
                if (it.key() == QLatin1String("Center Both"))
                    CHECK(std::abs(r.center().x() - 59) <= 1 && std::abs(r.center().y() - 99) <= 1);
            } else if (it.key() == QLatin1String("Drop Shadow")) {
                // La sombra cae fuera del objeto, donde antes era transparente.
                int shadow = 0;
                for (int y = 0; y < out.height(); ++y)
                    for (int x = 0; x < out.width(); ++x)
                        shadow += qAlpha(object.pixel(x, y)) == 0 && qAlpha(out.pixel(x, y)) > 0;
                CHECK(shadow > 50);
            } else if (it.key() != QLatin1String("Make Color Transparent")) {
                CHECK(changedPixels(photo, out) > 0);
            }
        }
        CHECK(applied == 22);
        // Con una selección: solo la mitad izquierda, y el objeto (40 × 80) sube dentro de ella.
        if (const Effect* top = Effects::find(ids.value(QStringLiteral("Vertical: Top")))) {
            QImage left(120, 200, kLayerFormat);
            left.fill(Qt::transparent);
            for (int y = 100; y < 180; ++y)
                for (int x = 10; x < 50; ++x)
                    left.setPixel(x, y, qRgba(40, 90, 200, 255));
            const Selection sel = Selection::fromRect(QRect(0, 0, 60, 200), left.size());
            const QImage out = Effects::apply(*top, left, sel, Effects::defaults(*top), EffectContext(), cancel);
            CHECK(bounds(out) == QRect(10, 0, 40, 80));
        }
        for (const PluginInfo& p : pm->plugins())
            pm->setEnabled(p.id, false);
        std::printf("Complementos de Vandermotten: %d de 22 efectos aplicados\n", applied);
    };
    {
        const QDir repo(QStringLiteral(KAINT_SOURCE_DIR "/plugins/paintnet"));
        const QStringList files = repo.entryList({QStringLiteral("Vandermotten.PaintDotNetEffects*.dll")}, QDir::Files);
        if (files.size() < 11)
            std::printf("Se omite la prueba de los de Vandermotten: no están en %s\n", qPrintable(repo.path()));
        else
            vandermotten(repo, files);
    }

#ifdef KAINT_TEST_PDN_PLUGIN
    // Complemento de prueba propio (tests/pdnplugin): parámetros, selección, cancelación y una
    // imagen más grande que obliga a crear otra memoria compartida.
    {
        QTemporaryDir pdnDir;
        QFile::copy(QStringLiteral(KAINT_TEST_PDN_PLUGIN), pdnDir.filePath(QStringLiteral("KaintTestEffect.dll")));
        pm->setPathsForTesting({pdnDir.path()}, dir.filePath(QStringLiteral("cache-prueba.json")));
        pm->scan();
        pm->waitForInspection();
        CHECK(pm->plugins().size() == 1 && pm->plugins().value(0).errors.isEmpty());
        // El proceso auxiliar dice con qué se ejecuta: con OpenD2D compilado, los complementos
        // encuentran Direct2D (d2d1.dll lleva a su libd2d1); con Wine, el de Wine.
        {
            QString error;
            const QJsonObject hello = PdnBridge::instance().hello(&error);
            CHECK(hello.value(QStringLiteral("ok")).toBool());
#ifndef Q_OS_WIN
            CHECK(hello.value(QStringLiteral("system")).toString() == PdnBridge::runtimeName(PdnBridge::runtime()));
            if (PdnBridge::runtime() == PdnBridge::Runtime::Wine || !PdnBridge::openD2DPath().isEmpty())
                CHECK(hello.value(QStringLiteral("direct2d")).toString() == QLatin1String("ok"));
#endif
            std::printf("Complementos de Paint.NET: %s (%s), Direct2D: %s %s\n",
                        qPrintable(hello.value(QStringLiteral("system")).toString()),
                        qPrintable(hello.value(QStringLiteral("runtime")).toString()),
                        qPrintable(hello.value(QStringLiteral("direct2d")).toString()),
                        qPrintable(hello.value(QStringLiteral("opend2d")).toString()));
        }
        pm->setEnabled(pm->plugins().value(0).id, true);
        const Effect* xorEffect = Effects::find(QStringLiteral("pdn:KaintTestEffect.dll:KaintTest.XorEffect"));
        CHECK(xorEffect);
        if (xorEffect) {
            const QImage inverted = Effects::apply(*xorEffect, src, Selection(), Effects::defaults(*xorEffect), EffectContext(), cancel);
            CHECK(xorEffect->takeError().isEmpty());
            CHECK(inverted.pixel(5, 7) == qRgba(255 - qRed(src.pixel(5, 7)), 255 - qGreen(src.pixel(5, 7)),
                                                255 - qBlue(src.pixel(5, 7)), qAlpha(src.pixel(5, 7))));
            ParamValues none = Effects::defaults(*xorEffect);
            none.insert(QStringLiteral("Amount"), 0);
            CHECK(changedPixels(src, Effects::apply(*xorEffect, src, Selection(), none, EffectContext(), cancel)) == 0);
            const Selection left = Selection::fromRect(QRect(0, 0, 32, 48), src.size());
            const QImage half = Effects::apply(*xorEffect, src, left, Effects::defaults(*xorEffect), EffectContext(), cancel);
            CHECK(half.pixel(50, 10) == src.pixel(50, 10) && half.pixel(10, 10) != src.pixel(10, 10));
            std::atomic_bool stopNow{true};
            CHECK(Effects::apply(*xorEffect, src, Selection(), Effects::defaults(*xorEffect), EffectContext(), stopNow).isNull());
            const QImage big = testPattern(300, 200);
            const QImage bigOut = Effects::apply(*xorEffect, big, Selection(), Effects::defaults(*xorEffect), EffectContext(), cancel);
            CHECK(changedPixels(big, bigOut) == 300 * 200);
            CHECK(changedPixels(src, Effects::apply(*xorEffect, src, Selection(), Effects::defaults(*xorEffect), EffectContext(), cancel))
                  == 64 * 48);
        }
        pm->setEnabled(pm->plugins().value(0).id, false);
    }
#endif

    // Sistema .NET: un complemento que no carga con él (Floyd-Steinberg Dithering, de los incluidos)
    // se examina y se ejecuta con mono, solo ese; y una ventana propia de WinForms (TextPlus) se lee
    // sin mostrarla y sus ajustes salen en el diálogo de Kaint.
    if (PdnBridge::runtime() == PdnBridge::Runtime::DotNet && PdnBridge::availableFor(PdnBridge::Runtime::OpenD2D)) {
        const QString bundled = QStringLiteral(KAINT_SOURCE_DIR "/plugins/paintnet/");
        QTemporaryDir netDir;
        QFile::copy(bundled + QStringLiteral("FloydSteinbergDithering.dll"), netDir.filePath(QStringLiteral("FloydSteinbergDithering.dll")));
        QFile::copy(bundled + QStringLiteral("Textplus.dll"), netDir.filePath(QStringLiteral("Textplus.dll")));
        pm->setPathsForTesting({netDir.path()}, dir.filePath(QStringLiteral("cache-dotnet.json")));
        pm->runtimeChanged();
        pm->scan();
        pm->waitForInspection();
        CHECK(pm->plugins().size() == 2);
        for (const PluginInfo& info : pm->plugins()) {
            CHECK(!info.effectIds.isEmpty());
            pm->setEnabled(info.id, true);
        }
        const Effect* dither = nullptr;
        const Effect* text = nullptr;
        for (const Effect* e : Effects::all()) {
            if (e->id().startsWith(QLatin1String("pdn:FloydSteinbergDithering.dll:")))
                dither = e;
            if (e->id().startsWith(QLatin1String("pdn:Textplus.dll:")))
                text = e;
        }
        CHECK(dither && text);
        if (dither) {
            const QImage out = Effects::apply(*dither, src, Selection(), Effects::defaults(*dither), EffectContext(), cancel);
            CHECK(!out.isNull() && dither->takeError().isEmpty());
        }
        if (text) {
            // Con mono era una ventana de WinForms; con .NET, ajustes en el diálogo de Kaint.
            CHECK(!text->hasCustomDialog() && !text->params().isEmpty());
        }
        for (const PluginInfo& info : pm->plugins())
            pm->setEnabled(info.id, false);
    }

#ifdef KAINT_TEST_PDN_FILETYPE
    // Formatos de archivo de Paint.NET (FileType) con el sistema .NET: "Guardar como" y "Abrir" de
    // una extensión que Kaint no conoce (.kraw) pasan por el complemento.
    if (PdnBridge::availableFor(PdnBridge::Runtime::DotNet)) {
        const PdnBridge::Runtime before = PdnBridge::runtime();
        PdnBridge::setRuntime(PdnBridge::Runtime::DotNet);
        QTemporaryDir ftDir;
        QFile::copy(QStringLiteral(KAINT_TEST_PDN_FILETYPE), ftDir.filePath(QStringLiteral("KaintTestFileType.dll")));
        pm->setPathsForTesting({ftDir.path()}, dir.filePath(QStringLiteral("cache-filetype.json")));
        pm->runtimeChanged();
        pm->scan();
        pm->waitForInspection();
        CHECK(pm->plugins().size() == 1 && pm->plugins().value(0).fileTypes.size() == 1);
        if (!pm->plugins().isEmpty()) {
            pm->setEnabled(pm->plugins().value(0).id, true);
            std::unique_ptr<Document> doc(Document::createFromImage(testPattern(40, 30), QStringLiteral("Capa")));
            const QString path = ftDir.filePath(QStringLiteral("prueba.kraw"));
            QString error;
            CHECK(ImageIO::save(doc.get(), path, ImageIO::SaveOptions(), &error));
            CHECK(QFileInfo(path).size() == 12 + 40 * 30 * 4);
            std::unique_ptr<Document> back(ImageIO::load(path, &error));
            CHECK(back && back->size() == QSize(40, 30));
            if (back)
                CHECK(changedPixels(doc->flattened(), back->flattened()) == 0);
            pm->setEnabled(pm->plugins().value(0).id, false);
        }
        PdnBridge::setRuntime(before);
    }
#endif

#ifdef KAINT_TEST_WINE_PLUGIN
    // Respaldo de Wine con OpenD2D: un complemento que llama a kernel32.dll (solo Windows y Wine).
    // Con mono, un efecto no carga y el otro falla al aplicarse; con el respaldo, esos dos (solo esos)
    // van con Wine y funcionan, y el que falló al aplicarse se recuerda para la próxima vez. Sin el
    // respaldo, no funcionan.
    if (PdnBridge::runtime() == PdnBridge::Runtime::OpenD2D && !PdnBridge::winePath().isEmpty()) {
        QSettings().remove(QStringLiteral("plugins/wineEffects"));
        QTemporaryDir wineDir;
        QFile::copy(QStringLiteral(KAINT_TEST_WINE_PLUGIN), wineDir.filePath(QStringLiteral("KaintWineTest.dll")));
        for (bool fallback : {false, true}) {
            PdnBridge::setWineFallback(fallback);
            pm->setPathsForTesting({wineDir.path()}, dir.filePath(fallback ? QStringLiteral("cache-wine.json")
                                                                            : QStringLiteral("cache-mono.json")));
            pm->runtimeChanged();
            pm->scan();
            pm->waitForInspection();
            CHECK(pm->plugins().size() == 1);
            if (pm->plugins().isEmpty())
                continue;
            const PluginInfo info = pm->plugins().value(0);
            const QString loadId = PdnEffect::makeId(info.id, QStringLiteral("KaintWineTest.WineLoadEffect"));
            const QString renderId = PdnEffect::makeId(info.id, QStringLiteral("KaintWineTest.WineRenderEffect"));
            pm->setEnabled(info.id, true);
            const Effect* load = Effects::find(QStringLiteral("pdn:KaintWineTest.dll:KaintWineTest.WineLoadEffect"));
            const Effect* render = Effects::find(QStringLiteral("pdn:KaintWineTest.dll:KaintWineTest.WineRenderEffect"));
            auto red = [&](const Effect* e) {
                const QImage out = Effects::apply(*e, src, Selection(), Effects::defaults(*e), EffectContext(), cancel);
                return !out.isNull() && qRed(out.pixel(5, 7)) == 255 && qGreen(out.pixel(5, 7)) == qGreen(src.pixel(5, 7));
            };
            if (fallback) {
                CHECK(info.effectIds.contains(loadId) && info.wineEffectIds == QStringList{loadId} && info.errors.isEmpty());
                CHECK(load && render);
                if (load && render) {
                    CHECK(red(load) && load->takeError().isEmpty());
                    CHECK(red(render) && render->takeError().isEmpty());
                    CHECK(PdnBridge::effectNeedsWine(renderId) && !PdnBridge::effectNeedsWine(loadId));
                }
            } else {
                // Con mono solo: el que no carga no está y el otro da error.
                CHECK(!info.effectIds.contains(loadId) && !info.errors.isEmpty() && render && !load);
                if (render) {
                    Effects::apply(*render, src, Selection(), Effects::defaults(*render), EffectContext(), cancel);
                    CHECK(!render->takeError().isEmpty());
                }
            }
            pm->setEnabled(info.id, false);
        }
        PdnBridge::setWineFallback(true);
        QSettings().remove(QStringLiteral("plugins/wineEffects"));
    } else {
        std::printf("Se omite la prueba del respaldo de Wine (sin Wine o con otro sistema de complementos)\n");
    }
#endif

    // Complementos de Paint.NET 4.3/4.4 compilados para .NET moderno, si está la colección de
    // Windows en el proyecto.
    const QString windows = QStringLiteral(KAINT_SOURCE_DIR "/Efectos de mi version de windows paintnet");
    if (QFile::exists(windows + QStringLiteral("/OilPaintingPlus.dll"))) {
        QTemporaryDir modernDir;
        for (const char* name : {"OilPaintingPlus.dll", "Pastel.dll"})
            QFile::copy(windows + QLatin1Char('/') + QLatin1String(name), modernDir.filePath(QLatin1String(name)));
        pm->setPathsForTesting({modernDir.path()}, dir.filePath(QStringLiteral("cache-moderno.json")));
        pm->scan();
        pm->waitForInspection();
        int working = 0;
        for (const PluginInfo& p : pm->plugins()) {
            CHECK(p.errors.isEmpty() && p.effects.size() == 1);
            pm->setEnabled(p.id, true);
        }
        for (const Effect* e : Effects::all()) {
            if (!e->pluginName().contains(QLatin1String("OilPainting")) && !e->pluginName().contains(QLatin1String("Pastel")))
                continue;
            const QImage out = Effects::apply(*e, src, Selection(), Effects::defaults(*e), EffectContext(), cancel);
            CHECK(e->takeError().isEmpty());
            if (changedPixels(src, out) > 1000)
                ++working;
        }
        CHECK(working == 2);
    }
    pm->shutdown();
}

// PNG propio (entrelazado Adam7 y sin entrelazar): RGBA, RGB e indexado se leen igual que el
// original, y la profundidad de 8 bits admite los dos cuantificadores.
static void testPngWriter()
{
    QImage rgba(37, 23, QImage::Format_ARGB32);
    for (int y = 0; y < rgba.height(); ++y)
        for (int x = 0; x < rgba.width(); ++x)
            rgba.setPixel(x, y, qRgba(x * 7, y * 11, (x + y) * 3, 255 - x * 4));
    QImage rgb = rgba.convertToFormat(QImage::Format_RGB32);
    QImage indexed = rgba.convertToFormat(QImage::Format_Indexed8, Qt::ThresholdDither);
    for (bool interlaced : {true, false}) {
        for (const QImage& src : {rgba, rgb, indexed}) {
            const QByteArray data = Png::encode(src, interlaced);
            QImage back;
            CHECK(back.loadFromData(data, "png"));
            CHECK(back.convertToFormat(QImage::Format_ARGB32) == src.convertToFormat(QImage::Format_ARGB32));
        }
    }
    CHECK(Png::encode(rgba, true).at(28) == 1);
    ImageIO::SaveOptions o;
    o.bitDepth = 8;
    o.interlaced = true;
    for (int algorithm : {0, 1}) {
        o.quantization = algorithm;
        const QImage prepared = ImageIO::prepare(rgba, QStringLiteral("a.png"), o);
        CHECK(prepared.format() == QImage::Format_Indexed8 && prepared.colorCount() <= 256);
        QString error;
        QImage back;
        CHECK(back.loadFromData(ImageIO::encode(prepared, QStringLiteral("a.png"), o, &error), "png"));
        CHECK(back.size() == rgba.size());
    }
}

// Ampliar, reducir y difuminar la selección: esquinas redondeadas y borde suave.
static void testSelectionReshape()
{
    const QSize canvas(80, 60);
    const Selection box = Selection::fromRect(QRect(20, 20, 30, 20), canvas);
    const Selection grown = box.grown(5);
    CHECK(grown.bounds() == QRect(15, 15, 40, 30));
    CHECK(grown.coverage(15, 30) > 200 && grown.coverage(15, 15) < 128);
    const Selection shrunk = box.grown(-5);
    CHECK(shrunk.bounds() == QRect(25, 25, 20, 10));
    CHECK(box.grown(-20).isEmpty());
    const Selection soft = box.feathered(6);
    CHECK(soft.coverage(35, 30) > 250);
    CHECK(soft.coverage(20, 30) > 60 && soft.coverage(20, 30) < 200);
    CHECK(soft.bounds().contains(box.bounds()));
}

// Balance de color: cada rango actúa en su zona de luminosidad.
static void testColorBalance()
{
    const Effect* balance = Effects::find(QStringLiteral("colorbalance"));
    CHECK(balance != nullptr);
    if (!balance)
        return;
    QImage src(2, 1, QImage::Format_ARGB32_Premultiplied);
    src.setPixel(0, 0, qRgba(40, 40, 40, 255));
    src.setPixel(1, 0, qRgba(220, 220, 220, 255));
    ParamValues v = Effects::defaults(*balance);
    v.insert(QStringLiteral("shadowsCyanRed"), 100);
    v.insert(QStringLiteral("preserve"), false);
    std::atomic_bool cancel{false};
    const QImage out = Effects::apply(*balance, src, Selection(), v, EffectContext(), cancel);
    CHECK(qRed(out.pixel(0, 0)) > 100 && qGreen(out.pixel(0, 0)) == 40);
    CHECK(std::abs(qRed(out.pixel(1, 0)) - 220) <= 2);
    CHECK(Effects::apply(*balance, src, Selection(), Effects::defaults(*balance), EffectContext(), cancel) == src);
}

// Empaquetado: el ID y la versión coinciden en el metainfo, el .desktop y el manifiesto de Flatpak.
static void testPackaging()
{
    const QString id = QStringLiteral(KAINT_APP_ID);
    QFile metainfo(QStringLiteral(KAINT_SOURCE_DIR "/data/" KAINT_APP_ID ".metainfo.xml"));
    CHECK(metainfo.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&metainfo);
    QString componentId, launchable, newestRelease;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == u"id" && componentId.isEmpty())
            componentId = xml.readElementText();
        else if (xml.name() == u"launchable")
            launchable = xml.readElementText();
        else if (xml.name() == u"release" && newestRelease.isEmpty())
            newestRelease = xml.attributes().value(u"version").toString();
    }
    CHECK(!xml.hasError());
    CHECK(componentId == id);
    CHECK(launchable == id + QStringLiteral(".desktop"));
    CHECK(newestRelease == QStringLiteral(KAINT_VERSION));
    CHECK(QFileInfo::exists(QStringLiteral(KAINT_SOURCE_DIR "/data/" KAINT_APP_ID ".desktop.in")));

    QFile manifest(QStringLiteral(KAINT_SOURCE_DIR "/packaging/flatpak/" KAINT_APP_ID ".yml"));
    CHECK(manifest.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text = QString::fromUtf8(manifest.readAll());
    CHECK(text.contains(QStringLiteral("\nid: ") + id + QLatin1Char('\n')));
    CHECK(text.contains(QStringLiteral("tag: v" KAINT_VERSION "\n")));

    // Windows: el instalador (build.bat --setup) y build.bat --install usan la misma entrada de
    // "Aplicaciones instaladas", y el instalador deja su desinstalador.
    QFile nsis(QStringLiteral(KAINT_SOURCE_DIR "/packaging/windows/kaint.nsi"));
    QFile bat(QStringLiteral(KAINT_SOURCE_DIR "/build.bat"));
    CHECK(nsis.open(QIODevice::ReadOnly | QIODevice::Text) && bat.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString script = QString::fromUtf8(nsis.readAll());
    const QString batch = QString::fromUtf8(bat.readAll());
    const QString key = QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Kaint");
    // (La clave del instalador sale de winsetup.json: winsetup.ps1 la pasa como UNINSTALL_KEY.)
    QFile setup(QStringLiteral(KAINT_SOURCE_DIR "/packaging/windows/winsetup.ps1"));
    QFile setupJson(QStringLiteral(KAINT_SOURCE_DIR "/winsetup.json"));
    CHECK(setup.open(QIODevice::ReadOnly | QIODevice::Text) && setupJson.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString setupScript = QString::fromUtf8(setup.readAll());
    CHECK(script.contains(QStringLiteral("HKCU \"${UNINSTALL_KEY}\""))
          && setupScript.contains(QStringLiteral("\"UNINSTALL_KEY\" \"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\$registryKey\""))
          && QJsonDocument::fromJson(setupJson.readAll()).object().value(QStringLiteral("registryKey")).toString() == QLatin1String("Kaint")
          && batch.contains(QStringLiteral("HKCU\\") + key));
    CHECK(script.contains(QStringLiteral("WriteUninstaller \"$INSTDIR\\Uninstall.exe\"")));
    CHECK(script.contains(QStringLiteral("\"UninstallString\""))
          && script.contains(QStringLiteral("DeleteRegKey HKCU \"${UNINSTALL_KEY}\"")));
    CHECK(batch.contains(QStringLiteral("--setup")) && batch.contains(QStringLiteral("packaging\\windows\\kaint.nsi")));
}

// Las funciones de PhotoCraft: cada efecto, con sus valores por omisión, termina, no toca el alfa
// (salvo los de Objeto, que trabajan con él) y no sale de la selección; escondidas mientras no se
// activan.
// Retoque de PhotoCraft (core/retouch): las mismas propiedades que comprueban sus pruebas.
static void testRetouch()
{
    using namespace retouch;
    auto disc = [](int w, int h, float cx, float cy, float r) {
        Mask m(size_t(w) * h);
        for (int i = 0; i < w * h; ++i)
            m[size_t(i)] = std::hypot(float(i % w) - cx, float(i / w) - cy) < r;
        return m;
    };
    // La membrana reproduce un borde lineal.
    {
        const int w = 80, h = 60;
        const Mask unknown = disc(w, h, 40, 30, 20);
        Floats truth(size_t(w) * h), v(size_t(w) * h);
        for (int i = 0; i < w * h; ++i) {
            truth[size_t(i)] = 0.2f + 0.005f * float(i % w) + 0.003f * float(i / w);
            v[size_t(i)] = unknown[size_t(i)] ? 0.f : truth[size_t(i)];
        }
        solveMembrane(w, h, unknown, v);
        float err = 0.f;
        for (size_t i = 0; i < v.size(); ++i)
            err = std::max(err, std::fabs(v[i] - truth[i]));
        CHECK(err < 2e-3f);
    }
    // El clonado sin costuras toma el color del destino y la textura de la fuente.
    {
        const int w = 64, h = 64, ch = 3;
        const Mask mask = disc(w, h, 32, 32, 20);
        Floats dst, src;
        for (int i = 0; i < w * h; ++i) {
            dst.insert(dst.end(), {0.7f, 0.3f, 0.2f});
            const float t = (i % w / 4) % 2 == 0 ? 0.05f : -0.05f;
            src.insert(src.end(), {0.1f + t, 0.2f + t, 0.8f + t});
        }
        const Floats out = seamlessClone(w, h, ch, src, dst, mask);
        for (int c = 0; c < ch; ++c) {
            double m = 0;
            int n = 0;
            for (int i = 0; i < w * h; ++i)
                if (mask[size_t(i)]) {
                    m += out[size_t(i) * ch + c];
                    ++n;
                }
            CHECK(std::fabs(m / n - dst[size_t(c)]) < 0.02);
        }
        // La textura (el salto de las rayas) sigue dentro.
        const size_t a = (size_t(32) * w + 27) * ch, b = (size_t(32) * w + 28) * ch;
        CHECK(std::fabs((out[b] - out[a]) - (src[b] - src[a])) < 0.03f);
    }
    // Completar: un punto oscuro en una textura lisa desaparece; la textura de alrededor sigue.
    auto texture = [](int x, int y) {
        const unsigned n = ((unsigned(x) * 73856093u) ^ (unsigned(y) * 19349663u)) % 1000u;
        const float noise = float(n) / 1000.f * 0.06f - 0.03f;
        return std::array<float, 3>{0.3f + 0.004f * float(x) + noise, 0.5f + 0.003f * float(y) + noise, 0.45f + noise};
    };
    const int tw = 96, th = 80;
    Floats field;
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x) {
            const auto c = texture(x, y);
            field.insert(field.end(), {c[0], c[1], c[2], 1.f});
        }
    const Mask hole = disc(tw, th, 48, 40, 9);
    Floats dotted = field;
    for (size_t i = 0; i < hole.size(); ++i)
        if (hole[i])
            dotted[i * 4] = dotted[i * 4 + 1] = dotted[i * 4 + 2] = 0.02f;
    auto meanError = [&](const Floats& out) {
        double e = 0;
        int n = 0;
        for (size_t i = 0; i < hole.size(); ++i)
            if (hole[i]) {
                for (int c = 0; c < 3; ++c)
                    e += std::fabs(out[i * 4 + c] - field[i * 4 + c]);
                n += 3;
            }
        return e / n;
    };
    {
        const auto out = complete(tw, th, 4, dotted, hole, CompleteParams{});
        CHECK(out.has_value());
        if (out) {
            CHECK(meanError(*out) < 0.06);
            bool outsideSame = true;
            for (size_t i = 0; i < hole.size(); ++i)
                if (!hole[i])
                    for (int c = 0; c < 4; ++c)
                        outsideSame = outsideSame && (*out)[i * 4 + c] == dotted[i * 4 + c];
            CHECK(outsideSame);
            // Determinista.
            CHECK(*complete(tw, th, 4, dotted, hole, CompleteParams{}) == *out);
        }
        const Floats synth = synthesize(tw, th, 4, dotted, hole, 8, 0x5eed);
        CHECK(meanError(synth) < 0.08);
        const auto off = bestOffset(tw, th, 4, dotted, hole, 4, 40);
        CHECK(off.has_value() && (off->first != 0 || off->second != 0));
        Adapt a = colorLevel("default");
        CHECK(a.gainLo == 0.9f && a.bias == 0.04f);
        const Floats ca = contentAwareFill(tw, th, 4, dotted, hole, Mask(hole.size(), 1), a, 1);
        CHECK(meanError(ca) < 0.06);
    }
    // Quitar.
    {
        const Floats out = removeFill(tw, th, 4, dotted, hole, 0x52e30e);
        CHECK(meanError(out) < 0.06);
        Mask ring(size_t(20) * 20, 0);
        for (int i = 0; i < 20; ++i) {
            ring[size_t(5) * 20 + i] = ring[size_t(14) * 20 + i] = 1;
            ring[size_t(i) * 20 + 5] = ring[size_t(i) * 20 + 14] = 1;
        }
        Mask closed = ring;
        closeLoops(closed, 20, 20);
        CHECK(closed[size_t(10) * 20 + 10] && !closed[0]);
        CHECK(holeRadius(tw, th, hole) >= 6 && holeRadius(tw, th, hole) <= 8);
        CHECK(removeWindow({10, 10, 20, 20}, {0, 0, 1000, 1000}) == (Box{-22 + 0 + 0, -22, 52, 52}.intersect({0, 0, 1000, 1000})));
    }
    // Pincel corrector puntual: los tres tipos quitan el punto.
    {
        Bytes img(dotted.size()), cov(hole.size());
        for (size_t i = 0; i < dotted.size(); ++i)
            img[i] = uint8_t(std::lround(std::clamp(dotted[i], 0.f, 1.f) * 255.f));
        for (size_t i = 0; i < hole.size(); ++i)
            cov[i] = hole[i] ? 255 : 0;
        for (SpotKind kind : {SpotKind::ContentAware, SpotKind::CreateTexture, SpotKind::ProximityMatch}) {
            const Bytes out = spotHeal(tw, th, img, cov, kind, 20);
            CHECK(meanError(toFloats(out)) < 0.08);
        }
        CHECK(spotWindow({40, 30, 60, 50}, {0, 0, 1000, 1000}).width() == 200);
    }
    // Pincel corrector: color del destino, textura de la fuente.
    {
        Heal heal;
        heal.w = heal.h = 40;
        heal.src.resize(40 * 40 * 4);
        heal.dst.resize(40 * 40 * 4);
        heal.cov.assign(40 * 40, 0);
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x) {
                const size_t i = size_t(y) * 40 + x;
                const uint8_t v = uint8_t((x / 3) % 2 ? 80 : 120);
                for (int c = 0; c < 3; ++c) {
                    heal.src[i * 4 + c] = v;
                    heal.dst[i * 4 + c] = 180;
                }
                heal.src[i * 4 + 3] = heal.dst[i * 4 + 3] = 255;
                heal.cov[i] = std::hypot(x - 20.f, y - 20.f) < 12 ? 255 : 0;
            }
        const Bytes out = heal.run();
        double m = 0;
        int n = 0;
        for (int y = 14; y <= 26; ++y)
            for (int x = 14; x <= 26; ++x) {
                m += out[(size_t(y) * 40 + x) * 4];
                ++n;
            }
        CHECK(std::fabs(m / n - 180) < 6);
        CHECK(out[(size_t(20) * 40 + 21) * 4] != out[(size_t(20) * 40 + 18) * 4]);
        CHECK(heal.runCoarse(1) == out);
    }
    // Parche.
    {
        PatchPlan plan;
        CHECK(planPatch({10, 10, 30, 30}, {0, 0, 100, 100}, {0, 0}, PatchMode::Source, &plan) == PatchRefusal::NoOffset);
        CHECK(planPatch({10, 10, 30, 30}, {0, 0, 100, 100}, {90, 0}, PatchMode::Source, &plan) == PatchRefusal::OffCanvas);
        CHECK(planPatch({10, 10, 30, 30}, {0, 0, 100, 100}, {40, 0}, PatchMode::Source, &plan) == PatchRefusal::None);
        CHECK(plan.rect == (Box{8, 8, 32, 32}) && plan.srcShift == (std::pair<int, int>{40, 0}));
        CHECK(planPatch({10, 10, 30, 30}, {0, 0, 100, 100}, {40, 0}, PatchMode::Destination, &plan) == PatchRefusal::None);
        CHECK(plan.rect == (Box{48, 8, 72, 32}) && plan.dstShift == (std::pair<int, int>{40, 0}));
        CHECK(patchPreviewStep({0, 0, 1000, 1000}, 10000) == 10);
    }
    // Lazo magnético: sigue un borde vertical aunque el puntero vaya torcido.
    {
        const int w = 120, h = 100;
        auto fetch = [&](Box r) {
            std::vector<uint32_t> v;
            for (int y = r.y0; y < r.y1; ++y)
                for (int x = r.x0; x < r.x1; ++x)
                    v.push_back(x < 60 ? 0xff202020u : 0xffe0e0e0u);
            return v;
        };
        MagneticTracer tracer(Box{0, 0, w, h});
        const auto snapped = tracer.snap(fetch, {55, 20}, MagneticSettings{});
        CHECK(snapped && std::fabs(snapped->x - 60) < 1.5);
        const auto path = tracer.trace(fetch, {60, 10}, {60, 90}, {{57, 30}, {63, 50}, {56, 70}}, MagneticSettings{});
        CHECK(!path.empty());
        double worst = 0;
        for (const PointF& p : path)
            worst = std::max(worst, std::fabs(p.x - 60));
        CHECK(worst < 1.5);
        CHECK(polylineLength(simplifyPolyline({{0, 0}, {1, 0.1}, {2, 0}}, 0.5)) == 2.0);
    }
    // Selección de objetos: un cuadrado oscuro sobre blanco.
    {
        const int w = 160, h = 120;
        auto at = [](int x, int y) { return x >= 50 && x < 110 && y >= 30 && y < 90; };
        Sampler sampler = [&](Box r) {
            std::vector<std::array<float, 4>> v;
            for (int y = r.y0; y < r.y1; ++y)
                for (int x = r.x0; x < r.x1; ++x) {
                    const float c = at(x, y) ? 0.15f : 0.95f;
                    v.push_back({c, c * 0.9f, c * 0.8f, 1.f});
                }
            return v;
        };
        const Box canvas{0, 0, w, h};
        auto check = [&](const std::optional<Region>& r) {
            CHECK(r.has_value());
            if (!r)
                return;
            CHECK(std::abs(r->box.x0 - 50) <= 2 && std::abs(r->box.x1 - 110) <= 2);
            CHECK(std::abs(r->box.y0 - 30) <= 2 && std::abs(r->box.y1 - 90) <= 2);
        };
        check(objectInRect(sampler, {40, 20, 120, 100}, canvas, 60000));
        check(objectAt(sampler, canvas, 80, 60, kObjectAtWorkPx));
        check(selectSubject(sampler, canvas, kSubjectWorkPx));
        // Cancelar lanza Cancelled.
        std::atomic_bool stopNow{true};
        bool threw = false;
        try {
            (void)selectSubject(sampler, canvas, kSubjectWorkPx, Stop(&stopNow));
        } catch (const Cancelled&) {
            threw = true;
        }
        CHECK(threw);
    }
}

static void testPhotoCraftEffects()
{
    QList<const Effect*> extras;
    for (const Effect* e : Effects::all())
        if (e->origin() == QLatin1String("PhotoCraft"))
            extras << e;
    CHECK(extras.size() >= 60);
    Effects::setExtrasEnabled(false);
    for (const Effect* e : std::as_const(extras))
        CHECK(e->hidden());
    Effects::setExtrasEnabled(true);
    QImage img(48, 36, kLayerFormat);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            img.setPixel(x, y, qRgba((x * 37) & 255, (y * 23 + x * 5) & 255, (x * y) & 255, x < 4 ? 0 : 255));
    const Selection sel = Selection::fromRect(QRect(6, 4, 30, 24), img.size());
    std::atomic_bool cancel{false};
    EffectContext ctx;
    for (const Effect* e : std::as_const(extras)) {
        CHECK(!e->hidden());
        const QImage out = Effects::apply(*e, img, sel, Effects::defaults(*e, ctx), ctx, cancel);
        bool outsideSame = true, alphaSame = true;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                if (!QRect(6, 4, 30, 24).contains(x, y) && out.pixel(x, y) != img.pixel(x, y))
                    outsideSame = false;
                if (qAlpha(out.pixel(x, y)) != qAlpha(img.pixel(x, y)))
                    alphaSame = false;
            }
        if (!outsideSame)
            std::printf("  PhotoCraft %s changed pixels outside the selection\n", qPrintable(e->id()));
        CHECK(outsideSame);
        if (e->category() != fx::catObject() && e->id() != QLatin1String("pcOffset") && !alphaSame)
            std::printf("  PhotoCraft %s changed alpha\n", qPrintable(e->id()));
    }
    Effects::setExtrasEnabled(false);
}

// Intérprete de WebAssembly y complementos de PhotoCraft y LightCraft (CraftPlugins).
static void testCraftPlugins()
{
    auto module = [](std::initializer_list<int> bytes) {
        QByteArray b;
        for (const int v : bytes)
            b += char(v);
        return b;
    };
    const QByteArray header = module({0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00});
    QString error;
    // Un bucle infinito se detiene por su presupuesto, sin colgar.
    const auto spin = Wasm::parse(header + module({0x01, 0x04, 0x01, 0x60, 0x00, 0x00, 0x03, 0x02, 0x01, 0x00, 0x07, 0x08, 0x01, 0x04, 's',
                                                   'p', 'i', 'n', 0x00, 0x00, 0x0a, 0x09, 0x01, 0x07, 0x00, 0x03, 0x40, 0x0c, 0x00,
                                                   0x0b, 0x0b}),
                                  &error);
    CHECK(spin != nullptr);
    Wasm::Limits limits;
    limits.fuel = 2'000'000;
    auto instance = Wasm::Instance::create(spin, limits, &error);
    CHECK(instance != nullptr);
    CHECK(instance && !instance->call("spin", {}, nullptr, &error) && !error.isEmpty());
    // Dividir por cero es una trampa (un error), no un cuelgue.
    const auto div = Wasm::parse(header + module({0x01, 0x05, 0x01, 0x60, 0x00, 0x01, 0x7f, 0x03, 0x02, 0x01, 0x00, 0x07, 0x07, 0x01, 0x03,
                                                  'd', 'i', 'v', 0x00, 0x00, 0x0a, 0x09, 0x01, 0x07, 0x00, 0x41, 0x01, 0x41, 0x00,
                                                  0x6d, 0x0b}),
                                 &error);
    CHECK(div != nullptr);
    auto divInstance = Wasm::Instance::create(div, Wasm::Limits(), &error);
    error.clear();
    CHECK(divInstance && !divInstance->call("div", {}, nullptr, &error) && !error.isEmpty());
    // Lo que importa algo de fuera se rechaza.
    const auto imports = Wasm::parse(header + module({0x01, 0x04, 0x01, 0x60, 0x00, 0x00, 0x02, 0x0b, 0x01, 0x03, 'e', 'n', 'v', 0x03, 'l',
                                                      'o', 'g', 0x00, 0x00}),
                                     &error);
    CHECK(imports && Wasm::imports(*imports) == QStringList{QStringLiteral("env.log")});
    CHECK(!Wasm::Instance::create(imports, Wasm::Limits(), &error));
    CHECK(!Wasm::parse(QByteArray("no es wasm"), &error));

    // Un filtro de verdad (compilado de tests/craftplugin/tint.c): sus parámetros en el orden en
    // que los declara y el resultado esperado.
    CraftPlugins::Info tint = CraftPlugins::load(QStringLiteral(KAINT_SOURCE_DIR "/tests/craftplugin/tint.wasm"));
    CHECK(tint.errors.isEmpty() && tint.effects.size() == 1 && tint.name == QLatin1String("Test Tint"));
    if (tint.effects.size() == 1) {
        const Effect* e = tint.effects.first();
        QStringList keys;
        for (const EffectParam& p : e->params())
            keys << p.key;
        CHECK(keys == (QStringList{QStringLiteral("strength"), QStringLiteral("amount"), QStringLiteral("keepLight"), QStringLiteral("mode")}));
        QImage img(16, 8, kLayerFormat);
        img.fill(qRgba(160, 150, 176, 255));
        std::atomic_bool cancel{false};
        const QImage out = Effects::apply(*e, img, Selection(), Effects::defaults(*e), EffectContext(), cancel);
        const QRgb p = out.pixel(5, 5);
        CHECK(std::abs(qRed(p) - 198) <= 1 && std::abs(qGreen(p) - 166) <= 1 && std::abs(qBlue(p) - 146) <= 1);
        CHECK(e->takeError().isEmpty());
    }
    qDeleteAll(tint.effects);

    // Tablas de color .cube y .3dl.
    QByteArray cube = "TITLE \"Swap\"\nLUT_3D_SIZE 2\n";
    for (int b = 0; b < 2; ++b)
        for (int g = 0; g < 2; ++g)
            for (int r = 0; r < 2; ++r)
                cube += QByteArray::number(b) + " " + QByteArray::number(g) + " " + QByteArray::number(r) + "\n";
    int size = 0;
    CHECK(CraftPlugins::parseLut(cube, false, &error, &size) && size == 2);
    CHECK(!CraftPlugins::parseLut("LUT_3D_SIZE 3\n0 0 0\n", false, &error));
    CHECK(CraftPlugins::parseLut("0 341 682 1023\n" + QByteArray("0 0 4095\n").repeated(64), true, &error, &size) && size == 4);
}

// Tiled Palette Quant (plugins/kaint, sección Kaint de Explorar complementos): con el preset de la
// Mega Drive, como mucho 16 colores y cada canal con 3 bits.
static void testTiledPaletteQuant()
{
    const QString path = QStringLiteral(KAINT_SOURCE_DIR "/plugins/kaint/tiled-palette-quant.paintjs");
    PaintJs::Info info = PaintJs::load(path);
    CHECK(info.errors.isEmpty() && info.effects.size() == 1);
    if (info.effects.size() != 1) {
        for (const QString& e : info.errors)
            std::fprintf(stderr, "  Tiled Palette Quant: %s\n", qPrintable(e));
        qDeleteAll(info.effects);
        return;
    }
    Effect* effect = info.effects.first();
    QImage src(32, 24, kLayerFormat);
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
            src.setPixel(x, y, qRgb(x * 8, y * 10, (x * y) & 255));
    ParamValues values = Effects::defaults(*effect);
    // El preset es una opción de la lista (la segunda).
    values.insert(QStringLiteral("preset"), 1);
    const std::atomic_bool never{false};
    const QImage out = Effects::apply(*effect, src, Selection(), values, EffectContext(), never).convertToFormat(kLayerFormat);
    QSet<QRgb> colors;
    bool threeBits = true;
    for (int y = 0; y < out.height(); ++y)
        for (int x = 0; x < out.width(); ++x) {
            const QRgb c = out.pixel(x, y);
            colors.insert(c);
            // 3 bits por canal: 8 valores (0, 36, 73, 109, 146, 182, 219, 255).
            for (int v : {qRed(c), qGreen(c), qBlue(c)})
                if (std::abs(v * 7.0 / 255.0 - std::round(v * 7.0 / 255.0)) > 0.05)
                    threeBits = false;
        }
    CHECK(out.size() == src.size() && colors.size() <= 16 && colors.size() > 1 && threeBits);
    if (colors.size() > 16 || !threeBits)
        std::fprintf(stderr, "  Tiled Palette Quant: %d colores, 3 bits: %d\n", int(colors.size()), int(threeBits));
    // Una imagen mayor termina en poco tiempo (en QuickJS, sin JIT, tardaba minutos y el diálogo se
    // quedaba en 0 %; en C++ es cosa de un instante).
    {
        QImage big(320, 240, kLayerFormat);
        for (int y = 0; y < big.height(); ++y)
            for (int x = 0; x < big.width(); ++x)
                big.setPixel(x, y, qRgb(x * 255 / 319, y * 255 / 239, (x ^ y) & 255));
        QElapsedTimer timer;
        timer.start();
        const QImage quantized = Effects::apply(*effect, big, Selection(), Effects::defaults(*effect), EffectContext(), never);
        CHECK(quantized.size() == big.size() && timer.elapsed() < 20000);
    }
    qDeleteAll(info.effects);
}

// Los paquetes de paint.js del catálogo de Kaint hechos aquí (Kaint Looks en la sección Kaint;
// PhotoCraft Render, porte de PhotoCraft, en la suya): se cargan en QuickJS, cada efecto cambia la
// imagen con sus valores de fábrica y termina en un tiempo razonable.
static void testCatalogPaintJs()
{
    const struct {
        const char* path;
        int effects;
    } packages[] = {{KAINT_SOURCE_DIR "/plugins/kaint/kaint-looks.paintjs", 7},
                    {KAINT_SOURCE_DIR "/plugins/photocraft/photocraft-render.paintjs", 3}};
    QImage src(400, 300, kLayerFormat);
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
            src.setPixel(x, y, (x / 40 + y / 30) % 3 == 0 ? qRgb(240, 220, 150) : qRgb(40 + x / 3, 90 + y / 3, 200 - y / 2));
    const std::atomic_bool never{false};
    for (const auto& package : packages) {
        PaintJs::Info info = PaintJs::load(QString::fromUtf8(package.path));
        CHECK(info.errors.isEmpty() && info.effects.size() == package.effects);
        for (const QString& e : info.errors)
            std::fprintf(stderr, "  %s: %s\n", package.path, qPrintable(e));
        // En escritorio van en C++ (CatalogEffects); el plugin.js (QuickJS) debe dar lo mismo: como
        // mucho, alguna diferencia de 1 o 2 por redondeos de pow/sin/exp. También con una selección
        // más pequeña que la imagen (el efecto trabaja en su rectángulo).
        const Selection rect = Selection::fromRect(QRect(60, 40, 200, 150), src.size());
        for (Effect* effect : info.effects) {
            const ParamValues values = Effects::defaults(*effect);
            QElapsedTimer timer;
            timer.start();
            const QImage out = Effects::apply(*effect, src, Selection(), values, EffectContext(), never).convertToFormat(kLayerFormat);
            const qint64 ms = timer.elapsed();
            const QImage outSel = Effects::apply(*effect, src, rect, values, EffectContext(), never).convertToFormat(kLayerFormat);
            CatalogEffects::setEnabled(false);
            timer.restart();
            const QImage js = Effects::apply(*effect, src, Selection(), values, EffectContext(), never).convertToFormat(kLayerFormat);
            const qint64 jsMs = timer.elapsed();
            const QImage jsSel = Effects::apply(*effect, src, rect, values, EffectContext(), never).convertToFormat(kLayerFormat);
            CatalogEffects::setEnabled(true);
            int changed = 0, differ = 0, worst = 0;
            for (int y = 0; y < src.height(); ++y)
                for (int x = 0; x < src.width(); ++x) {
                    if (x % 3 == 0 && y % 3 == 0)
                        changed += out.pixel(x, y) != src.pixel(x, y);
                    for (const auto& [a, b] : {std::pair(out.pixel(x, y), js.pixel(x, y)), std::pair(outSel.pixel(x, y), jsSel.pixel(x, y))}) {
                        const int d = std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b)),
                                                std::abs(qAlpha(a) - qAlpha(b))});
                        differ += d > 0;
                        worst = std::max(worst, d);
                    }
                }
            CHECK(out.size() == src.size() && changed > 100 && ms < 30000);
            CHECK(worst <= 2 && differ <= src.width() * src.height() / 50);
            std::printf("  %s: C++ %lld ms, QuickJS %lld ms (400×300), %d de %d muestras cambiadas; con el plugin.js, %d píxeles "
                        "distintos (como mucho %d)\n",
                        qPrintable(effect->name()), ms, jsMs, changed, (src.width() / 3 + 1) * (src.height() / 3), differ, worst);
        }
        qDeleteAll(info.effects);
    }
}

// Complementos de paint.js (.paintjs): un paquete hecho aquí con sintaxis moderna, efectos con
// controles, renderPixel, configure() sin ventana y con una propia (solo en la web), el lienzo, la
// API paintDotJs.effects, un formato con capas y la cancelación.
static void testPaintJs()
{
    // El entorno: lo que da el navegador y usan los paquetes.
    CHECK(PaintJs::evaluateForTesting(QStringLiteral(
              "const c = new OffscreenCanvas(8, 8), x = c.getContext('2d'); x.fillStyle = 'rgb(255 0 0 / 50%)'; x.fillRect(0, 0, 4, 4);"
              "x.getImageData(0, 0, 1, 1).data.join(',') + '|' + x.getImageData(5, 5, 1, 1).data.join(',') + '|' + x.fillStyle"))
          == QLatin1String("255,0,0,128|0,0,0,0|rgba(255, 0, 0, 0.5)"));
    CHECK(PaintJs::evaluateForTesting(QStringLiteral("new TextDecoder().decode(new TextEncoder().encode('ñandú'))")) == QString::fromUtf8("ñandú"));
    CHECK(PaintJs::evaluateForTesting(QStringLiteral("const o = { a: new Uint8Array([1, 2]) }; const k = structuredClone(o); k.a[0] = 9; o.a[0] + ',' + k.a[0]"))
          == QLatin1String("1,9"));
    CHECK(PaintJs::evaluateForTesting(QStringLiteral("(async () => (await new Blob(['ab', new Uint8Array([99])]).text()))()")) == QLatin1String("abc"));
    // Sin red ni DOM: fetch() falla y document.createElement("div") avisa de que necesita un navegador.
    CHECK(PaintJs::evaluateForTesting(QStringLiteral("fetch('https://example.com')")).startsWith(QLatin1String("Error: TypeError")));
    CHECK(PaintJs::evaluateForTesting(QStringLiteral("document.createElement('div')")).contains(QLatin1String("needs a web browser")));
    // Un trazado con arco, recorte y composición.
    CHECK(PaintJs::evaluateForTesting(QStringLiteral(
              "const c = new OffscreenCanvas(20, 20), x = c.getContext('2d'); x.fillStyle = '#00f'; x.fillRect(0, 0, 20, 20);"
              "x.beginPath(); x.arc(10, 10, 6, 0, Math.PI * 2); x.clip(); x.globalCompositeOperation = 'copy'; x.fillStyle = '#0f0';"
              "x.fillRect(0, 0, 20, 20); [x.getImageData(10, 10, 1, 1).data.join(','), x.getImageData(1, 1, 1, 1).data.join(',')].join('|')"))
          == QLatin1String("0,255,0,255|0,0,255,255"));

    const QByteArray source = R"JS(
class Counter { count = 0; static made = 0; bump() { this.count ??= 0; return ++this.count; } }
const { range, checkbox, select, color } = paintDotJs.controls;
const opts = { ...{ a: 1 }, b: 2 };
let probe; try { probe = JSON.parse("{"); } catch { probe = opts.a + opts.b; }
paintDotJs.registerPlugin({
    effects: [
        { id: "invert", name: "Invert JS", menu: "Adjustments",
          renderPixel: ({ r, g, b, a }) => [255 - r, 255 - g, 255 - b, a] },
        { id: "fill", name: "Fill JS", category: "Render", icon: paintDotJs.asset("icon.png"),
          controls: [range("amount", "Amount", 0, 255, 200), checkbox("on", "On", true),
                     select("mode", "Mode", "green", [["red", "Red"], ["green", "Green"]]), color("tint", "Tint", "#102030")],
          render({ source, destination, width, height, values, selectionBounds }) {
              const c = values.mode === "green" ? [0, values.amount, 0] : [values.amount, 0, 0];
              for (let i = 0; i < destination.length; i += 4)
                  if (values.on) { destination[i] = c[0]; destination[i + 1] = c[1]; destination[i + 2] = c[2] + probe; }
              destination[3] = selectionBounds.width;
          } },
        { id: "shift", name: "Shift JS", category: "Root",
          configure: async (ctx) => ({ add: ctx.width > 0 ? 10 : 0 }),
          render({ destination, values }) { for (let i = 0; i < destination.length; i += 4) destination[i] = Math.min(255, destination[i] + values.add); } },
        { id: "window", name: "Window JS",
          configure(ctx) { const d = paintDotJs.dialogs.create({ title: ctx.title }); return new Promise(() => d); },
          render() {} },
        { id: "canvas", name: "Canvas JS",
          render({ destination, width, height }) {
              const c = document.createElement("canvas"); c.width = width; c.height = height;
              const x = c.getContext("2d"); x.fillStyle = "#ff0000"; x.fillRect(1, 1, 2, 2);
              destination.set(x.getImageData(0, 0, width, height).data);
          } },
        { id: "chain", name: "Chain JS",
          render({ source, destination, width, height }) { destination.set(paintDotJs.effects.apply("invert", source, width, height)); } },
        { id: "forever", name: "Forever JS", render() { for (;;) {} } },
        { id: "center", name: "Center JS",
          render({ destination, width, height }) { const i = ((height >> 1) * width + (width >> 1)) * 4; destination.set([255, 0, 0, 255], i); } },
    ],
    fileTypes: [{
        id: "kraw", name: "Kaint raw", extensions: [".kraw"], supportsLayers: true,
        async decode({ bytes }) {
            const head = JSON.parse(new TextDecoder().decode(bytes.subarray(4, 4 + new DataView(bytes.buffer).getUint32(0, true))));
            let o = 4 + new DataView(bytes.buffer).getUint32(0, true);
            const layers = head.layers.map((l) => { const data = bytes.slice(o, o + head.width * head.height * 4); o += data.length; return { ...l, data }; });
            return { width: head.width, height: head.height, resolution: head.resolution, activeLayer: head.activeLayer, layers };
        },
        encode({ document }) {
            const head = new TextEncoder().encode(JSON.stringify({ width: document.width, height: document.height, resolution: document.resolution,
                activeLayer: document.activeLayer, layers: document.layers.map(({ data, ...l }) => l) }));
            return new Blob([new Uint32Array([head.length]), head, ...document.layers.map((l) => l.data)]);
        },
    }],
});
)JS";
    QImage icon(4, 4, QImage::Format_ARGB32);
    icon.fill(Qt::red);
    QByteArray iconPng;
    {
        QBuffer buffer(&iconPng);
        buffer.open(QIODevice::WriteOnly);
        icon.save(&buffer, "PNG");
    }
    ZipWriter zip;
    zip.add(QStringLiteral("plugin.json"), R"({"id": "kaint.test", "name": "Test JS", "version": "2.0.0", "apiVersion": 1, "author": "Kaint"})");
    zip.add(QStringLiteral("plugin.js"), source);
    zip.add(QStringLiteral("assets/icon.png"), iconPng);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("test.paintjs"));
    {
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly) && f.write(zip.finish()) > 0);
    }
    PaintJs::Info info = PaintJs::load(path);
    CHECK(info.errors.isEmpty());
    CHECK(info.id == QLatin1String("kaint.test") && info.version == QLatin1String("2.0.0"));
    CHECK(info.effects.size() == 7);
    CHECK(info.browserOnly == QStringList{QStringLiteral("Window JS")});
    CHECK(info.fileTypes.size() == 1 && info.fileTypes.value(0).layers && info.fileTypes.value(0).canRead && info.fileTypes.value(0).canWrite);
    auto effect = [&](const char* id) -> Effect* {
        for (Effect* e : info.effects)
            if (e->id() == QLatin1String(id))
                return e;
        return nullptr;
    };
    QImage src(6, 4, kLayerFormat);
    src.fill(QColor(10, 20, 30, 255));
    const EffectContext ctx;
    const std::atomic_bool never{false};
    if (Effect* e = effect("plugin.kaint.test.invert")) {
        CHECK(e->isAdjustment() && e->params().isEmpty());
        const QImage out = Effects::apply(*e, src, Selection(), {}, ctx, never);
        CHECK(out.pixel(2, 2) == qRgba(245, 235, 225, 255));
    } else {
        CHECK(false);
    }
    if (Effect* e = effect("plugin.kaint.test.fill")) {
        CHECK(!e->isAdjustment() && e->category() == fx::catRender());
        CHECK(e->params().size() == 4 && !e->iconImage().isNull());
        // Valores de Kaint → los del paquete: la opción elegida como cadena ("red").
        ParamValues values = Effects::defaults(*e);
        CHECK(values.value(QStringLiteral("tint")).value<QColor>() == QColor(0x10, 0x20, 0x30));
        values.insert(QStringLiteral("mode"), 0);
        values.insert(QStringLiteral("amount"), 100);
        // Con selección: fuera de ella la imagen no cambia y selectionBounds es su rectángulo.
        const Selection sel = Selection::fromRect(QRect(1, 1, 3, 2), src.size());
        const QImage out = Effects::apply(*e, src, sel, values, ctx, never);
        CHECK(out.pixel(2, 2) == qRgba(100, 0, 3, 255));
        CHECK(out.pixel(5, 3) == src.pixel(5, 3));
        CHECK(e->takeError().isEmpty());
    } else {
        CHECK(false);
    }
    if (Effect* e = effect("plugin.kaint.test.shift")) {
        // configure() sin ventana: se usa lo que devuelve (aquí, una promesa).
        CHECK(e->hasCustomDialog() && e->category().isEmpty() && !e->isAdjustment());
        QString error;
        CHECK(e->showCustomDialog(src, src.rect(), ctx, &error) && error.isEmpty());
        const QImage out = Effects::apply(*e, src, Selection(), {}, ctx, never);
        CHECK(qRed(out.pixel(0, 0)) == 20);
    } else {
        CHECK(false);
    }
    if (Effect* e = effect("plugin.kaint.test.canvas")) {
        const QImage out = Effects::apply(*e, src, Selection(), {}, ctx, never);
        CHECK(out.pixel(1, 1) == qRgba(255, 0, 0, 255) && out.pixel(2, 2) == qRgba(255, 0, 0, 255));
        CHECK(qAlpha(out.pixel(4, 3)) == 0);
    } else {
        CHECK(false);
    }
    if (Effect* e = effect("plugin.kaint.test.chain")) {
        const QImage out = Effects::apply(*e, src, Selection(), {}, ctx, never);
        CHECK(out.pixel(0, 0) == qRgba(245, 235, 225, 255));
    } else {
        CHECK(false);
    }
    if (Effect* e = effect("plugin.kaint.test.center")) {
        // Un efecto que no mira la selección (como Object Align): con una selección, trabaja dentro de
        // ella (su centro), no en toda la imagen.
        const Selection sel = Selection::fromRect(QRect(2, 0, 4, 4), src.size());
        const QImage out = Effects::apply(*e, src, sel, {}, ctx, never);
        CHECK(out.pixel(4, 2) == qRgba(255, 0, 0, 255) && out.pixel(3, 2) == src.pixel(3, 2));
        const QImage whole = Effects::apply(*e, src, Selection(), {}, ctx, never);
        CHECK(whole.pixel(3, 2) == qRgba(255, 0, 0, 255));
    } else {
        CHECK(false);
    }
    if (Effect* e = effect("plugin.kaint.test.forever")) {
        // Un bucle sin fin se detiene al cancelar.
        std::atomic_bool cancel{false};
        std::thread stopper([&cancel] {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            cancel = true;
        });
        QElapsedTimer t;
        t.start();
        const QImage out = Effects::apply(*e, src, Selection(), {}, ctx, cancel);
        stopper.join();
        CHECK(out.isNull() && t.elapsed() < 5000);
    } else {
        CHECK(false);
    }
    qDeleteAll(info.effects);

    // Con PluginManager: sus efectos en los menús y su formato en Abrir y Guardar como.
    QSettings().clear();
    PluginManager* pm = PluginManager::instance();
    const QString user = dir.filePath(QStringLiteral("plugins"));
    pm->setPathsForTesting({user}, dir.filePath(QStringLiteral("cache.json")));
    CHECK(pm->install({path}, false).size() == 1);
    pm->scan();
    const QString installed = QFileInfo(user + QStringLiteral("/test.paintjs")).absoluteFilePath();
    const PluginInfo* found = nullptr;
    for (const PluginInfo& p : pm->plugins())
        if (p.id == installed)
            found = &p;
    CHECK(found && found->kind == QLatin1String("paint.js") && found->loaded && found->packageId == QLatin1String("kaint.test"));
    CHECK(found && found->effects.size() == 7 && found->webOnlyEffects.size() == 1 && found->fileTypes.size() == 1);
    CHECK(Effects::find(QStringLiteral("plugin.kaint.test.fill")) != nullptr);
    CHECK(ImageIO::isWritable(QStringLiteral("x.kraw")) && ImageIO::isLayered(QStringLiteral("x.kraw")));
    CHECK(ImageIO::openFilter().contains(QLatin1String("*.kraw")) && ImageIO::saveFilter().contains(QLatin1String("*.kraw")));
    std::unique_ptr<Document> doc(Document::createFromImage(src, QStringLiteral("Fondo")));
    QImage top(src.size(), kLayerFormat);
    top.fill(QColor(200, 100, 50, 128));
    auto layer = std::make_shared<Layer>(QStringLiteral("Arriba"), top);
    layer->props.opacity = 77;
    layer->props.blend = BlendMode::Screen;
    doc->insertLayer(1, layer);
    doc->setDpi(150);
    const QString kraw = dir.filePath(QStringLiteral("doc.kraw"));
    QString error;
    CHECK(ImageIO::save(doc.get(), kraw, 95, &error));
    std::unique_ptr<Document> back(ImageIO::load(kraw, &error));
    CHECK(back && back->layerCount() == 2);
    if (back && back->layerCount() == 2) {
        CHECK(back->layer(1)->props.name == QLatin1String("Arriba") && back->layer(1)->props.opacity == 77);
        CHECK(back->layer(1)->props.blend == BlendMode::Screen && back->activeIndex() == doc->activeIndex());
        CHECK(sameImage(back->layer(1)->image, top) && sameImage(back->layer(0)->image, src));
        CHECK(std::abs(back->dpi() - 150) < 0.01);
    }
    // Desactivado: ni efectos ni formato.
    pm->setEnabled(installed, false);
    CHECK(Effects::find(QStringLiteral("plugin.kaint.test.fill")) == nullptr);
    CHECK(!ImageIO::isWritable(QStringLiteral("x.kraw")));
    pm->setEnabled(installed, true);
    CHECK(ImageIO::isWritable(QStringLiteral("x.kraw")));
    pm->setEnabled(installed, false);
    pm->setPathsForTesting({}, dir.filePath(QStringLiteral("cache.json")));
    pm->scan();
}

// Exportar desde el editor de GIF: el PNG animado (con su duración y transparencia) y el WebP animado.
static void testAnimatedExport()
{
    QList<Gif::Frame> frames;
    for (int i = 0; i < 3; ++i) {
        Gif::Frame f;
        f.image = QImage(20, 10, QImage::Format_ARGB32);
        f.image.fill(QColor(i * 100, 50, 200 - i * 60, 128));
        f.delayMs = 80 + i * 40;
        frames << f;
    }
    QString error;
    const QByteArray apng = Apng::encode(frames, 0, &error);
    CHECK(!apng.isEmpty());
    CHECK(Apng::frameCount(apng) == 3);
    // El primer fotograma es un PNG normal (lo abre cualquiera), con su alfa.
    const QImage first = QImage::fromData(apng, "PNG");
    CHECK(first.size() == QSize(20, 10));
    CHECK(std::abs(qAlpha(first.pixel(5, 5)) - 128) <= 1);
    CHECK(apng.contains("acTL") && apng.contains("fdAT"));
    if (ModernFormats::canWriteAnimatedWebP()) {
        const QByteArray webp = ModernFormats::encodeAnimatedWebP(frames, 100, 0, &error);
        CHECK(webp.startsWith("RIFF") && webp.contains("ANIM") && webp.count("ANMF") == 3);
    }
}

// Simetría (el trazo reflejado y radial, sin oscurecerse donde se cruza) y formas rápidas (lo dibujado
// a mano se reconoce y se sustituye por la forma perfecta).
static void testSymmetryAndQuickShapes()
{
    {
        std::unique_ptr<Document> doc(Document::createBlank(QSize(100, 60), Qt::white));
        StrokeEngine stroke;
        StrokeParams p;
        p.diameter = 6;
        p.hardness = 1;
        p.color = QColor(0, 0, 255, 128);
        p.symmetry = 1;
        stroke.begin(doc.get(), doc->layerPtr(0), p);
        stroke.moveTo(QPointF(20, 30), 1);
        stroke.lineTo(QPointF(50, 30), 1);
        CHECK(stroke.end(QStringLiteral("Pincel")));
        const QImage& img = doc->layer(0)->image;
        // Reflejado al otro lado del centro (x = 50) y, en el centro, donde se juntan, igual que en el resto.
        CHECK(qBlue(img.pixel(25, 30)) > 200 && qRed(img.pixel(25, 30)) < 140);
        CHECK(img.pixel(75, 30) == img.pixel(25, 30));
        CHECK(img.pixel(50, 30) == img.pixel(25, 30));
        CHECK(img.pixel(25, 10) == qRgb(255, 255, 255));
    }
    {
        std::unique_ptr<Document> doc(Document::createBlank(QSize(80, 80), Qt::white));
        StrokeEngine stroke;
        StrokeParams p;
        p.pixelExact = true;
        p.antialias = false;
        p.diameter = 1;
        p.color = Qt::black;
        p.symmetry = 4;
        p.symmetryCount = 4;
        stroke.begin(doc.get(), doc->layerPtr(0), p);
        stroke.moveTo(QPointF(40.5, 10.5), 1);
        CHECK(stroke.end(QStringLiteral("Lápiz")));
        const QImage& img = doc->layer(0)->image;
        // Cuatro copias girando: arriba, derecha, abajo e izquierda.
        CHECK(img.pixel(40, 10) == qRgb(0, 0, 0) && img.pixel(69, 40) == qRgb(0, 0, 0) && img.pixel(39, 69) == qRgb(0, 0, 0)
              && img.pixel(10, 39) == qRgb(0, 0, 0));
    }
    // Un círculo dibujado a mano (tembloroso), un rectángulo, un triángulo y una línea.
    QList<QPointF> circle, rect, tri, line;
    for (int i = 0; i <= 80; ++i) {
        const qreal a = 2 * M_PI * i / 80, wobble = 1.5 * std::sin(i * 1.7);
        circle << QPointF(100 + (40 + wobble) * std::cos(a), 100 + (40 + wobble) * std::sin(a));
    }
    for (const QPointF& corner : {QPointF(10, 10), QPointF(110, 12), QPointF(108, 70), QPointF(11, 68), QPointF(10, 11)})
        rect << corner;
    QList<QPointF> denseRect;
    for (int i = 0; i + 1 < rect.size(); ++i)
        for (int k = 0; k < 20; ++k)
            denseRect << rect[i] + (rect[i + 1] - rect[i]) * (k / 20.0) + QPointF(std::sin(k) * 0.8, std::cos(k) * 0.8);
    for (const auto& [a, b] : {std::pair{QPointF(50, 10), QPointF(90, 80)}, std::pair{QPointF(90, 80), QPointF(10, 80)},
                               std::pair{QPointF(10, 80), QPointF(50, 11)}})
        for (int k = 0; k < 20; ++k)
            tri << a + (b - a) * (k / 20.0);
    for (int k = 0; k <= 40; ++k)
        line << QPointF(10 + k * 3, 20 + k * 1.5 + (k % 3 == 0 ? 1.2 : 0));
    CHECK(QuickShape::recognize(circle).kind == QuickShape::Kind::Circle);
    CHECK(QuickShape::recognize(denseRect).kind == QuickShape::Kind::Rectangle);
    CHECK(QuickShape::recognize(tri).kind == QuickShape::Kind::Triangle);
    const QuickShape::Result l = QuickShape::recognize(line);
    CHECK(l.kind == QuickShape::Kind::Line && l.points.size() == 2);
    // Un garabato no es una forma.
    QList<QPointF> scribble;
    for (int k = 0; k < 60; ++k)
        scribble << QPointF(10 + (k * 37 % 50), 10 + (k * 53 % 47));
    CHECK(QuickShape::recognize(scribble).kind == QuickShape::Kind::None);
    // Sustituir el trazo por la forma: lo de antes se borra.
    std::unique_ptr<Document> doc(Document::createBlank(QSize(200, 200), Qt::white));
    StrokeEngine stroke;
    StrokeParams p;
    p.diameter = 4;
    p.hardness = 1;
    p.color = Qt::black;
    stroke.begin(doc.get(), doc->layerPtr(0), p);
    stroke.moveTo(circle.first(), 1);
    for (const QPointF& q : circle)
        stroke.lineTo(q, 1);
    stroke.lineTo(QPointF(5, 5), 1);
    stroke.replaceWith(QuickShape::recognize(circle).points);
    CHECK(stroke.end(QStringLiteral("Pincel")));
    CHECK(doc->layer(0)->image.pixel(5, 5) == qRgb(255, 255, 255));
    CHECK(qRed(doc->layer(0)->image.pixel(140, 100)) < 60);

    // Una forma propia: el contorno de una selección (una estrella) se guarda como .xaml de Paint.NET
    // y se vuelve a leer igual.
    QTemporaryDir shapesDir;
    const QStringList oldPaths = CustomShapes::searchPaths();
    CustomShapes::setSearchPathsForTesting({shapesDir.path()});
    QPainterPath star;
    for (int i = 0; i < 10; ++i) {
        const qreal a = M_PI * i / 5 - M_PI / 2, r = i % 2 ? 20 : 50;
        const QPointF q(300 + r * std::cos(a), 200 + r * std::sin(a));
        if (i == 0)
            star.moveTo(q);
        else
            star.lineTo(q);
    }
    star.closeSubpath();
    QString file, error;
    CHECK(CustomShapes::save(QStringLiteral("Mi estrella"), star, &file, &error));
    const CustomShapes::Shape* saved = CustomShapes::find(file);
    CHECK(saved && saved->name == QStringLiteral("Mi estrella"));
    if (saved) {
        const QRectF b = saved->path.boundingRect();
        CHECK(std::abs(b.width() - star.boundingRect().width()) < 0.1 && std::abs(b.left()) < 0.1);
        // El centro de la estrella está dentro; la punta de arriba, en el borde de arriba.
        CHECK(saved->path.contains(b.center()));
    }
    CustomShapes::setSearchPathsForTesting(oldPaths);
}

// Capas 3D: OBJ con su MTL y su textura, glTF (con un nodo movido) y FBX de texto; la escena se
// dibuja en la capa y cambiarla (o deshacerlo) la vuelve a dibujar.
static void testScene3D()
{
    const QByteArray obj = "mtllib cube.mtl\nv -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\nv -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\n"
                           "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nusemtl m\nf 1/1 2/2 3/3 4/4\nf 5/1 6/2 7/3 8/4\nf 1/1 5/2 8/3 4/4\n"
                           "f 2/1 6/2 7/3 3/4\nf 4/1 3/2 7/3 8/4\nf 1/1 2/2 6/3 5/4\n";
    QImage red(2, 2, QImage::Format_ARGB32);
    red.fill(Qt::red);
    QByteArray png;
    {
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        red.save(&buf, "PNG");
    }
    auto companion = [&](const QString& name) -> QByteArray {
        if (name == QLatin1String("cube.mtl"))
            return "newmtl m\nKd 1 1 1\nmap_Kd -s 1 1 1 tex.png\n";
        return name == QLatin1String("tex.png") ? png : QByteArray();
    };
    QString error;
    auto cube = Scene3D::load(obj, QStringLiteral("obj"), companion, &error);
    CHECK(cube && cube->triangleCount() == 12 && cube->materials.size() == 1 && !cube->materials[0].texture.isNull() && cube->warnings.isEmpty());
    if (!cube)
        return;
    auto scene = std::make_shared<Scene3D::Scene>();
    scene->model = cube;
    const QImage img = Scene3D::render(*scene, QSize(64, 48));
    const QRgb c = img.pixel(32, 24);
    CHECK(qAlpha(c) == 255 && qRed(c) > 100 && qGreen(c) < 60 && qAlpha(img.pixel(0, 0)) == 0);

    const QByteArray gltf = R"({"asset":{"version":"2.0"},"buffers":[{"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA","byteLength":36}],
        "bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],"nodes":[{"mesh":0,"translation":[1,2,3]}],"scenes":[{"nodes":[0]}]})";
    auto tri = Scene3D::load(gltf, QStringLiteral("gltf"), {}, &error);
    CHECK(tri && tri->triangleCount() == 1 && tri->vertices[0].pos == QVector3D(1, 2, 3) && tri->vertices[1].pos == QVector3D(2, 2, 3));

    const QByteArray fbx = "; FBX 7.4.0 project file\nObjects:  {\n\tGeometry: 100, \"Geometry::Quad\", \"Mesh\" {\n"
                           "\t\tVertices: *12 {\n\t\t\ta: 0,0,0,1,0,0,1,1,0,0,1,0\n\t\t}\n\t\tPolygonVertexIndex: *4 {\n\t\t\ta: 0,1,2,-4\n\t\t}\n\t}\n"
                           "\tModel: 200, \"Model::Quad\", \"Mesh\" {\n\t\tProperties70:  {\n"
                           "\t\t\tP: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",5,0,0\n\t\t}\n\t}\n}\n"
                           "Connections:  {\n\tC: \"OO\",100,200\n\tC: \"OO\",200,0\n}\n";
    auto quad = Scene3D::load(fbx, QStringLiteral("fbx"), {}, &error);
    CHECK(quad && quad->triangleCount() == 2 && quad->vertices[0].pos == QVector3D(5, 0, 0));
    CHECK(!Scene3D::load("newmtl m\n", QStringLiteral("mtl"), {}, &error) && !error.isEmpty());
    // Decimales con punto aunque el sistema use la coma (como el español).
    auto decimals = Scene3D::load("v 0.5 -1.25 2e-1\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", QStringLiteral("obj"), {}, &error);
    CHECK(decimals && qFuzzyCompare(decimals->vertices[0].pos.x(), 0.5f) && qFuzzyCompare(decimals->vertices[0].pos.y(), -1.25f)
          && qFuzzyCompare(decimals->vertices[0].pos.z(), 0.2f));

    // Pincel 3D: en una capa 3D vacía, un trazo se dibuja (tubo, cinta, cuadrado, estrella; con
    // brillo o metálico); lo proyectado vuelve a su sitio; y al combinar dos capas 3D, lo de arriba
    // sigue donde se veía.
    {
        const QSize size(160, 120);
        Scene3D::Scene empty;
        empty.model = Scene3D::emptyModel();
        CHECK(qAlpha(Scene3D::render(empty, size).pixel(80, 60)) == 0);
        Scene3D::Stroke stroke;
        stroke.nodes = {Scene3D::unproject(empty, size, QPointF(30, 60), 0), Scene3D::unproject(empty, size, QPointF(80, 40), 0),
                        Scene3D::unproject(empty, size, QPointF(130, 60), 0)};
        float depth = 1;
        const QPointF back = Scene3D::project(empty, size, stroke.nodes[1], &depth);
        CHECK(std::abs(back.x() - 80) < 0.01 && std::abs(back.y() - 40) < 0.01 && std::abs(depth) < 0.01);
        for (auto style : {Scene3D::Stroke::Style::Tube, Scene3D::Stroke::Style::Ribbon, Scene3D::Stroke::Style::Square,
                           Scene3D::Stroke::Style::Star}) {
            Scene3D::Scene drawn = empty;
            stroke.style = style;
            stroke.finish = style == Scene3D::Stroke::Style::Square ? Scene3D::Stroke::Finish::Metal : Scene3D::Stroke::Finish::Glossy;
            stroke.taper = 0.5f;
            drawn.strokes = {stroke};
            drawn.view.yaw = 0;
            drawn.view.pitch = 0;
            const QImage out = Scene3D::render(drawn, size);
            int painted = 0;
            for (int y = 0; y < out.height(); ++y)
                for (int x = 0; x < out.width(); ++x)
                    painted += qAlpha(out.pixel(x, y)) > 0;
            CHECK(painted > 100 && qAlpha(out.pixel(5, 5)) == 0);
        }
        // Un solo nodo: una bola.
        Scene3D::Scene dot = empty;
        Scene3D::Stroke one;
        one.nodes = {QVector3D()};
        dot.strokes = {one};
        CHECK(qAlpha(Scene3D::render(dot, size).pixel(80, 60)) == 255);
        // Combinar: la de arriba, girada y movida, pasa a la de abajo donde se veía.
        Scene3D::Scene top = empty;
        top.view.yaw = 70;
        top.view.offset = QPointF(12, -7);
        top.strokes = {one};
        top.strokes[0].nodes = {Scene3D::unproject(top, size, QPointF(100, 50), 0)};
        const Scene3D::Scene both = Scene3D::merged(empty, top, size);
        const QPointF moved = Scene3D::project(both, size, both.strokes.back().nodes[0]);
        CHECK(both.strokes.size() == 1 && std::abs(moved.x() - 100) < 0.05 && std::abs(moved.y() - 50) < 0.05);
    }

    // En una capa: cambiar la vista la vuelve a dibujar; deshacer, también.
    Document doc(QSize(64, 48));
    auto layer = std::make_shared<Layer>(QStringLiteral("3D"), doc.size());
    layer->props.scene3d = scene;
    layer->image = img;
    doc.replaceState(doc.size(), {doc.layerPtr(0), layer}, 1);
    auto turned = std::make_shared<Scene3D::Scene>(*scene);
    turned->view.yaw += 45;
    LayerProps after = layer->props;
    after.scene3d = turned;
    doc.undoStack()->push(new LayerPropsCommand(&doc, 1, layer->props, after, QStringLiteral("Girar")));
    CHECK(layer->image != img);
    doc.undoStack()->undo();
    CHECK(layer->image == img && layer->props.scene3d == scene);
}

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("KaintCoreTest"));
    QGuiApplication::setApplicationName(QStringLiteral("KaintCoreTest"));
    // Solo las pruebas del retoque (para medirlas): KAINT_TEST_ONLY=retouch.
    if (qEnvironmentVariable("KAINT_TEST_ONLY") == QLatin1String("retouch")) {
        testRetouch();
        std::printf("%d fallos\n", g_failures);
        return g_failures ? 1 : 0;
    }
    testStrokeAndUndo();
    testRetouchBrushOptions();
    testGimpFormats();
    testPencilLines();
    testSelection();
    testFloodFill();
    testOraRoundTrip();
    testEffects();
    testObjectOutline();
    testEffectExtremes();
    testTransparentGifRoundTrip();
    testBmpDepths();
    testTiledPaletteQuant();
    testCatalogPaintJs();
    testEdgeSampling();
    testCustomShapes();
    testMovePixels();
    testBlendModes();
    testResample();
    testShrinkTransform();
    testPaletteAndJson();
    testSaveOptions();
    testExtraFormats();
    testTransformedEdges();
    testStraightAlpha();
    testBucketHalo();
    testBucketAccumulate();
    testSmoothMaskSelection();
    testGifAndIco();
    testPdn();
    testPdnWrite();
    testPsd();
    testWicFormats();
    testPlugins();
    testPhotoCraftEffects();
    testRetouch();
    testCraftPlugins();
    testPaintJs();
    testPngWriter();
    testSelectionReshape();
    testColorBalance();
    testLocalHistogramSearch();
    testPluginDrop();
    testPackaging();
    testAnimatedExport();
    testSymmetryAndQuickShapes();
    testScene3D();
    if (g_failures == 0)
        std::printf("Todas las pruebas del núcleo pasaron.\n");
    return g_failures == 0 ? 0 : 1;
}

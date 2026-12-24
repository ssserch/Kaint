#include "app/WindowFrame.h"

#include "app/Animations.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "core/effects/EffectUtils.h"

#include <QApplication>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QRadialGradient>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <QWindow>

#ifdef KAINT_HAVE_KWINDOWSHADOW
#include <KWindowEffects>
#include <KWindowShadow>
#endif

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <QOperatingSystemVersion>
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

namespace WindowFrame {

namespace {

bool g_enabled = false;
Buttons g_buttons = Buttons::Auto;
Buttons g_autoFallback = Buttons::Windows10;
bool g_left = false;
bool g_rounded = false;
#ifdef Q_OS_WIN
// Windows 11: esquinas redondeadas (las pone el propio Windows) con la recreación de Windows 11.
bool g_winRound = false;
#endif
// Radio de las esquinas de las ventanas de Windows 11.
constexpr int kRadius = 8;
// Alto de la barra de título de los diálogos (Windows 10 y 98) y ancho de sus botones.
constexpr int kTitle = 31;
constexpr int kTitle98 = 18;
constexpr int kTitleXP = 26;
// Windows 7: el borde de cristal de los diálogos y el alto de su barra (desde el borde de arriba,
// del que cuelgan los botones).
constexpr int kAeroBorder = 6;
// El de la ventana principal con Windows 7 (el cristal se ve entre sus dos contornos).
constexpr int kMainAeroBorder = 8;
constexpr int kTitleAero = 27;
// Windows 8: el alto de la barra de los diálogos (desde el contorno de arriba).
constexpr int kTitleMetro = 29;
constexpr int kButton = 46;
// Franja de los bordes (dentro de la ventana) desde la que se cambia el tamaño.
constexpr int kGrab = 5;
// Como Windows 10: bajo el puntero, el botón se aclara (u oscurece) un 10 %, un 20 % al pulsarlo;
// el de cerrar, rojo.
const QColor kCloseHover(0xe8, 0x11, 0x23);
const QColor kClosePressed(0xf1, 0x70, 0x7a);

bool classic()
{
    return Theme::active().classic;
}

// Con el tema Windows XP, la barra de título de Luna.
bool luna()
{
    const Theme::Spec s = Theme::active();
    return s.xp && !s.classic;
}

// Windows 8 (Metro): el marco ancho y plano del color de las ventanas.
bool metro()
{
    const Theme::Spec s = Theme::active();
    return s.metro && !s.classic;
}

// Un escritorio de Linux (Ubuntu, GNOME, Mint, elementary): "yaru", "adwaita", "mint" o "elementary".
QString desktopStyle()
{
    return Theme::active().desktop;
}

QColor overlay(int alpha)
{
    const QColor title = titleColor();
    return title.lightness() < 128 ? QColor(255, 255, 255, alpha) : QColor(0, 0, 0, alpha);
}

// Aero Lite (Windows 8, 1.3.2): el marco plano del color de las ventanas (de fábrica, el celeste
// #63ACF8) y, inactiva, un gris azulado muy claro (#C1D0DF), con todos sus botones del mismo color.
bool aeroLite()
{
    return metro() && Theme::active().aeroLite;
}

QColor aeroLiteColor(bool active)
{
    return active ? Theme::active().panelTitle : QColor(0xc1, 0xd0, 0xdf);
}

// El filo de fuera del marco y el contorno de los botones: el mismo tono, más oscuro y más intenso
// (#14579D con el celeste de fábrica; inactiva, #6B86A5).
QColor aeroLiteOutline(bool active)
{
    if (!active)
        return QColor(0x6b, 0x86, 0xa5);
    float h = 0, sat = 0, v = 0;
    Theme::active().panelTitle.getHsvF(&h, &sat, &v);
    if (h < 0)
        h = 0.58f;
    return QColor::fromHsvF(h, std::min(1.0f, sat + 0.27f), v * 0.64f);
}

QColor borderColor()
{
    // Aero Lite: el filo oscuro por fuera del marco de color.
    if (aeroLite())
        return aeroLiteOutline(true);
    // Alto contraste: el borde del color de selección, como en Windows 10.
    if (Theme::active().highContrast)
        return Theme::active().selection;
    if (metro())
        return Theme::active().menuBar.darker(125);
    const QColor title = Theme::titleBarColor();
    if (title.isValid())
        return title;
    return Theme::isDark() ? QColor(0x66, 0x66, 0x6a) : QColor(0xa0, 0xa0, 0xa0);
}

// Grosor del borde: el fino de Windows 10 o el de cuatro píxeles en relieve de Windows 98.
int borderWidth()
{
    // Windows 8: el marco ancho (8 px) del color de las ventanas.
    return classic() ? 4 : luna() ? 3 : metro() ? 8 : 1;
}

// --- Windows 98 ------------------------------------------------------------------------------

// Gris de las caras de Windows 98: el del tema clásico o, con los demás temas (los botones de
// Windows 98 sobre una barra de otro color), el gris de siempre.
QColor face98()
{
    return classic() ? Theme::active().panel : QColor(0xc0, 0xc0, 0xc0);
}

// Relieve de dos líneas: 'raised' hacia fuera (botones, marco) o hundido (botón pulsado).
void bevel98(QPainter& p, QRect r, bool raised)
{
    const QColor face = face98();
    const QColor white(Qt::white), light = face.lighter(116), shadow = face.darker(150), dark(Qt::black);
    auto lines = [&p](const QRect& box, const QColor& topLeft, const QColor& bottomRight) {
        p.setPen(topLeft);
        p.drawLine(box.topLeft(), box.topRight() - QPoint(1, 0));
        p.drawLine(box.topLeft(), box.bottomLeft() - QPoint(0, 1));
        p.setPen(bottomRight);
        p.drawLine(box.bottomLeft(), box.bottomRight());
        p.drawLine(box.topRight(), box.bottomRight());
    };
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    if (raised) {
        lines(r, light, dark);
        lines(r.adjusted(1, 1, -1, -1), white, shadow);
    } else {
        lines(r, dark, white);
        lines(r.adjusted(1, 1, -1, -1), shadow, light);
    }
    p.restore();
}

// La barra de título de Windows 98: degradado azul marino (gris si no está activa); con el tema
// clásico, los colores de sus cabeceras (las de Windows 98 ALT: de azul oscuro a celeste).
void paintTitle98(QPainter& p, const QRect& r, bool active)
{
    const Theme::Spec s = Theme::active();
    QLinearGradient g(r.topLeft(), r.topRight());
    g.setColorAt(0, !active ? QColor(0x80, 0x80, 0x80) : s.classic ? s.panelTitle : QColor(0x00, 0x00, 0x80));
    g.setColorAt(1, !active ? QColor(0xb5, 0xb5, 0xb5) : s.classic ? s.panelTitleEnd : QColor(0x10, 0x84, 0xd0));
    p.fillRect(r, g);
}

// La barra de título de Luna (Windows XP), con el degradado de XP.css; sin el foco, el azul apagado.
void paintTitleXP(QPainter& p, const QRect& r, bool active)
{
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    if (active) {
        g.setColorAt(0, QColor(0x09, 0x97, 0xff));
        g.setColorAt(0.08, QColor(0x00, 0x53, 0xee));
        g.setColorAt(0.40, QColor(0x00, 0x50, 0xee));
        g.setColorAt(0.88, QColor(0x00, 0x66, 0xff));
        g.setColorAt(0.93, QColor(0x00, 0x66, 0xff));
        g.setColorAt(0.95, QColor(0x00, 0x5b, 0xff));
        g.setColorAt(0.96, QColor(0x00, 0x3d, 0xd7));
        g.setColorAt(1, QColor(0x00, 0x3d, 0xd7));
    } else {
        g.setColorAt(0, QColor(0xa8, 0xbd, 0xf0));
        g.setColorAt(0.08, QColor(0x7b, 0x97, 0xe0));
        g.setColorAt(0.88, QColor(0x8a, 0xa5, 0xe9));
        g.setColorAt(1, QColor(0x6f, 0x8b, 0xd6));
    }
    p.fillRect(r, g);
}

// El marco de Luna: tres píxeles azules alrededor (más claro por dentro).
void frameXP(QPainter& p, const QRect& r, bool active)
{
    const QColor outer = active ? QColor(0x00, 0x13, 0x8c) : QColor(0x5a, 0x74, 0xc4);
    const QColor middle = active ? QColor(0x00, 0x55, 0xe5) : QColor(0x7b, 0x97, 0xe0);
    const QColor inner = active ? QColor(0x16, 0x6a, 0xee) : QColor(0x9c, 0xb3, 0xeb);
    p.setPen(outer);
    p.setBrush(Qt::NoBrush);
    p.drawRect(r.adjusted(0, 0, -1, -1));
    p.setPen(middle);
    p.drawRect(r.adjusted(1, 1, -2, -2));
    p.setPen(inner);
    p.drawRect(r.adjusted(2, 2, -3, -3));
}

// Botón de la barra de Windows 98 (16 × 14, gris en relieve) con su dibujo en negro: 0 minimizar,
// 1 maximizar (o restaurar), 2 cerrar.
void paintButton98(QPainter& p, const QRect& r, int which, bool maximized, bool down)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(r, face98());
    bevel98(p, r, !down);
    // Los dibujos de Windows 98, píxel a píxel (al pulsar, un píxel más abajo a la derecha).
    const QPoint o = r.topLeft() + (down ? QPoint(1, 1) : QPoint());
    const QColor ink(Qt::black);
    auto px = [&](int x, int y, int w = 1, int h = 1) { p.fillRect(QRect(o + QPoint(x, y), QSize(w, h)), ink); };
    // Una ventana con el borde de arriba doble.
    auto box = [&](int x, int y, int w, int h) {
        px(x, y, w, 2);
        px(x, y + h - 1, w, 1);
        px(x, y, 1, h);
        px(x + w - 1, y, 1, h);
    };
    switch (which) {
    case 0:
        px(4, 9, 6, 2);
        break;
    case 1:
        if (maximized) {
            box(6, 2, 6, 6);
            p.fillRect(QRect(o + QPoint(3, 5), QSize(6, 6)), face98());
            box(3, 5, 6, 6);
        } else {
            box(3, 2, 9, 9);
        }
        break;
    default:
        for (int i = 0; i < 7; ++i) {
            px(4 + i, 3 + i, 2, 1);
            px(10 - i, 3 + i, 2, 1);
        }
        break;
    }
    p.restore();
}

// --- Windows 10 ------------------------------------------------------------------------------

// Las aspas de cerrar, el cuadrado de maximizar (dos al restaurar) y la raya de minimizar, como
// los de Windows 10 (Segoe MDL2 Assets): los tres de 10 × 10 píxeles, de un píxel de grueso,
// centrados en el botón y alineados con los píxeles. El aspa va de esquina a esquina con los
// extremos planos: así Qt pinta un píxel entero por fila (antes, con los extremos cuadrados, cada
// línea se repartía entre dos píxeles a medias y salía gris y borrosa) y a 200 % sale suavizada,
// como la de Windows. El cuadrado medía 11 px.
void paintGlyph(QPainter& p, const QRect& box, int which, bool maximized, const QColor& color)
{
    p.save();
    constexpr int kSide = 10;
    const int x = box.left() + (box.width() - kSide) / 2, y = box.top() + (box.height() - kSide) / 2;
    // Un recuadro de un píxel de grueso (con rectángulos: igual de nítido a cualquier escala).
    auto outline = [&p, &color](const QRect& r) {
        p.fillRect(QRect(r.left(), r.top(), r.width(), 1), color);
        p.fillRect(QRect(r.left(), r.bottom(), r.width(), 1), color);
        p.fillRect(QRect(r.left(), r.top(), 1, r.height()), color);
        p.fillRect(QRect(r.right(), r.top(), 1, r.height()), color);
    };
    switch (which) {
    case 0:
        p.fillRect(QRect(x, y + kSide / 2, kSide, 1), color);
        break;
    case 1:
        if (maximized) {
            // Restaurar: la ventana de delante (8 × 8, abajo a la izquierda) y lo que asoma de la de
            // detrás (arriba y a la derecha).
            outline(QRect(x, y + 2, 8, 8));
            p.fillRect(QRect(x + 2, y, 8, 1), color);
            p.fillRect(QRect(x + kSide - 1, y, 1, 8), color);
            p.fillRect(QRect(x + 2, y, 1, 2), color);
            p.fillRect(QRect(x + 8, y + 7, 2, 1), color);
        } else {
            outline(QRect(x, y, kSide, kSide));
        }
        break;
    default:
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color, 1, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(x, y), QPointF(x + kSide, y + kSide));
        p.drawLine(QPointF(x + kSide, y), QPointF(x, y + kSide));
        break;
    }
    p.restore();
}

// --- Windows 8 -------------------------------------------------------------------------------

// Los de Windows 8: más gruesos que los de Windows 10. Minimizar, una raya de dos píxeles abajo;
// maximizar, un recuadro con el borde de arriba de dos; cerrar, una X gruesa y pequeña.
void paintGlyph8(QPainter& p, const QRect& box, int which, bool maximized, const QColor& color)
{
    p.save();
    const int cx = box.left() + box.width() / 2, cy = box.top() + box.height() / 2;
    auto window = [&p, &color](const QRect& r) {
        p.fillRect(QRect(r.left(), r.top(), r.width(), 2), color);
        p.fillRect(QRect(r.left(), r.bottom(), r.width(), 1), color);
        p.fillRect(QRect(r.left(), r.top(), 1, r.height()), color);
        p.fillRect(QRect(r.right(), r.top(), 1, r.height()), color);
    };
    // (Como los de Windows 8: gruesos y algo más grandes que los de Windows 10.)
    switch (which) {
    case 0:
        p.fillRect(QRect(cx - 5, cy + 2, 10, 3), color);
        break;
    case 1:
        if (maximized) {
            // Restaurar: dos ventanas, la de detrás asomando arriba a la derecha.
            p.fillRect(QRect(cx - 2, cy - 6, 9, 3), color);
            p.fillRect(QRect(cx + 6, cy - 6, 1, 8), color);
            p.fillRect(QRect(cx + 3, cy + 1, 4, 1), color);
            p.fillRect(QRect(cx - 2, cy - 6, 1, 3), color);
            window(QRect(cx - 6, cy - 2, 9, 8));
            p.fillRect(QRect(cx - 6, cy - 2, 9, 3), color);
        } else {
            window(QRect(cx - 6, cy - 5, 12, 10));
            p.fillRect(QRect(cx - 6, cy - 5, 12, 3), color);
        }
        break;
    default:
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(cx - 4, cy - 3.5), QPointF(cx + 4, cy + 3.5));
        p.drawLine(QPointF(cx + 4, cy - 3.5), QPointF(cx - 4, cy + 3.5));
        break;
    }
    p.restore();
}

// Aero Lite: los de Windows 8 algo más pequeños (como en las capturas N2 a N4): una barra baja, una
// ventana con el borde de arriba grueso y una X de dos píxeles.
void paintGlyphAeroLite(QPainter& p, const QRect& box, int which, bool maximized, const QColor& color)
{
    p.save();
    const int cx = box.left() + box.width() / 2, cy = box.top() + box.height() / 2;
    auto window = [&p, &color](const QRect& r) {
        p.fillRect(QRect(r.left(), r.top(), r.width(), 3), color);
        p.fillRect(QRect(r.left(), r.bottom(), r.width(), 1), color);
        p.fillRect(QRect(r.left(), r.top(), 1, r.height()), color);
        p.fillRect(QRect(r.right(), r.top(), 1, r.height()), color);
    };
    switch (which) {
    case 0:
        p.fillRect(QRect(cx - 4, cy + 2, 8, 3), color);
        break;
    case 1:
        if (maximized) {
            p.fillRect(QRect(cx - 1, cy - 5, 7, 2), color);
            p.fillRect(QRect(cx + 5, cy - 5, 1, 6), color);
            p.fillRect(QRect(cx - 1, cy - 5, 1, 2), color);
            window(QRect(cx - 5, cy - 2, 8, 7));
        } else {
            window(QRect(cx - 5, cy - 4, 10, 8));
        }
        break;
    default:
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(cx - 3.5, cy - 3), QPointF(cx + 3.5, cy + 4));
        p.drawLine(QPointF(cx + 3.5, cy - 3), QPointF(cx - 3.5, cy + 4));
        break;
    }
    p.restore();
}

// --- Windows 11 ------------------------------------------------------------------------------

// Como los de Windows 10 pero más finos y con las esquinas del cuadrado redondeadas.
void paintGlyph11(QPainter& p, const QRect& box, int which, bool maximized, const QColor& color)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF c = QRectF(box).center();
    p.setPen(QPen(color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (which) {
    case 0: p.drawLine(QPointF(c.x() - 5, c.y() + 0.5), QPointF(c.x() + 5, c.y() + 0.5)); break;
    case 1:
        if (maximized) {
            p.drawRoundedRect(QRectF(c.x() - 4.5, c.y() - 2.5, 7, 7), 1.5, 1.5);
            QPainterPath back;
            back.moveTo(c.x() - 2.5, c.y() - 4.5);
            back.lineTo(c.x() + 3, c.y() - 4.5);
            back.quadTo(c.x() + 4.5, c.y() - 4.5, c.x() + 4.5, c.y() - 3);
            back.lineTo(c.x() + 4.5, c.y() + 2.5);
            p.drawPath(back);
        } else {
            p.drawRoundedRect(QRectF(c.x() - 4.5, c.y() - 4.5, 9, 9), 1.5, 1.5);
        }
        break;
    default:
    {
        // La X, con el mismo trazo y el mismo tono que minimizar y maximizar (antes, más gruesa,
        // resaltaba más que ellos): de esquina a esquina de píxeles, para que no salga borrosa.
        const QPointF x(std::round(c.x()), std::round(c.y()));
        p.setPen(QPen(color, 1, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(x.x() - 4.5, x.y() - 4.5), QPointF(x.x() + 4.5, x.y() + 4.5));
        p.drawLine(QPointF(x.x() - 4.5, x.y() + 4.5), QPointF(x.x() + 4.5, x.y() - 4.5));
        break;
    }
    }
    p.restore();
}

// --- macOS -----------------------------------------------------------------------------------

// macOS «Old»: la barra de título de los diálogos en el degradado gris de OS X (sin color propio de
// la barra de título), con la línea clara arriba y la oscura debajo.
bool macOldTitle()
{
    return Theme::active().macOld && !Theme::active().highContrast && !Theme::titleBarColor().isValid();
}

void paintMacOldTitle(QPainter& p, const QRect& r)
{
    const Theme::Spec& s = Theme::active();
    QLinearGradient g(QPointF(0, r.top()), QPointF(0, r.bottom() + 1));
    g.setColorAt(0, s.menuBar);
    g.setColorAt(1, Theme::macOldBarMiddle(s));
    p.fillRect(r, g);
    p.save();
    p.setPen(s.dark ? QColor(255, 255, 255, 40) : QColor(255, 255, 255, 200));
    p.drawLine(r.left(), r.top() + 1, r.right(), r.top() + 1);
    p.setPen(s.dark ? QColor(0x26, 0x26, 0x26) : QColor(0xa8, 0xa8, 0xa8));
    p.drawLine(r.left(), r.bottom(), r.right(), r.bottom());
    p.restore();
}

// Los semáforos: cerrar rojo, minimizar amarillo y zoom verde, cada uno con su dibujo solo bajo el
// puntero; con la ventana inactiva, grises (salvo con el puntero sobre el grupo).
void paintMac(QPainter& p, const QRect& box, int which, bool hot, bool down, bool active, bool groupHot)
{
    static const QColor fills[] = {QColor(0xfe, 0xbc, 0x2e), QColor(0x28, 0xc8, 0x40), QColor(0xff, 0x5f, 0x57)};
    static const QColor rims[] = {QColor(0xde, 0xa1, 0x23), QColor(0x1a, 0xab, 0x29), QColor(0xe0, 0x44, 0x3e)};
    static const QColor inks[] = {QColor(0x99, 0x57, 0x00), QColor(0x00, 0x65, 0x00), QColor(0x4d, 0x00, 0x00)};
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const qreal d = std::min(box.width(), box.height());
    const QRectF circle(QRectF(box).center() - QPointF(d / 2, d / 2), QSizeF(d, d));
    // macOS «Old» (OS X Lion a Mavericks): las gotas de Aqua, más oscuras arriba y claras abajo, con
    // el brillo blanco arriba y una línea clara debajo, como hundidas en la barra.
    if (Theme::active().macOld) {
        struct Gloss {
            QColor rim, top, bottom;
        };
        static const Gloss gloss[] = {{QColor(0xa2, 0x74, 0x15), QColor(0xe2, 0x9e, 0x1c), QColor(0xff, 0xe2, 0x8c)},
                                      {QColor(0x37, 0x84, 0x22), QColor(0x4c, 0xa8, 0x30), QColor(0xab, 0xe6, 0x80)},
                                      {QColor(0x9a, 0x2a, 0x24), QColor(0xd9, 0x3d, 0x36), QColor(0xff, 0x9a, 0x92)}};
        static const Gloss off{QColor(0x8c, 0x8c, 0x8c), QColor(0xb4, 0xb4, 0xb4), QColor(0xee, 0xee, 0xee)};
        Gloss g = (!active && !groupHot) ? off : gloss[which];
        if (down && (active || groupHot)) {
            g.top = g.top.darker(125);
            g.bottom = g.bottom.darker(118);
        }
        const bool darkBar = titleColor().lightness() < 128;
        const QRectF body = circle.adjusted(0.5, 0.5, -0.5, -0.5);
        // La línea clara de debajo (con la barra oscura, una sombra).
        p.setPen(Qt::NoPen);
        p.setBrush(darkBar ? QColor(0, 0, 0, 70) : QColor(255, 255, 255, 170));
        p.drawEllipse(body.translated(0, 0.9));
        QRadialGradient fillGradient(QPointF(body.center().x(), body.bottom() - d * 0.12), d * 0.78);
        fillGradient.setColorAt(0, g.bottom);
        fillGradient.setColorAt(1, g.top);
        p.setPen(QPen(g.rim, 0.9));
        p.setBrush(fillGradient);
        p.drawEllipse(body);
        // El brillo de arriba.
        const QRectF shine(body.center().x() - d * 0.3, body.top() + d * 0.07, d * 0.6, d * 0.4);
        QLinearGradient shineGradient(shine.topLeft(), shine.bottomLeft());
        shineGradient.setColorAt(0, QColor(255, 255, 255, 235));
        shineGradient.setColorAt(1, QColor(255, 255, 255, 25));
        p.setPen(Qt::NoPen);
        p.setBrush(shineGradient);
        p.drawEllipse(shine);
        if (hot || down) {
            const QPointF c = circle.center();
            const qreal k = d * 0.2;
            p.setPen(QPen(inks[which], std::max(1.0, d / 11), Qt::SolidLine, Qt::RoundCap));
            if (which == 2) {
                p.drawLine(c + QPointF(-k, -k), c + QPointF(k, k));
                p.drawLine(c + QPointF(-k, k), c + QPointF(k, -k));
            } else if (which == 0) {
                p.drawLine(c + QPointF(-k * 1.2, 0), c + QPointF(k * 1.2, 0));
            } else {
                p.drawLine(c + QPointF(-k * 1.2, 0), c + QPointF(k * 1.2, 0));
                p.drawLine(c + QPointF(0, -k * 1.2), c + QPointF(0, k * 1.2));
            }
        }
        p.restore();
        return;
    }
    QColor fill = fills[which], rim = rims[which];
    if (!active && !groupHot) {
        const bool dark = titleColor().lightness() < 128;
        fill = dark ? QColor(0x5a, 0x5a, 0x5c) : QColor(0xdc, 0xdc, 0xdc);
        rim = dark ? QColor(0x4a, 0x4a, 0x4c) : QColor(0xc4, 0xc4, 0xc4);
    } else if (down) {
        fill = fill.darker(125);
    }
    p.setPen(QPen(rim, 0.8));
    p.setBrush(fill);
    p.drawEllipse(circle.adjusted(0.4, 0.4, -0.4, -0.4));
    // El dibujo (la x, la raya o las flechas), solo en el botón que está bajo el puntero.
    if (hot || down) {
        const QPointF c = circle.center();
        const qreal k = d * 0.22;
        p.setPen(QPen(inks[which], std::max(1.0, d / 11), Qt::SolidLine, Qt::RoundCap));
        if (which == 2) {
            p.drawLine(c + QPointF(-k, -k), c + QPointF(k, k));
            p.drawLine(c + QPointF(-k, k), c + QPointF(k, -k));
        } else if (which == 0) {
            p.drawLine(c + QPointF(-k * 1.2, 0), c + QPointF(k * 1.2, 0));
        } else {
            // Zoom: dos triángulos que apuntan a las esquinas.
            p.setPen(Qt::NoPen);
            p.setBrush(inks[which]);
            const qreal a = d * 0.27;
            p.drawPolygon(QPolygonF{c + QPointF(-a, -a), c + QPointF(a * 0.45, -a), c + QPointF(-a, a * 0.45)});
            p.drawPolygon(QPolygonF{c + QPointF(a, a), c + QPointF(-a * 0.45, a), c + QPointF(a, -a * 0.45)});
        }
    }
    p.restore();
}

// --- Windows 7 -------------------------------------------------------------------------------

// Los dibujos de los botones de Windows 7 de 7.css (https://khang-nd.github.io/7.css/, licencia
// MIT, © 2021 Khang Nguyen Duy): blancos con contorno oscuro.
QImage glyph7(int which, bool maximized)
{
    static const QImage images[] = {
        QImage::fromData(QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAwAAAAFCAYAAABxeg0vAAAACXBIWXMAAAsTAAALEwEAmpwYAAAAAXNSR0IArs4c6QAAAARnQU1BAACxjwv8YQUAAAA7SURBVHgBlY+xDQAgDMNaiQ9B8AHcxAlI/NYtKwj6QOohUzxYc+1HAqQ3e03qXNpwwcyE5QsAaEGjDRf8ZAza6Bz6VQAAAABJRU5ErkJggg=="), "PNG"),
        QImage::fromData(QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAwAAAAKCAYAAACALL/6AAAACXBIWXMAAAsTAAALEwEAmpwYAAAAAXNSR0IArs4c6QAAAARnQU1BAACxjwv8YQUAAABsSURBVHgBlZHBCYAwDEVT6YaKbqArOILgBLqBosP1VkhAaQ6S1lKad+ihPy8kxLT9+IACG57r2KqKu2GCBpTYtEMOOQELzrnv4z53I4vDjjJnwXsPJWTOAiJGHVNB5pGwLjPk+AlEBLUY7eFebCosBHOR7vYAAAAASUVORK5CYII="), "PNG"),
        QImage::fromData(QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAwAAAAMCAYAAABWdVznAAAACXBIWXMAAAsTAAALEwEAmpwYAAAAAXNSR0IArs4c6QAAAARnQU1BAACxjwv8YQUAAACVSURBVHgBlVDLCoMwENwU/7ClvRYK7b2lCIJHEQQ/QEHwqujfBXJIQMnihg34iHPJ7GNm2AhYcL2/JwhAxIuhq3aXb48PiFBna2YFERVHzoQLnAQmSCmxeL5+3rBtSsdpBwVKKTcY+1rY197G+8RRoLVejed94igwxrgB/zXeJ+4Jijz2Erjg+8/WE7ZAt6EgSUsIxQwaJEWv7G6SSgAAAABJRU5ErkJggg=="), "PNG"),
        QImage::fromData(QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAsAAAAKCAYAAABi8KSDAAAACXBIWXMAAAsTAAALEwEAmpwYAAAAAXNSR0IArs4c6QAAAARnQU1BAACxjwv8YQUAAACUSURBVHgBlZFNCoQwDIVbmRvOMHOAAd0K/uDGlYKiCG4VPICi9yu0oCSQoFUXFtKEl6+voZXvr7sKay1TL690FOexY+Hz87i2decOuDKQsNGVe8AGYTRJIh0Y+orBvxszCPllOymlxN06jNE26Qnwg4zdHQLrMhFaawwAqAadDPE1ijwUxhiMKCmxCZk06OMYTz5lAx3xWDeXkLNAAAAAAElFTkSuQmCC"), "PNG"),
    };
    return images[which == 0 ? 0 : which == 1 ? (maximized ? 2 : 1) : 3];
}

// Los botones de cristal de Windows 7 como los de 7.css: cuelgan del borde de arriba, con
// separadores oscuros, las esquinas de abajo de fuera redondeadas y, con la ventana activa, el
// brillo de cristal (celeste bajo el puntero y rojo en el de cerrar). 'roundLeft' y 'roundRight':
// las esquinas de abajo redondeadas (las de fuera del grupo).
// Windows Vista: las vetas diagonales de su cristal (franjas claras inclinadas, de anchos distintos)
// sobre 'r' (el rectángulo de la ventana entera, para que sigan de un trozo de marco a otro).
void paintVistaStreaks(QPainter& p, const QRectF& r)
{
    if (!Theme::active().vista)
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const int alpha = Theme::active().dark ? 14 : 26;
    // Posición (fracción del ancho), ancho (px) y fuerza de cada veta.
    const struct {
        qreal at, width, strength;
    } streaks[] = {{0.06, 26, 0.8}, {0.12, 9, 1.0}, {0.34, 44, 0.6}, {0.41, 12, 0.9}, {0.63, 30, 0.7}, {0.71, 8, 1.0}, {0.9, 36, 0.6}};
    const qreal slant = r.height() * 0.9;
    for (const auto& s : streaks) {
        const qreal x = r.left() + r.width() * s.at;
        QPolygonF band{QPointF(x, r.top()), QPointF(x + s.width, r.top()), QPointF(x + s.width - slant, r.bottom()),
                       QPointF(x - slant, r.bottom())};
        QLinearGradient g(QPointF(x, r.top()), QPointF(x + s.width, r.top()));
        const QColor c(255, 255, 255, int(alpha * s.strength));
        g.setColorAt(0, QColor(255, 255, 255, 0));
        g.setColorAt(0.5, c);
        g.setColorAt(1, QColor(255, 255, 255, 0));
        p.setBrush(g);
        p.drawPolygon(band);
    }
    p.restore();
}

// Los símbolos de Vista: más pequeños y finos que los de Windows 7, blancos con un contorno oscuro
// de un píxel (minimizar, una barra baja; maximizar, una ventana con el borde de arriba grueso;
// restaurar, dos; cerrar, una X).
void paintGlyphVista(QPainter& p, const QRect& box, int which, bool maximized)
{
    p.save();
    const int cx = box.left() + box.width() / 2, cy = box.top() + box.height() / 2;
    QPainterPath g;
    g.setFillRule(Qt::OddEvenFill);
    auto ring = [](const QRectF& outer, qreal top) {
        QPainterPath r;
        r.addRect(outer);
        QPainterPath hole;
        hole.addRect(outer.adjusted(1, top, -1, -1));
        return r.subtracted(hole);
    };
    bool smooth = false;
    if (which == 0) {
        g.addRect(QRectF(cx - 4, cy + 1, 8, 2));
    } else if (which == 1) {
        if (maximized) {
            const QRectF front(cx - 5, cy - 1, 8, 6);
            QPainterPath frontFill;
            frontFill.addRect(front);
            g = ring(QRectF(cx - 2, cy - 4, 8, 6), 2).subtracted(frontFill).united(ring(front, 2));
        } else {
            g = ring(QRectF(cx - 5, cy - 4, 10, 8), 2);
        }
    } else {
        smooth = true;
        QPainterPath x;
        x.moveTo(cx - 3.5, cy - 3);
        x.lineTo(cx + 3.5, cy + 4);
        x.moveTo(cx + 3.5, cy - 3);
        x.lineTo(cx - 3.5, cy + 4);
        QPainterPathStroker stroker;
        stroker.setWidth(2.0);
        stroker.setCapStyle(Qt::FlatCap);
        g = stroker.createStroke(x).simplified();
    }
    p.setRenderHint(QPainter::Antialiasing, smooth);
    p.setPen(QPen(QColor(0, 0, 0, 0x9c), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(g);
    p.fillPath(g, Qt::white);
    p.restore();
}

void paintGlass7(QPainter& p, const QRect& box, int which, bool maximized, bool hot, bool down, bool active, bool roundLeft,
                 bool roundRight, bool roundTop = false, bool vista = false)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(box);
    constexpr qreal rad = 5;
    QPainterPath shape;
    // Suelto (el de cerrar de las ventanas flotantes): con las cuatro esquinas redondeadas.
    if (roundTop) {
        roundLeft = roundRight = false;
        shape.addRoundedRect(r, 3, 3);
    } else {
        shape.moveTo(r.topLeft());
        shape.lineTo(r.topRight());
        if (roundRight) {
            shape.lineTo(r.right(), r.bottom() - rad);
            shape.arcTo(QRectF(r.right() - 2 * rad, r.bottom() - 2 * rad, 2 * rad, 2 * rad), 0, -90);
        } else {
            shape.lineTo(r.bottomRight());
        }
        if (roundLeft) {
            shape.lineTo(r.left() + rad, r.bottom());
            shape.arcTo(QRectF(r.left(), r.bottom() - 2 * rad, 2 * rad, 2 * rad), 270, -90);
        } else {
            shape.lineTo(r.bottomLeft());
        }
        shape.closeSubpath();
    }
    p.setClipPath(shape);
    // Vista: cerrar es de cristal como los demás hasta que se pasa por encima (rojo solo así).
    const bool close = which == 2 && (!vista || hot || down);
    // El fondo del grupo: un velo blanco sobre la barra. En Vista, sin pasar por encima, apenas (el
    // botón es del mismo cristal que el marco, algo más oscuro, no blanco).
    const bool vistaIdle = vista && !hot && !down;
    p.fillRect(r, vistaIdle ? QColor(0, 0, 0, 0x14) : QColor(255, 255, 255, 0x33));
    auto vertical = [&r](std::initializer_list<std::pair<qreal, QColor>> stops) {
        QLinearGradient g(r.topLeft(), r.bottomLeft());
        for (const auto& [at, c] : stops)
            g.setColorAt(at, c);
        return g;
    };
    // Dos colores partidos por la mitad, como los linear-gradient(a 50%, b 0) de 7.css.
    auto halves = [&](const QColor& top, const QColor& bottom) {
        return vertical({{0, top}, {0.5, top}, {0.5001, bottom}, {1, bottom}});
    };
    auto glow = [&](const QPointF& center, qreal radius, const QColor& c, qreal from = 0, qreal to = 0.65) {
        QRadialGradient g(center, radius);
        g.setColorAt(from, c);
        g.setColorAt(to, QColor(c.red(), c.green(), c.blue(), 0));
        p.fillRect(r, g);
    };
    auto edges = [&](int alpha) {
        // Las orillas de cerrar algo más oscuras.
        glow(QPointF(r.left() - r.width() * 0.6, r.center().y()), r.width(), QColor(0, 0, 0, alpha), 0.1, 0.5);
        glow(QPointF(r.right() + r.width() * 0.6, r.center().y()), r.width(), QColor(0, 0, 0, alpha), 0.1, 0.5);
    };
    const QLinearGradient sheen = vertical({{0, QColor(255, 255, 255, 0x80)},
                                            {0.45, QColor(255, 255, 255, 0x4d)},
                                            {0.5, QColor(0, 0, 0, 0x1a)},
                                            {0.75, QColor(0, 0, 0, 0x1a)},
                                            {1, QColor(255, 255, 255, 0x80)}});
    if (active || hot || down) {
        if (close) {
            if (down) {
                p.fillRect(r, halves(QColor(0xb6, 0x75, 0x62), QColor(0x7d, 0x0d, 0x01)));
                edges(255);
                glow(QPointF(r.center().x(), r.bottom() + r.height() * 0.7), r.height() * 1.4, QColor(0xdc, 0xc0, 0x3f), 0.1, 0.6);
            } else if (hot) {
                p.fillRect(r, halves(QColor(0xee, 0x6d, 0x56), QColor(0xd4, 0x28, 0x09)));
                edges(0xaa);
                glow(QPointF(r.center().x(), r.bottom() + r.height() * 0.7), r.height() * 1.4, QColor(0xf4, 0xe6, 0x76), 0.1, 0.6);
            } else {
                p.fillRect(r, halves(QColor(0xcf, 0x79, 0x6a), QColor(0xd5, 0x4f, 0x36)));
                edges(0x77);
            }
            p.fillRect(r, sheen);
        } else if (down) {
            p.fillRect(r, halves(QColor(0x86, 0xa7, 0xbc), QColor(0x09, 0x27, 0x47)));
            glow(QPointF(r.center().x(), r.bottom()), r.height() * 1.2, QColor(0x0b, 0xfd, 0xfa));
        } else if (hot) {
            p.fillRect(r, halves(QColor(0xb6, 0xd9, 0xee), QColor(0x1a, 0x6c, 0xa1)));
            glow(QPointF(r.center().x(), r.bottom()), r.height() * 1.2, QColor(0x2a, 0xce, 0xda));
        } else if (vistaIdle) {
            // Vista: un brillo suave arriba y la mitad de abajo algo más oscura.
            p.fillRect(r, vertical({{0, QColor(255, 255, 255, 0x48)},
                                    {0.45, QColor(255, 255, 255, 0x1c)},
                                    {0.5, QColor(0, 0, 0, 0x1e)},
                                    {0.8, QColor(0, 0, 0, 0x14)},
                                    {1, QColor(255, 255, 255, 0x30)}}));
        } else {
            p.fillRect(r, sheen);
        }
    }
    // Brillo interior y bordes: los separadores y el contorno del grupo (sin el de arriba).
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, vistaIdle ? (active ? 0x60 : 0x30) : active ? 0xaa : 0x55), 1));
    if (roundTop)
        p.drawRoundedRect(r.adjusted(1.5, 1.5, -1.5, -1.5), 2, 2);
    else
        p.drawRect(r.adjusted(1.5, 0.5, -1.5, -1.5));
    p.setClipping(false);
    const QColor line = active ? QColor(0, 0, 0, 0xb3) : QColor(0, 0, 0, 0x4d);
    if (roundTop) {
        p.setPen(QPen(line, 1));
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(roundTop ? Qt::NoPen : QPen(line));
    if (roundLeft)
        p.drawLine(box.topLeft(), QPoint(box.left(), box.bottom() - int(rad)));
    p.drawLine(box.topRight(), QPoint(box.right(), box.bottom() - (roundRight ? int(rad) : 0)));
    p.drawLine(QPoint(box.left() + (roundLeft ? int(rad) : 0), box.bottom()), QPoint(box.right() - (roundRight ? int(rad) : 0), box.bottom()));
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(roundTop ? Qt::NoPen : QPen(line, 1));
    if (roundRight)
        p.drawArc(QRectF(box.right() - 2 * rad + 0.5, box.bottom() - 2 * rad + 0.5, 2 * rad, 2 * rad), 0, -90 * 16);
    if (roundLeft)
        p.drawArc(QRectF(box.left() + 0.5, box.bottom() - 2 * rad + 0.5, 2 * rad, 2 * rad), 180 * 16, 90 * 16);
    p.setOpacity(active || hot ? 1.0 : 0.85);
    // Vista: sus símbolos, más pequeños.
    if (vista) {
        paintGlyphVista(p, box, which, maximized);
        p.restore();
        return;
    }
    // El dibujo de 7.css, centrado (el de minimizar, abajo).
    const QImage g = glyph7(which, maximized);
    const int x = box.left() + (box.width() - g.width()) / 2;
    const int y = which == 0 ? box.top() + box.height() * 10 / 19 : box.top() + (box.height() - g.height()) / 2;
    p.drawImage(QPoint(x, y), g);
    p.restore();
}

// --- Windows XP ------------------------------------------------------------------------------

// Los de Luna: cuadrados con las esquinas redondeadas y borde blanco, azules (cerrar, naranja
// rojizo) en degradado, con el dibujo blanco y grueso.
void paintLuna(QPainter& p, const QRect& box, int which, bool maximized, bool hot, bool down, bool active)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool close = which == 2;
    QColor light = close ? QColor(0xf0, 0x9a, 0x7c) : QColor(0x8c, 0xb6, 0xfb);
    QColor base = close ? QColor(0xd9, 0x4a, 0x24) : QColor(0x2f, 0x66, 0xe0);
    QColor dark = close ? QColor(0xb5, 0x2d, 0x0e) : QColor(0x16, 0x45, 0xbe);
    if (hot && !down) {
        light = light.lighter(112), base = base.lighter(118), dark = dark.lighter(118);
    } else if (down) {
        light = base.darker(110), base = dark, dark = dark.darker(115);
    }
    if (!active && !hot) {
        // Inactiva: más clara y apagada, como las de Luna sin foco.
        light = QColor(0xc4, 0xd3, 0xf5), base = close ? QColor(0xe3, 0xa5, 0x92) : QColor(0x9d, 0xb6, 0xed);
        dark = close ? QColor(0xd2, 0x8c, 0x78) : QColor(0x86, 0xa2, 0xe1);
    }
    QRadialGradient g(r.topLeft() + QPointF(r.width() * 0.35, r.height() * 0.3), r.width() * 0.95);
    g.setColorAt(0, light);
    g.setColorAt(0.55, base);
    g.setColorAt(1, dark);
    p.setPen(QPen(QColor(255, 255, 255, 230), 1));
    p.setBrush(g);
    p.drawRoundedRect(r, 3, 3);
    p.setRenderHint(QPainter::Antialiasing, false);
    const QRect in = box.adjusted(5, 5, -5, -5);
    const QColor ink(Qt::white);
    switch (which) {
    case 0: p.fillRect(QRect(in.left(), in.bottom() - 2, std::max(5, in.width() * 2 / 3), 3), ink); break;
    case 1: {
        if (maximized) {
            const QRect back(in.left() + 3, in.top(), in.width() - 3, in.height() - 3);
            const QRect front(in.left(), in.top() + 3, in.width() - 3, in.height() - 3);
            p.fillRect(QRect(back.left(), back.top(), back.width(), 2), ink);
            p.fillRect(QRect(back.right(), back.top(), 1, back.height()), ink);
            p.fillRect(QRect(front.left(), front.top(), front.width(), 3), ink);
            p.fillRect(QRect(front.left(), front.top(), 1, front.height()), ink);
            p.fillRect(QRect(front.right(), front.top(), 1, front.height()), ink);
            p.fillRect(QRect(front.left(), front.bottom(), front.width(), 1), ink);
        } else {
            p.fillRect(QRect(in.left(), in.top(), in.width(), 3), ink);
            p.fillRect(QRect(in.left(), in.top(), 1, in.height()), ink);
            p.fillRect(QRect(in.right(), in.top(), 1, in.height()), ink);
            p.fillRect(QRect(in.left(), in.bottom(), in.width(), 1), ink);
        }
        break;
    }
    default: {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(ink, 2.2, Qt::SolidLine, Qt::SquareCap));
        const QRectF x = QRectF(in).adjusted(1, 1, -1, -1);
        p.drawLine(x.topLeft(), x.bottomRight());
        p.drawLine(x.bottomLeft(), x.topRight());
        break;
    }
    }
    p.restore();
}

#ifdef KAINT_HAVE_KWINDOWSHADOW
// La sombra la dibuja el gestor de ventanas (KWin), como la de las ventanas con decoración: ocho
// piezas de una imagen con un difuminado alrededor de un punto. Igual por los cuatro lados: con
// la sombra desplazada, KWin dejaba una franja vacía bajo la ventana.
// 'rounded': la ventana con las esquinas redondeadas. Las esquinas de la sombra entran entonces en la
// ventana (KWin las pone debajo) y siguen la curva: antes la sombra era la de una ventana cuadrada y,
// fuera de la curva, quedaba un hueco sin ella que hacía ver la esquina cortada. Dentro de la forma
// de la ventana no hay sombra (se vería a través del cristal).
KWindowShadow* makeShadow(QObject* parent, bool rounded)
{
    constexpr int kSize = 18;
    const int r = rounded ? kRadius : 0;
    // La fila y la columna del medio (las de los lados de la sombra) y el tamaño de la imagen: la
    // ventana de muestra va de kSize a side - kSize, con la curva de las esquinas.
    const int c = kSize + r;
    const int side = 2 * c + 1;
    QImage img(side, side, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    const double center = c + 0.5;
    const double half = r + 0.5;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            // Cuánto se aleja el centro del píxel de la ventana de muestra (negativo dentro).
            const double qx = std::abs(x + 0.5 - center) - (half - r);
            const double qy = std::abs(y + 0.5 - center) - (half - r);
            const double outside = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) + std::min(std::max(qx, qy), 0.0) - r;
            const double d = std::max(0.0, outside);
            const double t = std::clamp(1 - d / (kSize - 1), 0.0, 1.0);
            // El borde, suavizado: medio píxel dentro, nada.
            const double edge = std::clamp(outside + 0.5, 0.0, 1.0);
            img.setPixel(x, y, qPremultiply(qRgba(0, 0, 0, int(110 * t * t * edge))));
        }
    auto tile = [&img](int x, int y, int w, int h) {
        auto t = KWindowShadowTile::Ptr::create();
        t->setImage(img.copy(x, y, w, h));
        return t;
    };
    auto* shadow = new KWindowShadow(parent);
    shadow->setTopLeftTile(tile(0, 0, c, c));
    shadow->setTopTile(tile(c, 0, 1, kSize));
    shadow->setTopRightTile(tile(c + 1, 0, c, c));
    shadow->setLeftTile(tile(0, c, kSize, 1));
    shadow->setRightTile(tile(side - kSize, c, kSize, 1));
    shadow->setBottomLeftTile(tile(0, c + 1, c, c));
    shadow->setBottomTile(tile(c, side - kSize, 1, kSize));
    shadow->setBottomRightTile(tile(c + 1, c + 1, c, c));
    shadow->setPadding(QMargins(kSize, kSize, kSize, kSize));
    return shadow;
}
#endif

#ifdef Q_OS_WIN
// Windows: la ventana con el marco de Kaint sigue siendo una ventana normal para Windows (su sombra,
// Aero Snap, las animaciones de minimizar y maximizar, minimizarla desde la barra de tareas y su
// menú), pero sin la barra de título ni los bordes del sistema: WM_NCCALCSIZE deja toda la ventana
// para su contenido, como espera Qt con una ventana sin marco (Qt::FramelessWindowHint).
bool handleNativeMessage(QWidget* window, const MSG* msg, qintptr* result);

// Si Qt cree otra cosa que Windows (maximizada o no) después de mover la ventana, se le corrige: lo
// que Windows hace con la ventana (restaurarla al arrastrar su barra, Aero Snap) no siempre le llega.
void syncWindowState(QWidget* window)
{
    if (!window->testAttribute(Qt::WA_WState_Created) || window->isFullScreen() || window->isMinimized())
        return;
    const bool zoomed = IsZoomed(reinterpret_cast<HWND>(window->winId()));
    if (zoomed != window->isMaximized())
        window->setWindowState(zoomed ? window->windowState() | Qt::WindowMaximized : window->windowState() & ~Qt::WindowMaximized);
}

class NativeFrame : public QAbstractNativeEventFilter {
public:
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override
    {
        if (type != "windows_generic_MSG")
            return false;
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_EXITSIZEMOVE) {
            QWidget* w = QWidget::find(WId(msg->hwnd));
            if (w && w->isWindow() && isDecorated(w)) {
                QPointer<QWidget> window(w);
                QTimer::singleShot(0, w, [window] {
                    if (window)
                        syncWindowState(window);
                });
            }
            return false;
        }
        if (msg->message != WM_NCCALCSIZE && msg->message != WM_NCACTIVATE && msg->message != WM_NCHITTEST)
            return false;
        QWidget* w = QWidget::find(WId(msg->hwnd));
        if (!w || !w->isWindow() || !isDecorated(w))
            return false;
        return handleNativeMessage(w, msg, result);
    }
};

// Windows 11 redondea las esquinas él mismo (DWMWA_WINDOW_CORNER_PREFERENCE); Windows 10 no sabe:
// allí las recorta Kaint con la región de la ventana.
bool isWindows11()
{
    static const bool eleven = QOperatingSystemVersion::current() >= QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 22000);
    return eleven;
}

void applyNativeFrame(QWidget* window)
{
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    // El borde de cambiar el tamaño (que Windows ya no dibuja) trae la sombra y Aero Snap; en la
    // principal, también minimizar y maximizar. Sin WS_CAPTION: con él, Qt contaría una barra de
    // título que no hay.
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR wanted = WS_THICKFRAME | WS_SYSMENU;
    if (window->inherits("QMainWindow"))
        wanted |= WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    // Los diálogos que cambian de tamaño se maximizan con un doble clic en el título (lo hace
    // Windows, que ahora sabe dónde está la barra de título: WM_NCHITTEST).
    else if (window->minimumSize() != window->maximumSize())
        wanted |= WS_MAXIMIZEBOX;
    if ((style & wanted) != wanted) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, style | wanted);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    // La sombra de Windows: el marco del sistema extendido un píxel dentro (lo tapa el contenido).
    const MARGINS shadow{1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd, &shadow);
    // Windows 11: esquinas redondeadas con la recreación de Windows 11 y rectas con la de Windows 10
    // (DWMWA_WINDOW_CORNER_PREFERENCE; Windows 10 no lo conoce y no hace nada).
    const DWORD corners = g_winRound ? 2 : 1;
    DwmSetWindowAttribute(hwnd, 33, &corners, sizeof corners);
}

// Maximizada en otra pantalla, Windows deja la ventana más grande que el área de trabajo (lo que
// ocuparía el borde que ya no tiene): lo que sobresale por cada lado, en píxeles de la ventana.
QMargins maximizedOverhang(QWidget* window)
{
    if (!window->testAttribute(Qt::WA_WState_Created))
        return {};
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    if (!IsZoomed(hwnd))
        return {};
    RECT r;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    if (!GetWindowRect(hwnd, &r) || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return {};
    const qreal ratio = window->devicePixelRatioF();
    const qreal dpr = ratio > 0 ? ratio : 1.0;
    auto px = [dpr](LONG v) { return v > 0 ? int(std::ceil(v / dpr)) : 0; };
    return QMargins(px(monitor.rcWork.left - r.left), px(monitor.rcWork.top - r.top), px(r.right - monitor.rcWork.right),
                    px(r.bottom - monitor.rcWork.bottom));
}
#endif

// Lo de detrás de una ventana translúcida, difuminado como el cristal de Aero: en Windows 10 y 11
// con el «acento» de la composición de ventanas (lo que usa la barra de tareas) y en KDE Plasma con
// el difuminado de KWin. Donde no se puede, solo translúcido. 'on' falso lo quita; 'region' (en KDE),
// dónde: vacía, toda la ventana (con las esquinas redondeadas, solo lo de dentro de la curva).
void enableBlurBehind(QWidget* window, bool on = true, const QRegion& region = QRegion())
{
#ifdef Q_OS_WIN
    struct AccentPolicy {
        int state;
        int flags;
        DWORD color;
        int animation;
    };
    struct CompositionData {
        int attribute;
        void* data;
        SIZE_T size;
    };
    using SetCompositionAttribute = BOOL(WINAPI*)(HWND, CompositionData*);
    static const auto set = reinterpret_cast<SetCompositionAttribute>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute")));
    Q_UNUSED(region);
    if (!set)
        return;
    AccentPolicy accent{on ? 3 /* ACCENT_ENABLE_BLURBEHIND */ : 0 /* ACCENT_DISABLED */, 0, 0, 0};
    CompositionData data{19 /* WCA_ACCENT_POLICY */, &accent, sizeof accent};
    set(reinterpret_cast<HWND>(window->winId()), &data);
#elif defined(KAINT_HAVE_KWINDOWSHADOW)
    if (QWindow* handle = window->windowHandle())
        KWindowEffects::enableBlurBehind(handle, on, region);
#else
    Q_UNUSED(window);
    Q_UNUSED(on);
    Q_UNUSED(region);
#endif
}

// Esquinas redondeadas que pone Kaint: las de Linux (ventana translúcida) o, en Windows 10, la
// región de la ventana (Windows 11 las redondea él solo).
bool ownCorners()
{
    // Windows 8 no tenía esquinas redondeadas (con ellas, su marco quedaba con bordes blancos).
    if (Theme::active().metro && !Theme::active().classic)
        return false;
#ifdef Q_OS_WIN
    return g_winRound && !isWindows11();
#else
    return g_rounded;
#endif
}

// El marco de una ventana: pinta el borde y (en los diálogos) la barra de título, y se ocupa de
// moverla, de cambiarle el tamaño desde los bordes y del botón de cerrar. La ventana es opaca: la
// sombra, si el escritorio la ofrece (KWin), la pone él.
class Frame : public QObject {
public:
    Frame(QWidget* window, bool titleBar, bool glass = false)
        : QObject(window)
        , m_window(window)
        , m_titleBar(titleBar)
        , m_glass(glass)
    {
        setObjectName(QStringLiteral("kaintWindowFrame"));
        window->setMouseTracking(true);
        // Un filtro de toda la aplicación: recibe los eventos de la ventana y los de lo que tiene
        // dentro (los bordes también se agarran encima de las barras y los paneles que llegan
        // hasta ellos).
        qApp->installEventFilter(this);
        updateMargins();
        connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
            updateMargins();
            // (La principal con Windows 7 o Vista: el cristal translúcido viene y va con el tema.)
            syncBlur();
            m_window->update();
        });
#ifdef KAINT_HAVE_KWINDOWSHADOW
        m_shadowRounded = rounded();
        m_shadow = makeShadow(this, m_shadowRounded);
#endif
    }

    ~Frame() override { restoreCursor(); }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (edgeFilter(watched, event))
            return true;
        // Las barras de la ventana que cambian de sitio o de tamaño se vuelven a recortar.
        if (g_rounded && watched != m_window && (event->type() == QEvent::Resize || event->type() == QEvent::Move)
            && watched->isWidgetType() && static_cast<QWidget*>(watched)->parentWidget() == m_window)
            maskChild(static_cast<QWidget*>(watched));
        if (watched != m_window)
            return false;
        switch (event->type()) {
        case QEvent::Paint:
            paint();
            break;
        case QEvent::Show:
            installShadow();
            break;
        case QEvent::Hide:
#ifdef KAINT_HAVE_KWINDOWSHADOW
            m_shadow->destroy();
#endif
            break;
        case QEvent::WindowStateChange:
#ifdef Q_OS_WIN
            // Qt vuelve a poner sus estilos al salir de pantalla completa (antes de mostrarse, al
            // abrirse maximizada, aún no hay ventana: los pone el Show).
            if (m_window->testAttribute(Qt::WA_WState_Created))
                applyNativeFrame(m_window);
            // Windows termina de colocar la ventana (maximizada o no) después de avisar del cambio:
            // los márgenes y las esquinas se vuelven a mirar entonces.
            QTimer::singleShot(0, this, [this] { refresh(); });
#endif
            updateMargins();
            updateMask();
            syncShape();
            m_window->update();
            break;
        case QEvent::Resize:
            updateMask();
            syncShape();
#ifdef Q_OS_WIN
            // Lo que sobresale al maximizar se sabe cuando ya tiene su tamaño.
            updateMargins();
#endif
            break;
        case QEvent::ActivationChange:
        case QEvent::WindowTitleChange:
        case QEvent::WindowIconChange:
            // La principal con Windows 7: el cristal de todo el marco cambia con el foco. Con Windows 8
            // también (sobre todo Aero Lite, gris azulado inactiva): solo se repintaba la barra de
            // título y los lados y el borde de abajo se quedaban del color de antes (1.3.2). (Con
            // la línea suave de dentro, que va pegada al contenido.)
            if (mainAero() || metro())
                m_window->update(QRegion(m_window->rect()) - QRegion(clientRect().adjusted(1, 1, -1, -1)));
            else
                m_window->update(QRect(0, 0, m_window->width(), titleRect().bottom() + 2));
            break;
        case QEvent::MouseMove:
            if (m_moving) {
                // Sin el gestor de ventanas (Android): la ventana sigue al dedo, sin salirse de la
                // pantalla (la barra de título siempre a la vista).
                const QPoint global = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
                QPoint to = global - m_moveOffset;
                if (const QScreen* screen = m_window->screen()) {
                    const QRect area = screen->availableGeometry();
                    to.setX(std::clamp(to.x(), area.left() - m_window->width() + 60, area.right() - 60));
                    to.setY(std::clamp(to.y(), area.top(), area.bottom() - titleRect().bottom()));
                }
                m_window->move(to);
                return true;
            }
            setHover(closeRect().contains(static_cast<QMouseEvent*>(event)->position().toPoint()));
            break;
        case QEvent::Leave:
            setHover(false);
            restoreCursor();
            break;
        case QEvent::MouseButtonPress:
            return mousePress(static_cast<QMouseEvent*>(event));
        case QEvent::MouseButtonRelease: {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && m_moving) {
                m_moving = false;
                return true;
            }
            if (me->button() == Qt::LeftButton && m_pressed) {
                m_pressed = false;
                m_window->update(closeRect());
                if (closeRect().contains(me->position().toPoint()))
                    m_window->close();
                return true;
            }
            break;
        }
        case QEvent::MouseButtonDblClick: {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && titleRect().contains(me->position().toPoint())
                && !closeRect().contains(me->position().toPoint()) && resizable()) {
                toggleMaximized(m_window);
                return true;
            }
            break;
        }
        default:
            break;
        }
        return false;
    }

    // Lo que depende del estado y de las opciones (al cambiarlas en Configuración).
    void refresh()
    {
        updateMargins();
        updateMask();
        syncShape();
        m_window->update();
    }

#ifdef Q_OS_WIN
    // WM_NCHITTEST: qué hay en 'pos' (en coordenadas de la ventana) para Windows. Los bordes y la
    // barra de título los maneja él (cambiar el tamaño, mover, Aero Snap, el doble clic que maximiza
    // o restaura y el menú de la ventana con el clic derecho); el resto es de Kaint.
    LRESULT hitTest(const QPoint& pos) const
    {
        const Qt::Edges e = edgesAt(pos);
        if (e == (Qt::LeftEdge | Qt::TopEdge))
            return HTTOPLEFT;
        if (e == (Qt::RightEdge | Qt::TopEdge))
            return HTTOPRIGHT;
        if (e == (Qt::LeftEdge | Qt::BottomEdge))
            return HTBOTTOMLEFT;
        if (e == (Qt::RightEdge | Qt::BottomEdge))
            return HTBOTTOMRIGHT;
        if (e & Qt::LeftEdge)
            return HTLEFT;
        if (e & Qt::RightEdge)
            return HTRIGHT;
        if (e & Qt::TopEdge)
            return HTTOP;
        if (e & Qt::BottomEdge)
            return HTBOTTOM;
        // A pantalla completa, Windows movería la ventana sin salir de ella (y Kaint seguiría
        // creyéndola a pantalla completa): la barra la maneja Kaint (watchCaption).
        if (m_window->isFullScreen())
            return HTCLIENT;
        if (m_titleBar)
            return titleRect().contains(pos) && !closeRect().contains(pos) ? HTCAPTION : HTCLIENT;
        // La ventana principal: su fila del título y los huecos de la franja de los menús.
        const QWidget* child = m_window->childAt(pos);
        return child && child->property("kaintCaption").toBool() ? HTCAPTION : HTCLIENT;
    }
#endif

private:
    void installShadow()
    {
#ifdef Q_OS_WIN
        applyNativeFrame(m_window);
#endif
        syncBlur(true);
#ifdef KAINT_HAVE_KWINDOWSHADOW
        if (!m_window->windowHandle())
            return;
        // La sombra con la forma de ahora (con o sin las esquinas redondeadas).
        const bool round = rounded();
        if (round != m_shadowRounded) {
            delete m_shadow;
            m_shadow = makeShadow(this, round);
            m_shadowRounded = round;
        } else if (m_shadow->isCreated()) {
            m_shadow->destroy();
        }
        m_shadow->setWindow(m_window->windowHandle());
        m_shadow->create();
#endif
    }

    // Lo que sigue a la forma de la ventana (al maximizarla o restaurarla, al cambiarle el tamaño):
    // la sombra de KWin y el difuminado de detrás del cristal.
    void syncShape()
    {
#ifdef KAINT_HAVE_KWINDOWSHADOW
        if (rounded() != m_shadowRounded && m_window->isVisible()) {
            installShadow();
            return;
        }
#endif
        syncBlur();
    }

    // El difuminado de lo de detrás del cristal: el de los diálogos con transparencia y, con Windows
    // 7 y Vista, el de la principal (lo pone y lo quita al cambiar de tema). En KDE, solo dentro de la
    // curva de las esquinas: lo de fuera se veía difuminado, como una esquina cuadrada detrás.
    void syncBlur(bool force = false)
    {
        const bool on = m_glass || mainGlass();
        if (!on && !m_blurred)
            return;
        QRegion region;
#ifndef Q_OS_WIN
        if (on && rounded())
            region = roundedRegion();
#endif
        if (!force && on == m_blurred && region == m_blurRegion)
            return;
        if (!m_window->testAttribute(Qt::WA_WState_Created) || !m_window->windowHandle())
            return;
        enableBlurBehind(m_window, on, region);
        m_blurred = on;
        m_blurRegion = region;
    }

    // Los diálogos con el tema Windows 7: el marco de cristal de Aero (como las ventanas flotantes).
    bool aero() const
    {
        return m_titleBar && Theme::active().win7 && !classic();
    }

    // La ventana principal con el tema Windows 7: su marco es de cristal y su fila de la barra de
    // título (CaptionTitle y CaptionButtons, sin fondo) lo deja ver, como en Windows 7.
    bool mainAero() const
    {
        return !m_titleBar && aeroTitle();
    }

    // Y con «Habilitar transparencia»: su cristal (la fila de la barra de título y los bordes) deja
    // ver lo de detrás, como el de los diálogos.
    bool mainGlass() const
    {
        return !m_titleBar && WindowFrame::mainGlass(m_window);
    }

    int border() const
    {
        return aero() ? kAeroBorder : mainAero() ? kMainAeroBorder : borderWidth();
    }

    // Lo de la principal que no es cristal: lo que hay bajo la fila de la barra de título.
    QRect clientRect() const
    {
        return m_window->contentsRect().adjusted(0, CaptionButtons::rowHeight(m_window), 0, 0);
    }

    QRect titleRect() const
    {
        if (!m_titleBar)
            return {};
        const int b = border();
        // Windows 7: la barra empieza en el borde de arriba (los botones cuelgan de él).
        if (aero())
            return QRect(b, 1, m_window->width() - 2 * b, kTitleAero);
        // Windows 8: también desde el contorno de arriba (cerrar cuelga de él), hasta la línea del
        // contenido.
        if (metro())
            return QRect(b, 1, m_window->width() - 2 * b, kTitleMetro);
        return QRect(b, b, m_window->width() - 2 * b, classic() ? kTitle98 : luna() ? kTitleXP : kTitle);
    }

    QRect closeRect() const
    {
        const QRect t = titleRect();
        if (t.isEmpty())
            return {};
        return buttonRects(t, true).value(2);
    }

    // Windows 11 en modo ventana: las esquinas redondeadas (lo de fuera no se pinta ni recibe clics).
    bool rounded() const
    {
        if (!ownCorners() || m_window->isMaximized() || m_window->isFullScreen())
            return false;
#ifndef Q_OS_WIN
        // Una ventana creada opaca no puede dejar las esquinas transparentes (saldrían negras).
        if (const QWindow* handle = m_window->windowHandle(); handle && handle->handle() && !handle->format().hasAlpha())
            return false;
#endif
        return true;
    }

    QRegion roundedRegion() const
    {
        QPainterPath path;
        path.addRoundedRect(QRectF(m_window->rect()), kRadius, kRadius);
        return QRegion(path.toFillPolygon().toPolygon());
    }

    void updateMask()
    {
        if (!ownCorners() && !m_masked)
            return;
        if (!rounded()) {
            if (m_masked)
                m_window->clearMask();
            m_masked = false;
            for (QWidget* child : m_window->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
                if (child->property("kaintCornerMask").toBool()) {
                    child->clearMask();
                    child->setProperty("kaintCornerMask", false);
                }
            return;
        }
        // La ventana (para los clics; en Windows es la región de la ventana, que recorta también lo
        // de dentro) y, como en Wayland el compositor no recorta la ventana con su máscara, también
        // las barras que llegan a las esquinas: lo de fuera de la curva queda sin pintar
        // (transparente).
        m_window->setMask(roundedRegion());
        m_masked = true;
#ifndef Q_OS_WIN
        for (QWidget* child : m_window->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            maskChild(child);
#endif
    }

    // Una barra o panel de la ventana que llega a una esquina: recortada por la curva.
    void maskChild(QWidget* child)
    {
        if (child->isWindow())
            return;
        const QRect g = child->geometry();
        const QRect w = m_window->rect();
        const bool corner = (g.left() < w.left() + kRadius || g.right() > w.right() - kRadius)
                            && (g.top() < w.top() + kRadius || g.bottom() > w.bottom() - kRadius);
        if (!rounded() || !corner) {
            if (child->property("kaintCornerMask").toBool()) {
                child->clearMask();
                child->setProperty("kaintCornerMask", false);
            }
            return;
        }
        child->setMask(insideRegion().translated(-g.topLeft()) & QRegion(child->rect()));
        child->setProperty("kaintCornerMask", true);
    }

    // Lo que pueden pintar las barras que llegan a las esquinas: la ventana sin lo de fuera de la curva
    // ni su contorno (y, en la principal con Windows 7, la línea blanca de dentro). Antes se recortaban
    // con la curva de fuera y tapaban el contorno suavizado, que se veía cortado en las esquinas.
    QRegion insideRegion() const
    {
        // De cada píxel de una esquina, su punta más alejada del centro de la curva tiene que quedar
        // dentro del borde de dentro del contorno.
        const double limit = kRadius - 0.5 - (mainAero() ? 1 : 0);
        const double c = kRadius + 0.5;
        const QRect w = m_window->rect();
        QRegion cut;
        for (int y = 0; y <= kRadius; ++y) {
            const double dy = std::max(std::abs(y - c), std::abs(y + 1 - c));
            int x = 0;
            for (; x <= kRadius; ++x) {
                const double dx = std::max(std::abs(x - c), std::abs(x + 1 - c));
                if (dx * dx + dy * dy <= limit * limit)
                    break;
            }
            if (x == 0)
                continue;
            cut += QRect(w.left(), w.top() + y, x, 1);
            cut += QRect(w.right() + 1 - x, w.top() + y, x, 1);
            cut += QRect(w.left(), w.bottom() - y, x, 1);
            cut += QRect(w.right() + 1 - x, w.bottom() - y, x, 1);
        }
        return QRegion(w) - cut;
    }

    bool resizable() const
    {
        return m_window->minimumSize() != m_window->maximumSize() && !m_window->isFullScreen();
    }

    void updateMargins()
    {
        const int b = border();
        QMargins extra;
#ifdef Q_OS_WIN
        extra = maximizedOverhang(m_window);
#endif
        if (aero() || (m_titleBar && metro())) {
            m_window->setContentsMargins(QMargins(b, titleRect().bottom() + 2, b, b) + extra);
            return;
        }
        // Windows 8: la fila de la barra de título empieza bajo el contorno de arriba (cerrar cuelga
        // de él) y es del color del marco; maximizada, sin marco.
        if (!m_titleBar && metro()) {
            m_window->setContentsMargins((isMaximized(m_window) ? QMargins() : QMargins(b, 1, b, b)) + extra);
            return;
        }
        // Windows 7: los botones cuelgan del borde de arriba y, maximizada, no hay marco.
        if (mainAero()) {
            m_window->setContentsMargins((isMaximized(m_window) ? QMargins() : QMargins(b, 1, b, b)) + extra);
            return;
        }
        m_window->setContentsMargins(QMargins(b, b + (m_titleBar ? (classic() ? kTitle98 + 1 : luna() ? kTitleXP : kTitle) : 0), b, b)
                                     + extra);
    }

    // 7.css: el cristal (un azul con brillos), el contorno oscuro con otro blanco por dentro y el
    // contenido en su recuadro. 'shape': el contorno de la ventana (redondeado en Windows 11).
    void paintAero(QPainter& p, const QPainterPath& shape, bool active)
    {
        const QRectF r = shape.boundingRect();
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        // El azul del cristal de las ventanas flotantes; con «Habilitar transparencia», translúcido
        // sobre lo que haya detrás (la ventana lo es), y si no sobre un fondo claro. Con el tema
        // oscuro, ahumado. Sin el foco, más apagado.
        // (El color de las ventanas del tema: el de Windows 7 o el propio del personalizado.)
        p.fillPath(shape, Theme::glassColor(m_glass, active));
        QLinearGradient across(r.topLeft(), r.topRight());
        across.setColorAt(0, QColor(255, 255, 255, 102));
        across.setColorAt(0.5, QColor(0, 0, 0, 26));
        across.setColorAt(1, QColor(255, 255, 255, 51));
        p.fillPath(shape, across);
        // El brillo (7.css) a lo largo de al menos 320 px: en las ventanas bajas y anchas (Herramientas en
        // una fila) caía sobre la cabecera, una franja blanca que se cortaba de golpe; así queda por
        // debajo de la cabecera, como en las ventanas altas.
        QLinearGradient shine(r.topLeft(), QPointF(r.left(), r.top() + std::max<qreal>(r.height(), 320)));
        shine.setColorAt(0, Qt::transparent);
        shine.setColorAt(0.2, Qt::transparent);
        shine.setColorAt(0.4, QColor(255, 255, 255, 179));
        shine.setColorAt(0.41, Qt::transparent);
        shine.setColorAt(1, Qt::transparent);
        p.fillPath(shape, shine);
        p.setClipPath(shape);
        paintVistaStreaks(p, r);
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(0, 0, 0, active ? 179 : 110), 1));
        p.drawPath(shape);
        p.setPen(QPen(QColor(255, 255, 255, 170), 1));
        const qreal inner = rounded() ? kRadius - 1 : 0;
        p.drawRoundedRect(r.adjusted(1, 1, -1, -1), inner, inner);
        p.setRenderHint(QPainter::Antialiasing, false);
        const QRect body = m_window->contentsRect();
        p.fillRect(body, m_window->palette().color(QPalette::Window));
        p.setPen(QColor(255, 255, 255, 153));
        p.drawRect(body.adjusted(-2, -2, 1, 1));
        p.setPen(QColor(0, 0, 0, active ? 179 : 110));
        p.drawRect(body.adjusted(-1, -1, 0, 0));
        p.restore();
    }

    // Los bordes desde los que se cambia el tamaño: una franja de unos píxeles por dentro y las
    // esquinas algo más largas. 'pos', en coordenadas de la ventana.
    Qt::Edges edgesAt(const QPoint& pos) const
    {
#ifdef KAINT_ANDROID
        // Con el dedo no se cambia el tamaño desde el borde (Android no sabe hacerlo y un toque cerca
        // del borde se quedaba sin hacer nada).
        Q_UNUSED(pos);
        return {};
#endif
        if (!resizable() || m_window->isMaximized())
            return {};
        // Encima de los botones de la ventana no se cambia el tamaño (en Windows, un clic en su parte
        // de arriba o en el borde de cerrar empezaba a cambiar el tamaño en vez de pulsar el botón).
        if (closeRect().contains(pos))
            return {};
        if (const QWidget* child = m_window->childAt(pos); child && dynamic_cast<const CaptionButtons*>(child))
            return {};
        const QRect f = m_window->rect();
        constexpr int corner = 16;
        Qt::Edges e;
        if (pos.x() < f.left() + kGrab)
            e |= Qt::LeftEdge;
        else if (pos.x() > f.right() - kGrab)
            e |= Qt::RightEdge;
        if (pos.y() < f.top() + kGrab)
            e |= Qt::TopEdge;
        else if (pos.y() > f.bottom() - kGrab)
            e |= Qt::BottomEdge;
        if (e & (Qt::LeftEdge | Qt::RightEdge)) {
            if (pos.y() < f.top() + corner)
                e |= Qt::TopEdge;
            else if (pos.y() > f.bottom() - corner)
                e |= Qt::BottomEdge;
        }
        if (e & (Qt::TopEdge | Qt::BottomEdge)) {
            if (pos.x() < f.left() + corner)
                e |= Qt::LeftEdge;
            else if (pos.x() > f.right() - corner)
                e |= Qt::RightEdge;
        }
        return e;
    }

    static Qt::CursorShape cursorFor(Qt::Edges e)
    {
        if (e == (Qt::LeftEdge | Qt::TopEdge) || e == (Qt::RightEdge | Qt::BottomEdge))
            return Qt::SizeFDiagCursor;
        if (e == (Qt::RightEdge | Qt::TopEdge) || e == (Qt::LeftEdge | Qt::BottomEdge))
            return Qt::SizeBDiagCursor;
        return e & (Qt::LeftEdge | Qt::RightEdge) ? Qt::SizeHorCursor : Qt::SizeVerCursor;
    }

    void restoreCursor()
    {
        if (m_cursorSet) {
            QGuiApplication::restoreOverrideCursor();
            m_cursorSet = false;
        }
    }

    // Movimientos y clics de toda la ventana (también encima de sus barras): cerca del borde, el
    // cursor de cambiar el tamaño y, al pulsar, se cambia.
    bool edgeFilter(QObject* watched, QEvent* event)
    {
        const QEvent::Type type = event->type();
        if ((type != QEvent::MouseMove && type != QEvent::MouseButtonPress) || !watched->isWidgetType())
            return false;
        auto* w = static_cast<QWidget*>(watched);
        if (w->window() != m_window)
            return false;
        auto* me = static_cast<QMouseEvent*>(event);
        if (type == QEvent::MouseMove && me->buttons() != Qt::NoButton)
            return false;
        const QPoint pos = m_window->mapFromGlobal(me->globalPosition().toPoint());
        const Qt::Edges edges = edgesAt(pos);
        if (type == QEvent::MouseMove) {
            if (edges) {
                const Qt::CursorShape shape = cursorFor(edges);
                if (!m_cursorSet)
                    QGuiApplication::setOverrideCursor(shape);
                else if (QGuiApplication::overrideCursor()->shape() != shape)
                    QGuiApplication::changeOverrideCursor(shape);
                m_cursorSet = true;
            } else {
                restoreCursor();
            }
            return false;
        }
        if (edges && me->button() == Qt::LeftButton && m_window->windowHandle()) {
            restoreCursor();
            m_window->windowHandle()->startSystemResize(edges);
            return true;
        }
        return false;
    }

    void setHover(bool on)
    {
        if (on == m_hover)
            return;
        m_hover = on;
        m_window->update(closeRect());
    }

    bool mousePress(QMouseEvent* e)
    {
        if (e->button() != Qt::LeftButton)
            return false;
        const QPoint pos = e->position().toPoint();
        if (closeRect().contains(pos)) {
            m_pressed = true;
            m_window->update(closeRect());
            return true;
        }
        if (titleRect().contains(pos) && m_window->windowHandle()) {
            // Donde el sistema no sabe mover ventanas (Android), se mueve a mano.
            if (!m_window->windowHandle()->startSystemMove()) {
                m_moving = true;
                m_moveOffset = e->globalPosition().toPoint() - m_window->pos();
            }
            return true;
        }
        return false;
    }

    void paint()
    {
        QPainter p(m_window);
        const bool active = m_window->isActiveWindow();
        const QRect f = m_window->rect();
        if (m_glass && aero()) {
            // Windows 7 con transparencia: el cristal sobre lo que haya detrás de la ventana.
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(f, Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            QPainterPath path;
            if (rounded())
                path.addRoundedRect(QRectF(f).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
            else
                path.addRect(QRectF(f).adjusted(0.5, 0.5, -0.5, -0.5));
            paintAero(p, path, active);
        } else if (mainGlass()) {
            // La principal con Windows 7 o Vista y transparencia: el cristal del marco sobre lo que
            // haya detrás (lo de dentro, opaco).
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(f, Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            QPainterPath path;
            if (rounded())
                path.addRoundedRect(QRectF(f).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
            else
                path.addRect(QRectF(f).adjusted(0.5, 0.5, -0.5, -0.5));
            paintMainAero(p, path, active, true);
        } else if (rounded()) {
            // Windows 11: el fondo y el borde siguen las esquinas redondeadas.
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(f, Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.setRenderHint(QPainter::Antialiasing);
            QPainterPath path;
            path.addRoundedRect(QRectF(f).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
            p.fillPath(path, m_window->palette().color(QPalette::Window));
            if (aero()) {
                paintAero(p, path, active);
            } else if (mainAero()) {
                paintMainAero(p, path, active);
            } else if (m_titleBar) {
                p.save();
                p.setClipPath(path);
                if (luna())
                    paintTitleXP(p, titleRect().adjusted(-1, -1, 1, 0), active);
                else if (macOldTitle())
                    paintMacOldTitle(p, titleRect().adjusted(-1, -1, 1, 0));
                else
                    p.fillRect(titleRect().adjusted(-1, -1, 1, 0), classic() ? QColor() : titleColor());
                p.restore();
            }
            if (!aero() && !mainAero()) {
                p.setPen(borderColor());
                p.drawPath(path);
            }
            p.setRenderHint(QPainter::Antialiasing, false);
        } else {
            p.fillRect(f, m_window->palette().color(QPalette::Window));
            if (aero() || mainAero()) {
                QPainterPath path;
                path.addRect(QRectF(f).adjusted(0.5, 0.5, -0.5, -0.5));
                aero() ? paintAero(p, path, active) : paintMainAero(p, path, active);
            } else if (classic()) {
                bevel98(p, f, true);
            } else if (luna()) {
                frameXP(p, f, active);
            } else if (metro()) {
                // Windows 8: todo el marco del color de las ventanas (más apagado inactiva), con una
                // línea más oscura por fuera.
                // (La principal, siempre del color de su franja de arriba: al apagarse solo el marco,
                // los lados no coincidían con la barra de título.)
                QColor color = titleColor();
                if (aeroLite()) {
                    // Aero Lite: inactiva, también la principal (su barra de título se apaga con ella).
                    color = aeroLiteColor(active);
                } else if (!active && m_titleBar) {
                    const QColor w = m_window->palette().color(QPalette::Window);
                    color = QColor((color.red() * 55 + w.red() * 45) / 100, (color.green() * 55 + w.green() * 45) / 100,
                                   (color.blue() * 55 + w.blue() * 45) / 100);
                }
                // (Maximizada no hay marco: pintarlo dejaba franjas del color de las ventanas bajo lo
                // que no pinta su fondo, como la esquina «px» de las reglas.)
                const int b = isMaximized(m_window) && !m_titleBar ? 0 : border();
                if (b > 0) {
                    p.fillRect(QRect(f.left(), f.top(), f.width(), b), color);
                    p.fillRect(QRect(f.left(), f.bottom() - b + 1, f.width(), b), color);
                    p.fillRect(QRect(f.left(), f.top(), b, f.height()), color);
                    p.fillRect(QRect(f.right() - b + 1, f.top(), b, f.height()), color);
                    p.setPen(aeroLite() ? aeroLiteOutline(active) : borderColor());
                    p.drawRect(f.adjusted(0, 0, -1, -1));
                }
                // Y otra línea, más suave, alrededor del contenido (bajo la barra de título).
                if (!isMaximized(m_window)) {
                    const QRect client = m_titleBar ? m_window->contentsRect() : clientRect();
                    p.setPen(aeroLite() ? color.darker(112) : color.darker(118));
                    p.drawRect(client.adjusted(-1, -1, 0, 0));
                }
            } else if (!isMaximized(m_window)) {
                // El contorno fino, solo en modo ventana: maximizada o a pantalla completa (con el
                // estilo de Paint.NET, oscuro o claro) quedaba una línea en los bordes de la pantalla.
                p.setPen(borderColor());
                p.drawRect(f.adjusted(0, 0, -1, -1));
            }
        }
        if (!m_titleBar)
            return;
        const QRect t = titleRect();
        const QRect close = closeRect();
        const bool left = g_left;
        int x = (left ? close.right() + 1 : t.left()) + (classic() ? 2 : luna() ? 5 : 8);
        if (classic())
            paintTitle98(p, t, active);
        else if (luna() && !rounded())
            paintTitleXP(p, t, active);
        else if (!rounded() && !aero() && macOldTitle())
            paintMacOldTitle(p, t);
        else if (!rounded() && !aero())
            p.fillRect(t, aeroLite() ? aeroLiteColor(active) : titleColor());
        // El icono solo si el diálogo tiene el suyo (si no, Windows tampoco lo muestra).
        if (m_window->testAttribute(Qt::WA_SetWindowIcon)) {
            m_window->windowIcon().paint(&p, QRect(x, t.top() + (t.height() - 16) / 2, 16, 16));
            x += 16 + (classic() || luna() ? 3 : 7);
        }
        paintButton(p, close, 2, false, m_hover, m_pressed && m_hover, active, m_hover, true);
        // Como en Paint.NET, el título largo se corta con «…».
        const int end = left ? t.right() - 6 : close.left() - 6;
        const QRect text(x, t.top(), end - x, t.height());
        QFont font = m_window->font();
        font.setBold(classic() || luna());
        p.setFont(font);
        const QString title = p.fontMetrics().elidedText(m_window->windowTitle(), Qt::ElideRight, std::max(0, text.width()));
        // Windows 7: el título con el halo de Aero sobre el cristal.
        if (aero()) {
            paintAeroTitleText(p, text, title, active);
            return;
        }
        p.setPen(titleTextColor(active));
        // Windows 8 centra el título.
        // Windows 8 centra el título en toda la barra (no en lo que queda tras el icono), sin pisar
        // el icono ni el botón de cerrar.
        if (metro()) {
            const int w = p.fontMetrics().horizontalAdvance(title);
            const int x = std::clamp(t.center().x() - w / 2, text.left(), std::max(text.left(), text.right() - w));
            p.drawText(QRect(x, text.top(), w + 1, text.height()), Qt::AlignVCenter | Qt::AlignLeft, title);
            return;
        }
        p.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, title);
    }

    // La ventana principal con Windows 7: el cristal de 7.css en todo el marco (la fila de la barra de
    // título lo deja ver), con el brillo de la barra de título, el contorno oscuro con otro blanco
    // por dentro y el borde del contenido. Maximizada, solo la barra.
    // 'translucent': con transparencia, el cristal del marco translúcido (lo de dentro, que tapan las
    // barras y los paneles, sigue opaco).
    void paintMainAero(QPainter& p, const QPainterPath& shape, bool active, bool translucent = false)
    {
        const QRectF r = shape.boundingRect();
        const bool dark = Theme::active().dark;
        const bool framed = !isMaximized(m_window);
        const QRect client = clientRect();
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const auto glass = [&](const QColor& base) {
            p.fillPath(shape, base);
            QLinearGradient across(r.topLeft(), r.topRight());
            across.setColorAt(0, QColor(255, 255, 255, 102));
            across.setColorAt(0.5, QColor(0, 0, 0, 26));
            across.setColorAt(1, QColor(255, 255, 255, 51));
            p.fillPath(shape, across);
            // El brillo de la barra de título: más claro arriba, hasta la mitad.
            QLinearGradient shine(QPointF(0, r.top()), QPointF(0, client.top()));
            shine.setColorAt(0, QColor(255, 255, 255, dark ? 45 : 110));
            shine.setColorAt(0.48, QColor(255, 255, 255, dark ? 20 : 50));
            shine.setColorAt(0.5, QColor(255, 255, 255, 0));
            shine.setColorAt(1, QColor(255, 255, 255, 0));
            p.fillPath(shape, shine);
            p.save();
            p.setClipPath(shape, Qt::IntersectClip);
            paintVistaStreaks(p, r);
            p.restore();
        };
        if (translucent) {
            p.save();
            p.setClipRegion(QRegion(client));
            glass(Theme::glassColor(false, active));
            p.setClipRegion(QRegion(r.toAlignedRect()) - QRegion(client));
            glass(Theme::glassColor(true, active));
            p.restore();
        } else {
            glass(Theme::glassColor(false, active));
        }
        const QColor outline(0, 0, 0, active ? 179 : 110);
        if (framed) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(outline, 1));
            p.drawPath(shape);
            p.setPen(QPen(QColor(255, 255, 255, 170), 1));
            const qreal inner = rounded() ? kRadius - 1 : 0;
            p.drawRoundedRect(r.adjusted(1, 1, -1, -1), inner, inner);
        }
        // El borde del contenido (bajo la barra de título): blanco y, por dentro, oscuro.
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setBrush(Qt::NoBrush);
        p.setPen(QColor(255, 255, 255, 153));
        p.drawRect(client.adjusted(-2, -2, 1, 1));
        p.setPen(outline);
        p.drawRect(client.adjusted(-1, -1, 0, 0));
        p.restore();
    }

    QWidget* m_window;
    bool m_titleBar;
    // Ventana translúcida para el cristal de Windows 7 («Habilitar transparencia»).
    bool m_glass = false;
    bool m_hover = false;
    bool m_pressed = false;
    bool m_cursorSet = false;
    // Moviéndola a mano (sin startSystemMove) y dónde se agarró.
    bool m_moving = false;
    QPoint m_moveOffset;
    bool m_masked = false;
    // El difuminado de detrás puesto y dónde (syncBlur).
    bool m_blurred = false;
    QRegion m_blurRegion;
#ifdef KAINT_HAVE_KWINDOWSHADOW
    KWindowShadow* m_shadow = nullptr;
    bool m_shadowRounded = false;
#endif
};

Frame* frameOf(const QWidget* window)
{
    return static_cast<Frame*>(window->findChild<QObject*>(QStringLiteral("kaintWindowFrame"), Qt::FindDirectChildrenOnly));
}

#ifdef Q_OS_WIN

bool handleNativeMessage(QWidget* window, const MSG* msg, qintptr* result)
{
    switch (msg->message) {
    case WM_NCCALCSIZE:
        // Toda la ventana para el contenido (sin barra de título ni bordes del sistema).
        *result = 0;
        return true;
    case WM_NCACTIVATE:
        // Sin repintar el marco del sistema (lParam -1): al activarse otra ventana (al abrir
        // Configuración, por ejemplo) Windows dibujaba un instante su borde, blanco, encima.
        *result = DefWindowProcW(msg->hwnd, WM_NCACTIVATE, msg->wParam, -1);
        return true;
    case WM_NCHITTEST: {
        const Frame* frame = frameOf(window);
        if (!frame)
            return false;
        POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(msg->hwnd, &pt);
        // (Sin redondear la escala hacia arriba: con la interfaz por debajo del 100 % —Tamaño de la
        // interfaz, 67 % o menos— es menor que 1, y con 1 Windows creía que el puntero estaba sobre la
        // barra de título y los botones de la ventana no se podían pulsar.)
        const qreal ratio = window->devicePixelRatioF();
        const qreal dpr = ratio > 0 ? ratio : 1.0;
        *result = frame->hitTest(QPoint(int(std::floor(pt.x / dpr)), int(std::floor(pt.y / dpr))));
        return true;
    }
    default:
        return false;
    }
}
#endif

// Los diálogos (también los de Qt: avisos, preguntas, progreso...) se preparan cuando reciben su
// título, antes de crearse su ventana: después ya no se puede quitar la decoración del sistema.
class Installer : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() != QEvent::WindowTitleChange || !watched->isWidgetType())
            return false;
        auto* w = static_cast<QWidget*>(watched);
        if (w->isWindow() && w->windowType() == Qt::Dialog && !w->testAttribute(Qt::WA_WState_Created)
            && !(w->windowFlags() & Qt::FramelessWindowHint) && Theme::current() != Theme::Scheme::Kde)
            decorate(w, true);
        return false;
    }
};

} // namespace

void setEnabled(bool on)
{
#if defined(Q_OS_MACOS)
    on = false;
#endif
    if (on == g_enabled)
        return;
    g_enabled = on;
#ifdef Q_OS_WIN
    static NativeFrame* native = nullptr;
    if (on && !native && qApp) {
        native = new NativeFrame;
        qApp->installNativeEventFilter(native);
    }
#endif
    static Installer* installer = nullptr;
    if (on && !installer && qApp) {
        installer = new Installer(qApp);
        qApp->installEventFilter(installer);
    } else if (!on && installer) {
        qApp->removeEventFilter(installer);
        delete installer;
        installer = nullptr;
    }
}

bool enabled()
{
    return g_enabled;
}

void decorate(QWidget* window, bool titleBar)
{
    if (!g_enabled || !window || isDecorated(window))
        return;
    window->setProperty("kaintWindowFrame", true);
    window->setWindowFlags(window->windowFlags() | Qt::FramelessWindowHint);
    // Windows 7 y Vista con «Habilitar transparencia»: el cristal del marco deja ver lo de detrás. En
    // los diálogos, todo el marco; en la principal, la fila de la barra de título y los bordes (lo de
    // dentro sigue opaco; MainWindow::keepOpaque la deja translúcida mientras haga falta).
    const bool glass = Theme::aeroTransparency() && !classic();
    // Windows 11: las esquinas redondeadas necesitan el fondo translúcido (se pinta todo menos ellas).
    // En Linux, siempre: así se pueden redondear después sin volver a abrir Kaint.
    if (g_rounded || glass || liveCorners())
        window->setAttribute(Qt::WA_TranslucentBackground);
    new Frame(window, titleBar, titleBar && glass);
}

void setButtons(Buttons style)
{
    g_buttons = style;
}

Buttons buttons()
{
    return g_buttons;
}

void setAutoFallback(Buttons style)
{
    g_autoFallback = style == Buttons::Auto ? Buttons::Windows10 : style;
}

Buttons effectiveButtons()
{
    // Automáticos: con los temas Windows 98 (y 98 ALT), XP y 7, sus botones. Los demás estilos se
    // respetan con cualquier tema (antes «Windows 10» hacía de automático y con el tema Windows 7
    // no se podían elegir los de Windows 10).
    if (g_buttons != Buttons::Auto)
        return g_buttons;
    if (classic())
        return Buttons::Windows98;
    if (Theme::active().win7)
        return Theme::active().vista ? Buttons::WindowsVista : Buttons::Windows7;
    if (Theme::active().xp)
        return Buttons::WindowsXP;
    if (metro())
        return Buttons::Windows8;
    if (desktopStyle() == QLatin1String("cachyos"))
        return Buttons::CachyOS;
    if (desktopStyle() == QLatin1String("macos"))
        return Buttons::MacOS;
    // Los de PhotoCraft y Rust: sin botones propios (los de Windows 11, finos).
    if (desktopStyle() == QLatin1String("artcraft") || desktopStyle() == QLatin1String("rust"))
        return Buttons::Windows11;
    if (!desktopStyle().isEmpty())
        return Buttons::Gnome;
    return g_autoFallback;
}

int g_titleAlignment = 0;

void setTitleAlignment(int alignment)
{
    g_titleAlignment = std::clamp(alignment, 0, 2);
}

int titleAlignment()
{
    return g_titleAlignment;
}

TitleOverlap g_titleOverlap = TitleOverlap::MoveAside;

void setTitleOverlap(TitleOverlap overlap)
{
    g_titleOverlap = overlap;
}

TitleOverlap titleOverlap()
{
    return g_titleOverlap;
}

void setButtonsOnLeft(bool on)
{
    g_left = on;
}

bool buttonsOnLeft()
{
    return g_left;
}

void setRoundedCorners(bool on)
{
#ifdef Q_OS_WIN
    // En Windows las redondea el propio Windows 11 (sin ventanas translúcidas).
    g_winRound = on;
    on = false;
#elif defined(Q_OS_MACOS)
    on = false;
#endif
    g_rounded = on;
}

bool roundedCorners()
{
    return g_rounded;
}

bool liveCorners()
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS) || defined(KAINT_ANDROID)
    return false;
#else
    return g_enabled;
#endif
}

void refreshAll()
{
    for (QWidget* w : QApplication::topLevelWidgets())
        if (isDecorated(w)) {
#ifdef Q_OS_WIN
            if (w->testAttribute(Qt::WA_WState_Created))
                applyNativeFrame(w);
#endif
            // Las esquinas (la región de la ventana en Windows 10; en Linux lo transparente, la
            // sombra y el difuminado) cambian al momento.
            if (Frame* frame = frameOf(w))
                frame->refresh();
            w->update();
            for (QWidget* child : w->findChildren<QWidget*>())
                if (dynamic_cast<CaptionButtons*>(child) || dynamic_cast<CaptionTitle*>(child)) {
                    child->updateGeometry();
                    child->update();
                }
        }
}

bool isMaximized(const QWidget* window)
{
    if (window->isFullScreen())
        return true;
#ifdef Q_OS_WIN
    if (window->testAttribute(Qt::WA_WState_Created))
        return IsZoomed(reinterpret_cast<HWND>(window->winId()));
#endif
    return window->isMaximized();
}

void toggleMaximized(QWidget* window)
{
    if (window->isFullScreen()) {
        window->setWindowState(window->windowState() & ~Qt::WindowFullScreen);
        return;
    }
#ifdef Q_OS_WIN
    // Con lo que diga Windows, como el doble clic en la barra de título o Win+↑: Qt puede creerla
    // aún maximizada después de que Windows la restaurara al arrastrarla, y entonces su
    // showMaximized() no hacía nada. El WM_SIZE que sigue pone a Qt al día.
    if (window->testAttribute(Qt::WA_WState_Created)) {
        const auto hwnd = reinterpret_cast<HWND>(window->winId());
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        return;
    }
#endif
    window->isMaximized() ? window->showNormal() : window->showMaximized();
}

namespace {

// Arrastrar la barra de título a pantalla completa: al pasar del umbral de arrastre sale de ella y
// la ventana, con su tamaño normal, queda bajo el puntero en la misma proporción, y sigue moviéndose
// con el gestor de ventanas.
class CaptionDrag : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (!watched->isWidgetType())
            return false;
        QWidget* window = static_cast<QWidget*>(watched)->window();
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() != Qt::LeftButton || !window->isFullScreen())
                return false;
            m_pressed = true;
            m_press = me->globalPosition().toPoint();
            return true;
        }
        case QEvent::MouseMove: {
            if (!m_pressed)
                return false;
            auto* me = static_cast<QMouseEvent*>(event);
            const QPoint now = me->globalPosition().toPoint();
            if (!(me->buttons() & Qt::LeftButton)) {
                m_pressed = false;
                return false;
            }
            if ((now - m_press).manhattanLength() < QApplication::startDragDistance())
                return true;
            m_pressed = false;
            leaveFullScreen(window, now);
            return true;
        }
        case QEvent::MouseButtonRelease:
            if (!m_pressed)
                return false;
            m_pressed = false;
            return true;
        case QEvent::MouseButtonDblClick:
            if (static_cast<QMouseEvent*>(event)->button() != Qt::LeftButton || !window->isFullScreen())
                return false;
            m_pressed = false;
            toggleMaximized(window);
            return true;
        default: return false;
        }
    }

private:
    void leaveFullScreen(QWidget* window, const QPoint& cursor)
    {
        const QRect full = window->geometry();
        const double fx = full.width() > 0 ? std::clamp(double(m_press.x() - full.x()) / full.width(), 0.0, 1.0) : 0.5;
        const int dy = m_press.y() - full.y();
        const QSize normal = window->normalGeometry().size();
        window->setWindowState(window->windowState() & ~(Qt::WindowFullScreen | Qt::WindowMaximized));
        if (normal.isValid() && !normal.isEmpty())
            window->move(cursor.x() - int(std::lround(fx * normal.width())), cursor.y() - dy);
        if (window->windowHandle())
            window->windowHandle()->startSystemMove();
    }

    bool m_pressed = false;
    QPoint m_press;
};

} // namespace

void watchCaption(QWidget* caption)
{
    if (!caption || caption->property("kaintCaptionDrag").toBool())
        return;
    caption->setProperty("kaintCaptionDrag", true);
    caption->installEventFilter(new CaptionDrag(caption));
}

namespace {

// Medidas de cada estilo en una fila de alto 'h': ancho de minimizar y maximizar, de cerrar, alto,
// separación entre botones, separación extra antes de cerrar, margen con el borde y si cuelgan
// de arriba (Windows 7).
struct Metrics {
    int w, closeW, h, gap, closeGap, margin;
    bool hang;
};

Metrics metricsFor(Buttons style, int h)
{
    switch (style) {
    case Buttons::Windows11:
    case Buttons::Auto:
    case Buttons::Windows10: return {kButton, kButton, h, 0, 0, 0, false};
    case Buttons::MacOS: {
        // (22 px o más: los 12 px de siempre, también en la fila baja de la ventana maximizada.)
        const int d = h >= 22 ? 12 : std::max(8, h - 6);
        return {d, d, d, 8, 0, 9, false};
    }
    case Buttons::Windows7: {
        // Las medidas de 7.css: 29 x 19 y cerrar de 48.
        const int bh = std::min(19, h - 2);
        return {29, 48, bh, 0, 0, 6, true};
    }
    case Buttons::WindowsVista: {
        // Los de Vista, más pequeños que los de Windows 7: 25 x 17 y cerrar de 43.
        const int bh = std::min(17, h - 2);
        return {25, 43, bh, 0, 0, 6, true};
    }
    case Buttons::WindowsXP: {
        const int side = std::min(21, h - 4);
        return {side, side, side, 2, 0, 4, false};
    }
    case Buttons::Windows98: return {16, 16, 14, 0, 2, 2, false};
    // Windows 8: minimizar y maximizar estrechos y cerrar rojo y ancho, colgando del borde de arriba.
    case Buttons::Windows8: return {26, 45, std::min(20, h), 0, 0, 0, true};
    // Los redondos de GNOME y compañía (24 px, con aire entre ellos).
    case Buttons::Gnome: {
        const int d = std::min(24, std::max(14, h - 6));
        return {d, d, d, 6, 0, 8, false};
    }
    // Los de CachyOS: cuadrados pequeños sin fondo, con aire entre ellos.
    case Buttons::CachyOS: {
        const int d = std::min(26, std::max(16, h - 4));
        return {d, d, d, 4, 0, 8, false};
    }
    }
    return {kButton, kButton, h, 0, 0, 0, false};
}

} // namespace

QList<QRect> buttonRects(const QRect& area, bool closeOnly)
{
    const Metrics m = metricsFor(effectiveButtons(), area.height());
    QList<QRect> rects(3);
    // A la derecha: minimizar, maximizar, cerrar; a la izquierda: cerrar, minimizar, maximizar. Los
    // de macOS, siempre rojo, amarillo y verde.
    const bool macOrder = g_left || effectiveButtons() == Buttons::MacOS;
    const QList<int> order = closeOnly ? QList<int>{2} : macOrder ? QList<int>{2, 0, 1} : QList<int>{0, 1, 2};
    const int y = m.hang ? area.top() : area.top() + (area.height() - m.h) / 2;
    if (g_left) {
        int x = area.left() + m.margin;
        for (int k = 0; k < order.size(); ++k) {
            const int i = order[k];
            const int w = i == 2 ? m.closeW : m.w;
            rects[i] = QRect(x, y, w, m.h);
            x += w + m.gap + (i == 2 ? m.closeGap : 0);
        }
    } else {
        int x = area.right() + 1 - m.margin;
        for (int k = int(order.size()) - 1; k >= 0; --k) {
            const int i = order[k];
            const int w = i == 2 ? m.closeW : m.w;
            x -= w;
            rects[i] = QRect(x, y, w, m.h);
            x -= m.gap + (i == 2 ? m.closeGap : 0);
        }
    }
    return rects;
}

int buttonsWidth(int rowHeight, bool closeOnly)
{
    const Metrics m = metricsFor(effectiveButtons(), rowHeight);
    if (closeOnly)
        return m.closeW + 2 * m.margin;
    return 2 * m.w + m.closeW + 2 * m.gap + m.closeGap + 2 * m.margin;
}

void paintButton(QPainter& p, const QRect& box, int which, bool maximized, bool hot, bool down, bool active, bool groupHot,
                 bool alone)
{
    const Buttons style = effectiveButtons();
    switch (style) {
    case Buttons::Windows98: paintButton98(p, box, which, maximized, down); return;
    case Buttons::MacOS: paintMac(p, box, which, hot, down, active, groupHot); return;
    case Buttons::WindowsXP: paintLuna(p, box, which, maximized, hot, down, active); return;
    case Buttons::Windows7:
    case Buttons::WindowsVista: {
        // Las esquinas de abajo de fuera del grupo, redondeadas.
        // Solo (el de cerrar de los diálogos), con las dos esquinas redondeadas.
        const bool first = alone || (g_left ? which == 2 : which == 0);
        const bool last = alone || (g_left ? which == 1 : which == 2);
        paintGlass7(p, box, which, maximized, hot, down, active, first, last, false, style == Buttons::WindowsVista);
        return;
    }
    case Buttons::Windows11: {
        // Rojo de cerrar de Windows 11 y un fondo muy suave en los demás.
        QColor glyph = titleTextColor(active);
        if (which == 2 && (hot || down)) {
            const QColor red = down ? QColor(0xc4, 0x2b, 0x1c, 0xe6) : QColor(0xc4, 0x2b, 0x1c);
            // Con las esquinas redondeadas, el rojo sigue la esquina de la ventana (no se sale de ella).
            if (ownCorners() && !maximized && !g_left) {
                QPainterPath shape;
                const QRectF r(box);
                const qreal d = 2.0 * kRadius;
                shape.moveTo(r.topLeft());
                shape.lineTo(r.right() + 1 - kRadius, r.top());
                shape.arcTo(QRectF(r.right() + 1 - d, r.top(), d, d), 90, -90);
                shape.lineTo(r.right() + 1, r.bottom() + 1);
                shape.lineTo(r.left(), r.bottom() + 1);
                shape.closeSubpath();
                p.save();
                p.setRenderHint(QPainter::Antialiasing);
                p.fillPath(shape, red);
                p.restore();
            } else {
                p.fillRect(box, red);
            }
            glyph = Qt::white;
        } else if (hot || down) {
            p.fillRect(box, overlay(down ? 15 : 24));
        }
        paintGlyph11(p, box, which, maximized, glyph);
        return;
    }
    case Buttons::Auto:
    case Buttons::Windows10: {
        QColor glyph = titleTextColor(active);
        if (which == 2 && (hot || down)) {
            p.fillRect(box, down ? kClosePressed : kCloseHover);
            glyph = Qt::white;
        } else if (hot || down) {
            p.fillRect(box, overlay(down ? 51 : 26));
        }
        paintGlyph(p, box, which, maximized, glyph);
        return;
    }
    case Buttons::Windows8: {
        // Cerrar, siempre rojo (más claro bajo el puntero, más oscuro al pulsarlo; apagado en una
        // ventana inactiva) con la X blanca; los demás, planos sobre el color de las ventanas.
        // (Cerrar, rojo también en las ventanas inactivas, como en Windows 8.)
        QColor glyph = titleTextColor(active);
        if (aeroLite()) {
            // Aero Lite (capturas N2 a N4): cuelgan del filo de arriba, del color del marco con un
            // contorno fino oscuro y los símbolos negros; cerrar, más ancho y en rojo apagado
            // (#C8644E; bajo el puntero, más intenso). Inactiva, los tres del gris azulado del marco.
            const QColor frame = aeroLiteColor(active);
            QColor fill = frame;
            if (which == 2 && (active || hot || down))
                fill = down ? QColor(0xa3, 0x4d, 0x39) : hot ? QColor(0xbc, 0x5c, 0x46) : QColor(0xc8, 0x64, 0x4e);
            else if (down)
                fill = frame.darker(112);
            else if (hot)
                fill = frame.lighter(108);
            p.fillRect(box, fill);
            p.save();
            p.setPen(aeroLiteOutline(active));
            // Un solo trazo entre dos botones: cada uno lleva el de su izquierda y el de abajo; el
            // último, también el de la derecha.
            const bool last = alone || (g_left ? which == 1 : which == 2);
            p.drawLine(box.topLeft(), box.bottomLeft());
            p.drawLine(box.bottomLeft(), box.bottomRight());
            if (last)
                p.drawLine(box.topRight(), box.bottomRight());
            p.restore();
            paintGlyphAeroLite(p, box.adjusted(0, 0, 0, -1), which, maximized, QColor(Qt::black));
            return;
        }
        if (which == 2) {
            const QColor red = down ? QColor(0x99, 0x3d, 0x3d) : hot ? QColor(0xe0, 0x43, 0x43) : QColor(0xc7, 0x50, 0x50);
            p.fillRect(box, red);
            glyph = Qt::white;
        } else if (hot || down) {
            p.fillRect(box, overlay(down ? 60 : 32));
        }
        paintGlyph8(p, box, which, maximized, glyph);
        return;
    }
    case Buttons::Gnome: {
        // Círculos de GNOME (Adwaita): un gris suave que se marca bajo el puntero; con Ubuntu (Yaru),
        // el de cerrar es naranja; con Mint, sin fondo hasta que se pasa por encima.
        const QString desktop = desktopStyle();
        const QColor text = titleTextColor(active);
        QColor fill = text;
        fill.setAlpha(down ? 70 : hot ? 45 : desktop == QLatin1String("mint") ? 0 : 25);
        QColor glyph = text;
        if (which == 2 && desktop == QLatin1String("yaru")) {
            fill = down ? QColor(0xc7, 0x44, 0x1a) : hot ? QColor(0xf0, 0x6a, 0x3a) : QColor(0xe9, 0x54, 0x20);
            if (!active && !hot)
                fill.setAlpha(150);
            glyph = Qt::white;
        } else if (which == 2 && desktop == QLatin1String("mint") && (hot || down)) {
            fill = Theme::active().accent;
            glyph = Qt::white;
        }
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const int d = std::min(box.width(), box.height());
        const QRectF circle(box.left() + (box.width() - d) / 2.0, box.top() + (box.height() - d) / 2.0, d, d);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawEllipse(circle);
        // Los símbolos finos de GNOME, a la mitad del círculo.
        const QPointF c = circle.center();
        const double r = d * 0.2;
        p.setPen(QPen(glyph, std::max(1.2, d / 14.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        if (which == 0) {
            p.drawLine(QPointF(c.x() - r, c.y() + r * 0.6), QPointF(c.x() + r, c.y() + r * 0.6));
        } else if (which == 1) {
            if (maximized) {
                p.drawRect(QRectF(c.x() - r, c.y() - r * 0.5, r * 1.5, r * 1.5));
                p.drawLine(QPointF(c.x() - r * 0.5, c.y() - r), QPointF(c.x() + r, c.y() - r));
                p.drawLine(QPointF(c.x() + r, c.y() - r), QPointF(c.x() + r, c.y() + r * 0.5));
            } else {
                p.drawRect(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r));
            }
        } else {
            p.drawLine(QPointF(c.x() - r, c.y() - r), QPointF(c.x() + r, c.y() + r));
            p.drawLine(QPointF(c.x() + r, c.y() - r), QPointF(c.x() - r, c.y() + r));
        }
        p.restore();
        return;
    }
    case Buttons::CachyOS: {
        // Los de CachyOS: una flecha hacia abajo (minimizar), otra hacia arriba (maximizar; con la
        // ventana maximizada, un rombo para restaurar) y una cruz, finas y sin fondo. Con el puntero
        // encima, un círculo suave detrás; cerrar, rojo.
        const QColor text = titleTextColor(active);
        QColor glyph = text;
        glyph.setAlphaF(glyph.alphaF() * 0.85);
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const int d = std::min(box.width(), box.height());
        const QRectF circle(box.left() + (box.width() - d) / 2.0, box.top() + (box.height() - d) / 2.0, d, d);
        if (hot || down) {
            QColor fill = which == 2 ? QColor(0xda, 0x44, 0x53) : text;
            fill.setAlpha(which == 2 ? (down ? 255 : 220) : (down ? 60 : 35));
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawEllipse(circle);
            if (which == 2)
                glyph = Qt::white;
        }
        const QPointF c = circle.center();
        const double r = d * 0.2;
        p.setPen(QPen(glyph, std::max(1.2, d / 15.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        if (which == 0) {
            p.drawPolyline(QPolygonF{QPointF(c.x() - r, c.y() - r * 0.45), QPointF(c.x(), c.y() + r * 0.55),
                                     QPointF(c.x() + r, c.y() - r * 0.45)});
        } else if (which == 1) {
            if (maximized)
                p.drawPolygon(QPolygonF{QPointF(c.x(), c.y() - r), QPointF(c.x() + r, c.y()), QPointF(c.x(), c.y() + r),
                                        QPointF(c.x() - r, c.y())});
            else
                p.drawPolyline(QPolygonF{QPointF(c.x() - r, c.y() + r * 0.45), QPointF(c.x(), c.y() - r * 0.55),
                                         QPointF(c.x() + r, c.y() + r * 0.45)});
        } else {
            p.drawLine(QPointF(c.x() - r, c.y() - r), QPointF(c.x() + r, c.y() + r));
            p.drawLine(QPointF(c.x() + r, c.y() - r), QPointF(c.x() - r, c.y() + r));
        }
        p.restore();
        return;
    }
    }
}

bool isDecorated(const QWidget* window)
{
    return window && window->property("kaintWindowFrame").toBool();
}

QColor titleColor()
{
    // Aero Lite: la barra del color de las ventanas (la franja de los menús, gris claro, va aparte).
    if (aeroLite())
        return aeroLiteColor(true);
    // La de la franja de los menús (negra con los temas oscuros de Paint.NET), así la barra de
    // título y la franja se ven seguidas, como en paint.js; o el color propio de la barra superior.
    const QColor title = Theme::titleBarColor();
    return title.isValid() ? title : Theme::active().menuBar;
}

QColor titleTextColor(bool active)
{
    if (classic())
        return active ? QColor(Qt::white) : QColor(0xc0, 0xc0, 0xc0);
    if (luna())
        return active ? QColor(Qt::white) : QColor(0xd8, 0xe4, 0xf8);
    // Alto contraste: el color del texto; inactiva, el del texto deshabilitado.
    if (Theme::active().highContrast)
        return active ? Theme::active().text : Theme::active().disabledText;
    // Aero Lite: el título negro, también inactiva (sobre el gris azulado claro).
    if (aeroLite())
        return QColor(Qt::black);
    QColor c = titleColor().lightness() < 128 ? QColor(Qt::white) : QColor(Qt::black);
    // Inactiva, el título y los botones se apagan.
    if (!active)
        c.setAlphaF(0.45);
    return c;
}

QColor captionRowColor(bool active)
{
    return aeroLite() ? aeroLiteColor(active) : QColor();
}

bool classicTitle()
{
    return classic() || luna();
}

bool lunaTitle()
{
    return luna();
}

void paintClassicTitle(QPainter& p, const QRect& r, bool active)
{
    if (luna())
        paintTitleXP(p, r, active);
    else
        paintTitle98(p, r, active);
}

bool aeroTitle()
{
    const Theme::Spec s = Theme::active();
    return s.win7 && !s.classic;
}

bool mainGlass(const QWidget* window)
{
    if (!window || !aeroTitle() || !Theme::aeroTransparency() || !window->testAttribute(Qt::WA_TranslucentBackground)
        || !isDecorated(window))
        return false;
    // La ventana tiene que haberse creado translúcida: ponérselo después no cambia la de verdad (lo
    // transparente saldría negro).
    const QWindow* handle = window->windowHandle();
    return handle && handle->format().hasAlpha();
}

void paintMainGlass(QPainter& p, const QRect& r, const QWidget* widget)
{
    const QWidget* window = widget->window();
    const QPoint offset = widget->mapTo(window, QPoint(0, 0));
    const QRectF w = QRectF(window->rect()).translated(-offset);
    const bool active = window->isActiveWindow();
    const bool dark = Theme::active().dark;
    p.save();
    // Con transparencia, el cristal translúcido en lugar del que pinta el marco debajo (encima de
    // él, se oscurecía el doble).
    if (mainGlass(window)) {
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(r, Theme::glassColor(true, active));
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    } else {
        p.fillRect(r, Theme::glassColor(false, active));
    }
    // Los mismos degradados que paintMainAero, con las medidas de la ventana entera.
    QLinearGradient across(w.topLeft(), w.topRight());
    across.setColorAt(0, QColor(255, 255, 255, 102));
    across.setColorAt(0.5, QColor(0, 0, 0, 26));
    across.setColorAt(1, QColor(255, 255, 255, 51));
    p.fillRect(r, across);
    const qreal clientTop = window->contentsRect().top() + CaptionButtons::rowHeight(window) - offset.y();
    QLinearGradient shine(QPointF(0, w.top()), QPointF(0, clientTop));
    shine.setColorAt(0, QColor(255, 255, 255, dark ? 45 : 110));
    shine.setColorAt(0.48, QColor(255, 255, 255, dark ? 20 : 50));
    shine.setColorAt(0.5, QColor(255, 255, 255, 0));
    shine.setColorAt(1, QColor(255, 255, 255, 0));
    p.fillRect(r, shine);
    p.setClipRect(r);
    paintVistaStreaks(p, w);
    p.restore();
}

void paintAeroTitleText(QPainter& p, const QRect& r, const QString& text, bool active)
{
    const QColor color = titleTextColor(active);
    if (!text.isEmpty() && r.width() > 0 && r.height() > 0) {
        // El halo de Windows 7, con la forma de las letras (antes era una cápsula de capas que,
        // con el texto blanco del tema oscuro, se veía como una mancha oscura): el texto engordado
        // y difuminado detrás. Blanco y ancho detrás del texto oscuro, como el de Windows 7; con el
        // texto claro, una sombra oscura suave y ceñida, solo para que se lea sobre el cristal.
        const bool lightText = color.lightness() >= 128;
        const qreal dpr = p.device() ? std::max<qreal>(1, p.device()->devicePixelRatioF()) : 1.0;
        const int pad = lightText ? 5 : 8;
        // El halo se guarda: difuminarlo en cada repintado de la barra de título (al pasar el ratón
        // por los botones, al cambiar de imagen...) daba tirones con el tema Windows 7.
        struct HaloCache {
            QString key;
            QImage halo;
        };
        static HaloCache cache[4];
        static int nextSlot = 0;
        const QString key = QStringLiteral("%1|%2x%3|%4|%5|%6")
                                .arg(text)
                                .arg(r.width())
                                .arg(r.height())
                                .arg(p.font().toString())
                                .arg(dpr)
                                .arg(lightText);
        QImage halo;
        for (const HaloCache& c : cache)
            if (c.key == key)
                halo = c.halo;
        if (halo.isNull()) {
            const QSize size = r.size() + QSize(2 * pad, 2 * pad);
            QImage glyphs((QSizeF(size) * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
            glyphs.setDevicePixelRatio(dpr);
            glyphs.fill(Qt::transparent);
            {
                QPainter g(&glyphs);
                g.setFont(p.font());
                g.setPen(lightText ? QColor(0, 0, 0) : QColor(255, 255, 255));
                const QRect box(pad, pad, r.width(), r.height());
                // Engordado: el texto también desplazado un píxel alrededor.
                for (const QPointF& d : {QPointF(0, 0), QPointF(-1, 0), QPointF(1, 0), QPointF(0, -1), QPointF(0, 1)})
                    g.drawText(QRectF(box).translated(d), Qt::AlignVCenter | Qt::AlignLeft, text);
            }
            const std::atomic_bool cancel{false};
            halo = fx::tentBlur(glyphs, glyphs.rect(), int(std::lround((lightText ? 2.5 : 4.5) * dpr)), cancel);
            cache[nextSlot] = {key, halo};
            nextSlot = (nextSlot + 1) % 4;
        }
        if (!halo.isNull()) {
            halo.setDevicePixelRatio(dpr);
            p.save();
            p.setOpacity(lightText ? (active ? 0.7 : 0.5) : (active ? 1.0 : 0.75));
            p.drawImage(QPointF(r.left() - pad, r.top() - pad), halo);
            // El de Windows 7 es intenso: otra pasada con el texto oscuro.
            if (!lightText && active)
                p.drawImage(QPointF(r.left() - pad, r.top() - pad), halo);
            p.restore();
        }
    }
    p.setPen(color);
    p.drawText(r, Qt::AlignVCenter | Qt::AlignLeft, text);
}

namespace {
PanelClose7 g_panelClose7 = PanelClose7::Rectangle;
bool g_aeroExtended = false;
} // namespace

void setAeroExtended(bool on)
{
    g_aeroExtended = on;
}

bool aeroExtended()
{
    return g_aeroExtended;
}

void setPanelClose7(PanelClose7 shape)
{
    g_panelClose7 = shape;
}

PanelClose7 panelClose7()
{
    return g_panelClose7;
}

void paintPanelClose(QPainter& p, const QRect& box, Buttons style, bool hot, bool down)
{
    switch (style) {
    case Buttons::Windows98: paintButton98(p, box, 2, false, down); return;
    case Buttons::WindowsXP: paintLuna(p, box, 2, false, hot, down, true); return;
    // Unida al borde: sin contorno arriba y con las esquinas de abajo redondeadas; suelta (rectángulo
    // o cuadrado): con las cuatro.
    case Buttons::Windows7:
    case Buttons::WindowsVista:
        paintGlass7(p, box, 2, false, hot, down, true, true, true, g_panelClose7 != PanelClose7::Hanging,
                    style == Buttons::WindowsVista || Theme::active().vista);
        return;
    default: paintButton(p, box, 2, false, hot, down, true, hot, true); return;
    }
}

} // namespace WindowFrame

// ---------------------------------------------------------------------------

// El icono y el nombre en el centro de la ventana. No se mueven al abrir imágenes mientras las
// miniaturas no lleguen a ellos; entonces, lo que diga titleOverlap().
class CaptionTitle::Centered : public QWidget {
public:
    explicit Centered(CaptionTitle* caption)
        : QWidget(caption->parentWidget())
        , m_caption(caption)
    {
        setObjectName(QStringLiteral("CenteredTitle"));
        // El ratón es de lo que hay debajo: la fila (mover la ventana) o las miniaturas.
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();
    }

    // Lo que se añade después a la fila queda encima.
    void forgetOrder() { m_order = -1; }

    void place()
    {
        const QWidget* row = parentWidget();
        if (WindowFrame::titleAlignment() != 1 || !m_caption->isVisibleTo(row)) {
            stopFade();
            hide();
            return;
        }
        restack();
        const Spot spot = findSpot();
        // Cambia de lado: desaparece donde está y aparece en su sitio nuevo.
        if (isVisible() && Animations::enabled() && spot.side != m_side) {
            if (!m_leaving) {
                m_leaving = true;
                fade(0, 120, [this] {
                    m_leaving = false;
                    apply(findSpot());
                    fade(1, 180);
                });
            }
            return;
        }
        // (Vuelve a caber donde está antes de haberse ido.)
        if (m_leaving) {
            m_leaving = false;
            fade(1, 120);
        } else if (!m_fade) {
            m_opacity = 1;
        }
        apply(spot);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const bool active = window()->isActiveWindow();
        const bool classic = WindowFrame::classicTitle();
        const int gap = classic ? 4 : 8;
        p.setOpacity(m_opacity);
        p.setFont(titleFont());
        const QRect r = rect().adjusted(kPad, 0, -kPad, 0);
        Icons::app().paint(&p, QRect(r.left(), (r.height() - 16) / 2, 16, 16));
        const QRect text = r.adjusted(16 + gap, 0, 1, 0);
        const QString title = p.fontMetrics().elidedText(window()->windowTitle(), Qt::ElideRight, text.width());
        if (WindowFrame::aeroTitle()) {
            WindowFrame::paintAeroTitleText(p, text, title, active);
        } else {
            p.setPen(WindowFrame::titleTextColor(active));
            p.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, title);
        }
        // Encima de las miniaturas, las X de cerrarlas siguen a la vista (y se pueden pulsar).
        if (m_overStrip) {
            p.setOpacity(1);
            p.translate(-pos());
            m_caption->m_strip.paintClose(p);
        }
    }

private:
    enum class Side { Centre, Right, Left };
    struct Spot {
        Side side = Side::Centre;
        QRect rect;
    };
    // El aire a los lados del icono y el texto.
    static constexpr int kPad = 10;

    QFont titleFont() const
    {
        QFont font = m_caption->font();
        font.setBold(WindowFrame::classicTitle());
        return font;
    }

    // Sobre las miniaturas o debajo de ellas; los botones de la ventana, siempre encima.
    void restack()
    {
        const int order = int(WindowFrame::titleOverlap() == WindowFrame::TitleOverlap::Behind);
        if (m_order == order)
            return;
        m_order = order;
        if (order) {
            lower();
            return;
        }
        raise();
        for (QObject* child : parentWidget()->children())
            if (auto* buttons = dynamic_cast<CaptionButtons*>(child)) {
                buttons->raise();
                break;
            }
    }

    Spot findSpot() const
    {
        const QWidget* row = parentWidget();
        const int top = m_caption->y(), height = m_caption->height();
        // Lo que queda entre los botones de la ventana y el otro borde.
        int from = 4, to = row->width() - 4;
        for (const QObject* child : row->children())
            if (const auto* buttons = dynamic_cast<const CaptionButtons*>(child); buttons && buttons->isVisibleTo(row)) {
                if (WindowFrame::buttonsOnLeft())
                    from = buttons->geometry().right() + 5;
                else
                    to = buttons->x() - 4;
            }
        const int full = 16 + (WindowFrame::classicTitle() ? 4 : 8) + QFontMetrics(titleFont()).horizontalAdvance(window()->windowTitle())
            + 2 * kPad;
        const int middle = row->width() / 2;
        const auto at = [&](Side side, int left, int width) { return Spot{side, QRect(left, top, std::max(0, width), height)}; };
        // En el centro de la ventana, acortado si no cabe hasta los botones.
        const int centred = std::min(full, 2 * std::max(0, std::min(middle - from, to - middle)));
        const Spot centre = at(Side::Centre, middle - centred / 2, centred);
        const QRect strip = stripRect();
        if (WindowFrame::titleOverlap() != WindowFrame::TitleOverlap::MoveAside || !strip.intersects(centre.rect))
            return centre;
        // A la derecha, junto a los botones de la ventana: tampoco ahí se mueve con cada imagen nueva. Con
        // la tira llena no cabe: sobre los menús, como el título a la izquierda.
        const int right = to - strip.right() - 1, left = strip.left() - from;
        if (right >= full)
            return at(Side::Right, to - full, full);
        if (left >= full || left > right)
            return at(Side::Left, from, std::min(left, full));
        return at(Side::Right, to - right, right);
    }

    QRect stripRect() const
    {
        const QWidget* strip = m_caption->m_strip.widget;
        return strip && strip->isVisibleTo(parentWidget()) ? strip->geometry() : QRect();
    }

    void apply(const Spot& spot)
    {
        m_side = spot.side;
        m_overStrip = WindowFrame::titleOverlap() == WindowFrame::TitleOverlap::Above && stripRect().intersects(spot.rect);
        setGeometry(spot.rect);
        show();
        update();
    }

    void stopFade()
    {
        if (m_fade)
            m_fade->stop();
        m_leaving = false;
        m_opacity = 1;
    }

    void fade(qreal to, int ms, const std::function<void()>& done = {})
    {
        if (m_fade)
            m_fade->stop();
        m_fade = Animations::run(this, m_opacity, to, ms, QEasingCurve::OutCubic, [this](qreal v) {
            m_opacity = v;
            update();
        }, done);
    }

    CaptionTitle* m_caption;
    Side m_side = Side::Centre;
    int m_order = -1;
    qreal m_opacity = 1;
    bool m_leaving = false;
    QPointer<QVariantAnimation> m_fade;
    // Si está encima de alguna miniatura.
    bool m_overStrip = false;
};

CaptionTitle::CaptionTitle(QWidget* parent)
    : QWidget(parent)
{
    // En Windows es la barra de título para el propio Windows (WM_NCHITTEST): mover, Aero Snap,
    // doble clic para maximizar o restaurar y su menú con el clic derecho.
    setProperty("kaintCaption", true);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    WindowFrame::watchCaption(this);
    if (parent)
        parent->installEventFilter(this);
}

void CaptionTitle::setStrip(const Strip& strip)
{
    m_strip = strip;
    if (strip.widget)
        strip.widget->installEventFilter(this);
    if (m_centered)
        centered()->forgetOrder();
    placeCentered();
}

CaptionTitle::Centered* CaptionTitle::centered() const
{
    return static_cast<Centered*>(m_centered.data());
}

void CaptionTitle::placeCentered()
{
    if (!parentWidget())
        return;
    if (!m_centered) {
        if (WindowFrame::titleAlignment() != 1)
            return;
        m_centered = new Centered(this);
    }
    centered()->place();
}

QSize CaptionTitle::sizeHint() const
{
    return {fontMetrics().horizontalAdvance(window()->windowTitle()) + 40, CaptionButtons::rowHeight(window())};
}

QSize CaptionTitle::minimumSizeHint() const
{
    return {40, CaptionButtons::rowHeight(window())};
}

bool CaptionTitle::event(QEvent* e)
{
    // El título y el estado activo son los de la ventana.
    if (e->type() == QEvent::Polish && !m_watching) {
        window()->installEventFilter(this);
        m_watching = true;
    }
    const bool done = QWidget::event(e);
    // (Maximizada, la fila es más baja; en el modo móvil no está.)
    switch (e->type()) {
    case QEvent::Resize:
    case QEvent::Move:
    case QEvent::ShowToParent:
    case QEvent::HideToParent:
    case QEvent::FontChange:
        placeCentered();
        break;
    default:
        break;
    }
    return done;
}

bool CaptionTitle::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == window() && (e->type() == QEvent::WindowTitleChange || e->type() == QEvent::ActivationChange)) {
        refresh();
        return false;
    }
    // Al abrir o cerrar imágenes cambia lo que ocupa la tira, y con la fila, el centro de la ventana.
    if ((watched == m_strip.widget && (e->type() == QEvent::Resize || e->type() == QEvent::Move || e->type() == QEvent::ShowToParent
                                || e->type() == QEvent::HideToParent))
        || (watched == parentWidget() && e->type() == QEvent::Resize))
        placeCentered();
    return false;
}

void CaptionTitle::refresh()
{
    update();
    if (parentWidget())
        parentWidget()->update();
    placeCentered();
}

void CaptionTitle::paintEvent(QPaintEvent*)
{
    if (WindowFrame::titleAlignment() == 1)
        return; // (Centered)
    QPainter p(this);
    const bool active = window()->isActiveWindow();
    const bool classic = WindowFrame::classicTitle();
    const QRect r = rect();
    // Con los botones a la izquierda, el icono y el título van después de ellos.
    const int x0 = (WindowFrame::buttonsOnLeft() ? WindowFrame::buttonsWidth(CaptionButtons::rowHeight(window()), false) : 0) + (classic ? 3 : 8);
    const int gap = classic ? 4 : 8;
    QFont font = this->font();
    font.setBold(classic);
    p.setFont(font);
    // Configuración > Barra de título: el icono y el nombre a la izquierda o a la derecha (del espacio
    // que queda libre antes de las miniaturas).
    const int areaRight = r.width() - 4;
    const int available = std::max(0, areaRight - x0 - 16 - gap);
    const QString title = p.fontMetrics().elidedText(window()->windowTitle(), Qt::ElideRight, available);
    const int block = 16 + gap + p.fontMetrics().horizontalAdvance(title);
    int left = x0;
    if (WindowFrame::titleAlignment() == 2)
        left = std::max(x0, areaRight - block);
    Icons::app().paint(&p, QRect(left, (r.height() - 16) / 2, 16, 16));
    const QRect text = QRect(left + 16 + gap, r.top(), std::max(0, areaRight - left - 16 - gap), r.height());
    // Windows 7: sobre el cristal (lo pinta el marco), con el halo de Aero.
    if (WindowFrame::aeroTitle()) {
        WindowFrame::paintAeroTitleText(p, text, title, active);
        return;
    }
    p.setPen(WindowFrame::titleTextColor(active));
    // (El texto, siempre junto al icono; el bloque entero va donde diga titleAlignment.)
    p.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, title);
}

void CaptionTitle::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && window()->windowHandle()) {
        window()->windowHandle()->startSystemMove();
        return;
    }
    QWidget::mousePressEvent(e);
}

void CaptionTitle::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return QWidget::mouseDoubleClickEvent(e);
    WindowFrame::toggleMaximized(window());
}

// ---------------------------------------------------------------------------

CaptionButtons::CaptionButtons(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        updateGeometry();
        update();
    });
}

int CaptionButtons::rowHeight(const QWidget* window)
{
    // Windows 98: la barra de 18 px con un poco de aire; XP: 28 px; Windows 7: el cristal de 32 px.
    if (WindowFrame::lunaTitle())
        return 28;
    if (WindowFrame::classicTitle())
        return 20;
    if (WindowFrame::aeroTitle())
        return 32;
    // Windows 10 y 11: 30 px (31 con el borde de arriba) y, maximizada, 23, como las ventanas de
    // Windows. Con 32 px siempre, maximizada la fila de arriba medía 11 px más que la de Paint.NET
    // y el recuadro de la imagen actual, que sube hasta arriba, quedaba demasiado alto.
    return window && WindowFrame::isMaximized(window) ? 23 : 30;
}

QSize CaptionButtons::sizeHint() const
{
    const int row = rowHeight(window());
    return QSize(WindowFrame::buttonsWidth(row, false), row);
}

bool CaptionButtons::event(QEvent* e)
{
    if (e->type() == QEvent::Polish && !m_watching) {
        window()->installEventFilter(this);
        m_watching = true;
    }
    return QWidget::event(e);
}

bool CaptionButtons::eventFilter(QObject* watched, QEvent* e)
{
    // Maximizar pasa a restaurar al cambiar el estado; inactiva, los iconos se apagan. Al cambiar de
    // estado, ocultarse o perder el ratón (minimizar, otra ventana encima...), ninguno queda
    // resaltado ni pulsado: en Windows se quedaban así y el siguiente clic no hacía nada.
    if (watched != window())
        return false;
    switch (e->type()) {
    case QEvent::WindowStateChange:
    case QEvent::Hide:
    case QEvent::WindowDeactivate:
        resetState();
        break;
    case QEvent::ActivationChange:
    // El dibujo de maximizar o restaurar sigue al estado real de la ventana (en Windows, el del
    // sistema), que cambia con su tamaño aunque Qt no se entere.
    case QEvent::Resize:
        update();
        break;
    default:
        break;
    }
    return false;
}

void CaptionButtons::resetState()
{
    m_hover = -1;
    m_pressed = -1;
    update();
}

QRect CaptionButtons::buttonRect(int i) const
{
    return WindowFrame::buttonRects(rect(), false).value(i);
}

bool CaptionButtons::groupHot() const
{
    return m_hover >= 0 || m_pressed >= 0;
}

int CaptionButtons::buttonAt(const QPoint& pos) const
{
    for (int i = 0; i < 3; ++i)
        if (buttonRect(i).contains(pos))
            return i;
    return -1;
}

void CaptionButtons::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const bool active = window()->isActiveWindow();
    const bool maximized = WindowFrame::isMaximized(window());
    for (int i = 0; i < 3; ++i) {
        const QRect box = buttonRect(i);
        const bool hot = m_hover == i, down = m_pressed == i && hot;
        WindowFrame::paintButton(p, box, i, maximized, hot, down, active, groupHot());
    }
}

void CaptionButtons::mouseMoveEvent(QMouseEvent* e)
{
    const int b = buttonAt(e->position().toPoint());
    if (b != m_hover) {
        m_hover = b;
        update();
    }
}

void CaptionButtons::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void CaptionButtons::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_pressed = buttonAt(e->position().toPoint());
    m_hover = m_pressed;
    // Fuera de los botones (el hueco entre ellos), se arrastra la ventana (a pantalla completa no:
    // se movería sin salir de ella).
    if (m_pressed < 0) {
        if (window()->windowHandle() && !window()->isFullScreen())
            window()->windowHandle()->startSystemMove();
        return;
    }
    update();
}

void CaptionButtons::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const int b = m_pressed;
    m_pressed = -1;
    update();
    if (b < 0 || b != buttonAt(e->position().toPoint()))
        return;
    // La ventana cambia de tamaño o de estado (o pregunta antes de cerrar): el botón ya no está
    // bajo el puntero; se vuelve a resaltar en cuanto se mueva encima.
    m_hover = -1;
    QWidget* w = window();
    // Después de que Qt termine con el clic (en Windows, maximizar o minimizar dentro del evento
    // dejaba el ratón capturado por los botones).
    QTimer::singleShot(0, w, [w, b] {
        if (b == 0)
            w->showMinimized();
        else if (b == 1)
            WindowFrame::toggleMaximized(w);
        else
            w->close();
    });
}

void CaptionButtons::mouseDoubleClickEvent(QMouseEvent* e)
{
    // El segundo clic de un doble clic cuenta como uno más (maximizar y restaurar seguidos), como
    // los botones de Windows; fuera de los botones, maximiza o restaura como la barra de título.
    if (e->button() == Qt::LeftButton && buttonAt(e->position().toPoint()) < 0) {
        WindowFrame::toggleMaximized(window());
        return;
    }
    mousePressEvent(e);
}

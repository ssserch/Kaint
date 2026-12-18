#include "app/Icons.h"

#include "app/IconPacks.h"
#include "app/SystemCursors.h"

#include <QApplication>
#include <QDir>
#include <QHash>
#include <QIconEngine>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPainterPathStroker>
#include <QSettings>
#include <QtMath>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Iconos de las herramientas dibujados por código imitando los de Paint.NET (el pincel, el cubo
// de pintura, cambiar color y el degradado llevan los colores activos) y la mano, abierta y
// agarrando. Cada uno se dibuja en una rejilla de 20 px y se escala a cualquier tamaño. Los
// demás iconos son los PNG de la interfaz (PngIcons.cpp). Un paquete de iconos que traiga el
// archivo de paint.js de una herramienta la sustituye.
namespace Icons {

namespace {

constexpr int TS = 20;

// Colores activos para las partes que se tiñen (inválidos: los colores propios del icono).
QColor g_primary;
QColor g_secondary;
// Cursores con miniatura: la flecha (o la I) del tema de cursores del sistema o la de Kaint.
bool g_systemPointer = true;
CursorStyle g_cursorStyle = CursorStyle::Kaint;

QColor mix(const QColor& a, const QColor& b, qreal t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

QColor tint(const QColor& active, const QColor& fallback)
{
    if (!active.isValid())
        return fallback;
    QColor c = active.toRgb();
    c.setAlpha(255);
    return c;
}

// Borde que se distingue tanto en colores claros como en oscuros.
QColor outlineFor(const QColor& c)
{
    return c.lightnessF() < 0.25 ? mix(c, Qt::white, 0.45) : mix(c, Qt::black, 0.55);
}

void aa(QPainter& p)
{
    p.setRenderHint(QPainter::Antialiasing, true);
}

void drawBrush(QPainter& p)
{
    // Pincel en diagonal como el de Paint.NET: punta con el color principal, virola metálica y
    // mango oscuro.
    aa(p);
    const QColor paint = tint(g_primary, QColor(46, 110, 210));
    p.save();
    p.translate(2.0, 18.0);
    p.rotate(-45);
    QPainterPath bristles;
    bristles.moveTo(0, 0.9);
    bristles.cubicTo(1.4, -1.6, 4.8, -2.9, 8.2, -2.5);
    bristles.lineTo(8.2, 2.5);
    bristles.cubicTo(5.0, 2.9, 2.0, 2.4, 0, 0.9);
    QLinearGradient tipFill(0, -2.6, 0, 2.6);
    tipFill.setColorAt(0, mix(paint, Qt::white, 0.35));
    tipFill.setColorAt(1, paint);
    p.setPen(QPen(outlineFor(paint), 0.8));
    p.setBrush(tipFill);
    p.drawPath(bristles);
    QLinearGradient metal(0, -2.6, 0, 2.6);
    metal.setColorAt(0, QColor(236, 240, 245));
    metal.setColorAt(1, QColor(140, 150, 162));
    p.setPen(QPen(QColor(80, 88, 98), 0.8));
    p.setBrush(metal);
    p.drawRect(QRectF(8.2, -2.6, 3.2, 5.2));
    QPainterPath handle;
    handle.moveTo(11.4, -2.0);
    handle.lineTo(20.6, -1.2);
    handle.quadTo(22.2, 0, 20.6, 1.2);
    handle.lineTo(11.4, 2.0);
    handle.closeSubpath();
    QLinearGradient wood(0, -2.0, 0, 2.0);
    wood.setColorAt(0, QColor(112, 118, 128));
    wood.setColorAt(1, QColor(52, 56, 64));
    p.setPen(QPen(QColor(30, 32, 38), 0.8));
    p.setBrush(wood);
    p.drawPath(handle);
    p.restore();
}

void drawFill(QPainter& p)
{
    // Como el de Paint.NET: cubo gris en rombo con su asa y pintura del color principal que se
    // derrama por la izquierda.
    aa(p);
    const QColor color = tint(g_primary, QColor(40, 110, 215));
    QPainterPath paint;
    paint.moveTo(7.6, 8.4);
    paint.cubicTo(3.0, 8.0, 0.8, 11.0, 1.2, 15.0);
    paint.cubicTo(1.4, 17.4, 2.6, 18.6, 4.0, 18.6);
    paint.cubicTo(4.6, 16.0, 3.6, 13.4, 5.4, 12.0);
    paint.cubicTo(6.4, 11.2, 7.6, 11.2, 8.6, 11.4);
    paint.closeSubpath();
    QLinearGradient paintFill(0, 8, 0, 19);
    paintFill.setColorAt(0, mix(color, Qt::white, 0.3));
    paintFill.setColorAt(1, color);
    p.setPen(QPen(outlineFor(color), 0.8));
    p.setBrush(paintFill);
    p.drawPath(paint);

    // Asa en arco por encima de la boca del cubo.
    QPainterPath handle;
    handle.moveTo(8.2, 9.8);
    handle.cubicTo(6.6, 4.4, 12.2, 1.4, 15.8, 8.6);
    p.setPen(QPen(QColor(60, 64, 72), 1.1, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(handle);
    QPolygonF body{QPointF(12.6, 5.4), QPointF(18.6, 11.4), QPointF(12.6, 17.4), QPointF(6.6, 11.4)};
    QLinearGradient metal(7, 6, 18, 17);
    metal.setColorAt(0, QColor(222, 226, 232));
    metal.setColorAt(1, QColor(120, 128, 140));
    p.setPen(QPen(QColor(64, 70, 80), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(metal);
    p.drawPolygon(body);
    QPolygonF mouth{QPointF(12.6, 5.4), QPointF(15.0, 7.8), QPointF(9.0, 13.8), QPointF(6.6, 11.4)};
    p.setBrush(QColor(84, 90, 100));
    p.drawPolygon(mouth);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPolygon(QPolygonF{QPointF(11.4, 7.0), QPointF(13.0, 8.6), QPointF(8.6, 13.0), QPointF(7.0, 11.4)});
}

void drawRecolor(QPainter& p)
{
    // Como el de Paint.NET: el color secundario (arriba) pasa a ser el principal (abajo).
    aa(p);
    const QColor primary = tint(g_primary, QColor(50, 120, 220));
    const QColor secondary = tint(g_secondary, QColor(225, 80, 50));
    p.setPen(QPen(outlineFor(secondary), 0.9));
    p.setBrush(secondary);
    p.drawEllipse(QPointF(14.0, 6.0), 4.4, 4.4);
    p.setPen(QPen(outlineFor(primary), 0.9));
    p.setBrush(primary);
    p.drawEllipse(QPointF(6.0, 14.0), 4.4, 4.4);
    QPainterPath shaft;
    shaft.moveTo(13.6, 6.4);
    shaft.lineTo(8.6, 11.4);
    QPainterPathStroker stroker;
    stroker.setWidth(2.6);
    stroker.setCapStyle(Qt::FlatCap);
    QPainterPath arrow = stroker.createStroke(shaft);
    QPainterPath head;
    head.addPolygon(QPolygonF{QPointF(6.0, 14.0), QPointF(6.4, 8.6), QPointF(11.4, 13.6)});
    head.closeSubpath();
    p.setPen(QPen(QColor(40, 110, 92), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(QColor(236, 248, 244));
    p.drawPath(arrow.united(head).simplified());
}

void drawGradient(QPainter& p)
{
    // Cuadro con marco claro y degradado del color principal al secundario, como el de Paint.NET.
    aa(p);
    p.setPen(QPen(QColor(96, 102, 112), 0.8));
    p.setBrush(QColor(232, 235, 239));
    p.drawRect(QRectF(2.4, 2.4, 15.2, 15.2));
    QLinearGradient grad(4.5, 4.5, 15.5, 15.5);
    grad.setColorAt(0.0, tint(g_primary, QColor(56, 120, 230)));
    grad.setColorAt(1.0, tint(g_secondary, QColor(160, 72, 205)));
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawRect(QRectF(4.4, 4.4, 11.2, 11.2));
}

void drawPan(QPainter& p)
{
    // Mano abierta como la de Paint.NET: cuatro dedos rectos, el pulgar en diagonal a la
    // izquierda, color tostado y contorno marrón. Coordenadas en medios píxeles para que el
    // contorno quede nítido a 20 px.
    aa(p);
    QPainterPath hand;
    hand.setFillRule(Qt::WindingFill);
    hand.addRoundedRect(QRectF(5.5, 4.5, 3, 9), 1.5, 1.5);
    hand.addRoundedRect(QRectF(8.5, 2.5, 3, 11), 1.5, 1.5);
    hand.addRoundedRect(QRectF(11.5, 3.5, 3, 10), 1.5, 1.5);
    hand.addRoundedRect(QRectF(14.5, 5.5, 3, 8), 1.5, 1.5);
    hand.addRoundedRect(QRectF(5.5, 9.5, 12, 8.5), 3, 3);
    QTransform thumb;
    thumb.translate(6.4, 14.2);
    thumb.rotate(50);
    QPainterPath thumbPath;
    thumbPath.addRoundedRect(QRectF(-6, -1.6, 7.5, 3.2), 1.6, 1.6);
    hand.addPath(thumb.map(thumbPath));
    hand = hand.simplified();

    const QColor outline(110, 66, 28);
    QLinearGradient skin(0, 2, 0, 18);
    skin.setColorAt(0, QColor(246, 206, 148));
    skin.setColorAt(1, QColor(222, 160, 88));
    p.setPen(QPen(outline, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(skin);
    p.drawPath(hand);
    // Separaciones entre los dedos, desde la punta del más corto hasta la palma.
    p.setPen(QPen(outline, 1.0, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(8.5, 6), QPointF(8.5, 11));
    p.drawLine(QPointF(11.5, 5), QPointF(11.5, 11));
    p.drawLine(QPointF(14.5, 7), QPointF(14.5, 11));
}

void drawPanGrab(QPainter& p)
{
    // La misma mano agarrando, vista por el dorso: los dedos se doblan hacia dentro (solo se ven
    // los nudillos) y el pulgar queda recogido detrás, asomando por la izquierda.
    aa(p);
    const QColor outline(110, 66, 28);
    p.setPen(QPen(outline, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QTransform thumb;
    thumb.translate(6.5, 14.5);
    thumb.rotate(-60);
    QPainterPath thumbPath;
    thumbPath.addRoundedRect(QRectF(-3.5, -1.6, 6.5, 3.2), 1.6, 1.6);
    p.setBrush(QColor(226, 168, 98));
    p.drawPath(thumb.map(thumbPath));

    QPainterPath hand;
    hand.setFillRule(Qt::WindingFill);
    hand.addRoundedRect(QRectF(5.5, 7, 3, 5), 1.5, 1.5);
    hand.addRoundedRect(QRectF(8.5, 6, 3, 6), 1.5, 1.5);
    hand.addRoundedRect(QRectF(11.5, 6, 3, 6), 1.5, 1.5);
    hand.addRoundedRect(QRectF(14.5, 7, 3, 5), 1.5, 1.5);
    hand.addRoundedRect(QRectF(5.5, 8.5, 12, 9.5), 3, 3);
    hand = hand.simplified();
    QLinearGradient skin(0, 5, 0, 18);
    skin.setColorAt(0, QColor(246, 206, 148));
    skin.setColorAt(1, QColor(222, 160, 88));
    p.setBrush(skin);
    p.drawPath(hand);
    // Separaciones entre los nudillos.
    p.setPen(QPen(outline, 1.0, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(8.5, 8.5), QPointF(8.5, 10.5));
    p.drawLine(QPointF(11.5, 7.5), QPointF(11.5, 10.5));
    p.drawLine(QPointF(14.5, 8.5), QPointF(14.5, 10.5));
}

// Herramientas sin los colores activos, con los dibujos de siempre de Kaint.

void marchingAnts(QPainter& p)
{
    QPen pen(QColor(65, 75, 88), 1.2, Qt::DashLine);
    QVector<qreal> d; d << 2.5 << 1.8;
    pen.setDashPattern(d);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
}

void drawRectSelect(QPainter& p)
{
    // Rectángulo azul claro con el borde de hormigas, como en Paint.NET.
    aa(p);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(178, 215, 245));
    p.drawRect(QRectF(3, 3, 14, 14));
    marchingAnts(p);
    p.drawRect(QRectF(3, 3, 14, 14));
}

void drawEllipseSelect(QPainter& p)
{
    aa(p);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(137, 190, 233));
    p.drawEllipse(3, 3, 14, 14);
    marchingAnts(p);
    p.drawEllipse(3, 3, 14, 14);
}

void drawLasso(QPainter& p)
{
    aa(p);
    QPen rope(QColor(50, 106, 176), 1.7);
    rope.setCapStyle(Qt::RoundCap);
    p.setPen(rope);
    p.setBrush(QColor(178, 215, 245));
    p.drawEllipse(QRectF(3.2, 2.0, 12.4, 9.8));
    p.setBrush(Qt::NoBrush);
    QPainterPath tail;
    tail.moveTo(9.0, 11.8);
    tail.cubicTo(9.4, 15.0, 13.8, 15.4, 12.2, 18.6);
    p.drawPath(tail);
}

void drawMagicWand(QPainter& p)
{
    aa(p);
    QPen shaft(QColor(74, 85, 101), 3.0);
    shaft.setCapStyle(Qt::RoundCap);
    p.setPen(shaft);
    p.drawLine(3, 17, 11, 9);
    QPen tip(QColor(196, 208, 222), 3.0);
    tip.setCapStyle(Qt::RoundCap);
    p.setPen(tip);
    p.drawLine(11, 9, 13, 7);
    auto sparkle = [&](qreal cx, qreal cy, qreal r, const QColor &c, qreal w) {
        QPen sp(c, w); sp.setCapStyle(Qt::RoundCap);
        p.setPen(sp);
        p.drawLine(QPointF(cx, cy - r), QPointF(cx, cy + r));
        p.drawLine(QPointF(cx - r, cy), QPointF(cx + r, cy));
    };
    sparkle(15.5, 4.0, 3.2, QColor(255, 196, 36), 1.6);
    sparkle(9.5, 3.0, 1.9, QColor(255, 226, 120), 1.2);
    sparkle(18.0, 9.5, 1.7, QColor(255, 226, 120), 1.2);
}

void drawMove(QPainter& p)
{
    aa(p);
    QPainterPath a;
    a.moveTo(2, 1); a.lineTo(2, 12.5); a.lineTo(5.0, 9.8);
    a.lineTo(7.0, 14.2); a.lineTo(8.9, 13.3); a.lineTo(7.0, 9.2);
    a.lineTo(11.0, 8.8); a.closeSubpath();
    p.setPen(QPen(QColor(32, 56, 92), 1.0));
    p.setBrush(QColor(96, 146, 205));
    p.drawPath(a);
    const qreal cx = 14.5, cy = 14.5, r = 5.0;
    QPen cp(QColor(64, 84, 110), 1.3); cp.setCapStyle(Qt::RoundCap);
    p.setPen(cp);
    p.drawLine(QPointF(cx, cy - r), QPointF(cx, cy + r));
    p.drawLine(QPointF(cx - r, cy), QPointF(cx + r, cy));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(64, 84, 110));
    const qreal h = 2.0;
    QPointF up[] = {QPointF(cx, cy - r - 0.8), QPointF(cx - h, cy - r + 1.6), QPointF(cx + h, cy - r + 1.6)};
    QPointF dn[] = {QPointF(cx, cy + r + 0.8), QPointF(cx - h, cy + r - 1.6), QPointF(cx + h, cy + r - 1.6)};
    QPointF lf[] = {QPointF(cx - r - 0.8, cy), QPointF(cx - r + 1.6, cy - h), QPointF(cx - r + 1.6, cy + h)};
    QPointF rt[] = {QPointF(cx + r + 0.8, cy), QPointF(cx + r - 1.6, cy - h), QPointF(cx + r - 1.6, cy + h)};
    p.drawPolygon(up, 3); p.drawPolygon(dn, 3); p.drawPolygon(lf, 3); p.drawPolygon(rt, 3);
}

void drawMoveSelection(QPainter& p)
{
    aa(p);
    QPainterPath a;
    a.moveTo(2, 1); a.lineTo(2, 12.5); a.lineTo(5.0, 9.8);
    a.lineTo(7.0, 14.2); a.lineTo(8.9, 13.3); a.lineTo(7.0, 9.2);
    a.lineTo(11.0, 8.8); a.closeSubpath();
    QPen ap(QColor(104, 154, 212), 1.3);
    ap.setJoinStyle(Qt::RoundJoin);
    p.setPen(ap);
    p.setBrush(Qt::NoBrush);
    p.drawPath(a);
    const qreal cx = 14.5, cy = 14.5, r = 5.0;
    QPen cp(QColor(64, 84, 110), 1.3); cp.setCapStyle(Qt::RoundCap);
    p.setPen(cp);
    p.drawLine(QPointF(cx, cy - r), QPointF(cx, cy + r));
    p.drawLine(QPointF(cx - r, cy), QPointF(cx + r, cy));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(64, 84, 110));
    const qreal h = 2.0;
    QPointF up[] = {QPointF(cx, cy - r - 0.8), QPointF(cx - h, cy - r + 1.6), QPointF(cx + h, cy - r + 1.6)};
    QPointF dn[] = {QPointF(cx, cy + r + 0.8), QPointF(cx - h, cy + r - 1.6), QPointF(cx + h, cy + r - 1.6)};
    QPointF lf[] = {QPointF(cx - r - 0.8, cy), QPointF(cx - r + 1.6, cy - h), QPointF(cx - r + 1.6, cy + h)};
    QPointF rt[] = {QPointF(cx + r + 0.8, cy), QPointF(cx + r - 1.6, cy - h), QPointF(cx + r - 1.6, cy + h)};
    p.drawPolygon(up, 3); p.drawPolygon(dn, 3); p.drawPolygon(lf, 3); p.drawPolygon(rt, 3);
}

void drawZoom(QPainter& p)
{
    // Lupa con mango azul oscuro y la cuadrícula dentro (el cristal, transparente), como en
    // Paint.NET.
    aa(p);
    QPen hp(QColor(40, 80, 140), 3.0);
    hp.setCapStyle(Qt::RoundCap);
    p.setPen(hp);
    p.drawLine(QPointF(12.6, 12.6), QPointF(17.6, 17.6));
    p.setPen(QPen(QColor(40, 80, 140), 1.8));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(2.2, 2.2, 11.6, 11.6));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(50, 60, 76));
    for (int i = 0; i < 4; ++i)
        p.drawRect(QRectF(5.0 + (i % 2) * 3.3, 5.0 + (i / 2) * 3.3, 2.7, 2.7));
}

void drawEraser(QPainter& p)
{
    // Goma en diagonal, mitad morada y mitad blanca, como en Paint.NET.
    aa(p);
    p.save();
    p.translate(10, 10);
    p.rotate(-35);
    const QRectF body(-8.4, -3.6, 16.8, 7.2);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(176, 80, 196));
    p.drawRoundedRect(body, 1.4, 1.4);
    p.setBrush(QColor(246, 236, 248));
    p.drawRoundedRect(QRectF(-1.2, -3.6, 9.6, 7.2), 1.4, 1.4);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(90, 40, 104), 0.9));
    p.drawRoundedRect(body, 1.4, 1.4);
    p.drawLine(QPointF(-1.2, -3.6), QPointF(-1.2, 3.6));
    p.restore();
}

void drawPencil(QPainter& p)
{
    // Lápiz de madera con goma rosa y punta oscura, como en Paint.NET.
    aa(p);
    p.save();
    p.translate(2.0, 18.0);
    p.rotate(-45);
    QPainterPath tip;
    tip.moveTo(0, 0); tip.lineTo(4.6, -1.8); tip.lineTo(4.6, 1.8); tip.closeSubpath();
    p.setPen(QPen(QColor(90, 70, 40), 0.7));
    p.setBrush(QColor(236, 210, 160));
    p.drawPath(tip);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(50, 50, 56));
    QPainterPath lead;
    lead.moveTo(0, 0); lead.lineTo(1.8, -0.7); lead.lineTo(1.8, 0.7); lead.closeSubpath();
    p.drawPath(lead);
    QLinearGradient wood(0, -1.8, 0, 1.8);
    wood.setColorAt(0, QColor(240, 206, 140));
    wood.setColorAt(1, QColor(200, 150, 80));
    p.setPen(QPen(QColor(120, 84, 40), 0.7));
    p.setBrush(wood);
    p.drawRect(QRectF(4.6, -1.8, 13.4, 3.6));
    p.setBrush(QColor(170, 176, 186));
    p.drawRect(QRectF(18.0, -1.8, 1.6, 3.6));
    p.setBrush(QColor(236, 120, 130));
    p.drawRoundedRect(QRectF(19.6, -1.8, 2.6, 3.6), 1.2, 1.2);
    p.restore();
}

void drawColorPicker(QPainter& p)
{
    // Cuentagotas en diagonal: punta de cristal con color, tubo, anillo y bulbo azul.
    aa(p);
    p.save();
    p.translate(2.2, 17.8);
    p.rotate(-45);
    QPainterPath tip;
    tip.moveTo(0, 0);
    tip.lineTo(4.4, -1.1);
    tip.lineTo(4.4, 1.1);
    tip.closeSubpath();
    p.setPen(QPen(QColor(40, 70, 120), 0.7));
    p.setBrush(QColor(70, 140, 230));
    p.drawPath(tip);
    p.setPen(QPen(QColor(80, 96, 118), 0.8));
    p.setBrush(QColor(236, 243, 251));
    p.drawRect(QRectF(4.4, -1.6, 7.4, 3.2));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(70, 140, 230));
    p.drawRect(QRectF(4.8, -1.2, 3.0, 2.4));
    p.setPen(QPen(QColor(60, 68, 80), 0.8));
    p.setBrush(QColor(150, 160, 172));
    p.drawRect(QRectF(11.8, -2.4, 2.2, 4.8));
    QLinearGradient bulb(0, -3.2, 0, 3.2);
    bulb.setColorAt(0, QColor(96, 150, 225));
    bulb.setColorAt(1, QColor(24, 64, 140));
    p.setPen(QPen(QColor(18, 44, 96), 0.8));
    p.setBrush(bulb);
    p.drawRoundedRect(QRectF(14.0, -3.2, 7.6, 6.4), 3.2, 3.2);
    p.restore();
}

void drawCloneStamp(QPainter& p)
{
    aa(p);
    p.setPen(QPen(QColor(38, 42, 50), 0.9));
    p.setBrush(QColor(82, 90, 104));
    p.drawEllipse(QRectF(7.0, 1.0, 6.0, 5.2));
    p.setBrush(QColor(112, 120, 134));
    p.drawRect(QRectF(8.6, 4.8, 2.8, 5.4));
    p.setPen(QPen(QColor(140, 84, 20), 0.9));
    QLinearGradient bg(4, 10, 16, 15);
    bg.setColorAt(0.0, QColor(248, 182, 88));
    bg.setColorAt(1.0, QColor(210, 130, 36));
    p.setBrush(bg);
    QPainterPath base;
    base.moveTo(5.0, 10.2); base.lineTo(15.0, 10.2);
    base.lineTo(16.6, 14.2); base.lineTo(3.4, 14.2);
    base.closeSubpath();
    p.drawPath(base);
    p.setBrush(QColor(184, 110, 28));
    p.drawRect(QRectF(3.2, 14.6, 13.6, 2.6));
}

void drawText(QPainter& p)
{
    // "T" con remates, gris, como en Paint.NET.
    aa(p);
    QPainterPath t;
    t.moveTo(2.5, 2); t.lineTo(17.5, 2); t.lineTo(17.5, 6.2); t.lineTo(16.2, 6.2); t.quadTo(15.8, 3.8, 13.2, 3.6);
    t.lineTo(11.4, 3.6); t.lineTo(11.4, 16.2); t.quadTo(11.6, 17.2, 13.6, 17.2); t.lineTo(13.6, 18.2); t.lineTo(6.4, 18.2);
    t.lineTo(6.4, 17.2); t.quadTo(8.4, 17.2, 8.6, 16.2); t.lineTo(8.6, 3.6); t.lineTo(6.8, 3.6); t.quadTo(4.2, 3.8, 3.8, 6.2);
    t.lineTo(2.5, 6.2); t.closeSubpath();
    p.setPen(QPen(QColor(70, 76, 86), 0.6));
    p.setBrush(QColor(128, 136, 150));
    p.drawPath(t);
}

void drawLine(QPainter& p)
{
    aa(p);
    QPen cp(QColor(158, 172, 192), 1.9);
    cp.setCapStyle(Qt::RoundCap);
    p.setPen(cp);
    p.setBrush(Qt::NoBrush);
    QPainterPath c;
    c.moveTo(3.4, 16.4);
    c.cubicTo(7.0, 6.0, 13.0, 18.0, 16.8, 4.0);
    p.drawPath(c);
    p.setPen(QPen(QColor(28, 60, 100), 0.9));
    p.setBrush(QColor(100, 154, 216));
    p.drawEllipse(QPointF(3.4, 16.4), 2.3, 2.3);
    p.drawEllipse(QPointF(16.8, 4.0), 2.3, 2.3);
}

void drawShape(QPainter& p)
{
    aa(p);
    p.setPen(QPen(QColor(28, 60, 104), 0.9));
    p.setBrush(QColor(80, 138, 210));
    p.drawRect(QRectF(1.6, 2.8, 9.4, 9.4));
    p.setPen(QPen(QColor(34, 92, 52), 0.9));
    p.setBrush(QColor(106, 184, 110));
    QPointF tri[] = { QPointF(14.6, 6.2), QPointF(19.0, 16.8), QPointF(10.2, 16.8) };
    p.drawPolygon(tri, 3);
    p.setPen(QPen(QColor(84, 40, 110), 0.9));
    p.setBrush(QColor(170, 98, 210));
    p.drawEllipse(QRectF(5.8, 8.2, 8.8, 8.8));
}

// Iconos de la barra principal de Cortar a Anular la selección, como los de Paint.NET 4 (los menús
// llevan los PNG): la tijera con los mangos azules, las dos hojas, el portapapeles, recortar con
// la foto y la X roja sobre la selección. Se dibujan en una rejilla de 16 px.
constexpr int BS = 16;

// Hoja blanca con la esquina de arriba a la derecha doblada.
void drawSheet(QPainter& p, const QRectF& r, qreal fold)
{
    QPainterPath sheet;
    sheet.moveTo(r.topLeft());
    sheet.lineTo(r.right() - fold, r.top());
    sheet.lineTo(r.right(), r.top() + fold);
    sheet.lineTo(r.bottomRight());
    sheet.lineTo(r.bottomLeft());
    sheet.closeSubpath();
    p.setPen(QPen(QColor(112, 116, 124), 1, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(Qt::white);
    p.drawPath(sheet);
    QPainterPath ear;
    ear.moveTo(r.right() - fold, r.top());
    ear.lineTo(r.right() - fold, r.top() + fold);
    ear.lineTo(r.right(), r.top() + fold);
    ear.closeSubpath();
    p.setBrush(QColor(218, 222, 228));
    p.drawPath(ear);
}

void drawCut(QPainter& p)
{
    // Hojas grises en V que se cruzan en el eje y mangos azules en anilla.
    aa(p);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(86, 92, 102));
    p.drawPolygon(QPolygonF({{2.6, 0.4}, {4.4, 0.4}, {10.0, 10.2}, {8.6, 11.0}}));
    p.drawPolygon(QPolygonF({{13.4, 0.4}, {11.6, 0.4}, {6.0, 10.2}, {7.4, 11.0}}));
    p.setPen(QPen(QColor(40, 84, 180), 1.7));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(4.4, 12.9), 2.5, 2.2);
    p.drawEllipse(QPointF(11.6, 12.9), 2.5, 2.2);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(200, 206, 214));
    p.drawEllipse(QPointF(8, 8.2), 0.75, 0.75);
}

void drawCopy(QPainter& p)
{
    aa(p);
    drawSheet(p, QRectF(1.5, 0.5, 8, 10), 3);
    drawSheet(p, QRectF(5.5, 4.5, 9, 11), 3);
}

void drawPaste(QPainter& p)
{
    // Portapapeles de cartón con la pinza oscura y una hoja delante.
    aa(p);
    p.setPen(QPen(QColor(178, 120, 42), 1));
    p.setBrush(QColor(234, 174, 84));
    p.drawRoundedRect(QRectF(1.5, 1.5, 10, 13), 1, 1);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(72, 80, 76));
    p.drawRoundedRect(QRectF(4, 0.3, 5, 3), 1.2, 1.2);
    drawSheet(p, QRectF(7.5, 6.5, 7, 9), 2.5);
}

void drawCrop(QPainter& p)
{
    // La foto (cielo y montañas) dentro de la selección punteada y las marcas de recorte, que
    // sobresalen por arriba a la izquierda y por abajo a la derecha.
    aa(p);
    const QColor navy(36, 52, 134);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(196, 216, 246));
    p.drawRect(QRectF(5, 5, 6, 6));
    p.setBrush(navy);
    p.drawPolygon(QPolygonF({{5, 11}, {7.1, 7.4}, {8.6, 9.4}, {9.6, 8.1}, {11, 11}}));
    QPen dash(navy, 1, Qt::CustomDashLine, Qt::FlatCap);
    dash.setDashPattern({1, 1});
    p.setPen(dash);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(3.5, 3.5, 9, 9));
    p.setPen(QPen(navy, 1, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(3.5, 0), QPointF(3.5, 6));
    p.drawLine(QPointF(0, 3.5), QPointF(6, 3.5));
    p.drawLine(QPointF(12.5, 10), QPointF(12.5, 16));
    p.drawLine(QPointF(10, 12.5), QPointF(16, 12.5));
}

void drawDeselect(QPainter& p)
{
    // Selección punteada con el interior azul y, encima, la X roja con borde blanco.
    aa(p);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(204, 226, 250));
    p.drawRect(QRectF(5, 5, 10, 10));
    QPen dash(QColor(62, 70, 86), 1, Qt::CustomDashLine, Qt::FlatCap);
    dash.setDashPattern({2, 1});
    p.setPen(dash);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(5.5, 5.5, 9, 9));
    QPainterPath x;
    x.moveTo(2, 2);
    x.lineTo(7.5, 7.5);
    x.moveTo(7.5, 2);
    x.lineTo(2, 7.5);
    p.setPen(QPen(Qt::white, 4.2, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(x);
    p.setPen(QPen(QColor(224, 38, 50), 2.2, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(x);
}

void drawCollab(QPainter& p)
{
    // Dos personas, una detrás de otra: el modo colaborativo.
    aa(p);
    auto person = [&p](QPointF head, qreal r, const QRectF& body, const QColor& fill) {
        p.setPen(QPen(fill.darker(165), 1));
        p.setBrush(fill);
        QPainterPath shoulders;
        shoulders.moveTo(body.left(), body.bottom());
        shoulders.arcTo(QRectF(body.left(), body.top(), body.width(), body.height() * 2), 180, -180);
        shoulders.closeSubpath();
        p.drawPath(shoulders);
        p.drawEllipse(head, r, r);
    };
    person(QPointF(10.6, 4.6), 2.6, QRectF(6.6, 8.4, 8.4, 6.6), QColor(245, 152, 42));
    person(QPointF(5.8, 6.2), 2.9, QRectF(0.8, 10.2, 10, 5.3), QColor(58, 132, 216));
}

void drawDiscord(QPainter& p)
{
    // La página de Discord: el mando con ojos en blanco sobre su azul. Dibujado, para que se vea
    // igual en Windows, Linux y macOS (en Linux salía el del tema del sistema y en Windows, otro).
    aa(p);
    const QColor blurple(0x58, 0x65, 0xf2);
    p.setPen(Qt::NoPen);
    p.setBrush(blurple);
    p.drawRoundedRect(QRectF(0.5, 0.5, 15, 15), 3.6, 3.6);
    QPainterPath body;
    body.moveTo(4.4, 4.6);
    body.cubicTo(5.6, 4.0, 6.6, 3.9, 6.9, 4.4);
    body.lineTo(9.1, 4.4);
    body.cubicTo(9.4, 3.9, 10.4, 4.0, 11.6, 4.6);
    body.cubicTo(12.8, 6.4, 13.4, 8.6, 13.2, 11.0);
    body.cubicTo(12.4, 11.7, 11.5, 12.1, 10.6, 12.3);
    body.lineTo(10.0, 11.3);
    body.cubicTo(8.7, 11.7, 7.3, 11.7, 6.0, 11.3);
    body.lineTo(5.4, 12.3);
    body.cubicTo(4.5, 12.1, 3.6, 11.7, 2.8, 11.0);
    body.cubicTo(2.6, 8.6, 3.2, 6.4, 4.4, 4.6);
    body.closeSubpath();
    p.setBrush(Qt::white);
    p.drawPath(body);
    p.setBrush(blurple);
    p.drawEllipse(QPointF(6.2, 8.4), 1.05, 1.2);
    p.drawEllipse(QPointF(9.8, 8.4), 1.05, 1.2);
}

void drawLock(QPainter& p)
{
    // Candado (bloquear la transparencia de la capa): el arco de metal y el cuerpo dorado con el
    // ojo de la cerradura. Propio: en Windows no hay tema de iconos que lo traiga.
    aa(p);
    QPainterPath shackle;
    shackle.moveTo(4.5, 8);
    shackle.lineTo(4.5, 5);
    shackle.arcTo(QRectF(4.5, 1.5, 7, 7), 180, -180);
    shackle.lineTo(11.5, 8);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0x4a, 0x50, 0x58), 2.8, Qt::SolidLine, Qt::FlatCap));
    p.drawPath(shackle);
    p.setPen(QPen(QColor(0xd2, 0xd7, 0xde), 1.2, Qt::SolidLine, Qt::FlatCap));
    p.drawPath(shackle);
    const QRectF body(2.5, 7.5, 11, 7.5);
    QLinearGradient gold(0, body.top(), 0, body.bottom());
    gold.setColorAt(0, QColor(0xff, 0xdb, 0x62));
    gold.setColorAt(1, QColor(0xdc, 0x96, 0x14));
    p.setPen(QPen(QColor(0x7a, 0x52, 0x08), 1));
    p.setBrush(gold);
    p.drawRoundedRect(body, 1.5, 1.5);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x5a, 0x3a, 0x04));
    p.drawEllipse(QPointF(8, 10.3), 1.4, 1.4);
    p.drawRect(QRectF(7.35, 10.5, 1.3, 2.7));
}

// Los efectos nuevos de Paint.NET 5.2 (Pdn52Effects.cpp), en la rejilla de 16 px.

void drawSpherize(QPainter& p)
{
    // Una bola de cristal azul con su brillo y una rejilla curvada.
    aa(p);
    QRadialGradient ball(QPointF(6, 5.5), 8.5);
    ball.setColorAt(0, QColor(0xd6, 0xec, 0xff));
    ball.setColorAt(0.55, QColor(0x5d, 0x9e, 0xe0));
    ball.setColorAt(1, QColor(0x1c, 0x4f, 0x96));
    p.setPen(QPen(QColor(0x18, 0x3c, 0x70), 1));
    p.setBrush(ball);
    p.drawEllipse(QPointF(8, 8), 6.6, 6.6);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 120), 0.8));
    p.drawEllipse(QPointF(8, 8), 3.2, 6.4);
    p.drawEllipse(QPointF(8, 8), 6.4, 3.0);
}

void drawWaves(QPainter& p)
{
    // Dos ondas azules.
    aa(p);
    for (int k = 0; k < 2; ++k) {
        QPainterPath wave;
        const double y = 5.5 + k * 5.5;
        wave.moveTo(1, y);
        wave.cubicTo(3.5, y - 4, 5.5, y - 4, 8, y);
        wave.cubicTo(10.5, y + 4, 12.5, y + 4, 15, y);
        p.setPen(QPen(QColor(255, 255, 255, 200), 3.4, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(wave);
        p.setPen(QPen(k ? QColor(0x1f, 0x6f, 0xc6) : QColor(0x3f, 0xa6, 0xe8), 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(wave);
    }
}

void drawPerspectiveWarp(QPainter& p)
{
    // Una hoja azul con su rejilla, vista en perspectiva, y los cuatro tiradores de las esquinas.
    aa(p);
    const QPointF tl(4.5, 2.5), tr(11.5, 2.5), br(14.5, 13.5), bl(1.5, 13.5);
    QLinearGradient fill(0, 2, 0, 14);
    fill.setColorAt(0, QColor(0xb9, 0xdc, 0xfa));
    fill.setColorAt(1, QColor(0x4c, 0x93, 0xdb));
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawPolygon(QPolygonF{tl, tr, br, bl});
    p.setPen(QPen(QColor(255, 255, 255, 170), 0.8));
    for (int k = 1; k < 3; ++k) {
        const double t = k / 3.0;
        p.drawLine(tl + (tr - tl) * t, bl + (br - bl) * t);
        // (Las horizontales, más juntas arriba: así se ve la profundidad.)
        const double s = t * t * 0.4 + t * 0.6;
        p.drawLine(tl + (bl - tl) * s, tr + (br - tr) * s);
    }
    p.setPen(QPen(QColor(0x1c, 0x4f, 0x96), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPolygon(QPolygonF{tl, tr, br, bl});
    p.setBrush(Qt::white);
    for (const QPointF& c : {tl, tr, br, bl})
        p.drawRect(QRectF(c.x() - 1.5, c.y() - 1.5, 3, 3));
}

void drawPuppetWarp(QPainter& p)
{
    // Una rejilla doblada, como si se estirara, con dos alfileres que la sujetan.
    aa(p);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0x2f, 0x7f, 0xd0), 1));
    for (int k = 0; k < 4; ++k) {
        const double x = 2.5 + k * 3.7;
        QPainterPath v;
        v.moveTo(x, 1.5);
        v.cubicTo(x + 2.5, 5.5, x - 1.5, 10, x + 1.5, 14.5);
        p.drawPath(v);
        const double y = 2.5 + k * 3.7;
        QPainterPath h;
        h.moveTo(1.5, y);
        h.cubicTo(5.5, y + 2.5, 10, y - 2, 14.5, y + 1);
        p.drawPath(h);
    }
    for (const QPointF& c : {QPointF(5.2, 5.4), QPointF(10.8, 10.6)}) {
        QRadialGradient head(c - QPointF(0.7, 0.7), 2.4);
        head.setColorAt(0, QColor(0xff, 0xd0, 0xc0));
        head.setColorAt(1, QColor(0xd2, 0x2b, 0x1f));
        p.setPen(QPen(QColor(0x7a, 0x12, 0x0c), 0.8));
        p.setBrush(head);
        p.drawEllipse(c, 2.1, 2.1);
    }
}

void drawOrderedDither(QPainter& p)
{
    // Un degradado de negro a blanco hecho con la trama de Bayer.
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    p.setPen(QPen(QColor(0x50, 0x50, 0x50), 1));
    p.setBrush(Qt::white);
    p.drawRect(QRectF(1.5, 1.5, 13, 13));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x20, 0x20, 0x20));
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 12; ++x)
            if (bayer[y % 4][x % 4] < 16 - (x * 16) / 12)
                p.drawRect(QRectF(2 + x, 2 + y, 1, 1));
}

void drawHalftone(QPainter& p)
{
    // Tres puntos de tinta que se solapan: cian, magenta y amarillo.
    aa(p);
    p.setCompositionMode(QPainter::CompositionMode_Multiply);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x00, 0xae, 0xef));
    p.drawEllipse(QPointF(5.6, 6), 4.4, 4.4);
    p.setBrush(QColor(0xec, 0x00, 0x8c));
    p.drawEllipse(QPointF(10.4, 6), 4.4, 4.4);
    p.setBrush(QColor(0xff, 0xf2, 0x00));
    p.drawEllipse(QPointF(8, 10.4), 4.4, 4.4);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
}

void drawLinocut(QPainter& p)
{
    // Papel con líneas de tinta en diagonal, más gruesas abajo.
    aa(p);
    p.setPen(QPen(QColor(0x60, 0x58, 0x4a), 1));
    p.setBrush(QColor(0xf5, 0xf2, 0xe9));
    p.drawRect(QRectF(1.5, 1.5, 13, 13));
    p.save();
    p.setClipRect(QRectF(2, 2, 12, 12));
    for (int k = -3; k < 7; ++k) {
        const double w = 0.6 + std::max(0, k) * 0.3;
        p.setPen(QPen(QColor(0x1a, 0x1a, 0x1a), w, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(0, 4 + k * 3), QPointF(16, -12 + k * 3));
    }
    p.restore();
}

void drawMosaic(QPainter& p)
{
    // Teselas de colores en rejilla con la junta gris.
    static const QColor colors[9] = {QColor(0x4f, 0x8f, 0xd8), QColor(0xe8, 0x6a, 0x5a), QColor(0xf4, 0xc4, 0x4c),
                                     QColor(0x6c, 0xc0, 0x6a), QColor(0xf4, 0xc4, 0x4c), QColor(0x4f, 0x8f, 0xd8),
                                     QColor(0xe8, 0x6a, 0x5a), QColor(0x4f, 0x8f, 0xd8), QColor(0x6c, 0xc0, 0x6a)};
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x80, 0x80, 0x80));
    p.drawRect(QRectF(1, 1, 14, 14));
    for (int i = 0; i < 9; ++i) {
        const QRectF r(1.5 + (i % 3) * 4.5, 1.5 + (i / 3) * 4.5, 4, 4);
        p.setBrush(colors[i]);
        p.drawRect(r);
        p.setBrush(QColor(255, 255, 255, 90));
        p.drawRect(QRectF(r.left(), r.top(), r.width(), 1));
    }
}

void drawPointillism(QPainter& p)
{
    // Puntos de colores sueltos.
    aa(p);
    struct Dot {
        double x, y, r;
        QColor c;
    };
    static const Dot dots[] = {{4, 4, 2.2, QColor(0xe8, 0x5a, 0x4f)}, {10, 3.5, 2.0, QColor(0x3f, 0x8e, 0xdb)},
                               {7.5, 8, 2.3, QColor(0xf2, 0xb8, 0x2e)}, {3.5, 11.5, 2.0, QColor(0x5c, 0xb5, 0x5a)},
                               {12, 9.5, 2.1, QColor(0x9b, 0x59, 0xb6)}, {9, 13, 1.8, QColor(0xe8, 0x5a, 0x4f)}};
    for (const Dot& d : dots) {
        p.setPen(QPen(d.c.darker(140), 0.8));
        p.setBrush(d.c);
        p.drawEllipse(QPointF(d.x, d.y), d.r, d.r);
    }
}

void drawStainedGlass(QPainter& p)
{
    // Cristales de colores con el emplomado negro.
    aa(p);
    const QPointF a(1.5, 1.5), b(14.5, 1.5), c(14.5, 14.5), d(1.5, 14.5), m(7, 6.5), n(10.5, 10), e(8, 1.5), f(1.5, 9), g(14.5, 7),
        h(6, 14.5);
    const std::pair<QPolygonF, QColor> cells[] = {{QPolygonF{a, e, m, f}, QColor(0x4f, 0x8f, 0xd8)},
                                                  {QPolygonF{e, b, g, n, m}, QColor(0xf4, 0xc4, 0x4c)},
                                                  {QPolygonF{f, m, n, h, d}, QColor(0xe8, 0x5a, 0x4f)},
                                                  {QPolygonF{n, g, c, h}, QColor(0x5c, 0xb5, 0x5a)}};
    for (const auto& [poly, color] : cells) {
        QLinearGradient shine(poly.boundingRect().topLeft(), poly.boundingRect().bottomRight());
        shine.setColorAt(0, color.lighter(140));
        shine.setColorAt(1, color);
        p.setPen(QPen(QColor(0x15, 0x15, 0x15), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(shine);
        p.drawPolygon(poly);
    }
}

// Las herramientas de PhotoCraft llevan la pieza de puzle verde de los complementos abajo a la
// derecha: ocupa casi la mitad del icono (más pequeña apenas se veía), con sus dos salientes
// (arriba y a la izquierda), un verde vivo con borde oscuro y un halo blanco que la separa del
// dibujo, sobre fondos claros y oscuros.
void puzzleBadge(QPainter& p)
{
    aa(p);
    QPainterPath piece;
    piece.addRoundedRect(QRectF(12.4, 12.4, 7.2, 7.2), 1.1, 1.1);
    QPainterPath knobs;
    knobs.addEllipse(QPointF(16.0, 12.1), 1.75, 1.75);
    knobs.addEllipse(QPointF(12.1, 16.0), 1.75, 1.75);
    piece = piece.united(knobs);
    p.setPen(QPen(QColor(255, 255, 255, 245), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(piece);
    p.setPen(QPen(QColor(20, 92, 38), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(QColor(67, 196, 84));
    p.drawPath(piece);
    // Un brillo arriba: se lee como una pieza y no como una mancha verde.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 90));
    p.drawRoundedRect(QRectF(13.6, 13.5, 4.8, 1.5), 0.7, 0.7);
}

// Hormigas de las herramientas de PhotoCraft: trazos cortos grises (o del color dado) de 'width'.
QPen dashedPen(const QColor& color, qreal width, qreal dash, qreal gap)
{
    QPen pen(color, width, Qt::CustomDashLine, Qt::FlatCap);
    pen.setDashPattern({dash / width, gap / width});
    return pen;
}

void drawMagneticLasso(QPainter& p)
{
    // El lazo de hormigas inclinado, su cuerda con el nudo y, abajo, un imán rojo.
    aa(p);
    p.save();
    p.translate(11.5, 6.6);
    p.rotate(-15);
    p.setPen(dashedPen(QColor(74, 134, 204), 1.3, 1.7, 1.5));
    p.setBrush(QColor(215, 230, 246));
    p.drawEllipse(QPointF(0, 0), 7.0, 4.6);
    p.restore();
    QPen rope(QColor(74, 134, 204), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(rope);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(6.4, 10.6), 1.4, 1.4);
    QPainterPath tail;
    tail.moveTo(5.4, 11.8);
    tail.cubicTo(5.1, 13.8, 4.0, 15.8, 2.2, 17.6);
    p.drawPath(tail);
    QPainterPath magnet;
    magnet.moveTo(8.2, 12.2);
    magnet.lineTo(10.2, 12.2);
    magnet.lineTo(10.2, 15.2);
    magnet.arcTo(QRectF(10.2, 14.2, 2.0, 2.0), 180, 180);
    magnet.lineTo(12.2, 12.2);
    magnet.lineTo(14.2, 12.2);
    magnet.lineTo(14.2, 15.2);
    magnet.arcTo(QRectF(8.2, 12.2, 6.0, 6.0), 0, -180);
    magnet.closeSubpath();
    p.setPen(QPen(QColor(168, 54, 46), 0.7));
    p.setBrush(QColor(220, 95, 85));
    p.drawPath(magnet);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(115, 122, 133));
    p.drawRect(QRectF(8.2, 12.2, 2.0, 1.8));
    p.drawRect(QRectF(12.2, 12.2, 2.0, 1.8));
    puzzleBadge(p);
}

void drawObjectSelection(QPainter& p)
{
    // Una persona (el objeto) dentro del recuadro de hormigas.
    aa(p);
    p.setPen(dashedPen(QColor(115, 122, 133), 1.1, 2.0, 1.6));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(2.5, 2.5, 14.0, 14.0));
    p.setPen(QPen(QColor(63, 120, 186), 0.8));
    p.setBrush(QColor(91, 149, 214));
    p.drawEllipse(QPointF(9.5, 7.4), 2.6, 2.6);
    QPainterPath body;
    body.moveTo(5.2, 15.4);
    body.arcTo(QRectF(5.2, 11.1, 8.6, 8.6), 180, -180);
    body.closeSubpath();
    p.drawPath(body);
    puzzleBadge(p);
}

// Destello de cuatro puntas centrado en 'c' con brazos de 'r'.
void sparkle(QPainter& p, QPointF c, qreal r, const QColor& color)
{
    const qreal k = r * 0.3;
    QPainterPath star;
    star.moveTo(c.x(), c.y() - r);
    star.quadTo(c.x() + k, c.y() - k, c.x() + r, c.y());
    star.quadTo(c.x() + k, c.y() + k, c.x(), c.y() + r);
    star.quadTo(c.x() - k, c.y() + k, c.x() - r, c.y());
    star.quadTo(c.x() - k, c.y() - k, c.x(), c.y() - r);
    p.setPen(QPen(color.darker(135), 0.6));
    p.setBrush(color);
    p.drawPath(star);
}

void drawRemove(QPainter& p)
{
    // Un borrador mágico en diagonal (la punta clara abajo y el cuerpo turquesa, para no confundirlo
    // con la goma morada) y destellos: lo que toca desaparece.
    aa(p);
    p.save();
    p.translate(7.8, 12.2);
    p.rotate(-45);
    p.setPen(QPen(QColor(46, 140, 152), 0.9));
    p.setBrush(QColor(214, 240, 242));
    p.drawRoundedRect(QRectF(-5.6, -2.8, 6.2, 5.6), 1.2, 1.2);
    p.setPen(QPen(QColor(36, 116, 128), 0.7));
    p.setBrush(QColor(63, 169, 181));
    p.drawRoundedRect(QRectF(0.0, -3.75, 6.25, 7.5), 1.9, 1.9);
    p.restore();
    sparkle(p, QPointF(15.2, 4.6), 3.4, QColor(233, 182, 100));
    sparkle(p, QPointF(4.0, 4.4), 1.8, QColor(233, 182, 100));
    puzzleBadge(p);
}

void drawPatch(QPainter& p)
{
    // La zona de hormigas de donde sale el parche (arriba a la izquierda) y el parche cosido
    // encima, tapándola.
    aa(p);
    const QRectF patch(5.6, 5.6, 10.4, 10.4);
    p.save();
    QPainterPath outside;
    outside.setFillRule(Qt::OddEvenFill);
    outside.addRect(QRectF(0, 0, 20, 20));
    outside.addRoundedRect(patch.adjusted(-1.2, -1.2, 1.2, 1.2), 2.4, 2.4);
    p.setClipPath(outside);
    p.setPen(dashedPen(QColor(115, 122, 133), 1.1, 1.8, 1.5));
    p.setBrush(QColor(215, 230, 246));
    p.drawEllipse(QPointF(5.6, 5.6), 4.6, 4.6);
    p.restore();
    p.setPen(QPen(QColor(176, 125, 42), 0.8));
    p.setBrush(QColor(233, 182, 100));
    p.drawRoundedRect(patch, 1.6, 1.6);
    p.setPen(dashedPen(QColor(75, 82, 92), 0.8, 1.8, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(patch.adjusted(1.6, 1.6, -1.6, -1.6), 0.8, 0.8);
    puzzleBadge(p);
}

// Una tirita en diagonal centrada en 'c', de largo 'length' y ancho 'width'.
void bandage(QPainter& p, QPointF c, qreal length, qreal width, bool holes)
{
    p.save();
    p.translate(c);
    p.rotate(-45);
    p.setPen(QPen(QColor(185, 130, 53), 0.8));
    p.setBrush(QColor(233, 182, 100));
    p.drawRoundedRect(QRectF(-length / 2, -width / 2, length, width), width / 2, width / 2);
    const qreal pad = width * 0.66;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(247, 226, 184));
    p.drawRoundedRect(QRectF(-pad / 2, -pad / 2, pad, pad), 0.6, 0.6);
    if (holes) {
        p.setBrush(QColor(201, 147, 67));
        for (qreal x : {-length * 0.3, length * 0.3})
            for (qreal y : {-1.1, 1.1})
                p.drawEllipse(QPointF(x, y), 0.45, 0.45);
    }
    p.restore();
}

void drawHealingBrush(QPainter& p)
{
    // Una tirita grande en diagonal, con sus agujeros.
    aa(p);
    bandage(p, QPointF(9.6, 9.6), 17.2, 7.2, true);
    puzzleBadge(p);
}

void drawBlurTool(QPainter& p)
{
    // Una gota de agua (como en los programas de fotos), con un brillo.
    aa(p);
    QPainterPath drop;
    drop.moveTo(10, 2.2);
    drop.cubicTo(12.8, 6.6, 15.8, 9.6, 15.8, 12.6);
    drop.cubicTo(15.8, 16.0, 13.2, 18.2, 10, 18.2);
    drop.cubicTo(6.8, 18.2, 4.2, 16.0, 4.2, 12.6);
    drop.cubicTo(4.2, 9.6, 7.2, 6.6, 10, 2.2);
    p.setPen(QPen(QColor(46, 96, 160), 0.9));
    p.setBrush(QColor(128, 178, 232));
    p.drawPath(drop);
    p.setPen(QPen(QColor(236, 246, 255), 1.2, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(QRectF(6.4, 10.4, 5.2, 5.2), 180 * 16, 70 * 16);
    puzzleBadge(p);
}

void drawSharpenTool(QPainter& p)
{
    // Un triángulo afilado (la punta arriba), con su arista clara.
    aa(p);
    QPolygonF cone{QPointF(10, 1.8), QPointF(16.6, 17.6), QPointF(3.4, 17.6)};
    p.setPen(QPen(QColor(78, 84, 98), 0.9));
    p.setBrush(QColor(172, 180, 196));
    p.drawPolygon(cone);
    p.setPen(QPen(QColor(244, 246, 250), 1.0));
    p.drawLine(QPointF(10, 3.4), QPointF(6.0, 15.8));
    puzzleBadge(p);
}

void drawDodgeTool(QPainter& p)
{
    // Una paleta redonda con mango (la de aclarar).
    aa(p);
    p.setPen(QPen(QColor(90, 90, 96), 1.6, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(12.6, 10.6), QPointF(17.4, 18.0));
    p.setPen(QPen(QColor(70, 70, 76), 0.9));
    p.setBrush(QColor(250, 222, 120));
    p.drawEllipse(QPointF(8.8, 8.0), 6.2, 6.2);
    p.setBrush(QColor(255, 246, 206));
    p.drawEllipse(QPointF(7.4, 6.6), 2.0, 2.0);
    puzzleBadge(p);
}

void drawBurnTool(QPainter& p)
{
    // Una mano que tapa la luz: un círculo medio oscuro.
    aa(p);
    p.setPen(QPen(QColor(60, 48, 40), 0.9));
    p.setBrush(QColor(214, 160, 112));
    p.drawEllipse(QPointF(10, 10), 7.6, 7.6);
    QPainterPath shade;
    shade.moveTo(10, 2.4);
    shade.arcTo(QRectF(2.4, 2.4, 15.2, 15.2), 90, 180);
    shade.closeSubpath();
    p.setBrush(QColor(110, 72, 44));
    p.drawPath(shade);
    puzzleBadge(p);
}

void drawSpotHealing(QPainter& p)
{
    // Una mancha roja en un círculo de hormigas (abajo a la izquierda) y una tirita pequeña arriba.
    aa(p);
    p.setPen(dashedPen(QColor(115, 122, 133), 1.1, 1.6, 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(6.4, 13.6), 4.2, 4.2);
    p.setPen(QPen(QColor(170, 60, 52), 0.6));
    p.setBrush(QColor(220, 95, 85));
    p.drawEllipse(QPointF(6.4, 13.6), 1.6, 1.6);
    bandage(p, QPointF(13.6, 6.2), 10.6, 5.0, false);
    puzzleBadge(p);
}

// Los botones de las ventanas de la esquina de arriba a la derecha con el aspecto de Paint.NET 5
// (Herramientas, Historial, Capas, Colores, Configuración y Ayuda): como los suyos, con un contorno
// blanco grueso alrededor de cada figura (se leen sobre la franja de cualquier color). Rejilla de
// 20 px.
void halo(QPainter& p, const QPainterPath& path, qreal width = 2.8)
{
    p.setPen(QPen(Qt::white, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::white);
    p.drawPath(path);
}

void drawWinTools(QPainter& p)
{
    // Un martillo en diagonal: el mango de madera y la cabeza de acero.
    aa(p);
    p.translate(10, 10);
    p.rotate(-45);
    QPainterPath handle;
    handle.addRoundedRect(QRectF(-8.6, -1.35, 12.2, 2.7), 1.2, 1.2);
    QPainterPath head;
    head.moveTo(1.6, -6.2);
    head.lineTo(6.2, -6.2);
    head.lineTo(6.2, 3.6);
    head.lineTo(7.0, 3.6);
    head.lineTo(7.0, 6.6);
    head.lineTo(0.8, 6.6);
    head.lineTo(0.8, 3.6);
    head.lineTo(1.6, 3.6);
    head.closeSubpath();
    halo(p, handle.united(head));
    QLinearGradient wood(0, -1.35, 0, 1.35);
    wood.setColorAt(0, QColor(0xe8, 0xb8, 0x7c));
    wood.setColorAt(1, QColor(0xb9, 0x7f, 0x45));
    p.setPen(QPen(QColor(0x6e, 0x46, 0x22), 0.9));
    p.setBrush(wood);
    p.drawPath(handle);
    QLinearGradient steel(1, 0, 7, 0);
    steel.setColorAt(0, QColor(0xc9, 0xd0, 0xd8));
    steel.setColorAt(1, QColor(0x74, 0x7e, 0x8a));
    p.setPen(QPen(QColor(0x34, 0x3b, 0x44), 0.9, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(steel);
    p.drawPath(head);
}

void drawWinHistory(QPainter& p)
{
    // Un reloj con la flecha de volver atrás rodeándolo.
    aa(p);
    const QPointF c(10.5, 10.5);
    QPainterPath face;
    face.addEllipse(c, 6.4, 6.4);
    QPainterPath ring;
    ring.arcMoveTo(QRectF(c.x() - 7.6, c.y() - 7.6, 15.2, 15.2), 205);
    ring.arcTo(QRectF(c.x() - 7.6, c.y() - 7.6, 15.2, 15.2), 205, 290);
    const QPointF end = ring.currentPosition();
    QPainterPath head;
    head.moveTo(end + QPointF(-3.6, 0.6));
    head.lineTo(end + QPointF(1.4, -2.2));
    head.lineTo(end + QPointF(1.0, 3.6));
    head.closeSubpath();
    QPainterPathStroker stroker;
    stroker.setWidth(2.2);
    stroker.setCapStyle(Qt::FlatCap);
    const QPainterPath ringShape = stroker.createStroke(ring);
    halo(p, face.united(ringShape).united(head), 3.0);
    p.setPen(QPen(QColor(0x3a, 0x40, 0x48), 0.9));
    p.setBrush(QColor(0xfb, 0xfb, 0xfb));
    p.drawPath(face);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x1e, 0x78, 0xd2));
    p.drawPath(ringShape);
    p.drawPath(head);
    p.setPen(QPen(QColor(0x2a, 0x2f, 0x36), 1.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c, c + QPointF(0, -4.0));
    p.drawLine(c, c + QPointF(3.0, 1.6));
}

void drawWinLayers(QPainter& p)
{
    // Tres hojas apiladas en perspectiva; la de arriba, más clara.
    aa(p);
    const QColor fills[] = {QColor(0x5e, 0x9b, 0xd8), QColor(0x8f, 0xbf, 0xec), QColor(0xd4, 0xe9, 0xfc)};
    for (int i = 0; i < 3; ++i) {
        const qreal y = 4.6 * (2 - i);
        QPainterPath sheet;
        sheet.moveTo(10, 1.8 + y);
        sheet.lineTo(18.2, 5.6 + y);
        sheet.lineTo(10, 9.4 + y);
        sheet.lineTo(1.8, 5.6 + y);
        sheet.closeSubpath();
        halo(p, sheet, 2.6);
        p.setPen(QPen(QColor(0x1f, 0x4f, 0x86), 0.9, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.setBrush(fills[i]);
        p.drawPath(sheet);
    }
}

void drawWinColors(QPainter& p)
{
    // La rueda de colores en seis porciones.
    aa(p);
    const QRectF r(2.2, 2.2, 15.6, 15.6);
    QPainterPath wheel;
    wheel.addEllipse(r);
    halo(p, wheel, 3.0);
    const QColor slices[] = {QColor(0xf2, 0x4c, 0x3d), QColor(0xf7, 0x9a, 0x2a), QColor(0xf5, 0xd3, 0x2e),
                             QColor(0x4c, 0xb8, 0x4f), QColor(0x2f, 0x8c, 0xe0), QColor(0x8e, 0x5b, 0xd4)};
    p.setPen(QPen(Qt::white, 0.8));
    for (int i = 0; i < 6; ++i) {
        p.setBrush(slices[i]);
        p.drawPie(r, (90 - 60 * i) * 16, -60 * 16);
    }
    p.setPen(QPen(QColor(0x3a, 0x40, 0x48), 0.9));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(r);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(10, 10), 2.4, 2.4);
}

void drawWinSettings(QPainter& p)
{
    // El engranaje gris con el agujero en el centro.
    aa(p);
    QPolygonF gear;
    for (int i = 0; i < 8; ++i) {
        const qreal a = qDegreesToRadians(i * 45.0);
        for (const auto& [r, da] : {std::pair{6.3, -15.0}, std::pair{8.6, -8.5}, std::pair{8.6, 8.5}, std::pair{6.3, 15.0}}) {
            const qreal t = a + qDegreesToRadians(da);
            gear << QPointF(10 + r * std::cos(t), 10 + r * std::sin(t));
        }
    }
    QPainterPath body;
    body.addPolygon(gear);
    body.closeSubpath();
    halo(p, body, 2.6);
    QLinearGradient metal(0, 2, 0, 18);
    metal.setColorAt(0, QColor(0xb4, 0xbb, 0xc3));
    metal.setColorAt(1, QColor(0x6c, 0x74, 0x7e));
    p.setPen(QPen(QColor(0x34, 0x3b, 0x44), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(metal);
    p.drawPath(body);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(10, 10), 2.9, 2.9);
}

void drawWinHelp(QPainter& p)
{
    // El círculo azul con la interrogación blanca.
    aa(p);
    QPainterPath circle;
    circle.addEllipse(QPointF(10, 10), 7.8, 7.8);
    halo(p, circle, 2.8);
    QLinearGradient blue(0, 2, 0, 18);
    blue.setColorAt(0, QColor(0x4a, 0x9c, 0xe8));
    blue.setColorAt(1, QColor(0x1a, 0x5f, 0xb4));
    p.setPen(QPen(QColor(0x14, 0x45, 0x80), 0.9));
    p.setBrush(blue);
    p.drawPath(circle);
    QFont f(QStringLiteral("Segoe UI"));
    f.setBold(true);
    f.setPixelSize(13);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(2, 2.4, 16, 16), Qt::AlignCenter, QStringLiteral("?"));
}

// Nombre de Kaint → dibujo, rejilla en la que se dibuja y archivo de paint.js con el que lo puede
// sustituir un paquete de iconos.
struct Entry {
    int design;
    void (*paint)(QPainter&);
    const char* packFile;
};

const QHash<QString, Entry>& table()
{
    static const QHash<QString, Entry> icons{
        {QStringLiteral("rectangleselect"), {TS, drawRectSelect, "rectangle_select_tool_icon"}},
        {QStringLiteral("ellipseselect"), {TS, drawEllipseSelect, "ellipse_select_tool_icon"}},
        {QStringLiteral("lassoselect"), {TS, drawLasso, "lasso_select_tool_icon"}},
        {QStringLiteral("magicwand"), {TS, drawMagicWand, "magic_wand_tool_icon"}},
        {QStringLiteral("moveselectedpixels"), {TS, drawMove, "move_tool_icon"}},
        {QStringLiteral("moveselection"), {TS, drawMoveSelection, "move_selection_tool_icon"}},
        {QStringLiteral("zoom"), {TS, drawZoom, "zoom_tool_icon"}},
        {QStringLiteral("pan"), {TS, drawPan, "pan_tool_icon"}},
        {QStringLiteral("pan-grab"), {TS, drawPanGrab, ""}},
        {QStringLiteral("paintbucket"), {TS, drawFill, "paint_bucket_icon"}},
        {QStringLiteral("gradient"), {TS, drawGradient, "gradient_tool_icon"}},
        {QStringLiteral("paintbrush"), {TS, drawBrush, "paint_brush_tool_icon"}},
        {QStringLiteral("eraser"), {TS, drawEraser, "eraser_tool_icon"}},
        {QStringLiteral("pencil"), {TS, drawPencil, "pencil_tool_icon"}},
        {QStringLiteral("colorpicker"), {TS, drawColorPicker, "color_picker_tool_icon"}},
        {QStringLiteral("clonestamp"), {TS, drawCloneStamp, "clone_stamp_tool_icon"}},
        {QStringLiteral("recolor"), {TS, drawRecolor, "recoloring_tool_icon"}},
        {QStringLiteral("text"), {TS, drawText, "text_tool_icon"}},
        {QStringLiteral("linecurve"), {TS, drawLine, "line_tool_icon"}},
        {QStringLiteral("shapes"), {TS, drawShape, "shapes_tool_icon"}},
        {QStringLiteral("magneticlasso"), {TS, drawMagneticLasso, ""}},
        {QStringLiteral("objectselection"), {TS, drawObjectSelection, ""}},
        {QStringLiteral("remove"), {TS, drawRemove, ""}},
        {QStringLiteral("patch"), {TS, drawPatch, ""}},
        {QStringLiteral("healingbrush"), {TS, drawHealingBrush, ""}},
        {QStringLiteral("spothealing"), {TS, drawSpotHealing, ""}},
        {QStringLiteral("blurtool"), {TS, drawBlurTool, ""}},
        {QStringLiteral("sharpentool"), {TS, drawSharpenTool, ""}},
        {QStringLiteral("dodgetool"), {TS, drawDodgeTool, ""}},
        {QStringLiteral("burntool"), {TS, drawBurnTool, ""}},
        {QStringLiteral("toolbar-cut"), {BS, drawCut, "menu_edit_cut_icon"}},
        {QStringLiteral("toolbar-copy"), {BS, drawCopy, "menu_edit_copy_icon"}},
        {QStringLiteral("toolbar-paste"), {BS, drawPaste, "menu_edit_paste_icon"}},
        {QStringLiteral("toolbar-crop"), {BS, drawCrop, "menu_image_crop_icon"}},
        {QStringLiteral("toolbar-deselect"), {BS, drawDeselect, "menu_edit_deselect_icon"}},
        {QStringLiteral("collab"), {BS, drawCollab, ""}},
        {QStringLiteral("object-locked"), {BS, drawLock, ""}},
        {QStringLiteral("effect-spherize"), {BS, drawSpherize, ""}},
        {QStringLiteral("effect-waves"), {BS, drawWaves, ""}},
        {QStringLiteral("effect-perspectivewarp"), {BS, drawPerspectiveWarp, ""}},
        {QStringLiteral("effect-puppetwarp"), {BS, drawPuppetWarp, ""}},
        {QStringLiteral("effect-ordereddither"), {BS, drawOrderedDither, ""}},
        {QStringLiteral("effect-halftone"), {BS, drawHalftone, ""}},
        {QStringLiteral("effect-linocut"), {BS, drawLinocut, ""}},
        {QStringLiteral("effect-mosaic"), {BS, drawMosaic, ""}},
        {QStringLiteral("effect-pointillism"), {BS, drawPointillism, ""}},
        {QStringLiteral("effect-stainedglass"), {BS, drawStainedGlass, ""}},
        {QStringLiteral("settings-collab"), {BS, drawCollab, ""}},
        {QStringLiteral("settings-discord"), {BS, drawDiscord, ""}},
        {QStringLiteral("corner-tools"), {TS, drawWinTools, ""}},
        {QStringLiteral("corner-history"), {TS, drawWinHistory, ""}},
        {QStringLiteral("corner-layers"), {TS, drawWinLayers, ""}},
        {QStringLiteral("corner-colors"), {TS, drawWinColors, ""}},
        {QStringLiteral("corner-settings"), {TS, drawWinSettings, ""}},
        {QStringLiteral("corner-help"), {TS, drawWinHelp, ""}},
    };
    return icons;
}

// Se dibuja cada vez al tamaño pedido (nítido en cualquier escala y con el tema actual).
class PdnIconEngine : public QIconEngine {
public:
    explicit PdnIconEngine(const Entry& entry)
        : m_entry(entry)
    {
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        painter->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, dpr));
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State, qreal scale) override
    {
        const qreal dpr = std::max<qreal>(1.0, scale);
        QImage image((QSizeF(size) * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        if (image.isNull())
            return {};
        image.fill(Qt::transparent);
        {
            QPainter p(&image);
            const QString packed = IconPacks::file(QStringLiteral("icons"), QLatin1String(m_entry.packFile));
            const QImage source = packed.isEmpty() ? QImage() : QImage(packed);
            if (!source.isNull()) {
                // La del paquete de iconos, centrada y sin deformar.
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                const QImage scaled = source.scaled(image.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                p.drawImage(QPoint((image.width() - scaled.width()) / 2, (image.height() - scaled.height()) / 2), scaled);
            } else {
                const qreal side = std::min(image.width(), image.height());
                p.translate((image.width() - side) / 2, (image.height() - side) / 2);
                p.scale(side / m_entry.design, side / m_entry.design);
                m_entry.paint(p);
            }
        }
        // Desactivados, como los PNG: en gris y medio transparentes.
        QPixmap pm = QPixmap::fromImage(mode == QIcon::Disabled ? disabledImage(image) : image);
        pm.setDevicePixelRatio(dpr);
        return pm;
    }

    QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override { return size; }
    QIconEngine* clone() const override { return new PdnIconEngine(m_entry); }
    QString key() const override { return QStringLiteral("KaintPdn"); }

private:
    Entry m_entry;
};

} // namespace

void setActiveColors(const QColor& primary, const QColor& secondary)
{
    g_primary = primary;
    g_secondary = secondary;
}

QIcon pdn(const QString& name)
{
    const auto it = table().constFind(name);
    if (it != table().constEnd())
        return QIcon(new PdnIconEngine(*it));
    return named(name);
}

namespace {

QImage renderEntry(const Entry& entry, int side)
{
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.scale(qreal(side) / entry.design, qreal(side) / entry.design);
    entry.paint(p);
    return image;
}

} // namespace

QList<PackSlot> packSlots()
{
    QHash<QString, PackSlot> icons;
    // Los PNG de Kaint (data/ui-icons) y los dibujos que un paquete puede sustituir.
    const QHash<QString, QStringList> pngNames = pngFileNames();
    for (const QString& f : QDir(QStringLiteral(":/kaint/ui-icons")).entryList({QStringLiteral("*.png")}, QDir::Files)) {
        const QString file = f.chopped(4);
        icons.insert(file, PackSlot{QStringLiteral("icons"), file, pngNames.value(file)});
    }
    for (auto it = table().constBegin(); it != table().constEnd(); ++it) {
        const QString file = QLatin1String(it->packFile);
        if (file.isEmpty())
            continue;
        PackSlot& slot = icons[file];
        slot.folder = QStringLiteral("icons");
        slot.file = file;
        if (!slot.names.contains(it.key()))
            slot.names.append(it.key());
    }
    QList<PackSlot> out = icons.values();
    std::sort(out.begin(), out.end(), [](const PackSlot& a, const PackSlot& b) { return a.file < b.file; });
    // Los cursores de la mano.
    out.append(PackSlot{QStringLiteral("cursors"), QStringLiteral("hand_open_cursor"), {QStringLiteral("pan")}});
    out.append(PackSlot{QStringLiteral("cursors"), QStringLiteral("hand_closed_cursor"), {QStringLiteral("pan-grab")}});
    return out;
}

QImage originalPackImage(const QString& folder, const QString& file, int side)
{
    if (folder == QLatin1String("cursors")) {
        const auto it = table().constFind(file == QLatin1String("hand_closed_cursor") ? QStringLiteral("pan-grab") : QStringLiteral("pan"));
        return it == table().constEnd() ? QImage() : renderEntry(*it, side);
    }
    // El PNG de Kaint o, si no lo hay (las herramientas), su dibujo.
    const QImage png(QStringLiteral(":/kaint/ui-icons/%1.png").arg(file));
    if (png.isNull()) {
        for (auto it = table().constBegin(); it != table().constEnd(); ++it)
            if (QLatin1String(it->packFile) == file)
                return renderEntry(*it, side);
        return {};
    }
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    const QImage scaled = png.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPainter p(&out);
    p.drawImage((side - scaled.width()) / 2, (side - scaled.height()) / 2, scaled);
    return out;
}

void paintUnsavedStar(QPainter& p, const QRectF& r)
{
    // Ocho rayos desde el centro con un contorno blanco y un punto blanco en medio, dibujados en
    // una rejilla de 32 px.
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const qreal scale = std::min(r.width(), r.height()) / 32.0;
    const QPointF c = r.center();
    const qreal radius = std::min(r.width(), r.height()) / 2.0;
    QPainterPath rays;
    for (int i = 0; i < 8; ++i) {
        const qreal a = i * 2 * M_PI / 8;
        rays.moveTo(c);
        rays.lineTo(c + QPointF(std::sin(a), std::cos(a)) * radius);
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 8 * scale, Qt::SolidLine, Qt::FlatCap));
    p.drawPath(rays);
    p.setPen(QPen(QColor(0xff, 0xa5, 0x00), 3 * scale, Qt::SolidLine, Qt::FlatCap));
    p.drawPath(rays);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(c, 3 * scale, 3 * scale);
    p.restore();
}

void paintCollabMark(QPainter& p, const QRectF& r)
{
    // El icono de la colaboración (rejilla de 16 px) con un halo blanco.
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const qreal scale = std::min(r.width(), r.height()) / 16.0;
    p.translate(r.center() - QPointF(8, 8) * scale);
    p.scale(scale, scale);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 215));
    p.drawRoundedRect(QRectF(-0.5, 0.5, 17, 16), 3, 3);
    drawCollab(p);
    p.restore();
}

void paintCrownMark(QPainter& p, const QRectF& r, const QColor& fill)
{
    // Corona de tres puntas en una rejilla de 16 px.
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const qreal scale = std::min(r.width(), r.height()) / 16.0;
    p.translate(r.center() - QPointF(8, 8) * scale);
    p.scale(scale, scale);
    QPainterPath crown;
    crown.moveTo(1.5, 5);
    crown.lineTo(4.8, 8.4);
    crown.lineTo(8, 2.5);
    crown.lineTo(11.2, 8.4);
    crown.lineTo(14.5, 5);
    crown.lineTo(13.2, 12.2);
    crown.lineTo(2.8, 12.2);
    crown.closeSubpath();
    crown.addRect(QRectF(2.8, 12.6, 10.4, 1.9));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(crown);
    p.setPen(QPen(fill.darker(170), 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(fill);
    p.drawPath(crown);
    p.restore();
}

void paintComputerMark(QPainter& p, const QRectF& r, const QColor& fill)
{
    // Monitor con su pie, en una rejilla de 16 px.
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const qreal scale = std::min(r.width(), r.height()) / 16.0;
    p.translate(r.center() - QPointF(8, 8) * scale);
    p.scale(scale, scale);
    QPainterPath screen;
    screen.addRoundedRect(QRectF(1.5, 2, 13, 9), 1.2, 1.2);
    QPainterPath stand;
    stand.moveTo(6.4, 11);
    stand.lineTo(9.6, 11);
    stand.lineTo(10.2, 13.2);
    stand.lineTo(11.8, 13.2);
    stand.lineTo(11.8, 14.5);
    stand.lineTo(4.2, 14.5);
    stand.lineTo(4.2, 13.2);
    stand.lineTo(5.8, 13.2);
    stand.closeSubpath();
    const QPainterPath all = screen.united(stand);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(all);
    const QColor edge = fill.darker(170);
    p.setPen(QPen(edge, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(fill);
    p.drawPath(all);
    // La pantalla, un poco más clara.
    p.setPen(Qt::NoPen);
    p.setBrush(fill.lighter(135));
    p.drawRoundedRect(QRectF(3, 3.5, 10, 6), 0.6, 0.6);
    p.restore();
}

QColor collabMarkColor(int state)
{
    switch (state) {
    case 1:
        return QColor(0xf2, 0xb8, 0x00); // amarillo: cambios sin guardar / copia atrasada
    case 2:
        return QColor(0x2e, 0xa8, 0x43); // verde: guardado / copia al día
    default:
        return QColor(0x9a, 0x9a, 0x9a); // gris: sin copia propia
    }
}

int cursorSize()
{
    static const int size = [] {
        bool ok = false;
        const int env = qEnvironmentVariableIntValue("XCURSOR_SIZE", &ok);
        if (ok && env >= 16 && env <= 256)
            return env;
#ifdef Q_OS_WIN
        // El tamaño del puntero de Configuración > Accesibilidad (32 de fábrica) o, si no está, el
        // de las métricas del sistema.
        const QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Control Panel\\Cursors"), QSettings::NativeFormat);
        const int base = reg.value(QStringLiteral("CursorBaseSize")).toInt(&ok);
        if (ok && base >= 16 && base <= 256)
            return base;
        const qreal dpr = std::max<qreal>(1.0, qApp ? qApp->devicePixelRatio() : 1.0);
        return std::max(16, int(std::lround(GetSystemMetrics(SM_CXCURSOR) / dpr)));
#else
        const int desktop = SystemCursors::desktopSize();
        return desktop >= 16 && desktop <= 256 ? desktop : 24;
#endif
    }();
    return size;
}

namespace {

// Tamaño de referencia de los cursores dibujados por Kaint. El puntero de Windows mide 32 px de
// fábrica pero su flecha ocupa lo mismo que la de un tema XCursor de 24: con 32, los iconos se
// veían bastante más grandes que los de Paint.NET.
int drawnCursorSize()
{
#ifdef Q_OS_WIN
    return std::max(16, cursorSize() * 3 / 4);
#else
    return cursorSize();
#endif
}

} // namespace

QCursor toolCursor(const QString& name, Qt::CursorShape fallback)
{
    // Punta de cada icono en su rejilla de 20 px (la del lápiz, la del pincel, el chorro del cubo...).
    static const QHash<QString, QPointF> tips{
        {QStringLiteral("rectangleselect"), {3, 3}},      {QStringLiteral("ellipseselect"), {3, 3}},
        {QStringLiteral("lassoselect"), {12.2, 18.6}},    {QStringLiteral("magicwand"), {15.5, 4}},
        {QStringLiteral("moveselectedpixels"), {2, 1}},   {QStringLiteral("moveselection"), {2, 1}},
        {QStringLiteral("zoom"), {8, 8}},                 {QStringLiteral("paintbucket"), {4, 18.6}},
        {QStringLiteral("gradient"), {2.4, 2.4}},         {QStringLiteral("paintbrush"), {2.4, 18.4}},
        {QStringLiteral("eraser"), {3.1, 14.8}},          {QStringLiteral("pencil"), {2, 18}},
        {QStringLiteral("colorpicker"), {2.2, 17.8}},     {QStringLiteral("clonestamp"), {10, 17.2}},
        {QStringLiteral("recolor"), {6, 14}},             {QStringLiteral("linecurve"), {3.4, 16.4}},
        {QStringLiteral("shapes"), {1.6, 2.8}},
        {QStringLiteral("magneticlasso"), {2.2, 17.6}},   {QStringLiteral("objectselection"), {2.5, 2.5}},
        {QStringLiteral("remove"), {3.8, 16.2}},          {QStringLiteral("patch"), {5.6, 5.6}},
        {QStringLiteral("healingbrush"), {9.6, 9.6}},     {QStringLiteral("spothealing"), {6.4, 13.6}},
        {QStringLiteral("blurtool"), {10, 12}},           {QStringLiteral("sharpentool"), {10, 2}},
        {QStringLiteral("dodgetool"), {8.8, 8}},          {QStringLiteral("burntool"), {10, 10}},
    };
    const QIcon icon = pdn(name);
    if (icon.isNull())
        return QCursor(fallback);
    // Como el puntero del sistema: el dibujo ocupa unos 5/6 del tamaño del cursor (20 px con 24).
    const int side = std::max(16, drawnCursorSize() * 5 / 6);
    const qreal dpr = std::max<qreal>(1.0, qApp ? qApp->devicePixelRatio() : 1.0);
    const QString key = QStringLiteral("%1/%2/%3/%4/%5/%6")
                            .arg(name)
                            .arg(side)
                            .arg(dpr)
                            .arg(g_primary.rgba())
                            .arg(g_secondary.rgba())
                            .arg(IconPacks::generation());
    static QHash<QString, QCursor> cache;
    if (const auto it = cache.constFind(key); it != cache.cend())
        return *it;
    QPixmap pm = icon.pixmap(QSize(side, side), dpr);
    pm.setDevicePixelRatio(dpr);
    const QPointF tip = tips.value(name, QPointF(10, 10)) * side / 20.0;
    const QCursor cursor(pm, int(std::lround(tip.x())), int(std::lround(tip.y())));
    if (cache.size() > 256)
        cache.clear();
    cache.insert(key, cursor);
    return cursor;
}

void setSystemPointer(bool on)
{
    g_systemPointer = on;
}

namespace {

// La flecha (o la I) del tema de cursores del sistema con la miniatura al lado, colocada respecto
// a lo que se ve del puntero como la de Kaint (abajo a la derecha de la flecha): un cursor por
// fotograma si el puntero está animado; vacío si el sistema no tiene un tema que leer.
QList<CursorFrame> systemMiniCursor(const std::function<void(QPainter&, const QRectF&)>& paint, bool ibeam, qreal dpr)
{
    const QList<SystemCursors::Image> frames = SystemCursors::load(ibeam ? SystemCursors::Shape::IBeam : SystemCursors::Shape::Arrow,
                                                                   int(std::lround(cursorSize() * dpr)));
    // Parte visible del puntero en todos sus fotogramas (los temas dejan márgenes transparentes).
    QRect shape;
    QSize pixels;
    for (const SystemCursors::Image& frame : frames) {
        const QImage& src = frame.image;
        pixels = pixels.expandedTo(src.size());
        for (int y = 0; y < src.height(); ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(src.constScanLine(y));
            for (int x = 0; x < src.width(); ++x)
                if (qAlpha(line[x]) > 32)
                    shape |= QRect(x, y, 1, 1);
        }
    }
    if (shape.isEmpty())
        return {};
    const QRectF visible(shape.left() / dpr, shape.top() / dpr, shape.width() / dpr, shape.height() / dpr);
    // En la rejilla de Kaint: miniatura de 14 px junto a una flecha de 18 de alto (o una I de 14),
    // a la derecha y algo por debajo de la mitad.
    const qreal side = std::round(visible.height() * (ibeam ? 14.0 / 14.0 : 14.0 / 18.0));
    const QPointF at = ibeam ? QPointF(visible.right() + 2, visible.top() + std::round(visible.height() * 10.0 / 14.0))
                             : QPointF(visible.right() + 1, visible.top() + std::round(visible.height() * 13.0 / 18.0));
    const QSizeF logical(std::max(pixels.width() / dpr, at.x() + side), std::max(pixels.height() / dpr, at.y() + side));
    QList<CursorFrame> cursors;
    for (const SystemCursors::Image& frame : frames) {
        QImage image((logical * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        {
            QPainter p(&image);
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            QImage pointer = frame.image;
            pointer.setDevicePixelRatio(dpr);
            p.drawImage(QPointF(0, 0), pointer);
            paint(p, QRectF(at, QSizeF(side, side)));
        }
        const QPoint hot(int(std::lround(frame.hotSpot.x() / dpr)), int(std::lround(frame.hotSpot.y() / dpr)));
        cursors.append({QCursor(QPixmap::fromImage(image), hot.x(), hot.y()), frame.delay});
    }
    return cursors;
}

// Fotogramas de los cursores animados de miniCursor(), por la clave del pixmap del primero.
QHash<qint64, QList<CursorFrame>>& animations()
{
    static QHash<qint64, QList<CursorFrame>> table;
    return table;
}

} // namespace

QCursor miniCursor(const QString& key, const std::function<void(QPainter&, const QRectF&)>& paint, bool ibeam)
{
    // Rejilla de 28 px (con el cursor de 32 px de Windows): flecha de 12×19 y miniatura de 14.
    const qreal scale = std::max(1.0, cursorSize() / 32.0);
    const qreal dpr = std::max<qreal>(1.0, qApp ? qApp->devicePixelRatio() : 1.0);
    const QString cacheKey = QStringLiteral("%1/%2/%3/%4/%5/%6/%7/%8")
                                 .arg(key)
                                 .arg(ibeam)
                                 .arg(scale)
                                 .arg(dpr)
                                 .arg(g_primary.rgba())
                                 .arg(g_secondary.rgba())
                                 .arg(IconPacks::generation())
                                 .arg(g_systemPointer);
    static QHash<QString, QCursor> cache;
    if (const auto it = cache.constFind(cacheKey); it != cache.cend())
        return *it;
    if (cache.size() > 256) {
        cache.clear();
        animations().clear();
    }
    if (g_systemPointer) {
        const QList<CursorFrame> frames = systemMiniCursor(paint, ibeam, dpr);
        if (!frames.isEmpty()) {
            const QCursor& cursor = frames.first().cursor;
            if (frames.size() > 1)
                animations().insert(cursor.pixmap().cacheKey(), frames);
            cache.insert(cacheKey, cursor);
            return cursor;
        }
    }
    const int side = int(std::ceil(28 * scale));
    QImage image(QSize(side, side) * dpr, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    {
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.scale(scale, scale);
        p.save();
        p.translate(0.5, 0.5);
        if (ibeam) {
            QPainterPath path;
            path.moveTo(1, 1);
            path.quadTo(4, 1, 4, 3);
            path.quadTo(4, 1, 7, 1);
            path.moveTo(4, 3);
            path.lineTo(4, 13);
            path.moveTo(1, 15);
            path.quadTo(4, 15, 4, 13);
            path.quadTo(4, 15, 7, 15);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(path);
            p.setPen(QPen(Qt::black, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(path);
        } else {
            static const QPointF arrow[] = {{0, 0}, {0, 16}, {4, 12}, {7, 18}, {9, 17}, {6, 11}, {11, 11}};
            p.setPen(QPen(Qt::black, 1, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            p.setBrush(Qt::white);
            p.drawPolygon(arrow, int(std::size(arrow)));
        }
        p.restore();
        paint(p, ibeam ? QRectF(9, 11, 14, 14) : QRectF(12, 13, 14, 14));
    }
    const QPointF hot = ibeam ? QPointF(4, 8) : QPointF(0, 0);
    const QCursor cursor(QPixmap::fromImage(image), int(std::lround(hot.x() * scale)), int(std::lround(hot.y() * scale)));
    cache.insert(cacheKey, cursor);
    return cursor;
}

QList<CursorFrame> cursorFrames(const QCursor& cursor)
{
    const QPixmap pm = cursor.pixmap();
    return pm.isNull() ? QList<CursorFrame>() : animations().value(pm.cacheKey());
}

QCursor miniToolCursor(const QString& name, bool ibeam)
{
    const QIcon icon = pdn(name);
    return miniCursor(QStringLiteral("tool/") + name, [&icon](QPainter& p, const QRectF& r) {
        // A la resolución final (escala del cursor y de la pantalla), para que se vea nítido.
        const qreal k = p.transform().m11() * p.device()->devicePixelRatio();
        const QPixmap pm = icon.pixmap(QSize(int(std::lround(r.width() * k)), int(std::lround(r.height() * k))), 1.0);
        p.drawPixmap(r, pm, QRectF(pm.rect()));
    }, ibeam);
}

QCursor rotateCursor(qreal angle, bool grabbing)
{
    // Como en Paint.NET: detrás, la flecha doble curva de girar y, delante, la mano (la misma de los
    // tiradores, agarrando mientras se gira). La flecha es un trozo de circunferencia alrededor del
    // centro del giro que pasa un poco por fuera del puntero: sus puntas asoman a los lados de la
    // mano y siguen al puntero al girar.
    const int steps = 72;
    const int index = ((int(std::lround(angle / (2 * M_PI) * steps)) % steps) + steps) % steps;
    const qreal dpr = std::max<qreal>(1.0, qApp ? qApp->devicePixelRatio() : 1.0);
    const QString key = QStringLiteral("%1/%2/%3/%4/%5/%6")
                            .arg(index)
                            .arg(grabbing)
                            .arg(int(g_cursorStyle))
                            .arg(drawnCursorSize())
                            .arg(dpr)
                            .arg(IconPacks::generation());
    static QHash<QString, QCursor> cache;
    if (const auto it = cache.constFind(key); it != cache.cend())
        return *it;
    const qreal a = index * 2 * M_PI / steps;
    // La flecha, a la medida de la mano que lleva encima (como en Kaint.HTML: la mano de 24 px en un
    // cursor de 40). Antes iba con el tamaño de cursor del sistema y, con uno grande (o con la mano
    // pixelada de Paint.NET, que no crece con él), la flecha quedaba mucho más grande que la mano.
    const QCursor hand = handCursor(grabbing);
    const QPixmap handPixmap = hand.pixmap();
    const QSizeF handSize = handPixmap.deviceIndependentSize();
    const qreal scale = std::clamp(std::max(handSize.width(), handSize.height()) / 24.0, 0.6, 3.0);
    const int side = int(std::ceil(40 * scale));
    QImage image(QSize(side, side) * dpr, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    {
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.save();
        p.translate(side / 2.0, side / 2.0);
        p.scale(scale, scale);
        // 'a' apunta del puntero al centro del giro; la mitad del arco queda 'offset' más allá del
        // puntero, por el otro lado.
        const qreal radius = 26, offset = 6, halfArc = qDegreesToRadians(34.0);
        const QPointF center = QPointF(std::cos(a), std::sin(a)) * (radius - offset);
        const qreal middle = a + M_PI, start = middle - halfArc, end = middle + halfArc;
        auto onArc = [&](qreal t) { return center + QPointF(std::cos(t), std::sin(t)) * radius; };
        QPainterPath path;
        const int segments = 16;
        for (int i = 0; i <= segments; ++i) {
            const QPointF q = onArc(start + (end - start) * i / segments);
            i ? path.lineTo(q) : path.moveTo(q);
        }
        auto arrow = [&](qreal t, qreal direction) {
            const QPointF tip = onArc(t);
            const QPointF tangent(direction * -std::sin(t), direction * std::cos(t));
            const QPointF normal(-tangent.y(), tangent.x());
            const QPointF base = tip - tangent * 4;
            path.moveTo(base + normal * 2.75);
            path.lineTo(tip);
            path.lineTo(base - normal * 2.75);
        };
        arrow(start, -1);
        arrow(end, 1);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(Qt::black, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.restore();
        // La mano encima, con su punto activo en el del cursor.
        const QPixmap& pm = handPixmap;
        p.setRenderHint(QPainter::SmoothPixmapTransform, g_cursorStyle != CursorStyle::PaintNet);
        p.drawPixmap(QRectF(QPointF(side / 2.0, side / 2.0) - QPointF(hand.hotSpot()), pm.deviceIndependentSize()), pm,
                     QRectF(pm.rect()));
    }
    const QCursor cursor(QPixmap::fromImage(image), side / 2, side / 2);
    if (cache.size() > 512)
        cache.clear();
    cache.insert(key, cursor);
    return cursor;
}

void setCursorStyle(CursorStyle style)
{
    g_cursorStyle = style;
}

CursorStyle cursorStyle()
{
    return g_cursorStyle;
}

QCursor pixelCursor(const QString& name)
{
    // Puntos activos de data/cursors/hotspots.json (los escribe data/cursors/generate.py).
    static const QHash<QString, QPoint> hotSpots{
        {QStringLiteral("cross"), {8, 8}},         {QStringLiteral("rectselect"), {8, 14}},
        {QStringLiteral("ellipseselect"), {8, 14}}, {QStringLiteral("magicwand"), {8, 8}},
        {QStringLiteral("paintbucket"), {19, 20}},  {QStringLiteral("pencil"), {1, 14}},
        {QStringLiteral("colorpicker"), {1, 14}},   {QStringLiteral("text"), {4, 9}},
        {QStringLiteral("zoom"), {7, 7}},           {QStringLiteral("eraser"), {8, 14}},
        {QStringLiteral("clonestamp"), {8, 14}},    {QStringLiteral("recolor"), {8, 14}},
        {QStringLiteral("hand-open"), {9, 9}},      {QStringLiteral("hand-closed"), {9, 9}},
    };
    // Pixel art, algo más grande que el original (un 25 %) para que se vea bien, ampliado sin
    // suavizar (cada píxel sigue nítido) y usado tal cual, sin que el sistema lo vuelva a escalar.
    const qreal dpr = std::max<qreal>(1.0, qApp ? qApp->devicePixelRatio() : 1.0);
    const qreal k = std::round(dpr * 1.25 * 4) / 4;
    const QString key = QStringLiteral("%1/%2").arg(name).arg(dpr);
    static QHash<QString, QCursor> cache;
    if (const auto it = cache.constFind(key); it != cache.cend())
        return *it;
    const QImage image(QStringLiteral(":/kaint/cursors/%1.png").arg(name));
    if (image.isNull())
        return QCursor(Qt::CrossCursor);
    QPixmap pm = QPixmap::fromImage(image.scaled(QSize(int(std::lround(image.width() * k)), int(std::lround(image.height() * k))),
                                                 Qt::IgnoreAspectRatio, Qt::FastTransformation));
    pm.setDevicePixelRatio(dpr);
    const QPoint hot = hotSpots.value(name, QPoint(image.width() / 2, image.height() / 2));
    const QCursor cursor(pm, int(std::lround(hot.x() * k / dpr)), int(std::lround(hot.y() * k / dpr)));
    cache.insert(key, cursor);
    return cursor;
}

QCursor handCursor(bool grabbing)
{
    if (g_cursorStyle == CursorStyle::PaintNet)
        return pixelCursor(grabbing ? QStringLiteral("hand-closed") : QStringLiteral("hand-open"));
    // La del paquete de iconos (los cursores de la mano de paint.js) o la dibujada.
    const QString packed = IconPacks::file(QStringLiteral("cursors"), grabbing ? QStringLiteral("hand_closed_cursor")
                                                                                : QStringLiteral("hand_open_cursor"));
    if (const QImage image(packed); !packed.isEmpty() && !image.isNull()) {
        const QPixmap pm = QPixmap::fromImage(image.scaled(QSize(24, 24), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        return QCursor(pm, pm.width() / 2, pm.height() / 2);
    }
    const QPixmap pm = pdn(grabbing ? QStringLiteral("pan-grab") : QStringLiteral("pan")).pixmap(QSize(24, 24));
    return QCursor(pm, 12, 12);
}

} // namespace Icons

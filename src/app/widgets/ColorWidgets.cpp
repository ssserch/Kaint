#include "app/widgets/ColorWidgets.h"

#include "app/Animations.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "core/Raster.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QToolTip>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <cmath>

void paintCheckerboard(QPainter& p, const QRectF& r, int cell)
{
    p.save();
    p.setClipRect(r, p.hasClipping() ? Qt::IntersectClip : Qt::ReplaceClip);
    // (Con los grises del lienzo, como las demás vistas de la transparencia.)
    p.fillRect(r, Raster::checkerLight());
    const QColor dark = Raster::checkerDark();
    for (int y = 0; y * cell < r.height(); ++y)
        for (int x = (y % 2); x * cell < r.width(); x += 2)
            p.fillRect(QRectF(r.left() + x * cell, r.top() + y * cell, cell, cell), dark);
    p.restore();
}

namespace {

// Desactivados (como el color del borde del lienzo en Configuración sin su casilla), la rueda y
// los deslizadores se ven en escala de grises, como en Paint.NET: se pintan en una imagen que se
// pasa a gris.
template<typename Paint>
void paintMaybeGray(QWidget* w, Paint&& paint)
{
    if (w->isEnabled()) {
        QPainter p(w);
        paint(p);
        return;
    }
    const qreal dpr = w->devicePixelRatioF();
    QImage buffer(w->size() * dpr, QImage::Format_ARGB32_Premultiplied);
    buffer.setDevicePixelRatio(dpr);
    buffer.fill(Qt::transparent);
    {
        QPainter p(&buffer);
        paint(p);
    }
    for (int y = 0; y < buffer.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(buffer.scanLine(y));
        for (int x = 0; x < buffer.width(); ++x) {
            const int v = qGray(line[x]);
            line[x] = qRgba(v, v, v, qAlpha(line[x]));
        }
    }
    QPainter p(w);
    p.drawImage(QPointF(0, 0), buffer);
}

qreal hueOf(const QColor& c)
{
    const qreal h = c.hsvHueF();
    return h < 0 ? 0 : h;
}

} // namespace

// ---------------------------------------------------------------------------
// Rueda de color
// ---------------------------------------------------------------------------

ColorWheel::ColorWheel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(90, 90);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::CrossCursor);
}

QRectF ColorWheel::wheelRect() const
{
    const qreal side = std::min(width(), height()) - 2 * kInset;
    return QRectF((width() - side) / 2.0, (height() - side) / 2.0, side, side);
}

void ColorWheel::resizeEvent(QResizeEvent*)
{
    const qreal dpr = devicePixelRatioF();
    const QRectF r = wheelRect();
    const int side = std::max(1, int(r.width() * dpr));
    m_wheel = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
    m_wheel.setDevicePixelRatio(dpr);
    const qreal c = side / 2.0;
    for (int y = 0; y < side; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(m_wheel.scanLine(y));
        for (int x = 0; x < side; ++x) {
            const qreal dx = x + 0.5 - c, dy = y + 0.5 - c;
            const qreal d = std::sqrt(dx * dx + dy * dy);
            const qreal alpha = std::clamp(c - d, 0.0, 1.0);
            if (alpha <= 0) {
                row[x] = 0;
                continue;
            }
            qreal hue = std::atan2(m_clockwise ? dy : -dy, dx) / (2 * M_PI);
            if (hue < 0)
                hue += 1;
            const QColor col = QColor::fromHsvF(float(hue), float(std::min(1.0, d / c)), 1.0f, float(alpha));
            row[x] = qPremultiply(col.rgba());
        }
    }
}

void ColorWheel::setClockwise(bool on)
{
    if (on == m_clockwise)
        return;
    m_clockwise = on;
    resizeEvent(nullptr);
    update();
}

void ColorWheel::setColor(const QColor& c)
{
    if (c == m_color)
        return;
    m_color = c;
    update();
}

void ColorWheel::paintEvent(QPaintEvent*)
{
    paintMaybeGray(this, [this](QPainter& p) { paintWheel(p); });
}

void ColorWheel::paintWheel(QPainter& p)
{
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = wheelRect();
    p.drawImage(r.topLeft(), m_wheel);

    const qreal radius = r.width() / 2.0;
    const qreal angle = hueOf(m_color) * 2 * M_PI;
    const qreal dist = m_color.hsvSaturationF() * radius;
    const QPointF marker = r.center() + QPointF(std::cos(angle) * dist, (m_clockwise ? 1 : -1) * std::sin(angle) * dist);
    p.setBrush(Qt::NoBrush);
    if (m_thinMarker) {
        // Paint.NET: un círculo negro fino, sin relleno.
        p.setPen(QPen(Qt::black, 1));
        p.drawEllipse(marker, 4, 4);
        return;
    }
    p.setPen(QPen(Qt::black, 1.5));
    p.drawEllipse(marker, 5, 5);
    p.setPen(QPen(Qt::white, 1.5));
    p.drawEllipse(marker, 3.5, 3.5);
}

void ColorWheel::setThinMarker(bool on)
{
    if (on == m_thinMarker)
        return;
    m_thinMarker = on;
    update();
}

void ColorWheel::pickAt(const QPointF& pos, Qt::KeyboardModifiers mods)
{
    const QRectF r = wheelRect();
    const QPointF d = pos - r.center();
    const qreal radius = r.width() / 2.0;
    qreal hue = std::atan2(m_clockwise ? d.y() : -d.y(), d.x()) / (2 * M_PI);
    if (hue < 0)
        hue += 1;
    qreal sat = std::min(1.0, std::hypot(d.x(), d.y()) / radius);
    const bool ctrl = mods & Qt::ControlModifier, alt = mods & Qt::AltModifier, shift = mods & Qt::ShiftModifier;
    if (ctrl)
        sat = m_pressColor.hsvSaturationF();
    if (alt && !ctrl)
        hue = hueOf(m_pressColor);
    if (shift) {
        hue = std::round(hue * 24.0) / 24.0;
        if (hue >= 1)
            hue -= 1;
    }
    const qreal value = m_color.valueF() < 0.02 ? 1.0 : m_color.valueF();
    m_color = QColor::fromHsvF(float(hue), float(sat), float(value), m_color.alphaF());
    update();
    emit colorPicked(m_color, m_button);
}

void ColorWheel::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton && e->button() != Qt::RightButton)
        return;
    m_button = e->button();
    m_pressColor = m_color;
    pickAt(e->position(), e->modifiers());
}

void ColorWheel::mouseMoveEvent(QMouseEvent* e)
{
    if (m_button != Qt::NoButton)
        pickAt(e->position(), e->modifiers());
}

void ColorWheel::mouseReleaseEvent(QMouseEvent*)
{
    m_button = Qt::NoButton;
}

// ---------------------------------------------------------------------------
// Deslizador de canal
// ---------------------------------------------------------------------------

ColorSlider::ColorSlider(Channel channel, Qt::Orientation orientation, QWidget* parent)
    : QWidget(parent)
    , m_channel(channel)
    , m_orientation(orientation)
{
    setSizePolicy(orientation == Qt::Horizontal ? QSizePolicy::Expanding : QSizePolicy::Fixed,
                  orientation == Qt::Horizontal ? QSizePolicy::Fixed : QSizePolicy::Expanding);
}

QSize ColorSlider::sizeHint() const
{
    return m_orientation == Qt::Horizontal ? QSize(120, 16) : QSize(16, 120);
}

int ColorSlider::maximum() const
{
    switch (m_channel) {
    case Hue: return 359;
    case Saturation:
    case Value: return 100;
    default: return 255;
    }
}

int ColorSlider::value() const
{
    switch (m_channel) {
    case Red: return m_color.red();
    case Green: return m_color.green();
    case Blue: return m_color.blue();
    case Alpha: return m_color.alpha();
    case Hue: return int(std::round(hueOf(m_color) * 359));
    case Saturation: return int(std::round(m_color.hsvSaturationF() * 100));
    case Value: return int(std::round(m_color.valueF() * 100));
    }
    return 0;
}

QColor ColorSlider::colorAt(qreal t) const
{
    QColor c = m_color;
    switch (m_channel) {
    case Red: c.setRed(int(t * 255)); break;
    case Green: c.setGreen(int(t * 255)); break;
    case Blue: c.setBlue(int(t * 255)); break;
    case Alpha: c.setAlpha(int(t * 255)); break;
    case Hue: c = QColor::fromHsvF(float(t * 0.999), 1, 1); break;
    case Saturation: c = QColor::fromHsvF(float(hueOf(m_color)), float(t), std::max(0.25f, m_color.valueF())); break;
    case Value: c = QColor::fromHsvF(float(hueOf(m_color)), m_color.hsvSaturationF(), float(t)); break;
    }
    if (m_channel != Alpha)
        c.setAlpha(255);
    return c;
}

void ColorSlider::setColor(const QColor& c)
{
    if (c == m_color)
        return;
    m_color = c;
    update();
}

void ColorSlider::paintEvent(QPaintEvent*)
{
    paintMaybeGray(this, [this](QPainter& p) { paintSlider(p); });
}

void ColorSlider::paintSlider(QPainter& p)
{
    const bool horiz = m_orientation == Qt::Horizontal;
    const QRectF bar = horiz ? QRectF(4, 3, width() - 8, height() - 6) : QRectF(3, 4, width() - 6, height() - 8);
    if (m_channel == Alpha)
        paintCheckerboard(p, bar, 4);
    QLinearGradient g(horiz ? bar.topLeft() : bar.bottomLeft(), horiz ? bar.topRight() : bar.topLeft());
    const int stops = m_channel == Hue ? 12 : 2;
    for (int i = 0; i <= stops; ++i)
        g.setColorAt(qreal(i) / stops, colorAt(qreal(i) / stops));
    p.fillRect(bar, g);
    p.setPen(palette().color(QPalette::Mid));
    p.drawRect(bar.adjusted(-0.5, -0.5, 0.5, 0.5));

    const qreal t = qreal(value()) / maximum();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(palette().color(QPalette::WindowText), 1));
    p.setBrush(palette().color(QPalette::Window));
    if (horiz) {
        const qreal x = bar.left() + t * bar.width();
        p.drawPolygon(QPolygonF({QPointF(x - 4, height()), QPointF(x + 4, height()), QPointF(x, bar.bottom() - 2)}));
        p.drawPolygon(QPolygonF({QPointF(x - 4, 0), QPointF(x + 4, 0), QPointF(x, bar.top() + 2)}));
    } else {
        const qreal y = bar.bottom() - t * bar.height();
        p.drawPolygon(QPolygonF({QPointF(0, y - 4), QPointF(0, y + 4), QPointF(bar.left() + 2, y)}));
        p.drawPolygon(QPolygonF({QPointF(width(), y - 4), QPointF(width(), y + 4), QPointF(bar.right() - 2, y)}));
    }
}

void ColorSlider::setFromPos(const QPointF& pos)
{
    const bool horiz = m_orientation == Qt::Horizontal;
    const qreal t = horiz ? (pos.x() - 4) / std::max(1.0, width() - 8.0) : 1.0 - (pos.y() - 4) / std::max(1.0, height() - 8.0);
    emit valueChanged(int(std::round(std::clamp(t, 0.0, 1.0) * maximum())));
}

void ColorSlider::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton)
        setFromPos(e->position());
}

void ColorSlider::mouseMoveEvent(QMouseEvent* e)
{
    if (e->buttons() & Qt::LeftButton)
        setFromPos(e->position());
}

void ColorSlider::wheelEvent(QWheelEvent* e)
{
    const int steps = e->angleDelta().y() / 120;
    if (steps)
        emit valueChanged(std::clamp(value() + steps, 0, maximum()));
    e->accept();
}

// ---------------------------------------------------------------------------
// Muestras principal / secundario
// ---------------------------------------------------------------------------

ColorSwatches::ColorSwatches(QWidget* parent)
    : QWidget(parent)
{
    setFixedSize(64, 64);
    setMouseTracking(true);
    setToolTip(tr("Color principal (arriba) y secundario (abajo). La muesca marca la ranura activa (C).\n"
                  "Doble clic para editarlos. X intercambia."));
}

int ColorSwatches::slotAt(const QPointF& pos) const
{
    if (swapRect().contains(pos) || resetRect().contains(pos))
        return 0;
    if (primaryRect().contains(pos))
        return 1;
    return secondaryRect().contains(pos) ? 2 : 0;
}

void ColorSwatches::animateHot(qreal& level, QPointer<QVariantAnimation>& anim, qreal target)
{
    if (anim)
        anim->stop();
    if (qFuzzyCompare(level + 1, target + 1))
        return;
    // 100 ms con la curva de paint.js (sale rápido y frena al final).
    anim = Animations::run(this, level, target, 100, QEasingCurve::OutCubic, [this, &level](qreal v) {
        level = v;
        update();
    });
}

void ColorSwatches::setHot(int slot, bool pressed)
{
    // Solo la que no está activa reacciona al puntero.
    const int active = m_editingSecondary ? 2 : 1;
    if (slot == active)
        slot = 0;
    if (slot == m_hotSlot && pressed == m_hotPressed)
        return;
    m_hotSlot = slot;
    m_hotPressed = pressed;
    const qreal on = pressed ? 0.7 : 1.0;
    animateHot(m_primaryHot, m_primaryHotAnim, slot == 1 ? on : 0.0);
    animateHot(m_secondaryHot, m_secondaryHotAnim, slot == 2 ? on : 0.0);
}

void ColorSwatches::mouseMoveEvent(QMouseEvent* e)
{
    setHot(slotAt(e->position()), m_hotPressed && (e->buttons() & Qt::LeftButton));
    QWidget::mouseMoveEvent(e);
}

void ColorSwatches::mouseReleaseEvent(QMouseEvent* e)
{
    setHot(slotAt(e->position()), false);
    QWidget::mouseReleaseEvent(e);
}

void ColorSwatches::leaveEvent(QEvent* e)
{
    setHot(0, false);
    QWidget::leaveEvent(e);
}

void ColorSwatches::setColors(const QColor& primary, const QColor& secondary)
{
    m_primary = primary;
    m_secondary = secondary;
    update();
}

void ColorSwatches::setEditingSecondary(bool secondary)
{
    if (secondary == m_editingSecondary)
        return;
    m_editingSecondary = secondary;
    // La que pasa a estar activa deja de reaccionar al puntero.
    const int hot = m_hotSlot;
    m_hotSlot = -1;
    setHot(hot, false);
    // Las dos ranuras cambian a la vez (como el indicador de paint.js): la que deja de estar
    // activa pierde el pico y su marco adelgaza; la otra gana el pico y su marco crece.
    if (m_switch)
        m_switch->stop();
    const qreal target = secondary ? 0.0 : 1.0;
    m_switch = Animations::run(this, m_primaryLevel, target, Animations::kIndicator, QEasingCurve::OutCubic, [this](qreal v) {
        m_primaryLevel = v;
        update();
    });
}

// Medidas de la ventana Colores de Paint.NET.
QRectF ColorSwatches::primaryRect() const { return QRectF(1, 1, 35, 35); }
QRectF ColorSwatches::secondaryRect() const { return QRectF(19, 19, 35, 35); }
QRectF ColorSwatches::swapRect() const { return QRectF(40, 3, 14, 13); }
QRectF ColorSwatches::resetRect() const { return QRectF(1, 39, 16, 16); }

void ColorSwatches::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const bool paintNet = Theme::paintNetLook();
    // Como en Paint.NET: la ranura activa lleva marco negro, blanco y negro y un pico blanco
    // recortado abajo en el centro. El principal sin activar conserva el marco blanco, más fino
    // y sin pico; el secundario sin activar, solo un marco negro fino. level va de 0 (sin
    // activar) a 1 (activa) y pasa por los valores intermedios mientras se anima el cambio.
    // 'hot' (0 a 1): la ranura sin activar bajo el puntero, como en paint.js, gana el marco negro de
    // dentro y asoma el pico a tres cuartos de su tamaño.
    auto swatch = [&](const QRectF& r, const QColor& c, qreal activeLevel, qreal hot, bool framed) {
        const qreal level = std::max(activeLevel, 0.75 * hot);       // tamaño del pico
        // (Con el aspecto de Paint.NET, el anillo blanco de la activa es de 1 píxel, como en el suyo.)
        const qreal ring = paintNet ? (framed ? 1 : std::max(activeLevel, hot))
                                    : framed ? 1 + activeLevel : std::max(2 * activeLevel, hot);  // anillo blanco
        const qreal line = framed ? 1 : std::max(activeLevel, hot);  // marco negro de dentro
        p.setRenderHint(QPainter::Antialiasing, level > 0);
        p.fillRect(r, Qt::black);
        const QRectF white = r.adjusted(1, 1, -1, -1);
        if (ring > 0)
            p.fillRect(white, Qt::white);
        const QRectF inner = white.adjusted(ring, ring, -ring, -ring);
        QPainterPath frame;
        frame.addRect(inner);
        QPainterPath fill;
        fill.addRect(inner.adjusted(line, line, -line, -line));
        if (level > 0) {
            const qreal cx = inner.center().x(), bottom = inner.bottom();
            QPainterPath notch;
            notch.addPolygon(
                QPolygonF{QPointF(cx - 5, bottom + 1), QPointF(cx, bottom + 1 - 7 * level), QPointF(cx + 5, bottom + 1)});
            QPainterPath notchOutline;
            notchOutline.addPolygon(
                QPolygonF{QPointF(cx - 6.5, bottom + 1), QPointF(cx, bottom + 1 - 8.5 * level), QPointF(cx + 6.5, bottom + 1)});
            frame = frame.subtracted(notch);
            fill = fill.subtracted(notchOutline);
        }
        p.fillPath(frame, Qt::black);
        p.save();
        p.setClipPath(fill);
        // El damero, fijo en la ranura (antes seguía al marco animado y, al elegir un color
        // transparente, se veía moverse).
        const QRectF board = r.adjusted(1, 1, -1, -1);
        paintCheckerboard(p, board, 5);
        if (c.alpha() < 255) {
            // Como Paint.NET: arriba el color opaco y, hacia abajo, con la transparencia que tiene.
            QColor top = c;
            top.setAlpha(255);
            QLinearGradient fade(board.topLeft(), board.bottomLeft());
            fade.setColorAt(0, top);
            fade.setColorAt(1, c);
            p.fillRect(board, fade);
        } else {
            p.fillRect(board, c);
        }
        p.restore();
    };
    swatch(secondaryRect(), m_secondary, 1 - m_primaryLevel, m_secondaryHot, false);
    swatch(primaryRect(), m_primary, m_primaryLevel, m_primaryHot, true);

    // Flecha doble para intercambiar (el icono de paint.js).
    p.setRenderHint(QPainter::Antialiasing);
    Icons::named(QStringLiteral("color-swap")).paint(&p, swapRect().toAlignedRect());

    // Mini muestras para restablecer, como las de Paint.NET: el negro (el principal) delante, arriba
    // a la izquierda, y el blanco detrás; de 10 × 10 con el borde gris de esquinas suaves.
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF rr = resetRect();
    p.setPen(QPen(QColor(0x6d, 0x6e, 0x71), 1));
    p.setBrush(Qt::white);
    p.drawRoundedRect(QRectF(rr.left() + 4.5, rr.top() + 4.5, 9, 9), 1, 1);
    p.setBrush(Qt::black);
    p.drawRoundedRect(QRectF(rr.left() + 0.5, rr.top() + 0.5, 9, 9), 1, 1);
}

void ColorSwatches::mousePressEvent(QMouseEvent* e)
{
    const QPointF pos = e->position();
    if (e->button() == Qt::LeftButton)
        setHot(slotAt(pos), true);
    if (swapRect().contains(pos))
        emit swapClicked();
    else if (resetRect().contains(pos))
        emit resetClicked();
    else if (primaryRect().contains(pos))
        emit primaryClicked();
    else if (secondaryRect().contains(pos))
        emit secondaryClicked();
}

void ColorSwatches::mouseDoubleClickEvent(QMouseEvent* e)
{
    const QPointF pos = e->position();
    if (primaryRect().contains(pos))
        emit primaryDoubleClicked();
    else if (secondaryRect().contains(pos))
        emit secondaryDoubleClicked();
}

// ---------------------------------------------------------------------------
// Paleta
// ---------------------------------------------------------------------------

PaletteWidget::PaletteWidget(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setToolTip(tr("Clic izquierdo: ranura activa · clic derecho: ranura inactiva"));
}

void PaletteWidget::setColors(const QList<QColor>& colors)
{
    m_colors = colors;
    updateGeometry();
    update();
}

void PaletteWidget::setVisibleCount(int count)
{
    m_visible = count;
    updateGeometry();
    update();
}

void PaletteWidget::setAddMode(bool on)
{
    m_addMode = on;
    if (on && !m_blinkTimer)
        m_blinkTimer = startTimer(450);
    if (!on && m_blinkTimer) {
        killTimer(m_blinkTimer);
        m_blinkTimer = 0;
    }
    m_blinkOn = on;
    setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void PaletteWidget::timerEvent(QTimerEvent* e)
{
    // Sin animaciones, el recuadro se queda fijo.
    if (e->timerId() == m_blinkTimer) {
        m_blinkOn = !m_blinkOn || !Animations::enabled();
        update();
    }
}

int PaletteWidget::columns() const
{
    return 16;
}

int PaletteWidget::cellForWidth(int width)
{
    return std::clamp((width - 4) / 16, 6, 18);
}

int PaletteWidget::cellSize() const
{
    return cellForWidth(width());
}

void PaletteWidget::setBaseCell(int cell)
{
    if (cell == m_baseCell)
        return;
    m_baseCell = cell;
    updateGeometry();
}

QSize PaletteWidget::sizeHint() const
{
    return {16 * m_baseCell + 4, heightForWidth(16 * m_baseCell + 4)};
}

int PaletteWidget::heightForWidth(int w) const
{
    const int cell = std::clamp((w - 4) / 16, 6, 18);
    const int count = int(std::min<qsizetype>(m_visible, m_colors.size()));
    return (count + 15) / 16 * cell + 4;
}

QRect PaletteWidget::cellRect(int index) const
{
    // Como en Paint.NET, las muestras van pegadas, sin separación ni marco.
    const int cell = cellSize();
    return QRect(2 + (index % 16) * cell, 2 + (index / 16) * cell, cell, cell);
}

int PaletteWidget::indexAt(const QPoint& p) const
{
    const int count = int(std::min<qsizetype>(m_visible, m_colors.size()));
    for (int i = 0; i < count; ++i)
        if (cellRect(i).contains(p))
            return i;
    return -1;
}

void PaletteWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const int count = int(std::min<qsizetype>(m_visible, m_colors.size()));
    for (int i = 0; i < count; ++i) {
        const QRect r = cellRect(i);
        if (m_colors[i].alpha() < 255)
            paintCheckerboard(p, r, 3);
        p.fillRect(r, m_colors[i]);
    }
    if (m_addMode && m_blinkOn) {
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(1, 1, -1, -1));
    }
}

bool PaletteWidget::event(QEvent* e)
{
    if (e->type() == QEvent::ToolTip) {
        auto* he = static_cast<QHelpEvent*>(e);
        const int i = indexAt(he->pos());
        if (i >= 0) {
            const QColor c = m_colors[i];
            QToolTip::showText(he->globalPos(),
                               tr("%1\nClic izquierdo: ranura activa · clic derecho: ranura inactiva")
                                   .arg(c.name(c.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb).toUpper()),
                               this);
            return true;
        }
    }
    return QWidget::event(e);
}

void PaletteWidget::mousePressEvent(QMouseEvent* e)
{
    const int i = indexAt(e->position().toPoint());
    if (i >= 0)
        emit colorClicked(i, m_colors[i], e->button());
}

#include "app/MobilePanels.h"

#include "app/Animations.h"
#include "app/Workspace.h"

#include <QAbstractButton>
#include <QAction>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

#include <cmath>
#include <QSignalBlocker>
#include <QTimer>
#include <QVariantAnimation>

namespace {

// Asas: su tamaño y el carril que se deja en cada borde para ellas (como en Kaint.HTML).
constexpr int kHandleW = 30;
constexpr int kHandleH = 64;
constexpr int kLane = kHandleW + 2;

bool leftCorner(FloatingPanel::Corner c)
{
    return c == FloatingPanel::TopLeft || c == FloatingPanel::BottomLeft;
}

bool topCorner(FloatingPanel::Corner c)
{
    return c == FloatingPanel::TopLeft || c == FloatingPanel::TopRight;
}

// El dibujo del asa de cada ventana, de una línea y del color del texto (antes, los iconos de colores
// de las ventanas, que en el teléfono parecían emojis): los mismos que en Kaint.HTML (Icons.js), en
// un cuadro de 20 × 20. Falso si 'kind' no tiene dibujo.
bool paintHandleGlyph(QPainter& p, const QString& kind, const QColor& color)
{
    QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    if (kind == QLatin1String("tools")) {
        // Un pincel: el mango, la virola y la punta.
        pen.setWidthF(2.2);
        p.setPen(pen);
        p.drawLine(QPointF(16.5, 3.5), QPointF(10.4, 9.6));
        pen.setWidthF(3.6);
        p.setPen(pen);
        p.drawLine(QPointF(10.6, 9.4), QPointF(9.5, 10.5));
        QPainterPath tip(QPointF(8.7, 11));
        tip.cubicTo(6, 10.6, 4.4, 12.4, 4.4, 14.4);
        tip.cubicTo(4.4, 15.6, 3.8, 16.3, 3, 16.8);
        tip.cubicTo(6.2, 17.6, 9.6, 16.4, 9.9, 12.4);
        tip.closeSubpath();
        p.fillPath(tip, color);
        return true;
    }
    if (kind == QLatin1String("history")) {
        // Un reloj con la flecha de volver atrás.
        const QPointF c(10.5, 10);
        const qreal r = 6.5;
        // (QPainter mide los ángulos al revés que el lienzo de HTML: de 200° a 520° por debajo.)
        p.drawArc(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), -200 * 16, -320 * 16);
        const qreal a = qDegreesToRadians(200.0);
        const QPointF at = c + QPointF(r * std::cos(a), r * std::sin(a));
        const QPointF d(std::sin(a), -std::cos(a)), n(-d.y(), d.x());
        QPainterPath head(at - d * 2.4);
        head.lineTo(at + d * 0.8 + n * 2.4);
        head.lineTo(at + d * 0.8 - n * 2.4);
        head.closeSubpath();
        p.fillPath(head, color);
        p.drawPolyline(QPolygonF({c - QPointF(0, 3.6), c, c + QPointF(2.8, 1.6)}));
        return true;
    }
    if (kind == QLatin1String("layers")) {
        // Tres capas apiladas.
        QPainterPath top(QPointF(10, 2.5));
        top.lineTo(17.5, 6.5);
        top.lineTo(10, 10.5);
        top.lineTo(2.5, 6.5);
        top.closeSubpath();
        p.fillPath(top, color);
        for (qreal y : {10.0, 13.5})
            p.drawPolyline(QPolygonF({QPointF(2.5, y), QPointF(10, y + 4), QPointF(17.5, y)}));
        return true;
    }
    if (kind == QLatin1String("colors")) {
        // Una paleta: el contorno, el agujero del pulgar y tres manchas.
        p.drawEllipse(QPointF(10, 10), 7, 7);
        p.drawEllipse(QPointF(12.6, 12.8), 1.7, 1.7);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        for (const QPointF& dot : {QPointF(6.6, 8.2), QPointF(9.6, 5.6), QPointF(13.2, 6.8)})
            p.drawEllipse(dot, 1.4, 1.4);
        return true;
    }
    return false;
}

// El asa: una pestaña pegada al borde, redondeada por fuera, con el icono de la ventana; resaltada
// con la ventana fuera.
class PanelHandle : public QAbstractButton {
public:
    explicit PanelHandle(QWidget* parent)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        resize(kHandleW, kHandleH);
    }
    bool left = true;
    bool active = false;
    // La ventana del asa (su id: tools, history...), para su dibujo.
    QString kind;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPalette pal = palette();
        QColor bg = active ? pal.color(QPalette::Highlight) : pal.color(QPalette::Button);
        if (underMouse() && !active) {
            const QColor h = pal.color(QPalette::Highlight);
            bg = QColor((bg.red() * 3 + h.red()) / 4, (bg.green() * 3 + h.green()) / 4, (bg.blue() * 3 + h.blue()) / 4);
        }
        constexpr qreal radius = 7;
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setClipRect(rect());
        p.setPen(QPen(pal.color(QPalette::Mid), 1));
        p.setBrush(bg);
        // Redondeada solo por el lado de fuera (el de dentro sale del borde).
        p.drawRoundedRect(r.adjusted(left ? -radius : 0, 0, left ? 0 : radius, 0), radius, radius);
        constexpr int side = 20;
        p.setClipping(false);
        p.save();
        p.translate((width() - side) / 2.0, (height() - side) / 2.0);
        QColor ink = active ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::ButtonText);
        if (!isEnabled())
            ink.setAlphaF(0.45);
        const bool drawn = paintHandleGlyph(p, kind, ink);
        p.restore();
        if (!drawn)
            icon().paint(&p, QRect((width() - side) / 2, (height() - side) / 2, side, side), Qt::AlignCenter,
                         isEnabled() ? QIcon::Normal : QIcon::Disabled, active ? QIcon::On : QIcon::Off);
    }
};

} // namespace

MobilePanels::MobilePanels(QWidget* workspace, QWidget* canvasViewport, QObject* parent)
    : QObject(parent)
    , m_workspace(workspace)
{
    workspace->installEventFilter(this);
    // Al pulsar en el lienzo, las ventanas abiertas se esconden.
    if (canvasViewport)
        canvasViewport->installEventFilter(this);
}

void MobilePanels::addPanel(FloatingPanel* panel, QAction* action)
{
    Entry e;
    e.panel = panel;
    e.action = action;
    auto* handle = new PanelHandle(m_workspace);
    handle->kind = panel->id();
    handle->setToolTip(panel->title());
    handle->hide();
    // El botón de la ventana: con el modo activo, la saca o la esconde (MainWindow).
    connect(handle, &QAbstractButton::clicked, action, &QAction::trigger);
    connect(action, &QAction::changed, handle, [handle, action] { handle->setIcon(action->icon()); });
    handle->setIcon(action->icon());
    e.handle = handle;
    panel->installEventFilter(this);
    m_entries.append(e);
}

const MobilePanels::Entry* MobilePanels::entry(const FloatingPanel* panel) const
{
    for (const Entry& e : m_entries)
        if (e.panel == panel)
            return &e;
    return nullptr;
}

void MobilePanels::syncAction(const Entry& e)
{
    const QSignalBlocker block(e.action);
    e.action->setChecked(m_active ? m_open.contains(e.panel) : !e.panel->isHidden());
}

void MobilePanels::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    stopSlides();
    m_open.clear();
    m_natural.clear();
    for (const Entry& e : std::as_const(m_entries)) {
        if (on) {
            e.panel->setDocked(true);
            m_natural.insert(e.panel, e.panel->size());
            e.panel->hide();
        } else {
            e.handle->hide();
            e.panel->setDocked(false);
        }
        syncAction(e);
    }
    relayout();
}

void MobilePanels::setOpen(FloatingPanel* panel, bool open)
{
    const Entry* e = entry(panel);
    if (!e || !m_active)
        return;
    if (open) {
        m_open.removeOne(panel);
        m_open.append(panel);
    } else {
        m_open.removeOne(panel);
    }
    relayout(true);
    // Las que tapa se vuelven a esconder (si no se eligió así, se quedan detrás).
    if (open && m_hideCovered) {
        const QRect mine = zone(*e);
        bool any = false;
        for (FloatingPanel* other : QList<FloatingPanel*>(m_open)) {
            const Entry* o = entry(other);
            if (other != panel && o && zone(*o).intersects(mine)) {
                m_open.removeOne(other);
                syncAction(*o);
                any = true;
            }
        }
        if (any)
            relayout(true);
    }
    syncAction(*e);
}

void MobilePanels::collapseAll()
{
    if (m_open.isEmpty())
        return;
    m_open.clear();
    for (const Entry& e : std::as_const(m_entries))
        syncAction(e);
    relayout(true);
}

QSize MobilePanels::fitted(const Entry& e, QSize room) const
{
    FloatingPanel* panel = e.panel;
    QSize s = m_natural.value(panel, panel->size());
    const QSize chrome = panel->size() - panel->contentSize();
    if (const auto* fit = dynamic_cast<const PanelContent*>(panel->content())) {
        // Con lo que tenga ahora (más o menos herramientas mientras estaba escondida...).
        s = fit->fitSize(s - chrome, Qt::Horizontal) + chrome;
        if (s.height() > room.height())
            s = fit->fitSize(QSize(s.width(), room.height()) - chrome, Qt::Vertical) + chrome;
        if (s.width() > room.width())
            s = fit->fitSize(QSize(room.width(), s.height()) - chrome, Qt::Horizontal) + chrome;
    }
    return s.boundedTo(room).expandedTo(QSize(40, 40));
}

QRect MobilePanels::zone(const Entry& e) const
{
    return m_targets.value(e.panel, e.panel->geometry()).united(m_targets.value(e.handle, e.handle->geometry()));
}

void MobilePanels::slide(QWidget* w, QPoint target, bool animate, const std::function<void()>& done)
{
    // Ya va hacia allí: que siga.
    if (m_slides.value(w) && m_slideTo.value(w) == target)
        return;
    if (QPointer<QVariantAnimation> old = m_slides.take(w))
        old->stop();
    m_slideTo.remove(w);
    if (!animate || w->isHidden() || w->pos() == target) {
        w->move(target);
        if (done)
            done();
        return;
    }
    const QPoint from = w->pos();
    m_slideTo.insert(w, target);
    QVariantAnimation* a = Animations::run(
        w, 0, 1, Animations::kPanelFade, QEasingCurve::OutCubic,
        [w, from, target](qreal t) { w->move(from + (target - from) * t); },
        [this, w, done] {
            m_slides.remove(w);
            m_slideTo.remove(w);
            if (done)
                done();
        });
    if (a)
        m_slides.insert(w, a);
}

void MobilePanels::stopSlides()
{
    for (const QPointer<QVariantAnimation>& a : std::as_const(m_slides))
        if (a)
            a->stop();
    m_slides.clear();
    m_slideTo.clear();
}

void MobilePanels::relayout(bool animate)
{
    if (m_relayouting || m_entries.isEmpty())
        return;
    if (!m_active) {
        for (const Entry& e : std::as_const(m_entries))
            e.handle->hide();
        return;
    }
    m_relayouting = true;
    const QRect a = m_entries.first().panel->workArea();
    const QSize room(std::max(40, a.width() - 2 * kLane), std::max(40, a.height() - 4));
    // Las asas, en el borde de la esquina de su ventana (si dos comparten esquina, una tras otra);
    // con la ventana fuera, junto a ella.
    QHash<int, int> stacked;
    for (const Entry& e : std::as_const(m_entries)) {
        const FloatingPanel::Corner corner = e.panel->corner();
        const bool left = leftCorner(corner), top = topCorner(corner);
        const int n = stacked[int(corner)]++;
        const int along = 10 + n * (kHandleH + 10);
        const int y = top ? a.top() + along : a.bottom() + 1 - along - kHandleH;
        int out = 0;
        if (m_open.contains(e.panel)) {
            QRect g(QPoint(), fitted(e, room));
            g.moveLeft(left ? a.left() : a.right() + 1 - g.width());
            g.moveTop(top ? a.top() + 2 : a.bottom() + 1 - 2 - g.height());
            m_targets.insert(e.panel, g);
            e.panel->resize(g.size());
            // Sale desde fuera de su borde.
            if (e.panel->isHidden()) {
                e.panel->move(animate ? QPoint(left ? a.left() - g.width() : a.right() + 1, g.top()) : g.topLeft());
                e.panel->show();
            }
            slide(e.panel, g.topLeft(), animate);
            out = g.width();
        } else {
            m_targets.remove(e.panel);
            // Se esconde por su borde (y al llegar, se oculta, si no ha vuelto a salir).
            if (!e.panel->isHidden()) {
                FloatingPanel* panel = e.panel;
                slide(panel, QPoint(left ? a.left() - panel->width() : a.right() + 1, panel->y()), animate, [this, panel] {
                    if (!m_open.contains(panel))
                        panel->hide();
                });
            }
        }
        auto* handle = static_cast<PanelHandle*>(e.handle);
        handle->left = left;
        handle->active = m_open.contains(e.panel);
        const QRect hg(left ? a.left() + out : a.right() + 1 - out - kHandleW, y, kHandleW, kHandleH);
        m_targets.insert(handle, hg);
        handle->resize(hg.size());
        if (handle->isHidden()) {
            handle->move(hg.topLeft());
            handle->show();
        }
        slide(handle, hg.topLeft(), animate);
        handle->update();
    }
    // Delante, la última ventana que salió, con su asa; las asas de las escondidas, detrás de las
    // ventanas abiertas.
    for (const Entry& e : std::as_const(m_entries))
        if (!m_open.contains(e.panel))
            e.handle->raise();
    for (FloatingPanel* p : std::as_const(m_open)) {
        p->raise();
        if (const Entry* e = entry(p))
            e->handle->raise();
    }
    m_relayouting = false;
}

void MobilePanels::scheduleRelayout()
{
    if (m_relayoutQueued)
        return;
    m_relayoutQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_relayoutQueued = false;
        relayout();
    });
}

bool MobilePanels::eventFilter(QObject* watched, QEvent* e)
{
    if (!m_active)
        return QObject::eventFilter(watched, e);
    if (watched == m_workspace) {
        if (e->type() == QEvent::Resize)
            relayout();
        return QObject::eventFilter(watched, e);
    }
    if (auto* panel = qobject_cast<FloatingPanel*>(watched)) {
        // Cambió de tamaño por su cuenta (más herramientas, Colores ampliado...): vuelve a caber y su
        // asa la sigue.
        if (e->type() == QEvent::Resize && !m_relayouting && panel->isVisible()) {
            m_natural.insert(panel, panel->size());
            scheduleRelayout();
        }
        return QObject::eventFilter(watched, e);
    }
    switch (e->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::TabletPress:
    case QEvent::TouchBegin:
        collapseAll();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, e);
}

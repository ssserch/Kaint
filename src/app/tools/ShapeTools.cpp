#include "app/tools/ShapeTools.h"

#include "app/AppState.h"
#include "app/Canvas.h"
#include "app/Icons.h"
#include "app/tools/Handles.h"
#include "app/tools/MoveTools.h"
#include "core/Raster.h"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPathStroker>

#include <algorithm>
#include <cmath>

void renderVector(LayerEdit& edit, const QRect& area, const VectorDrawFn& draw)
{
    const ToolSettings& s = AppState::instance()->tools();
    Raster::setSelectionAntialias(s.selectionAntialias);
    const QRect r = area.intersected(edit.document()->rect());
    edit.restorePrevious();
    if (r.isEmpty()) {
        edit.touched(QRect());
        return;
    }
    QImage overlay(r.size(), QImage::Format_ARGB32_Premultiplied);
    overlay.fill(Qt::transparent);
    QImage coverage(r.size(), QImage::Format_Alpha8);
    coverage.fill(0);
    {
        QPainter p(&overlay);
        p.setRenderHint(QPainter::Antialiasing, s.antialias);
        p.translate(-r.topLeft());
        draw(p, false);
    }
    {
        QPainter p(&coverage);
        p.setRenderHint(QPainter::Antialiasing, s.antialias);
        p.translate(-r.topLeft());
        draw(p, true);
    }
    Raster::compositeRegion(edit.image(), edit.before(), Raster::overlayToSource(overlay, coverage), r, s.blend,
                            edit.document()->selection(), coverage);
    edit.touched(r);
}

namespace {

QPointF snapAngle(const QPointF& origin, const QPointF& p)
{
    const QPointF d = p - origin;
    const qreal len = std::hypot(d.x(), d.y());
    const qreal angle = std::round(std::atan2(d.y(), d.x()) / (M_PI / 12)) * (M_PI / 12);
    return origin + QPointF(std::cos(angle), std::sin(angle)) * len;
}

bool isFinishKey(QKeyEvent* e)
{
    return e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Escape;
}

QPoint arrowDelta(QKeyEvent* e)
{
    QPoint d;
    switch (e->key()) {
    case Qt::Key_Left: d = QPoint(-1, 0); break;
    case Qt::Key_Right: d = QPoint(1, 0); break;
    case Qt::Key_Up: d = QPoint(0, -1); break;
    case Qt::Key_Down: d = QPoint(0, 1); break;
    default: return {};
    }
    return (e->modifiers() & Qt::ControlModifier) ? d * 10 : d;
}

// Con la calidad de selección pixelada, los puntos de la línea van píxel a píxel: en el centro de
// un píxel con un grosor impar (la línea cubre píxeles enteros) y en una esquina con uno par.
bool pixelated() { return !AppState::instance()->tools().selectionAntialias; }

QPointF pixelPoint(const QPointF& p)
{
    if (!pixelated())
        return p;
    const bool odd = int(std::lround(std::max(1.0, AppState::instance()->tools().brushSize))) % 2 == 1;
    if (odd)
        return QPointF(std::floor(p.x()) + 0.5, std::floor(p.y()) + 0.5);
    return QPointF(std::round(p.x()), std::round(p.y()));
}

// Pluma con el estilo de la barra (el ancho admite decimales).
QPen strokePen(const QBrush& brush, Qt::PenCapStyle cap)
{
    const ToolSettings& s = AppState::instance()->tools();
    QPen pen(brush, s.brushSize, s.dash, s.dash == Qt::SolidLine ? cap : Qt::FlatCap, Qt::RoundJoin);
    return pen;
}

// Contorno continuo de un trazado: la unión de sus tramos, cada uno con los extremos redondos
// (lo mismo que un trazo con uniones redondas). El trazo de Qt da la vuelta al borde de dentro
// cuando el pincel es más grueso que una curva cerrada (una forma muy pequeña, las burbujas de la
// nube) y deja agujeros en medio: «círculos negativos».
QPainterPath solidOutline(const QPainterPath& path, qreal width)
{
    QPainterPathStroker stroker;
    stroker.setWidth(width);
    stroker.setCapStyle(Qt::RoundCap);
    stroker.setJoinStyle(Qt::RoundJoin);
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    for (const QPolygonF& poly : path.toSubpathPolygons()) {
        if (poly.isEmpty())
            continue;
        // Un punto (la forma de un cuadro sin tamaño): un círculo del grosor del pincel.
        if (const QRectF bounds = poly.boundingRect(); bounds.width() == 0 && bounds.height() == 0) {
            out.addEllipse(bounds.topLeft(), width / 2, width / 2);
            continue;
        }
        for (int i = 0; i + 1 < poly.size(); ++i) {
            if (poly[i] == poly[i + 1])
                continue;
            QPainterPath segment;
            segment.moveTo(poly[i]);
            segment.lineTo(poly[i + 1]);
            out.addPath(stroker.createStroke(segment));
        }
    }
    return out;
}

// Contorno con las esquinas en punta (el rectángulo, como en Paint.NET: con el de solidOutline
// las esquinas salían redondeadas).
QPainterPath miterOutline(const QPainterPath& path, qreal width)
{
    QPainterPathStroker stroker;
    stroker.setWidth(width);
    stroker.setCapStyle(Qt::FlatCap);
    stroker.setJoinStyle(Qt::MiterJoin);
    stroker.setMiterLimit(8);
    QPainterPath out = stroker.createStroke(path);
    out.setFillRule(Qt::WindingFill);
    // Más grueso que el propio rectángulo: el borde de dentro se cruzaría y dejaría un hueco.
    const QRectF b = path.boundingRect();
    if (width >= std::min(b.width(), b.height()))
        out = out.united(path);
    return out;
}

// Elipse píxel a píxel en el cuadro (redondeado a píxeles enteros): dentro, los píxeles cuyo
// centro cae en la elipse; el contorno, los de dentro con algún vecino (arriba, abajo, a los lados)
// fuera. Simétrica por construcción en los dos ejes. 'inside' y 'ring', como rectángulos enteros.
void pixelEllipse(const QRectF& box, QPainterPath* inside, QPainterPath* ring)
{
    const int x0 = int(std::lround(box.left())), y0 = int(std::lround(box.top()));
    const int w = std::max(1, int(std::lround(box.right())) - x0), h = std::max(1, int(std::lround(box.bottom())) - y0);
    auto in = [&](int i, int j) {
        if (i < 0 || j < 0 || i >= w || j >= h)
            return false;
        const double u = (i + 0.5 - w / 2.0) / (w / 2.0), v = (j + 0.5 - h / 2.0) / (h / 2.0);
        return u * u + v * v <= 1.0 + 1e-9;
    };
    QPainterPath fill, line;
    for (int j = 0; j < h; ++j) {
        int runStart = -1, lineStart = -1;
        for (int i = 0; i <= w; ++i) {
            const bool inside = in(i, j);
            const bool edge = inside && (!in(i - 1, j) || !in(i + 1, j) || !in(i, j - 1) || !in(i, j + 1));
            if (inside && runStart < 0)
                runStart = i;
            if (!inside && runStart >= 0) {
                fill.addRect(QRectF(x0 + runStart, y0 + j, i - runStart, 1));
                runStart = -1;
            }
            if (edge && lineStart < 0)
                lineStart = i;
            if (!edge && lineStart >= 0) {
                line.addRect(QRectF(x0 + lineStart, y0 + j, i - lineStart, 1));
                lineStart = -1;
            }
        }
    }
    *inside = fill;
    *ring = line;
}

// La forma dentro de su cuadro: el contorno (medio pincel hacia fuera) y lo que sobresale de la
// figura (los bultos de la nube) quedan dentro, como en Paint.NET, así que el cuadro de la forma
// la abarca entera. 'width' es el grosor del contorno (0: solo relleno) y se reduce si el cuadro
// es más pequeño que él.
QPainterPath shapeInBox(const ToolSettings& s, const QRectF& local, const QTransform& toCanvas, qreal* width)
{
    QRectF box = local.normalized();
    // Escala del cuadro en cada eje (el contorno se mide en píxeles del lienzo, el cuadro no).
    const qreal sx = std::max(1e-6, std::hypot(toCanvas.m11(), toCanvas.m12()));
    const qreal sy = std::max(1e-6, std::hypot(toCanvas.m21(), toCanvas.m22()));
    qreal w = *width;
    if (w > 0) {
        w = std::min({w, box.width() * sx, box.height() * sy});
        const qreal dx = w / 2 / sx, dy = w / 2 / sy;
        box.adjust(dx, dy, -dx, -dy);
    }
    *width = w;
    QPainterPath path;
    if (s.shape == ShapeType::RoundedRect) {
        // El radio, en píxeles del lienzo: el cuadro se estira con los tiradores (con escala en la
        // transformación), y con el radio en el cuadro las esquinas crecían con él hasta que el
        // rectángulo parecía un círculo.
        const qreal radius = std::min<qreal>(s.cornerRadius, std::min(box.width() * sx, box.height() * sy) / 2.0);
        path.addRoundedRect(box, radius / sx, radius / sy);
    } else {
        path = toolShapePath(s, box);
    }
    // Lo que sobresale del rectángulo (curvas de la nube, formas personalizadas), dentro.
    const QRectF b = path.boundingRect();
    if (b.isValid() && b != box) {
        const qreal kx = b.width() > 1e-9 ? box.width() / b.width() : 1;
        const qreal ky = b.height() > 1e-9 ? box.height() / b.height() : 1;
        QTransform fit;
        fit.translate(box.left(), box.top());
        fit.scale(kx, ky);
        fit.translate(-b.left(), -b.top());
        path = fit.map(path);
    }
    return toCanvas.map(path);
}

// Punta de flecha en 'tip' apuntando en la dirección 'angleDeg' (de Qt).
QPainterPath arrowHead(const QPointF& tip, double angleDeg, double width, bool filled)
{
    const double size = std::max(8.0, width * 3);
    const double a = angleDeg * M_PI / 180.0;
    const QPointF dir(std::cos(a), -std::sin(a));
    const QPointF side(-dir.y(), dir.x());
    const QPointF back = tip - dir * size;
    QPainterPath p;
    if (filled) {
        p.addPolygon(QPolygonF{tip, back + side * size * 0.5, back - side * size * 0.5});
        p.closeSubpath();
    } else {
        p.moveTo(back + side * size * 0.5);
        p.lineTo(tip);
        p.lineTo(back - side * size * 0.5);
    }
    return p;
}

} // namespace

// ---------------------------------------------------------------------------
// Línea/Curva
// ---------------------------------------------------------------------------

namespace {

struct LineState : ToolStepState {
    std::array<QPointF, 4> pts;
    bool swapped = false;
};

struct ShapeState : ToolStepState {
    QRectF rect;
    QTransform transform;
    bool swapped = false;
};

// Opciones y colores de la herramienta en este momento.
template<typename State>
std::shared_ptr<State> captureState()
{
    auto st = std::make_shared<State>();
    st->settings = AppState::instance()->tools();
    st->primary = AppState::instance()->primary();
    st->secondary = AppState::instance()->secondary();
    return st;
}

// Vuelve a las opciones de un paso: solo las que usa la herramienta, y sus colores.
void restoreSettings(const ToolStepState& st, bool shape)
{
    AppState::instance()->updateTools([&](ToolSettings& s) {
        const ToolSettings& o = st.settings;
        s.brushSize = o.brushSize;
        s.dash = o.dash;
        s.antialias = o.antialias;
        s.blend = o.blend;
        s.fill = o.fill;
        if (shape) {
            s.shape = o.shape;
            s.customShape = o.customShape;
            s.shapeStyle = o.shapeStyle;
            s.cornerRadius = o.cornerRadius;
        } else {
            s.curveType = o.curveType;
            s.startCap = o.startCap;
            s.endCap = o.endCap;
        }
    });
    AppState::instance()->setPrimary(st.primary);
    AppState::instance()->setSecondary(st.secondary);
}

} // namespace

LineTool::LineTool(QObject* parent)
    : Tool(parent)
{
    auto refresh = [this] {
        if (!m_edit.isActive() || m_restoring)
            return;
        render();
        m_steps.changed();
    };
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, refresh);
    connect(AppState::instance(), &AppState::colorsChanged, this, refresh);
}

QIcon LineTool::icon() const { return Icons::tool(QStringLiteral("linecurve"), Icons::theme({"draw-bezier-curves", "draw-line"})); }

QString LineTool::hint() const
{
    return m_edit.isActive()
             ? tr("Arrastra los nodos para curvar la línea; icono o flechas: mover; clic derecho: girar. "
                  ", . / cambian remates y estilo. Intro: terminar.")
             : tr("Arrastra para dibujar una línea con el color principal (clic derecho: secundario). "
                  "Mayús: 15°. Alt: desde el centro.");
}

void LineTool::setInitialNodes(const QPointF& a, const QPointF& b)
{
    m_pts = {a, a + (b - a) / 3.0, a + (b - a) * 2.0 / 3.0, b};
}

QPainterPath LineTool::curve() const
{
    QPainterPath path(m_pts[0]);
    switch (AppState::instance()->tools().curveType) {
    case CurveType::Straight:
        for (int i = 1; i < 4; ++i)
            path.lineTo(m_pts[size_t(i)]);
        break;
    case CurveType::Bezier:
        path.cubicTo(m_pts[1], m_pts[2], m_pts[3]);
        break;
    case CurveType::Spline:
        for (int i = 0; i < 3; ++i) {
            const QPointF p0 = m_pts[size_t(std::max(0, i - 1))], p1 = m_pts[size_t(i)];
            const QPointF p2 = m_pts[size_t(i + 1)], p3 = m_pts[size_t(std::min(3, i + 2))];
            path.cubicTo(p1 + (p2 - p0) / 6.0, p2 - (p3 - p1) / 6.0, p2);
        }
        break;
    }
    return path;
}

QPointF LineTool::moveIcon() const
{
    return canvas()->imageToView(m_pts[3]) + QPointF(18, 18);
}

void LineTool::render()
{
    // Cada extremo con su remate: plano, redondo, flecha o flecha rellena (el uno no cambia al
    // otro). Con flecha rellena el trazo acaba antes, para que no asome por la punta.
    const ToolSettings& s = AppState::instance()->tools();
    const AppState* app = AppState::instance();
    const QColor main = m_secondary ? app->secondary() : app->primary();
    const QColor other = m_secondary ? app->primary() : app->secondary();
    const QPainterPath path = curve();
    const double w = s.brushSize;
    const double length = path.length();
    const double headSize = std::max(8.0, w * 3);
    double from = 0, to = 1;
    if (length > 0 && s.startCap == LineCap::ArrowFilled)
        from = path.percentAtLength(std::min(length / 2, headSize * 0.6));
    if (length > 0 && s.endCap == LineCap::ArrowFilled)
        to = path.percentAtLength(std::max(length / 2, length - headSize * 0.6));
    QPainterPath body = path;
    if (from > 0 || to < 1) {
        body = QPainterPath(path.pointAtPercent(from));
        constexpr int kSteps = 256;
        for (int i = 1; i <= kSteps; ++i)
            body.lineTo(path.pointAtPercent(from + (to - from) * i / kSteps));
    }
    QPainterPath openHeads, filledHeads, dots;
    auto cap = [&](LineCap c, const QPointF& at, double angle) {
        switch (c) {
        case LineCap::Arrow: openHeads.addPath(arrowHead(at, angle, w, false)); break;
        case LineCap::ArrowFilled: filledHeads.addPath(arrowHead(at, angle, w, true)); break;
        case LineCap::Round: dots.addEllipse(at, w / 2, w / 2); break;
        case LineCap::Flat: break;
        }
    };
    cap(s.startCap, m_pts[0], path.angleAtPercent(0) + 180);
    cap(s.endCap, m_pts[3], path.angleAtPercent(1));
    const QRectF extent = path.boundingRect() | openHeads.boundingRect() | filledHeads.boundingRect() | dots.boundingRect();
    const QRect region = extent.adjusted(-w * 2 - 4, -w * 2 - 4, w * 2 + 4, w * 2 + 4).toAlignedRect();
    renderVector(m_edit, region, [&](QPainter& p, bool coverage) {
        const QBrush brush = coverage ? QBrush(Qt::black) : Raster::patternBrush(s.fill, main, other);
        p.setBrush(Qt::NoBrush);
        p.setPen(strokePen(brush, Qt::FlatCap));
        p.drawPath(body);
        if (!openHeads.isEmpty()) {
            p.setPen(QPen(brush, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(openHeads);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(brush);
        if (!filledHeads.isEmpty())
            p.drawPath(filledHeads);
        if (!dots.isEmpty())
            p.drawPath(dots);
    });
    repaint();
}

void LineTool::mousePress(const ToolEvent& e)
{
    Document* doc = document();
    if (!doc || !doc->activeLayer() || (e.button != Qt::LeftButton && e.button != Qt::RightButton))
        return;
    if (m_edit.isActive()) {
        for (int i = 0; i < 4; ++i) {
            if (Handles::hit(e.viewPos, canvas()->imageToView(m_pts[size_t(i)]))) {
                m_drag = Drag::Point;
                m_dragIndex = i;
                canvas()->setToolCursor(Icons::handCursor(true));
                return;
            }
        }
        if (e.button == Qt::LeftButton && Handles::hit(e.viewPos, moveIcon(), 11)) {
            m_drag = Drag::Move;
            m_grab = e.pos;
            canvas()->setToolCursor(Icons::handCursor(true));
            return;
        }
        if (e.button == Qt::RightButton) {
            m_drag = Drag::Rotate;
            m_grab = e.pos;
            m_ptsStart = m_pts;
            return;
        }
        finish();
    }
    m_edit.begin(doc, doc->activeLayerPtr());
    m_steps.start(m_edit);
    m_secondary = e.button == Qt::RightButton;
    m_anchor = pixelPoint(e.pos);
    setInitialNodes(m_anchor, m_anchor);
    m_drag = Drag::Create;
}

void LineTool::hoverCursor(const ToolEvent& e)
{
    // Como en Paint.NET: la mano sobre los puntos de la curva (y sobre el icono de moverla).
    bool onHandle = false;
    if (m_edit.isActive()) {
        for (int i = 0; i < 4 && !onHandle; ++i)
            onHandle = Handles::hit(e.viewPos, canvas()->imageToView(m_pts[size_t(i)]));
        onHandle = onHandle || Handles::hit(e.viewPos, moveIcon(), 11);
    }
    canvas()->setToolCursor(onHandle ? Icons::handCursor(false) : cursor());
}

void LineTool::mouseMove(const ToolEvent& e)
{
    if (!m_edit.isActive() || m_drag == Drag::None) {
        hoverCursor(e);
        return;
    }
    if (m_drag == Drag::Point || m_drag == Drag::Move)
        canvas()->setToolCursor(Icons::handCursor(true));
    switch (m_drag) {
    case Drag::Create: {
        const QPointF end = pixelPoint((e.modifiers & Qt::ShiftModifier) ? snapAngle(m_anchor, e.pos) : e.pos);
        const QPointF start = (e.modifiers & Qt::AltModifier) ? m_anchor * 2 - end : m_anchor;
        setInitialNodes(start, end);
        break;
    }
    case Drag::Point:
        m_pts[size_t(m_dragIndex)] = pixelPoint(e.pos);
        break;
    case Drag::Move: {
        QPointF d = e.pos - m_grab;
        // Pixelada: de píxel en píxel (lo que queda se guarda para el siguiente paso).
        if (pixelated())
            d = QPointF(std::round(d.x()), std::round(d.y()));
        for (QPointF& p : m_pts)
            p += d;
        m_grab += d;
        break;
    }
    case Drag::Rotate: {
        QPointF c(0, 0);
        for (const QPointF& p : m_ptsStart)
            c += p / 4.0;
        const QPointF a = m_grab - c, b = e.pos - c;
        double angle = (std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180.0 / M_PI;
        if (e.modifiers & Qt::ShiftModifier)
            angle = std::round(angle / 15.0) * 15.0;
        QTransform t;
        t.translate(c.x(), c.y());
        t.rotate(angle);
        t.translate(-c.x(), -c.y());
        for (int i = 0; i < 4; ++i)
            m_pts[size_t(i)] = t.map(m_ptsStart[size_t(i)]);
        break;
    }
    case Drag::None: break;
    }
    render();
}

void LineTool::mouseRelease(const ToolEvent& e)
{
    if (m_drag == Drag::Create && m_pts[0] == m_pts[3]) {
        m_edit.cancel();
        m_steps.leave(m_edit);
    } else if (m_drag != Drag::None) {
        m_steps.changed();
        commitStep();
    }
    m_drag = Drag::None;
    hoverCursor(e);
    emit hintChanged(hint());
    repaint();
}

bool LineTool::keyPress(QKeyEvent* e)
{
    if (!m_edit.isActive())
        return false;
    if (isFinishKey(e)) {
        finish();
        return true;
    }
    const QPoint d = arrowDelta(e);
    if (!d.isNull()) {
        for (QPointF& p : m_pts)
            p += QPointF(d);
        render();
        m_steps.changed();
        return true;
    }
    auto nextCap = [](LineCap c) { return LineCap((int(c) + 1) % 4); };
    if (e->text() == QLatin1String(",")) {
        AppState::instance()->updateTools([&](ToolSettings& s) { s.startCap = nextCap(s.startCap); });
        return true;
    }
    if (e->text() == QLatin1String("/")) {
        AppState::instance()->updateTools([&](ToolSettings& s) { s.endCap = nextCap(s.endCap); });
        return true;
    }
    if (e->text() == QLatin1String(".")) {
        static const Qt::PenStyle styles[] = {Qt::SolidLine, Qt::DashLine, Qt::DotLine, Qt::DashDotLine, Qt::DashDotDotLine};
        AppState::instance()->updateTools([&](ToolSettings& s) {
            int i = 0;
            while (i < 5 && styles[i] != s.dash)
                ++i;
            s.dash = styles[(i + 1) % 5];
        });
        return true;
    }
    return false;
}

void LineTool::paintOverlay(QPainter& p)
{
    if (!m_edit.isActive() || m_drag == Drag::Create)
        return;
    if (AppState::instance()->tools().curveType == CurveType::Bezier) {
        p.setPen(QPen(QColor(0, 120, 215), 0, Qt::DashLine));
        p.drawLine(canvas()->imageToView(m_pts[0]), canvas()->imageToView(m_pts[1]));
        p.drawLine(canvas()->imageToView(m_pts[2]), canvas()->imageToView(m_pts[3]));
    }
    for (const QPointF& pt : m_pts)
        Handles::draw(p, canvas()->imageToView(pt), Handles::Shape::Circle);
    Handles::draw(p, moveIcon(), Handles::Shape::Move);
}

void LineTool::commitStep()
{
    auto st = captureState<LineState>();
    st->pts = m_pts;
    st->swapped = m_secondary;
    m_steps.commit(m_edit, name(), tr("Editar línea/curva"), st);
}

void LineTool::finish()
{
    if (!m_edit.isActive())
        return;
    commitStep();
    m_steps.finish(m_edit, tr("Finalizar línea/curva"));
    m_drag = Drag::None;
    emit hintChanged(hint());
    repaint();
}

void LineTool::beforeHistoryJump()
{
    // Lo pendiente (opciones o colores cambiados) se registra; el historial decide si se retoma.
    commitStep();
}

void LineTool::historyChanged()
{
    if (m_steps.pushing())
        return;
    const ToolStepCommand* step = m_steps.top(document());
    if (!step) {
        if (m_edit.isActive()) {
            m_steps.leave(m_edit);
            emit hintChanged(hint());
            repaint();
        }
        return;
    }
    const auto* st = static_cast<const LineState*>(step->state());
    m_restoring = true;
    restoreSettings(*st, false);
    m_restoring = false;
    m_steps.resume(m_edit, document(), step);
    m_pts = st->pts;
    m_secondary = st->swapped;
    m_drag = Drag::None;
    emit hintChanged(hint());
    repaint();
}

void LineTool::deactivate()
{
    finish();
    Tool::deactivate();
}

// ---------------------------------------------------------------------------
// Formas
// ---------------------------------------------------------------------------

ShapesTool::ShapesTool(QObject* parent)
    : Tool(parent)
{
    auto refresh = [this] {
        if (!m_edit.isActive() || m_restoring || m_creating)
            return;
        render();
        m_steps.changed();
    };
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, refresh);
    connect(AppState::instance(), &AppState::colorsChanged, this, refresh);
}

QIcon ShapesTool::icon() const { return Icons::tool(QStringLiteral("shapes"), Icons::theme({"shapes", "draw-rectangle"})); }

QCursor ShapesTool::cursor() const
{
    if (Icons::cursorStyle() == Icons::CursorStyle::PaintNet)
        return Tool::cursor();
    // Junto al puntero, la forma elegida (también las personalizadas), en negro con borde blanco
    // para que se vea sobre cualquier imagen.
    const ToolSettings s = AppState::instance()->tools();
    const QString key = s.shape == ShapeType::Custom ? QStringLiteral("shape/custom/") + s.customShape
                                                     : QStringLiteral("shape/%1").arg(int(s.shape));
    return Icons::miniCursor(key, [&s](QPainter& p, const QRectF& r) {
        const QRectF box = r.adjusted(1, 2, -1, -2);
        const QPainterPath path = s.shape == ShapeType::Custom ? toolShapePath(s, box) : shapePath(s.shape, box, 2.5);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(Qt::black, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    });
}

QString ShapesTool::hint() const
{
    return m_edit.isActive()
             ? tr("Tiradores: redimensionar (Mayús: proporción, Alt: desde el centro). Dentro: mover. "
                  "Clic derecho o fuera del borde: girar. Clic lejos de ella o Intro: terminar. A: siguiente forma.")
             : tr("Arrastra para dibujar la forma: contorno con el color principal y relleno con el secundario "
                  "(clic derecho: al revés). Mayús: proporciones iguales. Alt: desde el centro.");
}

QPointF ShapesTool::moveIcon() const
{
    const QPolygonF corners = canvas()->imageToViewTransform().map(m_box.canvasCorners());
    return Handles::moveIconPos(corners.boundingRect());
}

void ShapesTool::render()
{
    const ToolSettings& s = AppState::instance()->tools();
    const AppState* app = AppState::instance();
    const QColor main = m_secondary ? app->secondary() : app->primary();
    const QColor other = m_secondary ? app->primary() : app->secondary();
    qreal w = s.shapeStyle == ShapeStyle::Fill ? 0 : s.brushSize;
    QPainterPath path = shapeInBox(s, m_box.localRect(), m_box.transform(), &w);
    // Con línea continua, el contorno se rellena (sin los agujeros del trazo de Qt en las curvas
    // más pequeñas que el pincel); con guiones, el trazo de siempre.
    const bool solid = s.dash == Qt::SolidLine;
    const bool sharp = s.shape == ShapeType::Rectangle;
    QPainterPath outline = solid && w > 0 ? (sharp ? miterOutline(path, w) : solidOutline(path, w)) : QPainterPath();
    if (sharp && solid && w > 0) {
        // El contorno tan grueso como el lado más corto (un rectángulo estrecho con un pincel ancho):
        // lo de dentro queda sin ancho y las esquinas en punta de una vuelta de 180° salían disparadas
        // muy lejos del cuadro (una barra mucho más alta que la forma). El contorno llena el cuadro.
        const QRectF local = m_box.localRect().normalized();
        const QTransform& t = m_box.transform();
        const qreal sx = std::hypot(t.m11(), t.m12()), sy = std::hypot(t.m21(), t.m22());
        if (w >= std::min(local.width() * sx, local.height() * sy) - 1e-6) {
            QPainterPath full;
            full.addRect(local);
            outline = t.map(full);
        }
    }
    // Elipse de 1 px sin suavizado (sin girar): píxel a píxel y simétrica, como en Paint.NET 5.2
    // (con el contorno de Qt, alguna salía un píxel torcida).
    if (s.shape == ShapeType::Ellipse && !s.antialias && solid && w > 0 && w <= 1.0 && m_box.transform().type() <= QTransform::TxScale)
        pixelEllipse(m_box.transform().mapRect(m_box.localRect().normalized()), &path, &outline);
    const QRect region = path.boundingRect().adjusted(-w - 3, -w - 3, w + 3, w + 3).toAlignedRect();
    renderVector(m_edit, region, [&](QPainter& p, bool coverage) {
        const QBrush fillBrush = coverage ? QBrush(Qt::black)
                                          : Raster::patternBrush(s.fill, s.shapeStyle == ShapeStyle::OutlineFill ? other : main,
                                                                 s.shapeStyle == ShapeStyle::OutlineFill ? main : other);
        const QBrush lineBrush = coverage ? QBrush(Qt::black) : Raster::patternBrush(s.fill, main, other);
        if (s.shapeStyle != ShapeStyle::Outline) {
            p.setPen(Qt::NoPen);
            p.setBrush(fillBrush);
            p.drawPath(path);
        }
        if (s.shapeStyle != ShapeStyle::Fill && solid) {
            p.setPen(Qt::NoPen);
            p.setBrush(lineBrush);
            p.drawPath(outline);
        } else if (s.shapeStyle != ShapeStyle::Fill) {
            QPen pen = strokePen(lineBrush, Qt::SquareCap);
            pen.setWidthF(w);
            if (sharp)
                pen.setJoinStyle(Qt::MiterJoin);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen);
            p.drawPath(path);
        }
    });
    repaint();
}

void ShapesTool::mousePress(const ToolEvent& e)
{
    Document* doc = document();
    if (!doc || !doc->activeLayer() || (e.button != Qt::LeftButton && e.button != Qt::RightButton))
        return;
    if (m_edit.isActive()) {
        int handle = -1;
        bool inside = false;
        const QTransform toView = canvas()->imageToViewTransform();
        TransformBox::Mode mode = m_box.hit(e.viewPos, toView, false, &handle, &inside);
        const bool onMoveIcon = Handles::hit(e.viewPos, moveIcon(), 11);
        // Lejos de la forma (fuera de su cuadro, de sus tiradores, de la franja de girar y del icono
        // de mover), el cuadro diría «mover» (como con una selección): aquí se deja de editar y el
        // clic empieza otra forma (sin arrastrar, ninguna). Antes la forma seguía seleccionada y se
        // movía.
        const bool far = mode == TransformBox::Mode::Translate && !inside && !onMoveIcon;
        if (!far) {
            // El clic derecho gira desde cualquier sitio cerca de ella.
            if (e.button == Qt::RightButton)
                mode = m_box.hit(e.viewPos, toView, true, &handle);
            else if (mode == TransformBox::Mode::None && onMoveIcon)
                mode = TransformBox::Mode::Translate;
            if (mode != TransformBox::Mode::None) {
                m_box.begin(mode, handle, e.pos);
                return;
            }
        }
        finish();
    }
    m_edit.begin(doc, doc->activeLayerPtr());
    m_steps.start(m_edit);
    m_secondary = e.button == Qt::RightButton;
    m_start = QPointF(std::round(e.pos.x()), std::round(e.pos.y()));
    m_box.set(QRectF(m_start, QSizeF(0, 0)), QTransform());
    m_creating = true;
}

void ShapesTool::mouseMove(const ToolEvent& e)
{
    if (!m_edit.isActive()) {
        // Sin forma que editar (también después de deshacerla) no queda la flecha de girar ni la mano.
        canvas()->setToolCursor(cursor());
        return;
    }
    if (m_creating) {
        QPointF end(std::round(e.pos.x()), std::round(e.pos.y()));
        if (e.modifiers & Qt::ShiftModifier) {
            const qreal side = std::max(std::abs(end.x() - m_start.x()), std::abs(end.y() - m_start.y()));
            end = QPointF(m_start.x() + (end.x() >= m_start.x() ? side : -side),
                          m_start.y() + (end.y() >= m_start.y() ? side : -side));
        }
        const QPointF start = (e.modifiers & Qt::AltModifier) ? m_start * 2 - end : m_start;
        m_box.set(QRectF(start, end).normalized(), QTransform());
        render();
        return;
    }
    if (m_box.mode() != TransformBox::Mode::None) {
        const QTransform canvasMap = m_box.update(e.pos, e.modifiers);
        // Con la calidad de selección pixelada, la forma se mueve y cambia de tamaño píxel a píxel
        // (como Mover selección): sus bordes no quedan a medio píxel.
        if (!AppState::instance()->tools().selectionAntialias && canvasMap.type() != QTransform::TxProject)
            m_box.set(m_box.localRect(), TransformBox::snappedToPixels(canvasMap, m_box.localRect()));
        if (m_box.mode() == TransformBox::Mode::Rotate)
            canvas()->setToolCursor(Icons::rotateCursor(rotateAngle(m_box, canvas()->imageToViewTransform(), e.viewPos), true));
        render();
        return;
    }
    int handle = -1;
    const TransformBox::Mode mode = m_box.hit(e.viewPos, canvas()->imageToViewTransform(), false, &handle);
    canvas()->setToolCursor(transformCursor(mode, cursor(), rotateAngle(m_box, canvas()->imageToViewTransform(), e.viewPos)));
}

void ShapesTool::mouseRelease(const ToolEvent&)
{
    if (m_creating) {
        m_creating = false;
        if (m_box.localRect().width() < 1 || m_box.localRect().height() < 1) {
            m_edit.cancel();
            m_steps.leave(m_edit);
        } else {
            m_steps.changed();
        }
    } else if (m_box.mode() != TransformBox::Mode::None) {
        m_steps.changed();
    }
    m_box.end();
    commitStep();
    emit hintChanged(hint());
    repaint();
}

bool ShapesTool::keyPress(QKeyEvent* e)
{
    if (!m_edit.isActive()) {
        if (e->key() == Qt::Key_A) {
            const int dir = (e->modifiers() & Qt::ShiftModifier) ? -1 : 1;
            AppState::instance()->updateTools([&](ToolSettings& s) { stepShape(s, dir); });
            return true;
        }
        return false;
    }
    if (isFinishKey(e)) {
        finish();
        return true;
    }
    if (e->key() == Qt::Key_A) {
        const int dir = (e->modifiers() & Qt::ShiftModifier) ? -1 : 1;
        AppState::instance()->updateTools([&](ToolSettings& s) { stepShape(s, dir); });
        return true;
    }
    const QPoint d = arrowDelta(e);
    if (!d.isNull()) {
        m_box.set(m_box.localRect(), m_box.transform() * QTransform::fromTranslate(d.x(), d.y()));
        render();
        m_steps.changed();
        return true;
    }
    return false;
}

void ShapesTool::paintOverlay(QPainter& p)
{
    if (!m_edit.isActive() || m_creating)
        return;
    m_box.draw(p, canvas()->imageToViewTransform());
    if (m_box.mode() == TransformBox::Mode::None)
        Handles::draw(p, moveIcon(), Handles::Shape::Move);
}

void ShapesTool::commitStep()
{
    auto st = captureState<ShapeState>();
    st->rect = m_box.localRect();
    st->transform = m_box.transform();
    st->swapped = m_secondary;
    m_steps.commit(m_edit, toolShapeName(st->settings), tr("Editar forma"), st);
}

void ShapesTool::finish()
{
    if (!m_edit.isActive())
        return;
    if (!m_creating)
        commitStep();
    m_steps.finish(m_edit, tr("Finalizar forma"));
    m_creating = false;
    m_box.end();
    emit hintChanged(hint());
    repaint();
}

void ShapesTool::beforeHistoryJump()
{
    if (!m_creating)
        commitStep();
}

void ShapesTool::historyChanged()
{
    if (m_steps.pushing())
        return;
    const ToolStepCommand* step = m_steps.top(document());
    if (!step) {
        if (m_edit.isActive()) {
            m_steps.leave(m_edit);
            m_creating = false;
            m_box.end();
            emit hintChanged(hint());
            repaint();
        }
        return;
    }
    const auto* st = static_cast<const ShapeState*>(step->state());
    m_restoring = true;
    restoreSettings(*st, true);
    m_restoring = false;
    m_steps.resume(m_edit, document(), step);
    m_box.set(st->rect, st->transform);
    m_secondary = st->swapped;
    m_creating = false;
    emit hintChanged(hint());
    repaint();
}

void ShapesTool::deactivate()
{
    finish();
    Tool::deactivate();
}

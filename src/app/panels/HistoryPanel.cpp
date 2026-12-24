#include "app/panels/HistoryPanel.h"

#include "app/Icons.h"
#include "app/SmallScreen.h"
#include "app/Theme.h"
#include "core/Commands.h"
#include "core/Document.h"

#include <QAction>
#include <QApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUndoView>
#include <QVBoxLayout>

#include <utility>

namespace {

// Añade el icono de cada paso y atenúa los pasos deshechos, como Paint.NET.
class HistoryDelegate : public QStyledItemDelegate {
public:
    HistoryDelegate(QUndoGroup* group, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_group(group)
    {
    }

    QString rootIcon = QStringLiteral("document-new");

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        const QString name = index.row() == 0 ? rootIcon : HistoryIcons::iconFor(index.data().toString());
        const QIcon icon = Icons::theme(name);
        if (!icon.isNull()) {
            option->icon = icon;
            option->features |= QStyleOptionViewItem::HasDecoration;
            option->decorationSize = QSize(16, 16);
        }
        if (QUndoStack* stack = m_group->activeStack(); stack && index.row() > stack->index()) {
            QColor c = option->palette.color(QPalette::Text);
            c.setAlpha(110);
            option->palette.setColor(QPalette::Text, c);
        }
    }

private:
    QUndoGroup* m_group;
};

} // namespace

namespace {

// Las flechas de deshacer y rehacer de la ventana Historial de Paint.NET: un arco que sube y baja
// con la punta abajo (hacia atrás o hacia delante), azules y, sin nada que deshacer, grises.
QPixmap historyArrowPixmap(bool forward, const QColor& color, qreal dpr)
{
    const int side = 16;
    QPixmap pm(QSize(side, side) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    if (forward) {
        p.translate(side, 0);
        p.scale(-1, 1);
    }
    // El arco: de abajo a la derecha, por arriba, hasta la izquierda.
    QPainterPath arc;
    arc.moveTo(12.5, 12.5);
    arc.cubicTo(13.5, 6.5, 10, 3.5, 7.5, 3.5);
    arc.cubicTo(5, 3.5, 3.4, 5.2, 3.2, 8.2);
    p.setPen(QPen(color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(arc);
    // La punta, hacia abajo.
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPolygon(QPolygonF{QPointF(0.2, 7.6), QPointF(6.2, 7.6), QPointF(3.2, 12.2)});
    return pm;
}

// Rebobinar y avance rápido (ir al principio y al final), con el mismo azul que las flechas: dos
// triángulos seguidos.
QPixmap historyJumpPixmap(bool forward, const QColor& color, qreal dpr)
{
    const int side = 16;
    QPixmap pm(QSize(side, side) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    if (forward) {
        p.translate(side, 0);
        p.scale(-1, 1);
    }
    // Las esquinas, un poco redondeadas (el trazo del mismo color).
    p.setPen(QPen(color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(color);
    for (const qreal x : {1.5, 8.0})
        p.drawPolygon(QPolygonF{QPointF(x, 8), QPointF(x + 5.5, 3.5), QPointF(x + 5.5, 12.5)});
    return pm;
}

// 'jump': ir al principio o al final; si no, deshacer o rehacer un paso.
QIcon historyIcon(bool jump, bool forward)
{
    const bool dark = Theme::active().dark;
    auto draw = jump ? historyJumpPixmap : historyArrowPixmap;
    QIcon icon;
    for (qreal dpr : {1.0, 2.0}) {
        icon.addPixmap(draw(forward, dark ? QColor(0x6c, 0xae, 0xf0) : QColor(0x1f, 0x6f, 0xc5), dpr), QIcon::Normal);
        icon.addPixmap(draw(forward, dark ? QColor(0x6a, 0x6a, 0x6a) : QColor(0xa8, 0xa8, 0xa8), dpr), QIcon::Disabled);
    }
    return icon;
}

} // namespace

HistoryPanel::HistoryPanel(QUndoGroup* group, QAction* undo, QAction* redo, QWidget* parent)
    : QWidget(parent)
    , m_group(group)
    , m_view(new QUndoView(group, this))
{
    m_view->setItemDelegate(new HistoryDelegate(group, m_view));
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setUniformItemSizes(true);
    // Los nombres largos se acortan con «…» (antes salía una barra de desplazamiento horizontal).
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setTextElideMode(Qt::ElideRight);
    m_view->viewport()->installEventFilter(this);

    // Franja de botones de abajo (con el aspecto de Paint.NET, de otro color y con una línea).
    auto* strip = new QWidget(this);
    m_strip = strip;
    strip->setObjectName(QStringLiteral("PanelButtons"));
    auto* buttons = new QHBoxLayout(strip);
    buttons->setContentsMargins(2, 2, 2, 2);
    buttons->setSpacing(0);
    // Apagados en el extremo al que llevan, a la vez que deshacer y rehacer (siguen a su acción).
    auto jumpButton = [this](QAction* step, const QString& tip, bool toEnd) {
        auto* b = new QToolButton(this);
        b->setObjectName(toEnd ? QStringLiteral("HistoryToEnd") : QStringLiteral("HistoryToStart"));
        b->setIcon(historyIcon(true, toEnd));
        b->setEnabled(step->isEnabled());
        connect(step, &QAction::changed, b, [b, step] { b->setEnabled(step->isEnabled()); });
        connect(Theme::notifier(), &Theme::Notifier::changed, b, [b, toEnd] { b->setIcon(historyIcon(true, toEnd)); });
        b->setToolTip(tip);
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, this, [this, toEnd] {
            QUndoStack* stack = m_group->activeStack();
            if (!stack)
                return;
            emit aboutToJump();
            stack->setIndex(toEnd ? stack->count() : 0);
        });
        return b;
    };
    m_jumps.append(jumpButton(undo, tr("Volver al principio"), false));
    buttons->addWidget(m_jumps.last());
    // Con las flechas de la ventana Historial de Paint.NET (no las del menú Edición): los botones
    // siguen a la acción (activada o no, su texto) y la ejecutan.
    for (QAction* a : {undo, redo}) {
        auto* b = new QToolButton(this);
        const bool forward = a == redo;
        b->setAutoRaise(true);
        b->setIcon(historyIcon(false, forward));
        auto sync = [b, a] {
            b->setEnabled(a->isEnabled());
            b->setToolTip(a->toolTip());
            b->setVisible(a->isVisible());
        };
        sync();
        connect(a, &QAction::changed, b, sync);
        connect(b, &QToolButton::clicked, a, &QAction::trigger);
        connect(Theme::notifier(), &Theme::Notifier::changed, b, [b, forward] { b->setIcon(historyIcon(false, forward)); });
        buttons->addWidget(b);
    }
    m_jumps.append(jumpButton(redo, tr("Avanzar hasta el final"), true));
    buttons->addWidget(m_jumps.last());
    buttons->addStretch();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_view, 1);
    layout->addWidget(strip);

    // Con un filtro, los pasos que no son de este editor se esconden (también los que llegan).
    auto refilter = [this] {
        if (m_filter != Filter::All)
            applyFilter();
    };
    connect(m_view->model(), &QAbstractItemModel::rowsInserted, this, refilter);
    connect(m_view->model(), &QAbstractItemModel::modelReset, this, refilter);
    connect(m_view->model(), &QAbstractItemModel::layoutChanged, this, refilter);
    connect(group, &QUndoGroup::activeStackChanged, this, refilter);
    connect(group, &QUndoGroup::indexChanged, this, refilter);
}

void HistoryPanel::setFilter(Filter filter)
{
    m_filter = filter;
    applyFilter();
}

void HistoryPanel::applyFilter()
{
    QUndoStack* stack = m_group->activeStack();
    const int rows = m_view->model() ? m_view->model()->rowCount() : 0;
    for (int row = 1; row < rows; ++row) {
        bool hide = false;
        if (stack && m_filter != Filter::All && row - 1 < stack->count()) {
            const bool gif = History::isGifStep(stack->command(row - 1));
            hide = m_filter == Filter::Gif ? !gif : gif;
        }
        m_view->setRowHidden(row, hide);
    }
}

void HistoryPanel::setJumpButtonsVisible(bool on)
{
    for (QWidget* b : std::as_const(m_jumps))
        b->setVisible(on);
}

void HistoryPanel::setCollabAction(QAction* action)
{
    auto* b = new QToolButton(m_strip);
    b->setObjectName(QStringLiteral("HistoryCollabButton"));
    b->setDefaultAction(action);
    b->setAutoRaise(true);
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_strip->layout()->addWidget(b);
    auto sync = [b, action] { b->setVisible(action->isVisible()); };
    connect(action, &QAction::changed, b, sync);
    sync();
}

void HistoryPanel::setDocument(Document* doc)
{
    auto* delegate = static_cast<HistoryDelegate*>(m_view->itemDelegate());
    if (doc) {
        m_view->setEmptyLabel(doc->historyRootLabel());
        delegate->rootIcon = doc->filePath().isEmpty() ? QStringLiteral("document-new") : QStringLiteral("document-open");
    }
    m_view->viewport()->update();
}

bool HistoryPanel::eventFilter(QObject* obj, QEvent* e)
{
    // Con el dedo: un toque elige el paso al levantar el dedo y arrastrar desplaza la lista. Antes el
    // paso se elegía al tocar, y arrastrar para desplazar saltaba de paso en paso o no hacía nada.
    if (obj == m_view->viewport() && SmallScreen::kinetic()) {
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            auto* me = static_cast<QMouseEvent*>(e);
            if (me->button() != Qt::LeftButton)
                break;
            m_tapPos = me->position().toPoint();
            const QModelIndex index = m_view->indexAt(m_tapPos);
            m_tapRow = index.isValid() ? index.row() : -1;
            return true;
        }
        case QEvent::MouseMove:
            if (static_cast<QMouseEvent*>(e)->buttons() & Qt::LeftButton)
                return true;
            break;
        case QEvent::MouseButtonRelease: {
            auto* me = static_cast<QMouseEvent*>(e);
            if (me->button() != Qt::LeftButton)
                break;
            const int row = std::exchange(m_tapRow, -1);
            const QPoint pos = me->position().toPoint();
            QUndoStack* stack = m_group->activeStack();
            const QModelIndex index = m_view->indexAt(pos);
            if (!stack || row < 0 || !index.isValid() || index.row() != row
                || (pos - m_tapPos).manhattanLength() > 2 * QApplication::startDragDistance())
                return true;
            emit aboutToJump();
            // Como con el ratón: tocar el paso actual lo deshace.
            stack->setIndex(row == stack->index() && row > 0 ? row - 1 : row);
            return true;
        }
        default:
            break;
        }
        return QWidget::eventFilter(obj, e);
    }
    if (obj == m_view->viewport() && e->type() == QEvent::MouseButtonPress) {
        emit aboutToJump();
        auto* me = static_cast<QMouseEvent*>(e);
        QUndoStack* stack = m_group->activeStack();
        const QModelIndex index = m_view->indexAt(me->position().toPoint());
        if (stack && index.isValid() && me->button() == Qt::LeftButton && index.row() == stack->index()
            && stack->index() > 0) {
            stack->setIndex(stack->index() - 1);
            return true;
        }
    }
    return QWidget::eventFilter(obj, e);
}

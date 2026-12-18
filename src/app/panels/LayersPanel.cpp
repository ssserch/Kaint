#include "app/panels/LayersPanel.h"

#include "app/Theme.h"

#include <QGuiApplication>

#include "app/Icons.h"

#include "app/Animations.h"
#include "core/Document.h"
#include "core/Raster.h"

#include <QAction>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QScrollBar>
#include <QMouseEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QMenu>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <cmath>
#include <algorithm>
#include <functional>

namespace {

constexpr int kRowHeight = 50;
constexpr int kThumb = 42;
constexpr int VisibleRole = Qt::UserRole + 1;
constexpr int ThumbRole = Qt::UserRole + 2;
constexpr int LinkedRole = Qt::UserRole + 3;
// Desplazamiento vertical de la fila mientras se desliza a su sitio nuevo.
constexpr int OffsetRole = Qt::UserRole + 4;
// Fila que se arrastra en vivo: no se pinta (la sustituye su imagen, que sigue al ratón).
constexpr int DraggedRole = Qt::UserRole + 5;
// La capa tiene la transparencia bloqueada (Alpha-Lock): un candado junto a la casilla.
constexpr int AlphaLockRole = Qt::UserRole + 6;
// Capa 3D: la fila en rojo (más clara u oscura según el tema; elegida, como la selección pero roja)
// y «(3D)» en negrita delante del nombre.
constexpr int Layer3DRole = Qt::UserRole + 7;

class LayerDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<void(int row, bool ctrl)> onToggle;

    static QRect checkRect(const QRect& item)
    {
        return QRect(item.right() - 24, item.center().y() - 9, 18, 18);
    }

    // (Estrecha: las filas ocupan el ancho de la lista y el nombre se recorta con «…» según el que
    // haya; con 180 px, en una ventana más estrecha salía una barra para desplazarse a los lados.)
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {kThumb + 60, kRowHeight}; }

    void paint(QPainter* p, const QStyleOptionViewItem& optionIn, const QModelIndex& index) const override
    {
        if (index.data(DraggedRole).toBool())
            return;
        QStyleOptionViewItem option(optionIn);
        // Una fila que se desliza no está donde el puntero: no se resalta al pasar por encima.
        const int offset = qRound(index.data(OffsetRole).toReal());
        option.rect.translate(0, offset);
        if (offset != 0)
            option.state &= ~QStyle::State_MouseOver;
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        const QWidget* w = option.widget;
        QStyle* style = w ? w->style() : QApplication::style();
        // Mientras se desliza, con su fondo: si no, al cruzarse con otra se veían las dos mezcladas.
        if (offset != 0)
            p->fillRect(option.rect, option.palette.color(QPalette::Base));
        opt.text.clear();
        opt.icon = QIcon();
        const bool is3d = index.data(Layer3DRole).toBool();
        if (is3d) {
            // El fondo lo pone la fila (algunos estilos pintan la selección con su propio azul): como la
            // selección del tema (su relleno, su borde y sus esquinas), en rojo; sin elegir, un rojo suave.
            const Theme::Spec theme = Theme::active();
            const QColor hl = option.palette.color(QPalette::Highlight);
            const bool dark = option.palette.color(QPalette::Base).lightness() < 128;
            // (El relleno, un rojo no tan puro; el borde, siempre distinto de él: más claro con los
            // temas oscuros y más oscuro con los claros, como el de la selección.)
            const auto red = [](const QColor& c, int minSaturation, int maxSaturation) {
                return QColor::fromHsv(0, std::clamp(c.hsvSaturation(), minSaturation, maxSaturation), c.value(), c.alpha());
            };
            const bool selected3d = option.state & QStyle::State_Selected;
            const QColor fill = selected3d ? red(theme.selection.isValid() ? theme.selection : hl, 90, 150)
                                           : (dark ? QColor(78, 36, 38) : QColor(255, 236, 236));
            QColor border = selected3d ? red(theme.selectionBorder.isValid() ? theme.selectionBorder : hl.darker(130), 150, 210)
                                       : (dark ? QColor(140, 60, 62) : QColor(232, 170, 170));
            if (std::abs(border.value() - fill.value()) < 50)
                border = dark ? QColor::fromHsv(0, 170, std::min(255, fill.value() + 70)) : QColor::fromHsv(0, 190, std::max(0, fill.value() - 90));
            const qreal radius = std::clamp(theme.radius, 2, 4);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(border, 1));
            p->setBrush(fill);
            p->drawRoundedRect(QRectF(option.rect).adjusted(1.5, 1.5, -1.5, -1.5), radius, radius);
            p->restore();
            opt.state &= ~QStyle::State_Selected;
        }
        style->drawControl(QStyle::CE_ItemViewItem, &opt, p, w);
        // Capa que se mueve junto con la activa: resaltada más suave.
        if (index.data(LinkedRole).toBool() && !(option.state & QStyle::State_Selected)) {
            QColor linked = option.palette.color(QPalette::Highlight);
            linked.setAlpha(90);
            p->fillRect(option.rect, linked);
        }

        const QRect r = option.rect;
        const QRect thumbBox(r.left() + 4, r.top() + (r.height() - kThumb) / 2, kThumb, kThumb);
        const QImage thumb = index.data(ThumbRole).value<QImage>();
        if (!thumb.isNull()) {
            const QSizeF size = QSizeF(thumb.size()) / thumb.devicePixelRatio();
            const QRectF target(thumbBox.left() + (kThumb - size.width()) / 2, thumbBox.top() + (kThumb - size.height()) / 2,
                                size.width(), size.height());
            p->drawImage(target, thumb);
            p->setPen(option.palette.color(QPalette::Mid));
            p->drawRect(target.adjusted(-0.5, -0.5, 0.5, 0.5));
        }

        const bool selected = option.state & QStyle::State_Selected;
        p->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
        const bool locked = index.data(AlphaLockRole).toBool();
        const int textLeft = thumbBox.right() + 8;
        const int textRight = (locked ? checkRect(r).left() - 24 : checkRect(r).left() - 6);
        const QRect textRect(textLeft, r.top(), std::max(0, textRight - textLeft), r.height());
        if (locked) {
            const QRect lock(checkRect(r).left() - 20, r.top() + (r.height() - 16) / 2, 16, 16);
            Icons::theme({"object-locked", "lock"}).paint(p, lock);
        }
        QRect nameRect = textRect;
        if (is3d) {
            QFont bold = option.font;
            bold.setBold(true);
            const QString tag = QStringLiteral("(3D) ");
            p->save();
            p->setFont(bold);
            p->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft, tag);
            p->restore();
            nameRect.setLeft(nameRect.left() + QFontMetrics(bold).horizontalAdvance(tag));
        }
        p->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft,
                    option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, std::max(0, nameRect.width())));

        QStyleOptionButton check;
        check.rect = checkRect(r);
        check.state = QStyle::State_Enabled | (index.data(VisibleRole).toBool() ? QStyle::State_On : QStyle::State_Off);
        style->drawPrimitive(QStyle::PE_IndicatorCheckBox, &check, p, w);
    }

    bool editorEvent(QEvent* e, QAbstractItemModel*, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) {
            auto* me = static_cast<QMouseEvent*>(e);
            if (checkRect(option.rect).adjusted(-4, -4, 4, 4).contains(me->position().toPoint()))
                return true;
        }
        if (e->type() == QEvent::MouseButtonRelease) {
            auto* me = static_cast<QMouseEvent*>(e);
            if (checkRect(option.rect).adjusted(-4, -4, 4, 4).contains(me->position().toPoint())) {
                if (onToggle)
                    onToggle(index.row(), me->modifiers() & Qt::ControlModifier);
                return true;
            }
        }
        return false;
    }
};

} // namespace

LayersPanel::LayersPanel(const QList<QAction*>& actions, QWidget* parent)
    : QWidget(parent)
    , m_list(new QListWidget(this))
{
    auto* delegate = new LayerDelegate(m_list);
    delegate->onToggle = [this](int row, bool ctrl) {
        if (ctrl)
            emit soloRequested(layerForRow(row));
        else
            emit visibilityToggled(layerForRow(row));
    };
    m_list->setItemDelegate(delegate);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setUniformItemSizes(true);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->viewport()->installEventFilter(this);

    auto* strip = new QWidget(this);
    strip->setObjectName(QStringLiteral("PanelButtons"));
    auto* buttons = new QHBoxLayout(strip);
    buttons->setContentsMargins(2, 2, 2, 2);
    buttons->setSpacing(0);
    m_actions = actions;
    for (QAction* a : actions) {
        auto* b = new QToolButton(strip);
        b->setDefaultAction(a);
        b->setAutoRaise(true);
        b->setIconSize(QSize(16, 16));
        buttons->addWidget(b);
        // El candado: el que se puede marcar y no está en el menú de la ventana con otro nombre.
        if (a->isCheckable() && a->objectName() == QLatin1String("alphaLock"))
            m_lockButton = b;
        // La capa nueva: con Mayús+clic, 3D; con el clic derecho, a elegir.
        if (a->objectName() == QLatin1String("addLayer")) {
            m_addButton = b;
            b->installEventFilter(this);
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b, &QWidget::customContextMenuRequested, this, [this, a, b](const QPoint& pos) {
                if (!m_addLayer3D || !a->isEnabled())
                    return;
                QMenu menu(this);
                menu.addAction(Icons::theme({"layer-new"}), tr("Capa normal"), a, &QAction::trigger);
                menu.addAction(Icons::theme({"layer-new"}), tr("Capa 3D"), m_addLayer3D, &QAction::trigger);
                menu.exec(b->mapToGlobal(pos));
            });
        }
    }
    buttons->addStretch();
    if (m_lockButton)
        m_lockButton->hide();
    // Clic derecho en una capa: la elige y muestra lo de los botones (también el candado).
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int row = m_list->indexAt(pos).row();
        if (row >= 0 && m_doc)
            m_doc->setActiveIndex(layerForRow(row));
        showLayerMenu(m_list->viewport()->mapToGlobal(pos));
    });

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_list, 1);
    layout->addWidget(strip);

    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_doc && row >= 0)
            m_doc->setActiveIndex(layerForRow(row));
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] { emit propertiesRequested(); });

    // Línea que marca dónde quedará la capa que se arrastra.
    m_dropLine = new QWidget(m_list->viewport());
    m_dropLine->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dropLine->setAutoFillBackground(true);
    m_dropLine->setBackgroundRole(QPalette::Highlight);
    m_dropLine->hide();

    m_thumbTimer.setSingleShot(true);
    m_thumbTimer.setInterval(250);
    connect(&m_thumbTimer, &QTimer::timeout, this, &LayersPanel::updateThumbnails);

    // Con el ratón por encima o por debajo de la lista, se desplaza mientras se arrastra.
    m_dragScroll.setInterval(60);
    connect(&m_dragScroll, &QTimer::timeout, this, [this] {
        QScrollBar* bar = m_list->verticalScrollBar();
        const int h = m_list->viewport()->height();
        const int step = m_lastDragY < 0 ? -1 : m_lastDragY >= h ? 1 : 0;
        if (!m_dragging || step == 0 || bar->value() + step < bar->minimum() || bar->value() + step > bar->maximum()) {
            m_dragScroll.stop();
            return;
        }
        bar->setValue(bar->value() + step);
        if (m_ghost)
            updateLiveDrag(m_lastDragY);
        else
            showDropLine(targetRowAt(m_lastDragY));
    });
}

void LayersPanel::setLockButtonVisible(bool on)
{
    if (m_lockButton)
        m_lockButton->setVisible(on);
}

void LayersPanel::showLayerMenu(const QPoint& globalPos)
{
    if (!m_doc)
        return;
    QMenu menu(this);
    for (QAction* a : std::as_const(m_actions)) {
        // El candado y las propiedades, en su propio apartado.
        if (a->isCheckable() || a->objectName() == QLatin1String("layerProps"))
            menu.addSeparator();
        menu.addAction(a);
    }
    menu.exec(globalPos);
}

bool LayersPanel::eventFilter(QObject* obj, QEvent* e)
{
    if (obj == m_addButton && e->type() == QEvent::MouseButtonPress && m_addLayer3D) {
        const auto* me = static_cast<QMouseEvent*>(e);
        if (me->button() == Qt::LeftButton && (me->modifiers() & Qt::ShiftModifier) && m_addButton->isEnabled()) {
            m_addLayer3D->trigger();
            return true;
        }
    }
    if (obj != m_list->viewport() || !m_doc)
        return QWidget::eventFilter(obj, e);
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* me = static_cast<QMouseEvent*>(e);
        const int row = m_list->indexAt(me->position().toPoint()).row();
        if (m_linking && me->button() == Qt::LeftButton && (me->modifiers() & Qt::ControlModifier) && row >= 0) {
            // Ctrl+clic: la capa se añade o se quita de las que se mueven con la activa.
            const LayerPtr layer = m_doc->layerPtr(layerForRow(row));
            QList<LayerPtr> linked = m_doc->linkedLayers();
            if (layer && layer != m_doc->activeLayerPtr()) {
                if (!linked.removeOne(layer))
                    linked.append(layer);
                m_doc->setLinkedLayers(linked);
            }
            m_linkClick = true;
            m_dragRow = -1;
            return true;
        }
        m_dragRow = me->button() == Qt::LeftButton ? row : -1;
        m_pressPos = me->position().toPoint();
        m_dragging = false;
        break;
    }
    case QEvent::MouseMove: {
        auto* me = static_cast<QMouseEvent*>(e);
        if (m_dragRow >= 0 && (me->buttons() & Qt::LeftButton)) {
            if (!m_dragging && (me->position().toPoint() - m_pressPos).manhattanLength() > QApplication::startDragDistance()) {
                m_dragging = true;
                if (!m_dropLineMode)
                    startLiveDrag();
            }
            if (m_dragging) {
                m_lastDragY = me->position().toPoint().y();
                if (m_ghost) {
                    updateLiveDrag(m_lastDragY);
                } else {
                    m_list->viewport()->setCursor(Qt::DragMoveCursor);
                    showDropLine(targetRowAt(m_lastDragY));
                }
                if (m_lastDragY < 0 || m_lastDragY >= m_list->viewport()->height())
                    m_dragScroll.start();
                return true;
            }
        }
        break;
    }
    case QEvent::MouseButtonRelease: {
        auto* me = static_cast<QMouseEvent*>(e);
        if (m_linkClick) {
            m_linkClick = false;
            return true;
        }
        if (m_dragging) {
            m_dragScroll.stop();
            m_list->viewport()->unsetCursor();
            m_dropLine->hide();
            const int target = m_ghost ? m_liveTarget : targetRowAt(me->position().toPoint().y());
            const int from = layerForRow(m_dragRow);
            const int to = layerForRow(target);
            // Como la tira de imágenes de arriba: al soltar, la capa se desliza desde donde quedó la
            // fila que se arrastraba hasta su sitio (antes aparecía allí de golpe).
            const Layer* dragged = m_doc->layer(from);
            qreal glide = 0;
            if (m_ghost && target >= 0 && target < m_list->count())
                glide = m_ghost->y() - m_list->visualRect(m_list->model()->index(target, 0)).top();
            if (m_ghost)
                finishLiveDrag();
            m_dragging = false;
            m_dragRow = -1;
            if (from != to) {
                // Las demás filas ya se ven en su sitio nuevo: al rehacer la lista no se deslizan.
                if (!m_dropLineMode)
                    m_rowLayers.clear();
                emit moveRequested(from, to);
            }
            if (!m_dropLineMode && dragged && std::abs(glide) >= 1)
                glideRow(dragged, glide);
            return true;
        }
        m_dragRow = -1;
        break;
    }
    default:
        break;
    }
    return QWidget::eventFilter(obj, e);
}

int LayersPanel::targetRowAt(int y) const
{
    // La fila bajo el puntero o, por encima o por debajo de la lista, la primera o la última.
    const int row = m_list->indexAt(QPoint(m_list->viewport()->width() / 2, y)).row();
    if (row >= 0)
        return row;
    const QRect first = m_list->visualRect(m_list->model()->index(0, 0));
    return y < first.top() ? 0 : m_list->count() - 1;
}

void LayersPanel::startLiveDrag()
{
    // La fila se cambia por su imagen, que sigue al ratón; las demás se apartan para dejarle
    // sitio donde quedaría (como en paint.js).
    if (m_dragRow < 0 || m_dragRow >= m_list->count())
        return;
    // Las filas que aún se deslizaban (una capa recién añadida) se quedan en su sitio.
    if (m_slide)
        m_slide->stop();
    endSlideGhost();
    for (int row = 0; row < m_list->count(); ++row)
        m_list->item(row)->setData(OffsetRole, 0.0);
    const QRect r = m_list->visualRect(m_list->model()->index(m_dragRow, 0));
    m_ghost = new QLabel(m_list->viewport());
    m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_ghost->setPixmap(m_list->viewport()->grab(r));
    m_ghost->setGeometry(r);
    m_ghost->setFrameShape(QFrame::NoFrame);
    m_ghost->show();
    m_ghost->raise();
    m_grabOffset = m_pressPos.y() - r.top();
    m_liveTarget = m_dragRow;
    m_list->item(m_dragRow)->setData(DraggedRole, true);
    m_list->viewport()->setCursor(Qt::ClosedHandCursor);
}

void LayersPanel::updateLiveDrag(int y)
{
    if (!m_ghost)
        return;
    const int h = m_ghost->height();
    const int top = std::clamp(y - m_grabOffset, -h / 2, m_list->viewport()->height() - h / 2);
    m_ghost->move(m_ghost->x(), top);
    const int target = targetRowAt(top + h / 2);
    if (target == m_liveTarget)
        return;
    m_liveTarget = target;
    // Las filas entre la de origen y la de destino se mueven una fila hacia el hueco.
    const int rowHeight = h;
    QHash<int, std::pair<qreal, qreal>> moves;
    for (int row = 0; row < m_list->count(); ++row) {
        if (row == m_dragRow)
            continue;
        qreal want = 0;
        if (m_dragRow < target && row > m_dragRow && row <= target)
            want = -rowHeight;
        else if (m_dragRow > target && row >= target && row < m_dragRow)
            want = rowHeight;
        const qreal now = m_list->item(row)->data(OffsetRole).toReal();
        if (now != want)
            moves.insert(row, {now, want});
    }
    if (m_makeRoom)
        m_makeRoom->stop();
    m_makeRoom = Animations::run(this, 0.0, 1.0, Animations::kListMove, Animations::listMoveCurve(), [this, moves](qreal v) {
        for (auto it = moves.constBegin(); it != moves.constEnd(); ++it)
            if (QListWidgetItem* item = m_list->item(it.key()))
                item->setData(OffsetRole, it->first + (it->second - it->first) * v);
        m_list->viewport()->update();
    });
}

void LayersPanel::finishLiveDrag()
{
    if (m_makeRoom)
        m_makeRoom->stop();
    delete m_ghost;
    m_ghost = nullptr;
    for (int row = 0; row < m_list->count(); ++row) {
        m_list->item(row)->setData(OffsetRole, 0.0);
        m_list->item(row)->setData(DraggedRole, false);
    }
    m_liveTarget = -1;
    m_list->viewport()->update();
}

void LayersPanel::showDropLine(int targetRow)
{
    // Hacia abajo queda debajo de la fila de destino; hacia arriba, encima.
    if (targetRow < 0 || targetRow == m_dragRow) {
        m_dropLine->hide();
        return;
    }
    const QRect r = m_list->visualRect(m_list->model()->index(targetRow, 0));
    const int y = targetRow > m_dragRow ? r.bottom() : r.top();
    m_dropLine->setGeometry(r.left() + 2, y - 1, r.width() - 4, 3);
    m_dropLine->show();
    m_dropLine->raise();
}

void LayersPanel::setLinkingEnabled(bool on)
{
    m_linking = on;
    if (!on && m_doc)
        m_doc->setLinkedLayers({});
}

void LayersPanel::syncLinked()
{
    if (!m_doc)
        return;
    const QList<LayerPtr>& linked = m_doc->linkedLayers();
    for (int row = 0; row < m_list->count(); ++row)
        m_list->item(row)->setData(LinkedRole, linked.contains(m_doc->layerPtr(layerForRow(row))));
}

int LayersPanel::rowForLayer(int index) const
{
    return m_doc ? m_doc->layerCount() - 1 - index : -1;
}

int LayersPanel::layerForRow(int row) const
{
    return m_doc ? m_doc->layerCount() - 1 - row : -1;
}

void LayersPanel::setDocument(Document* doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    // Al cambiar de imagen no se anima nada.
    if (doc != m_doc)
        m_rowLayers.clear();
    m_doc = doc;
    if (m_doc) {
        connect(m_doc, &Document::layersChanged, this, &LayersPanel::rebuild);
        connect(m_doc, &Document::sizeChanged, this, &LayersPanel::rebuild);
        connect(m_doc, &Document::activeLayerChanged, this, &LayersPanel::syncSelection);
        connect(m_doc, &Document::linkedLayersChanged, this, &LayersPanel::syncLinked);
        connect(m_doc, &Document::layerPixelsChanged, this, [this](int index) {
            m_dirty.insert(index);
            if (!m_thumbTimer.isActive())
                m_thumbTimer.start();
        });
    }
    rebuild();
}

void LayersPanel::rebuild()
{
    // Si la lista cambia mientras se arrastra (deshacer, otra imagen...), el arrastre se anula.
    if (m_ghost) {
        finishLiveDrag();
        m_dragging = false;
        m_dragRow = -1;
        m_dragScroll.stop();
        m_list->viewport()->unsetCursor();
    }
    // Se conserva el desplazamiento: marcar la casilla de otra capa no debe saltar a la activa.
    const QSignalBlocker block(m_list);
    const int scroll = m_list->verticalScrollBar()->value();
    const bool sameCount = m_doc && m_list->count() == m_doc->layerCount();
    m_list->clear();
    m_dirty.clear();
    const QList<const Layer*> before = std::exchange(m_rowLayers, {});
    if (!m_doc)
        return;
    for (int row = 0; row < m_doc->layerCount(); ++row) {
        const Layer* l = m_doc->layer(layerForRow(row));
        m_rowLayers.append(l);
        auto* item = new QListWidgetItem(l->props.name, m_list);
        item->setData(VisibleRole, l->props.visible);
        item->setData(AlphaLockRole, l->props.alphaLock);
        item->setData(Layer3DRole, bool(l->props.scene3d));
        item->setToolTip(tr("%1\nOpacidad: %2 · Fusión: %3")
                             .arg(l->props.name)
                             .arg(l->props.opacity)
                             .arg(blendModeName(l->props.blend))
                         + (l->props.alphaLock ? QStringLiteral("\n") + tr("Transparencia bloqueada") : QString()));
        m_dirty.insert(layerForRow(row));
    }
    updateThumbnails();
    syncSelection();
    syncLinked();
    if (sameCount) {
        m_list->doItemsLayout();
        m_list->verticalScrollBar()->setValue(scroll);
    }
    slideMovedRows(before);
}

void LayersPanel::slideMovedRows(const QList<const Layer*>& before)
{
    // Como la lista de capas de paint.js: las que cambian de sitio (al subirlas, bajarlas,
    // arrastrarlas o al añadir y quitar otras) se deslizan desde donde estaban.
    // Si aún se deslizaban (bajar la capa otra vez antes de que llegue), cada una sigue desde donde
    // se veía en vez de saltar a su fila y volver a empezar.
    QHash<const Layer*, qreal> carried;
    if (m_slide && m_slide->state() == QAbstractAnimation::Running)
        for (auto it = m_slideFrom.constBegin(); it != m_slideFrom.constEnd(); ++it)
            carried.insert(it.key(), it.value() * m_slideAt);
    m_slideFrom.clear();
    if (m_slide)
        m_slide->stop();
    endSlideGhost();
    if (before.isEmpty() || m_list->count() == 0 || !Animations::enabled())
        return;
    const int rowHeight = m_list->visualRect(m_list->model()->index(0, 0)).height();
    QHash<int, qreal> start;
    for (int row = 0; row < m_rowLayers.size(); ++row) {
        const int old = int(before.indexOf(m_rowLayers[row]));
        if (old < 0)
            continue;
        const qreal offset = qreal(old - row) * rowHeight + carried.value(m_rowLayers[row], 0.0);
        if (std::abs(offset) >= 0.5) {
            start.insert(row, offset);
            m_slideFrom.insert(m_rowLayers[row], offset);
        }
    }
    if (start.isEmpty())
        return;
    // La elegida va por encima: su imagen (ya en su sitio nuevo) se desliza y la fila no se pinta.
    endSlideGhost();
    const int activeRow = m_list->currentRow();
    QRect ghostRect;
    qreal ghostStart = 0;
    if (start.contains(activeRow)) {
        ghostRect = m_list->visualRect(m_list->model()->index(activeRow, 0));
        ghostStart = start.value(activeRow);
        m_slideGhost = new QLabel(m_list->viewport());
        m_slideGhost->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_slideGhost->setFrameShape(QFrame::NoFrame);
        m_slideGhost->setPixmap(m_list->viewport()->grab(ghostRect));
        m_slideGhost->setGeometry(ghostRect.translated(0, qRound(ghostStart)));
        m_slideGhost->show();
        m_slideGhost->raise();
        m_list->item(activeRow)->setData(DraggedRole, true);
    }
    const int slideTime = Animations::kListMove + 80;
    m_slideAt = 1.0;
    m_slide = Animations::run(this, 1.0, 0.0, slideTime, Animations::listMoveCurve(), [this, start, ghostRect, ghostStart](qreal v) {
        m_slideAt = v;
        for (auto it = start.constBegin(); it != start.constEnd(); ++it)
            if (QListWidgetItem* item = m_list->item(it.key()))
                item->setData(OffsetRole, it.value() * v);
        if (m_slideGhost)
            m_slideGhost->move(ghostRect.left(), ghostRect.top() + qRound(ghostStart * v));
        if (v <= 0.0)
            endSlideGhost();
        m_list->viewport()->update();
    });
    m_slideRow = m_slideGhost ? activeRow : -1;
}

void LayersPanel::endSlideGhost()
{
    // La imagen de la capa elegida que se deslizaba se quita y su fila vuelve a verse (al terminar o
    // al cortarse la animación).
    delete m_slideGhost;
    if (m_slideRow >= 0 && !m_ghost)
        if (QListWidgetItem* item = m_list->item(m_slideRow))
            item->setData(DraggedRole, false);
    m_slideRow = -1;
}

void LayersPanel::glideRow(const Layer* layer, qreal offset)
{
    if (!Animations::enabled())
        return;
    const int row = int(m_rowLayers.indexOf(layer));
    if (row < 0 || row >= m_list->count())
        return;
    if (m_slide)
        m_slide->stop();
    endSlideGhost();
    m_slideFrom = {{layer, offset}};
    m_slideAt = 1.0;
    m_slide = Animations::run(this, 1.0, 0.0, Animations::kListMove + 60, Animations::listMoveCurve(), [this, row, offset](qreal v) {
        m_slideAt = v;
        if (QListWidgetItem* item = m_list->item(row))
            item->setData(OffsetRole, offset * v);
        m_list->viewport()->update();
    });
}

void LayersPanel::syncSelection()
{
    if (!m_doc)
        return;
    const QSignalBlocker block(m_list);
    m_list->setCurrentRow(rowForLayer(m_doc->activeIndex()));
}

void LayersPanel::refreshThumbnails()
{
    if (!m_doc)
        return;
    for (int i = 0; i < m_doc->layerCount(); ++i)
        m_dirty.insert(i);
    updateThumbnails();
}

void LayersPanel::updateThumbnails()
{
    if (!m_doc)
        return;
    // Mientras se pinta o se arrastra algo, espera a que se suelte el botón (como la de la pestaña).
    if (QGuiApplication::mouseButtons() != Qt::NoButton) {
        m_thumbTimer.start(150);
        return;
    }
    m_thumbTimer.setInterval(250);
    const qreal dpr = devicePixelRatioF();
    for (int index : std::as_const(m_dirty)) {
        QListWidgetItem* item = m_list->item(rowForLayer(index));
        const Layer* l = m_doc->layer(index);
        if (!item || !l)
            continue;
        QImage thumb = Raster::thumbnail(l->image, QSize(kThumb, kThumb) * dpr);
        thumb.setDevicePixelRatio(dpr);
        item->setData(ThumbRole, thumb);
    }
    m_dirty.clear();
}

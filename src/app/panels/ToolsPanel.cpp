#include "app/panels/ToolsPanel.h"

#include "app/AppState.h"
#include "app/Customization.h"
#include "app/tools/ToolManager.h"
#include "app/widgets/ColorWidgets.h"

#include <QApplication>
#include <QButtonGroup>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDrag>
#include <QEvent>
#include <QLabel>
#include <QGuiApplication>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTimer>
#include <QToolButton>

#include <cmath>

namespace {
constexpr int kMargin = 2;
constexpr int kSpacing = 1;
// Los colores debajo de las herramientas: los cuadros de Colores, con un hueco encima.
constexpr int kSwatch = 56;
constexpr int kColorsGap = 4;
const QString kToolMime = QStringLiteral("application/x-kaint-tool");
}

ToolsPanel::ToolsPanel(ToolManager* manager, QWidget* parent)
    : QWidget(parent)
    , m_manager(manager)
    , m_group(new QButtonGroup(this))
{
    for (Tool* t : manager->tools()) {
        auto* b = new QToolButton(this);
        b->setIcon(t->icon());
        b->setIconSize(QSize(m_iconSide, m_iconSide));
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setToolTip(QStringLiteral("%1 (%2)").arg(t->name(), t->shortcut().toString(QKeySequence::NativeText)));
        if (t->icon().isNull())
            b->setText(t->name().left(2));
        // Para ordenarlas arrastrándolas (con el candado abierto).
        b->installEventFilter(this);
        m_group->addButton(b, int(t->id()));
        m_all.append(b);
    }
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    applyCustomization();
    // Herramientas que aparecen o desaparecen (las de PhotoCraft, al abrir Kaint o al activarlas, u
    // ocultas en Personalización): conserva las columnas y la ventana crece o encoge con las filas.
    const auto relayout = [this] { refit([this] { applyCustomization(); }); };
    connect(manager, &ToolManager::availabilityChanged, this, relayout);
    connect(Customization::instance(), &Customization::toolsChanged, this, relayout);

    // El candado de la cabecera: abierto, las herramientas se ordenan arrastrándolas.
    m_lock = new PanelTitleButton(PanelTitleButton::Glyph::Lock, this);
    m_lock->setCheckable(true);
    m_lock->hide();
    connect(m_lock, &QAbstractButton::toggled, this, [](bool on) { Customization::instance()->setToolsUnlocked(on); });
    connect(Customization::instance(), &Customization::panelOptionsChanged, this, &ToolsPanel::applyPanelOptions);
    applyPanelOptions();

    // Con una capa 3D delante, las que no le sirven, en gris.
    connect(manager, &ToolManager::blockedChanged, this, [this] {
        for (Tool* t : m_manager->tools())
            if (QAbstractButton* b = m_group->button(int(t->id())))
                b->setEnabled(!m_manager->isBlocked(t));
    });
    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) { m_manager->select(ToolId(id)); });
    connect(manager, &ToolManager::toolChanged, this, &ToolsPanel::onToolChanged);
    if (manager->current())
        onToolChanged(manager->current());
}

QAbstractButton* ToolsPanel::lockButton() const
{
    return m_lock;
}

void ToolsPanel::applyCustomization()
{
    const Customization* custom = Customization::instance();
    QList<int> defaults;
    for (Tool* t : m_manager->tools())
        defaults << int(t->id());
    m_buttons.clear();
    for (int id : custom->toolOrder(defaults)) {
        auto* b = qobject_cast<QToolButton*>(m_group->button(id));
        if (!b)
            continue;
        // Las de PhotoCraft, solo si están activadas.
        const bool hidden = custom->isToolHidden(id) || !m_manager->isAvailable(m_manager->tool(ToolId(id)));
        b->setVisible(!hidden);
        if (!hidden)
            m_buttons.append(b);
    }
    // Sin ninguna, al menos la primera (la ventana no se queda vacía).
    if (m_buttons.isEmpty() && !m_all.isEmpty()) {
        m_all.first()->setVisible(true);
        m_buttons.append(m_all.first());
    }
}

void ToolsPanel::applyPanelOptions()
{
    const Customization* custom = Customization::instance();
    m_lock->setVisible(custom->toolsDragOrder());
    m_unlocked = custom->toolsUnlocked();
    {
        const QSignalBlocker block(m_lock);
        m_lock->setChecked(m_unlocked);
    }
    m_lock->setToolTip(m_unlocked ? tr("Bloquear el orden de las herramientas")
                                  : tr("Desbloquear para ordenar las herramientas arrastrándolas"));
    setAcceptDrops(m_unlocked);
    const bool colors = custom->toolsColors();
    if (colors && !m_swatches) {
        m_swatches = new ColorSwatches(this);
        m_swatches->hide();
        m_swatches->setToolTip(tr("Colores principal y secundario: haz clic en uno para elegirlo (RGB, HSV o "
                                  "hexadecimal); la flecha los intercambia."));
        AppState* app = AppState::instance();
        const auto sync = [this, app] {
            m_swatches->setColors(app->primary(), app->secondary());
            m_swatches->setEditingSecondary(app->secondaryActive());
        };
        sync();
        connect(app, &AppState::colorsChanged, m_swatches, sync);
        connect(app, &AppState::activeSlotChanged, m_swatches, sync);
        const auto edit = [this](bool secondary) {
            AppState::instance()->setSecondaryActive(secondary);
            // Al volver al bucle de eventos: el clic que lo abre ya terminó.
            QTimer::singleShot(0, this, [this, secondary] {
                AppState* app = AppState::instance();
                const QColor c = QColorDialog::getColor(secondary ? app->secondary() : app->primary(), window(),
                                                        secondary ? tr("Color secundario") : tr("Color principal"),
                                                        QColorDialog::ShowAlphaChannel);
                if (c.isValid())
                    secondary ? app->setSecondary(c) : app->setPrimary(c);
            });
        };
        connect(m_swatches, &ColorSwatches::primaryClicked, this, [edit] { edit(false); });
        connect(m_swatches, &ColorSwatches::secondaryClicked, this, [edit] { edit(true); });
        connect(m_swatches, &ColorSwatches::swapClicked, app, &AppState::swapColors);
        connect(m_swatches, &ColorSwatches::resetClicked, app, &AppState::resetColors);
    }
    if (colors != m_showColors)
        refit([this, colors] { m_showColors = colors; });
    update();
}

void ToolsPanel::setIconSize(int side)
{
    // Conserva las columnas: el tamaño de los botones ya puede haber cambiado con el tema.
    refit([this, side] {
        m_iconSide = side;
        for (QToolButton* b : std::as_const(m_all))
            b->setIconSize(QSize(side, side));
        m_baseCell = QSize();
        cell();
    });
}

void ToolsPanel::refit(const std::function<void()>& change)
{
    // Las columnas, las del ancho de la ventana (no las del contenido: al abrir Kaint todavía no
    // está colocado y su tamaño no es el de la ventana, y la cuenta salía con filas de más). Sin
    // ventana, las últimas colocadas.
    auto* panel = qobject_cast<FloatingPanel*>(parentWidget());
    // Maximizada: la ventana vuelve a tomar el alto del área con lo nuevo.
    if (panel && panel->isMaximized()) {
        change();
        updateGeometry();
        panel->reposition();
        layoutButtons();
        return;
    }
    const int columns = panel ? columnsFor(panel->contentSize().width()) : m_columns;
    change();
    updateGeometry();
    if (panel) {
        panel->resizeForContent(sizeFor(columns));
        panel->reposition();
    }
    layoutButtons();
}

QSize ToolsPanel::cell() const
{
    // Maximizada, los iconos crecen: las cuentas siguen con la celda de siempre.
    if (m_maximized && m_baseCell.isValid())
        return m_baseCell;
    QSize s(1, 1);
    for (const QToolButton* b : m_all)
        s = s.expandedTo(b->sizeHint());
    m_baseCell = s;
    return s;
}

int ToolsPanel::colorsHeight() const
{
    return m_showColors ? kColorsGap + kSwatch : 0;
}

QSize ToolsPanel::sizeFor(int columns) const
{
    const int n = std::max<int>(1, int(m_buttons.size()));
    columns = std::clamp(columns, 1, n);
    const int rows = (n + columns - 1) / columns;
    const QSize c = cell();
    QSize s(2 * kMargin + columns * c.width() + (columns - 1) * kSpacing,
            2 * kMargin + rows * c.height() + (rows - 1) * kSpacing + colorsHeight());
    if (m_showColors)
        s.setWidth(std::max(s.width(), kSwatch + 2 * kMargin));
    return s;
}

int ToolsPanel::minColumns() const
{
    const int n = std::max<int>(1, int(m_buttons.size()));
    const auto* panel = qobject_cast<const FloatingPanel*>(parentWidget());
    if (!panel || !panel->parentWidget())
        return 1;
    const int chrome = panel->height() - panel->contentSize().height();
    const int avail = panel->workArea().height() - chrome - colorsHeight() - 2 * kMargin;
    // Sin colocar todavía (al abrir Kaint el área mide casi nada): sin límite.
    if (!panel->parentWidget()->isVisible() || avail < 4 * cell().height())
        return 1;
    const int rows = std::clamp((avail + kSpacing) / (cell().height() + kSpacing), 1, n);
    return std::clamp((n + rows - 1) / rows, 1, n);
}

int ToolsPanel::columnsFor(int width) const
{
    const int n = std::max<int>(1, int(m_buttons.size()));
    const int c = cell().width() + kSpacing;
    return std::clamp((width - 2 * kMargin + kSpacing) / c, std::min(n, minColumns()), n);
}

int ToolsPanel::fittingColumns(int width) const
{
    const int n = std::max<int>(1, int(m_buttons.size()));
    const int c = cell().width() + kSpacing;
    return std::clamp((width - 2 * kMargin + kSpacing) / c, 1, n);
}

QSize ToolsPanel::sizeHint() const
{
    return sizeFor(2);
}

QSize ToolsPanel::minimumSizeHint() const
{
    const QSize c = cell();
    return QSize(std::max(2 * kMargin + c.width(), m_showColors ? kSwatch + 2 * kMargin : 0),
                 2 * kMargin + c.height() + colorsHeight());
}

QSize ToolsPanel::fitSize(QSize proposed, Qt::Orientations changed) const
{
    const int n = std::max<int>(1, int(m_buttons.size()));
    if (changed == Qt::Vertical) {
        const int ch = cell().height() + kSpacing;
        const int rows = std::clamp((proposed.height() - colorsHeight() - 2 * kMargin + kSpacing) / ch, 1, n);
        return sizeFor(std::max((n + rows - 1) / rows, minColumns()));
    }
    return sizeFor(columnsFor(proposed.width()));
}

QSize ToolsPanel::sizeForLayout(const QVariant& state) const
{
    bool ok = false;
    const int columns = state.toInt(&ok);
    return ok && columns > 0 ? sizeFor(columns) : QSize();
}

ToolsPanel::MaxLayout ToolsPanel::maxLayout(int height) const
{
    // Al menos dos columnas (más si no caben todas a lo alto); las filas se reparten el alto y los
    // iconos crecen con ellas (hasta casi el doble).
    MaxLayout l;
    const QSize base = cell();
    const int n = std::max<int>(1, int(m_buttons.size()));
    const int avail = std::max(base.height(), height - colorsHeight() - 2 * kMargin);
    const int fitRows = std::max(1, (avail + kSpacing) / (base.height() + kSpacing));
    l.columns = std::clamp(std::max(2, (n + fitRows - 1) / fitRows), 1, n);
    l.rows = (n + l.columns - 1) / l.columns;
    const int ch = std::max(base.height(), (avail - (l.rows - 1) * kSpacing) / l.rows);
    const double scale = std::clamp(double(ch) / base.height(), 1.0, 1.8);
    l.cell = QSize(int(std::lround(base.width() * scale)), ch);
    l.icon = int(std::lround(m_iconSide * scale));
    return l;
}

QSize ToolsPanel::maximizedSize(int height) const
{
    const MaxLayout l = maxLayout(height);
    int w = 2 * kMargin + l.columns * l.cell.width() + (l.columns - 1) * kSpacing;
    if (m_showColors)
        w = std::max(w, kSwatch + 2 * kMargin);
    return QSize(w, height);
}

void ToolsPanel::setMaximized(bool on)
{
    if (on == m_maximized)
        return;
    if (on)
        cell();
    m_maximized = on;
    if (!on)
        for (QToolButton* b : std::as_const(m_all))
            b->setIconSize(QSize(m_iconSide, m_iconSide));
    updateGeometry();
    layoutButtons();
}

void ToolsPanel::layoutButtons()
{
    int cols = 1;
    QSize c;
    if (m_maximized) {
        const MaxLayout l = maxLayout(height());
        cols = l.columns;
        c = l.cell;
        for (QToolButton* b : std::as_const(m_all))
            if (b->iconSize().width() != l.icon)
                b->setIconSize(QSize(l.icon, l.icon));
    } else {
        cols = columns();
        m_columns = cols;
        c = cell();
    }
    // La rejilla centrada (con los colores debajo, la ventana puede ser más ancha que ella).
    const int gridWidth = 2 * kMargin + cols * c.width() + (cols - 1) * kSpacing;
    const int x0 = std::max(0, (width() - gridWidth) / 2);
    m_layoutColumns = cols;
    m_layoutCell = c;
    m_layoutX = x0;
    // Como en Paint.NET, el último botón (Formas) ocupa lo que quede de su fila.
    for (int i = 0; i < m_buttons.size(); ++i) {
        const int row = i / cols;
        const int col = i % cols;
        const int span = i == m_buttons.size() - 1 ? cols - col : 1;
        m_buttons[i]->setGeometry(x0 + kMargin + col * (c.width() + kSpacing), kMargin + row * (c.height() + kSpacing),
                                  span * c.width() + (span - 1) * kSpacing, c.height());
    }
    if (m_swatches) {
        m_swatches->setVisible(m_showColors);
        if (m_showColors)
            m_swatches->setGeometry((width() - kSwatch) / 2, height() - kMargin - kSwatch, kSwatch, kSwatch);
    }
    update();
}

void ToolsPanel::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    layoutButtons();
}

void ToolsPanel::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const QColor highlight = palette().color(QPalette::Highlight);
    // Con el candado abierto, un recuadro de puntos alrededor de las herramientas.
    if (m_unlocked) {
        p.setPen(QPen(highlight, 1, Qt::DashLine));
        p.drawRect(QRectF(0.5, 0.5, width() - 1, height() - colorsHeight() - 1));
    }
    // Dónde quedará la herramienta que se arrastra.
    if (m_dropIndex >= 0 && !m_buttons.isEmpty()) {
        const bool end = m_dropIndex >= m_buttons.size();
        const QRect g = m_buttons[end ? m_buttons.size() - 1 : m_dropIndex]->geometry();
        p.fillRect(QRect(end ? g.right() - 1 : g.left() - 2, g.top(), 3, g.height()), highlight);
    }
}

void ToolsPanel::contextMenuEvent(QContextMenuEvent* e)
{
    Customization* custom = Customization::instance();
    auto* panel = qobject_cast<FloatingPanel*>(parentWidget());
    QMenu menu(this);
    QAction* order = menu.addAction(tr("Ordenar arrastrando"));
    order->setCheckable(true);
    order->setChecked(custom->toolsUnlocked());
    order->setToolTip(tr("Abre el candado de la cabecera: arrastra una herramienta a otro sitio de la ventana."));
    QAction* maximize = nullptr;
    if (panel && panel->isMaximizable()) {
        maximize = menu.addAction(tr("Maximizar"));
        maximize->setCheckable(true);
        maximize->setChecked(panel->isMaximized());
    }
    QAction* colors = menu.addAction(tr("Colores principal y secundario"));
    colors->setCheckable(true);
    colors->setChecked(custom->toolsColors());
    menu.addSeparator();
    QAction* customize = menu.addAction(tr("Personalizar la ventana Herramientas…"));
    customize->setEnabled(bool(onCustomize));
    QAction* chosen = menu.exec(e->globalPos());
    if (!chosen)
        return;
    if (chosen == order) {
        if (order->isChecked())
            custom->setToolsDragOrder(true);
        custom->setToolsUnlocked(order->isChecked());
    } else if (chosen == maximize && panel) {
        panel->setMaximized(maximize->isChecked());
    } else if (chosen == colors) {
        custom->setToolsColors(colors->isChecked());
    } else if (chosen == customize && onCustomize) {
        onCustomize();
    }
}

namespace {

QLabel* toolBadge(const QToolButton* b)
{
    return b->findChild<QLabel*>(QStringLiteral("ToolBadge"), Qt::FindDirectChildrenOnly);
}

// En la esquina de abajo a la derecha del botón, al lado del icono.
void placeBadge(QToolButton* b)
{
    if (QLabel* badge = toolBadge(b))
        badge->move(b->width() - badge->width(), b->height() - badge->height());
}

} // namespace

void ToolsPanel::setToolBadge(int toolId, const QString& text)
{
    auto* b = qobject_cast<QToolButton*>(m_group->button(toolId));
    if (!b)
        return;
    QLabel* badge = toolBadge(b);
    if (text.isEmpty()) {
        if (badge)
            badge->hide();
        return;
    }
    if (!badge) {
        badge = new QLabel(b);
        badge->setObjectName(QStringLiteral("ToolBadge"));
        badge->setAttribute(Qt::WA_TransparentForMouseEvents);
        badge->setAlignment(Qt::AlignCenter);
    }
    badge->setText(text);
    QFont font = badge->font();
    font.setBold(true);
    font.setPixelSize(std::max(8, b->iconSize().height() * 9 / 22));
    badge->setFont(font);
    // Del color de selección del tema, para que se vea sobre cualquier fondo.
    badge->setStyleSheet(QStringLiteral("QLabel#ToolBadge { background: %1; color: %2; border-radius: 3px; padding: 0px 2px; }")
                             .arg(palette().color(QPalette::Highlight).name(), palette().color(QPalette::HighlightedText).name()));
    badge->adjustSize();
    placeBadge(b);
    badge->show();
    badge->raise();
}

bool ToolsPanel::eventFilter(QObject* watched, QEvent* e)
{
    auto* b = qobject_cast<QToolButton*>(watched);
    if (b && e->type() == QEvent::Resize)
        placeBadge(b);
    if (!b || !m_unlocked)
        return QWidget::eventFilter(watched, e);
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* me = static_cast<QMouseEvent*>(e);
        if (me->button() == Qt::LeftButton) {
            m_pressed = b;
            m_pressPos = me->globalPosition().toPoint();
        }
        break;
    }
    case QEvent::MouseMove: {
        auto* me = static_cast<QMouseEvent*>(e);
        if (m_pressed == b && (me->buttons() & Qt::LeftButton)
            && (me->globalPosition().toPoint() - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
            startDrag(b);
            return true;
        }
        break;
    }
    case QEvent::MouseButtonRelease:
        m_pressed = nullptr;
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, e);
}

void ToolsPanel::startDrag(QToolButton* button)
{
    m_pressed = nullptr;
    button->setDown(false);
    auto* mime = new QMimeData;
    mime->setData(kToolMime, QByteArray::number(m_group->id(button)));
    auto* drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->setPixmap(button->grab());
    drag->setHotSpot(button->rect().center());
    drag->exec(Qt::MoveAction);
    m_dropIndex = -1;
    update();
    refreshHover();
}

int ToolsPanel::dropIndexAt(const QPoint& pos) const
{
    const int n = int(m_buttons.size());
    if (n == 0 || m_layoutColumns < 1 || !m_layoutCell.isValid())
        return 0;
    const int cols = m_layoutColumns;
    const int row = std::clamp((pos.y() - kMargin) / (m_layoutCell.height() + kSpacing), 0, (n - 1) / cols);
    const double colF = double(pos.x() - m_layoutX - kMargin) / (m_layoutCell.width() + kSpacing);
    const int col = std::clamp(int(std::lround(colF)), 0, cols);
    return std::clamp(row * cols + col, 0, n);
}

void ToolsPanel::dragEnterEvent(QDragEnterEvent* e)
{
    if (m_unlocked && e->source() == this && e->mimeData()->hasFormat(kToolMime))
        e->acceptProposedAction();
    else
        e->ignore();
}

void ToolsPanel::dragMoveEvent(QDragMoveEvent* e)
{
    if (!m_unlocked || e->source() != this) {
        e->ignore();
        return;
    }
    const int at = dropIndexAt(e->position().toPoint());
    if (at != m_dropIndex) {
        m_dropIndex = at;
        update();
    }
    e->acceptProposedAction();
}

void ToolsPanel::dragLeaveEvent(QDragLeaveEvent* e)
{
    QWidget::dragLeaveEvent(e);
    m_dropIndex = -1;
    update();
}

void ToolsPanel::dropEvent(QDropEvent* e)
{
    if (!m_unlocked || e->source() != this) {
        e->ignore();
        return;
    }
    const int id = e->mimeData()->data(kToolMime).toInt();
    const int at = dropIndexAt(e->position().toPoint());
    m_dropIndex = -1;
    e->acceptProposedAction();
    QList<int> defaults, visible;
    for (Tool* t : m_manager->tools())
        defaults << int(t->id());
    for (QToolButton* b : std::as_const(m_buttons))
        visible << m_group->id(b);
    Customization::instance()->moveTool(defaults, visible, id, at < visible.size() ? visible[at] : -1);
    update();
}

void ToolsPanel::onToolChanged(Tool* tool)
{
    if (QAbstractButton* b = m_group->button(int(tool->id())))
        b->setChecked(true);
    refreshHover();
}

void ToolsPanel::changeEvent(QEvent* e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::ActivationChange)
        QTimer::singleShot(0, this, &ToolsPanel::refreshHover);
}

void ToolsPanel::leaveEvent(QEvent* e)
{
    QWidget::leaveEvent(e);
    refreshHover();
}

void ToolsPanel::refreshHover()
{
    const QPoint cursor = QCursor::pos();
    const bool pressed = QGuiApplication::mouseButtons() & Qt::LeftButton;
    for (QToolButton* b : std::as_const(m_all)) {
        const bool under = b->isVisible() && window()->isActiveWindow() && b->rect().contains(b->mapFromGlobal(cursor));
        const bool stale = b->testAttribute(Qt::WA_UnderMouse) != under || (b->isDown() && !pressed);
        if (!stale)
            continue;
        b->setAttribute(Qt::WA_UnderMouse, under);
        if (b->isDown() && !pressed)
            b->setDown(false);
        b->style()->unpolish(b);
        b->style()->polish(b);
        b->update();
    }
}

#include "app/MobileTopBar.h"

#include "app/widgets/FlowLayout.h"

#include <QAction>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QMenu>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>

#include <algorithm>

namespace {

// Un botón que se ve o no con su acción (QToolButton solo copia el icono, el texto y si está
// activado).
void followVisibility(QWidget* w, QAction* a)
{
    w->setVisible(a->isVisible());
    QObject::connect(a, &QAction::changed, w, [w, a] {
        if (w->isVisibleTo(w->parentWidget()) != a->isVisible())
            w->setVisible(a->isVisible());
    });
}

// El título de un menú: solo lo que ocupa su texto (como los de una barra de menús; un botón con
// menú pide además sitio para la flecha y quedaban muy separados).
class MenuTitle : public QToolButton {
public:
    using QToolButton::QToolButton;
    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 12, QToolButton::sizeHint().height());
    }
    QSize minimumSizeHint() const override { return sizeHint(); }
};

} // namespace

MobileTopBar::MobileTopBar(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("MobileTopBar"));
    m_grid = new QGridLayout(this);
    m_grid->setContentsMargins(2, 2, 0, 0);
    m_grid->setHorizontalSpacing(2);
    m_grid->setVerticalSpacing(0);
    m_grid->setColumnStretch(0, 1);

    m_menus = new QWidget(this);
    m_menus->setObjectName(QStringLiteral("MobileMenus"));
    m_menuFlow = new FlowLayout(m_menus, 0, 0);
    m_menuFlow->setCenterLines(true);
    m_grid->addWidget(m_menus, 0, 0);

    m_tools = new QWidget(this);
    m_tools->setObjectName(QStringLiteral("MobileTools"));
    m_toolFlow = new FlowLayout(m_tools, 0, 0);
    m_toolFlow->setCenterLines(true);
    m_toolFlow->setContentsMargins(0, 1, 0, 1);
    m_grid->addWidget(m_tools, 1, 0);
}

bool MobileTopBar::event(QEvent* e)
{
    const bool done = QWidget::event(e);
    if (e->type() == QEvent::LayoutRequest || e->type() == QEvent::Resize)
        fitHeight();
    if (e->type() == QEvent::Resize || e->type() == QEvent::Move)
        placeOptions();
    return done;
}

bool MobileTopBar::eventFilter(QObject* watched, QEvent* e)
{
    // Al abrirlas o cambiar lo que tienen (otra herramienta), su sitio y su alto.
    if (watched == m_options && (e->type() == QEvent::Show || e->type() == QEvent::LayoutRequest))
        placeOptions();
    return QWidget::eventFilter(watched, e);
}

void MobileTopBar::placeOptions()
{
    if (!m_options || !m_options->isVisible())
        return;
    const QPoint at = mapTo(m_options->parentWidget(), QPoint(0, height()));
    const int h = m_options->hasHeightForWidth() ? m_options->heightForWidth(width()) : m_options->sizeHint().height();
    const QRect place(at, QSize(width(), std::max(h, 1)));
    if (m_options->geometry() != place)
        m_options->setGeometry(place);
    m_options->raise();
}

void MobileTopBar::fitHeight()
{
    // El alto de lo que hay con este ancho (los menús y los botones en las líneas que hagan falta):
    // la fila de arriba de la ventana lo calculaba con otro ancho y quedaba altísima.
    const int h = m_grid->totalHeightForWidth(width());
    if (h > 0 && h != minimumHeight())
        setFixedHeight(h);
}

void MobileTopBar::setMenus(const QList<QAction*>& menus)
{
    for (QAction* a : menus) {
        if (!a->menu())
            continue;
        auto* b = new MenuTitle(m_menus);
        b->setObjectName(QStringLiteral("MobileMenuButton"));
        b->setAutoRaise(true);
        // Sin foco (como los botones de Kaint.HTML): el primero salía resaltado al abrir.
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setDefaultAction(a);
        b->setPopupMode(QToolButton::InstantPopup);
        // Sin la flecha de los botones con menú: como los títulos de una barra de menús.
        b->setStyleSheet(QStringLiteral("QToolButton { padding: 3px 4px; }"
                                        "QToolButton::menu-indicator { image: none; width: 0px; }"));
        QFont f = b->font();
        if (f.pointSizeF() > 0)
            f.setPointSizeF(f.pointSizeF() * 0.95);
        b->setFont(f);
        followVisibility(b, a);
        m_menuFlow->addWidget(b);
    }
}

void MobileTopBar::setToolBar(QToolBar* bar)
{
    for (QAction* a : bar->actions()) {
        if (qobject_cast<QWidgetAction*>(a))
            continue;
        if (a->isSeparator()) {
            auto* line = new QFrame(m_tools);
            line->setFrameShape(QFrame::VLine);
            line->setFrameShadow(QFrame::Sunken);
            line->setFixedSize(7, 18);
            followVisibility(line, a);
            m_toolFlow->addWidget(line);
            continue;
        }
        auto* b = new QToolButton(m_tools);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setIconSize(bar->iconSize());
        b->setDefaultAction(a);
        // Como en la barra: el disquete despliega su menú al tocarlo, Guardar lleva la flecha...
        if (auto* source = qobject_cast<QToolButton*>(bar->widgetForAction(a))) {
            if (source->menu() && source->menu() != a->menu())
                b->setMenu(source->menu());
            b->setPopupMode(source->popupMode());
        }
        followVisibility(b, a);
        m_toolFlow->addWidget(b);
    }
}

void MobileTopBar::setCorner(QWidget* corner)
{
    m_grid->addWidget(corner, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
}

void MobileTopBar::setListButton(QWidget* list)
{
    m_grid->addWidget(list, 1, 1, Qt::AlignRight | Qt::AlignVCenter);
}

void MobileTopBar::setOptions(QWidget* options)
{
    // Sobre el lienzo, justo debajo de esta fila (en la ventana, fuera de los layouts): dentro de la
    // fila la hacían más alta y el lienzo bajaba y subía al abrirlas y cerrarlas.
    m_options = options;
    const bool shown = options->isVisibleTo(options->parentWidget());
    options->setParent(window());
    options->installEventFilter(this);
    options->setVisible(shown);
}

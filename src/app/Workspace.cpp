#include "app/Workspace.h"

#include "app/Animations.h"
#include "app/Canvas.h"
#include "app/panels/ToolsPanel.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "app/WindowFrame.h"
#include "core/Document.h"
#include "core/effects/EffectUtils.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScreen>
#include <QTextEdit>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

namespace {

FloatingPanel::Style g_chromeStyle = FloatingPanel::Style::Windows10;
int g_chromeBorder = 1;
// «Bordes: redondeados» (Configuración): esquinas redondeadas y el borde elegido, también con el
// aspecto de Paint.NET (que si no, no lleva borde).
bool g_chromeRounded = false;
bool g_snapping = true;
bool g_overImageOnly = true;

// Marcos propios de las ventanas flotantes con los temas Windows XP (el de Luna: la cabecera azul
// en degradado con las esquinas de arriba redondeadas y el borde azul) y Windows 7 (el de cristal
// de Aero: el borde translúcido y el contenido en un recuadro), con los dos aspectos.
// Con Windows 8 (Metro), el marco plano y ancho del color de las ventanas, con la línea oscura por
// fuera y otra alrededor del contenido, y la X roja colgando del borde de arriba.
enum class PanelFrame { Plain, Luna, Aero, Metro };

PanelFrame panelFrame()
{
    if (Theme::current() == Theme::Scheme::Kde)
        return PanelFrame::Plain;
    const Theme::Spec s = Theme::active();
    if (s.classic)
        return PanelFrame::Plain;
    return s.xp ? PanelFrame::Luna : s.win7 ? PanelFrame::Aero : s.metro ? PanelFrame::Metro : PanelFrame::Plain;
}

// La X cuelga del borde de arriba: Windows 7 con esa forma elegida y Windows 8.
bool hangingPanelClose()
{
    return panelFrame() == PanelFrame::Metro
        || (panelFrame() == PanelFrame::Aero && WindowFrame::panelClose7() == WindowFrame::PanelClose7::Hanging);
}

bool windows10Chrome()
{
    // El aspecto de Paint.NET lleva siempre su botón de cerrar rojo y cuadrado.
    return (g_chromeStyle == FloatingPanel::Style::Windows10 || Theme::paintNetLook()) && Theme::current() != Theme::Scheme::Kde
        && !Theme::active().classic && panelFrame() == PanelFrame::Plain;
}

// El aspecto de Paint.NET sin marco (con los de XP y 7, el marco manda).
bool paintNetChrome()
{
    return Theme::paintNetLook() && panelFrame() == PanelFrame::Plain;
}

// Botón de cerrar de los paneles: el cuadrado rojo de Paint.NET o, con el tema de KDE, el icono
// del sistema.
class PanelCloseButton : public QAbstractButton {
public:
    explicit PanelCloseButton(QWidget* parent)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
    }

    QSize sizeHint() const override
    {
        // Con el estilo de Windows 10, el cuadrado de 19 px de paint.js; con XP, el de Luna; con
        // Windows 7, el rojo de cristal, más ancho.
        switch (panelFrame()) {
        case PanelFrame::Luna: return {19, 19};
        case PanelFrame::Metro: return {34, 18};
        case PanelFrame::Aero:
            switch (WindowFrame::panelClose7()) {
            case WindowFrame::PanelClose7::Hanging: return {30, 18};
            case WindowFrame::PanelClose7::Square: return {17, 17};
            case WindowFrame::PanelClose7::Rectangle: break;
            }
            return {28, 17};
        case PanelFrame::Plain: break;
        }
        // Paint.NET: 19 px con la letra normal (Segoe UI 9).
        const int side = paintNetChrome()    ? std::max(19, fontMetrics().height() + 3)
                         : windows10Chrome() ? std::max(19, fontMetrics().height() + 4)
                                             : fontMetrics().height() + 2;
        return {side, side};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool hot = underMouse() || isDown();
        if (Theme::current() == Theme::Scheme::Kde) {
            if (hot) {
                QColor c = palette().color(QPalette::HighlightedText);
                c.setAlpha(isDown() ? 90 : 50);
                p.fillRect(rect(), c);
            }
            icon().paint(&p, rect().adjusted(3, 3, -3, -3));
            return;
        }
        if (const PanelFrame frame = panelFrame(); frame != PanelFrame::Plain) {
            WindowFrame::paintPanelClose(p, rect(),
                                         frame == PanelFrame::Luna    ? WindowFrame::Buttons::WindowsXP
                                         : frame == PanelFrame::Metro ? WindowFrame::Buttons::Windows8
                                                                      : WindowFrame::Buttons::Windows7,
                                         underMouse(), isDown());
            return;
        }
        const Theme::Spec s = Theme::active();
        if (s.classic) {
            // Botón gris en relieve con la X negra, como en Windows 98.
            const QRect r = rect().adjusted(1, 1, -1, -1);
            const QColor face = s.panelClose;
            const QColor hi = isDown() ? face.darker(250) : QColor(Qt::white);
            const QColor lo = isDown() ? QColor(Qt::white) : face.darker(250);
            p.setRenderHint(QPainter::Antialiasing, false);
            p.fillRect(r, face);
            p.setPen(hi);
            p.drawLine(r.topLeft(), r.topRight());
            p.drawLine(r.topLeft(), r.bottomLeft());
            p.setPen(lo);
            p.drawLine(r.bottomLeft(), r.bottomRight());
            p.drawLine(r.topRight(), r.bottomRight());
            p.setPen(QPen(s.text, 2));
            const QPointF c = QRectF(r).center() + (isDown() ? QPointF(1, 1) : QPointF());
            const qreal k = r.width() * 0.2;
            p.drawLine(c + QPointF(-k, -k), c + QPointF(k, k));
            p.drawLine(c + QPointF(-k, k), c + QPointF(k, -k));
            return;
        }
        const QColor bg = isDown() ? s.panelClose.darker(115) : underMouse() ? s.panelClose.lighter(118) : s.panelClose;
        if (windows10Chrome()) {
            // Como en Paint.NET: cuadrado rojo con una «x» blanca en negrita.
            p.fillRect(rect(), bg);
            QFont f = font();
            f.setBold(true);
            f.setPixelSize(std::max(10, height() / 2));
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(QRectF(rect()).adjusted(0, -1, 0, -1), Qt::AlignCenter, QStringLiteral("x"));
            return;
        }
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(r, s.radius / 2.0, s.radius / 2.0);
        p.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap));
        const qreal k = r.width() * 0.16;
        const QPointF c = r.center();
        p.drawLine(c + QPointF(-k, -k), c + QPointF(k, k));
        p.drawLine(c + QPointF(-k, k), c + QPointF(k, -k));
    }
};

// Dónde se guarda cada ventana flotante. El tema KDE pinta con el estilo de Plasma, que mide los
// controles de otra manera: la escala de Colores (y las columnas de Herramientas) guardada con uno
// no sirve para el otro, y al salir de KDE la ventana de Colores crecía muchísimo (1.3.1). Con KDE
// se guarda aparte.
QString panelGroup(const QString& id)
{
    return (Theme::current() == Theme::Scheme::Kde ? QStringLiteral("panels-kde/") : QStringLiteral("panels/")) + id;
}

QString otherPanelGroup(const QString& id)
{
    return (Theme::current() == Theme::Scheme::Kde ? QStringLiteral("panels/") : QStringLiteral("panels-kde/")) + id;
}

} // namespace

namespace {

// La sombra suave alrededor de una ventana flotante, como las de Paint.NET: un control aparte,
// justo debajo de la ventana (la ventana no puede pintar fuera de su rectángulo), que la sigue al
// moverla, cambiar de tamaño, ocultarse o ponerse delante de las demás. No recibe el ratón.
class PanelShadow : public QWidget {
public:
    static constexpr int kRadius = 10;
    static constexpr int kDrop = 3;

    explicit PanelShadow(FloatingPanel* panel)
        : QWidget(panel->parentWidget())
        , m_panel(panel)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        panel->installEventFilter(this);
        connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
            m_cache = QImage();
            sync();
        });
        QTimer::singleShot(0, this, [this] { sync(); });
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (watched == m_panel) {
            switch (e->type()) {
            case QEvent::Move:
            case QEvent::Resize:
            case QEvent::Show:
            case QEvent::Hide:
            case QEvent::ZOrderChange:
            case QEvent::ParentChange:
                sync();
                break;
            default:
                break;
            }
        }
        return false;
    }

    void paintEvent(QPaintEvent*) override
    {
        if (m_cache.size() != size()) {
            // Un rectángulo negro del tamaño de la ventana (algo más abajo), difuminado.
            QImage shape(size(), QImage::Format_ARGB32_Premultiplied);
            shape.fill(Qt::transparent);
            {
                QPainter g(&shape);
                g.fillRect(QRect(QPoint(kRadius, kRadius + kDrop), m_panel->size()), QColor(0, 0, 0, dark() ? 200 : 110));
            }
            const std::atomic_bool cancel{false};
            m_cache = fx::tentBlur(shape, shape.rect(), kRadius / 2, cancel);
        }
        QPainter p(this);
        // Solo lo de fuera de la ventana (lo de dentro lo tapa ella).
        QRegion outside(rect());
        outside -= QRect(QPoint(kRadius, kRadius), m_panel->size());
        p.setClipRegion(outside);
        // Translúcida (sobre la imagen), la sombra también.
        if (auto* effect = qobject_cast<QGraphicsOpacityEffect*>(m_panel->graphicsEffect()))
            p.setOpacity(effect->opacity());
        p.drawImage(0, 0, m_cache);
    }

private:
    static bool dark() { return Theme::active().dark; }

    // Solo con las ventanas planas (no las de 98, XP, 7 u 8, que tienen su propio marco) ni la de KDE.
    static bool wanted()
    {
        if (Theme::current() == Theme::Scheme::Kde)
            return false;
        const Theme::Spec s = Theme::active();
        return !s.classic && !s.xp && !s.win7 && !s.metro;
    }

    void sync()
    {
        if (m_syncing)
            return;
        m_syncing = true;
        if (!m_panel->isVisible() || !wanted() || parentWidget() != m_panel->parentWidget()) {
            hide();
        } else {
            setGeometry(m_panel->geometry().adjusted(-kRadius, -kRadius, kRadius, kRadius + kDrop));
            stackUnder(m_panel);
            show();
            update();
        }
        m_syncing = false;
    }

    FloatingPanel* m_panel;
    QImage m_cache;
    bool m_syncing = false;
};

} // namespace

PanelTitleButton::PanelTitleButton(Glyph glyph, QWidget* parent)
    : QAbstractButton(parent)
    , m_glyph(glyph)
{
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::ArrowCursor);
}

QSize PanelTitleButton::sizeHint() const
{
    const int side = std::max(14, fontMetrics().height());
    return {side, side};
}

void PanelTitleButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool kde = Theme::current() == Theme::Scheme::Kde;
    const QColor fg = kde ? palette().color(QPalette::HighlightedText) : Theme::active().panelTitleText;
    if (underMouse() || isDown()) {
        QColor hot = fg;
        hot.setAlpha(isDown() ? 70 : 40);
        p.setPen(Qt::NoPen);
        p.setBrush(hot);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    }
    const qreal g = std::round(std::min(width(), height()) * 0.56);
    QRectF box(0, 0, g, g);
    box.moveCenter(QRectF(rect()).center());
    box = QRectF(std::round(box.left()) + 0.5, std::round(box.top()) + 0.5, g - 1, g - 1);
    p.setBrush(Qt::NoBrush);
    if (m_glyph == Glyph::Maximize) {
        p.setPen(QPen(fg, 1));
        if (!isChecked()) {
            // Maximizar: un recuadro con el borde de arriba más grueso, como el de Windows.
            p.drawRect(box);
            p.drawLine(box.topLeft() + QPointF(0, 1), box.topRight() + QPointF(0, 1));
        } else {
            // Restaurar: dos recuadros, uno detrás del otro.
            const qreal d = std::round(g * 0.3);
            const QRectF front = box.adjusted(0, d, -d, 0);
            const QRectF back = box.adjusted(d, 0, 0, -d);
            p.drawRect(front);
            p.drawPolyline(QPolygonF({QPointF(back.left(), front.top()), back.topLeft(), back.topRight(), back.bottomRight(),
                                      QPointF(front.right(), back.bottom())}));
        }
        return;
    }
    // Candado: cerrado o (marcado) abierto, con el arco levantado.
    const bool open = isChecked();
    const QRectF body(box.left(), box.top() + g * 0.45, box.width(), box.height() - g * 0.45);
    p.setPen(Qt::NoPen);
    p.setBrush(fg);
    p.drawRoundedRect(body, 1, 1);
    const qreal arcW = g * 0.62;
    const qreal lift = open ? g * 0.18 : 0;
    const qreal left = body.center().x() - arcW / 2;
    const qreal top = box.top() - lift;
    QPainterPath shackle;
    shackle.moveTo(left, body.top());
    shackle.lineTo(left, top + arcW / 2);
    shackle.arcTo(QRectF(left, top, arcW, arcW), 180, -180);
    shackle.lineTo(left + arcW, open ? top + arcW / 2 + g * 0.08 : body.top());
    p.setPen(QPen(fg, std::max(1.2, g * 0.14)));
    p.setBrush(Qt::NoBrush);
    p.drawPath(shackle);
}

FloatingPanel::FloatingPanel(const QString& id, const QString& title, QWidget* content, QWidget* parent)
    : QFrame(parent, Qt::SubWindow)
    , m_id(id)
    , m_fullTitle(title)
    , m_content(content)
    , m_workspace(qobject_cast<Workspace*>(parent))
{
    setObjectName(QStringLiteral("FloatingPanel"));
    setFrameShape(QFrame::StyledPanel);
    setFrameShadow(QFrame::Raised);
    setBackgroundRole(QPalette::Window);
    setMouseTracking(true);
    if (parent)
        new PanelShadow(this);

    // Cabecera: con los temas de Paint.NET, del color del panel (o el del tema personalizado);
    // con el de KDE, del color de resalte.
    m_titleBar = new QWidget(this);
    m_titleBar->setObjectName(QStringLiteral("FloatingPanelTitle"));
    m_titleBar->setCursor(Qt::SizeAllCursor);
    m_titleBar->setMouseTracking(true);
    m_titleBar->installEventFilter(this);
    auto* titleLayout = new QHBoxLayout(m_titleBar);
    titleLayout->setContentsMargins(7, 1, 1, 1);
    titleLayout->setSpacing(2);
    m_title = new QLabel(title, m_titleBar);
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_title->setMouseTracking(true);
    m_title->installEventFilter(this);
    m_close = new PanelCloseButton(m_titleBar);
    m_close->setIcon(Icons::theme({"window-close", "dialog-close"}));
    if (m_close->icon().isNull())
        m_close->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    m_close->setToolTip(tr("Cerrar"));
    connect(m_close, &QAbstractButton::clicked, this, [this] {
        hide();
        emit closed();
    });
    titleLayout->addWidget(m_title, 1);
    titleLayout->addWidget(m_close);

    // La cabecera se coloca a mano (de borde a borde); el contenido deja un margen alrededor
    // que sirve para arrastrar y cambiar el tamaño.
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(0);
    layout->addWidget(content, 1);
    content->installEventFilter(this);
    updateColors();
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        updateColors();
        applyChrome();
        if (m_opacity && !m_fade)
            m_opacity->setOpacity(restingOpacity());
    });
    applyChrome();
    updateGeometry();
}

void FloatingPanel::setChrome(Style style, int border, bool rounded)
{
    g_chromeStyle = style;
    g_chromeBorder = std::clamp(border, 1, 12);
    g_chromeRounded = rounded;
}

void FloatingPanel::setSnapping(bool on)
{
    g_snapping = on;
}

QPoint FloatingPanel::snapped(QPoint pos) const
{
    // Como en Paint.NET: cerca de un borde del área de trabajo, la ventana se pega a él (con el
    // margen de las colocadas de fábrica); cerca de otra ventana, junto a ella con una pequeña
    // separación o alineada con su borde. Gana el borde más cercano de cada eje.
    constexpr int kReach = 14;
    constexpr int kInset = 8;
    constexpr int kGap = 6;
    const QRect r(pos, size());
    int dx = kReach + 1, dy = kReach + 1;
    auto nearer = [](int& best, int delta) {
        if (std::abs(delta) < std::abs(best))
            best = delta;
    };
    if (parentWidget()) {
        for (const FloatingPanel* o : parentWidget()->findChildren<FloatingPanel*>(Qt::FindDirectChildrenOnly)) {
            if (o == this || o->isHidden())
                continue;
            const QRect g = o->geometry();
            if (r.top() <= g.bottom() + kReach && g.top() <= r.bottom() + kReach) {
                nearer(dx, g.right() + 1 + kGap - r.left());
                nearer(dx, g.left() - kGap - (r.right() + 1));
                nearer(dx, g.left() - r.left());
                nearer(dx, g.right() - r.right());
            }
            if (r.left() <= g.right() + kReach && g.left() <= r.right() + kReach) {
                nearer(dy, g.bottom() + 1 + kGap - r.top());
                nearer(dy, g.top() - kGap - (r.bottom() + 1));
                nearer(dy, g.top() - r.top());
                nearer(dy, g.bottom() - r.bottom());
            }
        }
    }
    const QRect a = area();
    nearer(dx, a.left() + kInset - r.left());
    nearer(dx, a.right() + 1 - kInset - (r.right() + 1));
    nearer(dy, a.top() + kInset - r.top());
    nearer(dy, a.bottom() + 1 - kInset - (r.bottom() + 1));
    return pos + QPoint(std::abs(dx) <= kReach ? dx : 0, std::abs(dy) <= kReach ? dy : 0);
}

FloatingPanel::Style FloatingPanel::chromeStyle()
{
    return g_chromeStyle;
}

int FloatingPanel::chromeBorder()
{
    return g_chromeBorder;
}

bool FloatingPanel::windows10() const
{
    return windows10Chrome();
}

int FloatingPanel::borderWidth() const
{
    if (Theme::current() == Theme::Scheme::Kde)
        return frameWidth();
    // XP: el borde azul de tres píxeles; Windows 7: el de cristal, de seis.
    switch (panelFrame()) {
    case PanelFrame::Luna: return 3;
    case PanelFrame::Aero: return 6;
    case PanelFrame::Metro: return 6;
    case PanelFrame::Plain: break;
    }
    // Como Paint.NET: sin borde (salvo con los bordes redondeados, que llevan el elegido).
    if (Theme::paintNetLook())
        return g_chromeRounded ? g_chromeBorder : 0;
    return Theme::active().classic ? 2 : g_chromeBorder;
}

int FloatingPanel::grip() const
{
    return std::max(kBorder, borderWidth());
}

void FloatingPanel::applyChrome()
{
    // Las ventanas que encajan su contenido (Herramientas) conservan sus columnas: crecen o
    // encogen con la cabecera y el borde.
    const auto* fit = dynamic_cast<const PanelContent*>(m_content);
    const QVariant layoutState = fit ? fit->layoutState() : QVariant();
    const QSize contentBefore = m_content->size();
    // paint.js: 5 px arriba, abajo y a la izquierda del título; el botón de cerrar casi en el borde.
    // Paint.NET: 31 px de alto con su botón de 19, el título a 8 px y la X casi en el borde.
    auto* titleLayout = static_cast<QBoxLayout*>(m_titleBar->layout());
    if (panelFrame() == PanelFrame::Luna)
        titleLayout->setContentsMargins(6, 3, 4, 3);
    else if (panelFrame() == PanelFrame::Metro)
        // Windows 8: la X cuelga del contorno, a ras del marco de la derecha.
        titleLayout->setContentsMargins(8, 1, 6, 4);
    else if (panelFrame() == PanelFrame::Aero && WindowFrame::panelClose7() == WindowFrame::PanelClose7::Hanging)
        // La X unida al borde de arriba: cuelga del contorno (el título, igual de centrado).
        titleLayout->setContentsMargins(8, 1, 6, 3);
    else if (panelFrame() == PanelFrame::Aero)
        titleLayout->setContentsMargins(8, 4, 6, 3);
    else if (Theme::paintNetLook())
        titleLayout->setContentsMargins(8, 4, 1, 4);
    else if (windows10())
        titleLayout->setContentsMargins(6, 5, 2, 5);
    else
        titleLayout->setContentsMargins(7, 1, 1, 1);
    const bool hangingClose = hangingPanelClose();
    // Paint.NET: el título centrado y la X algo más abajo (a 8 px de arriba y a 4 de abajo).
    const bool lowClose = paintNetChrome();
    titleLayout->setAlignment(m_close, hangingClose ? Qt::AlignTop : lowClose ? Qt::AlignBottom : Qt::Alignment());
    if (m_maximize)
        titleLayout->setAlignment(m_maximize, lowClose ? Qt::AlignBottom : Qt::AlignVCenter);
    m_title->setMinimumHeight(lowClose ? m_close->sizeHint().height() + 4 : 0);
    m_title->setContentsMargins(0, hangingClose ? 3 : 0, 0, lowClose ? 2 : 0);
    m_close->updateGeometry();
    titleLayout->invalidate();
    QEvent relayout(QEvent::StyleChange);
    event(&relayout);
    const int inset = titleInset();
    m_titleBar->setGeometry(inset, inset, width() - 2 * inset, m_titleBar->sizeHint().height());
    if (fit && !m_maximized && !m_docked) {
        // Si lo que pide la distribución guardada es lo mismo que ya mide el contenido (salvo el
        // redondeo de la escala de Colores), se queda exactamente igual: si no, cada vez que se
        // aplicaba un ajuste (los cursores, por ejemplo) la ventana cambiaba un poco de tamaño.
        QSize content = fit->sizeForLayout(layoutState);
        if (content.isValid() && contentBefore.isValid() && std::abs(content.width() - contentBefore.width()) <= 2
            && std::abs(content.height() - contentBefore.height()) <= 2)
            content = contentBefore;
        if (content.isValid() && content + chromeSize() != size())
            resize(content + chromeSize());
    }
    if (m_maximize)
        m_maximize->updateGeometry();
    if (m_maximized)
        reposition();
    update();
}

void FloatingPanel::updateColors()
{
    const bool kde = Theme::current() == Theme::Scheme::Kde;
    setAutoFillBackground(kde);
    m_titleBar->setAutoFillBackground(kde);
    m_titleBar->setBackgroundRole(QPalette::Highlight);
    m_title->setForegroundRole(kde ? QPalette::HighlightedText : QPalette::WindowText);
    if (kde) {
        m_titleBar->setPalette(QPalette());
        return;
    }
    // El color va también en la etiqueta: con la hoja de estilo, no hereda el de la cabecera.
    const Theme::Spec s = Theme::active();
    for (QWidget* w : {m_titleBar, static_cast<QWidget*>(m_title)}) {
        QPalette p = w->palette();
        p.setColor(QPalette::WindowText, s.panelTitleText);
        w->setPalette(p);
    }
    QFont font = m_title->font();
    font.setBold(s.classic || panelFrame() == PanelFrame::Luna);
    font.setStyleStrategy(s.pixelFont ? QFont::NoAntialias : QFont::PreferDefault);
    m_title->setFont(font);
}

void FloatingPanel::paintEvent(QPaintEvent* e)
{
    if (Theme::current() == Theme::Scheme::Kde) {
        QFrame::paintEvent(e);
        return;
    }
    const Theme::Spec s = Theme::active();
    QPainter p(this);
    if (const PanelFrame frame = panelFrame(); frame == PanelFrame::Metro) {
        paintMetroFrame(p);
        return;
    } else if (frame != PanelFrame::Plain) {
        paintFrame(p, frame == PanelFrame::Luna);
        return;
    }
    // Con el estilo de Windows 10, las esquinas algo redondeadas de las ventanas de Paint.NET; el
    // borde, del grosor elegido. Con el aspecto de Paint.NET, rectas y sin borde.
    const bool paintNet = Theme::paintNetLook();
    const qreal radius = g_chromeRounded ? 7 : paintNet ? 0 : windows10() ? 7 : s.radius;
    const qreal half = s.classic ? 0.5 : borderWidth() / 2.0;
    QPainterPath shape;
    shape.addRoundedRect(QRectF(rect()).adjusted(half, half, -half, -half), radius, radius);
    p.setRenderHint(QPainter::Antialiasing, radius > 0);
    p.fillPath(shape, s.panel);
    // Cabecera de un color o en degradado (Windows 98: azul marino a azul).
    const QRect title(0, 0, width(), m_titleBar->geometry().bottom() + 1);
    if (s.panelTitle != s.panel || s.panelTitleEnd != s.panelTitle) {
        QLinearGradient gradient(title.topLeft(), title.topRight());
        gradient.setColorAt(0, s.panelTitle);
        gradient.setColorAt(1, s.panelTitleEnd);
        p.save();
        p.setClipPath(shape);
        p.fillRect(s.classic ? title.adjusted(3, 3, -3, 0) : title, gradient);
        p.restore();
    }
    if (s.classic) {
        // Marco en relieve de dos líneas, como las ventanas de 98.css.
        const QRect r = rect().adjusted(0, 0, -1, -1);
        const QColor face = s.panel;
        auto bevel = [&p](const QRect& box, const QColor& topLeft, const QColor& bottomRight) {
            p.setPen(topLeft);
            p.drawLine(box.topLeft(), box.topRight());
            p.drawLine(box.topLeft(), box.bottomLeft());
            p.setPen(bottomRight);
            p.drawLine(box.bottomLeft(), box.bottomRight());
            p.drawLine(box.topRight(), box.bottomRight());
        };
        p.setRenderHint(QPainter::Antialiasing, false);
        bevel(r, face.lighter(115), face.darker(280));
        bevel(r.adjusted(1, 1, -1, -1), Qt::white, face.darker(150));
        return;
    }
    if (paintNet)
        return;
    QColor border = s.panel;
    border = QColor::fromRgbF(border.redF() * 0.78f + s.text.redF() * 0.22f, border.greenF() * 0.78f + s.text.greenF() * 0.22f,
                              border.blueF() * 0.78f + s.text.blueF() * 0.22f);
    p.setPen(QPen(border, borderWidth(), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(shape);
}

// Los marcos de XP y de Windows 7: la cabecera ocupa todo el ancho (sobre el borde) y el contenido
// va dentro del borde, debajo.
void FloatingPanel::paintFrame(QPainter& p, bool luna)
{
    const Theme::Spec s = Theme::active();
    const QRectF r = QRectF(rect());
    const int titleBottom = m_titleBar->geometry().bottom() + 1;
    // El recuadro del contenido con las medidas de la ventana, no con layout()->contentsRect(): un
    // cambio en lo de dentro (el color en Colores) invalida el diseño y, hasta que se recoloca, ese
    // rectángulo está vacío; si se pinta justo entonces, detrás de la rueda y de las muestras
    // quedaba el cristal del marco sin el fondo del contenido.
    QRect body = contentsRect().marginsRemoved(layout()->contentsMargins());
    p.setRenderHint(QPainter::Antialiasing);
    if (luna) {
        // XP.css: la cabecera de Luna con las esquinas de arriba redondeadas y el borde azul.
        auto roundedTop = [](const QRectF& box) {
            constexpr qreal rad = 7;
            QPainterPath path;
            path.moveTo(box.left(), box.bottom());
            path.lineTo(box.left(), box.top() + rad);
            path.arcTo(QRectF(box.left(), box.top(), 2 * rad, 2 * rad), 180, -90);
            path.lineTo(box.right() - rad, box.top());
            path.arcTo(QRectF(box.right() - 2 * rad, box.top(), 2 * rad, 2 * rad), 90, -90);
            path.lineTo(box.bottomRight());
            path.closeSubpath();
            return path;
        };
        const QPainterPath shape = roundedTop(r);
        p.fillPath(shape, QColor(0x00, 0x55, 0xe5));
        QLinearGradient title(QPointF(0, 0), QPointF(0, titleBottom));
        title.setColorAt(0, QColor(0x09, 0x97, 0xff));
        title.setColorAt(0.08, QColor(0x00, 0x53, 0xee));
        title.setColorAt(0.40, QColor(0x00, 0x50, 0xee));
        title.setColorAt(0.88, QColor(0x00, 0x66, 0xff));
        title.setColorAt(0.93, QColor(0x00, 0x66, 0xff));
        title.setColorAt(0.95, QColor(0x00, 0x5b, 0xff));
        title.setColorAt(0.96, QColor(0x00, 0x3d, 0xd7));
        title.setColorAt(1, QColor(0x00, 0x3d, 0xd7));
        p.save();
        p.setClipPath(shape);
        p.fillRect(QRectF(0, 0, width(), titleBottom), title);
        // Los lados: algo más claros por dentro.
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(QColor(0x16, 0x6a, 0xee));
        p.drawLine(QPoint(1, titleBottom), QPoint(1, height() - 2));
        p.drawLine(QPoint(width() - 2, titleBottom), QPoint(width() - 2, height() - 2));
        p.drawLine(QPoint(1, height() - 2), QPoint(width() - 2, height() - 2));
        p.restore();
        p.setPen(QPen(QColor(0x00, 0x13, 0x8c), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(roundedTop(r.adjusted(0.5, 0.5, -0.5, -0.5)));
        p.setRenderHint(QPainter::Antialiasing, false);
        body = QRect(3, titleBottom, width() - 6, height() - titleBottom - 3);
        p.fillRect(body, s.panel);
        return;
    }
    // 7.css: el cristal de Aero (un azul translúcido con brillos), un contorno oscuro con otro
    // blanco por dentro y el contenido gris claro en su recuadro.
    QPainterPath shape;
    shape.addRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    // «Habilitar transparencia» (Configuración): el cristal deja ver la imagen de debajo; con el
    // tema oscuro, ahumado.
    const bool glass = Theme::aeroTransparency();
    p.fillPath(shape, Theme::glassColor(glass, true));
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
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0, 0, 0, 179), 1));
    p.drawPath(shape);
    p.setPen(QPen(QColor(255, 255, 255, 170), 1));
    p.drawRoundedRect(r.adjusted(1.5, 1.5, -1.5, -1.5), 5, 5);
    p.setRenderHint(QPainter::Antialiasing, false);
    body = body.adjusted(-1, -1, 1, 1);
    p.fillRect(body, s.panel);
    p.setPen(QColor(255, 255, 255, 153));
    p.drawRect(body.adjusted(-1, -1, 0, 0));
    p.setPen(QColor(0, 0, 0, 179));
    p.drawRect(body.adjusted(0, 0, -1, -1));
}

// Windows 8, como sus ventanas: todo del color de las ventanas (la cabecera y el marco), la línea
// oscura por fuera y otra más suave alrededor del contenido.
void FloatingPanel::paintMetroFrame(QPainter& p)
{
    const Theme::Spec s = Theme::active();
    const QColor color = s.panelTitle;
    const int b = borderWidth();
    const int titleBottom = m_titleBar->geometry().bottom() + 1;
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(rect(), color);
    const QRect body(b, titleBottom, width() - 2 * b, height() - titleBottom - b);
    p.fillRect(body, s.panel);
    p.setBrush(Qt::NoBrush);
    p.setPen(color.darker(118));
    p.drawRect(body.adjusted(-1, -1, 0, 0));
    p.setPen(color.darker(130));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
}

int FloatingPanel::titleInset() const
{
    // Con el estilo clásico, la cabecera queda dentro del marco en relieve (como en 98.css); con
    // los demás, dentro del borde; con los marcos de XP y 7, de lado a lado.
    if (Theme::current() == Theme::Scheme::Kde)
        return frameWidth();
    if (panelFrame() != PanelFrame::Plain)
        return 0;
    return Theme::active().classic ? 3 : std::max(frameWidth(), borderWidth());
}

QSize FloatingPanel::chromeSize() const
{
    // Márgenes del contenido más el marco (el diseño trabaja dentro de contentsRect()).
    const QMargins m = layout()->contentsMargins();
    const int fw = frameWidth();
    return QSize(m.left() + m.right() + 2 * fw, m.top() + m.bottom() + 2 * fw);
}

void FloatingPanel::updateTitleText()
{
    QString text = m_title->fontMetrics().elidedText(m_fullTitle, Qt::ElideRight, std::max(0, m_title->width()));
    // Como Paint.NET con sus temas claro y oscuro: la ventana Herramientas de dos columnas se titula
    // con las dos primeras letras («To...», «He...»), aunque quepa más; más ancha, el título entero.
    // Con los temas de Windows 7, XP y 98, el título tal cual.
    const Theme::Scheme scheme = Theme::current();
    if (m_id == QLatin1String("tools") && Theme::paintNetLook() && m_fullTitle.size() > 3
        && (scheme == Theme::Scheme::System || scheme == Theme::Scheme::Light || scheme == Theme::Scheme::Dark))
        if (auto* tools = qobject_cast<ToolsPanel*>(m_content); tools && tools->columns() <= 2)
            text = m_fullTitle.left(2) + QStringLiteral("...");
    m_title->setText(text);
    m_title->setToolTip(m_title->text() == m_fullTitle ? QString() : m_fullTitle);
}

bool FloatingPanel::event(QEvent* e)
{
    switch (e->type()) {
    case QEvent::WindowActivate:
        // Fuera de Kaint, un clic la activa: Kaint se vería inactivo y sus atajos (Ctrl+Z, las letras
        // de las herramientas...) no llegarían. Se le devuelve en cuanto se sabe que no se escribe aquí.
        if (m_detached)
            QTimer::singleShot(150, this, [this] { returnActivation(); });
        break;
    case QEvent::Polish:
    case QEvent::StyleChange:
    case QEvent::FontChange: {
        const int titleHeight = m_titleBar->sizeHint().height() + titleInset() - frameWidth();
        // Paint.NET: el contenido casi pegado a los bordes y justo debajo de la cabecera.
        const bool paintNet = paintNetChrome();
        const int side = paintNet ? 2 : grip() - frameWidth();
        layout()->setContentsMargins(side, titleHeight + (paintNet ? 0 : 2), side, side);
        break;
    }
    default:
        break;
    }
    return QFrame::event(e);
}

void FloatingPanel::setAnchor(Corner corner, QPoint offset)
{
    m_corner = corner;
    m_offset = offset;
    reposition();
}

QRect FloatingPanel::area() const
{
    // Fuera: el monitor en el que está (sin la barra de tareas).
    if (m_detached) {
        const QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen();
        return sc ? sc->availableGeometry() : QRect();
    }
    // Como en paint.js, con las reglas visibles las ventanas se colocan junto a ellas, sin taparlas.
    if (const auto* workspace = qobject_cast<const Workspace*>(parentWidget()))
        return workspace->panelArea();
    return parentWidget() ? parentWidget()->rect() : QRect();
}

void FloatingPanel::reposition()
{
    if (!parentWidget() || m_docked || m_detached)
        return;
    if (m_maximized && !m_applyingMaximized) {
        applyMaximizedGeometry();
        return;
    }
    const QRect a = area();
    QPoint pos;
    switch (m_corner) {
    case TopLeft: pos = m_offset; break;
    case TopRight: pos = QPoint(a.width() - width() - m_offset.x(), m_offset.y()); break;
    case BottomLeft: pos = QPoint(m_offset.x(), a.height() - height() - m_offset.y()); break;
    case BottomRight: pos = QPoint(a.width() - width() - m_offset.x(), a.height() - height() - m_offset.y()); break;
    }
    pos.setX(std::clamp(pos.x(), 0, std::max(0, a.width() - width())));
    pos.setY(std::clamp(pos.y(), 0, std::max(0, a.height() - height())));
    move(pos + a.topLeft());
}

void FloatingPanel::updateAnchorFromGeometry()
{
    // (Fuera se conserva el sitio de dentro, para cuando vuelva.)
    if (!parentWidget() || m_detached)
        return;
    const QRect a = area();
    const QRect g = geometry().translated(-a.topLeft());
    const bool right = g.center().x() > a.width() / 2;
    const bool bottom = g.center().y() > a.height() / 2;
    m_corner = bottom ? (right ? BottomRight : BottomLeft) : (right ? TopRight : TopLeft);
    m_offset = QPoint(right ? a.width() - g.right() - 1 : g.left(), bottom ? a.height() - g.bottom() - 1 : g.top());
}

Qt::Edges FloatingPanel::edgesAt(const QPoint& pos) const
{
    if (!m_resizable || m_maximized || m_docked)
        return {};
    const int b = grip();
    const int corner = 3 * b;
    Qt::Edges e;
    if (pos.x() < b)
        e |= Qt::LeftEdge;
    else if (pos.x() >= width() - b)
        e |= Qt::RightEdge;
    if (pos.y() < b)
        e |= Qt::TopEdge;
    else if (pos.y() >= height() - b)
        e |= Qt::BottomEdge;
    if (e & (Qt::LeftEdge | Qt::RightEdge)) {
        if (pos.y() < corner)
            e |= Qt::TopEdge;
        else if (pos.y() >= height() - corner)
            e |= Qt::BottomEdge;
    }
    if (e & (Qt::TopEdge | Qt::BottomEdge)) {
        if (pos.x() < corner)
            e |= Qt::LeftEdge;
        else if (pos.x() >= width() - corner)
            e |= Qt::RightEdge;
    }
    return e;
}

void FloatingPanel::updateEdgeCursor(Qt::Edges edges)
{
    const bool horizontal = edges & (Qt::LeftEdge | Qt::RightEdge);
    const bool vertical = edges & (Qt::TopEdge | Qt::BottomEdge);
    if (horizontal && vertical) {
        const bool falling = bool(edges & Qt::LeftEdge) == bool(edges & Qt::TopEdge);
        setCursor(falling ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
    } else if (horizontal) {
        setCursor(Qt::SizeHorCursor);
    } else if (vertical) {
        setCursor(Qt::SizeVerCursor);
    } else {
        unsetCursor();
    }
    if (edges)
        m_titleBar->setCursor(cursor());
    else
        m_titleBar->setCursor(Qt::SizeAllCursor);
}

QRect FloatingPanel::constrained(const QRect& proposed, Qt::Edges edges) const
{
    QRect g = proposed;
    const QRect area = parentWidget() ? this->area() : QRect(QPoint(0, 0), QSize(100000, 100000));
    if (edges & Qt::LeftEdge)
        g.setLeft(std::max(g.left(), area.left()));
    if (edges & Qt::RightEdge)
        g.setRight(std::min(g.right(), area.right()));
    if (edges & Qt::TopEdge)
        g.setTop(std::max(g.top(), area.top()));
    if (edges & Qt::BottomEdge)
        g.setBottom(std::min(g.bottom(), area.bottom()));

    const QSize chrome = chromeSize();
    const QSize minSize = minimumSizeHint().expandedTo(chrome + QSize(24, 24));
    QSize size = g.size().expandedTo(minSize);
    if (const auto* fit = dynamic_cast<const PanelContent*>(m_content)) {
        Qt::Orientations changed;
        if (edges & (Qt::LeftEdge | Qt::RightEdge))
            changed |= Qt::Horizontal;
        if (edges & (Qt::TopEdge | Qt::BottomEdge))
            changed |= Qt::Vertical;
        size = fit->fitSize(size - chrome, changed) + chrome;
    }
    if (edges & Qt::LeftEdge)
        g.setLeft(g.right() - size.width() + 1);
    else
        g.setWidth(size.width());
    if (edges & Qt::TopEdge)
        g.setTop(g.bottom() - size.height() + 1);
    else
        g.setHeight(size.height());
    // Con menos columnas, la ventana crece a lo alto: que no se salga del área.
    if (parentWidget()) {
        if (g.bottom() > area.bottom())
            g.moveBottom(area.bottom());
        if (g.top() < area.top())
            g.moveTop(area.top());
        if (g.right() > area.right())
            g.moveRight(area.right());
        if (g.left() < area.left())
            g.moveLeft(area.left());
    }
    return g;
}

QSize FloatingPanel::contentSize() const
{
    const_cast<FloatingPanel*>(this)->ensurePolished();
    return size() - chromeSize();
}

void FloatingPanel::resizeForContent(QSize content)
{
    ensurePolished();
    resize(content + chromeSize());
}

void FloatingPanel::fitToContent()
{
    if (const auto* fit = dynamic_cast<const PanelContent*>(m_content)) {
        const QSize chrome = chromeSize();
        resize(fit->fitSize(size() - chrome, Qt::Horizontal) + chrome);
    }
}

void FloatingPanel::mousePressEvent(QMouseEvent* e)
{
    const Qt::Edges edges = edgesAt(e->position().toPoint());
    if (e->button() == Qt::LeftButton && edges) {
        m_resizeEdges = edges;
        m_pressGlobal = e->globalPosition().toPoint();
        m_pressGeometry = geometry();
        raise();
        e->accept();
        return;
    }
    raise();
    QFrame::mousePressEvent(e);
}

void FloatingPanel::mouseMoveEvent(QMouseEvent* e)
{
    if (m_resizeEdges) {
        const QPoint d = e->globalPosition().toPoint() - m_pressGlobal;
        QRect g = m_pressGeometry;
        if (m_resizeEdges & Qt::LeftEdge)
            g.setLeft(g.left() + d.x());
        if (m_resizeEdges & Qt::RightEdge)
            g.setRight(g.right() + d.x());
        if (m_resizeEdges & Qt::TopEdge)
            g.setTop(g.top() + d.y());
        if (m_resizeEdges & Qt::BottomEdge)
            g.setBottom(g.bottom() + d.y());
        setGeometry(constrained(g, m_resizeEdges));
        e->accept();
        return;
    }
    updateEdgeCursor(edgesAt(e->position().toPoint()));
    QFrame::mouseMoveEvent(e);
}

void FloatingPanel::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_resizeEdges && e->button() == Qt::LeftButton) {
        m_resizeEdges = {};
        updateAnchorFromGeometry();
        saveState();
        e->accept();
        return;
    }
    QFrame::mouseReleaseEvent(e);
}

bool FloatingPanel::eventFilter(QObject* obj, QEvent* e)
{
    if (obj == m_title && e->type() == QEvent::Resize)
        updateTitleText();
    if (obj == m_content) {
        if (e->type() == QEvent::Enter && !m_resizeEdges)
            updateEdgeCursor({});
        return QFrame::eventFilter(obj, e);
    }
    if (obj != m_titleBar && obj != m_title)
        return QFrame::eventFilter(obj, e);

    // En la cabecera, la franja del borde también cambia el tamaño.
    auto* me = static_cast<QMouseEvent*>(e);
    switch (e->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        if (me->button() != Qt::LeftButton)
            break;
        // Doble clic en la cabecera: maximizar o restaurar (si tiene el botón).
        if (e->type() == QEvent::MouseButtonDblClick && m_maximizable && !m_docked) {
            m_dragging = false;
            setMaximized(!m_maximized);
            return true;
        }
        // Maximizada o acoplada, no se mueve.
        if (m_maximized || m_docked) {
            raise();
            return true;
        }
        const QPoint local = mapFromGlobal(me->globalPosition().toPoint());
        if (const Qt::Edges edges = edgesAt(local)) {
            m_resizeEdges = edges;
            m_pressGlobal = me->globalPosition().toPoint();
            m_pressGeometry = geometry();
            raise();
            return true;
        }
        m_dragging = true;
        m_dragOffset = me->globalPosition().toPoint() - pos();
        m_dragGrab = mapFromGlobal(me->globalPosition().toPoint());
        raise();
        return true;
    }
    case QEvent::MouseMove:
        if (m_resizeEdges) {
            QMouseEvent forwarded(QEvent::MouseMove, mapFromGlobal(me->globalPosition()), me->globalPosition(),
                                  me->button(), me->buttons(), me->modifiers());
            mouseMoveEvent(&forwarded);
            return true;
        }
        if (m_dragging) {
            const QPoint global = me->globalPosition().toPoint();
            // Con el puntero fuera de la ventana de Kaint, la ventana sale de ella y sigue al ratón.
            if (!m_detached && canDetach() && m_workspace && !m_workspace->window()->frameGeometry().contains(global)) {
                // (Por donde se agarró al pulsar: pegada al borde, el puntero ya se había alejado.)
                const QPoint grab(std::clamp(m_dragGrab.x(), 0, std::max(0, width() - 1)),
                                  std::clamp(m_dragGrab.y(), 0, std::max(0, height() - 1)));
                setDetached(true, global - grab);
                m_dragOffset = grab;
                m_titleBar->grabMouse();
                m_grabbing = true;
                return true;
            }
            QPoint p = global - m_dragOffset;
            // Mayús suelta la ventana donde esté, sin acoplarla.
            if (g_snapping && !(me->modifiers() & Qt::ShiftModifier))
                p = snapped(p);
            if (!m_detached) {
                const QRect a = area();
                p.setX(std::clamp(p.x(), a.left(), std::max(a.left(), a.right() + 1 - width())));
                p.setY(std::clamp(p.y(), a.top(), std::max(a.top(), a.bottom() + 1 - height())));
            }
            move(p);
            return true;
        }
        updateEdgeCursor(edgesAt(mapFromGlobal(me->globalPosition().toPoint())));
        break;
    case QEvent::MouseButtonRelease:
        if (m_resizeEdges) {
            m_resizeEdges = {};
            updateAnchorFromGeometry();
            saveState();
            return true;
        }
        if (m_dragging) {
            m_dragging = false;
            if (m_grabbing) {
                m_titleBar->releaseMouse();
                m_grabbing = false;
            }
            // Fuera, soltada sobre el área de trabajo de Kaint: vuelve dentro, donde se soltó.
            if (m_detached && m_workspace && m_workspace->isVisible()
                && QRect(m_workspace->mapToGlobal(QPoint(0, 0)), m_workspace->size()).contains(me->globalPosition().toPoint()))
                setDetached(false);
            updateAnchorFromGeometry();
            saveState();
            return true;
        }
        break;
    default:
        break;
    }
    return QFrame::eventFilter(obj, e);
}

void FloatingPanel::resizeEvent(QResizeEvent* e)
{
    QFrame::resizeEvent(e);
    const int inset = titleInset();
    m_titleBar->setGeometry(inset, inset, width() - 2 * inset, m_titleBar->sizeHint().height());
    if (!m_dragging && !m_resizeEdges)
        reposition();
    if (auto* workspace = qobject_cast<Workspace*>(parentWidget()))
        workspace->updatePanelsOverImage();
}

FloatingPanel::Placement FloatingPanel::currentPlacement() const
{
    Placement p;
    p.corner = m_corner;
    p.offset = m_offset;
    p.size = size();
    if (const auto* fit = dynamic_cast<const PanelContent*>(m_content))
        p.layout = fit->layoutState();
    p.visible = !isHidden();
    return p;
}

void FloatingPanel::restorePlacement(const Placement& placement)
{
    m_corner = placement.corner;
    m_offset = placement.offset;
    QSize size = placement.size;
    if (const auto* fit = dynamic_cast<const PanelContent*>(m_content)) {
        const QSize content = fit->sizeForLayout(placement.layout);
        if (content.isValid())
            size = content + chromeSize();
    }
    if (size.isValid())
        resize(size.expandedTo(minimumSizeHint()));
    reposition();
}

void FloatingPanel::saveState() const
{
    // Maximizada o acoplada, lo que se guarda es cómo estaba antes (y si estaba maximizada).
    Placement p = m_docked ? m_dockSaved : m_maximized ? m_restore : currentPlacement();
    if (!m_docked)
        p.visible = !isHidden();
    QSettings s;
    s.beginGroup(panelGroup(m_id));
    s.setValue(QStringLiteral("corner"), int(p.corner));
    s.setValue(QStringLiteral("offset"), p.offset);
    s.setValue(QStringLiteral("size"), p.size);
    if (dynamic_cast<const PanelContent*>(m_content))
        s.setValue(QStringLiteral("layout"), p.layout);
    s.setValue(QStringLiteral("visible"), p.visible);
    s.setValue(QStringLiteral("maximized"), m_docked ? m_dockWasMaximized : m_maximized);
    // Fuera de la ventana: dónde, en la pantalla (el sitio de dentro, arriba, es para cuando vuelva).
    const bool detached = m_detached || m_wantDetached;
    s.setValue(QStringLiteral("detached"), detached);
    if (detached)
        s.setValue(QStringLiteral("detachedPos"), m_detached ? pos() : m_detachedPos);
    s.endGroup();
}

void FloatingPanel::setMaximizable(bool on)
{
    m_maximizable = on;
    if (on && !m_maximize) {
        m_maximize = new PanelTitleButton(PanelTitleButton::Glyph::Maximize, m_titleBar);
        m_maximize->setCheckable(true);
        m_maximize->setToolTip(tr("Maximizar"));
        auto* titleLayout = static_cast<QBoxLayout*>(m_titleBar->layout());
        titleLayout->insertWidget(titleLayout->indexOf(m_close), m_maximize, 0,
                                  paintNetChrome() ? Qt::AlignBottom : Qt::AlignVCenter);
        connect(m_maximize, &QAbstractButton::clicked, this, [this] { setMaximized(!m_maximized); });
    }
    if (m_maximize)
        m_maximize->setVisible(on && !m_docked);
    if (!on && m_maximized)
        setMaximized(false);
    else if (on && m_wantMaximized && !m_docked)
        setMaximized(true);
    m_wantMaximized = false;
}

void FloatingPanel::setMaximized(bool on)
{
    if (on == m_maximized || (on && (!m_maximizable || m_docked)))
        return;
    // (Maximizada ocupa el alto del área de trabajo: fuera, primero vuelve dentro.)
    if (on && m_detached)
        setDetached(false);
    auto* fit = dynamic_cast<PanelContent*>(m_content);
    if (on) {
        m_restore = currentPlacement();
        m_maximized = true;
        if (fit)
            fit->setMaximized(true);
        // Del lado en que está, arriba.
        const bool right = m_corner == TopRight || m_corner == BottomRight;
        m_corner = right ? TopRight : TopLeft;
        m_offset = QPoint(m_offset.x(), 8);
        applyMaximizedGeometry();
    } else {
        m_maximized = false;
        if (fit)
            fit->setMaximized(false);
        restorePlacement(m_restore);
    }
    if (m_maximize) {
        const QSignalBlocker block(m_maximize);
        m_maximize->setChecked(m_maximized);
        m_maximize->setToolTip(m_maximized ? tr("Restaurar") : tr("Maximizar"));
    }
    raise();
    emit maximizedChanged(m_maximized);
    saveState();
}

void FloatingPanel::applyMaximizedGeometry()
{
    if (!parentWidget() || m_applyingMaximized)
        return;
    m_applyingMaximized = true;
    const QRect a = area();
    constexpr int kInset = 8;
    const int h = std::max(minimumSizeHint().height(), a.height() - 2 * kInset);
    // El ancho de antes de maximizarla (no el de ahora: al abrir Kaint el área todavía es pequeña y
    // la ventana se quedaba estrecha).
    int w = m_restore.size.isValid() ? m_restore.size.width() : width();
    if (const auto* fit = dynamic_cast<const PanelContent*>(m_content)) {
        const QSize content = fit->maximizedSize(h - chromeSize().height());
        if (content.isValid())
            w = content.width() + chromeSize().width();
    }
    m_offset.setY(kInset);
    resize(std::min(w, std::max(1, a.width())), h);
    reposition();
    m_applyingMaximized = false;
}

void FloatingPanel::addTitleButton(QAbstractButton* button)
{
    auto* titleLayout = static_cast<QBoxLayout*>(m_titleBar->layout());
    // (Cambiar de padre la esconde: conserva si se veía.)
    const bool hidden = button->isHidden();
    button->setParent(m_titleBar);
    button->setFocusPolicy(Qt::NoFocus);
    const int before = m_maximize ? titleLayout->indexOf(m_maximize) : titleLayout->indexOf(m_close);
    titleLayout->insertWidget(before, button, 0, Qt::AlignVCenter);
    button->setHidden(hidden);
}

void FloatingPanel::setDocked(bool on)
{
    if (on == m_docked)
        return;
    if (on) {
        if (m_detached)
            setDetached(false);
        m_wantDetached = false;
        m_dockWasMaximized = m_maximized;
        if (m_maximized)
            setMaximized(false);
        m_dockSaved = currentPlacement();
        m_docked = true;
        if (m_maximize)
            m_maximize->hide();
        return;
    }
    m_docked = false;
    restorePlacement(m_dockSaved);
    setVisible(m_dockSaved.visible);
    if (m_maximize)
        m_maximize->setVisible(m_maximizable);
    if (m_dockWasMaximized && m_maximizable)
        setMaximized(true);
}

void FloatingPanel::restoreState(Corner defaultCorner, QPoint defaultOffset, QSize defaultSize)
{
    m_defaultCorner = defaultCorner;
    m_defaultOffset = defaultOffset;
    m_defaultSize = defaultSize;
    ensurePolished();
    QSettings s;
    // La primera vez con KDE (o sin él), el sitio y si se ve, los del otro; el tamaño, el de fábrica.
    const bool own = s.contains(panelGroup(m_id) + QStringLiteral("/corner"));
    s.beginGroup(own ? panelGroup(m_id) : otherPanelGroup(m_id));
    QSize size = own ? s.value(QStringLiteral("size")).toSize() : QSize();
    if (const auto* fit = dynamic_cast<const PanelContent*>(m_content)) {
        const QSize fromLayout = own ? fit->sizeForLayout(s.value(QStringLiteral("layout"))) : QSize();
        size = fromLayout.isValid() ? fromLayout + chromeSize() : QSize();
    }
    if (!size.isValid())
        size = defaultSize.isValid() ? defaultSize : sizeHint();
    resize(size.expandedTo(minimumSizeHint()));
    m_corner = Corner(s.value(QStringLiteral("corner"), int(defaultCorner)).toInt());
    m_offset = s.value(QStringLiteral("offset"), defaultOffset).toPoint();
    setVisible(s.value(QStringLiteral("visible"), true).toBool());
    m_wantMaximized = s.value(QStringLiteral("maximized"), false).toBool();
    // Guardada fuera de la ventana: sale al mostrarse Kaint (Workspace::showEvent).
    m_wantDetached = own && canDetach() && s.value(QStringLiteral("detached"), false).toBool();
    m_detachedPos = s.value(QStringLiteral("detachedPos")).toPoint();
    s.endGroup();
    fitToContent();
    reposition();
}

void FloatingPanel::resetToDefault()
{
    if (m_docked)
        return;
    m_wantDetached = false;
    if (m_detached)
        setDetached(false);
    setMaximized(false);
    resize((m_defaultSize.isValid() ? m_defaultSize : sizeHint()).expandedTo(minimumSizeHint()));
    fitToContent();
    m_corner = m_defaultCorner;
    m_offset = m_defaultOffset;
    show();
    raise();
    reposition();
}

void FloatingPanel::setTranslucent(bool on)
{
    m_translucent = on;
    if (m_fade)
        m_fade->stop();
    // (Fuera de Kaint no hay imagen debajo: siempre opaca.)
    if (m_detached) {
        if (m_opacity) {
            setGraphicsEffect(nullptr);
            m_opacity = nullptr;
        }
        return;
    }
    if (on) {
        if (!m_opacity) {
            m_opacity = new QGraphicsOpacityEffect(this);
            setGraphicsEffect(m_opacity);
        }
        m_opacity->setOpacity(restingOpacity());
    } else if (m_opacity) {
        setGraphicsEffect(nullptr);
        m_opacity = nullptr;
    }
}

qreal FloatingPanel::restingOpacity() const
{
    const bool translucent = m_translucent && !m_detached && !underMouse() && (!g_overImageOnly || m_overImage);
    return translucent ? Theme::active().panelOpacity / 100.0 : 1.0;
}

void FloatingPanel::setTranslucentOverImageOnly(bool on)
{
    g_overImageOnly = on;
}

bool FloatingPanel::translucentOverImageOnly()
{
    return g_overImageOnly;
}

void FloatingPanel::setOverImage(bool on)
{
    if (on == m_overImage)
        return;
    m_overImage = on;
    // Mientras se arrastra o con el puntero encima sigue opaca; si no, cambia con un fundido.
    if (!m_translucent || !m_opacity || m_dragging || m_resizeEdges || underMouse())
        return;
    if (Animations::enabled() && isVisible())
        fadeOpacity(m_opacity->opacity(), restingOpacity());
    else
        m_opacity->setOpacity(restingOpacity());
}

void FloatingPanel::moveEvent(QMoveEvent* e)
{
    QFrame::moveEvent(e);
    if (auto* workspace = qobject_cast<Workspace*>(parentWidget()))
        workspace->updatePanelsOverImage();
}

void FloatingPanel::showEvent(QShowEvent* e)
{
    QFrame::showEvent(e);
    if (auto* workspace = qobject_cast<Workspace*>(parentWidget()))
        workspace->updatePanelsOverImage();
}

void FloatingPanel::fadeOpacity(qreal from, qreal to)
{
    // Como las ventanas de paint.js: la opacidad cambia en 180 ms. Sin translucidez, el efecto
    // solo existe mientras dura el fundido.
    if (m_fade)
        m_fade->stop();
    if (!m_opacity) {
        m_opacity = new QGraphicsOpacityEffect(this);
        setGraphicsEffect(m_opacity);
    }
    m_fade = Animations::run(this, from, to, Animations::kPanelFade, QEasingCurve::OutCubic,
                             [this](qreal v) {
                                 if (m_opacity)
                                     m_opacity->setOpacity(v);
                             },
                             [this] {
                                 if (!m_translucent && m_opacity) {
                                     setGraphicsEffect(nullptr);
                                     m_opacity = nullptr;
                                 }
                             });
}

void FloatingPanel::showAnimated()
{
    restoreDetached();
    show();
    raise();
    reposition();
    if (Animations::enabled() && !m_detached)
        fadeOpacity(0.0, restingOpacity());
}

void FloatingPanel::enterEvent(QEnterEvent* e)
{
    if (m_translucent && m_opacity && !m_detached)
        fadeOpacity(m_opacity->opacity(), 1.0);
    QFrame::enterEvent(e);
}

void FloatingPanel::leaveEvent(QEvent* e)
{
    if (m_translucent && m_opacity && !m_detached)
        fadeOpacity(m_opacity->opacity(), restingOpacity());
    QFrame::leaveEvent(e);
}

Workspace* FloatingPanel::workspace() const
{
    return m_workspace;
}

bool FloatingPanel::canDetach()
{
#ifdef KAINT_ANDROID
    return false;
#else
    // Wayland no deja a las aplicaciones colocar sus ventanas (ni saber dónde están): la ventana
    // saldría donde quisiera el compositor y no se podría recordar su sitio. Sin pantalla, tampoco.
    const QString platform = QGuiApplication::platformName();
    return !platform.startsWith(QLatin1String("wayland")) && platform != QLatin1String("offscreen")
           && platform != QLatin1String("minimal") && !platform.startsWith(QLatin1String("eglfs"))
           && !platform.startsWith(QLatin1String("linuxfb")) && platform != QLatin1String("vnc");
#endif
}

void FloatingPanel::setDetached(bool on, QPoint globalTopLeft)
{
    if (on == m_detached || !m_workspace)
        return;
    if (on && (!canDetach() || m_docked))
        return;
    const bool visible = !isHidden();
    if (m_fade)
        m_fade->stop();
    if (m_opacity) {
        setGraphicsEffect(nullptr);
        m_opacity = nullptr;
    }
    if (on) {
        if (m_maximized)
            setMaximized(false);
        m_detached = true;
        m_wantDetached = false;
        // Una ventana de herramientas de Kaint: siempre encima de ella, se oculta al minimizarla y
        // se cierra con ella. Sin marco del sistema: el suyo, como dentro.
        setParent(m_workspace->window(), Qt::Tool | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_ShowWithoutActivating);
        move(globalTopLeft);
        if (visible)
            show();
        raise();
    } else {
        const QPoint inside = m_workspace->mapFromGlobal(pos());
        m_detached = false;
        setAttribute(Qt::WA_ShowWithoutActivating, false);
        setParent(m_workspace, Qt::SubWindow);
        const QRect a = area();
        move(std::clamp(inside.x(), a.left(), std::max(a.left(), a.right() + 1 - width())),
             std::clamp(inside.y(), a.top(), std::max(a.top(), a.bottom() + 1 - height())));
        updateAnchorFromGeometry();
        if (visible)
            show();
        raise();
        // (La translucidez sobre la imagen, otra vez.)
        setTranslucent(m_translucent);
        m_workspace->updatePanelsOverImage();
    }
}

void FloatingPanel::restoreDetached()
{
    if (!m_wantDetached || m_detached || m_docked)
        return;
    m_wantDetached = false;
    // Solo si la cabecera sigue en algún monitor (si no, se queda dentro, en su sitio).
    const QRect title(m_detachedPos, QSize(width(), std::max(12, m_titleBar->sizeHint().height())));
    for (const QScreen* sc : QGuiApplication::screens()) {
        if (sc->availableGeometry().intersects(title.adjusted(16, 0, -16, 0))) {
            setDetached(true, m_detachedPos);
            return;
        }
    }
}

void FloatingPanel::ensureOnScreen()
{
    if (!m_detached)
        return;
    const QRect title(pos(), QSize(width(), std::max(12, m_titleBar->sizeHint().height())));
    for (const QScreen* sc : QGuiApplication::screens())
        if (sc->availableGeometry().intersects(title.adjusted(16, 0, -16, 0)))
            return;
    // Su monitor se desconectó: vuelve dentro de Kaint, al sitio que tenía dentro.
    setDetached(false);
    reposition();
    saveState();
}

void FloatingPanel::returnActivation()
{
    if (!m_detached || !m_workspace || QApplication::activeWindow() != this)
        return;
    // Escribiendo en un campo (el código del color, un número...): la ventana sigue activa.
    if (const QWidget* f = QApplication::focusWidget(); f && isAncestorOf(f)) {
        if (qobject_cast<const QLineEdit*>(f) || qobject_cast<const QAbstractSpinBox*>(f) || qobject_cast<const QTextEdit*>(f)
            || qobject_cast<const QPlainTextEdit*>(f))
            return;
        if (const auto* combo = qobject_cast<const QComboBox*>(f); combo && combo->isEditable())
            return;
    }
    if (QApplication::mouseButtons() != Qt::NoButton) {
        // (Aún con el botón pulsado, arrastrando algo de la ventana: después.)
        QTimer::singleShot(150, this, [this] { returnActivation(); });
        return;
    }
    m_workspace->window()->activateWindow();
}

// ---------------------------------------------------------------------------

Workspace::Workspace(Canvas* canvas, QWidget* parent)
    : QWidget(parent)
    , m_canvas(canvas)
{
    m_canvas->setParent(this);
    connect(m_canvas, &Canvas::rulersVisibilityChanged, this, [this] {
        for (FloatingPanel* p : std::as_const(m_panels))
            p->reposition();
    });
    connect(m_canvas, &Canvas::viewChanged, this, &Workspace::updatePanelsOverImage);
    // Un monitor desconectado (o que cambia de tamaño): las ventanas que estaban fuera, en él,
    // vuelven dentro de Kaint.
    auto check = [this] {
        QTimer::singleShot(0, this, [this] {
            for (FloatingPanel* p : std::as_const(m_panels))
                p->ensureOnScreen();
        });
    };
    connect(qApp, &QGuiApplication::screenRemoved, this, check);
    auto watch = [this, check](QScreen* sc) {
        connect(sc, &QScreen::availableGeometryChanged, this, check);
    };
    for (QScreen* sc : QGuiApplication::screens())
        watch(sc);
    connect(qApp, &QGuiApplication::screenAdded, this, watch);
}

void Workspace::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    // Las guardadas fuera, cuando ya se ve la ventana de Kaint (antes, saldrían solas).
    QTimer::singleShot(0, this, [this] {
        for (FloatingPanel* p : std::as_const(m_panels))
            p->restoreDetached();
    });
}

void Workspace::updatePanelsOverImage()
{
    // La imagen tal como se ve (en coordenadas del área de trabajo), recortada a la vista.
    QRectF image;
    if (const Document* doc = m_canvas->document()) {
        const QWidget* vp = m_canvas->viewport();
        const QPoint offset = vp->mapTo(this, QPoint(0, 0));
        image = m_canvas->imageToView(QRectF(doc->rect())).translated(offset).intersected(QRectF(QRect(offset, vp->size())));
    }
    for (FloatingPanel* p : std::as_const(m_panels))
        p->setOverImage(!p->isDetached() && !image.isEmpty() && image.intersects(QRectF(p->geometry())));
}

QRect Workspace::panelArea() const
{
    QRect r = rect();
    if (m_canvas->rulersVisible())
        r.adjust(Ruler::kThickness, Ruler::kThickness, 0, 0);
    return r;
}

FloatingPanel* Workspace::addPanel(const QString& id, const QString& title, QWidget* content,
                                   FloatingPanel::Corner corner, QPoint offset, QSize size, bool resizable)
{
    auto* panel = new FloatingPanel(id, title, content, this);
    panel->setResizable(resizable);
    panel->restoreState(corner, offset, size);
    panel->raise();
    m_panels.append(panel);
    return panel;
}

void Workspace::saveState() const
{
    for (FloatingPanel* p : m_panels)
        p->saveState();
}

void Workspace::resetPanels()
{
    for (FloatingPanel* p : m_panels)
        p->resetToDefault();
}

void Workspace::setTranslucentPanels(bool on)
{
    updatePanelsOverImage();
    for (FloatingPanel* p : m_panels)
        p->setTranslucent(on);
}

void Workspace::setTranslucentOverImageOnly(bool on)
{
    FloatingPanel::setTranslucentOverImageOnly(on);
    updatePanelsOverImage();
}

void Workspace::setPanelChrome(FloatingPanel::Style style, int border, bool rounded)
{
    FloatingPanel::setChrome(style, border, rounded);
    for (FloatingPanel* p : std::as_const(m_panels)) {
        p->applyChrome();
        p->reposition();
    }
}

void Workspace::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    m_canvas->setGeometry(rect());
    const int areaHeight = panelArea().height();
    for (FloatingPanel* p : m_panels) {
        // Más alta que el área (la ventana de Kaint se hizo más baja): se recoloca en más columnas.
        if (!p->isMaximized() && !p->isDocked() && !p->isDetached() && p->height() > areaHeight)
            p->fitToContent();
        p->reposition();
    }
}

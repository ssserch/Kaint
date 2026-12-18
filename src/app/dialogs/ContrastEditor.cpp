#include "app/dialogs/ContrastEditor.h"

#include <QApplication>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <functional>

namespace {

using Theme::Contrast;

// Los veinte de la cuadrícula de Windows 10 («Elegir color de fondo»...), por filas.
constexpr std::array<QRgb, 20> kSwatches{0x00ff00, 0x8080ff, 0xc0c0c0, 0x000000, 0xffffff, //
                                         0xffff00, 0x78ffff, 0x000080, 0x600000, 0xff0000, //
                                         0x962ab0, 0xff0066, 0xff6666, 0x00ffff, 0xe0f0ff, //
                                         0xc050a0, 0xff68c0, 0xff7800, 0x8a206a, 0x785008};

// El nombre de cada color, en el orden de Theme::ContrastRole.
QString roleName(int role)
{
    static const char* const names[] = {
        QT_TRANSLATE_NOOP("ContrastEditor", "Texto"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Hipervínculos"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Texto deshabilitado"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Texto seleccionado"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Fondo del texto seleccionado"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Texto del botón"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Fondo del botón"),
        QT_TRANSLATE_NOOP("ContrastEditor", "Fondo"),
    };
    return QCoreApplication::translate("ContrastEditor", names[std::clamp(role, 0, int(Theme::ContrastRoleCount) - 1)]);
}

QColor withAlpha(QColor c, int alpha)
{
    c.setAlpha(alpha);
    return c;
}

// La cuadrícula de colores de Windows 10 como ventana emergente, con los colores que se están
// eligiendo: el de ahora con la marca en la esquina, y «Más colores…» debajo. Teclado: flechas,
// Intro y Esc.
class SwatchPopup : public QWidget {
public:
    static constexpr int kPad = 10, kCell = 40, kGap = 6, kMore = 20;

    SwatchPopup(const QString& title, const QColor& current, const Contrast& look, QWidget* parent)
        : QWidget(parent, Qt::Popup), m_title(title), m_current(current), m_look(look)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        const int line = fontMetrics().height();
        m_top = kPad + line + 8;
        const int grid = 5 * kCell + 4 * kGap;
        setFixedSize(std::max(grid, fontMetrics().horizontalAdvance(title)) + 2 * kPad,
                     m_top + 4 * kCell + 3 * kGap + 10 + line + 10 + kPad);
        for (int i = 0; i < int(kSwatches.size()); ++i)
            if (QColor(kSwatches[size_t(i)]).rgb() == current.rgb())
                m_hot = i;
    }

    std::function<void(const QColor&)> picked;
    std::function<void()> more;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QColor background = m_look[Theme::ContrastBackground], text = m_look[Theme::ContrastText];
        const QColor selection = m_look[Theme::ContrastSelection];
        p.fillRect(rect(), background);
        p.setPen(text);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        p.drawText(QRect(kPad, kPad, width() - 2 * kPad, fontMetrics().height()), Qt::AlignLeft | Qt::AlignVCenter, m_title);
        p.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < int(kSwatches.size()); ++i) {
            const QRect r = cell(i);
            const QColor color(kSwatches[size_t(i)]);
            p.fillRect(r, color);
            // El borde: gris tenue; bajo el puntero (o con el teclado), del color de selección y grueso.
            p.setBrush(Qt::NoBrush);
            if (i == m_hot) {
                p.setPen(QPen(selection, 3));
                p.drawRect(QRectF(r).adjusted(1.5, 1.5, -1.5, -1.5));
            } else {
                p.setPen(QPen(withAlpha(text, 110), 1));
                p.drawRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5));
            }
            // El de ahora: el triángulo de la esquina con la marca, como en Windows.
            if (color.rgb() == m_current.rgb()) {
                QPainterPath corner;
                corner.moveTo(r.right() + 1 - 22, r.top());
                corner.lineTo(r.right() + 1, r.top());
                corner.lineTo(r.right() + 1, r.top() + 22);
                corner.closeSubpath();
                p.fillPath(corner, selection);
                p.setPen(QPen(m_look[Theme::ContrastSelectedText], 2));
                p.drawPolyline(QPolygonF{QPointF(r.right() - 13.5, r.top() + 7.5), QPointF(r.right() - 9.5, r.top() + 11),
                                         QPointF(r.right() - 3.5, r.top() + 4.5)});
            }
        }
        // «Más colores…», como un botón con los colores de los botones.
        const QRect m = moreRect();
        p.setRenderHint(QPainter::Antialiasing, false);
        p.fillRect(m, m_look[Theme::ContrastButton]);
        p.setPen(QPen(m_hot == kMore ? selection : m_look[Theme::ContrastButtonText], m_hot == kMore ? 2 : 1));
        p.drawRect(m.adjusted(0, 0, -1, -1));
        p.setPen(m_look[Theme::ContrastButtonText]);
        p.drawText(m, Qt::AlignCenter, QCoreApplication::translate("ContrastEditor", "Más colores…"));
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        const int hot = at(e->position().toPoint());
        if (hot >= 0 && hot != m_hot) {
            m_hot = hot;
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton)
            activate(at(e->position().toPoint()));
    }

    void keyPressEvent(QKeyEvent* e) override
    {
        int hot = m_hot < 0 ? 0 : m_hot;
        switch (e->key()) {
        case Qt::Key_Escape:
            close();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            activate(m_hot);
            return;
        case Qt::Key_Left:
            hot = hot == kMore ? 19 : std::max(0, hot - 1);
            break;
        case Qt::Key_Right:
            hot = hot == kMore ? kMore : std::min(19, hot + 1);
            break;
        case Qt::Key_Up:
            hot = hot == kMore ? 17 : std::max(0, hot - 5);
            break;
        case Qt::Key_Down:
            hot = hot == kMore ? kMore : hot + 5 > 19 ? kMore : hot + 5;
            break;
        default:
            QWidget::keyPressEvent(e);
            return;
        }
        m_hot = hot;
        update();
    }

private:
    QRect cell(int i) const
    {
        return {kPad + (i % 5) * (kCell + kGap), m_top + (i / 5) * (kCell + kGap), kCell, kCell};
    }

    QRect moreRect() const
    {
        const int top = m_top + 4 * kCell + 3 * kGap + 10;
        const int w = fontMetrics().horizontalAdvance(QCoreApplication::translate("ContrastEditor", "Más colores…")) + 28;
        return {kPad, top, w, fontMetrics().height() + 10};
    }

    int at(const QPoint& pos) const
    {
        for (int i = 0; i < int(kSwatches.size()); ++i)
            if (cell(i).contains(pos))
                return i;
        return moreRect().contains(pos) ? kMore : -1;
    }

    void activate(int index)
    {
        if (index < 0)
            return;
        // Se cierra antes de avisar: «Más colores…» abre otro diálogo.
        if (index == kMore) {
            const auto call = more;
            close();
            if (call)
                call();
            return;
        }
        const auto call = picked;
        close();
        if (call)
            call(QColor(kSwatches[size_t(index)]));
    }

    QString m_title;
    QColor m_current;
    Contrast m_look;
    int m_top = 0;
    int m_hot = -1;
};

} // namespace

// Los rectángulos de color y su muestra, pintados con los colores elegidos (como la página de
// Windows 10 con el alto contraste puesto). Teclado: flechas para pasar de uno a otro e Intro o
// espacio para elegir su color.
class ContrastPanel : public QWidget {
public:
    ContrastPanel(const Contrast& colors, QWidget* parent) : QWidget(parent), m_colors(colors)
    {
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(sizeHint());
    }

    Contrast colors() const { return m_colors; }
    void setColors(const Contrast& colors)
    {
        m_colors = colors;
        update();
    }

    QSize sizeHint() const override { return {kWidth, rowTop(kRows) + kMargin - kRowGap}; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QColor background = m_colors[Theme::ContrastBackground], text = m_colors[Theme::ContrastText];
        const QColor selection = m_colors[Theme::ContrastSelection];
        p.fillRect(rect(), background);
        p.setPen(text);
        p.drawText(headerRect(), Qt::TextWordWrap, header());
        for (const Item& item : items()) {
            p.fillRect(item.rect, m_colors[size_t(item.role)]);
            // El borde del color de selección, como en Windows; bajo el puntero, más grueso.
            const bool hot = item.role == m_hot;
            p.setPen(QPen(selection, hot ? 4 : 2));
            p.setBrush(Qt::NoBrush);
            const qreal inset = hot ? 2 : 1;
            p.drawRect(QRectF(item.rect).adjusted(inset, inset, -inset, -inset));
            if (hasFocus() && item.role == m_focus) {
                QPen dash(text, 1, Qt::DotLine);
                p.setPen(dash);
                p.drawRect(item.rect.adjusted(-4, -4, 3, 3));
            }
        }
        // Al lado de cada fila, cómo se ve.
        for (int row = 0; row < kRows; ++row) {
            const QRect label = labelRect(row);
            QString name;
            QColor color = text;
            switch (row) {
            case 0:
                name = roleName(Theme::ContrastText);
                break;
            case 1:
                name = roleName(Theme::ContrastLink);
                color = m_colors[Theme::ContrastLink];
                break;
            case 2:
                name = roleName(Theme::ContrastDisabled);
                color = m_colors[Theme::ContrastDisabled];
                break;
            case 3: {
                name = roleName(Theme::ContrastSelectedText);
                const QRect box = textBox(label, name);
                p.fillRect(box, selection);
                color = m_colors[Theme::ContrastSelectedText];
                break;
            }
            case 4: {
                name = roleName(Theme::ContrastButtonText);
                const QRect box = textBox(label, name);
                p.fillRect(box, m_colors[Theme::ContrastButton]);
                p.setPen(m_colors[Theme::ContrastButtonText]);
                p.drawRect(box.adjusted(0, 0, -1, -1));
                color = m_colors[Theme::ContrastButtonText];
                break;
            }
            default:
                name = roleName(Theme::ContrastBackground);
                break;
            }
            p.setPen(color);
            p.drawText(row == 3 || row == 4 ? textBox(label, name) : label, (row == 3 || row == 4 ? Qt::AlignCenter : Qt::AlignLeft | Qt::AlignVCenter),
                       name);
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        const int hot = roleAt(e->position().toPoint());
        if (hot != m_hot) {
            m_hot = hot;
            setCursor(hot >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
    }

    void leaveEvent(QEvent*) override
    {
        m_hot = -1;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        const int role = roleAt(e->position().toPoint());
        if (role >= 0) {
            m_focus = role;
            pick(role);
        }
    }

    void keyPressEvent(QKeyEvent* e) override
    {
        // El orden de los rectángulos, de izquierda a derecha y de arriba abajo, es el de los roles.
        switch (e->key()) {
        case Qt::Key_Left:
        case Qt::Key_Up:
            m_focus = std::max(0, m_focus - 1);
            update();
            return;
        case Qt::Key_Right:
        case Qt::Key_Down:
            m_focus = std::min(int(Theme::ContrastRoleCount) - 1, m_focus + 1);
            update();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            pick(m_focus);
            return;
        default:
            QWidget::keyPressEvent(e);
        }
    }

    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::ToolTip) {
            auto* help = static_cast<QHelpEvent*>(e);
            const int role = roleAt(help->pos());
            if (role >= 0)
                QToolTip::showText(help->globalPos(),
                                   QStringLiteral("%1: %2").arg(roleName(role), m_colors[size_t(role)].name().toUpper()), this);
            else
                QToolTip::hideText();
            return true;
        }
        return QWidget::event(e);
    }

private:
    static constexpr int kWidth = 460, kMargin = 16, kRows = 6, kRowHeight = 44, kRowGap = 12, kRectWidth = 124,
                         kPairWidth = 56;

    struct Item {
        int role;
        QRect rect;
    };

    static QString header()
    {
        return QCoreApplication::translate("ContrastEditor",
                                           "Selecciona un rectángulo de color para personalizar los colores de contraste alto.");
    }

    QRect headerRect() const
    {
        const QRect area(kMargin, kMargin, kWidth - 2 * kMargin, 1000);
        return fontMetrics().boundingRect(area, Qt::TextWordWrap, header());
    }

    int rowTop(int row) const { return kMargin + headerRect().height() + 16 + row * (kRowHeight + kRowGap); }

    QRect labelRect(int row) const
    {
        const int x = kMargin + kRectWidth + 14;
        return {x, rowTop(row), kWidth - x - kMargin, kRowHeight};
    }

    // El recuadro de las muestras con fondo (texto seleccionado y del botón).
    QRect textBox(const QRect& label, const QString& text) const
    {
        const int w = fontMetrics().horizontalAdvance(text) + 14, h = fontMetrics().height() + 8;
        return {label.left(), label.center().y() - h / 2, w, h};
    }

    QList<Item> items() const
    {
        QList<Item> list;
        auto single = [&](int row, int role) { list.append({role, QRect(kMargin, rowTop(row), kRectWidth, kRowHeight)}); };
        auto pair = [&](int row, int first, int second) {
            list.append({first, QRect(kMargin, rowTop(row), kPairWidth, kRowHeight)});
            list.append({second, QRect(kMargin + kRectWidth - kPairWidth, rowTop(row), kPairWidth, kRowHeight)});
        };
        single(0, Theme::ContrastText);
        single(1, Theme::ContrastLink);
        single(2, Theme::ContrastDisabled);
        pair(3, Theme::ContrastSelectedText, Theme::ContrastSelection);
        pair(4, Theme::ContrastButtonText, Theme::ContrastButton);
        single(5, Theme::ContrastBackground);
        return list;
    }

    int roleAt(const QPoint& pos) const
    {
        for (const Item& item : items())
            if (item.rect.contains(pos))
                return item.role;
        return -1;
    }

    void pick(int role)
    {
        QRect anchor;
        for (const Item& item : items())
            if (item.role == role)
                anchor = item.rect;
        const QString title = QCoreApplication::translate("ContrastEditor", "Elegir color: %1").arg(roleName(role));
        auto* popup = new SwatchPopup(title, m_colors[size_t(role)], m_colors, this);
        QPointer<ContrastPanel> self(this);
        popup->picked = [self, role](const QColor& color) {
            if (self)
                self->setRole(role, color);
        };
        popup->more = [self, role, title] {
            if (!self)
                return;
            const QColor color = QColorDialog::getColor(self->m_colors[size_t(role)], self->window(), title);
            if (self && color.isValid())
                self->setRole(role, color);
        };
        // Debajo del rectángulo (o encima si no cabe), dentro de la pantalla.
        QPoint pos = mapToGlobal(anchor.bottomLeft() + QPoint(0, 4));
        if (const QScreen* screen = this->screen()) {
            const QRect area = screen->availableGeometry();
            if (pos.y() + popup->height() > area.bottom())
                pos.setY(mapToGlobal(anchor.topLeft()).y() - popup->height() - 4);
            pos.setX(std::clamp(pos.x(), area.left(), std::max(area.left(), area.right() - popup->width())));
            pos.setY(std::max(pos.y(), area.top()));
        }
        popup->move(pos);
        popup->show();
        popup->setFocus();
    }

    void setRole(int role, const QColor& color)
    {
        m_colors[size_t(role)] = QColor(color.rgb());
        update();
    }

    Contrast m_colors;
    int m_hot = -1;
    int m_focus = 0;
};

ContrastEditor::ContrastEditor(const Theme::Contrast& colors, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Alto contraste personalizado"));
    auto* layout = new QVBoxLayout(this);
    m_panel = new ContrastPanel(colors, this);
    layout->addWidget(m_panel);
    auto* buttons = new QDialogButtonBox(this);
    QPushButton* reset = buttons->addButton(tr("Restablecer"), QDialogButtonBox::ResetRole);
    reset->setToolTip(tr("Volver a los colores de fábrica: Negro en alto contraste de Windows 10."));
    QPushButton* apply = buttons->addButton(tr("Aplicar"), QDialogButtonBox::AcceptRole);
    buttons->addButton(tr("Cancelar"), QDialogButtonBox::RejectRole);
    apply->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(reset, &QPushButton::clicked, this, [this] { m_panel->setColors(Theme::contrastColors(Theme::kContrastCustom)); });
    layout->addWidget(buttons);
    m_panel->setFocus();
}

Theme::Contrast ContrastEditor::colors() const
{
    return m_panel->colors();
}

QIcon ContrastEditor::icon(const Theme::Contrast& colors)
{
    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    QPixmap pixmap(QSize(36, 18) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(colors[Theme::ContrastText], 1));
    p.setBrush(colors[Theme::ContrastBackground]);
    p.drawRect(QRectF(0.5, 0.5, 35, 17));
    p.setPen(Qt::NoPen);
    const QColor dots[] = {colors[Theme::ContrastText], colors[Theme::ContrastSelection], colors[Theme::ContrastButtonText]};
    for (int i = 0; i < 3; ++i) {
        p.setBrush(dots[i]);
        p.drawEllipse(QPointF(9.5 + i * 8.5, 9), 3.2, 3.2);
    }
    return QIcon(pixmap);
}

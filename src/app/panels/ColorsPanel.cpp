#include "app/panels/ColorsPanel.h"

#include "app/AppState.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "core/Palette.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace {

// Título de sección con la línea a la derecha ("RGB ————").
QWidget* sectionHeader(const QString& text, QWidget* parent)
{
    auto* w = new QWidget(parent);
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 2, 0, 0);
    l->addWidget(new QLabel(text, w));
    auto* rule = new QFrame(w);
    rule->setFrameShape(QFrame::HLine);
    rule->setFrameShadow(QFrame::Sunken);
    l->addWidget(rule, 1);
    return w;
}

// Un icono de 16 px de Paint.NET (dibujado píxel a píxel en esa cuadrícula) para 1x, 1,5x y 2x.
QIcon pixelIcon(int width, const std::function<void(QPainter&)>& draw)
{
    QIcon icon;
    for (const int scale : {2, 3, 4}) {
        QPixmap pm(width * scale / 2, 16 * scale / 2);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.scale(scale / 2.0, scale / 2.0);
        draw(p);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

// El marco de 1 px de los iconos de Paint.NET, con las esquinas suavizadas (más tenues).
void pixelFrame(QPainter& p, const QRect& r, const QColor& color, int cornerAlpha, int besideAlpha)
{
    p.fillRect(r.left() + 1, r.top(), r.width() - 2, 1, color);
    p.fillRect(r.left() + 1, r.bottom(), r.width() - 2, 1, color);
    p.fillRect(r.left(), r.top() + 1, 1, r.height() - 2, color);
    p.fillRect(r.right(), r.top() + 1, 1, r.height() - 2, color);
    const auto dot = [&p](int x, int y, QColor c, int alpha) {
        c.setAlpha(alpha);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(x, y, 1, 1, c);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    };
    for (const QPoint& corner : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()}) {
        const int dx = corner.x() == r.left() ? 1 : -1, dy = corner.y() == r.top() ? 1 : -1;
        dot(corner.x(), corner.y(), color, cornerAlpha);
        if (besideAlpha < 255) {
            dot(corner.x() + dx, corner.y(), color, besideAlpha);
            dot(corner.x(), corner.y() + dy, color, besideAlpha);
        }
    }
}

} // namespace

// El centro de la ventana Colores con el aspecto de Paint.NET, con sus medidas al 100 % (muestras
// de la paleta de 12 px) y en proporción si la ventana es más grande: las muestras arriba a la
// izquierda; «Más >>» arriba a la derecha, a ras de la paleta; la rueda, de 142 px, debajo y a ras
// de la paleta también, con su borde de abajo a la altura del de los dos botones de la paleta (abajo
// a la izquierda, a 22 px uno del otro). La paleta empieza 10 px más abajo.
class PaintNetColorArea : public QWidget {
public:
    using QWidget::QWidget;
    QWidget* swatches = nullptr;
    QPushButton* more = nullptr;
    ColorWheel* wheel = nullptr;
    QToolButton* add = nullptr;
    QToolButton* menu = nullptr;

    QSize sizeHint() const override { return {16 * 12 + 4, 173}; }
    QSize minimumSizeHint() const override { return {16 * 6 + 4, 110}; }

    void place()
    {
        if (!swatches || swatches->parentWidget() != this)
            return;
        const int w = width(), h = height();
        const int cell = PaletteWidget::cellForWidth(w);
        const double u = cell / 12.0;
        const int gridRight = 2 + 16 * cell;
        swatches->setGeometry(1, 0, swatches->sizeHint().width(), swatches->sizeHint().height());
        const QSize ms = more->sizeHint().expandedTo(more->minimumSize());
        more->setGeometry(gridRight - ms.width(), 1, ms.width(), ms.height());
        // Iconos de 16 px con 2 de margen en cada botón; el de la paleta, con su flecha, de 29. Más
        // grandes, solo al doble o al triple de la mitad (si no, se verían borrosos).
        const int icon = u < 1.5 ? 16 : u < 2 ? 24 : 32;
        const int iconTop = h - 3 - icon;
        // (Los botones, del tamaño que les da el estilo, con el icono en su sitio.)
        const auto put = [iconTop](QToolButton* b, int x, QSize iconSize) {
            b->setIconSize(iconSize);
            const QSize size = b->sizeHint();
            b->setGeometry(std::max(0, x - (size.width() - iconSize.width()) / 2),
                           iconTop - (size.height() - iconSize.height()) / 2, size.width(), size.height());
        };
        put(add, 2, QSize(icon, icon));
        put(menu, 2 + int(std::lround(22 * u)), QSize(29 * icon / 16, icon));
        int side = int(std::lround(142 * u)) + 2 * ColorWheel::kInset;
        side = std::min({side, h - (more->geometry().bottom() + 1 + 4), std::min(w, gridRight + ColorWheel::kInset)});
        side = std::max(side, 16);
        wheel->setGeometry(std::min(w, gridRight + ColorWheel::kInset) - side, h - side, side, side);
    }

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        place();
    }
};

ColorsPanel::ColorsPanel(QWidget* parent)
    : QWidget(parent)
{
    AppState* app = AppState::instance();

    m_target = new QComboBox(this);
    m_target->addItems({tr("Principal"), tr("Secundario")});
    m_target->setToolTip(tr("Ranura de color que se edita (C)"));
    m_more = new QPushButton(tr("Más »"), this);
    m_more->setObjectName(QStringLiteral("ColorsMoreButton"));
    m_more->setCheckable(true);
    m_swatches = new ColorSwatches(this);
    m_wheel = new ColorWheel(this);
    m_wheel->setToolTip(tr("Clic izquierdo: ranura activa · derecho: inactiva\n"
                           "Ctrl: solo tono · Alt: solo saturación · Mayús: radios de 15°"));
    m_value = new ColorSlider(ColorSlider::Value, Qt::Vertical, this);
    m_value->setToolTip(tr("Brillo"));
    m_palette = new PaletteWidget(this);
    m_palette->setColors(app->palette());

    m_addColor = new QToolButton(this);
    m_addColor->setCheckable(true);
    m_addColor->setAutoRaise(true);
    m_addColor->setToolTip(tr("Añadir el color activo a la paleta: haz clic después en la muestra que quieras sustituir"));
    m_paletteMenu = new QToolButton(this);
    m_paletteMenu->setAutoRaise(true);
    m_paletteMenu->setPopupMode(QToolButton::InstantPopup);
    m_paletteMenu->setIcon(Icons::theme({"palette"}));
    m_paletteMenu->setToolTip(tr("Paletas"));
    m_paletteList = new QMenu(m_paletteMenu);
    m_paletteMenu->setMenu(m_paletteList);
    connect(m_paletteList, &QMenu::aboutToShow, this, &ColorsPanel::buildPaletteMenu);
    // Con el aspecto de Paint.NET, el botón no lleva el menú (Qt le quitaría sitio al icono para su
    // flecha, y la de Paint.NET ya va en el icono): se abre al hacer clic.
    connect(m_paletteMenu, &QToolButton::clicked, this, [this] {
        if (!m_paletteMenu->menu())
            m_paletteList->popup(m_paletteMenu->mapToGlobal(QPoint(0, m_paletteMenu->height())));
    });

    m_topRow = new QHBoxLayout;
    m_topRow->addWidget(m_target, 1);
    m_topRow->addStretch();
    m_topRow->addWidget(m_more, 0, Qt::AlignTop);

    auto* middle = new QHBoxLayout;
    m_middle = middle;
    m_swatchColumn = new QVBoxLayout;
    m_swatchColumn->addWidget(m_swatches);
    m_swatchColumn->addStretch();
    middle->addLayout(m_swatchColumn);
    // La rueda (y encima, con el aspecto de Paint.NET, el botón «Más >>»).
    m_wheelColumn = new QVBoxLayout;
    m_wheelColumn->addWidget(m_wheel, 1);
    middle->addLayout(m_wheelColumn, 1);
    middle->addWidget(m_value);

    // Columna derecha de la vista ampliada, con las secciones de Paint.NET.
    m_extended = new QWidget(this);
    auto* grid = new QGridLayout(m_extended);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setVerticalSpacing(2);
    grid->setColumnStretch(1, 1);
    m_hex = new QLineEdit(m_extended);
    m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9A-Fa-f]{0,8}")), m_hex));
    m_hex->setToolTip(tr("RRGGBB o RRGGBBAA"));
    m_hex->setAlignment(Qt::AlignRight);
    struct Row {
        ColorSlider::Channel channel;
        QString label;
        QString section;
    };
    const QList<Row> rows{
        {ColorSlider::Red, tr("R:"), QStringLiteral("RGB")},
        {ColorSlider::Green, tr("V:"), {}},
        {ColorSlider::Blue, tr("A:"), {}},
        {ColorSlider::Hue, tr("M:"), tr("MSV (HSV)")},
        {ColorSlider::Saturation, tr("S:"), {}},
        // "V:" también es el verde de RGB: en inglés este es el valor (V) y aquel, el verde (G).
        {ColorSlider::Value, tr("V:", "valor (MSV)"), {}},
        {ColorSlider::Alpha, QString(), tr("Opacidad (canal alfa)")},
    };
    int row = 0;
    for (const auto& [channel, label, section] : rows) {
        if (!section.isEmpty())
            grid->addWidget(sectionHeader(section, m_extended), row++, 0, 1, 3);
        auto* slider = new ColorSlider(channel, Qt::Horizontal, m_extended);
        slider->setMinimumWidth(90);
        auto* spin = new QSpinBox(m_extended);
        spin->setRange(0, slider->maximum());
        spin->setAlignment(Qt::AlignRight);
        if (!label.isEmpty())
            grid->addWidget(new QLabel(label, m_extended), row, 0);
        grid->addWidget(slider, row, 1);
        grid->addWidget(spin, row, 2);
        m_channels.append({slider, spin});
        ++row;
        if (channel == ColorSlider::Blue) {
            grid->addWidget(new QLabel(tr("Hex:"), m_extended), row, 0);
            grid->addWidget(m_hex, row++, 1, 1, 2, Qt::AlignRight);
            m_hex->setFixedWidth(spin->sizeHint().width() + 16);
        }

        auto apply = [this, channel](int v) {
            QColor c = current();
            switch (channel) {
            case ColorSlider::Red: c.setRed(v); break;
            case ColorSlider::Green: c.setGreen(v); break;
            case ColorSlider::Blue: c.setBlue(v); break;
            case ColorSlider::Alpha: c.setAlpha(v); break;
            case ColorSlider::Hue: c = QColor::fromHsv(v, c.hsvSaturation(), c.value(), c.alpha()); break;
            case ColorSlider::Saturation: c = QColor::fromHsv(std::max(0, c.hsvHue()), v * 255 / 100, c.value(), c.alpha()); break;
            case ColorSlider::Value: c = QColor::fromHsv(std::max(0, c.hsvHue()), c.hsvSaturation(), v * 255 / 100, c.alpha()); break;
            }
            setCurrent(c);
        };
        connect(slider, &ColorSlider::valueChanged, this, apply);
        connect(spin, &QSpinBox::valueChanged, this, apply);
    }
    grid->setRowStretch(row, 1);
    m_extended->hide();

    auto* paletteRow = new QHBoxLayout;
    m_paletteRow = paletteRow;
    paletteRow->setSpacing(0);
    paletteRow->addWidget(m_addColor);
    paletteRow->addWidget(m_paletteMenu);
    paletteRow->addStretch();

    auto* left = new QVBoxLayout;
    m_leftLayout = left;
    left->setSpacing(4);
    left->addLayout(m_topRow);
    left->addLayout(middle, 1);
    m_area = new PaintNetColorArea(this);
    m_area->swatches = m_swatches;
    m_area->more = m_more;
    m_area->wheel = m_wheel;
    m_area->add = m_addColor;
    m_area->menu = m_paletteMenu;
    m_area->hide();
    left->addWidget(m_area);
    left->addLayout(paletteRow);
    left->addWidget(m_palette);

    // Ampliado, como en Paint.NET, crece a lo ancho: los deslizadores van a la derecha.
    auto* layout = new QHBoxLayout(this);
    m_mainLayout = layout;
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(10);
    layout->addLayout(left);
    layout->addWidget(m_extended, 1);

    connect(m_target, &QComboBox::currentIndexChanged, this,
            [](int i) { AppState::instance()->setSecondaryActive(i == 1); });
    connect(m_more, &QPushButton::toggled, this, &ColorsPanel::setExpanded);
    connect(m_swatches, &ColorSwatches::primaryClicked, this, [] { AppState::instance()->setSecondaryActive(false); });
    connect(m_swatches, &ColorSwatches::secondaryClicked, this, [] { AppState::instance()->setSecondaryActive(true); });
    connect(m_swatches, &ColorSwatches::primaryDoubleClicked, this, [this] { editWithDialog(false); });
    connect(m_swatches, &ColorSwatches::secondaryDoubleClicked, this, [this] { editWithDialog(true); });
    connect(m_swatches, &ColorSwatches::swapClicked, app, &AppState::swapColors);
    connect(m_swatches, &ColorSwatches::resetClicked, app, &AppState::resetColors);
    connect(m_wheel, &ColorWheel::colorPicked, this, [this](const QColor& c, Qt::MouseButton b) {
        if (b == Qt::RightButton)
            AppState::instance()->setInactiveColor(c);
        else
            setCurrent(c);
    });
    connect(m_value, &ColorSlider::valueChanged, this, [this](int v) {
        const QColor c = current();
        setCurrent(QColor::fromHsv(std::max(0, c.hsvHue()), c.hsvSaturation(), v * 255 / 100, c.alpha()));
    });
    connect(m_addColor, &QToolButton::toggled, m_palette, &PaletteWidget::setAddMode);
    connect(m_palette, &PaletteWidget::colorClicked, this, [this](int index, const QColor& c, Qt::MouseButton b) {
        AppState* app = AppState::instance();
        if (m_palette->addMode()) {
            app->setPaletteColor(index, app->activeColor());
            m_addColor->setChecked(false);
            return;
        }
        if (b == Qt::RightButton)
            app->setInactiveColor(c);
        else
            app->setActiveColor(c);
    });
    connect(m_hex, &QLineEdit::editingFinished, this, [this] {
        // Solo si se escribió algo: con el foco en el campo (p. ej. tras copiar el código), al
        // salir de él no debe volver a poner su texto, que podía ser de un color anterior.
        if (!m_hex->isModified())
            return refresh();
        m_hex->setModified(false);
        QString t = m_hex->text().remove(QLatin1Char('#'));
        if (t.size() != 6 && t.size() != 8)
            return refresh();
        const uint v = t.toUInt(nullptr, 16);
        const QColor c = t.size() == 6 ? QColor::fromRgb(v >> 16 & 255, v >> 8 & 255, v & 255, current().alpha())
                                       : QColor::fromRgb(v >> 24 & 255, v >> 16 & 255, v >> 8 & 255, v & 255);
        setCurrent(c);
    });
    connect(app, &AppState::colorsChanged, this, &ColorsPanel::refresh);
    connect(app, &AppState::paletteChanged, this, [this] {
        m_palette->setColors(AppState::instance()->palette());
        // Con otra paleta cambia cuántos colores propios hay que ver ampliado.
        if (isExpanded() && expandedColorCount() != m_palette->visibleCount())
            setExpanded(true);
    });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, &ColorsPanel::applyLook);
    applyLook();
    refresh();
}

void ColorsPanel::applyLook()
{
    // Paint.NET 5: sin el selector de ranura ni el brillo vertical (la ranura se elige en las
    // muestras), «Más >>» y la rueda con el tono en el sentido de las agujas del reloj.
    // Como en Paint.NET, «Más» no cambia lo que ya se ve (la rueda conserva su tamaño): solo añade
    // los deslizadores a la derecha y más colores a la paleta.
    const bool paintNet = Theme::paintNetLook();
    const bool expanded = isExpanded();
    m_target->setVisible(!paintNet);
    m_value->setVisible(!paintNet);
    // El botón mide lo mismo con «Más» y con «Menos» (si no, crecía o encogía al pulsarlo).
    const QString more = paintNet ? tr("Más >>") : tr("Más »"), less = paintNet ? tr("<< Menos") : tr("« Menos");
    int moreWidth = 0;
    for (const QString& text : {more, less}) {
        m_more->setText(text);
        moreWidth = std::max(moreWidth, m_more->sizeHint().width());
    }
    m_more->setText(expanded ? less : more);
    m_more->setMinimumWidth(moreWidth);
    m_wheel->setClockwise(paintNet);
    // Paint.NET: el círculo del color, fino y negro; las muestras de la paleta, de 12 px, y los
    // márgenes de su ventana (8 px a los lados y arriba, 12 debajo de la paleta).
    m_wheel->setThinMarker(paintNet);
    m_palette->setBaseCell(paintNet ? 12 : 13);
    m_mainLayout->setContentsMargins(paintNet ? QMargins(6, 7, 6, 10) : QMargins(4, 4, 4, 4));
    // (Y sin el modo de menú, al que el tema le deja sitio a la derecha para la flecha de Qt.)
    if (paintNet != (m_paletteMenu->menu() == nullptr)) {
        m_paletteMenu->setMenu(paintNet ? nullptr : m_paletteList);
        m_paletteMenu->setPopupMode(paintNet ? QToolButton::DelayedPopup : QToolButton::InstantPopup);
        m_paletteMenu->style()->unpolish(m_paletteMenu);
        m_paletteMenu->style()->polish(m_paletteMenu);
    }
    setPaintNetLayout(paintNet);
    updatePaletteMenuIcon();
    updateAddIcon();
    // («Más >>» y «<< Menos» no miden lo mismo.)
    if (m_paintNetLayout)
        m_area->place();
}

void ColorsPanel::setPaintNetLayout(bool on)
{
    if (on == m_paintNetLayout)
        return;
    m_paintNetLayout = on;
    const QList<QWidget*> moved{m_swatches, m_more, m_wheel, m_addColor, m_paletteMenu};
    if (on) {
        m_swatchColumn->removeWidget(m_swatches);
        m_topRow->removeWidget(m_more);
        m_wheelColumn->removeWidget(m_wheel);
        m_paletteRow->removeWidget(m_addColor);
        m_paletteRow->removeWidget(m_paletteMenu);
        for (QWidget* w : moved) {
            w->setParent(m_area);
            w->show();
        }
        m_area->show();
        m_area->place();
    } else {
        // Como estaban: los botones con el tamaño que les dé el estilo.
        for (QToolButton* b : {m_addColor, m_paletteMenu}) {
            b->setMinimumSize(0, 0);
            b->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            b->setIconSize(QSize(-1, -1));
        }
        m_swatchColumn->insertWidget(0, m_swatches);
        m_wheelColumn->insertWidget(0, m_wheel, 1);
        m_topRow->addWidget(m_more, 0, Qt::AlignTop);
        m_paletteRow->insertWidget(0, m_addColor);
        m_paletteRow->insertWidget(1, m_paletteMenu);
        m_area->hide();
    }
    m_leftLayout->setStretchFactor(m_middle, on ? 0 : 1);
    m_leftLayout->setStretchFactor(m_area, on ? 1 : 0);
}

void ColorsPanel::updatePaletteMenuIcon()
{
    if (!Theme::paintNetLook()) {
        m_paletteMenu->setIcon(Icons::theme({"palette"}));
        return;
    }
    // El de Paint.NET: un marco blanco con 3 × 3 colores y, a la derecha, su flecha.
    QColor arrow = Theme::active().text;
    arrow.setAlpha(255);
    m_paletteMenu->setIcon(pixelIcon(29, [arrow](QPainter& p) {
        pixelFrame(p, QRect(0, 0, 16, 16), QColor(0x6d, 0x6e, 0x71), 163, 255);
        p.fillRect(1, 1, 14, 14, Qt::white);
        static constexpr QRgb colors[9]{0xdd4b39, 0x7e3794, 0x43459d, 0xef851c, 0xffffff, 0x427fed, 0xffbb1b, 0x65b045, 0x1a8763};
        for (int i = 0; i < 9; ++i)
            p.fillRect(2 + i % 3 * 4, 2 + i / 3 * 4, 4, 4, QColor(colors[i]));
        QColor soft = arrow;
        soft.setAlpha(158);
        p.fillRect(23, 7, 6, 1, soft);
        p.fillRect(24, 7, 4, 1, arrow);
        p.fillRect(24, 8, 4, 1, soft);
        p.fillRect(25, 8, 2, 1, arrow);
        p.fillRect(25, 9, 2, 1, soft);
    }));
}

double ColorsPanel::scale() const
{
    const QSize base = sizeHint();
    return base.width() > 0 ? std::max(minimumScale(), double(width()) / base.width()) : 1.0;
}

double ColorsPanel::minimumScale() const
{
    const QSize base = sizeHint(), least = minimumSizeHint();
    if (base.isEmpty())
        return 1.0;
    return std::max({0.5, double(least.width()) / base.width(), double(least.height()) / base.height()});
}

QSize ColorsPanel::sizeForScale(double scale) const
{
    const QSize base = sizeHint();
    scale = std::clamp(scale, minimumScale(), 4.0);
    return QSize(int(std::lround(base.width() * scale)), int(std::lround(base.height() * scale)));
}

QSize ColorsPanel::fitSize(QSize proposed, Qt::Orientations changed) const
{
    const QSize base = sizeHint();
    if (base.isEmpty())
        return proposed;
    const double sx = double(proposed.width()) / base.width();
    const double sy = double(proposed.height()) / base.height();
    if (changed == Qt::Vertical)
        return sizeForScale(sy);
    if (changed == Qt::Horizontal)
        return sizeForScale(sx);
    return sizeForScale(std::max(sx, sy));
}

QSize ColorsPanel::sizeForLayout(const QVariant& state) const
{
    bool ok = false;
    const double s = state.toDouble(&ok);
    return ok && s > 0 ? sizeForScale(s) : QSize();
}

void ColorsPanel::setExpanded(bool on)
{
    // Ampliado: la columna de la izquierda (muestras, rueda y paleta) se queda como estaba y a la
    // derecha aparecen los deslizadores. La escala se mantiene: las dos columnas crecen en
    // proporción a su tamaño recomendado (si no, todo el ancho de más iba a los deslizadores).
    const double keep = scale();
    m_extended->setVisible(on);
    applyLook();
    m_palette->setVisibleCount(on ? expandedColorCount() : 32);
    m_mainLayout->setStretch(0, on ? std::max(1, m_leftLayout->sizeHint().width()) : 0);
    m_mainLayout->setStretch(1, on ? std::max(1, m_extended->sizeHint().width()) : 1);
    emit layoutChanged(keep);
}

int ColorsPanel::expandedColorCount() const
{
    // Filas enteras hasta el último color propio: las paletas de menos de 96 colores (la pequeña,
    // las de archivo) se rellenan con blanco y ese relleno no se muestra; los semitransparentes (las
    // filas de abajo de la de fábrica), según la configuración.
    const QList<QColor> colors = AppState::instance()->palette();
    int last = -1;
    for (int i = 0; i < int(colors.size()); ++i) {
        const QColor& c = colors.at(i);
        if (c.rgba() != qRgb(255, 255, 255) && (m_showTranslucent || c.alpha() == 255))
            last = i;
    }
    constexpr int kRow = 16;
    return std::clamp((last + kRow) / kRow * kRow, 32, Palette::kColorCount);
}

void ColorsPanel::setShowTranslucent(bool on)
{
    if (on == m_showTranslucent)
        return;
    m_showTranslucent = on;
    if (isExpanded())
        setExpanded(true);
}

bool ColorsPanel::isExpanded() const
{
    return m_more->isChecked();
}

QColor ColorsPanel::current() const
{
    return AppState::instance()->activeColor();
}

void ColorsPanel::setCurrent(const QColor& c)
{
    AppState::instance()->setActiveColor(c);
}

void ColorsPanel::editWithDialog(bool secondary)
{
    AppState::instance()->setSecondaryActive(secondary);
    const QColor c = QColorDialog::getColor(current(), this, secondary ? tr("Color secundario") : tr("Color principal"),
                                            QColorDialog::ShowAlphaChannel);
    if (c.isValid())
        setCurrent(c);
}

void ColorsPanel::updateAddIcon()
{
    if (Theme::paintNetLook()) {
        // El de Paint.NET: el color activo en un cuadrado gris con un «+» blanco de centro verde
        // azulado abajo a la derecha.
        const QColor color(current().rgb());
        m_addColor->setIcon(pixelIcon(16, [color](QPainter& p) {
            p.fillRect(1, 1, 14, 14, color);
            pixelFrame(p, QRect(0, 0, 16, 16), QColor(0x50, 0x50, 0x50), 57, 191);
            const QColor white(Qt::white), edge(255, 255, 255, 200), teal(0x68, 0xa4, 0x90);
            // La cruz, de 9 × 9 con centro en (11, 11): brazos blancos de 3 px (con las puntas
            // suavizadas) y una línea verde azulada de 7 px en medio de cada uno.
            p.fillRect(10, 8, 3, 7, white);
            p.fillRect(11, 7, 1, 9, white);
            p.fillRect(8, 10, 7, 3, white);
            p.fillRect(7, 11, 9, 1, white);
            for (const QPoint& d : {QPoint(10, 7), QPoint(12, 7), QPoint(10, 15), QPoint(12, 15), QPoint(7, 10), QPoint(7, 12),
                                    QPoint(15, 10), QPoint(15, 12)})
                p.fillRect(d.x(), d.y(), 1, 1, edge);
            p.fillRect(11, 8, 1, 7, teal);
            p.fillRect(8, 11, 7, 1, teal);
        }));
        return;
    }
    // Como en Paint.NET: el color activo con un "+".
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(60, 60, 64), 2));
        p.setBrush(QColor(current().rgb()));
        p.drawRect(QRectF(2, 2, 24, 24));
        QPainterPath plus;
        plus.addRect(QRectF(20, 13, 5, 18));
        plus.addRect(QRectF(13.5, 19.5, 18, 5));
        p.setPen(QPen(QColor(50, 110, 100), 1.6));
        p.setBrush(Qt::white);
        p.drawPath(plus.simplified());
    }
    m_addColor->setIcon(QIcon(pm));
}

void ColorsPanel::buildPaletteMenu()
{
    // Como el menú de paletas de Paint.NET: las del usuario, guardar y abrir, la predeterminada y
    // las de muestra; la paleta que se está usando lleva la marca.
    QMenu* menu = m_paletteList;
    menu->clear();
    const QList<QColor> current = AppState::instance()->palette();
    auto item = [menu, &current](const QIcon& icon, const QString& text, const QList<QColor>& colors) {
        const bool checked = !colors.isEmpty() && colors == current;
        return menu->addAction(checked ? Icons::named(QStringLiteral("dialog-ok-apply")) : icon, text);
    };
    const QIcon swatch = Icons::theme({"palette", "color-management"});
    for (const QString& name : Palette::available()) {
        const QString path = QDir(Palette::userFolder()).filePath(name + QStringLiteral(".txt"));
        const QList<QColor> colors = Palette::load(path);
        connect(item(swatch, name, colors), &QAction::triggered, this, [this, name, path] {
            QString error;
            const QList<QColor> loaded = Palette::load(path, &error);
            if (loaded.isEmpty())
                QMessageBox::warning(this, tr("Paletas"), tr("No se pudo abrir la paleta «%1»:\n%2").arg(name, error));
            else
                AppState::instance()->setPalette(loaded);
        });
    }
    if (!menu->isEmpty())
        menu->addSeparator();
    menu->addAction(Icons::theme({"document-save-as"}), tr("Guardar la paleta actual como…"), this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Guardar la paleta"), tr("Nombre de la paleta:"),
                                                   QLineEdit::Normal, QString(), &ok)
                                 .trimmed();
        if (!ok || name.isEmpty())
            return;
        QString error;
        QDir().mkpath(Palette::userFolder());
        if (!Palette::save(AppState::instance()->palette(), QDir(Palette::userFolder()).filePath(name + QStringLiteral(".txt")),
                           &error))
            QMessageBox::warning(this, tr("Paletas"), tr("No se pudo guardar la paleta:\n%1").arg(error));
    });
    menu->addAction(Icons::theme({"document-open"}), tr("Abrir la carpeta de paletas"), this, [] {
        QDir().mkpath(Palette::userFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(Palette::userFolder()));
    });
    menu->addAction(Icons::theme({"document-import", "document-open-folder"}), tr("Abrir paleta desde archivo…"), this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Abrir paleta"), Palette::userFolder(), Palette::openFilter());
        if (path.isEmpty())
            return;
        QString error;
        const QList<QColor> colors = Palette::load(path, &error);
        if (colors.isEmpty())
            QMessageBox::warning(this, tr("Paletas"), tr("No se pudo abrir la paleta:\n%1").arg(error));
        else
            AppState::instance()->setPalette(colors);
    });
    menu->addAction(Icons::theme({"document-export", "document-save-as"}), tr("Exportar la paleta…"), this, [this] {
        QString selected;
        QString path = QFileDialog::getSaveFileName(this, tr("Exportar la paleta"),
                                                    QDir(Palette::userFolder()).filePath(QStringLiteral("paleta.txt")),
                                                    Palette::saveFilter(), &selected);
        if (path.isEmpty())
            return;
        // Sin extensión, la del filtro elegido.
        if (QFileInfo(path).suffix().isEmpty()) {
            static const QRegularExpression ext(QStringLiteral("\\*\\.(\\w+)"));
            const QRegularExpressionMatch m = ext.match(selected);
            path += QLatin1Char('.') + (m.hasMatch() ? m.captured(1) : QStringLiteral("txt"));
        }
        QString error;
        if (!Palette::save(AppState::instance()->palette(), path, &error))
            QMessageBox::warning(this, tr("Paletas"), tr("No se pudo guardar la paleta:\n%1").arg(error));
    });
    menu->addSeparator();
    connect(item(Icons::theme({"edit-reset", "view-refresh"}), tr("Restablecer la paleta predeterminada"), Palette::defaultColors()),
            &QAction::triggered, this, [] { AppState::instance()->setPalette(Palette::defaultColors()); });
    menu->addSeparator();
    connect(item(swatch, tr("Arcoíris"), Palette::rainbowColors()), &QAction::triggered, this,
            [] { AppState::instance()->setPalette(Palette::rainbowColors()); });
    connect(item(swatch, tr("Pequeña"), Palette::smallColors()), &QAction::triggered, this,
            [] { AppState::instance()->setPalette(Palette::smallColors()); });
}

void ColorsPanel::refresh()
{
    const AppState* app = AppState::instance();
    const QColor c = current();
    {
        const QSignalBlocker block(m_target);
        m_target->setCurrentIndex(app->secondaryActive() ? 1 : 0);
    }
    m_swatches->setColors(app->primary(), app->secondary());
    m_swatches->setEditingSecondary(app->secondaryActive());
    m_wheel->setColor(c);
    m_value->setColor(c);
    for (auto& [slider, spin] : m_channels) {
        slider->setColor(c);
        const QSignalBlocker block(spin);
        spin->setValue(slider->value());
    }
    if (!m_hex->hasFocus() || !m_hex->isModified()) {
        QString hex = QStringLiteral("%1%2%3").arg(c.red(), 2, 16, QLatin1Char('0')).arg(c.green(), 2, 16, QLatin1Char('0')).arg(c.blue(), 2, 16, QLatin1Char('0'));
        if (c.alpha() < 255)
            hex += QStringLiteral("%1").arg(c.alpha(), 2, 16, QLatin1Char('0'));
        if (m_hex->text() != hex.toUpper())
            m_hex->setText(hex.toUpper());
    }
    updateAddIcon();
}

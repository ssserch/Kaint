#include "app/ToolOptionsBar.h"
#include "core/effects/Effect.h"

#include "app/widgets/BrushAdvanced.h"

#include "app/AppState.h"
#include "app/Icons.h"
#include "app/Theme.h"
#include "app/tools/RetouchTools.h"
#include "app/tools/ToolManager.h"
#include "app/widgets/BarSlider.h"
#include "app/widgets/ChoiceButton.h"
#include "app/widgets/FlowLayout.h"
#include "app/widgets/FontChooser.h"
#include "core/CustomShapes.h"
#include "core/FillPattern.h"
#include "core/Zalgo.h"

#include <QActionGroup>
#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// Anchos de pincel predefinidos del desplegable de Paint.NET.
const QList<double>& brushPresets()
{
    static const QList<double> list = {1,  2,  3,  4,  5,  6,  7,  8,  9,   10,  11,  12,  13,  14,  15,  20,  25,
                                       30, 35, 40, 45, 50, 55, 60, 65, 70,  75,  80,  85,  90,  95,  100, 125, 150,
                                       175, 200, 225, 250, 275, 300, 350, 400, 450, 500, 750, 1000, 1500, 2000};
    return list;
}

// Tamaños de letra: los de Paint.NET 3.36 (ToolConfigStrip.defaultFontSizes) con más pasos
// intermedios y algunos más grandes.
const QList<double>& fontPresets()
{
    // Los tamaños de la lista de Paint.NET.
    static const QList<double> list = {8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72, 84, 96, 108, 144, 192, 216, 288};
    return list;
}

// Siguiente valor de una lista de valores predefinidos (botones − y +).
double stepPreset(double value, int dir, const QList<double>& presets)
{
    if (dir > 0) {
        for (double p : presets)
            if (p > value + 1e-9)
                return p;
        return presets.isEmpty() ? value : presets.last();
    }
    for (auto it = presets.crbegin(); it != presets.crend(); ++it)
        if (*it < value - 1e-9)
            return *it;
    return presets.isEmpty() ? value : presets.first();
}

QString numberText(double v, int decimals)
{
    return decimals > 0 && v != std::floor(v) ? QLocale().toString(v, 'f', decimals) : QString::number(qint64(std::lround(v)));
}

} // namespace

// ---------------------------------------------------------------------------

AppToolSettings::AppToolSettings(QObject* parent)
    : ToolSettingsModel(parent)
{
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, &ToolSettingsModel::changed);
}

// ---------------------------------------------------------------------------

QStringList ToolOptionsEditor::sectionNames()
{
    // Las secciones de Configuración > Herramientas de Paint.NET 5.
    return {QObject::tr("Pincel y relleno"),
            QObject::tr("Forma y estilo"),
            QObject::tr("Selección"),
            QObject::tr("Mover píxeles"),
            QObject::tr("Texto"),
            QObject::tr("Degradado"),
            QObject::tr("Varita mágica, cubo de pintura y volver a colorear"),
            QObject::tr("Selector de color"),
            QObject::tr("Muestreo"),
            QObject::tr("Opciones")};
}

namespace {

// Los dibujos de la simetría: la línea del espejo (o los radios) y los puntos reflejados.
QIcon symmetryIcon(int choice)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ink(90, 90, 90), dot(40, 120, 220);
    const QPointF c(16, 16);
    p.setPen(QPen(ink, 1.6, Qt::DashLine));
    if (choice == 1 || choice == 3)
        p.drawLine(QPointF(16, 3), QPointF(16, 29));
    if (choice == 2 || choice == 3)
        p.drawLine(QPointF(3, 16), QPointF(29, 16));
    QList<QPointF> dots{QPointF(9, 10)};
    if (choice == 1)
        dots << QPointF(23, 10);
    else if (choice == 2)
        dots << QPointF(9, 22);
    else if (choice == 3)
        dots << QPointF(23, 10) << QPointF(9, 22) << QPointF(23, 22);
    else if (choice >= 100) {
        const int n = choice - 100;
        p.setPen(QPen(ink, 1.2, Qt::DotLine));
        dots.clear();
        for (int i = 0; i < n; ++i) {
            const qreal a = 2 * M_PI * i / n - M_PI / 2;
            const QPointF d(std::cos(a), std::sin(a));
            p.drawLine(c, c + d * 14);
            dots << c + d * 9;
        }
    }
    p.setPen(Qt::NoPen);
    p.setBrush(dot);
    for (const QPointF& d : dots)
        p.drawEllipse(d, choice >= 100 ? 2.4 : 3.2, choice >= 100 ? 2.4 : 3.2);
    if (choice == 0) {
        p.setPen(QPen(ink, 1.6));
        p.drawLine(QPointF(20, 20), QPointF(27, 27));
    }
    p.end();
    return QIcon(pm);
}

enum Section { Brush, Shape, Select, Move, Text, Gradient, Flood, Picker, Sampling, Options };

// Valores del desplegable de formas a partir de los que van las personalizadas.
constexpr int kCustomShapeBase = 1000;
}

bool ToolOptionsEditor::groupApplies(const QString& key, const ToolSettings& s)
{
    if (key == QLatin1String("rectSize"))
        return s.rectMode != RectSelectMode::Normal;
    if (key == QLatin1String("corner"))
        return s.shape == ShapeType::RoundedRect || s.shape == ShapeType::RoundedRectCallout;
    // Parche: origen o destino en el modo normal; estructura y color según el contenido.
    if (key == QLatin1String("patch.src"))
        return s.patchMode == 0;
    if (key == QLatin1String("patch.ca"))
        return s.patchMode == 1;
    // «Avanzado…», solo con las opciones avanzadas del pincel activadas (Configuración).
    if (key == QLatin1String("advanced"))
        return s.advancedBrush;
    if (key == QLatin1String("movewarp") || key == QLatin1String("movesnap"))
        return Effects::extrasEnabled();
    return true;
}

QWidget* ToolOptionsEditor::label(const QString& text)
{
    auto* l = new QLabel(text, m_parent);
    l->setContentsMargins(4, 0, 2, 0);
    return l;
}

QToolButton* ToolOptionsEditor::textToggle(const QString& text, const QString& tip, const std::function<void(QFont&)>& style)
{
    // N, K, S y abc con su estilo, como los botones de Paint.NET en español.
    auto* b = new QToolButton(m_parent);
    b->setText(text);
    QFont f = b->font();
    style(f);
    b->setFont(f);
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setAutoRaise(true);
    return b;
}

QWidget* ToolOptionsEditor::steppers(QWidget* inner, const std::function<void(int)>& step)
{
    auto* w = new QWidget(m_parent);
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(1);
    auto button = [&](int dir, const QString& tip) {
        auto* b = new QToolButton(w);
        b->setObjectName(QStringLiteral("OptionsStepper"));
        b->setIcon(Icons::stepper(dir > 0));
        b->setAutoRaise(true);
        b->setAutoRepeat(true);
        b->setToolTip(tip);
        b->setIconSize(QSize(12, 12));
        connect(b, &QToolButton::clicked, this, [step, dir] { step(dir); });
        return b;
    };
    l->addWidget(button(-1, tr("Reducir")));
    l->addWidget(inner);
    l->addWidget(button(+1, tr("Aumentar")));
    return w;
}

QComboBox* ToolOptionsEditor::numberCombo(const QList<double>& presets, double min, double max, int decimals,
                                          const std::function<void(double)>& set)
{
    // Como en Paint.NET: se escribe el número o se elige de la lista (sin flechas de caja
    // numérica).
    auto* c = new QComboBox(m_parent);
    c->setEditable(true);
    c->setInsertPolicy(QComboBox::NoInsert);
    for (double v : presets)
        c->addItem(numberText(v, decimals), v);
    auto* validator = new QDoubleValidator(min, max, decimals, c);
    validator->setNotation(QDoubleValidator::StandardNotation);
    c->lineEdit()->setValidator(validator);
    // La lista entera; Qt solo la recorta (con barra de desplazamiento) si no cabe en la pantalla.
    c->setMaxVisibleItems(std::max(1, int(presets.size())));
    c->setMinimumContentsLength(4);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto apply = [c, min, max, set](const QString& text) {
        bool ok = false;
        const double v = QLocale().toDouble(text, &ok);
        const double w = ok ? v : text.toDouble(&ok);
        if (ok && w >= min && w <= max)
            set(w);
    };
    connect(c->lineEdit(), &QLineEdit::textEdited, this, apply);
    connect(c, &QComboBox::activated, this, [c, set](int i) { set(c->itemData(i).toDouble()); });
    // Como un botón: un clic abre la lista y solo con doble clic se escribe.
    new ComboClickToOpen(c);
    return c;
}

void ToolOptionsEditor::addCustomShapes()
{
    const QList<CustomShapes::Shape>& custom = CustomShapes::all();
    if (!custom.isEmpty())
        m_shape->addSection(tr("Formas personalizadas"));
    for (int i = 0; i < int(custom.size()); ++i)
        m_shape->addChoice(Icons::customShape(custom[i].path), custom[i].name, kCustomShapeBase + i);
}

void ToolOptionsEditor::add(const QString& key, quint64 option, int section, const QList<QWidget*>& widgets)
{
    QList<Item> items;
    for (QWidget* w : widgets)
        items.append({w, option});
    addItems(key, option, section, items);
}

void ToolOptionsEditor::addItems(const QString& key, quint64 option, int section, const QList<Item>& items)
{
    m_groups.append({key, option, section, items});
}

ToolOptionsEditor::ToolOptionsEditor(ToolSettingsModel* model, QWidget* parent)
    : QObject(parent)
    , m_model(model)
    , m_parent(parent)
{
    auto update = [model](auto f) { model->update(f); };
    auto buttonRow = [parent] {
        auto* box = new QWidget(parent);
        auto* l = new QHBoxLayout(box);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(0);
        return std::pair{box, l};
    };

    // --- Pincel y relleno -------------------------------------------------
    m_size = numberCombo(brushPresets(), 1, 2000, 0, [update](double v) { update([v](ToolSettings& s) { s.brushSize = v; }); });
    m_size->setToolTip(tr("Tamaño del pincel ([ y ] para cambiarlo)"));
    add(QStringLiteral("size"), Tool::OptBrushSize, Brush,
        {label(tr("Tamaño de pincel:")), steppers(m_size, [this, update](int dir) {
             const double v = stepPreset(m_model->tools().brushSize, dir, brushPresets());
             update([v](ToolSettings& s) { s.brushSize = v; });
         })});

    m_hardness = new BarSlider(0, 100, QStringLiteral("%"), parent);
    m_hardness->setToolTip(tr("Dureza del borde del pincel"));
    connect(m_hardness, &BarSlider::valueChanged, this, [update](int v) { update([v](ToolSettings& s) { s.hardness = v; }); });
    add(QStringLiteral("hardness"), Tool::OptHardness, Brush,
        {label(tr("Dureza:")), steppers(m_hardness, [this](int dir) { m_hardness->setValue(m_hardness->value() + dir); })});

    m_spacing = new BarSlider(1, 100, QStringLiteral("%"), parent);
    m_spacing->setToolTip(tr("Distancia entre toques del pincel, en % del ancho"));
    connect(m_spacing, &BarSlider::valueChanged, this, [update](int v) { update([v](ToolSettings& s) { s.spacing = v; }); });
    add(QStringLiteral("spacing"), Tool::OptSpacing, Brush,
        {label(tr("Espaciado:")), steppers(m_spacing, [this](int dir) { m_spacing->setValue(m_spacing->value() + dir); })});

    m_fill = new ChoiceButton(tr("Relleno"), parent);
    for (int i = 0; i < FillPattern::count(); ++i)
        m_fill->addChoice(Icons::fillPattern(i), FillPattern::name(i), i);
    m_fill->setShowText(true);
    m_fill->onChosen = [update](int v) { update([v](ToolSettings& s) { s.fill = v; }); };
    add(QStringLiteral("fill"), Tool::OptFill, Brush, {label(tr("Relleno:")), m_fill});

    // --- Forma y estilo ---------------------------------------------------
    m_shape = new ChoiceButton(tr("Forma (A / Mayús+A)"), parent);
    // Como en Paint.NET: una cuadrícula de figuras por secciones.
    m_shape->setGrid(8);
    for (const auto& [group, shapes] : shapeGroups()) {
        m_shape->addSection(group);
        for (ShapeType t : shapes)
            m_shape->addChoice(Icons::shape(t), shapeName(t), int(t));
    }
    addCustomShapes();
    connect(AppState::instance(), &AppState::customShapesChanged, m_shape, [this] {
        m_shape->removeChoicesFrom(kCustomShapeBase);
        addCustomShapes();
        sync();
    });
    m_shape->setShowText(true);
    m_shape->onChosen = [update](int v) {
        update([v](ToolSettings& s) {
            if (v >= kCustomShapeBase) {
                s.shape = ShapeType::Custom;
                s.customShape = CustomShapes::all().value(v - kCustomShapeBase).file;
            } else {
                s.shape = ShapeType(v);
            }
        });
    };
    add(QStringLiteral("shape"), Tool::OptShape, Shape, {m_shape});

    m_shapeStyle = new ChoiceButton(tr("Tipo de dibujo"), parent);
    m_shapeStyle->addChoice(Icons::shapeStyle(ShapeStyle::Outline), tr("Dibujar el contorno de la forma"), int(ShapeStyle::Outline));
    m_shapeStyle->addChoice(Icons::shapeStyle(ShapeStyle::Fill), tr("Dibujar forma rellena"), int(ShapeStyle::Fill));
    m_shapeStyle->addChoice(Icons::shapeStyle(ShapeStyle::OutlineFill), tr("Dibuja una forma rellena con contorno"),
                            int(ShapeStyle::OutlineFill));
    m_shapeStyle->onChosen = [update](int v) { update([v](ToolSettings& s) { s.shapeStyle = ShapeStyle(v); }); };
    add(QStringLiteral("shapeStyle"), Tool::OptShapeStyle, Shape, {m_shapeStyle});

    // Como el tamaño del pincel: un campo con su lista de radios (y se puede escribir otro).
    static const QList<double> radiusPresets{0, 2, 4, 5, 8, 10, 12, 15, 20, 25, 30, 40, 50, 60, 75, 100, 150, 200, 300, 500};
    m_cornerRadius = numberCombo(radiusPresets, 0, 1000, 0, [update](double v) { update([v](ToolSettings& s) { s.cornerRadius = int(v); }); });
    m_cornerRadius->setToolTip(tr("Radio de las esquinas del rectángulo redondeado"));
    add(QStringLiteral("corner"), Tool::OptCornerRadius, Shape,
        {label(tr("Radio:")), steppers(m_cornerRadius, [this, update](int dir) {
             const int v = int(stepPreset(m_model->tools().cornerRadius, dir, radiusPresets));
             update([v](ToolSettings& s) { s.cornerRadius = v; });
         })});

    // Tipo de curva: tres botones, como en Paint.NET.
    auto [curveBox, curveLayout] = buttonRow();
    m_curves = new QButtonGroup(this);
    const QList<std::pair<CurveType, QString>> curves{{CurveType::Straight, tr("Directo")},
                                                      {CurveType::Spline, tr("Curva segmentaria")},
                                                      {CurveType::Bezier, tr("Bézier")}};
    for (const auto& [type, name] : curves) {
        auto* b = new QToolButton(curveBox);
        b->setIcon(Icons::curveType(type));
        b->setToolTip(name);
        b->setCheckable(true);
        b->setAutoRaise(true);
        m_curves->addButton(b, int(type));
        curveLayout->addWidget(b);
    }
    connect(m_curves, &QButtonGroup::idClicked, this, [update](int id) { update([id](ToolSettings& s) { s.curveType = CurveType(id); }); });
    add(QStringLiteral("curve"), Tool::OptCurve, Shape, {curveBox});

    // Estilo: remate inicial, trazo y remate final (las formas solo usan el trazo).
    const QList<std::pair<LineCap, QString>> caps{{LineCap::Flat, tr("Línea")},
                                                  {LineCap::Arrow, tr("Flecha")},
                                                  {LineCap::ArrowFilled, tr("Flecha rellena")},
                                                  {LineCap::Round, tr("Redondeado")}};
    m_startCap = new ChoiceButton(tr("Inicio de la línea ( , )"), parent);
    m_endCap = new ChoiceButton(tr("Final de la línea ( / )"), parent);
    for (const auto& [cap, name] : caps) {
        m_startCap->addChoice(Icons::lineCap(cap, true), name, int(cap));
        m_endCap->addChoice(Icons::lineCap(cap, false), name, int(cap));
    }
    m_startCap->onChosen = [update](int v) { update([v](ToolSettings& s) { s.startCap = LineCap(v); }); };
    m_endCap->onChosen = [update](int v) { update([v](ToolSettings& s) { s.endCap = LineCap(v); }); };
    m_dash = new ChoiceButton(tr("Estilo de guion ( . )"), parent);
    // Los dibujos de los guiones, anchos para que se vean (en el botón y en la lista).
    m_dash->setIconSize(QSize(28, 16));
    m_dash->setMenuIconSize(QSize(28, 16));
    const QList<std::pair<Qt::PenStyle, QString>> dashes{{Qt::SolidLine, tr("Sólido")},
                                                         {Qt::DashLine, tr("Guiones")},
                                                         {Qt::DotLine, tr("Punteado")},
                                                         {Qt::DashDotLine, tr("Guion, punto")},
                                                         {Qt::DashDotDotLine, tr("Guion, punto, punto")}};
    for (const auto& [style, name] : dashes)
        m_dash->addChoice(Icons::dash(style), name, int(style));
    m_dash->onChosen = [update](int v) { update([v](ToolSettings& s) { s.dash = Qt::PenStyle(v); }); };
    addItems(QStringLiteral("style"), Tool::OptDash, Shape,
        QList<Item>{{label(tr("Estilo:")), Tool::OptDash | Tool::OptLineCaps},
                    {m_startCap, Tool::OptLineCaps},
                    {m_dash, Tool::OptDash},
                    {m_endCap, Tool::OptLineCaps}});

    // --- Selección -------------------------------------------------------- Modo de
    // selección: cinco botones (Paint.NET 5), con las combinaciones de teclas.
    auto [modesBox, modesLayout] = buttonRow();
    m_selectionModes = new QButtonGroup(this);
    const QList<std::pair<SelectionMode, QString>> modes{
        {SelectionMode::Replace, tr("Reemplazar")},
        {SelectionMode::Union, tr("Sumar (unión) · Ctrl + clic izquierdo")},
        {SelectionMode::Exclude, tr("Excluir · Alt + clic izquierdo")},
        {SelectionMode::Intersect, tr("Intersecar · Alt + clic derecho")},
        {SelectionMode::Xor, tr("Invertir («xor») · Ctrl + clic derecho")}};
    for (const auto& [mode, name] : modes) {
        auto* b = new QToolButton(modesBox);
        b->setIcon(Icons::selectionMode(mode));
        b->setToolTip(tr("Modo de selección: %1").arg(name));
        b->setCheckable(true);
        b->setAutoRaise(true);
        m_selectionModes->addButton(b, int(mode));
        modesLayout->addWidget(b);
    }
    connect(m_selectionModes, &QButtonGroup::idClicked, this,
            [update](int id) { update([id](ToolSettings& s) { s.selectionMode = SelectionMode(id); }); });
    add(QStringLiteral("selMode"), Tool::OptSelectionMode, Select, {modesBox});

    m_rectMode = new ChoiceButton(tr("Modo de selección rectangular"), parent);
    m_rectMode->addChoice(Icons::rectSelectMode(RectSelectMode::Normal), tr("Cualquier tamaño"), int(RectSelectMode::Normal));
    m_rectMode->addChoice(Icons::rectSelectMode(RectSelectMode::FixedRatio), tr("Proporción"), int(RectSelectMode::FixedRatio));
    m_rectMode->addChoice(Icons::rectSelectMode(RectSelectMode::FixedSize), tr("Tamaño fijo"), int(RectSelectMode::FixedSize));
    m_rectMode->setShowText(true);
    m_rectMode->onChosen = [update](int v) { update([v](ToolSettings& s) { s.rectMode = RectSelectMode(v); }); };
    add(QStringLiteral("rectMode"), Tool::OptRectMode, Select, {m_rectMode});
    auto makeFixed = [this, parent](double ToolSettings::*field) {
        auto* box = new QDoubleSpinBox(parent);
        box->setRange(0.01, 65535);
        box->setDecimals(2);
        box->setButtonSymbols(QAbstractSpinBox::NoButtons);
        box->setMinimumWidth(64);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this, field](double v) {
            m_model->update([field, v](ToolSettings& s) { s.*field = v; });
        });
        return box;
    };
    m_fixedWidth = makeFixed(&ToolSettings::fixedWidth);
    m_fixedHeight = makeFixed(&ToolSettings::fixedHeight);
    m_fixedWidth->setToolTip(tr("Ancho"));
    m_fixedHeight->setToolTip(tr("Alto"));
    // La unidad va fuera de la caja ("px" solo con tamaño fijo; con proporción fija no hay).
    m_fixedWidthUnit = new QLabel(parent);
    m_fixedHeightUnit = new QLabel(parent);
    add(QStringLiteral("rectSize"), Tool::OptRectMode, Select,
        {label(tr("Ancho:")), m_fixedWidth, m_fixedWidthUnit, label(tr("Alto:")), m_fixedHeight, m_fixedHeightUnit});

    m_afterSelect = new ChoiceButton(tr("Después de seleccionar"), parent);
    m_afterSelect->addChoice(Icons::afterSelect(AfterSelect::DoNotSwitch), tr("No cambiar de herramienta"),
                             int(AfterSelect::DoNotSwitch));
    m_afterSelect->addChoice(Icons::afterSelect(AfterSelect::MoveSelection), tr("Cambiar a Mover selección"),
                             int(AfterSelect::MoveSelection));
    m_afterSelect->addChoice(Icons::afterSelect(AfterSelect::MovePixels), tr("Cambiar a Mover píxeles"),
                             int(AfterSelect::MovePixels));
    m_afterSelect->setShowText(true);
    m_afterSelect->onChosen = [update](int v) { update([v](ToolSettings& s) { s.afterSelect = AfterSelect(v); }); };
    add(QStringLiteral("afterSelect"), Tool::OptAfterSelect, Select, {label(tr("Después de seleccionar:")), m_afterSelect});

    // --- Mover píxeles --------------------------------------
    m_interpolation = new ChoiceButton(tr("Muestreo"), parent);
    for (Resample::Interpolation i : Resample::interpolations())
        m_interpolation->addChoice(QIcon(), Resample::name(i), int(i));
    m_interpolation->setShowText(true);
    m_interpolation->onChosen = [update](int v) {
        update([v](ToolSettings& s) { s.moveInterpolation = Resample::Interpolation(v); });
    };
    add(QStringLiteral("interp"), Tool::OptInterpolation, Move, {label(tr("Muestreo:")), m_interpolation});
    // Redimensionar o Deformar (funciones de PhotoCraft): con Deformar, cada esquina se mueve sola y
    // pone lo seleccionado en perspectiva.
    m_moveWarp = new ChoiceButton(tr("Esquinas"), parent);
    m_moveWarp->addChoice(Icons::theme({"transform-scale"}), tr("Redimensionar"), 0,
                          tr("Una esquina cambia el tamaño de lo seleccionado, como en Paint.NET."));
    m_moveWarp->addChoice(Icons::theme({"transform-shear-left", "transform-scale"}), tr("Deformar"), 1,
                          tr("Cada esquina se mueve sola y pone lo seleccionado en perspectiva."));
    m_moveWarp->addChoice(Icons::theme({"transform-rotate", "object-rotate-right"}), tr("3D"), 2,
                          tr("Lo seleccionado es una lámina fina: arrastrándolo se inclina hacia el puntero, con perspectiva "
                             "(con Mayús, solo en un eje). Se mueve con el icono de mover y se gira por fuera, como siempre."));
    m_moveWarp->setShowText(true);
    m_moveWarp->onChosen = [update](int v) {
        update([v](ToolSettings& s) {
            s.moveWarp = v == 1;
            s.move3d = v == 2;
        });
    };
    add(QStringLiteral("movewarp"), Tool::OptInterpolation, Move, {m_moveWarp});
    // Snap (funciones de PhotoCraft): el imán, en las dos herramientas Mover; apagado de fábrica.
    m_moveSnap = new QToolButton(parent);
    m_moveSnap->setIcon(Icons::magnet());
    m_moveSnap->setText(tr("Ajustar"));
    m_moveSnap->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_moveSnap->setToolTip(tr("Ajustar: al mover, los bordes y el centro se pegan a los del lienzo y de las demás capas "
                              "(con Ctrl, se mueve libre)"));
    m_moveSnap->setCheckable(true);
    m_moveSnap->setAutoRaise(true);
    connect(m_moveSnap, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.moveSnap = on; }); });
    add(QStringLiteral("movesnap"), Tool::OptInterpolation | Tool::OptMoveSelectionQuality, Move, {m_moveSnap});

    m_gamma = new ChoiceButton(tr("Gamma"), parent);
    m_gamma->addChoice(Icons::gamma(true), tr("Gamma corregido"), 1,
                       tr("El renderizado tendrá en cuenta la gamma. Se conservará la luminancia."));
    m_gamma->addChoice(Icons::gamma(false), tr("Ignorar gama"), 0,
                       tr("El renderizado ignorará gamma. La luminancia no se conservará correctamente."));
    m_gamma->onChosen = [update](int v) { update([v](ToolSettings& s) { s.moveGamma = v == 1; }); };
    add(QStringLiteral("gamma"), Tool::OptGamma, Move, {m_gamma});

    // --- Texto ------------------------------------------------------------
    m_font = new FontChooser(parent);
    connect(m_font, &QFontComboBox::currentFontChanged, this, [update](const QFont& f) {
        const QString family = f.family();
        update([family](ToolSettings& s) { s.fontFamily = family; });
    });
    m_fontSize = numberCombo(fontPresets(), 1, 2000, 1, [update](double v) { update([v](ToolSettings& s) { s.fontSize = v; }); });
    m_fontSize->setToolTip(tr("Tamaño de letra"));
    m_fontMetric = new ChoiceButton(tr("Unidad del tamaño de letra"), parent);
    m_fontMetric->addChoice(Icons::fontMetric(FontMetric::Points), tr("Puntos (PPP de imagen)"), int(FontMetric::Points),
                            tr("La conversión del tamaño de letra a píxeles utiliza puntos estándar de la industria "
                               "definidos por los metadatos de resolución (PPP) de la imagen."));
    m_fontMetric->addChoice(Icons::fontMetric(FontMetric::Fixed96), tr("Fijo (96 PPP)"), int(FontMetric::Fixed96),
                            tr("La conversión del tamaño de letra a píxeles utiliza un valor fijo de 96 PPP."));
    m_fontMetric->onChosen = [update](int v) { update([v](ToolSettings& s) { s.fontMetric = FontMetric(v); }); };
    add(QStringLiteral("text.font"), Tool::OptText, Text,
        {label(tr("Tipo de letra:")), m_font, steppers(m_fontSize, [this, update](int dir) {
             const double v = stepPreset(m_model->tools().fontSize, dir, fontPresets());
             update([v](ToolSettings& s) { s.fontSize = v; });
         }),
         m_fontMetric});

    m_bold = textToggle(tr("N"), tr("Negrita"), [](QFont& f) { f.setBold(true); });
    m_italic = textToggle(tr("K"), tr("Cursiva"), [](QFont& f) { f.setItalic(true); });
    m_underline = textToggle(tr("S"), tr("Subrayado"), [](QFont& f) { f.setUnderline(true); });
    m_strikeout = textToggle(tr("abc"), tr("Tachado"), [](QFont& f) { f.setStrikeOut(true); });
    connect(m_bold, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.bold = on; }); });
    connect(m_italic, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.italic = on; }); });
    connect(m_underline, &QToolButton::toggled, this,
            [update](bool on) { update([on](ToolSettings& s) { s.underline = on; }); });
    connect(m_strikeout, &QToolButton::toggled, this,
            [update](bool on) { update([on](ToolSettings& s) { s.strikeout = on; }); });
    // Zalgo: el botón lo activa y la flecha elige cuánto y hacia dónde.
    m_zalgo = new QToolButton(m_parent);
    m_zalgo->setText(QStringLiteral("Z\u0334\u0359"));
    m_zalgo->setToolTip(tr("Zalgo: marcas apiladas encima y debajo de cada letra (la flecha elige el tipo)"));
    m_zalgo->setCheckable(true);
    m_zalgo->setAutoRaise(true);
    m_zalgo->setPopupMode(QToolButton::MenuButtonPopup);
    auto* zalgoMenu = new QMenu(m_zalgo);
    m_zalgoTypes = new QActionGroup(zalgoMenu);
    m_zalgoTypes->setExclusive(true);
    const QStringList zalgoNames = Zalgo::typeNames();
    for (int i = 0; i < zalgoNames.size(); ++i) {
        QAction* a = zalgoMenu->addAction(zalgoNames[i]);
        a->setCheckable(true);
        a->setData(i);
        m_zalgoTypes->addAction(a);
    }
    m_zalgo->setMenu(zalgoMenu);
    connect(m_zalgo, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.zalgo = on; }); });
    connect(m_zalgoTypes, &QActionGroup::triggered, this, [update](QAction* a) {
        const int type = a->data().toInt();
        // Elegir un tipo también lo activa.
        update([type](ToolSettings& s) {
            s.zalgoType = type;
            s.zalgo = true;
        });
    });
    m_textRendering = new ChoiceButton(tr("Modo de representación del texto"), parent);
    m_textRendering->addChoice(QIcon(), tr("Suave"), int(TextRendering::Smooth));
    m_textRendering->addChoice(QIcon(), tr("Nítido (moderno)"), int(TextRendering::SharpModern));
    m_textRendering->addChoice(QIcon(), tr("Nítido (clásico)"), int(TextRendering::SharpClassic));
    m_textRendering->setShowText(true);
    m_textRendering->onChosen = [update](int v) { update([v](ToolSettings& s) { s.textRendering = TextRendering(v); }); };
    add(QStringLiteral("text.style"), Tool::OptText, Text, {m_bold, m_italic, m_underline, m_zalgo, m_strikeout, m_textRendering});

    auto [alignBox, alignLayout] = buttonRow();
    m_align = new QButtonGroup(this);
    const QList<std::pair<TextAlign, QString>> aligns{{TextAlign::Left, tr("Alinear a la izquierda")},
                                                      {TextAlign::Center, tr("Centrar")},
                                                      {TextAlign::Right, tr("Alinear a la derecha")}};
    for (const auto& [a, name] : aligns) {
        auto* b = new QToolButton(alignBox);
        b->setIcon(Icons::textAlign(a));
        b->setToolTip(name);
        b->setCheckable(true);
        b->setAutoRaise(true);
        m_align->addButton(b, int(a));
        alignLayout->addWidget(b);
    }
    connect(m_align, &QButtonGroup::idClicked, this,
            [update](int id) { update([id](ToolSettings& s) { s.textAlign = TextAlign(id); }); });
    add(QStringLiteral("text.align"), Tool::OptText, Text, {alignBox});

    // --- Degradado --------------------------------------------------------
    auto [gradientBox, gradientLayout] = buttonRow();
    m_gradientTypes = new QButtonGroup(this);
    const QList<std::pair<GradientType, QString>> gradients{
        {GradientType::Linear, tr("Lineal")},
        {GradientType::Reflected, tr("Lineal (reflejado)")},
        {GradientType::Diamond, tr("Rombo")},
        {GradientType::Radial, tr("Radial")},
        {GradientType::Conical, tr("Cónico")},
        {GradientType::SpiralClockwise, tr("Espiral (en el sentido de las agujas del reloj)")},
        {GradientType::SpiralCounterClockwise, tr("Espiral (en sentido contrario a las agujas del reloj)")}};
    for (const auto& [type, name] : gradients) {
        auto* b = new QToolButton(gradientBox);
        b->setIcon(Icons::gradient(type));
        b->setToolTip(name);
        b->setCheckable(true);
        b->setAutoRaise(true);
        m_gradientTypes->addButton(b, int(type));
        gradientLayout->addWidget(b);
    }
    connect(m_gradientTypes, &QButtonGroup::idClicked, this,
            [update](int id) { update([id](ToolSettings& s) { s.gradient = GradientType(id); }); });
    add(QStringLiteral("gradient.types"), Tool::OptGradient, Gradient, {gradientBox});

    m_gradientMode = new ChoiceButton(tr("Modo"), parent);
    m_gradientMode->addChoice(Icons::theme({"gradient-transparency-mode", "edit-opacity", "fill-color"}),
                              tr("Modo de transparencia"), 1);
    m_gradientMode->addChoice(Icons::theme({"gradient-color-mode", "color-management", "fill-color"}), tr("Modo de color"), 0);
    m_gradientMode->onChosen = [update](int v) { update([v](ToolSettings& s) { s.gradientTransparency = v == 1; }); };
    add(QStringLiteral("gradient.mode"), Tool::OptGradient, Gradient, {m_gradientMode});

    m_gradientRepeat = new ChoiceButton(tr("Repetición"), parent);
    m_gradientRepeat->addChoice(Icons::gradientRepeat(GradientRepeat::None), tr("Sin repetición"), int(GradientRepeat::None));
    m_gradientRepeat->addChoice(Icons::gradientRepeat(GradientRepeat::Wrapped), tr("Repetir envuelto"),
                                int(GradientRepeat::Wrapped));
    m_gradientRepeat->addChoice(Icons::gradientRepeat(GradientRepeat::Reflected), tr("Repetición reflejada"),
                                int(GradientRepeat::Reflected));
    m_gradientRepeat->setShowText(true);
    m_gradientRepeat->onChosen = [update](int v) { update([v](ToolSettings& s) { s.gradientRepeat = GradientRepeat(v); }); };
    add(QStringLiteral("gradient.repeat"), Tool::OptGradientRepeat, Gradient, {m_gradientRepeat});

    // --- Varita mágica, cubo de pintura y volver a colorear ---------------
    m_flood = new ChoiceButton(tr("Modo de saturación"), parent);
    m_flood->addChoice(Icons::floodMode(false), tr("Contiguo"), 0);
    m_flood->addChoice(Icons::floodMode(true), tr("Global"), 1);
    m_flood->onChosen = [update](int v) { update([v](ToolSettings& s) { s.floodGlobal = v == 1; }); };
    add(QStringLiteral("flood"), Tool::OptFloodMode, Flood, {label(tr("Modo de saturación")), m_flood});

    m_tolerance = new BarSlider(0, 100, QStringLiteral("%"), parent);
    connect(m_tolerance, &BarSlider::valueChanged, this, [update](int v) { update([v](ToolSettings& s) { s.tolerance = v; }); });
    add(QStringLiteral("tolerance"), Tool::OptTolerance, Flood,
        {label(tr("Tolerancia:")), steppers(m_tolerance, [this](int dir) { m_tolerance->setValue(m_tolerance->value() + dir); })});

    m_toleranceAlpha = new ChoiceButton(tr("Modo alfa de la tolerancia"), parent);
    m_toleranceAlpha->addChoice(Icons::toleranceAlpha(false), tr("Premultiplicado"), 0);
    m_toleranceAlpha->addChoice(Icons::toleranceAlpha(true), tr("Directo"), 1);
    m_toleranceAlpha->onChosen = [update](int v) { update([v](ToolSettings& s) { s.toleranceStraight = v == 1; }); };
    add(QStringLiteral("tolAlpha"), Tool::OptToleranceAlpha, Flood, {m_toleranceAlpha});

    // Volver a colorear: dos botones (una vez / color secundario), como Paint.NET.
    auto [recolorBox, recolorLayout] = buttonRow();
    m_recolorSampling = new QButtonGroup(this);
    const QList<std::tuple<RecolorSampling, QString, QString>> recolor{
        {RecolorSampling::Once, tr("Muestreo: una vez"),
         tr("Utiliza el color en el que haga clic en el comienzo de un trazo de pincel.")},
        {RecolorSampling::SecondaryColor, tr("Muestreo: Color secundario"),
         tr("Utiliza el Color secundario en la ventana de colores.")}};
    for (const auto& [mode, title, text] : recolor) {
        auto* b = new QToolButton(recolorBox);
        b->setIcon(Icons::recolorSampling(mode));
        b->setToolTip(QStringLiteral("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), text.toHtmlEscaped()));
        b->setCheckable(true);
        b->setAutoRaise(true);
        m_recolorSampling->addButton(b, int(mode));
        recolorLayout->addWidget(b);
    }
    connect(m_recolorSampling, &QButtonGroup::idClicked, this,
            [update](int id) { update([id](ToolSettings& s) { s.recolorSampling = RecolorSampling(id); }); });
    add(QStringLiteral("recolor"), Tool::OptRecolorSampling, Flood, {recolorBox});

    // --- Selector de color ------------------------------------------------
    m_pickerAfter = new ChoiceButton(tr("Después de pulsar"), parent);
    m_pickerAfter->addChoice(Icons::theme({"picker-stay", "color-picker"}), tr("No cambiar de herramienta"), int(PickerAfter::DoNotSwitch));
    m_pickerAfter->addChoice(Icons::theme({"picker-previous-tool", "go-previous"}), tr("Cambiar a la herramienta anterior"),
                             int(PickerAfter::PreviousTool));
    m_pickerAfter->addChoice(Icons::theme({"picker-pencil", "draw-freehand"}), tr("Cambiar a la herramienta Lápiz"), int(PickerAfter::Pencil));
    m_pickerAfter->setShowText(true);
    m_pickerAfter->onChosen = [update](int v) { update([v](ToolSettings& s) { s.pickerAfter = PickerAfter(v); }); };
    add(QStringLiteral("picker.after"), Tool::OptPicker, Picker, {label(tr("Después de pulsar:")), m_pickerAfter});

    // --- Muestreo -----------------------------------------------------------
    m_sampling = new ChoiceButton(tr("Toma de muestras"), parent);
    m_sampling->addChoice(Icons::theme({"sample-image", "image-x-generic"}), tr("Imagen"), 1);
    m_sampling->addChoice(Icons::theme({"sample-layer", "view-list-details"}), tr("Capa"), 0);
    m_sampling->setShowText(true);
    m_sampling->onChosen = [update](int v) { update([v](ToolSettings& s) { s.sampleImage = v == 1; }); };
    m_pickerSampling = new ChoiceButton(tr("Toma de muestras"), parent);
    m_pickerSampling->addChoice(Icons::theme({"sample-image", "image-x-generic"}), tr("Imagen"), 1);
    m_pickerSampling->addChoice(Icons::theme({"sample-layer", "view-list-details"}), tr("Capa"), 0);
    m_pickerSampling->setShowText(true);
    m_pickerSampling->onChosen = [update](int v) { update([v](ToolSettings& s) { s.pickerSampleImage = v == 1; }); };
    m_pickerSize = new ChoiceButton(tr("Tamaño de la muestra"), parent);
    m_pickerSize->addChoice(Icons::sampleSize(1), tr("Píxel"), 1);
    for (int n : {3, 5, 11, 31, 51})
        m_pickerSize->addChoice(Icons::sampleSize(n), tr("%1 × %1 píxeles").arg(n), n);
    m_pickerSize->setShowText(true);
    m_pickerSize->onChosen = [update](int n) { update([n](ToolSettings& s) { s.pickerSize = n; }); };
    add(QStringLiteral("sampling"), Tool::OptSampling, Sampling, {label(tr("Toma de muestras:")), m_sampling});
    add(QStringLiteral("picker.sampling"), Tool::OptSampleSize, Picker,
        {label(tr("Toma de muestras:")), m_pickerSampling, m_pickerSize});

    // --- Las herramientas de PhotoCraft -----------------------------------------
    // Lazo magnético: anchura de detección, contraste y frecuencia (como en Photoshop).
    // La anchura, un número que se escribe o se elige de la lista, con − y + (como el tamaño del pincel).
    static const QList<double> widthPresets{1, 2, 3, 5, 8, 10, 15, 20, 25, 30, 40, 50, 64, 80, 100, 128, 160, 200, 256};
    m_magneticWidth = numberCombo(widthPresets, 1, 256, 0, [update](double v) { update([v](ToolSettings& s) { s.magneticWidth = int(v); }); });
    m_magneticWidth->setToolTip(tr("Anchura de detección: el borde solo sigue los bordes que estén así de cerca del puntero "
                                   "([ y ] para cambiarla)"));
    m_magneticContrast = new BarSlider(1, 100, QStringLiteral("%"), parent);
    m_magneticContrast->setToolTip(tr("Contraste: los saltos más débiles no cuentan como bordes"));
    connect(m_magneticContrast, &BarSlider::valueChanged, this,
            [update](int v) { update([v](ToolSettings& s) { s.magneticContrast = v; }); });
    m_magneticFrequency = new BarSlider(0, 100, QString(), parent);
    m_magneticFrequency->setToolTip(tr("Frecuencia: cada cuánto se fija un punto solo"));
    connect(m_magneticFrequency, &BarSlider::valueChanged, this,
            [update](int v) { update([v](ToolSettings& s) { s.magneticFrequency = v; }); });
    add(QStringLiteral("magnetic"), Tool::OptMagnetic, Select,
        {label(tr("Anchura:")), steppers(m_magneticWidth, [this, update](int dir) {
             const double v = stepPreset(m_model->tools().magneticWidth, dir, widthPresets);
             update([v](ToolSettings& s) { s.magneticWidth = int(v); });
         }),
         label(tr("Contraste:")), m_magneticContrast, label(tr("Frecuencia:")),
         m_magneticFrequency});

    // Selección de objetos: el Buscador de objetos y Seleccionar sujeto.
    m_objectFinder = new ChoiceButton(tr("Buscador de objetos"), parent);
    m_objectFinder->addChoice(Icons::tool(QStringLiteral("objectselection"), Icons::theme({"edit-select-all"})),
                              tr("Buscador de objetos activado"), 1,
                              tr("Al pasar el puntero se resalta el objeto de debajo; un clic lo selecciona."));
    m_objectFinder->addChoice(Icons::theme({"edit-select-none", "dialog-cancel"}), tr("Buscador de objetos desactivado"), 0);
    m_objectFinder->onChosen = [update](int v) { update([v](ToolSettings& s) { s.objectFinder = v == 1; }); };
    m_selectSubject = new QToolButton(parent);
    m_selectSubject->setText(tr("Seleccionar sujeto"));
    m_selectSubject->setToolTip(tr("Selecciona el objeto principal de la imagen"));
    m_selectSubject->setAutoRaise(true);
    connect(m_selectSubject, &QToolButton::clicked, this, [this] {
        if (onSelectSubject)
            onSelectSubject();
    });
    add(QStringLiteral("objectFinder"), Tool::OptObjectFinder, Select, {m_objectFinder, m_selectSubject});

    // Parche: normal o según el contenido; origen o destino; estructura y color.
    m_patchMode = new ChoiceButton(tr("Parche"), parent);
    m_patchMode->addChoice(Icons::tool(QStringLiteral("patch"), QIcon()), tr("Normal"), 0,
                           tr("La textura se funde con el color y la luz de alrededor."));
    m_patchMode->addChoice(Icons::tool(QStringLiteral("patch"), QIcon()), tr("Según el contenido"), 1,
                           tr("La selección se rellena desde donde se suelta y su borde se rehace."));
    m_patchMode->setShowText(true);
    m_patchMode->onChosen = [update](int v) { update([v](ToolSettings& s) { s.patchMode = v; }); };
    add(QStringLiteral("patch"), Tool::OptPatch, Select, {label(tr("Parche:")), m_patchMode});
    m_patchSource = new ChoiceButton(tr("Origen o destino"), parent);
    m_patchSource->addChoice(Icons::theme({"go-previous", "arrow-left"}), tr("Origen"), 0,
                             tr("Lo seleccionado se repara con lo que hay donde se suelta."));
    m_patchSource->addChoice(Icons::theme({"go-next", "arrow-right"}), tr("Destino"), 1,
                             tr("Lo seleccionado repara el sitio donde se suelta."));
    m_patchSource->setShowText(true);
    m_patchSource->onChosen = [update](int v) { update([v](ToolSettings& s) { s.patchDestination = v == 1; }); };
    add(QStringLiteral("patch.src"), Tool::OptPatch, Select, {m_patchSource});
    m_patchStructure = new BarSlider(1, 7, QString(), parent);
    m_patchStructure->setToolTip(tr("Estructura: cuánto del borde de la selección se rehace (1: mucho; 3 a 7: un parche)"));
    connect(m_patchStructure, &BarSlider::valueChanged, this,
            [update](int v) { update([v](ToolSettings& s) { s.patchStructure = v; }); });
    m_patchColor = new BarSlider(0, 10, QString(), parent);
    m_patchColor->setToolTip(tr("Color: cuánto se ajusta el color de lo que entra al de alrededor"));
    connect(m_patchColor, &BarSlider::valueChanged, this, [update](int v) { update([v](ToolSettings& s) { s.patchColor = v; }); });
    add(QStringLiteral("patch.ca"), Tool::OptPatch, Select,
        {label(tr("Estructura:")), m_patchStructure, label(tr("Color:")), m_patchColor});

    // Quitar: después de cada trazo o al pulsar Intro.
    m_removeEach = new ChoiceButton(tr("Quitar después de cada trazo"), parent);
    m_removeEach->addChoice(Icons::tool(QStringLiteral("remove"), QIcon()), tr("Quitar después de cada trazo"), 1);
    m_removeEach->addChoice(Icons::theme({"dialog-ok-apply", "dialog-ok"}), tr("Reunir trazos hasta pulsar Intro"), 0);
    m_removeEach->setShowText(true);
    m_removeEach->onChosen = [update](int v) { update([v](ToolSettings& s) { s.removeEachStroke = v == 1; }); };
    add(QStringLiteral("removeEach"), Tool::OptRemoveEach, Brush, {m_removeEach});

    // Pincel corrector: alineado.
    m_healAligned = new ChoiceButton(tr("Alineado"), parent);
    m_healAligned->addChoice(Icons::theme({"object-locked", "link"}), tr("Alineado"), 1,
                             tr("El origen sigue al pincel de un trazo al siguiente."));
    m_healAligned->addChoice(Icons::theme({"object-unlocked", "remove-link"}), tr("Sin alinear"), 0,
                             tr("Cada trazo vuelve a tomar desde el punto de origen."));
    m_healAligned->setShowText(true);
    m_healAligned->onChosen = [update](int v) { update([v](ToolSettings& s) { s.healAligned = v == 1; }); };
    add(QStringLiteral("healAligned"), Tool::OptHealAligned, Brush, {m_healAligned});

    // Pincel corrector puntual: el tipo.
    m_spotType = new ChoiceButton(tr("Tipo"), parent);
    m_spotType->addChoice(Icons::tool(QStringLiteral("spothealing"), QIcon()), tr("Según el contenido"), 0,
                          tr("Se rellena con lo que encaja de alrededor."));
    m_spotType->addChoice(Icons::tool(QStringLiteral("spothealing"), QIcon()), tr("Crear textura"), 1,
                          tr("Se rellena con una textura hecha con trozos de alrededor."));
    m_spotType->addChoice(Icons::tool(QStringLiteral("spothealing"), QIcon()), tr("Coincidencia por proximidad"), 2,
                          tr("Se rellena con la zona de alrededor que mejor encaja con su borde."));
    m_spotType->setShowText(true);
    m_spotType->onChosen = [update](int v) { update([v](ToolSettings& s) { s.spotType = v; }); };
    add(QStringLiteral("spotType"), Tool::OptSpotType, Brush, {label(tr("Tipo:")), m_spotType});

    // Sobreexponer y Subexponer (PhotoCraft): rango, exposición y proteger tonos.
    m_toneRange = new ChoiceButton(tr("Rango"), parent);
    m_toneRange->addChoice(Icons::tool(QStringLiteral("burntool"), Icons::theme({"brightness-low"})), tr("Sombras"), 0,
                           tr("Cambian sobre todo las zonas oscuras."));
    m_toneRange->addChoice(Icons::tool(QStringLiteral("dodgetool"), Icons::theme({"brightness-high"})), tr("Medios tonos"), 1,
                           tr("Cambian sobre todo los tonos intermedios; el negro y el blanco se quedan igual."));
    m_toneRange->addChoice(Icons::tool(QStringLiteral("dodgetool"), Icons::theme({"brightness-high"})), tr("Iluminaciones"), 2,
                           tr("Cambian sobre todo las zonas claras."));
    m_toneRange->setShowText(true);
    m_toneRange->onChosen = [update](int v) { update([v](ToolSettings& s) { s.toneRange = v; }); };
    add(QStringLiteral("toneRange"), Tool::OptToneRange, Brush, {label(tr("Rango:")), m_toneRange});

    m_exposure = new BarSlider(1, 100, QStringLiteral("%"), parent);
    m_exposure->setToolTip(tr("Cuánto aclara u oscurece cada trazo"));
    connect(m_exposure, &BarSlider::valueChanged, this, [update](int v) { update([v](ToolSettings& s) { s.exposure = v; }); });
    add(QStringLiteral("exposure"), Tool::OptExposure, Brush,
        {label(tr("Exposición:")), steppers(m_exposure, [this](int dir) { m_exposure->setValue(m_exposure->value() + dir); })});

    auto toggle = [parent](const QString& text, const QString& tip, std::initializer_list<const char*> icons) {
        auto* b = new QToolButton(parent);
        b->setIcon(Icons::theme(icons));
        b->setText(text);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setAutoRaise(true);
        return b;
    };
    m_protectTones = toggle(tr("Proteger tonos"),
                            tr("Se aclara u oscurece sin cambiar el tono ni la saturación de los colores"),
                            {"color-management", "preferences-desktop-color"});
    connect(m_protectTones, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.protectTones = on; }); });
    add(QStringLiteral("protectTones"), Tool::OptProtectTones, Brush, {m_protectTones});

    // Desenfocar y Enfocar (PhotoCraft): intensidad y, en Enfocar, proteger detalles.
    m_retouchStrength = new BarSlider(1, 100, QStringLiteral("%"), parent);
    m_retouchStrength->setToolTip(tr("Cuánto desenfoca o enfoca cada trazo"));
    connect(m_retouchStrength, &BarSlider::valueChanged, this,
            [update](int v) { update([v](ToolSettings& s) { s.retouchStrength = v; }); });
    add(QStringLiteral("retouchStrength"), Tool::OptRetouchStrength, Brush,
        {label(tr("Intensidad:")), steppers(m_retouchStrength, [this](int dir) {
             m_retouchStrength->setValue(m_retouchStrength->value() + dir);
         })});

    m_protectDetail = toggle(tr("Proteger detalles"),
                             tr("Enfoca con suavidad: los bordes se marcan sin halos ni ruido"),
                             {"view-preview", "zoom-in"});
    connect(m_protectDetail, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.protectDetail = on; }); });
    add(QStringLiteral("protectDetail"), Tool::OptProtectDetail, Brush, {m_protectDetail});

    // Tomar de la capa o de la imagen (Quitar, Parche, los pinceles correctores, Selección de objetos).
    m_retouchSampling = new ChoiceButton(tr("Toma de muestras"), parent);
    m_retouchSampling->addChoice(Icons::theme({"sample-image", "image-x-generic"}), tr("Imagen"), 1);
    m_retouchSampling->addChoice(Icons::theme({"sample-layer", "view-list-details"}), tr("Capa"), 0);
    m_retouchSampling->setShowText(true);
    m_retouchSampling->onChosen = [update](int v) { update([v](ToolSettings& s) { s.retouchSampleImage = v == 1; }); };
    add(QStringLiteral("retouchSampling"), Tool::OptRetouchSampling, Sampling, {label(tr("Toma de muestras:")), m_retouchSampling});

    // --- Opciones -----------------------------------------------------------
    m_smoothing = new ChoiceButton(tr("Trayectoria"), parent);
    m_smoothing->addChoice(Icons::smoothing(false), tr("Trayectoria no suavizada"), 0,
                           tr("El trazo de pincel utilizará los datos brutos que provienen del dispositivo de entrada."));
    m_smoothing->addChoice(Icons::smoothing(true), tr("Trayectoria suavizada"), 1,
                           tr("El trazo del pincel se suavizará utilizando una curva segmentaria Catmull-Rom centrípeta."));
    m_smoothing->onChosen = [update](int v) { update([v](ToolSettings& s) { s.smoothing = v == 1; }); };
    add(QStringLiteral("smoothing"), Tool::OptSmoothing, Options, {m_smoothing});

    m_pressure = new QToolButton(parent);
    // Como paint.js: el pincel sin presión o con ella (marcado).
    m_pressure->setIcon(Icons::png(QStringLiteral("tool_config_strip_brush_enable_pressure_sensitivity_false"),
                                   QStringLiteral("tool_config_strip_brush_enable_pressure_sensitivity_true")));
    m_pressure->setToolTip(tr("La presión del lápiz de la tableta controla el tamaño del pincel"));
    m_pressure->setCheckable(true);
    m_pressure->setAutoRaise(true);
    connect(m_pressure, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.pressure = on; }); });
    add(QStringLiteral("pressure"), Tool::OptPressure, Options, {m_pressure});
    add(QStringLiteral("advanced"), Tool::OptPressure, Options, {new AdvancedBrushButton(parent)});

    // Simetría (como Ibis Paint): espejo a izquierda y derecha, arriba y abajo, las dos, o radial.
    m_symmetry = new ChoiceButton(tr("Simetría"), parent);
    m_symmetry->addChoice(symmetryIcon(0), tr("Sin simetría"), 0);
    m_symmetry->addChoice(symmetryIcon(1), tr("Espejo a izquierda y derecha"), 1,
                          tr("Lo que se pinta a un lado del centro de la imagen sale reflejado al otro."));
    m_symmetry->addChoice(symmetryIcon(2), tr("Espejo arriba y abajo"), 2);
    m_symmetry->addChoice(symmetryIcon(3), tr("Espejo en cuatro"), 3, tr("A izquierda y derecha y arriba y abajo a la vez."));
    for (int n : {4, 6, 8, 12})
        m_symmetry->addChoice(symmetryIcon(100 + n), tr("Radial de %1").arg(n), 100 + n,
                              tr("%1 copias girando alrededor del centro de la imagen (como un caleidoscopio o una mandala).").arg(n));
    m_symmetry->onChosen = [update](int v) {
        update([v](ToolSettings& s) {
            s.symmetry = v >= 100 ? 4 : v;
            if (v >= 100)
                s.symmetryCount = v - 100;
        });
    };
    // Formas rápidas (como QuickShape de Procreate).
    m_quickShape = new QToolButton(parent);
    m_quickShape->setIcon(Icons::theme({"draw-geometry", "shapes", "draw-polygon", "draw-circle"}));
    m_quickShape->setToolTip(tr("Formas rápidas: al acabar un trazo, deja el puntero quieto un momento y la línea, el círculo, la "
                                "elipse, el rectángulo o el polígono que dibujaste se vuelve perfecto"));
    m_quickShape->setCheckable(true);
    m_quickShape->setAutoRaise(true);
    connect(m_quickShape, &QToolButton::toggled, this, [update](bool on) { update([on](ToolSettings& s) { s.quickShape = on; }); });
    add(QStringLiteral("symmetry"), Tool::OptSymmetry, Options, {m_symmetry, m_quickShape});

    m_antialias = new ChoiceButton(tr("Suavizado"), parent);
    m_antialias->addChoice(Icons::antialias(true), tr("Suavizado activado"), 1);
    m_antialias->addChoice(Icons::antialias(false), tr("Suavizado desactivado"), 0);
    m_antialias->onChosen = [update](int v) { update([v](ToolSettings& s) { s.antialias = v == 1; }); };
    add(QStringLiteral("aa"), Tool::OptAntialias, Options, {m_antialias});

    m_accumulate = new ChoiceButton(tr("Acumulación del relleno"), parent);
    m_accumulate->addChoice(Icons::fillAccumulate(true), tr("Acumular rellenos"), 1);
    m_accumulate->addChoice(Icons::fillAccumulate(false), tr("No acumular rellenos"), 0);
    m_accumulate->onChosen = [update](int v) { update([v](ToolSettings& s) { s.fillAccumulate = v == 1; }); };
    add(QStringLiteral("accumulate"), Tool::OptFillAccumulate, Options, {m_accumulate});

    m_blend = new ChoiceButton(tr("Modo de fusión"), parent);
    for (BlendMode m : toolBlendModes())
        m_blend->addChoice(Icons::blendMode(), blendModeToolName(m), int(m));
    m_blend->setShowText(true);
    m_blend->onChosen = [update](int v) { update([v](ToolSettings& s) { s.blend = BlendMode(v); }); };
    add(QStringLiteral("blend"), Tool::OptBlend, Options, {m_blend});

    m_selectionQuality = new ChoiceButton(tr("Calidad de selección"), parent);
    m_selectionQuality->addChoice(Icons::selectionQuality(false), tr("Calidad de selección pixelada"), 0);
    m_selectionQuality->addChoice(Icons::selectionQuality(true), tr("Calidad de selección con antidentado"), 1);
    m_selectionQuality->onChosen = [update](int v) { update([v](ToolSettings& s) { s.selectionAntialias = v == 1; }); };
    add(QStringLiteral("selQuality"), Tool::OptSelectionQuality, Options, {m_selectionQuality});

    // Mover selección tiene su propia calidad: píxel a píxel por defecto.
    m_moveQuality = new ChoiceButton(tr("Calidad de selección"), parent);
    m_moveQuality->addChoice(Icons::selectionQuality(false), tr("Calidad de selección pixelada"), 0,
                             tr("La selección se mueve, escala y gira píxel a píxel, sin bordes suaves."));
    m_moveQuality->addChoice(Icons::selectionQuality(true), tr("Calidad de selección con antidentado"), 1,
                             tr("Los bordes de la selección quedan suavizados al escalarla o girarla."));
    m_moveQuality->onChosen = [update](int v) { update([v](ToolSettings& s) { s.moveSelectionAntialias = v == 1; }); };
    add(QStringLiteral("moveQuality"), Tool::OptMoveSelectionQuality, Options, {m_moveQuality});

    connect(model, &ToolSettingsModel::changed, this, &ToolOptionsEditor::sync);
    sync();
}

void ToolOptionsEditor::setAntialiasPopup(int style)
{
    m_antialias->setPopupStyle(style == 1   ? ChoiceButton::PopupStyle::Menu
                               : style == 2 ? ChoiceButton::PopupStyle::Toggle
                                            : ChoiceButton::PopupStyle::Window);
    // «Avanzado…» del pincel, igual: con la ventana se queda abierto mientras se dibuja (antes era
    // siempre un menú, que se cerraba al volver al lienzo aunque se eligiera la ventana).
    if (m_parent)
        for (AdvancedBrushButton* b : m_parent->findChildren<AdvancedBrushButton*>())
            b->setPopupStyle(style);
}

void ToolOptionsEditor::sync()
{
    const ToolSettings& s = m_model->tools();
    auto setNumber = [](QComboBox* c, double v, int decimals) {
        const QString text = numberText(v, decimals);
        // Solo se respeta lo que se está escribiendo (tras un doble clic): con un clic el campo
        // se queda con el foco, y los botones − y + también tienen que cambiar el número.
        const auto* click = c->findChild<ComboClickToOpen*>();
        if ((click && click->isEditing()) || c->currentText() == text)
            return;
        const QSignalBlocker b(c);
        c->setEditText(text);
    };
    setNumber(m_size, s.brushSize, 0);
    setNumber(m_cornerRadius, s.cornerRadius, 0);
    setNumber(m_fontSize, s.fontSize, 1);
    {
        const QSignalBlocker b1(m_hardness), b2(m_tolerance), b3(m_spacing), b5(m_fixedWidth), b6(m_fixedHeight);
        m_hardness->setValue(s.hardness);
        m_spacing->setValue(s.spacing);
        m_tolerance->setValue(s.tolerance);
        m_fixedWidth->setValue(s.fixedWidth);
        m_fixedHeight->setValue(s.fixedHeight);
    }
    {
        const QSignalBlocker b1(m_pressure), b2(m_bold), b3(m_italic), b4(m_underline), b5(m_strikeout), b6(m_zalgo), b7(m_quickShape);
        m_pressure->setChecked(s.pressure);
        m_quickShape->setChecked(s.quickShape);
        m_bold->setChecked(s.bold);
        m_italic->setChecked(s.italic);
        m_underline->setChecked(s.underline);
        m_strikeout->setChecked(s.strikeout);
        m_zalgo->setChecked(s.zalgo);
        for (QAction* a : m_zalgoTypes->actions())
            a->setChecked(a->data().toInt() == s.zalgoType);
    }
    m_smoothing->setCurrent(s.smoothing ? 1 : 0);
    m_symmetry->setCurrent(s.symmetry == 4 ? 100 + s.symmetryCount : s.symmetry);
    int shapeChoice = int(s.shape);
    if (s.shape == ShapeType::Custom) {
        const QList<CustomShapes::Shape>& custom = CustomShapes::all();
        for (int i = 0; i < int(custom.size()); ++i)
            if (custom[i].file == s.customShape)
                shapeChoice = kCustomShapeBase + i;
    }
    m_shape->setCurrent(shapeChoice);
    m_shapeStyle->setCurrent(int(s.shapeStyle));
    m_startCap->setCurrent(int(s.startCap));
    m_endCap->setCurrent(int(s.endCap));
    m_dash->setCurrent(int(s.dash));
    m_gradientMode->setCurrent(s.gradientTransparency ? 1 : 0);
    m_gradientRepeat->setCurrent(int(s.gradientRepeat));
    m_flood->setCurrent(s.floodGlobal ? 1 : 0);
    m_toleranceAlpha->setCurrent(s.toleranceStraight ? 1 : 0);
    m_antialias->setCurrent(s.antialias ? 1 : 0);
    m_accumulate->setCurrent(s.fillAccumulate ? 1 : 0);
    m_selectionQuality->setCurrent(s.selectionAntialias ? 1 : 0);
    m_moveQuality->setCurrent(s.moveSelectionAntialias ? 1 : 0);
    m_gamma->setCurrent(s.moveGamma ? 1 : 0);
    m_fontMetric->setCurrent(int(s.fontMetric));
    m_fill->setCurrent(s.fill);
    m_rectMode->setCurrent(int(s.rectMode));
    m_afterSelect->setCurrent(int(s.afterSelect));
    m_blend->setCurrent(int(s.blend));
    m_pickerSize->setCurrent(s.pickerSize);
    m_pickerAfter->setCurrent(int(s.pickerAfter));
    m_interpolation->setCurrent(int(s.moveInterpolation));
    m_moveWarp->setCurrent(s.moveWarp ? 1 : s.move3d ? 2 : 0);
    {
        const QSignalBlocker block(m_moveSnap);
        m_moveSnap->setChecked(s.moveSnap);
    }
    m_textRendering->setCurrent(int(s.textRendering));
    m_sampling->setCurrent(s.sampleImage ? 1 : 0);
    m_pickerSampling->setCurrent(s.pickerSampleImage ? 1 : 0);
    {
        const QSignalBlocker b2(m_magneticContrast), b3(m_magneticFrequency), b4(m_patchStructure), b5(m_patchColor);
        setNumber(m_magneticWidth, s.magneticWidth, 0);
        m_magneticContrast->setValue(s.magneticContrast);
        m_magneticFrequency->setValue(s.magneticFrequency);
        m_patchStructure->setValue(s.patchStructure);
        m_patchColor->setValue(s.patchColor);
    }
    m_objectFinder->setCurrent(s.objectFinder ? 1 : 0);
    m_retouchSampling->setCurrent(s.retouchSampleImage ? 1 : 0);
    m_removeEach->setCurrent(s.removeEachStroke ? 1 : 0);
    m_patchMode->setCurrent(s.patchMode);
    m_patchSource->setCurrent(s.patchDestination ? 1 : 0);
    m_healAligned->setCurrent(s.healAligned ? 1 : 0);
    m_spotType->setCurrent(s.spotType);
    m_toneRange->setCurrent(s.toneRange);
    {
        const QSignalBlocker b1(m_exposure), b2(m_protectTones), b3(m_retouchStrength), b4(m_protectDetail);
        m_exposure->setValue(s.exposure);
        m_protectTones->setChecked(s.protectTones);
        m_retouchStrength->setValue(s.retouchStrength);
        m_protectDetail->setChecked(s.protectDetail);
    }
    if (!s.fontFamily.isEmpty() && m_font->currentFont().family() != s.fontFamily && !m_font->isEditingName()) {
        const QSignalBlocker b(m_font);
        m_font->setCurrentFont(QFont(s.fontFamily));
    }
    m_fixedWidthUnit->setText(s.rectMode == RectSelectMode::FixedSize ? tr("px") : QString());
    m_fixedHeightUnit->setText(s.rectMode == RectSelectMode::FixedSize ? tr("px") : QString());
    for (auto [group, id] : {std::pair{m_gradientTypes, int(s.gradient)}, std::pair{m_align, int(s.textAlign)},
                             std::pair{m_selectionModes, int(s.selectionMode)}, std::pair{m_curves, int(s.curveType)},
                             std::pair{m_recolorSampling, int(s.recolorSampling)}})
        if (QAbstractButton* b = group->button(id))
            b->setChecked(true);
}

// ---------------------------------------------------------------------------

QStringList ToolOptionsBar::order(ToolId id)
{
    // El orden de la barra de Paint.NET 5.
    auto list = [](const char* text) { return QString::fromLatin1(text).split(QLatin1Char(' '), Qt::SkipEmptyParts); };
    switch (id) {
    case ToolId::RectSelect: return list("selMode | rectMode rectSize | afterSelect | selQuality");
    case ToolId::EllipseSelect:
    case ToolId::LassoSelect: return list("selMode | afterSelect | selQuality");
    case ToolId::MagicWand:
        return list("selMode | flood | tolerance tolAlpha | sampling | afterSelect | selQuality");
    case ToolId::MoveSelected: return list("interp | gamma selQuality");
    case ToolId::MoveSelection: return list("selQuality");
    case ToolId::PaintBucket: return list("flood | fill | tolerance tolAlpha | sampling | aa accumulate blend selQuality");
    case ToolId::Gradient: return list("gradient.types | gradient.mode gradient.repeat | aa blend selQuality");
    case ToolId::Paintbrush: return list("size hardness spacing fill | smoothing pressure advanced aa blend selQuality");
    case ToolId::Eraser: return list("size hardness spacing fill | smoothing pressure advanced aa selQuality");
    case ToolId::Pencil: return list("blend selQuality");
    case ToolId::ColorPicker: return list("picker.sampling | picker.after | selQuality");
    case ToolId::CloneStamp: return list("size hardness spacing | smoothing pressure advanced aa blend selQuality");
    case ToolId::Recolor:
        return list("size hardness spacing tolerance tolAlpha | recolor | smoothing pressure aa selQuality");
    case ToolId::Text: return list("text.font | text.style | text.align | aa blend selQuality");
    case ToolId::Line: return list("curve | size | style | fill | aa blend selQuality");
    case ToolId::Shapes: return list("shape shapeStyle corner | size | style | fill | aa blend selQuality");
    // Las de PhotoCraft.
    case ToolId::MagneticLasso: return list("selMode | magnetic | afterSelect | selQuality");
    case ToolId::ObjectSelection: return list("selMode | objectFinder | retouchSampling | afterSelect | selQuality");
    case ToolId::Remove: return list("size hardness spacing | removeEach | retouchSampling | smoothing pressure aa");
    case ToolId::Patch: return list("selMode | patch patch.src patch.ca | retouchSampling | selQuality");
    case ToolId::HealingBrush:
        return list("size hardness spacing | healAligned | retouchSampling | smoothing pressure aa blend selQuality");
    case ToolId::SpotHealing: return list("size hardness spacing | spotType | retouchSampling | smoothing pressure aa selQuality");
    case ToolId::Blur: return list("size hardness spacing | retouchStrength | smoothing pressure aa selQuality");
    case ToolId::Sharpen: return list("size hardness spacing | retouchStrength protectDetail | smoothing pressure aa selQuality");
    case ToolId::Dodge:
    case ToolId::Burn: return list("size hardness spacing | toneRange exposure protectTones | smoothing pressure aa selQuality");
    default: break;
    }
    return {};
}

ToolOptionsBar::ToolOptionsBar(ToolManager* manager, QWidget* parent)
    : QToolBar(tr("Opciones de herramienta"), parent)
    , m_manager(manager)
{
    setObjectName(QStringLiteral("ToolOptionsBar"));
    setIconSize(QSize(16, 16));
    setMovable(false);

    // Selector de herramienta con menú desplegable.
    auto* toolLabel = new QLabel(tr("Herramienta:"), this);
    toolLabel->setContentsMargins(4, 0, 2, 0);
    addWidget(toolLabel);
    m_toolButton = new QToolButton(this);
    m_toolButton->setPopupMode(QToolButton::InstantPopup);
    m_toolButton->setAutoRaise(true);
    auto* menu = new QMenu(m_toolButton);
    for (Tool* t : manager->tools()) {
        QAction* a = menu->addAction(t->icon(), t->name());
        a->setShortcut(t->shortcut());
        a->setShortcutVisibleInContextMenu(true);
        a->setShortcutContext(Qt::WidgetShortcut);
        a->setVisible(manager->isAvailable(t));
        connect(a, &QAction::triggered, this, [manager, t] { manager->select(t->id()); });
        m_toolActions.append({t, a});
    }
    connect(manager, &ToolManager::availabilityChanged, this, [this, manager] {
        for (const auto& [t, a] : std::as_const(m_toolActions))
            a->setVisible(manager->isAvailable(t));
    });
    m_toolButton->setMenu(menu);
    addWidget(m_toolButton);

    m_editor = new ToolOptionsEditor(new AppToolSettings(this), this);
    // Seleccionar sujeto lo hace la herramienta Selección de objetos.
    m_editor->onSelectSubject = [manager] {
        if (auto* t = qobject_cast<ObjectSelectionTool*>(manager->tool(ToolId::ObjectSelection)))
            t->selectSubject();
    };
    for (const ToolOptionsEditor::Group& g : m_editor->groups()) {
        BarGroup bg;
        bg.key = g.key;
        bg.separator = addSeparator();
        for (const ToolOptionsEditor::Item& item : g.items)
            bg.items.append({addWidget(item.widget), item.mask});
        m_groups.append(bg);
    }

    // Acabado (formas, texto, rellenos editables...), como en Paint.NET.
    auto* finish = new QToolButton(this);
    finish->setIcon(Icons::theme({"dialog-ok-apply", "dialog-ok"}));
    finish->setText(tr("Acabado"));
    finish->setToolTip(tr("Aplicar lo que se está editando (Intro)"));
    finish->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    finish->setAutoRaise(true);
    connect(finish, &QToolButton::clicked, this, [this] {
        if (m_manager->current())
            m_manager->current()->finish();
    });
    m_finishSeparator = addSeparator();
    m_finish = addWidget(finish);

    // Altura fija: así el lienzo no salta al cambiar de herramienta.
    fitHeight();
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] { QTimer::singleShot(0, this, &ToolOptionsBar::fitHeight); });

    connect(manager, &ToolManager::toolChanged, this, &ToolOptionsBar::onToolChanged);
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, &ToolOptionsBar::updateDependent);
    if (manager->current())
        onToolChanged(manager->current());
}

void ToolOptionsBar::setAntialiasPopup(int style)
{
    m_editor->setAntialiasPopup(style);
}

void ToolOptionsBar::fitHeight()
{
    ensurePolished();
    int tallest = 0;
    for (QAction* a : actions())
        if (QWidget* w = widgetForAction(a)) {
            w->ensurePolished();
            tallest = std::max(tallest, w->sizeHint().height());
        }
    // (Como la de Paint.NET: los campos con un píxel de aire arriba y abajo; antes eran 6 y la fila
    // quedaba bastante más alta que la suya.)
    setFixedHeight(tallest + 2 * (contentsMargins().top() + layout()->contentsMargins().top()) + 2);
}

void ToolOptionsBar::onToolChanged(Tool* tool)
{
    m_toolButton->setIcon(tool->icon());
    m_toolButton->setToolTip(tool->name());
    const quint64 opts = tool->options();

    // Orden de Paint.NET para esta herramienta; los grupos que no figuran (o todos, si no hay
    // orden) van detrás con su separador.
    QStringList tokens = order(tool->id());
    for (const BarGroup& g : std::as_const(m_groups))
        if (!tokens.contains(g.key))
            tokens << QStringLiteral("|") << g.key;

    for (BarGroup& g : m_groups) {
        g.shown = false;
        g.separator->setVisible(false);
        for (const Shown& s : std::as_const(g.items))
            s.action->setVisible(false);
    }
    bool pendingSeparator = true;
    for (const QString& token : std::as_const(tokens)) {
        if (token == QLatin1String("|")) {
            pendingSeparator = true;
            continue;
        }
        auto it = std::find_if(m_groups.begin(), m_groups.end(), [&](const BarGroup& g) { return g.key == token; });
        if (it == m_groups.end())
            continue;
        QList<QAction*> visible;
        for (const Shown& s : std::as_const(it->items))
            if (opts & s.mask)
                visible << s.action;
        if (visible.isEmpty())
            continue;
        it->shown = true;
        it->separatorWanted = pendingSeparator;
        insertAction(nullptr, it->separator);
        it->separator->setVisible(pendingSeparator);
        pendingSeparator = false;
        for (const Shown& s : std::as_const(it->items)) {
            insertAction(nullptr, s.action);
            s.action->setVisible(opts & s.mask);
        }
    }
    insertAction(nullptr, m_finishSeparator);
    insertAction(nullptr, m_finish);
    m_finishSeparator->setVisible(opts & Tool::OptFinish);
    m_finish->setVisible(opts & Tool::OptFinish);
    updateDependent();
}

void ToolOptionsBar::updateDependent()
{
    // Grupos que dependen de otra opción (sin mover nada de sitio: así no se interrumpe un
    // arrastre en curso en otro control).
    const ToolSettings& s = AppState::instance()->tools();
    const quint64 opts = m_manager->current() ? m_manager->current()->options() : 0;
    for (const BarGroup& g : std::as_const(m_groups)) {
        if (!g.shown)
            continue;
        const bool applies = ToolOptionsEditor::groupApplies(g.key, s);
        for (const Shown& item : g.items)
            item.action->setVisible(applies && (opts & item.mask));
        g.separator->setVisible(applies && g.separatorWanted);
    }
}

// ---------------------------------------------------------------------------

namespace {

// Una raya entre grupos, como los separadores de la barra.
QWidget* flowSeparator(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Sunken);
    line->setFixedSize(6, 18);
    return line;
}

} // namespace

ToolOptionsFlow::ToolOptionsFlow(ToolManager* manager, QWidget* parent)
    : QWidget(parent)
    , m_manager(manager)
{
    setObjectName(QStringLiteral("ToolOptionsFlow"));
    m_flow = new FlowLayout(this, 2, 2);
    m_flow->setCenterLines(true);
    m_flow->setContentsMargins(2, 2, 2, 3);

    // «Herramienta:» con el selector de herramienta (los textos son los de la barra).
    m_toolBox = new QWidget(this);
    auto* toolLayout = new QHBoxLayout(m_toolBox);
    toolLayout->setContentsMargins(0, 0, 0, 0);
    toolLayout->setSpacing(0);
    auto* toolLabel = new QLabel(ToolOptionsBar::tr("Herramienta:"), m_toolBox);
    toolLabel->setContentsMargins(4, 0, 2, 0);
    toolLayout->addWidget(toolLabel);
    m_toolButton = new QToolButton(m_toolBox);
    m_toolButton->setPopupMode(QToolButton::InstantPopup);
    m_toolButton->setAutoRaise(true);
    m_toolButton->setIconSize(QSize(16, 16));
    auto* menu = new QMenu(m_toolButton);
    for (Tool* t : manager->tools()) {
        QAction* a = menu->addAction(t->icon(), t->name());
        a->setVisible(manager->isAvailable(t));
        connect(a, &QAction::triggered, this, [manager, t] { manager->select(t->id()); });
        m_toolActions.append({t, a});
    }
    connect(manager, &ToolManager::availabilityChanged, this, [this, manager] {
        for (const auto& [t, a] : std::as_const(m_toolActions))
            a->setVisible(manager->isAvailable(t));
    });
    m_toolButton->setMenu(menu);
    toolLayout->addWidget(m_toolButton);

    m_editor = new ToolOptionsEditor(new AppToolSettings(this), this);
    m_editor->onSelectSubject = [manager] {
        if (auto* t = qobject_cast<ObjectSelectionTool*>(manager->tool(ToolId::ObjectSelection)))
            t->selectSubject();
    };
    for (const ToolOptionsEditor::Group& g : m_editor->groups()) {
        FlowGroup fg;
        fg.key = g.key;
        fg.separator = flowSeparator(this);
        // Cada etiqueta, en una caja con el control que la sigue.
        const ToolOptionsEditor::Item* pending = nullptr;
        for (const ToolOptionsEditor::Item& item : g.items) {
            if (qobject_cast<QLabel*>(item.widget) && !pending) {
                pending = &item;
                continue;
            }
            Unit unit;
            if (pending) {
                unit.box = new QWidget(this);
                auto* box = new QHBoxLayout(unit.box);
                box->setContentsMargins(0, 0, 0, 0);
                box->setSpacing(2);
                pending->widget->setParent(unit.box);
                item.widget->setParent(unit.box);
                box->addWidget(pending->widget);
                box->addWidget(item.widget);
                unit.parts = {{pending->widget, pending->mask}, {item.widget, item.mask}};
                pending = nullptr;
            } else {
                unit.box = item.widget;
                unit.parts = {{item.widget, item.mask}};
            }
            fg.units.append(unit);
        }
        if (pending)
            fg.units.append({pending->widget, {{pending->widget, pending->mask}}});
        m_groups.append(fg);
    }

    auto* finish = new QToolButton(this);
    finish->setIcon(Icons::theme({"dialog-ok-apply", "dialog-ok"}));
    finish->setText(ToolOptionsBar::tr("Acabado"));
    finish->setToolTip(ToolOptionsBar::tr("Aplicar lo que se está editando (Intro)"));
    finish->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    finish->setAutoRaise(true);
    connect(finish, &QToolButton::clicked, this, [this] {
        if (m_manager->current())
            m_manager->current()->finish();
    });
    m_finishSeparator = flowSeparator(this);
    m_finish = finish;

    connect(manager, &ToolManager::toolChanged, this, &ToolOptionsFlow::onToolChanged);
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, &ToolOptionsFlow::updateDependent);
    if (manager->current())
        onToolChanged(manager->current());
}

void ToolOptionsFlow::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    // (Con el tema azul, el color con el que acaba el degradado de la fila de arriba.)
    p.fillRect(rect(), Theme::active().blue ? QColor(0xeb, 0xf1, 0xf9) : Theme::active().toolBar);
    p.setPen(palette().color(QPalette::Mid));
    p.drawLine(0, height() - 1, width(), height() - 1);
}

void ToolOptionsFlow::setAntialiasPopup(int style)
{
    m_editor->setAntialiasPopup(style);
}

void ToolOptionsFlow::onToolChanged(Tool* tool)
{
    m_toolButton->setIcon(tool->icon());
    m_toolButton->setToolTip(tool->name());
    const quint64 opts = tool->options();
    // En el orden de la barra (ToolOptionsBar::onToolChanged): los grupos se vuelven a poner en el
    // diseño en ese orden; los que no van, escondidos.
    QStringList tokens = ToolOptionsBar::order(tool->id());
    for (const FlowGroup& g : std::as_const(m_groups))
        if (!tokens.contains(g.key))
            tokens << QStringLiteral("|") << g.key;
    while (QLayoutItem* item = m_flow->takeAt(0))
        delete item;
    m_flow->addWidget(m_toolBox);
    for (FlowGroup& g : m_groups) {
        g.shown = false;
        g.separator->hide();
        for (const Unit& u : std::as_const(g.units))
            u.box->hide();
    }
    bool pendingSeparator = true;
    for (const QString& token : std::as_const(tokens)) {
        if (token == QLatin1String("|")) {
            pendingSeparator = true;
            continue;
        }
        auto it = std::find_if(m_groups.begin(), m_groups.end(), [&](const FlowGroup& g) { return g.key == token; });
        if (it == m_groups.end() || it->shown)
            continue;
        bool any = false;
        for (const Unit& u : std::as_const(it->units))
            for (const Part& part : u.parts)
                any = any || (opts & part.mask);
        if (!any)
            continue;
        it->shown = true;
        it->separatorWanted = pendingSeparator;
        pendingSeparator = false;
        m_flow->addWidget(it->separator);
        for (const Unit& u : std::as_const(it->units))
            m_flow->addWidget(u.box);
    }
    m_flow->addWidget(m_finishSeparator);
    m_flow->addWidget(m_finish);
    m_finishSeparator->setVisible(opts & Tool::OptFinish);
    m_finish->setVisible(opts & Tool::OptFinish);
    updateDependent();
}

void ToolOptionsFlow::updateDependent()
{
    const ToolSettings& s = AppState::instance()->tools();
    const quint64 opts = m_manager->current() ? m_manager->current()->options() : 0;
    for (const FlowGroup& g : std::as_const(m_groups)) {
        if (!g.shown)
            continue;
        const bool applies = ToolOptionsEditor::groupApplies(g.key, s);
        for (const Unit& u : std::as_const(g.units)) {
            bool any = false;
            for (const Part& part : u.parts) {
                const bool on = applies && (opts & part.mask);
                if (part.widget != u.box)
                    part.widget->setVisible(on);
                any = any || on;
            }
            u.box->setVisible(any);
        }
        g.separator->setVisible(applies && g.separatorWanted);
    }
    m_flow->invalidate();
    updateGeometry();
}

ToolOptionsPanel::ToolOptionsPanel(ToolSettingsModel* model, QWidget* parent)
    : QWidget(parent)
{
    // Todas las opciones agrupadas como en Configuración > Herramientas de Paint.NET.
    auto* editor = new ToolOptionsEditor(model, this);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    const QStringList names = ToolOptionsEditor::sectionNames();
    QList<FlowLayout*> flows;
    for (const QString& name : names) {
        auto* header = new QWidget(this);
        auto* hl = new QHBoxLayout(header);
        hl->setContentsMargins(0, 8, 0, 0);
        auto* title = new QLabel(name, header);
        auto* line = new QFrame(header);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        hl->addWidget(title);
        hl->addWidget(line, 1);
        layout->addWidget(header);
        auto* body = new QWidget(this);
        auto* flow = new FlowLayout(body, 6, 4);
        flow->setContentsMargins(8, 2, 0, 0);
        layout->addWidget(body);
        flows.append(flow);
    }
    for (const ToolOptionsEditor::Group& g : editor->groups()) {
        FlowLayout* flow = flows.value(g.section, flows.last());
        QWidget* pendingLabel = nullptr;
        for (const ToolOptionsEditor::Item& item : g.items) {
            if (qobject_cast<QLabel*>(item.widget)) {
                pendingLabel = item.widget;
                continue;
            }
            if (!pendingLabel) {
                item.widget->setParent(this);
                flow->addWidget(item.widget);
                continue;
            }
            auto* box = new QWidget(this);
            auto* bl = new QHBoxLayout(box);
            bl->setContentsMargins(0, 0, 0, 0);
            bl->setSpacing(2);
            pendingLabel->setParent(box);
            item.widget->setParent(box);
            bl->addWidget(pendingLabel);
            bl->addWidget(item.widget);
            flow->addWidget(box);
            pendingLabel = nullptr;
        }
    }
    layout->addStretch();
}

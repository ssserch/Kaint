#include "app/dialogs/EffectDialog.h"
#include "app/dialogs/ProgressDialog.h"

#include "core/Parallel.h"

#include "app/Icons.h"
#include "app/Theme.h"
#include "app/dialogs/DialogButtons.h"
#include "app/widgets/CurvesEditor.h"
#include "app/widgets/EffectControls.h"
#include "core/Raster.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSet>
#include <QShortcut>
#include <QSlider>
#include <QStyleOption>
#include <QTabWidget>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector3D>

#include <array>
#include <cmath>
#include <memory>

namespace {

// Título de un parámetro. Paint.NET 5 solo pone la línea al lado en los selectores de ángulo y
// de color.
QWidget* header(const QString& text, QWidget* parent, bool line = true)
{
    auto* w = new QWidget(parent);
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 6, 0, 0);
    l->addWidget(new QLabel(text, w));
    if (line) {
        auto* rule = new QFrame(w);
        rule->setFrameShape(QFrame::HLine);
        rule->setFrameShadow(QFrame::Sunken);
        l->addWidget(rule, 1);
    } else {
        l->addStretch(1);
    }
    return w;
}

// Deslizador con el riel pintado con un degradado, como los de Matiz y saturación de Paint.NET:
// el riel lleva los colores (el matiz, la saturación, la claridad) y el estilo dibuja solo el
// tirador encima.
class GradientSlider : public QSlider {
public:
    // 'fade': como la Saturación de Paint.NET, los colores de Matiz y, encima, un blanco grisáceo que
    // se desvanece de la izquierda (sin saturación) hacia el centro (la saturación de la imagen).
    GradientSlider(const QList<QColor>& colors, QWidget* parent, bool fade = false)
        : QSlider(Qt::Horizontal, parent)
        , m_colors(colors)
        , m_fade(fade)
    {
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        const QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
        const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
        constexpr int kTrack = 6;
        const QRect track(groove.left() + 2, handle.top() + (handle.height() - kTrack) / 2, groove.width() - 4, kTrack);
        // Los colores van de donde queda el centro del tirador en el mínimo a donde queda en el
        // máximo: el color bajo el tirador es el del valor.
        const qreal half = handle.width() / 2.0;
        QLinearGradient g(QPointF(groove.left() + half, 0), QPointF(groove.right() + 1 - half, 0));
        for (int i = 0; i < m_colors.size(); ++i)
            g.setColorAt(m_colors.size() > 1 ? double(i) / (m_colors.size() - 1) : 0, m_colors[i]);
        const QColor border = palette().color(QPalette::Mid);
        p.save();
        if (!isEnabled())
            p.setOpacity(0.4);
        p.fillRect(track, border);
        p.fillRect(track.adjusted(1, 1, -1, -1), g);
        if (m_fade) {
            QLinearGradient white(QPointF(groove.left() + half, 0), QPointF(groove.right() + 1 - half, 0));
            white.setColorAt(0, QColor(214, 214, 214, 255));
            white.setColorAt(0.5, QColor(214, 214, 214, 90));
            white.setColorAt(1, QColor(214, 214, 214, 0));
            p.fillRect(track.adjusted(1, 1, -1, -1), white);
        }
        p.restore();
        opt.subControls = QStyle::SC_SliderHandle;
        style()->drawComplexControl(QStyle::CC_Slider, &opt, &p, this);
    }

private:
    QList<QColor> m_colors;
    bool m_fade = false;
};

// La flecha azul de volver de los botones de restablecer de Paint.NET (dibujada: la del tema de
// iconos no se parecía).
QIcon resetArrow()
{
    QIcon icon;
    for (qreal dpr : {1.0, 1.5, 2.0}) {
        for (const auto& [mode, color] : {std::pair{QIcon::Normal, QColor(0x1f, 0x6f, 0xc5)}, std::pair{QIcon::Disabled, QColor(0x9a, 0x9a, 0x9a)}}) {
            QPixmap pm(QSize(16, 16) * dpr);
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            QPainterPath arc;
            arc.moveTo(5, 12.5);
            arc.cubicTo(9.5, 13.5, 13, 11, 13, 8);
            arc.cubicTo(13, 5, 10.5, 3.5, 8, 3.5);
            arc.lineTo(5.5, 3.5);
            p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(arc);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawPolygon(QPolygonF{QPointF(2.2, 3.5), QPointF(6.2, 0.6), QPointF(6.2, 6.4)});
            p.end();
            icon.addPixmap(pm, mode);
        }
    }
    return icon;
}

QToolButton* resetButton(QWidget* parent)
{
    auto* b = new QToolButton(parent);
    // Con el aspecto de Paint.NET, su botón: un cuadrado blanco con la flecha azul (la hoja de
    // estilo le da el marco por el nombre).
    b->setObjectName(QStringLiteral("EffectReset"));
    b->setIcon(Theme::paintNetLook() ? resetArrow() : Icons::theme({"edit-reset", "edit-undo", "view-refresh"}));
    b->setToolTip(QObject::tr("Restablecer"));
    b->setAutoRaise(!Theme::paintNetLook());
    return b;
}

QDoubleSpinBox* doubleBox(QWidget* parent, double min, double max, int decimals)
{
    auto* d = new QDoubleSpinBox(parent);
    d->setRange(min, max);
    d->setDecimals(decimals);
    d->setSingleStep(decimals > 0 ? std::pow(10.0, -decimals) * 10 : 1);
    d->setMinimumWidth(80);
    return d;
}

// Fila "deslizador + caja numérica + restablecer" para un valor real; 'changed' recibe el
// valor nuevo. Devuelve la caja (para fijar el valor desde fuera).
QDoubleSpinBox* sliderRow(QWidget* parent, QBoxLayout* into, double min, double max, int decimals, double def,
                          double current, const QString& tip, const std::function<void(double)>& changed)
{
    const double scale = std::pow(10.0, decimals);
    auto* row = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setRange(int(std::round(min * scale)), int(std::round(max * scale)));
    slider->setToolTip(tip);
    auto* box = doubleBox(parent, min, max, decimals);
    box->setToolTip(tip);
    box->setValue(current);
    slider->setValue(int(std::round(current * scale)));
    auto* reset = resetButton(parent);
    QObject::connect(slider, &QSlider::valueChanged, box, [box, scale](int v) { box->setValue(v / scale); });
    QObject::connect(box, &QDoubleSpinBox::valueChanged, slider, [slider, scale, changed](double v) {
        const QSignalBlocker b(slider);
        slider->setValue(int(std::round(v * scale)));
        changed(v);
    });
    QObject::connect(reset, &QToolButton::clicked, box, [box, def] { box->setValue(def); });
    row->addWidget(slider, 1);
    row->addWidget(box);
    row->addWidget(reset);
    into->addLayout(row);
    return box;
}

} // namespace

EffectDialog::EffectDialog(const Effect& effect, const ParamValues& initial, const QImage& source, const QRect& roi,
                           QWidget* parent)
    : QDialog(parent)
    , m_values(initial)
    , m_params(effect.params())
{
    setWindowTitle(effect.name());
    setWindowIcon(effect.iconImage().isNull() ? Icons::theme(Icons::effectIcon(effect.id(), effect.iconName()))
                                              : QIcon(QPixmap::fromImage(effect.iconImage())));
    auto* root = new QVBoxLayout(this);

    QImage thumbnail;
    auto thumb = [&] {
        if (thumbnail.isNull() && !source.isNull())
            thumbnail = Raster::thumbnail(source.copy(roi.intersected(source.rect())), QSize(220, 160));
        return thumbnail;
    };

    // Casillas que van en el título de otro parámetro (no se muestran solas).
    QSet<QString> titleChecks;
    for (const EffectParam& p : m_params)
        if (!p.enableKey.isEmpty())
            titleChecks.insert(p.enableKey);
    QTabWidget* tabs = nullptr;
    QHash<QString, QVBoxLayout*> tabPages;
    for (const EffectParam& p : m_params) {
        if (p.tab.isEmpty() || tabPages.contains(p.tab))
            continue;
        if (!tabs) {
            tabs = new QTabWidget(this);
            root->addWidget(tabs, 1);
        }
        auto* page = new QWidget(tabs);
        auto* pageLayout = new QVBoxLayout(page);
        tabs->addTab(page, p.tab);
        tabPages.insert(p.tab, pageLayout);
    }

    for (const EffectParam& p : m_params) {
        const QString key = p.key;
        if (titleChecks.contains(key))
            continue;
        auto* container = new QWidget(this);
        auto* layout = new QVBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        const bool stretch = p.type == EffectParam::Type::Curves || p.type == EffectParam::Type::Levels
                             || p.type == EffectParam::Type::Points || (p.type == EffectParam::Type::Text && p.multiline);
        QVBoxLayout* into = tabPages.value(p.tab, root);
        into->addWidget(container, stretch ? 1 : 0);
        m_containers.insert(key, container);
        bool titled = false;
        if (!p.enableKey.isEmpty()) {
            auto* check = new QCheckBox(p.label, container);
            check->setChecked(m_values.value(p.enableKey).toBool());
            const QString enableKey = p.enableKey;
            connect(check, &QCheckBox::toggled, this, [this, enableKey](bool on) { set(enableKey, on); });
            m_setters.insert(enableKey, [check](const QVariant& v) {
                const QSignalBlocker b(check);
                check->setChecked(v.toBool());
            });
            layout->addWidget(check);
            auto* body = new QWidget(container);
            auto* bodyLayout = new QVBoxLayout(body);
            bodyLayout->setContentsMargins(0, 0, 0, 0);
            layout->addWidget(body);
            m_bodies.insert(key, body);
            layout = bodyLayout;
            titled = true;
        }
        auto title = [&](bool line) {
            if (!titled && !p.label.isEmpty())
                layout->addWidget(header(p.label, this, line));
        };
        auto describe = [&] {
            if (p.description.isEmpty() || p.type == EffectParam::Type::Bool)
                return;
            auto* text = new QLabel(p.description, container);
            text->setWordWrap(true);
            layout->addWidget(text);
        };
        switch (p.type) {
        case EffectParam::Type::Int:
        case EffectParam::Type::Double: {
            const bool isDouble = p.type == EffectParam::Type::Double;
            const double scale = std::pow(10.0, p.decimals);
            title(false);
            describe();
            auto* row = new QHBoxLayout;
            QSlider* slider = p.gradient.isEmpty() ? new QSlider(Qt::Horizontal, this)
                                                   : new GradientSlider(p.gradient, this, p.key == QLatin1String("saturation") && p.gradient.size() > 3);
            slider->setRange(int(std::round(p.min * scale)), int(std::round(p.max * scale)));
            auto* reset = resetButton(this);
            const double current = m_values.value(key, p.def).toDouble();
            QAbstractSpinBox* spin;
            if (isDouble) {
                auto* d = doubleBox(this, p.min, p.max, p.decimals);
                d->setValue(current);
                spin = d;
                connect(d, &QDoubleSpinBox::valueChanged, this, [this, key, slider, scale](double v) {
                    const QSignalBlocker b(slider);
                    slider->setValue(int(std::round(v * scale)));
                    set(key, v);
                });
                connect(slider, &QSlider::valueChanged, d, [d, scale](int v) { d->setValue(v / scale); });
                connect(reset, &QToolButton::clicked, d, [d, def = p.def] { d->setValue(def); });
                m_setters.insert(key, [d, slider, scale](const QVariant& v) {
                    const QSignalBlocker b1(d), b2(slider);
                    d->setValue(v.toDouble());
                    slider->setValue(int(std::round(v.toDouble() * scale)));
                });
            } else {
                auto* i = new QSpinBox(this);
                i->setRange(int(p.min), int(p.max));
                i->setValue(int(current));
                i->setMinimumWidth(80);
                spin = i;
                connect(i, &QSpinBox::valueChanged, this, [this, key, slider](int v) {
                    const QSignalBlocker b(slider);
                    slider->setValue(v);
                    set(key, v);
                });
                connect(slider, &QSlider::valueChanged, i, &QSpinBox::setValue);
                connect(reset, &QToolButton::clicked, i, [i, def = p.def] { i->setValue(int(def)); });
                m_setters.insert(key, [i, slider](const QVariant& v) {
                    const QSignalBlocker b1(i), b2(slider);
                    i->setValue(v.toInt());
                    slider->setValue(v.toInt());
                });
            }
            slider->setValue(int(std::round(current * scale)));
            row->addWidget(slider, 1);
            row->addWidget(spin);
            row->addWidget(reset);
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Bool: {
            if (!p.description.isEmpty())
                title(false);
            auto* check = new QCheckBox(p.description.isEmpty() ? p.label : p.description, this);
            check->setChecked(m_values.value(key).toBool());
            connect(check, &QCheckBox::toggled, this, [this, key](bool on) { set(key, on); });
            m_setters.insert(key, [check](const QVariant& v) {
                const QSignalBlocker b(check);
                check->setChecked(v.toBool());
            });
            layout->addWidget(check);
            break;
        }
        case EffectParam::Type::Choice: {
            auto* row = new QHBoxLayout;
            row->setContentsMargins(0, 6, 0, 0);
            auto* combo = new QComboBox(this);
            combo->addItems(p.choices);
            combo->setCurrentIndex(m_values.value(key).toInt());
            connect(combo, &QComboBox::currentIndexChanged, this, [this, key](int i) { set(key, i); });
            m_setters.insert(key, [combo](const QVariant& v) {
                const QSignalBlocker b(combo);
                combo->setCurrentIndex(v.toInt());
            });
            auto* label = new QLabel(p.label + QLatin1Char(':'), this);
            label->setBuddy(combo);
            row->addWidget(label);
            row->addWidget(combo);
            row->addStretch();
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::RollBall: {
            title(true);
            auto* row = new QHBoxLayout;
            auto* ball = new RollBallControl(p.max, this);
            const QVector3D current = m_values.value(key).value<QVector3D>();
            ball->setValue(current);
            row->addWidget(ball);
            auto* sliders = new QVBoxLayout;
            auto boxes = std::make_shared<std::array<QDoubleSpinBox*, 3>>();
            auto syncing = std::make_shared<bool>(false);
            auto update = [this, key, ball, boxes, syncing] {
                if (*syncing)
                    return;
                const QVector3D v(float((*boxes)[0]->value()), float((*boxes)[1]->value()), float((*boxes)[2]->value()));
                const QSignalBlocker b(ball);
                ball->setValue(v);
                set(key, v);
            };
            (*boxes)[0] = sliderRow(this, sliders, -180, 180, 2, 0, current.x(), tr("Ángulo"), [update](double) { update(); });
            (*boxes)[1] = sliderRow(this, sliders, -180, 180, 2, 0, current.y(), tr("Dirección de la inclinación"),
                                    [update](double) { update(); });
            (*boxes)[2] = sliderRow(this, sliders, -p.max, p.max, 2, 0, current.z(), tr("Inclinación"),
                                    [update](double) { update(); });
            connect(ball, &RollBallControl::valueChanged, this, [this, key, boxes, syncing](const QVector3D& v) {
                *syncing = true;
                for (int i = 0; i < 3; ++i)
                    (*boxes)[size_t(i)]->setValue(v[i]);
                *syncing = false;
                set(key, v);
            });
            m_setters.insert(key, [ball, boxes, syncing](const QVariant& value) {
                const QVector3D v = value.value<QVector3D>();
                *syncing = true;
                for (int i = 0; i < 3; ++i)
                    (*boxes)[size_t(i)]->setValue(v[i]);
                *syncing = false;
                const QSignalBlocker b(ball);
                ball->setValue(v);
            });
            row->addLayout(sliders, 1);
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Seed: {
            describe();
            auto* button = new QPushButton(p.label, this);
            button->setToolTip(tr("Genera otro resultado aleatorio"));
            connect(button, &QPushButton::clicked, this,
                    [this, key] { set(key, int(QRandomGenerator::global()->bounded(256))); });
            auto* row = new QHBoxLayout;
            row->addWidget(button);
            row->addStretch();
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Angle: {
            title(true);
            describe();
            auto* row = new QHBoxLayout;
            auto* chooser = new AngleChooser(p.min, p.max, this);
            auto* d = doubleBox(this, p.min, p.max, p.decimals);
            auto* reset = resetButton(this);
            const double current = m_values.value(key, p.def).toDouble();
            chooser->setValue(current);
            d->setValue(current);
            connect(chooser, &AngleChooser::valueChanged, d, &QDoubleSpinBox::setValue);
            connect(d, &QDoubleSpinBox::valueChanged, this, [this, key, chooser](double v) {
                const QSignalBlocker b(chooser);
                chooser->setValue(v);
                set(key, v);
            });
            connect(reset, &QToolButton::clicked, d, [d, def = p.def] { d->setValue(def); });
            m_setters.insert(key, [chooser, d](const QVariant& v) {
                const QSignalBlocker b1(chooser), b2(d);
                chooser->setValue(v.toDouble());
                d->setValue(v.toDouble());
            });
            row->addWidget(chooser);
            row->addStretch();
            row->addWidget(d);
            row->addWidget(reset);
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Offset: {
            title(false);
            describe();
            auto* pan = new PanControl(this);
            pan->setImage(thumb());
            const QRectF range(QPointF(p.min, p.minY), QPointF(p.max, p.maxY));
            auto toPan = [range](const QPointF& v) {
                return QPointF(range.width() > 0 ? (v.x() - range.left()) / range.width() * 2 - 1 : 0,
                               range.height() > 0 ? (v.y() - range.top()) / range.height() * 2 - 1 : 0);
            };
            auto fromPan = [range](const QPointF& v) {
                return QPointF(range.left() + (v.x() + 1) / 2 * range.width(), range.top() + (v.y() + 1) / 2 * range.height());
            };
            const QPointF current = m_values.value(key).toPointF();
            const QPointF def = p.defaultValue.isValid() ? p.defaultValue.toPointF() : QPointF();
            pan->setValue(toPan(current));
            auto* sliders = new QVBoxLayout;
            auto boxes = std::make_shared<std::array<QDoubleSpinBox*, 2>>();
            auto syncing = std::make_shared<bool>(false);
            auto changed = [this, key, pan, boxes, syncing, toPan] {
                if (*syncing)
                    return;
                const QPointF v((*boxes)[0]->value(), (*boxes)[1]->value());
                const QSignalBlocker b(pan);
                pan->setValue(toPan(v));
                set(key, v);
            };
            (*boxes)[0] = sliderRow(this, sliders, p.min, p.max, p.decimals, def.x(), current.x(), tr("X"),
                                    [changed](double) { changed(); });
            (*boxes)[1] = sliderRow(this, sliders, p.minY, p.maxY, p.decimals, def.y(), current.y(), tr("Y"),
                                    [changed](double) { changed(); });
            sliders->addStretch();
            connect(pan, &PanControl::valueChanged, this, [this, key, boxes, syncing, fromPan](const QPointF& panValue) {
                const QPointF v = fromPan(panValue);
                *syncing = true;
                (*boxes)[0]->setValue(v.x());
                (*boxes)[1]->setValue(v.y());
                *syncing = false;
                set(key, QPointF((*boxes)[0]->value(), (*boxes)[1]->value()));
            });
            m_setters.insert(key, [boxes, syncing, pan, toPan](const QVariant& v) {
                *syncing = true;
                (*boxes)[0]->setValue(v.toPointF().x());
                (*boxes)[1]->setValue(v.toPointF().y());
                *syncing = false;
                const QSignalBlocker b(pan);
                pan->setValue(toPan(v.toPointF()));
            });
            auto* row = new QHBoxLayout;
            row->addWidget(pan);
            row->addLayout(sliders, 1);
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Color: {
            title(true);
            describe();
            if (p.colorInline) {
                // Como en Paint.NET 5.2: el editor entero en el diálogo. Restablecer vuelve al color de
                // fábrica del efecto (o al que tenía al abrirlo, si depende de los colores activos).
                auto* editor = new InlineColorEditor(p.colorAlpha, this);
                editor->setColor(m_values.value(key).value<QColor>());
                const QColor initial = m_values.value(key).value<QColor>();
                QColor def = p.defaultValue.isValid() ? p.defaultValue.value<QColor>() : initial;
                if (!p.defaultValue.isValid() && p.colorDefault == EffectParam::ColorDefault::Black)
                    def = Qt::black;
                else if (!p.defaultValue.isValid() && p.colorDefault == EffectParam::ColorDefault::White)
                    def = Qt::white;
                connect(editor, &InlineColorEditor::colorChanged, this, [this, key](const QColor& c) { set(key, c); });
                connect(editor, &InlineColorEditor::resetRequested, this, [this, key, editor, def] {
                    editor->setColor(def);
                    set(key, editor->color());
                });
                m_setters.insert(key, [editor](const QVariant& v) { editor->setColor(v.value<QColor>()); });
                layout->addWidget(editor);
                break;
            }
            auto* button = new ColorButton(this);
            button->setColor(m_values.value(key).value<QColor>());
            connect(button, &ColorButton::colorChanged, this, [this, key](const QColor& c) { set(key, c); });
            m_setters.insert(key, [button](const QVariant& v) {
                const QSignalBlocker b(button);
                button->setColor(v.value<QColor>());
            });
            auto* row = new QHBoxLayout;
            row->addWidget(button);
            row->addStretch();
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Points: {
            title(true);
            describe();
            const bool pins = p.pointsMode == 1;
            auto* editor = new WarpPointsControl(pins ? WarpPointsControl::Mode::Pins : WarpPointsControl::Mode::Corners, this);
            // Una miniatura más grande que la de los demás controles: los puntos se colocan con precisión.
            if (!source.isNull())
                editor->setImage(Raster::thumbnail(source.copy(roi.intersected(source.rect())), QSize(420, 320)));
            editor->setValue(m_values.value(key).toList());
            connect(editor, &WarpPointsControl::valueChanged, this, [this, key](const QVariantList& v) { set(key, v); });
            m_setters.insert(key, [editor](const QVariant& v) {
                const QSignalBlocker b(editor);
                editor->setValue(v.toList());
            });
            layout->addWidget(editor, 1);
            auto* row = new QHBoxLayout;
            auto* help = new QLabel(pins ? tr("Clic: poner un alfiler. Arrastrarlo deforma la imagen alrededor; los demás la sujetan. "
                                              "Clic derecho o doble clic: quitarlo.")
                                         : tr("Arrastra las cuatro esquinas adonde deban ir las de la imagen."),
                                    this);
            help->setWordWrap(true);
            row->addWidget(help, 1);
            auto* reset = new QPushButton(pins ? tr("Quitar los alfileres") : tr("Restablecer"), this);
            const QVariant def = p.defaultValue;
            connect(reset, &QPushButton::clicked, this, [this, key, editor, def] {
                editor->setValue(def.toList());
                set(key, def);
            });
            row->addWidget(reset, 0, Qt::AlignTop);
            layout->addLayout(row);
            break;
        }
        case EffectParam::Type::Curves: {
            auto* editor = new CurvesEditor(this);
            m_extraButtons << editor->dialogButtons();
            editor->setValue(m_values.value(key).value<CurvesValue>());
            connect(editor, &CurvesEditor::valueChanged, this,
                    [this, key, editor] { set(key, QVariant::fromValue(editor->value())); });
            m_setters.insert(key, [editor](const QVariant& v) {
                const QSignalBlocker b(editor);
                editor->setValue(v.value<CurvesValue>());
            });
            layout->addWidget(editor, 1);
            break;
        }
        case EffectParam::Type::Levels: {
            auto* editor = new LevelsEditor(this);
            m_extraButtons << editor->dialogButtons();
            editor->setSource(source, roi);
            editor->setValue(m_values.value(key).value<LevelsValue>());
            connect(editor, &LevelsEditor::valueChanged, this,
                    [this, key, editor] { set(key, QVariant::fromValue(editor->value())); });
            m_setters.insert(key, [editor](const QVariant& v) {
                const QSignalBlocker b(editor);
                editor->setValue(v.value<LevelsValue>());
            });
            layout->addWidget(editor, 1);
            break;
        }
        case EffectParam::Type::Text: {
            title(false);
            describe();
            const QString current = m_values.value(key).toString();
            const int maxLength = p.max > 0 ? int(p.max) : 0;
            if (p.multiline) {
                auto* edit = new QPlainTextEdit(current, this);
                connect(edit, &QPlainTextEdit::textChanged, this, [this, key, edit, maxLength] {
                    QString t = edit->toPlainText();
                    if (maxLength > 0 && t.size() > maxLength)
                        t.truncate(maxLength);
                    set(key, t);
                });
                m_setters.insert(key, [edit](const QVariant& v) {
                    const QSignalBlocker b(edit);
                    edit->setPlainText(v.toString());
                });
                layout->addWidget(edit, 1);
            } else {
                auto* edit = new QLineEdit(current, this);
                if (maxLength > 0)
                    edit->setMaxLength(maxLength);
                connect(edit, &QLineEdit::textChanged, this, [this, key](const QString& t) { set(key, t); });
                m_setters.insert(key, [edit](const QVariant& v) {
                    const QSignalBlocker b(edit);
                    edit->setText(v.toString());
                });
                layout->addWidget(edit);
            }
            break;
        }
        }
    }
    updateReadOnly();

    const QString note = effect.dialogNote();
    if (!note.isEmpty()) {
        auto* label = new QLabel(note, this);
        label->setWordWrap(true);
        root->addWidget(label);
    }
    root->addSpacing(8);
    // Como en paint.js: una casilla para ver la imagen sin el efecto (o con él) mientras se ajusta.
    m_preview = new QCheckBox(tr("Vista previa"), this);
    m_preview->setChecked(true);
    m_preview->setToolTip(tr("Ver en la imagen cómo queda el efecto mientras se cambian sus opciones."));
    connect(m_preview, &QCheckBox::toggled, this, &EffectDialog::previewToggled);
    auto* box = okCancelButtons(this);
    for (QPushButton* b : std::as_const(m_extraButtons))
        box->addButton(b, QDialogButtonBox::ResetRole);
    const QString help = effect.helpText();
    if (!help.isEmpty()) {
        auto* helpButton = box->addButton(QDialogButtonBox::Help);
        connect(helpButton, &QPushButton::clicked, this, [this, help, title = effect.name()] {
            QMessageBox m(QMessageBox::Information, title, help, QMessageBox::Close, this);
            m.setTextFormat(Qt::AutoText);
            m.exec();
        });
    }
    auto* footer = new QHBoxLayout;
    footer->addWidget(m_preview);
    footer->addSpacing(12);
    footer->addWidget(box, 1);
    root->addLayout(footer);
    setMinimumWidth(380);

    // Ctrl+Z / Ctrl+Y deshacen y rehacen los cambios del diálogo. Las cajas numéricas usan esas
    // teclas para su propio texto: se les quitan para que lleguen aquí.
    m_committed = m_values;
    m_stepTimer.setSingleShot(true);
    m_stepTimer.setInterval(600);
    connect(&m_stepTimer, &QTimer::timeout, this, [this] { closeStep(); });
    auto* undo = new QShortcut(QKeySequence::Undo, this);
    auto* redo = new QShortcut(QKeySequence::Redo, this);
    auto* redoAlt = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Y")), this);
    connect(undo, &QShortcut::activated, this, [this] { stepHistory(false); });
    connect(redo, &QShortcut::activated, this, [this] { stepHistory(true); });
    connect(redoAlt, &QShortcut::activated, this, [this] { stepHistory(true); });
    for (QAbstractSpinBox* box : findChildren<QAbstractSpinBox*>()) {
        box->installEventFilter(this);
        for (QLineEdit* edit : box->findChildren<QLineEdit*>())
            edit->installEventFilter(this);
    }
}

bool EffectDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        const bool undo = key->matches(QKeySequence::Undo);
        const bool redo = key->matches(QKeySequence::Redo)
                          || key->keyCombination() == QKeyCombination(Qt::ControlModifier, Qt::Key_Y);
        if (undo || redo) {
            if (event->type() == QEvent::KeyPress)
                stepHistory(redo);
            event->accept();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void EffectDialog::closeStep()
{
    m_stepTimer.stop();
    m_stepOpen = false;
    m_committed = m_values;
}

void EffectDialog::stepHistory(bool redo)
{
    closeStep();
    QList<ParamValues>& from = redo ? m_redo : m_undo;
    QList<ParamValues>& to = redo ? m_undo : m_redo;
    if (from.isEmpty())
        return;
    to << m_values;
    const ParamValues target = from.takeLast();
    m_restoring = true;
    for (auto it = target.cbegin(); it != target.cend(); ++it)
        if (auto setter = m_setters.value(it.key()))
            setter(it.value());
    m_restoring = false;
    m_values = target;
    m_committed = target;
    updateReadOnly();
    emit valuesChanged(m_values);
}

void EffectDialog::updateReadOnly()
{
    for (const EffectParam& p : m_params) {
        if (QWidget* w = m_containers.value(p.key))
            w->setEnabled(!p.isReadOnly(m_values));
        if (QWidget* body = m_bodies.value(p.key))
            body->setEnabled(m_values.value(p.enableKey).toBool());
    }
}

void EffectDialog::set(const QString& key, const QVariant& value)
{
    m_values.insert(key, value);
    if (!m_linking) {
        m_linking = true;
        for (const EffectParam& p : m_params) {
            if (p.key != key || p.linkKey.isEmpty())
                continue;
            if (!m_values.value(p.linkKey).toBool())
                break;
            for (const EffectParam& other : m_params) {
                if (other.key == key || other.linkKey != p.linkKey)
                    continue;
                const QVariant v = other.type == EffectParam::Type::Int ? QVariant(std::clamp(value.toInt(), int(other.min), int(other.max)))
                                                                        : QVariant(std::clamp(value.toDouble(), other.min, other.max));
                m_values.insert(other.key, v);
                if (auto setter = m_setters.value(other.key))
                    setter(v);
            }
            break;
        }
        for (const EffectParam& p : m_params) {
            if (p.linkKey != key || !value.toBool())
                continue;
            for (const EffectParam& other : m_params)
                if (other.linkKey == key && other.key != p.key) {
                    const QVariant v = m_values.value(p.key);
                    m_values.insert(other.key, v);
                    if (auto setter = m_setters.value(other.key))
                        setter(v);
                }
            break;
        }
        m_linking = false;
    }
    updateReadOnly();
    // Un paso del historial del diálogo por cada cambio (un arrastre seguido cuenta como uno).
    if (!m_restoring && m_values != m_committed) {
        if (!m_stepOpen) {
            m_undo << m_committed;
            m_redo.clear();
            m_stepOpen = true;
        }
        m_stepTimer.start();
    }
    emit valuesChanged(m_values);
}

// ---------------------------------------------------------------------------

namespace {
// Hasta cuánto tarda un efecto "rápido" para la vista previa (ms).
constexpr qint64 kFastPreviewMs = 250;
} // namespace

EffectPreview::EffectPreview(Document* doc, LayerPtr layer, const Effect& effect, const EffectContext& ctx)
    : m_doc(doc)
    , m_layer(std::move(layer))
    , m_effect(effect)
    , m_ctx(ctx)
    , m_source(m_layer->image)
    , m_selection(doc->selection())
    , m_progress(std::make_shared<EffectProgress>())
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(40);
    connect(&m_debounce, &QTimer::timeout, this, &EffectPreview::start);
    m_progressTimer.setInterval(100);
    connect(&m_progressTimer, &QTimer::timeout, this, [this] {
        emit progress(m_progress->permille());
        showFinishedRows();
    });
}

void EffectPreview::showFinishedRows()
{
    if (!m_running || !m_shown || m_runClock.elapsed() < 150
        || (m_partialClock.isValid() && m_partialClock.elapsed() < std::max<qint64>(150, m_partialCost * 4)))
        return;
    QElapsedTimer cost;
    cost.start();
    // (Debajo, lo último que se vio: al cambiar un valor no vuelve a aparecer la imagen sin el efecto.)
    if (m_partial.isNull())
        m_partial = m_lastResult.isNull() ? m_source : m_lastResult;
    if (!m_progress->takeRows(m_partial))
        return;
    QImage shown = m_partial.convertToFormat(m_source.format());
    Effects::maskToSelection(m_source, shown, m_selection);
    m_doc->setPreview(m_layer.get(), shown, previewArea());
    m_partialCost = cost.elapsed();
    m_partialClock.start();
}

EffectPreview::~EffectPreview()
{
    stop();
    m_doc->clearPreview();
}

void EffectPreview::request(const ParamValues& values)
{
    m_pending = values;
    m_hasPending = true;
    // Un efecto rápido (como los ajustes) termina lo que está calculando y sigue enseguida con lo
    // último que se pidió: mientras se arrastra un deslizador la imagen va cambiando. Uno lento se
    // cancela y espera a que los valores dejen de cambiar un momento.
    const bool fast = m_lastDuration >= 0 && m_lastDuration < kFastPreviewMs;
    if (m_running) {
        // Al terminar (o cancelarse) sigue con lo pedido.
        if (!fast && m_cancel)
            m_cancel->store(true);
        return;
    }
    // La espera no vuelve a empezar con cada cambio: si no, mientras se arrastra no se veía nada
    // hasta soltar.
    if (!m_debounce.isActive()) {
        m_debounce.setInterval(fast ? 0 : 40);
        m_debounce.start();
    }
}

void EffectPreview::start()
{
    if (m_running || !m_hasPending)
        return;
    // (El anterior ya avisó de que terminó; si no, aquí se espera a que acabe de soltar lo suyo.)
    if (m_task)
        m_task->wait();
    m_hasPending = false;
    m_running = true;
    m_runClock.start();
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    const ParamValues values = m_pending;
    const int generation = ++m_generation;
    EffectContext ctx = m_ctx;
    ctx.progress = m_progress.get();
    m_progressTimer.start();
    // Por debajo de la interfaz: el deslizador y el lienzo siguen respondiendo mientras tanto.
    m_task = parallel::post([this, cancel, values, generation, src = m_source, sel = m_selection, ctx,
                             progress = m_progress, effect = &m_effect] {
        const QImage out = Effects::apply(*effect, src, sel, values, ctx, *cancel);
        const bool cancelled = cancel->load();
        QMetaObject::invokeMethod(
            this, [this, out, values, cancelled, generation] { onFinished(out, values, cancelled, generation); },
            Qt::QueuedConnection);
    }, true);
}

QRect EffectPreview::previewArea() const
{
    // Los efectos solo cambian lo de dentro de la selección (sin selección, toda la capa).
    return m_selection.isEmpty() ? QRect() : m_selection.bounds();
}

void EffectPreview::stop()
{
    ++m_generation;
    if (m_cancel)
        m_cancel->store(true);
    if (m_task)
        m_task->wait();
    m_running = false;
    m_progressTimer.stop();
}

void EffectPreview::onFinished(const QImage& result, const ParamValues& values, bool cancelled, int generation)
{
    if (generation != m_generation)
        return;
    m_running = false;
    if (!cancelled)
        m_lastDuration = m_runClock.elapsed();
    if (!cancelled && !result.isNull()) {
        m_lastResult = result;
        m_lastValues = values;
        // (El siguiente cálculo por partes empieza desde este resultado.)
        m_partial = QImage();
        if (m_shown)
            m_doc->setPreview(m_layer.get(), result, previewArea());
    }
    // Lo siguiente, después de un respiro para la interfaz (antes empezaba enseguida y, mientras se
    // arrastraba un deslizador de un ajuste rápido, la ventana apenas tenía tiempo de repintarse).
    if (m_hasPending && !m_debounce.isActive()) {
        m_debounce.setInterval(16);
        m_debounce.start();
    }
    if (!m_running) {
        m_progressTimer.stop();
        emit progress(-1);
    }
}

void EffectPreview::setShown(bool shown)
{
    // Sin la vista previa se ve la imagen tal cual; se sigue calculando, así al volver a marcarla
    // (o al aceptar) ya está el último resultado.
    m_shown = shown;
    if (!shown)
        m_doc->clearPreview();
    else if (!m_lastResult.isNull())
        m_doc->setPreview(m_layer.get(), m_lastResult, previewArea());
}

QImage EffectPreview::finalResult(const ParamValues& values, QWidget* parent)
{
    m_debounce.stop();
    if (!m_running && !m_hasPending && !m_lastResult.isNull() && m_lastValues == values)
        return m_lastResult;
    stop();
    m_hasPending = false;
    emit progress(-1);
    return applyEffectWithProgress(m_effect, m_source, m_selection, values, m_ctx, parent);
}

QImage applyEffectWithProgress(const Effect& effect, const QImage& src, const Selection& selection,
                               const ParamValues& values, EffectContext ctx, QWidget* parent)
{
    auto progress = std::make_shared<EffectProgress>();
    auto cancel = std::make_shared<std::atomic_bool>(false);
    auto done = std::make_shared<std::atomic_bool>(false);
    ctx.progress = progress.get();
    QImage result;
    // (Con copias: mientras tanto la ventana sigue atendiendo eventos, y la capa de la que viene
    // 'src' puede cambiar o desaparecer —la colaboración, el autoguardado...—.)
    const auto task = parallel::post([&result, &effect, done, cancel, ctx, src = QImage(src), selection = Selection(selection), values] {
        result = Effects::apply(effect, src, selection, values, ctx, *cancel);
        done->store(true);
    }, true);

    // Ventana de progreso solo si tarda más de medio segundo.
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QElapsedTimer clock;
    clock.start();
    std::unique_ptr<ProgressDialog> dialog;
    while (!done->load()) {
        if (!dialog && clock.elapsed() > 500) {
            QApplication::restoreOverrideCursor();
            dialog = std::make_unique<ProgressDialog>(QObject::tr("Aplicando «%1»…").arg(effect.name()),
                                                       QObject::tr("Cancelar"), 0, 1000, parent);
            dialog->setWindowTitle(effect.name());
            dialog->setWindowModality(Qt::WindowModal);
            dialog->setMinimumDuration(0);
            QObject::connect(dialog.get(), &QProgressDialog::canceled, [cancel] { cancel->store(true); });
            dialog->show();
        }
        if (dialog)
            dialog->setValue(progress->permille());
        QApplication::processEvents(dialog ? QEventLoop::AllEvents : QEventLoop::ExcludeUserInputEvents, 30);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    task->wait();
    if (!dialog)
        QApplication::restoreOverrideCursor();
    return cancel->load() ? QImage() : result;
}

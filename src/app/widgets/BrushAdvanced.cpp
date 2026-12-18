#include "app/widgets/BrushAdvanced.h"

#include "app/AppState.h"
#include "app/Icons.h"
#include "app/widgets/OutsideCloser.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QGuiApplication>
#include <QScrollBar>
#include <QScrollArea>
#include <QScreen>
#include <QFrame>
#include <QWidgetAction>
#include <QApplication>
#include <QCoreApplication>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace {

template <typename F>
void updateTools(F f)
{
    AppState::instance()->updateTools(f);
}

} // namespace

// Elige la imagen de la textura del pincel (una copia en gris, como mucho de 1024 px, en la carpeta
// de Kaint).
static void chooseBrushTexture(QWidget* parent)
{
    const QString file = QFileDialog::getOpenFileName(parent, QCoreApplication::translate("AdvancedBrushPanel", "Textura del pincel"), QString(),
                                                      QCoreApplication::translate("AdvancedBrushPanel", "Imágenes (*.png *.jpg *.jpeg *.bmp *.webp *.gif *.tga)"));
    if (file.isEmpty())
        return;
    QImage image(file);
    if (image.isNull())
        return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/brush-textures");
    QDir().mkpath(dir);
    const QString target = QDir(dir).filePath(QFileInfo(file).completeBaseName() + QStringLiteral(".png"));
    if (image.width() > 1024 || image.height() > 1024)
        image = image.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!image.convertToFormat(QImage::Format_Grayscale8).save(target, "PNG"))
        return;
    AppState::instance()->updateTools([target](ToolSettings& t) { t.brushTexture = target; });
}

AdvancedBrushPanel::AdvancedBrushPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 8);
    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    root->addLayout(form);

    auto section = [&](const QString& text) {
        auto* l = new QLabel(text, this);
        QFont f = l->font();
        f.setBold(true);
        l->setFont(f);
        form->addRow(l);
    };
    // Un deslizador con su número; 'get' y 'set' leen y cambian el ajuste.
    auto slider = [&](const QString& label, int min, int max, const QString& suffix, int ToolSettings::*member,
                      const QString& tip) {
        auto* row = new QWidget(this);
        auto* l = new QHBoxLayout(row);
        l->setContentsMargins(0, 0, 0, 0);
        auto* s = new QSlider(Qt::Horizontal, row);
        s->setRange(min, max);
        s->setMinimumWidth(150);
        auto* n = new QSpinBox(row);
        n->setRange(min, max);
        n->setSuffix(suffix);
        n->setKeyboardTracking(false);
        l->addWidget(s, 1);
        l->addWidget(n);
        row->setToolTip(tip);
        connect(s, &QSlider::valueChanged, n, &QSpinBox::setValue);
        connect(n, &QSpinBox::valueChanged, s, &QSlider::setValue);
        connect(n, &QSpinBox::valueChanged, this, [this, member](int v) {
            if (!m_syncing)
                updateTools([member, v](ToolSettings& t) { t.*member = v; });
        });
        m_syncers << [s, n, member] {
            const QSignalBlocker b1(s), b2(n);
            const int v = AppState::instance()->tools().*member;
            s->setValue(v);
            n->setValue(v);
        };
        form->addRow(label, row);
    };
    auto check = [&](const QString& label, bool ToolSettings::*member, const QString& tip) {
        auto* c = new QCheckBox(label, this);
        c->setToolTip(tip);
        connect(c, &QCheckBox::toggled, this, [this, member](bool on) {
            if (!m_syncing)
                updateTools([member, on](ToolSettings& t) { t.*member = on; });
        });
        m_syncers << [c, member] {
            const QSignalBlocker b(c);
            c->setChecked(AppState::instance()->tools().*member);
        };
        form->addRow(QString(), c);
    };

    section(tr("Punta"));
    auto* shape = new QComboBox(this);
    shape->addItem(tr("Redonda"), 0);
    shape->addItem(tr("Cuadrada"), 1);
    connect(shape, &QComboBox::activated, this, [this, shape](int i) {
        if (!m_syncing)
            updateTools([v = shape->itemData(i).toInt()](ToolSettings& t) { t.tipShape = v; });
    });
    m_syncers << [shape] {
        const QSignalBlocker b(shape);
        shape->setCurrentIndex(std::max(0, shape->findData(AppState::instance()->tools().tipShape)));
    };
    form->addRow(tr("Forma:"), shape);
    slider(tr("Ángulo:"), -180, 180, QStringLiteral("°"), &ToolSettings::tipAngle, tr("El giro de la punta"));
    slider(tr("Redondez:"), 5, 100, QStringLiteral(" %"), &ToolSettings::tipRoundness,
           tr("100 %: la punta entera; menos, aplastada (como una pluma o un rotulador de punta biselada)"));
    slider(tr("Flujo:"), 1, 100, QStringLiteral(" %"), &ToolSettings::flow,
           tr("La opacidad de cada toque: con menos, el color se acumula al repasar"));
    slider(tr("Desenfoque:"), 0, 100, QStringLiteral(" %"), &ToolSettings::brushBlur,
           tr("El borde de cada toque más difuminado (como el desenfoque del pincel de ibis Paint y FireAlpaca)"));

    // Textura (como el papel de PhotoCraft y FireAlpaca): una imagen cuyo brillo marca dónde pinta el
    // trazo. Se guarda una copia en la carpeta de Kaint (el original puede moverse).
    section(tr("Textura"));
    auto* textureName = new QLabel(this);
    textureName->setMinimumWidth(80);
    auto* chooseTexture = new QPushButton(tr("Elegir…"), this);
    chooseTexture->setToolTip(tr("Una imagen (papel, lienzo, ruido...): donde es oscura, el pincel pinta menos"));
    auto* clearTexture = new QPushButton(tr("Quitar"), this);
    connect(chooseTexture, &QPushButton::clicked, this, [this] {
        // El panel está dentro del menú de «Avanzado…»: el selector de archivos abierto desde el
        // menú no llegaba a salir (al abrirse se cerraba el menú, que es su ventana). Primero se
        // cierra el menú y luego se abre el selector sobre la ventana de Kaint.
        QWidget* owner = QWidget::window();
        if (auto* menu = qobject_cast<QMenu*>(owner)) {
            owner = menu->parentWidget() ? menu->parentWidget()->window() : nullptr;
            menu->close();
        } else if (owner && owner->windowType() == Qt::Tool && owner->parentWidget()) {
            // En la ventana que se queda abierta: el selector, sobre la de Kaint (la ventana sigue).
            owner = owner->parentWidget()->window();
        }
        QPointer<QWidget> guard(owner);
        QTimer::singleShot(0, qApp, [guard] { chooseBrushTexture(guard); });
    });
    connect(clearTexture, &QPushButton::clicked, this, [] { updateTools([](ToolSettings& t) { t.brushTexture.clear(); }); });
    auto* textureRow = new QWidget(this);
    auto* textureLayout = new QHBoxLayout(textureRow);
    textureLayout->setContentsMargins(0, 0, 0, 0);
    textureLayout->addWidget(textureName, 1);
    textureLayout->addWidget(chooseTexture);
    textureLayout->addWidget(clearTexture);
    m_syncers << [textureName, clearTexture] {
        const QString path = AppState::instance()->tools().brushTexture;
        textureName->setText(path.isEmpty() ? tr("Ninguna") : QFileInfo(path).completeBaseName());
        textureName->setToolTip(path);
        clearTexture->setEnabled(!path.isEmpty());
    };
    form->addRow(tr("Imagen:"), textureRow);
    slider(tr("Escala:"), 10, 400, QStringLiteral(" %"), &ToolSettings::textureScale, tr("El tamaño de la textura"));
    slider(tr("Profundidad:"), 0, 100, QStringLiteral(" %"), &ToolSettings::textureDepth, tr("Cuánto se nota la textura"));

    section(tr("Presión"));
    slider(tr("Curva:"), 20, 400, QStringLiteral(" %"), &ToolSettings::pressureCurve,
           tr("100 %: lineal; menos, responde antes (trazos gruesos con poca fuerza); más, hace falta más fuerza"));
    slider(tr("Tamaño mínimo:"), 1, 100, QStringLiteral(" %"), &ToolSettings::minSize, tr("El tamaño con la presión más leve"));
    check(tr("La presión también cambia la opacidad"), &ToolSettings::pressureOpacity, {});
    check(tr("Simular la presión con la velocidad (ratón o dedo)"), &ToolSettings::speedPressure,
          tr("Sin lápiz con presión: cuanto más rápido, más fino el trazo, como una pluma de tinta"));

    section(tr("Trazo"));
    slider(tr("Corrección:"), 0, 20, QString(), &ToolSettings::stabilizer,
           tr("Estabilizador (como la corrección de FireAlpaca): el trazo sigue al puntero con retraso y sale más suave. "
              "Útil para líneas de manga y para dibujar con el dedo"));
    slider(tr("Entrada:"), 0, 400, QStringLiteral(" px"), &ToolSettings::taperIn,
           tr("El trazo empieza en punta a lo largo de estos píxeles (líneas de manga)"));
    slider(tr("Salida:"), 0, 400, QStringLiteral(" px"), &ToolSettings::taperOut,
           tr("El trazo acaba en punta a lo largo de estos píxeles (se ve al soltar)"));

    section(tr("Variación al azar"));
    slider(tr("Tamaño:"), 0, 100, QStringLiteral(" %"), &ToolSettings::sizeJitter, {});
    slider(tr("Opacidad:"), 0, 100, QStringLiteral(" %"), &ToolSettings::opacityJitter, {});
    slider(tr("Ángulo:"), 0, 100, QStringLiteral(" %"), &ToolSettings::angleJitter, {});
    slider(tr("Dispersión:"), 0, 300, QStringLiteral(" %"), &ToolSettings::scatter, tr("Cuánto se separa cada toque del trazo"));

    section(tr("Lienzo"));
    check(tr("Deslizadores de tamaño y opacidad al lado del lienzo"), &ToolSettings::sideSliders,
          tr("Como en Ibis Paint: dos barras verticales en el borde izquierdo, cómodas con el dedo o el lápiz"));

    auto* reset = new QPushButton(Icons::theme({"edit-undo", "view-refresh"}), tr("Restablecer"), this);
    connect(reset, &QPushButton::clicked, this, [] {
        updateTools([](ToolSettings& t) {
            const ToolSettings d;
            t.tipShape = d.tipShape;
            t.tipAngle = d.tipAngle;
            t.tipRoundness = d.tipRoundness;
            t.flow = d.flow;
            t.sizeJitter = d.sizeJitter;
            t.opacityJitter = d.opacityJitter;
            t.angleJitter = d.angleJitter;
            t.scatter = d.scatter;
            t.pressureCurve = d.pressureCurve;
            t.minSize = d.minSize;
            t.pressureOpacity = d.pressureOpacity;
            t.stabilizer = d.stabilizer;
            t.taperIn = d.taperIn;
            t.taperOut = d.taperOut;
            t.speedPressure = d.speedPressure;
            t.brushBlur = d.brushBlur;
            t.brushTexture = d.brushTexture;
            t.textureScale = d.textureScale;
            t.textureDepth = d.textureDepth;
        });
    });
    root->addWidget(reset, 0, Qt::AlignRight);
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, &AdvancedBrushPanel::sync);
    sync();
}

void AdvancedBrushPanel::sync()
{
    m_syncing = true;
    for (const auto& f : std::as_const(m_syncers))
        f();
    m_syncing = false;
}

namespace {

// El panel con desplazamiento: tan grande como pide, pero nunca más que la pantalla.
class FitScroll : public QScrollArea {
public:
    explicit FitScroll(QWidget* parent)
        : QScrollArea(parent)
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWidget(new AdvancedBrushPanel(this));
    }
    QSize sizeHint() const override
    {
        QSize s = widget()->sizeHint() + QSize(2 * frameWidth(), 2 * frameWidth());
        const QScreen* screen = this->screen() ? this->screen() : QGuiApplication::primaryScreen();
        if (screen) {
            const QRect area = screen->availableGeometry();
            const int maxHeight = std::max(160, area.height() - 120);
            if (s.height() > maxHeight)
                s = QSize(s.width() + verticalScrollBar()->sizeHint().width(), maxHeight);
            s.setWidth(std::min(s.width(), area.width() - 16));
        }
        return s;
    }
};

} // namespace

AdvancedBrushButton::AdvancedBrushButton(QWidget* parent)
    : QToolButton(parent)
{
    setText(tr("Avanzado…"));
    setIcon(Icons::theme({"configure", "preferences-system", "document-properties"}));
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setAutoRaise(true);
    setToolTip(tr("Opciones avanzadas del pincel: punta, presión, estabilizador, entrada y salida y variación al azar"));
    connect(this, &QToolButton::clicked, this, [this] {
        if (m_style == 0)
            toggleWindow();
    });
    setPopupStyle(0);
}

void AdvancedBrushButton::setPopupStyle(int style)
{
    style = style == 0 ? 0 : 1;
    if (style == m_style)
        return;
    m_style = style;
    if (style == 0) {
        setMenu(nullptr);
        setPopupMode(QToolButton::DelayedPopup);
        setCheckable(true);
        setChecked(m_window && m_window->isVisible());
        return;
    }
    if (m_window)
        m_window->hide();
    setChecked(false);
    setCheckable(false);
    if (!m_menu) {
        m_menu = new QMenu(this);
        auto* action = new QWidgetAction(m_menu);
        action->setDefaultWidget(new FitScroll(m_menu));
        m_menu->addAction(action);
    }
    setMenu(m_menu);
    setPopupMode(QToolButton::InstantPopup);
}

QWidget* AdvancedBrushButton::popupWindow() const
{
    return m_window;
}

void AdvancedBrushButton::hideEvent(QHideEvent* e)
{
    // Con otra herramienta (el botón se esconde), la ventana también.
    if (m_window)
        m_window->hide();
    setChecked(false);
    QToolButton::hideEvent(e);
}

void AdvancedBrushButton::toggleWindow()
{
    if (m_window && m_window->isVisible()) {
        m_window->hide();
        setChecked(false);
        return;
    }
    if (!m_window) {
        m_window = new QFrame(this, Qt::Tool | Qt::FramelessWindowHint);
        m_window->setObjectName(QStringLiteral("AdvancedBrushWindow"));
        m_window->setFrameShape(QFrame::StyledPanel);
        m_window->setFrameShadow(QFrame::Raised);
        m_window->setAutoFillBackground(true);
        auto* layout = new QVBoxLayout(m_window);
        layout->setContentsMargins(6, 4, 4, 6);
        layout->setSpacing(2);
        auto* head = new QHBoxLayout;
        auto* title = new QLabel(tr("Opciones avanzadas del pincel"), m_window);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        auto* close = new QToolButton(m_window);
        close->setIcon(Icons::theme({"window-close", "dialog-close"}));
        close->setAutoRaise(true);
        close->setToolTip(tr("Cerrar"));
        connect(close, &QToolButton::clicked, this, [this] {
            m_window->hide();
            setChecked(false);
        });
        head->addWidget(title, 1);
        head->addWidget(close);
        layout->addLayout(head);
        layout->addWidget(new FitScroll(m_window), 1);
        new OutsideCloser(m_window, this, [this] {
            m_window->hide();
            setChecked(false);
        });
    }
    m_window->adjustSize();
    QPoint pos = mapToGlobal(QPoint(0, height()));
    if (const QScreen* screen = this->screen()) {
        const QRect area = screen->availableGeometry();
        pos.setX(std::clamp(pos.x(), area.left(), std::max(area.left(), area.right() - m_window->width())));
        pos.setY(std::clamp(pos.y(), area.top(), std::max(area.top(), area.bottom() - m_window->height())));
    }
    m_window->move(pos);
    m_window->show();
    m_window->raise();
    setChecked(true);
}

BrushSideSliders::BrushSideSliders(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("BrushSideSliders"));
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral("#BrushSideSliders { background: rgba(30, 30, 34, 150); border-radius: 14px; }"
                                 "#BrushSideSliders QLabel { color: white; font-size: 8pt; }"));
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(6, 10, 6, 10);
    l->setSpacing(4);
    auto make = [&](QSlider*& s, QLabel*& label, int min, int max, const QString& tip) {
        label = new QLabel(this);
        label->setAlignment(Qt::AlignCenter);
        s = new QSlider(Qt::Vertical, this);
        s->setRange(min, max);
        s->setToolTip(tip);
        s->setMinimumHeight(110);
        l->addWidget(label);
        l->addWidget(s, 1, Qt::AlignHCenter);
    };
    make(m_size, m_sizeLabel, 1, 400, tr("Tamaño del pincel"));
    l->addSpacing(10);
    make(m_opacity, m_opacityLabel, 1, 100, tr("Opacidad del pincel (flujo)"));
    connect(m_size, &QSlider::valueChanged, this, [this](int v) {
        // Escala que crece más deprisa arriba (pinceles pequeños precisos, grandes a mano).
        const double size = std::max(1.0, std::round(std::pow(v / 400.0, 2.0) * 1000.0));
        m_sizeLabel->setText(QString::number(size));
        if (!m_syncing)
            AppState::instance()->updateTools([size](ToolSettings& t) { t.brushSize = size; });
    });
    connect(m_opacity, &QSlider::valueChanged, this, [this](int v) {
        m_opacityLabel->setText(QStringLiteral("%1%").arg(v));
        if (!m_syncing)
            AppState::instance()->updateTools([v](ToolSettings& t) { t.flow = v; });
    });
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, &BrushSideSliders::sync);
    setFixedWidth(44);
    sync();
}

void BrushSideSliders::sync()
{
    m_syncing = true;
    const ToolSettings& t = AppState::instance()->tools();
    m_size->setValue(int(std::round(std::sqrt(std::clamp(t.brushSize, 1.0, 1000.0) / 1000.0) * 400.0)));
    m_sizeLabel->setText(QString::number(t.brushSize, 'f', 0));
    m_opacity->setValue(t.flow);
    m_opacityLabel->setText(QStringLiteral("%1%").arg(t.flow));
    m_syncing = false;
    setVisible(t.advancedBrush && t.sideSliders);
}

void BrushSideSliders::place(const QRect& area)
{
    const int h = std::min(360, std::max(200, area.height() - 40));
    setGeometry(area.left() + 8, area.top() + (area.height() - h) / 2, width(), h);
    raise();
}

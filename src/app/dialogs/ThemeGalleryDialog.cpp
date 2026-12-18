#include "app/dialogs/ThemeGalleryDialog.h"

#include "app/Icons.h"

#include <algorithm>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QTabBar>
#include <QStyle>
#include <QScreen>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QUuid>
#include <QTimer>
#include <QVBoxLayout>

namespace {

// Los temas de la lista de Configuración, en su orden (los nombres, con los textos de Configuración).
struct BuiltIn {
    Theme::Scheme scheme;
    const char* name;
};
const BuiltIn kBuiltIn[] = {
    {Theme::Scheme::System, QT_TRANSLATE_NOOP("SettingsDialog", "Seguir al sistema")},
    {Theme::Scheme::Light, QT_TRANSLATE_NOOP("SettingsDialog", "Claro")},
    {Theme::Scheme::Dark, QT_TRANSLATE_NOOP("SettingsDialog", "Oscuro")},
    {Theme::Scheme::Blue, QT_TRANSLATE_NOOP("SettingsDialog", "Azul")},
#ifndef Q_OS_WIN
    {Theme::Scheme::Kde, QT_TRANSLATE_NOOP("SettingsDialog", "KDE")},
#endif
    {Theme::Scheme::Windows8, QT_TRANSLATE_NOOP("SettingsDialog", "Windows 8")},
    {Theme::Scheme::Windows8Dark, QT_TRANSLATE_NOOP("SettingsDialog", "Windows 8 oscuro")},
    {Theme::Scheme::Windows7, QT_TRANSLATE_NOOP("SettingsDialog", "Windows 7")},
    {Theme::Scheme::Windows7Dark, QT_TRANSLATE_NOOP("SettingsDialog", "Windows 7 oscuro")},
    {Theme::Scheme::WindowsVista, QT_TRANSLATE_NOOP("SettingsDialog", "Windows Vista")},
    {Theme::Scheme::WindowsVistaDark, QT_TRANSLATE_NOOP("SettingsDialog", "Windows Vista oscuro")},
    {Theme::Scheme::WindowsXP, QT_TRANSLATE_NOOP("SettingsDialog", "Windows XP")},
    {Theme::Scheme::Windows98, QT_TRANSLATE_NOOP("SettingsDialog", "Windows 98")},
    {Theme::Scheme::Windows98Alt, QT_TRANSLATE_NOOP("SettingsDialog", "Windows 98 ALT")},
    {Theme::Scheme::Ubuntu, QT_TRANSLATE_NOOP("SettingsDialog", "Ubuntu")},
    {Theme::Scheme::UbuntuDark, QT_TRANSLATE_NOOP("SettingsDialog", "Ubuntu oscuro")},
    {Theme::Scheme::Gnome, QT_TRANSLATE_NOOP("SettingsDialog", "GNOME")},
    {Theme::Scheme::GnomeDark, QT_TRANSLATE_NOOP("SettingsDialog", "GNOME oscuro")},
    {Theme::Scheme::CachyOS, QT_TRANSLATE_NOOP("SettingsDialog", "CachyOS")},
    {Theme::Scheme::Mint, QT_TRANSLATE_NOOP("SettingsDialog", "Linux Mint")},
    {Theme::Scheme::MintDark, QT_TRANSLATE_NOOP("SettingsDialog", "Linux Mint oscuro")},
    {Theme::Scheme::Elementary, QT_TRANSLATE_NOOP("SettingsDialog", "elementary OS")},
    {Theme::Scheme::ElementaryDark, QT_TRANSLATE_NOOP("SettingsDialog", "elementary OS oscuro")},
    {Theme::Scheme::MacSierra, QT_TRANSLATE_NOOP("SettingsDialog", "macOS Sierra")},
    {Theme::Scheme::MacSierraDark, QT_TRANSLATE_NOOP("SettingsDialog", "macOS Sierra oscuro")},
    {Theme::Scheme::ArtCraft, QT_TRANSLATE_NOOP("SettingsDialog", "ArtCraft")},
    {Theme::Scheme::ArtCraftLight, QT_TRANSLATE_NOOP("SettingsDialog", "ArtCraft Pro (claro)")},
    {Theme::Scheme::Rust, QT_TRANSLATE_NOOP("SettingsDialog", "Rust")},
    {Theme::Scheme::Custom, QT_TRANSLATE_NOOP("SettingsDialog", "Personalizado")},
};

constexpr QSize kPreviewSize(256, 160);
// La ventana de ejemplo se dibuja a este tamaño y se reduce a kPreviewSize.
constexpr QSize kSampleSize(416, 260);

QColor valid(const QColor& c, const QColor& fallback)
{
    return c.isValid() ? c : fallback;
}

QColor mix(const QColor& a, const QColor& b, qreal t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

// Windows 7 con cristal (Aero): el marco de la ventana y de los paneles, como los pinta WindowFrame.
bool aeroGlass(const Theme::Spec& s)
{
    return s.win7 && !s.classic && !s.basic;
}

QColor glassColor(const Theme::Spec& s)
{
    return valid(s.glass, QColor(0x7e, 0xa7, 0xd6));
}

// La ventana de ejemplo: con Windows 7, rodeada del cristal (arriba, la barra de título; a los lados
// y abajo, el borde) con su línea oscura y su brillo, como la de verdad.
class SampleWindow : public QWidget {
public:
    explicit SampleWindow(const Theme::Spec& spec)
        : m_spec(spec)
    {
    }
    QWidget* content = nullptr;

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (!aeroGlass(m_spec))
            return;
        QPainter p(this);
        const QColor glass = glassColor(m_spec);
        QLinearGradient g(0, 0, 0, height());
        g.setColorAt(0, mix(glass, Qt::white, 0.42));
        g.setColorAt(30.0 / height(), glass.darker(112));
        g.setColorAt(1, glass.darker(112));
        p.fillRect(rect(), g);
        // Los lados, más claros (el cristal sobre el fondo).
        p.setPen(QColor(255, 255, 255, 150));
        p.drawRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5));
        p.setPen(glass.darker(260));
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
        if (content) {
            const QRectF inner = QRectF(content->geometry()).adjusted(-0.5, -0.5, 0.5, 0.5);
            p.setPen(QColor(255, 255, 255, 170));
            p.drawRect(inner.adjusted(-1, -1, 1, 1));
            p.setPen(glass.darker(260));
            p.drawRect(inner);
        }
    }

private:
    Theme::Spec m_spec;
};

// La barra de título de la ventana de ejemplo, como la pinta el tema (Windows 98, XP, 7, 8, macOS...).
class SampleTitle : public QWidget {
public:
    SampleTitle(const Theme::Spec& spec, QWidget* parent)
        : QWidget(parent)
        , m_spec(spec)
    {
        setFixedHeight(spec.classic ? 20 : 26);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Theme::Spec& s = m_spec;
        QColor top = valid(s.menuBar, s.window), bottom = top;
        QColor text = valid(s.menuBarText, s.text);
        if (s.classic) {
            top = QColor(0, 0, 128);
            bottom = QColor(16, 132, 208);
            text = Qt::white;
        } else if (s.xp) {
            top = QColor(0, 88, 238);
            bottom = QColor(61, 149, 255);
            text = Qt::white;
        } else if (s.win7) {
            // (El cristal lo pinta la ventana de ejemplo: aquí, solo el texto y los botones.)
            top = bottom = Qt::transparent;
        } else if (s.metro) {
            top = bottom = valid(s.accent, top);
            text = top.lightness() > 150 ? Qt::black : Qt::white;
        }
        QLinearGradient g(s.classic ? QPointF(0, 0) : QPointF(0, 0), s.classic ? QPointF(width(), 0) : QPointF(0, height()));
        g.setColorAt(0, top);
        g.setColorAt(1, bottom);
        p.fillRect(rect(), g);
        QFont f = font();
        f.setPixelSize(12);
        f.setBold(s.classic || s.xp);
        p.setFont(f);
        p.setPen(text);
        const int h = height();
        if (s.desktop == QLatin1String("macos")) {
            const QColor dots[] = {QColor(0xff, 0x5f, 0x57), QColor(0xfe, 0xbc, 0x2e), QColor(0x28, 0xc8, 0x40)};
            for (int i = 0; i < 3; ++i) {
                p.setPen(Qt::NoPen);
                p.setBrush(dots[i]);
                p.drawEllipse(QPointF(12 + i * 18, h / 2.0), 6, 6);
            }
            p.setPen(text);
            p.drawText(rect(), Qt::AlignCenter, QStringLiteral("Kaint"));
            return;
        }
        Icons::app().paint(&p, QRect(6, (h - 16) / 2, 16, 16));
        p.drawText(QRect(28, 0, width() - 120, h), Qt::AlignVCenter | (s.metro ? Qt::AlignHCenter : Qt::AlignLeft), QStringLiteral("Kaint"));
        if (s.win7 && !s.classic) {
            // Windows 7: minimizar y maximizar juntos y cerrar más ancho (rojo), colgando del borde de arriba.
            const QColor glass = glassColor(s);
            const qreal bh = 17, right = width() - 6;
            const QRectF close(right - 40, 0, 40, bh), max(close.left() - 24, 0, 24, bh), min(max.left() - 24, 0, 24, bh);
            QPainterPath group;
            group.addRoundedRect(QRectF(min.left(), -4, close.right() - min.left(), bh + 4), 3, 3);
            p.save();
            p.setClipPath(group);
            QLinearGradient light(0, 0, 0, bh);
            light.setColorAt(0, mix(glass, Qt::white, 0.75));
            light.setColorAt(1, mix(glass, Qt::white, 0.35));
            p.fillRect(min.united(max), light);
            QLinearGradient red(0, 0, 0, bh);
            red.setColorAt(0, QColor(0xe8, 0x9a, 0x86));
            red.setColorAt(0.5, QColor(0xc7, 0x4f, 0x37));
            red.setColorAt(1, QColor(0xd7, 0x6a, 0x4c));
            p.fillRect(close, red);
            p.setPen(glass.darker(220));
            p.drawLine(QPointF(max.left() + 0.5, 0), QPointF(max.left() + 0.5, bh));
            p.drawLine(QPointF(close.left() + 0.5, 0), QPointF(close.left() + 0.5, bh));
            p.restore();
            p.setPen(QPen(glass.darker(260), 1));
            p.setBrush(Qt::NoBrush);
            p.drawPath(group.translated(0.5, 0.5));
            const QColor glyph(0x25, 0x35, 0x4d);
            p.setPen(QPen(glyph, 1.4));
            p.drawLine(min.center() + QPointF(-4, 3), min.center() + QPointF(4, 3));
            p.drawRect(QRectF(max.center() - QPointF(4, 3.5), QSizeF(8, 7)));
            p.setPen(QPen(Qt::white, 1.8));
            const QPointF c = close.center();
            p.drawLine(c + QPointF(-4, -3.5), c + QPointF(4, 3.5));
            p.drawLine(c + QPointF(-4, 3.5), c + QPointF(4, -3.5));
            return;
        }
        // Los botones: minimizar, maximizar y cerrar.
        const int bw = s.classic ? 16 : s.xp ? 22 : 30, bh = s.classic ? 14 : s.xp ? 18 : h;
        for (int i = 0; i < 3; ++i) {
            const QRectF b(width() - (i + 1) * (bw + (s.classic || s.xp ? 2 : 0)) - 2, (h - bh) / 2.0, bw, bh);
            if (s.classic) {
                p.fillRect(b, QColor(192, 192, 192));
                p.setPen(Qt::white);
                p.drawLine(b.topLeft(), b.topRight());
                p.drawLine(b.topLeft(), b.bottomLeft());
                p.setPen(QColor(64, 64, 64));
                p.drawLine(b.bottomLeft(), b.bottomRight());
                p.drawLine(b.topRight(), b.bottomRight());
            } else if (s.xp) {
                const QColor fill = i == 0 ? QColor(0xc8, 0x45, 0x2e) : QColor(0x2a, 0x70, 0xf0);
                p.setPen(QPen(QColor(255, 255, 255, 170), 1));
                p.setBrush(fill);
                p.drawRoundedRect(b.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
            } else if (i == 0) {
                p.fillRect(b, valid(s.panelClose, QColor(0xc4, 0x2b, 0x1c)));
            }
            const QColor glyph = s.classic ? Qt::black : (i == 0 && !s.classic) || s.xp ? QColor(Qt::white) : text;
            p.setPen(QPen(glyph, s.classic ? 1.5 : 1.2));
            p.setBrush(Qt::NoBrush);
            const QPointF c = b.center();
            if (i == 0) {
                p.drawLine(c + QPointF(-3.5, -3.5), c + QPointF(3.5, 3.5));
                p.drawLine(c + QPointF(-3.5, 3.5), c + QPointF(3.5, -3.5));
            } else if (i == 1) {
                p.drawRect(QRectF(c - QPointF(4, 3.5), QSizeF(8, 7)));
            } else {
                p.drawLine(c + QPointF(-4, 3), c + QPointF(4, 3));
            }
        }
    }

private:
    Theme::Spec m_spec;
};

// La zona de trabajo: el fondo del tema (con su imagen, si tiene) y un lienzo con un trazo.
class SampleWorkspace : public QWidget {
public:
    SampleWorkspace(const Theme::Spec& spec, QWidget* parent)
        : QWidget(parent)
        , m_spec(spec)
    {
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), valid(m_spec.workspace, valid(m_spec.window, Qt::gray).darker(120)));
        if (!m_spec.workspaceImage.isEmpty())
            Theme::paintBackgroundImage(p, rect(), rect(), m_spec);
        const QRectF canvas = QRectF(rect()).adjusted(width() * 0.14, height() * 0.12, -width() * 0.14, -height() * 0.12);
        p.fillRect(canvas.translated(2, 2), QColor(0, 0, 0, 60));
        p.fillRect(canvas, Qt::white);
        p.setPen(QPen(valid(m_spec.accent, QColor(0, 120, 215)), 4, Qt::SolidLine, Qt::RoundCap));
        QPainterPath stroke(QPointF(canvas.left() + 16, canvas.bottom() - 18));
        stroke.cubicTo(canvas.left() + canvas.width() * 0.3, canvas.top() + 8, canvas.left() + canvas.width() * 0.6,
                       canvas.bottom() - 6, canvas.right() - 14, canvas.top() + 20);
        p.drawPath(stroke);
    }

private:
    Theme::Spec m_spec;
};

// Una ventana flotante de Kaint (Herramientas, Capas...): su barra con el degradado del tema.
QFrame* samplePanel(const Theme::Spec& s, const QString& title, QWidget* parent, QLayout* content)
{
    auto* frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("samplePanel"));
    frame->setStyleSheet(QStringLiteral("QFrame#samplePanel { background: %1; border: 1px solid %2; border-radius: %3px; }")
                             .arg(valid(s.panel, s.window).name(), valid(s.border, s.window.darker(140)).name())
                             .arg(std::min(6, s.radius)));
    auto* v = new QVBoxLayout(frame);
    v->setContentsMargins(1, 1, 1, 4);
    v->setSpacing(3);
    if (aeroGlass(s)) {
        // Windows 7: el panel con su marco de cristal, el título encima y el botón rojo de cerrar.
        const QColor glass = glassColor(s);
        frame->setStyleSheet(QStringLiteral("QFrame#samplePanel { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, "
                                            "stop:1 %2); border: 1px solid %3; border-radius: 4px; }")
                                 .arg(mix(glass, Qt::white, 0.3).name(), glass.darker(106).name(), glass.darker(260).name()));
        v->setContentsMargins(3, 1, 3, 3);
        v->setSpacing(1);
        auto* row = new QHBoxLayout;
        row->setContentsMargins(2, 0, 0, 0);
        auto* label = new QLabel(title, frame);
        label->setStyleSheet(QStringLiteral("QLabel { background: transparent; border: none; color: %1; }")
                                 .arg(valid(s.panelTitleText, s.text).name()));
        row->addWidget(label, 1);
        auto* close = new QLabel(QStringLiteral("x"), frame);
        close->setAlignment(Qt::AlignCenter);
        close->setFixedSize(22, 13);
        close->setStyleSheet(QStringLiteral("QLabel { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #e89a86, stop:0.5 #c74f37, "
                                            "stop:1 #d76a4c); border: 1px solid %1; border-radius: 3px; color: white; font-weight: bold; "
                                            "font-size: 9px; padding: 0px; }")
                                 .arg(glass.darker(260).name()));
        row->addWidget(close);
        v->addLayout(row);
        auto* inner = new QWidget(frame);
        inner->setObjectName(QStringLiteral("samplePanelInner"));
        inner->setAttribute(Qt::WA_StyledBackground);
        inner->setStyleSheet(QStringLiteral("QWidget#samplePanelInner { background: %1; border: 1px solid %2; }")
                                 .arg(valid(s.panel, s.window).name(), glass.darker(200).name()));
        inner->setLayout(content);
        content->setContentsMargins(4, 3, 4, 3);
        v->addWidget(inner, 1);
        return frame;
    }
    auto* bar = new QLabel(title, frame);
    bar->setStyleSheet(QStringLiteral("QLabel { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:1 %2); color: %3; "
                                      "padding: 2px 4px; border: none; font-weight: %4; }")
                           .arg(valid(s.panelTitle, s.menuBar).name(), valid(s.panelTitleEnd, valid(s.panelTitle, s.menuBar)).name(),
                                valid(s.panelTitleText, s.text).name(), s.classic || s.xp ? QStringLiteral("bold") : QStringLiteral("normal")));
    v->addWidget(bar);
    auto* inner = new QWidget(frame);
    inner->setLayout(content);
    content->setContentsMargins(4, 0, 4, 0);
    v->addWidget(inner, 1);
    return frame;
}

} // namespace

QPixmap ThemeGalleryDialog::preview(const Theme::Spec& spec, QSize size)
{
    // Una ventana de ejemplo de verdad (menús, botones, una lista, casillas...) con la paleta y la
    // hoja de estilo del tema, dibujada fuera de la pantalla y reducida.
    SampleWindow sample(spec);
    sample.setAttribute(Qt::WA_DontShowOnScreen);
    sample.setPalette(Theme::palette(spec));
    sample.setAutoFillBackground(true);
    QFont font = sample.font();
    if (!spec.fontFamily.isEmpty())
        font.setFamily(spec.fontFamily);
    font.setPixelSize(12);
    sample.setFont(font);
    // (El color del texto, también en las casillas y etiquetas: si no, se quedaría el del tema activo.)
    sample.setStyleSheet(Theme::styleSheet(spec)
                         + QStringLiteral("\nQCheckBox, QRadioButton, QLabel { color: %1; }").arg(spec.text.name()));
    auto* outer = new QVBoxLayout(&sample);
    const bool glass = aeroGlass(spec);
    outer->setContentsMargins(glass ? QMargins(6, 0, 6, 6) : QMargins(1, 1, 1, 1));
    outer->setSpacing(glass ? 1 : 0);
    outer->addWidget(new SampleTitle(spec, &sample));
    // Lo de debajo de la barra de título (con Windows 7, dentro del cristal).
    auto* content = new QWidget(&sample);
    content->setAutoFillBackground(true);
    sample.content = content;
    outer->addWidget(content, 1);
    auto* root = new QVBoxLayout(content);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto* menus = new QMenuBar(&sample);
    for (const char* name : {"&Archivo", "&Edición", "&Ver", "&Imagen", "&Capas"})
        menus->addMenu(QCoreApplication::translate("MainWindow", name));
    root->addWidget(menus);
    auto* tools = new QToolBar(&sample);
    tools->setIconSize(QSize(16, 16));
    for (std::initializer_list<const char*> icon : {std::initializer_list<const char*>{"document-new"}, {"document-open"}, {"document-save"},
                                                     {"edit-cut"}, {"edit-copy"}, {"edit-paste"}, {"edit-undo"}, {"edit-redo"}})
        tools->addAction(Icons::theme(icon), QString());
    root->addWidget(tools);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(4, 4, 4, 4);
    body->setSpacing(4);
    {
        auto* grid = new QGridLayout;
        grid->setSpacing(1);
        // Los iconos de color de las herramientas (los monocromos del tema activo no se verían en
        // un tema de otro brillo).
        const char* icons[] = {"rectangleselect", "moveselectedpixels", "paintbrush", "eraser", "paintbucket", "colorpicker", "text",
                               "zoom"};
        for (int i = 0; i < 8; ++i) {
            auto* b = new QToolButton;
            b->setIcon(Icons::tool(QString::fromLatin1(icons[i]), Icons::theme({"draw-brush"})));
            b->setIconSize(QSize(16, 16));
            b->setCheckable(true);
            b->setChecked(i == 2);
            b->setAutoRaise(true);
            grid->addWidget(b, i / 2, i % 2);
        }
        grid->setRowStretch(4, 1);
        body->addWidget(samplePanel(spec, QCoreApplication::translate("MainWindow", "Herramientas").left(4) + QStringLiteral("…"), &sample, grid));
    }
    body->addWidget(new SampleWorkspace(spec, &sample), 1);
    {
        auto* column = new QVBoxLayout;
        column->setSpacing(4);
        auto* list = new QVBoxLayout;
        auto* layers = new QListWidget;
        layers->setIconSize(QSize(14, 14));
        layers->addItem(QCoreApplication::translate("Document", "Capa %1").arg(2));
        layers->addItem(QCoreApplication::translate("Document", "Fondo"));
        layers->setCurrentRow(0);
        layers->setFixedHeight(44);
        list->addWidget(layers);
        column->addWidget(samplePanel(spec, QCoreApplication::translate("MainWindow", "Capas"), &sample, list));
        auto* controls = new QVBoxLayout;
        controls->setSpacing(3);
        auto* check = new QCheckBox(QCoreApplication::translate("QObject", "Suavizado"));
        check->setChecked(true);
        controls->addWidget(check);
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setRange(0, 100);
        slider->setValue(65);
        controls->addWidget(slider);
        auto* combo = new QComboBox;
        combo->addItem(QCoreApplication::translate("QObject", "Opacidad"));
        controls->addWidget(combo);
        auto* buttons = new QHBoxLayout;
        buttons->setSpacing(3);
        auto* ok = new QPushButton(QCoreApplication::translate("MainWindow", "Aceptar"));
        ok->setDefault(true);
        buttons->addWidget(ok);
        buttons->addWidget(new QPushButton(QCoreApplication::translate("MainWindow", "Cancelar")));
        controls->addLayout(buttons);
        column->addWidget(samplePanel(spec, QCoreApplication::translate("MainWindow", "Colores"), &sample, controls), 1);
        auto* side = new QWidget(&sample);
        side->setFixedWidth(150);
        side->setLayout(column);
        column->setContentsMargins(0, 0, 0, 0);
        body->addWidget(side);
    }
    root->addLayout(body, 1);
    auto* status = new QLabel(QStringLiteral("  800 × 600   ·   100 %"), &sample);
    status->setAutoFillBackground(true);
    QPalette statusPalette = status->palette();
    statusPalette.setColor(QPalette::Window, valid(spec.statusBar, spec.window));
    status->setPalette(statusPalette);
    status->setFixedHeight(18);
    root->addWidget(status);

    sample.resize(kSampleSize);
    sample.ensurePolished();
    for (QWidget* w : sample.findChildren<QWidget*>())
        w->ensurePolished();
    sample.layout()->activate();
    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    QPixmap shot(kSampleSize * dpr);
    shot.setDevicePixelRatio(dpr);
    shot.fill(valid(spec.window, Qt::gray));
    sample.render(&shot);

    // Reducida, con las esquinas del tema y su borde.
    QPixmap pix(size * dpr);
    pix.setDevicePixelRatio(dpr);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF frame(0.5, 0.5, size.width() - 1, size.height() - 1);
    const qreal radius = std::min(8, spec.radius);
    QPainterPath clip;
    clip.addRoundedRect(frame, radius, radius);
    p.setClipPath(clip);
    p.drawPixmap(QRectF(QPointF(0, 0), QSizeF(size)), shot, QRectF(QPointF(0, 0), QSizeF(shot.size())));
    p.setClipping(false);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(valid(spec.border, Qt::gray).darker(spec.dark ? 60 : 120), 1));
    p.drawRoundedRect(frame, radius, radius);
    return pix;
}

ThemeGalleryDialog::ThemeGalleryDialog(int currentScheme, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Todos los temas"));
    auto* tabs = new QTabWidget(this);

    // Los de Kaint.
    m_builtIn = new QListWidget(tabs);
    m_builtIn->setViewMode(QListView::IconMode);
    m_builtIn->setIconSize(kPreviewSize);
    m_builtIn->setGridSize(kPreviewSize + QSize(24, 40));
    m_builtIn->setResizeMode(QListView::Adjust);
    m_builtIn->setMovement(QListView::Static);
    m_builtIn->setWordWrap(true);
    m_builtIn->setSpacing(6);
    m_builtIn->setUniformItemSizes(true);
    for (const BuiltIn& b : kBuiltIn) {
        auto* item = new QListWidgetItem(QIcon(preview(Theme::specFor(b.scheme), kPreviewSize)),
                                         QCoreApplication::translate("SettingsDialog", b.name), m_builtIn);
        item->setData(Qt::UserRole, int(b.scheme));
        const int listed = currentScheme == int(Theme::Scheme::Windows7Basic)       ? int(Theme::Scheme::Windows7)
                           : currentScheme == int(Theme::Scheme::Windows7BasicDark) ? int(Theme::Scheme::Windows7Dark)
                                                                                     : currentScheme;
        if (int(b.scheme) == listed)
            m_builtIn->setCurrentItem(item);
    }
    connect(m_builtIn, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        m_chosen = item->data(Qt::UserRole).toInt();
        accept();
    });
    tabs->addTab(m_builtIn, tr("Temas de Kaint"));

    // Los propios.
    auto* ownPage = new QWidget(tabs);
    m_own = new QListWidget(ownPage);
    m_own->setViewMode(QListView::IconMode);
    m_own->setIconSize(kPreviewSize);
    m_own->setGridSize(kPreviewSize + QSize(24, 40));
    m_own->setResizeMode(QListView::Adjust);
    m_own->setMovement(QListView::Static);
    m_own->setWordWrap(true);
    m_own->setSpacing(6);
    auto* empty = new QLabel(tr("Todavía no hay temas propios. Guarda el personalizado con «Guardar el personalizado» o "
                                "importa uno (.json o .zip de Kaint y Kaint.HTML)."),
                             ownPage);
    empty->setWordWrap(true);
    auto* buttons = new QVBoxLayout;
    auto button = [&](const QString& text, const QString& tip, void (ThemeGalleryDialog::*fn)()) {
        auto* b = new QPushButton(text, ownPage);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, fn);
        buttons->addWidget(b);
        return b;
    };
    m_use = button(tr("Usar"), tr("Usa el tema como el personalizado."), &ThemeGalleryDialog::useOwn);
    button(tr("Guardar el personalizado…"), tr("Guarda el tema personalizado de ahora con un nombre."),
           &ThemeGalleryDialog::saveCurrentCustom);
    m_duplicate = button(tr("Duplicar"), {}, &ThemeGalleryDialog::duplicateOwn);
    m_rename = button(tr("Cambiar el nombre…"), {}, &ThemeGalleryDialog::renameOwn);
    m_delete = button(tr("Borrar"), {}, &ThemeGalleryDialog::deleteOwn);
    buttons->addSpacing(8);
    button(tr("Importar…"), tr("Agrega un tema de Kaint o de Kaint.HTML (.json, o .zip con su fondo)."), &ThemeGalleryDialog::importOwn);
    m_export = button(tr("Exportar…"), tr("Guarda el tema en un archivo para compartirlo."), &ThemeGalleryDialog::exportOwn);
    buttons->addStretch();
    auto* ownLayout = new QHBoxLayout(ownPage);
    auto* listColumn = new QVBoxLayout;
    listColumn->addWidget(m_own, 1);
    listColumn->addWidget(empty);
    ownLayout->addLayout(listColumn, 1);
    ownLayout->addLayout(buttons);
    connect(m_own, &QListWidget::currentRowChanged, this, &ThemeGalleryDialog::updateButtons);
    connect(m_own, &QListWidget::itemActivated, this, [this] { useOwn(); });
    tabs->addTab(ownPage, tr("Mis temas"));
    reloadOwn();
    empty->setVisible(m_ownThemes.isEmpty());
    connect(m_own->model(), &QAbstractItemModel::rowsInserted, empty, [this, empty] { empty->setVisible(m_ownThemes.isEmpty()); });
    connect(m_own->model(), &QAbstractItemModel::rowsRemoved, empty, [this, empty] { empty->setVisible(m_ownThemes.isEmpty()); });

    auto* box = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* choose = box->addButton(tr("Usar este tema"), QDialogButtonBox::AcceptRole);
    choose->setDefault(true);
    connect(choose, &QPushButton::clicked, this, [this, tabs] {
        if (tabs->currentIndex() == 1) {
            useOwn();
            return;
        }
        if (QListWidgetItem* item = m_builtIn->currentItem()) {
            m_chosen = item->data(Qt::UserRole).toInt();
            accept();
        }
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs, 1);
    layout->addWidget(box);
    // De entrada se ven tres filas de tres temas (sin pasarse de la pantalla).
    const QSize cell = m_builtIn->gridSize() + QSize(2 * m_builtIn->spacing(), 2 * m_builtIn->spacing());
    const int scroll = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    QSize size(3 * cell.width() + scroll + 70, 3 * cell.height() + box->sizeHint().height() + tabs->tabBar()->sizeHint().height() + 70);
    if (const QScreen* s = screen())
        size = size.boundedTo(s->availableGeometry().size() * 0.92);
    resize(size);
    if (m_builtIn->currentItem())
        m_builtIn->scrollToItem(m_builtIn->currentItem());
    // Otra vez al mostrarse: antes, la lista aún no ha repartido las miniaturas y el tema actual
    // podía quedar fuera de la vista.
    QTimer::singleShot(0, m_builtIn, [list = m_builtIn] {
        if (!list->currentItem())
            return;
        list->doItemsLayout();
        list->scrollToItem(list->currentItem(), QAbstractItemView::PositionAtCenter);
    });
}

QString ThemeGalleryDialog::libraryDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/themes");
}

QString ThemeGalleryDialog::activeOwnFile()
{
    const QString file = QSettings().value(QStringLiteral("settings/activeOwnTheme")).toString();
    return !file.isEmpty() && QFileInfo::exists(file) ? file : QString();
}

void ThemeGalleryDialog::setActiveOwnFile(const QString& file)
{
    QSettings settings;
    if (file.isEmpty())
        settings.remove(QStringLiteral("settings/activeOwnTheme"));
    else
        settings.setValue(QStringLiteral("settings/activeOwnTheme"), file);
}

bool ThemeGalleryDialog::useOwnFile(const QString& file)
{
    for (const Own& own : loadOwn())
        if (own.file == file) {
            Theme::setCustom(own.spec);
            Theme::saveCustom(own.spec);
            setActiveOwnFile(own.file);
            return true;
        }
    return false;
}

QList<ThemeGalleryDialog::Own> ThemeGalleryDialog::loadOwn()
{
    QList<Own> out;
    const QDir dir(libraryDir());
    for (const QFileInfo& info : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QFile f(info.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.value(QStringLiteral("theme")).isObject())
            continue;
        out.append({info.absoluteFilePath(), o.value(QStringLiteral("name")).toString(info.completeBaseName()),
                    Theme::fromJson(o.value(QStringLiteral("theme")).toObject())});
    }
    std::sort(out.begin(), out.end(), [](const Own& a, const Own& b) { return a.name.localeAwareCompare(b.name) < 0; });
    return out;
}

bool ThemeGalleryDialog::saveOwn(const QString& file, const QString& name, const Theme::Spec& spec)
{
    QDir().mkpath(libraryDir());
    QJsonObject o;
    o.insert(QStringLiteral("name"), name);
    // Con el fondo dentro: así no depende de dónde estaba la imagen.
    o.insert(QStringLiteral("theme"), Theme::toJson(spec, true));
    QSaveFile f(file.isEmpty() ? libraryDir() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".json")
                               : file);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit()) {
        QMessageBox::warning(this, windowTitle(), tr("No se pudo guardar el tema.") + QStringLiteral("\n\n") + f.errorString());
        return false;
    }
    return true;
}

void ThemeGalleryDialog::reloadOwn(const QString& select)
{
    m_ownThemes = loadOwn();
    m_own->clear();
    for (const Own& own : std::as_const(m_ownThemes)) {
        auto* item = new QListWidgetItem(QIcon(preview(Theme::resolved(own.spec), kPreviewSize)), own.name, m_own);
        item->setData(Qt::UserRole, own.file);
        if (own.file == select || own.name == select)
            m_own->setCurrentItem(item);
    }
    if (!m_own->currentItem() && m_own->count())
        m_own->setCurrentRow(0);
    updateButtons();
}

const ThemeGalleryDialog::Own* ThemeGalleryDialog::currentOwn() const
{
    const int row = m_own->currentRow();
    return row >= 0 && row < m_ownThemes.size() ? &m_ownThemes[row] : nullptr;
}

void ThemeGalleryDialog::updateButtons()
{
    const bool has = currentOwn() != nullptr;
    for (QPushButton* b : {m_use, m_duplicate, m_rename, m_delete, m_export})
        b->setEnabled(has);
}

void ThemeGalleryDialog::useOwn()
{
    const Own* own = currentOwn();
    if (!own)
        return;
    Theme::setCustom(own->spec);
    Theme::saveCustom(own->spec);
    setActiveOwnFile(own->file);
    m_chosen = int(Theme::Scheme::Custom);
    accept();
}

void ThemeGalleryDialog::saveCurrentCustom()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Guardar el personalizado"), tr("Nombre del tema:"), QLineEdit::Normal,
                                               tr("Mi tema"), &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
        return;
    if (saveOwn({}, name, Theme::custom()))
        reloadOwn(name);
}

void ThemeGalleryDialog::duplicateOwn()
{
    const Own* own = currentOwn();
    if (!own)
        return;
    const QString name = tr("%1 (copia)").arg(own->name);
    if (saveOwn({}, name, own->spec))
        reloadOwn(name);
}

void ThemeGalleryDialog::renameOwn()
{
    const Own* own = currentOwn();
    if (!own)
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Cambiar el nombre"), tr("Nombre del tema:"), QLineEdit::Normal, own->name, &ok)
                             .trimmed();
    if (!ok || name.isEmpty() || name == own->name)
        return;
    const QString file = own->file;
    if (saveOwn(file, name, own->spec))
        reloadOwn(file);
}

void ThemeGalleryDialog::deleteOwn()
{
    const Own* own = currentOwn();
    if (!own)
        return;
    if (QMessageBox::question(this, windowTitle(), tr("¿Borrar el tema «%1»?").arg(own->name)) != QMessageBox::Yes)
        return;
    QFile::remove(own->file);
    reloadOwn();
}

void ThemeGalleryDialog::importOwn()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Importar tema"), QString(),
                                                            tr("Temas de Kaint (*.zip *.json);;Temas con fondo (*.zip);;Temas (*.json)"));
    QString last;
    for (const QString& file : files) {
        Theme::Spec spec;
        QString error;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = Theme::importTheme(file, &spec, &error);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            QMessageBox::warning(this, windowTitle(),
                                 tr("No se pudo leer el tema de «%1».").arg(QFileInfo(file).fileName())
                                     + (error.isEmpty() ? QString() : QStringLiteral("\n\n") + error));
            continue;
        }
        last = QFileInfo(file).completeBaseName();
        saveOwn({}, last, spec);
    }
    if (!last.isEmpty())
        reloadOwn(last);
}

void ThemeGalleryDialog::exportOwn()
{
    const Own* own = currentOwn();
    if (!own)
        return;
    const bool zip = Theme::themeHasBackground(own->spec);
    QString base = own->name;
    base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    const QString file = QFileDialog::getSaveFileName(this, tr("Exportar tema"), base + (zip ? QStringLiteral(".zip") : QStringLiteral(".json")),
                                                      zip ? tr("Tema con fondo (*.zip)") : tr("Temas de Kaint (*.json)"));
    if (file.isEmpty())
        return;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = Theme::exportTheme(own->spec, file, &error);
    QApplication::restoreOverrideCursor();
    if (!ok)
        QMessageBox::warning(this, windowTitle(),
                             tr("No se pudo guardar «%1».").arg(QFileInfo(file).fileName())
                                 + (error.isEmpty() ? QString() : QStringLiteral("\n\n") + error));
}

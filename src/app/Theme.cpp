#include "app/Theme.h"

#include "app/Icons.h"
#include "app/VideoFrames.h"
#include "core/Zip.h"

#include <QApplication>
#include <QAbstractButton>
#include <QStyleOption>
#include <QRegularExpression>
#include <QProxyStyle>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHash>
#include <QElapsedTimer>
#include <QIcon>
#include <QImageReader>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QTimer>
#include <QToolTip>
#include <QWidget>
#ifdef KAINT_HAVE_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#endif

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QCoreApplication>
#endif

#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <windows.h>
#include <dwmapi.h>
#endif

namespace Theme {

const std::array<ColorRole, 20> kColorRoles{{
    {"accent", &Spec::accent, QT_TRANSLATE_NOOP("Theme", "Acento")},
    {"window", &Spec::window, QT_TRANSLATE_NOOP("Theme", "Ventana y diálogos")},
    {"text", &Spec::text, QT_TRANSLATE_NOOP("Theme", "Texto")},
    {"base", &Spec::base, QT_TRANSLATE_NOOP("Theme", "Campos y listas")},
    {"button", &Spec::button, QT_TRANSLATE_NOOP("Theme", "Botones")},
    {"border", &Spec::border, QT_TRANSLATE_NOOP("Theme", "Bordes")},
    {"menuBar", &Spec::menuBar, QT_TRANSLATE_NOOP("Theme", "Fila de menús")},
    {"menuBarText", &Spec::menuBarText, QT_TRANSLATE_NOOP("Theme", "Texto de los menús")},
    {"toolBar", &Spec::toolBar, QT_TRANSLATE_NOOP("Theme", "Barras de herramientas")},
    {"statusBar", &Spec::statusBar, QT_TRANSLATE_NOOP("Theme", "Barra de estado")},
    {"panel", &Spec::panel, QT_TRANSLATE_NOOP("Theme", "Ventanas flotantes")},
    {"panelTitle", &Spec::panelTitle, QT_TRANSLATE_NOOP("Theme", "Cabecera de las ventanas")},
    {"panelTitleEnd", &Spec::panelTitleEnd, QT_TRANSLATE_NOOP("Theme", "Cabecera (final del degradado)")},
    {"panelTitleText", &Spec::panelTitleText, QT_TRANSLATE_NOOP("Theme", "Título de las ventanas")},
    {"panelClose", &Spec::panelClose, QT_TRANSLATE_NOOP("Theme", "Botón de cerrar")},
    {"selection", &Spec::selection, QT_TRANSLATE_NOOP("Theme", "Selección")},
    {"selectionBorder", &Spec::selectionBorder, QT_TRANSLATE_NOOP("Theme", "Borde de la selección")},
    {"hover", &Spec::hover, QT_TRANSLATE_NOOP("Theme", "Bajo el puntero")},
    {"workspace", &Spec::workspace, QT_TRANSLATE_NOOP("Theme", "Fondo del lienzo")},
    {"glass", &Spec::glass, QT_TRANSLATE_NOOP("Theme", "Color de las ventanas (cristal)")},
}};

namespace {

// Los temas de época (Windows 98, 98 ALT, XP y 7): con su fuente y su selección.
bool retroScheme(Scheme scheme)
{
    return scheme == Scheme::Windows98 || scheme == Scheme::Windows98Alt || scheme == Scheme::WindowsXP
        || scheme == Scheme::Windows7 || scheme == Scheme::Windows7Dark || int(scheme) >= int(Scheme::Windows8);
}

bool g_aeroTransparency = true;
QColor g_win7Glass;
QColor g_win8Color;
bool g_win8AeroLite = false;
bool g_macOld = false;
// Alto contraste de los temas Claro, Oscuro y Seguir al sistema (0: sin él) y los colores propios.
int g_highContrast = 0;
Contrast g_contrastCustom = contrastColors(kContrastCustom);

QString g_systemIconTheme;
QString g_configStamp;
Scheme g_current = Scheme::System;
Scheme g_start = Scheme::System;
Spec g_custom;
bool g_customLoaded = false;
Spec g_active = preset(false);
QFont g_baseFont;
bool g_baseFontSet = false;
// Fuente de la interfaz de Configuración y color propio de la barra superior (Linux).
QString g_uiFontFamily;
int g_uiFontSize = 0;
QColor g_customTitleBar;
// La barra superior del tema: negra con los temas oscuros y blanca con los claros (como Paint.NET).
bool g_autoTitleBar = false;
// «Color del sistema» (Windows): el color de énfasis de Windows.
bool g_systemTitleBar = false;
QColor computeTitleBarColor();
QColor g_selectionLight;
QColor g_selectionDark;
bool g_fusion = false;
Look g_look = Look::Kaint;
// Letras de acceso: siempre subrayadas o solo con Alt (mientras se pulsa o se navega por los
// menús con el teclado).
bool g_underlineAlways = false;
bool g_altShortcuts = false;
int g_systemDark = -1;
QColor g_titleBar;
QFileSystemWatcher* g_watcher = nullptr;

// Imagen de fondo cargada y su copia escalada (se crea con la aplicación ya en marcha).
struct ImageCache {
    QString key;
    QPixmap image;
    // La misma, como imagen: de ella sale la copia desenfocada.
    QImage source;
    QPixmap scaled;
    QSize scaledSize;
    // Con qué se hizo la copia escalada (tamaño, desenfoque y colocación) y lo que sobresale por
    // cada lado (los bordes difuminados de una imagen que no llena el área).
    QString scaledKey;
    QPoint scaledMargin;
};

QColor rgb(QRgb value) { return QColor::fromRgb(value); }

QColor mix(const QColor& a, const QColor& b, qreal t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t), float(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

QColor contrast(const QColor& c)
{
    return 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue() > 150 ? QColor(Qt::black) : QColor(Qt::white);
}

QString css(const QColor& c)
{
    if (c.alpha() == 255)
        return c.name();
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

QString kdeglobals()
{
    return QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("kdeglobals"));
}

bool onKde()
{
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"), Qt::CaseInsensitive);
}

// Modo del escritorio: 1 oscuro, 0 claro, -1 desconocido.
int kdeScheme()
{
    const QString file = kdeglobals();
    if (file.isEmpty())
        return -1;
    const QSettings kde(file, QSettings::IniFormat);
    const QStringList rgbValues = kde.value(QStringLiteral("Colors:Window/BackgroundNormal")).toStringList();
    if (rgbValues.size() >= 3) {
        const QColor window(rgbValues[0].toInt(), rgbValues[1].toInt(), rgbValues[2].toInt());
        return window.lightness() < 128 ? 1 : 0;
    }
    const QString name = kde.value(QStringLiteral("ColorScheme")).toString();
    if (!name.isEmpty())
        return name.contains(QLatin1String("dark"), Qt::CaseInsensitive) ? 1 : 0;
    return -1;
}

int portalScheme()
{
#ifdef KAINT_HAVE_DBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return -1;
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("ReadOne"));
    call << QStringLiteral("org.freedesktop.appearance") << QStringLiteral("color-scheme");
    const QDBusMessage reply = bus.call(call, QDBus::Block, 400);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return -1;
    QVariant value = reply.arguments().constFirst();
    while (value.metaType() == QMetaType::fromType<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    const uint scheme = value.toUInt();
    return scheme == 1 ? 1 : scheme == 2 ? 0 : -1;
#else
    return -1;
#endif
}

int gtkScheme()
{
    const QString file = QStandardPaths::locate(QStandardPaths::GenericConfigLocation, QStringLiteral("gtk-3.0/settings.ini"));
    if (file.isEmpty())
        return -1;
    const QSettings gtk(file, QSettings::IniFormat);
    if (gtk.value(QStringLiteral("Settings/gtk-application-prefer-dark-theme")).toString() == QLatin1String("1"))
        return 1;
    const QString name = gtk.value(QStringLiteral("Settings/gtk-theme-name")).toString();
    if (!name.isEmpty())
        return name.contains(QLatin1String("dark"), Qt::CaseInsensitive) ? 1 : 0;
    return -1;
}

// Windows: "Elegir el modo de aplicación" (AppsUseLightTheme en el registro).
int windowsScheme()
{
#ifdef Q_OS_WIN
    const QSettings personalize(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\"
                                               "Themes\\Personalize"),
                                QSettings::NativeFormat);
    const QVariant light = personalize.value(QStringLiteral("AppsUseLightTheme"));
    if (light.isValid())
        return light.toInt() == 0 ? 1 : 0;
#endif
    return -1;
}

// Lo que dice Qt (en Android, el modo oscuro del sistema; también en macOS): 1 oscuro, 0 claro, -1 no
// se sabe. En Android, si Qt no lo sabe, el modo noche de la configuración de la app.
int qtScheme()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (const QStyleHints* hints = QGuiApplication::styleHints()) {
        if (hints->colorScheme() == Qt::ColorScheme::Dark)
            return 1;
        if (hints->colorScheme() == Qt::ColorScheme::Light)
            return 0;
    }
#endif
#ifdef Q_OS_ANDROID
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (context.isValid()) {
        const QJniObject resources = context.callObjectMethod("getResources", "()Landroid/content/res/Resources;");
        const QJniObject config = resources.isValid()
                                      ? resources.callObjectMethod("getConfiguration", "()Landroid/content/res/Configuration;")
                                      : QJniObject();
        if (config.isValid()) {
            // Configuration.UI_MODE_NIGHT_MASK (0x30): UI_MODE_NIGHT_YES (0x20) o UI_MODE_NIGHT_NO (0x10).
            const int night = config.getField<jint>("uiMode") & 0x30;
            if (night == 0x20)
                return 1;
            if (night == 0x10)
                return 0;
        }
    }
#endif
    return -1;
}

int readSystemScheme()
{
#ifdef Q_OS_ANDROID
    // En Android, el modo oscuro del sistema (antes «Usar el tema del sistema» salía siempre claro:
    // solo se miraban Windows, Plasma, el portal y GTK).
    return qtScheme();
#endif
    // En Windows manda el registro; en Plasma, kdeglobals (cambia al aplicar el esquema); si no,
    // el portal de freedesktop y la configuración de GTK.
    int scheme = windowsScheme();
    if (scheme >= 0)
        return scheme;
    scheme = onKde() ? kdeScheme() : -1;
    if (scheme < 0)
        scheme = portalScheme();
    if (scheme < 0)
        scheme = kdeScheme();
    if (scheme < 0)
        scheme = gtkScheme();
    // Y si no, lo que diga Qt (macOS y otros sistemas).
    if (scheme < 0)
        scheme = qtScheme();
    return scheme;
}

QString configStamp()
{
    QString stamp;
    for (const QString& file : {kdeglobals(), QStandardPaths::locate(QStandardPaths::GenericConfigLocation,
                                                                    QStringLiteral("gtk-3.0/settings.ini"))}) {
        const QFileInfo info(file);
        if (!file.isEmpty() && info.exists())
            stamp += QStringLiteral("%1:%2:%3;").arg(file).arg(info.lastModified().toMSecsSinceEpoch()).arg(info.size());
    }
    return stamp;
}

#ifdef Q_OS_WIN
class AccentWatcher : public QAbstractNativeEventFilter {
public:
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override
    {
        if (type != "windows_generic_MSG")
            return false;
        const UINT msg = static_cast<const MSG*>(message)->message;
        if (msg == WM_DWMCOLORIZATIONCOLORCHANGED || msg == WM_SETTINGCHANGE) {
            // Llega una vez por ventana: se comprueba una sola vez, un poco después.
            if (!m_timer) {
                m_timer = new QTimer(notifier());
                m_timer->setSingleShot(true);
                m_timer->setInterval(200);
                QObject::connect(m_timer, &QTimer::timeout, notifier(), &Notifier::systemSettingChanged);
            }
            m_timer->start();
        }
        return false;
    }

private:
    QTimer* m_timer = nullptr;
};

// Diálogos y demás ventanas: barra de título del sistema en el modo claro u oscuro del tema (la
// ventana principal la ajusta ella misma, con la franja de los menús).
bool ownTitleBar(const QWidget* w)
{
    const Qt::WindowType type = w->windowType();
    return w->isWindow() && (type == Qt::Window || type == Qt::Dialog) && !w->inherits("QMainWindow");
}

class DialogTitleBars : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Show && watched->isWidgetType() && ownTitleBar(static_cast<QWidget*>(watched)))
            styleTitleBar(static_cast<QWidget*>(watched), QColor());
        return false;
    }
};
#endif

// La paleta del tema para toda la aplicación. Qt también pone paletas propias del sistema a
// algunas clases (botones, casillas, menús, etiquetas...), que mandan sobre la de la aplicación: con
// Windows en modo oscuro son oscuras, y las casillas y los botones de opción salían con el texto
// blanco sobre los temas claros (Windows 7, por ejemplo). Esas clases llevan también la del tema.
void setAppPalette(const QPalette& pal)
{
    QApplication::setPalette(pal);
    static const char* const kThemedClasses[] = {"QToolButton", "QAbstractButton", "QCheckBox", "QRadioButton",
                                                 "QHeaderView", "QAbstractItemView", "QMessageBoxLabel", "QTabBar",
                                                 "QLabel", "QGroupBox", "QMenu", "QMenuBar", "QTextEdit",
                                                 "QTextControl", "QLineEdit", "QComboBox", "QAbstractSpinBox"};
    for (const char* name : kThemedClasses)
        if (QApplication::palette(name) != pal)
            QApplication::setPalette(pal, name);
    if (QToolTip::palette() != pal)
        QToolTip::setPalette(pal);
}

// Cuando cambia el tema del escritorio (el modo oscuro de Windows, por ejemplo), Qt vuelve a poner
// las paletas del sistema a esas clases: se repone la del tema de Kaint.
class PaletteGuard : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::ThemeChange && !m_pending && g_current != Scheme::Kde && g_fusion) {
            m_pending = true;
            QTimer::singleShot(0, this, [this] {
                m_pending = false;
                if (g_current != Scheme::Kde)
                    setAppPalette(palette(g_active));
            });
        }
        return false;
    }

private:
    bool m_pending = false;
};

// Pulsar Alt muestra el subrayado de las letras de acceso (como en Windows); un clic o cerrar los
// menús lo vuelve a quitar.
class AltShortcuts : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        switch (event->type()) {
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Alt)
                set(true);
            break;
        case QEvent::KeyRelease:
            // Al soltar Alt sin un menú abierto (con uno, sigue mientras se navega con el teclado).
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Alt && !QApplication::activePopupWidget())
                set(false);
            break;
        case QEvent::MouseButtonPress:
            set(false);
            break;
        case QEvent::Hide:
            if (qobject_cast<QMenu*>(watched))
                QTimer::singleShot(0, this, [this] {
                    if (!QApplication::activePopupWidget())
                        set(false);
                });
            break;
        default:
            break;
        }
        return false;
    }

private:
    void set(bool on)
    {
        if (on == g_altShortcuts)
            return;
        g_altShortcuts = on;
        if (g_underlineAlways)
            return;
        for (QWidget* w : QApplication::allWidgets())
            if (w->isVisible() && (qobject_cast<QMenuBar*>(w) || qobject_cast<QMenu*>(w) || qobject_cast<QAbstractButton*>(w)))
                w->update();
    }
};

void installAltShortcuts()
{
    static bool installed = false;
    if (installed || !qApp)
        return;
    installed = true;
    qApp->installEventFilter(new AltShortcuts(notifier()));
    qApp->installEventFilter(new PaletteGuard(notifier()));
}

void watchSystem()
{
    if (g_watcher || !QCoreApplication::instance())
        return;
    g_watcher = new QFileSystemWatcher(notifier());
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    g_watcher->addPath(config);
    if (!kdeglobals().isEmpty())
        g_watcher->addPath(kdeglobals());
    // Plasma reescribe kdeglobals con otro archivo: se vuelve a vigilar tras cada cambio. La
    // carpeta cambia también por otros programas; solo cuenta si cambió kdeglobals o GTK.
    g_configStamp = configStamp();
    auto changed = [] {
        if (!kdeglobals().isEmpty() && !g_watcher->files().contains(kdeglobals()))
            g_watcher->addPath(kdeglobals());
        QTimer::singleShot(150, notifier(), [] {
            const QString stamp = configStamp();
            if (stamp == g_configStamp)
                return;
            g_configStamp = stamp;
            notifier()->systemSettingChanged();
        });
    };
    QObject::connect(g_watcher, &QFileSystemWatcher::fileChanged, notifier(), changed);
    QObject::connect(g_watcher, &QFileSystemWatcher::directoryChanged, notifier(), changed);
    // Windows (y cualquier plataforma que lo avise): el cambio de modo claro u oscuro.
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, notifier(),
                     &Notifier::systemSettingChanged);
#ifdef Q_OS_WIN
    // El color de énfasis y si va en las barras de título: Windows lo avisa a cada ventana.
    static AccentWatcher accentWatcher;
    qApp->installNativeEventFilter(&accentWatcher);
    qApp->installEventFilter(new DialogTitleBars(notifier()));
#endif
#ifdef KAINT_HAVE_DBUS
    QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                                          QStringLiteral("/org/freedesktop/portal/desktop"),
                                          QStringLiteral("org.freedesktop.portal.Settings"),
                                          QStringLiteral("SettingChanged"), notifier(), SLOT(systemSettingChanged()));
#endif
}

// Fuente del escritorio: sin su configuración, Qt usaría la suya.
QFont desktopFont()
{
    const QString file = kdeglobals();
    if (!file.isEmpty()) {
        const QSettings kde(file, QSettings::IniFormat);
        const QString description = kde.value(QStringLiteral("font")).toStringList().join(QLatin1Char(','));
        QFont font;
        if (!description.isEmpty() && font.fromString(description))
            return font;
    }
    QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    // Android da la letra en píxeles: pointSizeF() vale entonces -1 y lo que se hace más pequeño o
    // más grande a partir de él (el reloj del editor de GIF, los textos pequeños...) salía con
    // tamaños sin sentido. Se pasa a puntos (el mismo tamaño).
    if (font.pointSizeF() <= 0 && font.pixelSize() > 0)
        font.setPointSizeF(QFontInfo(font).pointSizeF());
    return font;
}

// Tema de KDE descrito con la paleta del sistema (para lo que Kaint pinta por su cuenta).
Spec fromPalette(const QPalette& p)
{
    Spec s = preset(p.color(QPalette::Window).lightness() < 128);
    s.accent = p.color(QPalette::Highlight);
    s.window = s.menuBar = s.toolBar = s.statusBar = s.panel = p.color(QPalette::Window);
    s.text = s.menuBarText = p.color(QPalette::WindowText);
    s.base = p.color(QPalette::Base);
    s.button = p.color(QPalette::Button);
    s.border = p.color(QPalette::Mid);
    s.panelTitle = p.color(QPalette::Highlight);
    s.panelTitleText = p.color(QPalette::HighlightedText);
    s.selection = s.selectionBorder = p.color(QPalette::Highlight);
    s.hover = p.color(QPalette::Highlight).lighter(130);
    QColor window = p.color(QPalette::Window);
    window.setAlpha(255);
    s.workspace = s.dark ? window.darker(135) : window.darker(112);
    return s;
}

// Marcas de casillas y botones de opción y flechas de los desplegables para la hoja de estilo:
// SVG en la caché, uno por color.
QString indicatorImage(const char* kind, const QColor& color)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/theme-1");
    const QString file = QStringLiteral("%1/%2-%3.svg").arg(dir, QLatin1String(kind), color.name().mid(1));
    if (QFile::exists(file))
        return file;
    const QString line = QStringLiteral("<path d='%2' fill='none' stroke='%1' stroke-width='%3' stroke-linecap='round' "
                                        "stroke-linejoin='round'/>");
    QString shape;
    if (qstrcmp(kind, "check") == 0)
        shape = line.arg(QStringLiteral("%1"), QStringLiteral("M3.5 8.5l3 3 6-7"), QStringLiteral("2"));
    else if (qstrcmp(kind, "partial") == 0)
        shape = QStringLiteral("<rect x='4' y='7' width='8' height='2' fill='%1'/>");
    else if (qstrcmp(kind, "dot") == 0)
        shape = QStringLiteral("<circle cx='8' cy='8' r='3.5' fill='%1'/>");
    else if (qstrcmp(kind, "up") == 0)
        shape = line.arg(QStringLiteral("%1"), QStringLiteral("M3.5 10.5l4.5-4.5 4.5 4.5"), QStringLiteral("1.6"));
    else if (qstrcmp(kind, "left") == 0)
        shape = line.arg(QStringLiteral("%1"), QStringLiteral("M10.5 3.5l-4.5 4.5 4.5 4.5"), QStringLiteral("1.6"));
    else if (qstrcmp(kind, "right") == 0)
        shape = line.arg(QStringLiteral("%1"), QStringLiteral("M5.5 3.5l4.5 4.5-4.5 4.5"), QStringLiteral("1.6"));
    else if (qstrcmp(kind, "tri-up") == 0)
        shape = QStringLiteral("<path d='M4 10.5h8l-4-5z' fill='%1'/>");
    else if (qstrcmp(kind, "tri-down") == 0)
        shape = QStringLiteral("<path d='M4 5.5h8l-4 5z' fill='%1'/>");
    else if (qstrcmp(kind, "tri-left") == 0)
        shape = QStringLiteral("<path d='M10.5 4v8l-5-4z' fill='%1'/>");
    else if (qstrcmp(kind, "tri-right") == 0)
        shape = QStringLiteral("<path d='M5.5 4v8l5-4z' fill='%1'/>");
    else
        shape = line.arg(QStringLiteral("%1"), QStringLiteral("M3.5 5.5l4.5 4.5 4.5-4.5"), QStringLiteral("1.6"));
    QDir().mkpath(dir);
    QFile f(file);
    if (f.open(QIODevice::WriteOnly))
        f.write(QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>%1</svg>")
                    .arg(shape.arg(color.name()))
                    .toUtf8());
    return file;
}

QString iconThemeFor(const Spec& s)
{
    if (!s.iconTheme.isEmpty())
        return s.iconTheme;
    return Icons::breezeTheme(s.dark);
}

// Bordes clásicos en relieve, como 98.css: claro arriba y a la izquierda, oscuro abajo y a la
// derecha (al revés en lo hundido: campos, botones pulsados).
QString classicStyleSheet(const Spec& s)
{
    const QColor face = s.button;
    const QColor hi = mix(face, Qt::white, 0.9);
    const QColor light = mix(face, Qt::white, 0.5);
    const QColor shadow = mix(face, Qt::black, 0.33);
    const QColor dark = mix(face, Qt::black, 0.95);
    const QString raised = QStringLiteral("border-style: solid; border-width: 2px; border-color: %1 %2 %2 %1; border-radius: 0;")
                               .arg(css(hi), css(dark));
    const QString sunken = QStringLiteral("border-style: solid; border-width: 2px; border-color: %1 %2 %2 %1; border-radius: 0;")
                               .arg(css(shadow), css(hi));
    const QString thinRaised = QStringLiteral("border-style: solid; border-width: 1px; border-color: %1 %2 %2 %1; border-radius: 0;")
                                   .arg(css(hi), css(shadow));
    const QString thinSunken = QStringLiteral("border-style: solid; border-width: 1px; border-color: %1 %2 %2 %1; border-radius: 0;")
                                   .arg(css(shadow), css(hi));
    const QColor selectedText = contrast(s.selection);
    QString qss = QStringLiteral(R"(
QToolButton, QToolButton:hover:!checked:!pressed { background: transparent; border: 1px solid transparent; border-radius: 0; }
QToolButton:disabled { color: %4; }
QToolButton:hover { %5 }
QToolButton:checked, QToolButton:pressed { background: %6; %7 }
QLineEdit, QAbstractSpinBox, QPlainTextEdit, QTextEdit, QComboBox, QComboBox:editable, QListView, QTreeView,
QTableView { background: %8; %3 }
QComboBox:hover, QComboBox:on, QLineEdit:focus, QAbstractSpinBox:focus { %3 }
QComboBox::drop-down { background: %1; %2 width: 13px; }
QComboBox::down-arrow { image: url("%9"); }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { background: %1; %5 width: 14px; }
QAbstractSpinBox::up-button:pressed, QAbstractSpinBox::down-button:pressed { background: %1; %7 }
QAbstractSpinBox::up-arrow { image: url("%10"); }
QAbstractSpinBox::down-arrow { image: url("%9"); }
)")
                      .arg(css(face), raised, sunken, css(shadow), thinRaised, css(light), thinSunken, css(s.base),
                           indicatorImage("tri-down", s.text))
                      .arg(indicatorImage("tri-up", s.text));

    qss += QStringLiteral(R"(
QMenuBar { background: %1; border: none; border-radius: 0; padding: 1px; }
QMenuBar::item { border: none; border-radius: 0; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: %2; color: %3; border: none; }
QMenu { background: %4; %5 padding: 1px; }
QMenu::item { border: none; border-radius: 0; padding: 3px 20px 3px 20px; }
QMenu::item:selected { background: %2; color: %3; border: none; }
QMenu::separator { height: 0px; border-top: 1px solid %6; border-bottom: 1px solid %7; margin: 3px 2px; }
QToolTip { background: #ffffe1; color: #000000; border: 1px solid #000000; }
QToolBar::separator { background: %6; width: 1px; height: 1px; border-right: 1px solid %7; margin: 3px 3px; }
QStatusBar::item { %8 }
QHeaderView::section { background: %4; %9 }
QGroupBox { border: 2px groove %4; margin-top: 8px; padding-top: 6px; }
QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; }
FloatingPanel QAbstractItemView { background: %10; %11 }
QAbstractItemView, QComboBox QAbstractItemView { selection-background-color: %2; selection-color: %3; }
QListView::item:selected, QTreeView::item:selected { background: %2; color: %3; border: none; }
QLineEdit, QAbstractSpinBox, QPlainTextEdit, QTextEdit { selection-background-color: %2; selection-color: %3; }
)")
               .arg(css(s.menuBar), css(s.selection), css(selectedText), css(face), raised, css(shadow), css(hi), thinSunken,
                    thinRaised)
               .arg(css(s.base), sunken);

    qss += QStringLiteral(R"(
QScrollBar:vertical { background: %1; width: 16px; margin: 16px 0 16px 0; border: none; }
QScrollBar:horizontal { background: %1; height: 16px; margin: 0 16px 0 16px; border: none; }
QScrollBar::handle { background: %2; %3 }
QScrollBar::handle:vertical { min-height: 16px; margin: 0; }
QScrollBar::handle:horizontal { min-width: 16px; margin: 0; }
QScrollBar::handle:hover { background: %2; }
QScrollBar::add-line, QScrollBar::sub-line { background: %2; %3 subcontrol-origin: margin; }
QScrollBar::add-line:vertical { height: 12px; width: 12px; subcontrol-position: bottom; }
QScrollBar::sub-line:vertical { height: 12px; width: 12px; subcontrol-position: top; }
QScrollBar::add-line:horizontal { width: 12px; height: 12px; subcontrol-position: right; }
QScrollBar::sub-line:horizontal { width: 12px; height: 12px; subcontrol-position: left; }
QScrollBar::up-arrow { image: url("%4"); width: 10px; height: 10px; }
QScrollBar::down-arrow { image: url("%5"); width: 10px; height: 10px; }
QScrollBar::left-arrow { image: url("%6"); width: 10px; height: 10px; }
QScrollBar::right-arrow { image: url("%7"); width: 10px; height: 10px; }
QSlider::groove:horizontal { height: 2px; background: %8; %9 }
QSlider::groove:vertical { width: 2px; background: %8; %9 }
QSlider::handle:horizontal { background: %2; %3 width: 9px; margin: -9px 0; }
QSlider::handle:vertical { background: %2; %3 height: 9px; margin: 0 -9px; }
QSlider::handle:hover { background: %2; }
QProgressBar { background: %10; %11 color: %12; }
QProgressBar::chunk { background: %13; width: 10px; margin: 2px; }
)")
               .arg(css(light), css(face), raised, indicatorImage("tri-up", s.text), indicatorImage("tri-down", s.text),
                    indicatorImage("tri-left", s.text), indicatorImage("tri-right", s.text), css(dark), thinSunken)
               .arg(css(s.base), sunken, css(s.text), css(s.selection));

    qss += QStringLiteral(R"(
QTabWidget::pane { background: %1; %2 top: -2px; }
QTabBar::tab { background: %1; border-style: solid; border-width: 2px 2px 0 2px; border-color: %3 %4 %4 %3;
               border-radius: 0; padding: 3px 10px; margin-right: 0; }
QTabBar::tab:!selected { margin-top: 2px; }
QCheckBox::indicator, QAbstractItemView::indicator, QGroupBox::indicator { background: %5; %6 width: 9px; height: 9px; }
QCheckBox::indicator:checked, QAbstractItemView::indicator:checked, QGroupBox::indicator:checked {
    background: %5; border-color: %7 %3 %3 %7; image: url("%8"); }
QRadioButton::indicator { background: %5; %6 border-radius: 6px; width: 8px; height: 8px; }
QRadioButton::indicator:checked { background: %5; image: url("%9"); }
QCheckBox::indicator:hover, QRadioButton::indicator:hover { border-color: %7 %3 %3 %7; }
)")
               .arg(css(face), raised, css(hi), css(dark), css(s.base), sunken, css(shadow),
                    indicatorImage("check", s.text), indicatorImage("dot", s.text));
    return qss;
}

} // namespace

namespace {

bool classicButtons()
{
    return g_current != Scheme::Kde && g_active.classic;
}

// Estilo de la aplicación: Fusion, salvo los botones con bordes clásicos, que llevan el doble
// relieve de 98.css, el marco negro del botón por defecto y el foco punteado de Windows 98.
class KaintStyle : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* p, const QWidget* widget) const override
    {
        // El «corte» de la tira de imágenes: lo pinta ella misma (sus flechas, encima de las miniaturas).
        if ((element == PE_IndicatorTabTear || element == PE_IndicatorTabTearRight) && widget
            && widget->objectName() == QLatin1String("ImageStrip"))
            return;
        // Flechas de desplazamiento de la tira de imágenes: las de Paint.NET.
        if ((element == PE_IndicatorArrowLeft || element == PE_IndicatorArrowRight) && widget
            && (widget->objectName() == QLatin1String("ImageStrip")
                || (widget->parentWidget() && widget->parentWidget()->objectName() == QLatin1String("ImageStrip")))) {
            const QIcon icon = Icons::named(element == PE_IndicatorArrowLeft ? QStringLiteral("strip-scroll-left")
                                                                              : QStringLiteral("strip-scroll-right"));
            if (!icon.isNull()) {
                const int side = std::min({option->rect.width(), option->rect.height(), 18});
                icon.paint(p, QRect(QPoint(0, 0), QSize(side, side)).translated(option->rect.center() - QPoint(side / 2, side / 2)),
                           Qt::AlignCenter, option->state & State_Enabled ? QIcon::Normal : QIcon::Disabled);
                return;
            }
        }
        if (classicButtons()) {
            if (element == PE_PanelButtonCommand) {
                drawClassicButton(option, p);
                return;
            }
            if (element == PE_FrameDefaultButton)
                return;
            if (element == PE_FrameFocusRect && qobject_cast<const QAbstractButton*>(widget)) {
                QPen dotted(option->palette.color(QPalette::ButtonText), 1, Qt::DotLine);
                p->save();
                p->setPen(dotted);
                p->setBrush(Qt::NoBrush);
                p->drawRect(option->rect.adjusted(1, 1, -2, -2));
                p->restore();
                return;
            }
        }
        QProxyStyle::drawPrimitive(element, option, p, widget);
    }

    void drawControl(ControlElement element, const QStyleOption* option, QPainter* p, const QWidget* widget) const override
    {
        // La esquina para cambiar el tamaño de la ventana (solo se ve en modo ventana): seis
        // puntitos en escalera, como en Windows 10 y paint.js, en vez de las rayas de Fusion.
        if (element == CE_SizeGrip) {
            const auto* grip = qstyleoption_cast<const QStyleOptionSizeGrip*>(option);
            const Qt::Corner corner = grip ? grip->corner : Qt::BottomRightCorner;
            QColor dot = option->palette.color(QPalette::WindowText);
            dot.setAlphaF(0.55);
            p->save();
            p->setRenderHint(QPainter::Antialiasing, false);
            const QRect r = option->rect;
            constexpr int kDot = 2, kStep = 4;
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col <= row; ++col) {
                    // Desde la esquina: la fila de abajo tiene tres, la de arriba uno.
                    int x = r.right() - 2 - (col * kStep) - kDot + 1;
                    int y = r.bottom() - 2 - ((2 - row) * kStep) - kDot + 1;
                    if (corner == Qt::BottomLeftCorner || corner == Qt::TopLeftCorner)
                        x = r.left() + 2 + col * kStep;
                    if (corner == Qt::TopLeftCorner || corner == Qt::TopRightCorner)
                        y = r.top() + 2 + (2 - row) * kStep;
                    p->fillRect(QRect(x, y, kDot, kDot), dot);
                }
            p->restore();
            return;
        }
        QProxyStyle::drawControl(element, option, p, widget);
    }

    // Paint.NET: los deslizadores con su tirador azul con punta (hacia abajo, o a la derecha en los
    // verticales) sobre un riel fino.
    void drawComplexControl(ComplexControl control, const QStyleOptionComplex* option, QPainter* p,
                            const QWidget* widget) const override
    {
        if (control == CC_Slider && paintNetSliders()) {
            if (const auto* slider = qstyleoption_cast<const QStyleOptionSlider*>(option)) {
                paintSlider(slider, p, widget);
                return;
            }
        }
        QProxyStyle::drawComplexControl(control, option, p, widget);
    }

    int pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override
    {
        if (paintNetSliders()) {
            if (metric == PM_SliderLength)
                return 11;
            if (metric == PM_SliderThickness || metric == PM_SliderControlThickness)
                return 20;
        }
        if (classicButtons() && (metric == PM_ButtonShiftHorizontal || metric == PM_ButtonShiftVertical))
            return 1;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }

    QRect subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const override
    {
        // Tira de imágenes, como en Paint.NET: una flecha en cada borde que indica hacia qué lado
        // quedan más imágenes (la pinta y la pulsa la tira). Los botones de Qt, que pondría juntos
        // a la derecha, quedan sin ancho; sus huecos de los bordes (los del «corte») se reservan.
        if (widget && widget->objectName() == QLatin1String("ImageStrip")) {
            const QRect r = option->rect;
            constexpr int kArrow = 16;
            if (element == SE_TabBarScrollLeftButton || element == SE_TabBarScrollRightButton)
                return QRect(r.right() + 1, r.top(), 0, r.height());
            if (element == SE_TabBarTearIndicatorLeft)
                return QRect(r.left(), r.top(), kArrow, r.height());
            if (element == SE_TabBarTearIndicatorRight)
                return QRect(r.right() + 1 - kArrow, r.top(), kArrow, r.height());
        }
        return QProxyStyle::subElementRect(element, option, widget);
    }

    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget, QStyleHintReturn* data) const override
    {
        // Las listas largas (las fuentes) se abren debajo, con barra de desplazamiento, en vez de
        // como un menú con flechas para desplazarse.
        if (hint == SH_ComboBox_Popup && widget && widget->property("kaintScrollableList").toBool())
            return 0;
        // Con los temas Windows 98, XP y 7, como en Windows: la lista se abre debajo del cuadro, con
        // la selección azul de la lista, no como un menú encima.
        if (hint == SH_ComboBox_Popup && g_current != Scheme::Kde && (g_active.classic || g_active.xp || g_active.win7))
            return 0;
        // Como en Windows: las letras de acceso, subrayadas solo con Alt (o siempre, en Configuración).
        if (hint == SH_UnderlineShortcut)
            return g_underlineAlways || g_altShortcuts ? 1 : 0;
        return QProxyStyle::styleHint(hint, option, widget, data);
    }

private:
    static bool paintNetSliders() { return paintNetLook() && !g_active.classic; }

    // El deslizador del zum de la barra de estado, como el de Paint.NET 5: un riel fino, el tirador
    // gris claro con la punta abajo y, con el puntero encima o al arrastrarlo, el tirador azul (más
    // intenso al pulsarlo) y una marca en el centro del riel.
    void paintZoomSlider(const QStyleOptionSlider* opt, QPainter* p, const QWidget* widget) const
    {
        const QRect groove = subControlRect(CC_Slider, opt, SC_SliderGroove, widget);
        const QRect handle = subControlRect(CC_Slider, opt, SC_SliderHandle, widget);
        const bool dark = isDark();
        const bool enabled = opt->state & State_Enabled;
        // Pulsado también al mantener el clic en el riel, lejos del tirador (avanza hasta el puntero):
        // azul como al arrastrarlo.
        const bool pressed = enabled && (opt->state & State_Sunken) && (opt->activeSubControls & (SC_SliderHandle | SC_SliderGroove));
        const bool hover = enabled && (opt->state & State_MouseOver);
        p->save();
        const int cy = handle.top() + handle.height() / 2 - 2;
        const QColor rail = dark ? QColor(0xe6, 0xe6, 0xe6) : QColor(0x80, 0x80, 0x80);
        p->fillRect(QRect(groove.left() + 2, cy, groove.width() - 4, 2), enabled ? rail : rail.darker(150));
        // La marca del centro, siempre (no solo con el puntero encima).
        const int cx = groove.left() + groove.width() / 2;
        p->fillRect(QRect(cx, cy - 5, 1, 12), enabled ? rail : rail.darker(150));
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(handle).adjusted(0.5, 1.5, -0.5, -0.5);
        const qreal tip = r.width() / 2;
        QPainterPath shape;
        shape.moveTo(r.left(), r.top() + 2);
        shape.quadTo(r.left(), r.top(), r.left() + 2, r.top());
        shape.lineTo(r.right() - 2, r.top());
        shape.quadTo(r.right(), r.top(), r.right(), r.top() + 2);
        shape.lineTo(r.right(), r.bottom() - tip);
        shape.lineTo(r.center().x(), r.bottom());
        shape.lineTo(r.left(), r.bottom() - tip);
        shape.closeSubpath();
        QLinearGradient fill(r.topLeft(), r.bottomLeft());
        QColor border;
        if (pressed) {
            fill.setColorAt(0, QColor(0xe1, 0xf1, 0xfd));
            fill.setColorAt(1, QColor(0x3d, 0x9a, 0xe2));
            border = QColor(0x1f, 0x6f, 0xc5);
        } else if (hover) {
            fill.setColorAt(0, QColor(0xf4, 0xfa, 0xff));
            fill.setColorAt(1, QColor(0xbf, 0xe0, 0xf8));
            border = QColor(0x2f, 0x7f, 0xd0);
        } else {
            fill.setColorAt(0, QColor(0xfa, 0xfa, 0xfa));
            fill.setColorAt(1, QColor(0xd2, 0xd2, 0xd2));
            border = QColor(0x8c, 0x8c, 0x8c);
        }
        if (!enabled) {
            fill = QLinearGradient();
            border = QColor(0x8c, 0x8c, 0x8c);
        }
        p->setPen(QPen(border, 1));
        p->setBrush(enabled ? QBrush(fill) : QBrush(QColor(0xb0, 0xb0, 0xb0)));
        p->drawPath(shape);
        p->restore();
    }

    void paintSlider(const QStyleOptionSlider* opt, QPainter* p, const QWidget* widget) const
    {
        if (widget && widget->objectName() == QLatin1String("ZoomSlider") && opt->orientation == Qt::Horizontal) {
            paintZoomSlider(opt, p, widget);
            return;
        }
        const bool horizontal = opt->orientation == Qt::Horizontal;
        const QRect groove = subControlRect(CC_Slider, opt, SC_SliderGroove, widget);
        QRect handle = subControlRect(CC_Slider, opt, SC_SliderHandle, widget);
        const bool dark = isDark();
        p->save();
        const bool enabled = opt->state & State_Enabled;
        // El riel de Paint.NET: 4 px blancos con un borde gris claro de 1 px, cruzando el tirador
        // por la mitad (no por arriba: así el tirador no se ve colgando por debajo del riel).
        const QColor trackBorder = dark ? QColor(0xd6, 0xd6, 0xd6) : QColor(0xc4, 0xc4, 0xc4);
        QColor trackFill = Qt::white;
        if (!enabled)
            trackFill = dark ? QColor(0x9a, 0x9a, 0x9a) : QColor(0xf0, 0xf0, 0xf0);
        constexpr int kTrack = 4;
        QRect track;
        if (horizontal) {
            const int y = handle.top() + (handle.height() - kTrack) / 2;
            track = QRect(groove.left() + 2, y, groove.width() - 4, kTrack);
        } else {
            const int x = handle.left() + (handle.width() - kTrack) / 2;
            track = QRect(x, groove.top() + 2, kTrack, groove.height() - 4);
        }
        // Sin el riel cuando el deslizador lo pinta él (los degradados de Matiz y saturación).
        if (opt->subControls & SC_SliderGroove) {
            p->fillRect(track, trackBorder);
            p->fillRect(track.adjusted(1, 1, -1, -1), trackFill);
        }
        p->setRenderHint(QPainter::Antialiasing);
        const bool active = opt->activeSubControls & SC_SliderHandle;
        QColor fill = g_active.accent.isValid() ? g_active.accent : QColor(0x00, 0x78, 0xd7);
        if (!enabled)
            fill = dark ? QColor(0x5a, 0x5a, 0x5a) : QColor(0xcc, 0xcc, 0xcc);
        else if (active && (opt->state & State_Sunken))
            fill = dark ? fill.lighter(125) : QColor(0xcc, 0xcc, 0xcc);
        else if (active && (opt->state & State_MouseOver))
            fill = dark ? fill.lighter(140) : QColor(0x17, 0x17, 0x17);
        // Rectángulo con la punta en medio del lado de abajo (o del derecho). Los lados rectos van
        // por el borde de los píxeles (nítidos, sin el filo oscuro del suavizado): solo la punta
        // se suaviza, como en Paint.NET.
        const QRectF r = QRectF(handle);
        QPolygonF shape;
        if (horizontal) {
            const qreal tip = (r.width() - 1) / 2;
            shape << r.topLeft() << r.topRight() << QPointF(r.right(), r.bottom() - tip) << QPointF(r.center().x(), r.bottom())
                  << QPointF(r.left(), r.bottom() - tip);
        } else {
            const qreal tip = (r.height() - 1) / 2;
            shape << r.topLeft() << QPointF(r.right() - tip, r.top()) << QPointF(r.right(), r.center().y())
                  << QPointF(r.right() - tip, r.bottom()) << r.bottomLeft();
        }
        p->setPen(Qt::NoPen);
        p->setBrush(fill);
        p->drawPolygon(shape);
        p->restore();
    }

    static void drawClassicButton(const QStyleOption* option, QPainter* p)
    {
        const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option);
        const bool down = option->state & (State_Sunken | State_On);
        const bool isDefault = button && (button->features & QStyleOptionButton::DefaultButton);
        const QColor face = option->palette.color(QPalette::Button);
        const QColor hi = mix(face, Qt::white, 0.9), light = mix(face, Qt::white, 0.5);
        const QColor shadow = mix(face, Qt::black, 0.33), dark = mix(face, Qt::black, 0.95);
        QRect r = option->rect;
        p->save();
        p->setRenderHint(QPainter::Antialiasing, false);
        p->fillRect(r, face);
        if (isDefault) {
            p->setPen(dark);
            p->drawRect(r.adjusted(0, 0, -1, -1));
            r.adjust(1, 1, -1, -1);
        }
        auto bevel = [p](const QRect& box, const QColor& topLeft, const QColor& bottomRight) {
            p->setPen(topLeft);
            p->drawLine(box.topLeft(), box.topRight() - QPoint(1, 0));
            p->drawLine(box.topLeft(), box.bottomLeft() - QPoint(0, 1));
            p->setPen(bottomRight);
            p->drawLine(box.bottomLeft(), box.bottomRight());
            p->drawLine(box.topRight(), box.bottomRight());
        };
        const QRect outer = r.adjusted(0, 0, -1, -1), inner = r.adjusted(1, 1, -2, -2);
        if (down) {
            bevel(outer, dark, hi);
            bevel(inner, shadow, light);
        } else {
            bevel(outer, hi, dark);
            bevel(inner, light, shadow);
        }
        p->restore();
    }
};

QStyle* createStyle()
{
    return new KaintStyle(QStyleFactory::create(QStringLiteral("Fusion")));
}

} // namespace

// ---------------------------------------------------------------------------
// Temas de Paint.NET 4/5 en Windows 10 (colores tomados de sus capturas)

Spec preset(bool dark)
{
    Spec s;
    s.dark = dark;
    if (dark) {
        s.accent = rgb(0x0078d4);
        s.window = rgb(0x2b2b2b);
        s.text = rgb(0xf0f0f0);
        s.base = rgb(0x1e1e1e);
        s.button = rgb(0x3a3a3a);
        s.border = rgb(0x5f5f5f);
        s.menuBar = rgb(0x000000);
        s.menuBarText = rgb(0xf0f0f0);
        s.toolBar = rgb(0x202020);
        s.statusBar = rgb(0x202020);
        s.panel = rgb(0x262626);
        s.panelTitle = rgb(0x262626);
        s.panelTitleText = rgb(0xd6d6d6);
        s.panelClose = rgb(0xa84646);
        s.selection = rgb(0x1c476d);
        s.selectionBorder = rgb(0x2a6fb0);
        s.hover = rgb(0x3a3a3a);
        s.workspace = rgb(0x303030);
        s.radius = 4;
        s.panelTitleEnd = s.panelTitle;
    } else {
        s.accent = rgb(0x0078d7);
        s.window = rgb(0xf0f0f0);
        s.text = rgb(0x000000);
        s.base = rgb(0xffffff);
        s.button = rgb(0xe1e1e1);
        s.border = rgb(0xadadad);
        s.menuBar = rgb(0xffffff);
        s.menuBarText = rgb(0x000000);
        s.toolBar = rgb(0xffffff);
        s.statusBar = rgb(0xf3f3f3);
        s.panel = rgb(0xf0f0f0);
        s.panelTitle = rgb(0xf0f0f0);
        s.panelTitleText = rgb(0x3c3c3c);
        s.panelClose = rgb(0xc75050);
        s.selection = rgb(0xcce4f7);
        s.selectionBorder = rgb(0x3c7fb1);
        s.hover = rgb(0xe5f3ff);
        s.workspace = rgb(0xcfcfcf);
        s.radius = 0;
        s.panelTitleEnd = s.panelTitle;
    }
    return s;
}

// Windows 98, con los colores de 98.css (https://jdan.github.io/98.css/): gris con relieve,
// cabeceras azul marino en degradado y el escritorio verde azulado detrás de la imagen.
Spec windows98()
{
    Spec s;
    s.dark = false;
    s.accent = rgb(0x000080);
    s.window = rgb(0xc0c0c0);
    s.text = rgb(0x000000);
    s.base = rgb(0xffffff);
    s.button = rgb(0xc0c0c0);
    s.border = rgb(0x808080);
    s.menuBar = rgb(0xc0c0c0);
    s.menuBarText = rgb(0x000000);
    s.toolBar = rgb(0xc0c0c0);
    s.statusBar = rgb(0xc0c0c0);
    s.panel = rgb(0xc0c0c0);
    s.panelTitle = rgb(0x000080);
    s.panelTitleEnd = rgb(0x1084d0);
    s.panelTitleText = rgb(0xffffff);
    s.panelClose = rgb(0xc0c0c0);
    s.selection = rgb(0x000080);
    s.selectionBorder = rgb(0x000080);
    s.hover = rgb(0xc0c0c0);
    s.workspace = rgb(0x008080);
    s.radius = 0;
    s.buttonStyle = ButtonStyle::Framed;
    s.density = Density::Compact;
    s.classic = true;
    s.pixelFont = true;
    s.panelOpacity = 100;
    s.fontFamily = QStringLiteral("Microsoft Sans Serif");
    s.fontSize = 8;
    return s;
}

// Windows 7, con los colores de 7.css (https://khang-nd.github.io/7.css/, licencia MIT, © 2021
// Khang Nguyen Duy): gris claro, botones en degradado con el celeste de Aero bajo el puntero, la
// barra de título y las cabeceras en el azul claro de Aero Basic y la selección celeste.
Spec windows7()
{
    Spec s;
    s.dark = false;
    s.win7 = true;
    s.accent = rgb(0x3399ff);
    s.window = rgb(0xf0f0f0);
    s.text = rgb(0x222222);
    s.base = rgb(0xffffff);
    s.button = rgb(0xebebeb);
    s.border = rgb(0x8e8f8f);
    s.menuBar = rgb(0xb9d1ea);
    s.menuBarText = rgb(0x000000);
    s.toolBar = rgb(0xf1f4fa);
    s.statusBar = rgb(0xf0f0f0);
    s.panel = rgb(0xf0f0f0);
    s.panelTitle = rgb(0xc4d8ee);
    s.panelTitleEnd = rgb(0xa9c4e6);
    s.panelTitleText = rgb(0x000000);
    s.panelClose = rgb(0xc9503a);
    s.selection = rgb(0xd5e6fb);
    s.selectionBorder = rgb(0x7da2ce);
    s.hover = rgb(0xe8f2fd);
    s.workspace = rgb(0xc8d4e3);
    s.glass = rgb(0x7ea7d6);
    s.radius = 3;
    s.buttonStyle = ButtonStyle::Flat;
    s.density = Density::Normal;
    s.panelOpacity = 80;
    s.fontFamily = QStringLiteral("Segoe UI");
    s.fontSize = 9;
    return s;
}

// Windows 7 oscuro: el de Windows 7 con el cristal ahumado (como los temas oscuros de Aero) y los
// controles en grises oscuros.
Spec windows7Dark()
{
    Spec s = windows7();
    s.dark = true;
    s.accent = rgb(0x3399ff);
    s.window = rgb(0x2b2d30);
    s.text = rgb(0xe8e8e8);
    s.base = rgb(0x1e1f22);
    s.button = rgb(0x3a3d41);
    s.border = rgb(0x5a5f66);
    s.menuBar = rgb(0x2a3542);
    s.menuBarText = rgb(0xf0f0f0);
    s.toolBar = rgb(0x30343a);
    s.statusBar = rgb(0x2b2d30);
    s.panel = rgb(0x2b2d30);
    s.panelTitle = rgb(0x3a4a5e);
    s.panelTitleEnd = rgb(0x2c3a4c);
    s.panelTitleText = rgb(0xffffff);
    s.selection = rgb(0x26476b);
    s.selectionBorder = rgb(0x4f86c6);
    s.hover = rgb(0x2f3f52);
    s.workspace = rgb(0x1b1d20);
    s.glass = rgb(0x3a4452);
    return s;
}

// Windows 98 ALT: el clásico de Windows 2000 y XP, como Paint.NET en Windows XP con el estilo
// clásico (el gris #d4d0c8, las cabeceras de azul oscuro a celeste, Tahoma y el lienzo sobre gris).
Spec windows98Alt()
{
    Spec s = windows98();
    s.accent = rgb(0x0a246a);
    s.window = rgb(0xd4d0c8);
    s.button = rgb(0xd4d0c8);
    s.menuBar = rgb(0xd4d0c8);
    s.toolBar = rgb(0xd4d0c8);
    s.statusBar = rgb(0xd4d0c8);
    s.panel = rgb(0xd4d0c8);
    s.panelTitle = rgb(0x0a246a);
    s.panelTitleEnd = rgb(0xa6caf0);
    s.panelClose = rgb(0xd4d0c8);
    s.selection = rgb(0x0a246a);
    s.selectionBorder = rgb(0x0a246a);
    s.hover = rgb(0xd4d0c8);
    s.workspace = rgb(0x808080);
    s.pixelFont = false;
    s.fontFamily = QStringLiteral("Tahoma");
    s.fontSize = 8;
    return s;
}

// Windows XP (Luna), con los colores de XP.css (https://botoxparty.github.io/XP.css/, licencia MIT,
// © 2020 Adam Hammad y Jordan Scales): el beige #ece9d8, los botones con borde azul oscuro y las
// cabeceras de las ventanas en el azul de Luna.
Spec windowsXP()
{
    Spec s;
    s.dark = false;
    s.xp = true;
    s.accent = rgb(0x316ac5);
    s.window = rgb(0xece9d8);
    s.text = rgb(0x000000);
    s.base = rgb(0xffffff);
    s.button = rgb(0xf4f3ee);
    s.border = rgb(0x7f9db9);
    s.menuBar = rgb(0xece9d8);
    s.menuBarText = rgb(0x000000);
    s.toolBar = rgb(0xece9d8);
    s.statusBar = rgb(0xece9d8);
    s.panel = rgb(0xece9d8);
    s.panelTitle = rgb(0x0058e6);
    s.panelTitleEnd = rgb(0x3a8cf5);
    s.panelTitleText = rgb(0xffffff);
    s.panelClose = rgb(0xe0461d);
    s.selection = rgb(0x316ac5);
    s.selectionBorder = rgb(0x316ac5);
    s.hover = rgb(0xc1d2ee);
    s.workspace = rgb(0xa7a6aa);
    s.radius = 3;
    s.buttonStyle = ButtonStyle::Flat;
    s.density = Density::Normal;
    s.panelOpacity = 80;
    s.fontFamily = QStringLiteral("Tahoma");
    s.fontSize = 8;
    return s;
}

Spec blue()
{
    // Como el tema Azul de Paint.NET 5: el claro, con los menús casi blancos, las barras de
    // herramientas y las reglas en degradado azulado (los degradados van en la hoja de estilo y en
    // la regla) y la barra de estado azul claro.
    Spec s = preset(false);
    s.blue = true;
    s.toolBar = rgb(0xfbfdff);
    s.statusBar = rgb(0xebf2fa);
    s.border = rgb(0x8fa6c3);
    s.hover = rgb(0xe5f1fb);
    s.selection = rgb(0xcce4f7);
    s.selectionBorder = rgb(0x3c7fb1);
    return s;
}

// Windows 8, como el diálogo de la primera captura: el marco ancho y la barra de título planos del
// color de las ventanas (de fábrica, el celeste), el título centrado y Segoe UI. El oscuro, con el
// interior oscuro de Paint.NET.
Spec windows8(bool dark, const QColor& window)
{
    Spec s = preset(dark);
    s.metro = true;
    s.radius = 0;
    QColor color = window.isValid() ? window : defaultWin8Color();
    // (El texto de los menús va sobre su pestaña, del color de las barras: el del tema.)
    s.menuBar = color;
    // Aero Lite (1.3.2, como el de Windows 8 de las capturas N2 a N4): el marco, la barra de título y
    // sus botones planos del color de las ventanas (de fábrica, el celeste #63ACF8), sin degradado ni
    // transparencia, con el título en negro; los menús y las barras de herramientas, en gris muy
    // claro. Antes era blanco entero, como el de Windows 10.
    if (g_win8AeroLite) {
        s.aeroLite = true;
        if (!window.isValid())
            color = rgb(0x63acf8);
        if (!dark)
            s.menuBar = rgb(0xf6f6f6);
    }
    s.panelTitle = s.panelTitleEnd = color;
    s.panelTitleText = color.lightness() < 150 ? QColor(Qt::white) : QColor(Qt::black);
    s.accent = rgb(0x3399ff);
    if (!dark) {
        s.selection = rgb(0xcce8ff);
        s.selectionBorder = rgb(0x99d1ff);
        s.hover = rgb(0xe5f3ff);
        s.button = rgb(0xe1e1e1);
        s.border = rgb(0xacacac);
        s.toolBar = s.aeroLite ? rgb(0xf6f6f6) : rgb(0xf5f6f7);
        s.statusBar = rgb(0xf0f0f0);
    }
    s.fontFamily = QStringLiteral("Segoe UI");
    s.fontSize = 9;
    return s;
}

// Windows 7 Basic: sin Aero, el marco opaco en el celeste de Windows 7 Basic (o el gris azulado
// oscuro), con los mismos controles que el de cristal.
Spec windows7Basic(bool dark)
{
    Spec s = dark ? windows7Dark() : windows7();
    s.basic = true;
    s.glass = dark ? rgb(0x46505e) : rgb(0xb9d1ea);
    s.menuBar = dark ? rgb(0x323b47) : rgb(0xc9dcf2);
    s.panelTitle = dark ? rgb(0x46505e) : rgb(0xc4d8ee);
    s.panelTitleEnd = dark ? rgb(0x39424e) : rgb(0xb2cbe8);
    return s;
}

// Windows Vista: los controles de Windows 7 con el cristal de Vista, más transparente y algo más
// verdoso (el «Predeterminado» de Vista); el oscuro, ahumado.
Spec windowsVista(bool dark)
{
    Spec s = dark ? windows7Dark() : windows7();
    s.vista = true;
    s.glass = dark ? rgb(0x34404a) : rgb(0x6ea3c4);
    s.menuBar = dark ? rgb(0x26303a) : rgb(0xbfd7e6);
    s.panelTitle = dark ? rgb(0x37475a) : rgb(0xc8dcea);
    s.panelTitleEnd = dark ? rgb(0x2a3746) : rgb(0xa8c6dc);
    s.panelOpacity = 70;
    return s;
}

// Los escritorios de Linux: sus colores de ventana, de la barra de título (headerbar), de la vista
// y del texto, su color de acento y su fuente; los botones redondos los dibuja WindowFrame.
Spec linuxDesktop(const QString& desktop, bool dark)
{
    struct Colors {
        QRgb accent, window, header, base, text, button, border, workspace;
        const char* font;
        int radius;
    };
    Colors c{};
    if (desktop == QLatin1String("yaru"))
        c = dark ? Colors{0xe95420, 0x2c2c2c, 0x303030, 0x232323, 0xf7f7f7, 0x3c3c3c, 0x4a4a4a, 0x1e1e1e, "Ubuntu", 6}
                 : Colors{0xe95420, 0xfafafa, 0xebebeb, 0xffffff, 0x3d3d3d, 0xf2f2f2, 0xcdc7c2, 0xc8c8c8, "Ubuntu", 6};
    else if (desktop == QLatin1String("mint"))
        c = dark ? Colors{0x35a854, 0x383838, 0x2f2f2f, 0x404040, 0xdadada, 0x444444, 0x525252, 0x262626, "Ubuntu", 4}
                 : Colors{0x35a854, 0xf2f2f2, 0xe8e8e8, 0xffffff, 0x303030, 0xf7f7f7, 0xcfcfcf, 0xc4c4c4, "Ubuntu", 4};
    else if (desktop == QLatin1String("cachyos"))
        // CachyOS (su KDE): gris oscuro algo morado, la cabecera algo más clara y el turquesa de su logo.
        c = Colors{0x1fbf9f, 0x2b2934, 0x31363a, 0x232129, 0xeff0f1, 0x3a3845, 0x4a4757, 0x1d1c24, "Noto Sans", 4};
    else if (desktop == QLatin1String("macos"))
        // macOS Sierra: el gris claro de sus ventanas (o el oscuro de su modo oscuro), el azul de
        // sus controles y San Francisco (o Helvetica).
        c = dark ? Colors{0x0a84ff, 0x323232, 0x3a3a3a, 0x1e1e1e, 0xececec, 0x4a4a4a, 0x545454, 0x262626, "SF Pro Text", 5}
                 : Colors{0x0a6fe0, 0xececec, 0xe2e2e2, 0xffffff, 0x262626, 0xfdfdfd, 0xc4c4c4, 0xbdbdbd, "SF Pro Text", 5};
    else if (desktop == QLatin1String("artcraft"))
        // Los de PhotoCraft: ArtCraft (gris pizarra con los paneles redondeados) y Pro (claro).
        c = dark ? Colors{0x4b8ef7, 0x22262c, 0x2b3038, 0x1a1d22, 0xd7dbe0, 0x353b44, 0x3e4550, 0x16181c, "Inter", 6}
                 : Colors{0x2f74e0, 0xf0f1f3, 0xe3e5e9, 0xffffff, 0x23262b, 0xfafafb, 0xc9ccd2, 0xc6c9ce, "Inter", 6};
    else if (desktop == QLatin1String("rust"))
        // Rust: el oscuro cálido de Claude con el naranja óxido.
        c = Colors{0xd97757, 0x262624, 0x30302e, 0x1f1e1d, 0xf5f4ef, 0x3a3936, 0x4a4844, 0x1a1918, "Inter", 8};
    else if (desktop == QLatin1String("elementary"))
        c = dark ? Colors{0x3689e6, 0x333333, 0x2b2b2b, 0x292929, 0xfafafa, 0x404040, 0x4d4d4d, 0x1f1f1f, "Inter", 4}
                 : Colors{0x3689e6, 0xfafafa, 0xf0f0f0, 0xffffff, 0x333333, 0xfafafa, 0xc3c3c3, 0xcfcfcf, "Inter", 4};
    else  // adwaita
        c = dark ? Colors{0x3584e4, 0x242424, 0x303030, 0x1e1e1e, 0xffffff, 0x3a3a3a, 0x444444, 0x1a1a1a, "Adwaita Sans", 6}
                 : Colors{0x3584e4, 0xfafafa, 0xebebeb, 0xffffff, 0x2e3436, 0xebebeb, 0xd8d4d0, 0xc0bfbc, "Adwaita Sans", 6};
    Spec s;
    s.dark = dark;
    s.desktop = desktop;
    s.accent = rgb(c.accent);
    s.window = rgb(c.window);
    s.text = rgb(c.text);
    s.base = rgb(c.base);
    s.button = rgb(c.button);
    s.border = rgb(c.border);
    s.menuBar = rgb(c.header);
    s.menuBarText = rgb(c.text);
    s.toolBar = rgb(c.window);
    s.statusBar = rgb(c.window);
    s.panel = rgb(c.window);
    s.panelTitle = s.panelTitleEnd = rgb(c.header);
    s.panelTitleText = rgb(c.text);
    s.panelClose = rgb(0xc01c28);
    // La selección con el acento suavizado (el texto sigue siendo el normal) y su borde con el acento.
    s.selection = mix(rgb(c.accent), rgb(c.base), dark ? 0.55 : 0.75);
    s.selectionBorder = rgb(c.accent);
    s.hover = mix(rgb(c.accent), rgb(c.window), dark ? 0.82 : 0.88);
    s.workspace = rgb(c.workspace);
    s.radius = c.radius;
    s.panelOpacity = 90;
    s.fontFamily = QString::fromLatin1(c.font);
    s.fontSize = 10;
    return s;
}

// macOS «Old»: OS X de Lion a Mavericks (10.7-10.9). El gris de sus ventanas, el degradado de la
// barra de título unida a la de herramientas (de #ececec arriba a #d4d4d4 abajo), el azul de su
// selección (#3875d7, con el celeste #b5d5ff de la selección de texto) y Lucida Grande. OS X no tenía
// modo oscuro: el oscuro es un grafito con el mismo degradado, apagado.
Spec macOsOld(bool dark)
{
    Spec s = linuxDesktop(QStringLiteral("macos"), dark);
    s.macOld = true;
    s.radius = 4;
    s.fontFamily = QStringLiteral("Lucida Grande");
    if (dark) {
        s.accent = rgb(0x5a95e6);
        s.window = rgb(0x3c3c3c);
        s.base = rgb(0x2a2a2a);
        s.text = rgb(0xe6e6e6);
        s.button = rgb(0x525252);
        s.border = rgb(0x5c5c5c);
        s.menuBar = rgb(0x5e5e5e);    // arriba del degradado
        s.toolBar = rgb(0x464646);    // abajo
        s.statusBar = rgb(0x404040);
        s.panel = rgb(0x3c3c3c);
        s.panelTitle = rgb(0x5a5a5a);
        s.panelTitleEnd = rgb(0x464646);
        s.workspace = rgb(0x2b2b2b);
        s.selection = rgb(0x2f5b9c);
        s.selectionBorder = rgb(0x5a95e6);
        s.hover = rgb(0x4a5566);
    } else {
        s.accent = rgb(0x3875d7);
        s.window = rgb(0xececec);
        s.base = rgb(0xffffff);
        s.text = rgb(0x1a1a1a);
        s.button = rgb(0xf6f6f6);
        s.border = rgb(0xa9a9a9);
        s.menuBar = rgb(0xececec);    // arriba del degradado
        s.toolBar = rgb(0xd4d4d4);    // abajo
        s.statusBar = rgb(0xdcdcdc);
        s.panel = rgb(0xececec);
        s.panelTitle = rgb(0xf0f0f0);
        s.panelTitleEnd = rgb(0xd6d6d6);
        s.workspace = rgb(0xc4c6ca);
        s.selection = rgb(0xb5d5ff);
        s.selectionBorder = rgb(0x3875d7);
        s.hover = rgb(0xdde9f9);
    }
    s.menuBarText = s.text;
    s.panelTitleText = s.text;
    s.panelClose = rgb(0xd8443d);
    return s;
}

Spec customBase(const Spec& custom)
{
    if (custom.xp && !custom.classic) {
        Spec base = windowsXP();
        base.dark = custom.dark;
        return base;
    }
    if (custom.win7 && !custom.classic)
        return custom.dark ? windows7Dark() : windows7();
    // Windows 8: con el color de las ventanas de Configuración, como sus temas.
    if (custom.metro && !custom.classic)
        return windows8(custom.dark, g_win8Color);
    return preset(custom.dark);
}

namespace {

// 'color' del tema base, llevado al color de las ventanas 'glass': el cristal propio, aclarado
// (hacia el blanco) u oscurecido (hacia el negro) en la proporción en que 'color' lo está respecto
// al cristal de la base. Así toma el tono del cristal propio y no le queda el azul de la base.
QColor followGlass(const QColor& color, const QColor& baseGlass, const QColor& glass)
{
    const int c[3] = {color.red(), color.green(), color.blue()};
    const int g[3] = {baseGlass.red(), baseGlass.green(), baseGlass.blue()};
    const bool lighter = c[0] + c[1] + c[2] >= g[0] + g[1] + g[2];
    double t = 0;
    for (int i = 0; i < 3; ++i)
        t += lighter ? (g[i] >= 255 ? 0.0 : double(c[i] - g[i]) / (255 - g[i])) : (g[i] <= 0 ? 0.0 : double(g[i] - c[i]) / g[i]);
    t = std::clamp(t / 3, 0.0, 1.0);
    auto channel = [&](int to) {
        return std::clamp(int(std::lround(lighter ? to + t * (255 - to) : to * (1.0 - t))), 0, 255);
    };
    return QColor(channel(glass.red()), channel(glass.green()), channel(glass.blue()));
}

// Windows 7 con el color de las ventanas 'glass' (el de los temas Windows 7, no el personalizado):
// el cristal y lo que en Windows 7 es de ese color, desde los de la base. Con el oscuro, el color
// se ahúma como el cristal oscuro respecto al claro.
Spec withWin7Glass(Spec s, QColor glass)
{
    if (!glass.isValid())
        return s;
    if (s.dark)
        glass = followGlass(windows7Dark().glass, windows7().glass, glass);
    for (QColor Spec::*member : {&Spec::menuBar, &Spec::panelTitle, &Spec::panelTitleEnd})
        s.*member = followGlass(s.*member, s.glass, glass);
    s.glass = glass;
    return s;
}

} // namespace

Spec resolved(const Spec& custom)
{
    Spec s = custom;
    const Spec base = customBase(custom);
    for (const ColorRole& role : kColorRoles)
        if (!(s.*role.color).isValid())
            s.*role.color = base.*role.color;
    // Windows 7 con un color de las ventanas propio: como en Windows 7, lo toma todo lo que es del
    // color de las ventanas (la franja de los menús, que sigue a la barra de título de cristal, y las
    // cabeceras de las ventanas flotantes), salvo lo que tenga su propio color.
    if (custom.win7 && !custom.classic && custom.glass.isValid() && base.glass.isValid() && custom.glass != base.glass)
        for (QColor Spec::*member : {&Spec::menuBar, &Spec::panelTitle, &Spec::panelTitleEnd})
            if (!(custom.*member).isValid())
                s.*member = followGlass(base.*member, base.glass, custom.glass);
    // Sin final propio, la cabecera es de un solo color (el suyo, aunque se haya cambiado). Si no
    // se cambió ninguno de los dos, la del tema base (con Windows 7 y XP, su degradado).
    if (!custom.panelTitleEnd.isValid() && (custom.panelTitle.isValid() || !(custom.win7 || custom.xp)))
        s.panelTitleEnd = s.panelTitle;
    return s;
}

// ---------------------------------------------------------------------------
// Tema personalizado: JSON (se guarda en la configuración y se puede exportar)

QString storeBackground(const QString& file)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/backgrounds");
    if (file.isEmpty() || QFileInfo(file).absolutePath() == QDir(dir).absolutePath())
        return file;
    QDir().mkpath(dir);
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return file;
    // El nombre lleva una huella del contenido. Los archivos grandes (vídeos) no se leen enteros:
    // la huella sale del tamaño, el principio y el final, y se copian tal cual.
    constexpr qint64 kChunk = 4 << 20;
    QByteArray sample = in.read(kChunk);
    if (in.size() > 2 * kChunk) {
        in.seek(in.size() - kChunk);
        sample += in.read(kChunk) + QByteArray::number(in.size());
    } else {
        sample += in.readAll();
    }
    in.close();
    const QString name = QStringLiteral("%1-%2.%3")
                             .arg(QFileInfo(file).completeBaseName())
                             .arg(qHash(sample), 8, 16, QLatin1Char('0'))
                             .arg(QFileInfo(file).suffix().toLower());
    const QString target = QDir(dir).filePath(name);
    if (!QFile::exists(target) && !QFile::copy(file, target))
        return file;
    return target;
}

QString storeBackgroundData(const QByteArray& data, const QString& name)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/backgrounds");
    QDir().mkpath(dir);
    const QFileInfo info(QFileInfo(name).fileName().isEmpty() ? QStringLiteral("fondo.png") : QFileInfo(name).fileName());
    const QString target = QDir(dir).filePath(QStringLiteral("%1-%2.%3")
                                                  .arg(info.completeBaseName())
                                                  .arg(qHash(data.left(8 << 20) + QByteArray::number(data.size())), 8, 16, QLatin1Char('0'))
                                                  .arg(info.suffix().toLower()));
    if (QFile::exists(target))
        return target;
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()) {
        out.remove();
        return {};
    }
    return target;
}

namespace {

// El nombre de la base del personalizado en Kaint.HTML (su tema guarda la base, no las marcas).
QString webBaseName(const Spec& s)
{
    if (s.classic)
        return s.window == rgb(0xd4d0c8) ? QStringLiteral("win98alt") : QStringLiteral("win98");
    if (s.xp)
        return QStringLiteral("xp");
    if (s.win7)
        return s.dark ? QStringLiteral("win7dark") : QStringLiteral("win7");
    if (s.metro)
        return s.dark ? QStringLiteral("win8dark") : QStringLiteral("win8");
    return s.dark ? QStringLiteral("dark") : QStringLiteral("light");
}

} // namespace

bool themeHasBackground(const Spec& spec)
{
    return !spec.workspaceImage.isEmpty() && QFileInfo::exists(spec.workspaceImage);
}

bool exportTheme(const Spec& spec, const QString& path, QString* error)
{
    QJsonObject json = toJson(spec, false);
    json.insert(QStringLiteral("format"), QStringLiteral("kaint-theme"));
    json.insert(QStringLiteral("version"), 1);
    json.insert(QStringLiteral("base"), webBaseName(spec));
    QByteArray bytes;
    if (themeHasBackground(spec)) {
        QFile media(spec.workspaceImage);
        if (!media.open(QIODevice::ReadOnly)) {
            if (error)
                *error = media.errorString();
            return false;
        }
        const QString name = QStringLiteral("background.") + QFileInfo(spec.workspaceImage).suffix().toLower();
        json.insert(QStringLiteral("workspaceImage"), name);
        ZipWriter zip;
        zip.add(QStringLiteral("theme.json"), QJsonDocument(json).toJson(QJsonDocument::Indented));
        zip.add(name, media.readAll());
        bytes = zip.finish();
    } else {
        json.insert(QStringLiteral("workspaceImage"), QString());
        bytes = QJsonDocument(json).toJson(QJsonDocument::Indented);
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        if (error)
            *error = out.errorString();
        return false;
    }
    return true;
}

bool importTheme(const QString& path, Spec* spec, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    const QByteArray data = f.readAll();
    QJsonObject json;
    QString background;
    if (data.startsWith("PK")) {
        // .zip: theme.json y el fondo que nombra.
        const ZipReader zip(data);
        const QJsonDocument doc = QJsonDocument::fromJson(zip.read(QStringLiteral("theme.json"), 4 << 20));
        if (!zip.isValid() || !doc.isObject()) {
            if (error)
                *error = QCoreApplication::translate("Theme", "No es un tema de Kaint (falta theme.json).");
            return false;
        }
        json = doc.object();
        const QString name = QFileInfo(json.value(QStringLiteral("workspaceImage")).toString()).fileName();
        if (!name.isEmpty() && zip.contains(name)) {
            const QByteArray media = zip.read(name, 2048LL << 20);
            background = media.isEmpty() ? QString() : storeBackgroundData(media, name);
        }
    } else {
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isObject()) {
            if (error)
                *error = QCoreApplication::translate("Theme", "No es un tema de Kaint.");
            return false;
        }
        json = doc.object();
    }
    Spec s = fromJson(json);
    // El fondo: el del .zip; en un .json, el que llevaba dentro (los de antes) o una ruta que exista.
    if (!background.isEmpty())
        s.workspaceImage = background;
    else if (!s.workspaceImage.isEmpty() && (!QFileInfo(s.workspaceImage).isAbsolute() || !QFileInfo::exists(s.workspaceImage)))
        s.workspaceImage.clear();
    *spec = s;
    return true;
}

bool isAnimatedBackground(const QString& file)
{
    if (file.isEmpty())
        return false;
    if (VideoFrames::isVideo(file))
        return true;
    // Se lee una vez por archivo (se llama al dibujar; los fondos se copian a la carpeta de Kaint con
    // una huella del contenido en el nombre, así que no cambian).
    static QHash<QString, bool> known;
    const QString& key = file;
    auto it = known.constFind(key);
    if (it != known.constEnd())
        return *it;
    QImageReader reader(file);
    const bool animated = reader.supportsAnimation() && reader.imageCount() != 1;
    known.insert(key, animated);
    return animated;
}

QString backgroundFileFilter()
{
    const QString images = QStringLiteral("*.png *.jpg *.jpeg *.webp *.bmp *.gif *.avif *.jxl *.apng");
    const QString videos = VideoFrames::filePatterns();
    return QCoreApplication::translate("Theme", "Imágenes, animaciones y vídeos (%1 %2)").arg(images, videos) + QStringLiteral(";;")
           + QCoreApplication::translate("Theme", "Imágenes (%1)").arg(images) + QStringLiteral(";;")
           + QCoreApplication::translate("Theme", "Animaciones (*.gif *.webp *.apng *.png)") + QStringLiteral(";;")
           + QCoreApplication::translate("Theme", "Vídeos (%1)").arg(videos);
}

QJsonObject toJson(const Spec& spec, bool embedImage)
{
    QJsonObject colors;
    for (const ColorRole& role : kColorRoles) {
        const QColor& c = spec.*role.color;
        if (c.isValid())
            colors.insert(QLatin1String(role.key), c.name(c.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb));
    }
    QJsonObject json{
        {QStringLiteral("dark"), spec.dark},
        {QStringLiteral("colors"), colors},
        {QStringLiteral("workspaceImage"), spec.workspaceImage},
        {QStringLiteral("imageMode"), int(spec.imageMode)},
        {QStringLiteral("imageOpacity"), spec.imageOpacity},
        {QStringLiteral("imageScale"), spec.imageScale},
        {QStringLiteral("imageAnchor"), spec.imageAnchor},
        {QStringLiteral("imageX"), spec.imageX},
        {QStringLiteral("imageY"), spec.imageY},
        {QStringLiteral("imageBlur"), spec.imageBlur},
        {QStringLiteral("imageGrayscale"), spec.imageGrayscale},
        {QStringLiteral("imageTint"), spec.imageTint.isValid() ? spec.imageTint.name() : QString()},
        {QStringLiteral("imageTintStrength"), spec.imageTintStrength},
        {QStringLiteral("classic"), spec.classic},
        {QStringLiteral("win7"), spec.win7},
        {QStringLiteral("xp"), spec.xp},
        {QStringLiteral("metro"), spec.metro},
        {QStringLiteral("pixelFont"), spec.pixelFont},
        {QStringLiteral("iconSize"), spec.iconSize},
        {QStringLiteral("toolIconSize"), spec.toolIconSize},
        {QStringLiteral("buttonStyle"), int(spec.buttonStyle)},
        {QStringLiteral("density"), int(spec.density)},
        {QStringLiteral("radius"), spec.radius},
        {QStringLiteral("panelOpacity"), spec.panelOpacity},
        {QStringLiteral("fontFamily"), spec.fontFamily},
        {QStringLiteral("fontSize"), spec.fontSize},
        {QStringLiteral("iconTheme"), spec.iconTheme},
    };
    // (Los vídeos de más de 64 MB no van dentro: el tema quedaría enorme.)
    if (embedImage && !spec.workspaceImage.isEmpty() && QFileInfo(spec.workspaceImage).size() <= (64 << 20)) {
        QFile f(spec.workspaceImage);
        if (f.open(QIODevice::ReadOnly)) {
            json.insert(QStringLiteral("workspaceImageName"), QFileInfo(spec.workspaceImage).fileName());
            json.insert(QStringLiteral("workspaceImageData"), QString::fromLatin1(f.readAll().toBase64()));
        }
    }
    return json;
}

Spec fromJson(const QJsonObject& json)
{
    Spec s;
    s.dark = json.value(QStringLiteral("dark")).toBool(true);
    const Spec base = preset(s.dark);
    const QJsonObject colors = json.value(QStringLiteral("colors")).toObject();
    for (const ColorRole& role : kColorRoles) {
        const QColor c = QColor::fromString(colors.value(QLatin1String(role.key)).toString());
        s.*role.color = c.isValid() ? c : QColor();
    }
    auto number = [&json](const char* key, int fallback, int lo, int hi) {
        return std::clamp(json.value(QLatin1String(key)).toInt(fallback), lo, hi);
    };
    s.workspaceImage = json.value(QStringLiteral("workspaceImage")).toString();
    // Tema exportado con la imagen dentro: se guarda en la carpeta de Kaint.
    const QByteArray embedded = QByteArray::fromBase64(json.value(QStringLiteral("workspaceImageData")).toString().toLatin1());
    if (!embedded.isEmpty()) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/backgrounds");
        QDir().mkpath(dir);
        const QString name = QFileInfo(json.value(QStringLiteral("workspaceImageName")).toString()).fileName();
        const QString target = QDir(dir).filePath(QStringLiteral("%1-%2").arg(qHash(embedded), 8, 16, QLatin1Char('0'))
                                                      .arg(name.isEmpty() ? QStringLiteral("fondo.png") : name));
        QFile out(target);
        if (QFile::exists(target) || (out.open(QIODevice::WriteOnly) && out.write(embedded) == embedded.size()))
            s.workspaceImage = target;
    }
    s.imageMode = ImageMode(number("imageMode", int(base.imageMode), 0, 4));
    s.imageOpacity = number("imageOpacity", base.imageOpacity, 0, 100);
    s.imageScale = number("imageScale", base.imageScale, 10, 400);
    s.imageAnchor = number("imageAnchor", base.imageAnchor, 0, 8);
    // (Los temas de antes no la llevan: -1, la de su posición.)
    s.imageX = number("imageX", -1, -1, 100);
    s.imageY = number("imageY", -1, -1, 100);
    s.imageBlur = number("imageBlur", base.imageBlur, 0, 40);
    s.imageGrayscale = json.value(QStringLiteral("imageGrayscale")).toBool(false);
    s.imageTint = QColor::fromString(json.value(QStringLiteral("imageTint")).toString());
    s.imageTintStrength = number("imageTintStrength", base.imageTintStrength, 0, 100);
    s.classic = json.value(QStringLiteral("classic")).toBool(false);
    s.win7 = !s.classic && json.value(QStringLiteral("win7")).toBool(false);
    s.xp = !s.classic && !s.win7 && json.value(QStringLiteral("xp")).toBool(false);
    // Windows 8 (también los temas de Kaint.HTML con la base «win8» o «win8dark»).
    const QString webBase = json.value(QStringLiteral("base")).toString();
    s.metro = !s.classic && !s.win7 && !s.xp
              && (json.value(QStringLiteral("metro")).toBool(false) || webBase == QLatin1String("win8")
                  || webBase == QLatin1String("win8dark"));
    s.pixelFont = json.value(QStringLiteral("pixelFont")).toBool(false);
    s.iconSize = number("iconSize", base.iconSize, 12, 48);
    s.toolIconSize = number("toolIconSize", base.toolIconSize, 12, 48);
    s.buttonStyle = ButtonStyle(number("buttonStyle", int(base.buttonStyle), 0, 2));
    s.density = Density(number("density", int(base.density), 0, 2));
    s.radius = number("radius", base.radius, 0, 16);
    s.panelOpacity = number("panelOpacity", base.panelOpacity, 20, 100);
    s.fontFamily = json.value(QStringLiteral("fontFamily")).toString();
    s.fontSize = number("fontSize", 0, 0, 32);
    s.iconTheme = json.value(QStringLiteral("iconTheme")).toString();
    return s;
}

Spec loadCustom()
{
    QSettings settings;
    const QByteArray data = settings.value(QStringLiteral("settings/customTheme")).toByteArray();
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (doc.isObject())
        return fromJson(doc.object());
    Spec s;
    s.dark = systemPrefersDark();
    s.radius = preset(s.dark).radius;
    return s;
}

void saveCustom(const Spec& custom)
{
    QSettings settings;
    settings.setValue(QStringLiteral("settings/customTheme"), QJsonDocument(toJson(custom)).toJson(QJsonDocument::Compact));
}

// ---------------------------------------------------------------------------
// Paleta y hoja de estilo

QPalette palette(const Spec& s)
{
    const QColor disabled = s.disabledText.isValid() ? s.disabledText : mix(s.text, s.window, 0.55);
    const QColor link = s.link.isValid() ? s.link : s.dark ? s.accent.lighter(150) : s.accent;
    QPalette p(s.button, s.window);
    p.setColor(QPalette::Window, s.window);
    p.setColor(QPalette::WindowText, s.text);
    p.setColor(QPalette::Base, s.base);
    p.setColor(QPalette::AlternateBase, mix(s.base, s.text, 0.04));
    p.setColor(QPalette::Text, s.text);
    p.setColor(QPalette::Button, s.button);
    p.setColor(QPalette::ButtonText, s.buttonText.isValid() ? s.buttonText : s.text);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, s.accent);
    p.setColor(QPalette::HighlightedText, s.selectedText.isValid() ? s.selectedText : contrast(s.accent));
    p.setColor(QPalette::ToolTipBase, s.base);
    p.setColor(QPalette::ToolTipText, s.text);
    p.setColor(QPalette::PlaceholderText, disabled);
    p.setColor(QPalette::Link, link);
    p.setColor(QPalette::LinkVisited, mix(link, QColor(155, 89, 182), 0.6));
    p.setColor(QPalette::Light, s.button.lighter(s.dark ? 140 : 115));
    p.setColor(QPalette::Midlight, s.button.lighter(s.dark ? 120 : 107));
    p.setColor(QPalette::Mid, s.border);
    p.setColor(QPalette::Dark, s.border.darker(s.dark ? 140 : 130));
    p.setColor(QPalette::Shadow, s.dark ? QColor(Qt::black) : rgb(0x767676));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, s.accent);
#endif
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabled);
    p.setColor(QPalette::Disabled, QPalette::Highlight, mix(s.accent, s.window, 0.5));
    p.setColor(QPalette::Inactive, QPalette::Highlight, s.accent);
    // Alto contraste: las sombras y luces del relieve, del color del texto (como en Windows).
    if (s.highContrast) {
        for (auto role : {QPalette::Light, QPalette::Midlight, QPalette::Mid, QPalette::Dark})
            p.setColor(role, s.text);
        p.setColor(QPalette::Shadow, s.text);
        p.setColor(QPalette::AlternateBase, s.base);
        p.setColor(QPalette::Disabled, QPalette::Highlight, s.disabledText);
    }
    return p;
}

namespace {

// Recreación de Paint.NET 5 sobre la hoja de siempre: menús sin marco y más juntos, barras sin
// relleno de más, la pestaña de la imagen actual en azul, las listas con la selección de Paint.NET
// (azul con borde de acento), las casillas de las capas blancas y el botón «Más >>» claro.
QString paintNetStyleSheet(const Spec& s, const QColor& line)
{
    // La pestaña de la imagen actual: el azul de Paint.NET (medido en Paint.NET 5: #0078d7 con el
    // borde opaco y el relleno a la mitad, encima del color de la franja, sea cual sea) o el color de
    // selección propio. La que tiene el puntero, el mismo azul algo más apagado y más tenue (#0066cc
    // con el borde al 75 % y el relleno al 25 %).
    auto withAlpha = [](QColor c, int a) {
        c.setAlpha(a);
        return c;
    };
    const QColor pdnBlue(0x00, 0x78, 0xd7), pdnHover(0x00, 0x66, 0xcc);
    const QColor edge = s.ownSelection ? s.selectionBorder : pdnBlue;
    const QColor tab = s.ownSelection ? s.selection : withAlpha(pdnBlue, 128);
    const QColor hoverTab = withAlpha(s.ownSelection ? s.selection : pdnHover, 64);
    const QColor hoverEdge = withAlpha(s.ownSelection ? s.selectionBorder : pdnHover, 191);
    // Los menús van en un recuadro con borde arriba y a los lados, como en Paint.NET (gris en el
    // claro y azul oscuro en el Azul), con algo de espacio antes de «Archivo».
    const QColor menuEdge = s.blue ? QColor(0x36, 0x5d, 0x90) : s.dark ? line : QColor(0xb8, 0xb8, 0xb8);
    QString qss = QStringLiteral(R"(
QMenuBar { border: 1px solid %1; border-bottom: none; border-radius: 0px; padding: 0px 4px; }
)")
                      .arg(css(menuEdge));
    qss += QStringLiteral(R"(
QMenuBar::item { padding: 3px 4px; border-radius: 0px; }
QToolBar { spacing: 0px; padding: 0px 2px; }
QToolBar::separator { margin: 3px 2px; }
QTabBar#ImageStrip::tab { border-radius: 0px; margin: 0px 1px; }
QTabBar#ImageStrip::tab:selected { background: %1; border-color: %2; }
QTabBar#ImageStrip::tab:hover:!selected { background: %7; border-color: %8; }
QComboBox#ZoomBox { background: transparent; border: 1px solid transparent; }
QComboBox#ZoomBox:hover { border-color: %3; }
QPushButton#ColorsMoreButton { background: #e1e1e1; color: #000000; border: 2px solid %2; border-radius: 0px; padding: 0px 7px 1px 7px; }
QPushButton#ColorsMoreButton:hover { background: #e5f1fb; }
QPushButton#ColorsMoreButton:pressed, QPushButton#ColorsMoreButton:checked { background: #cce4f7; }
QWidget#PanelButtons { background: %4; border-top: 1px solid %5; }
FloatingPanel QAbstractItemView { background: %6; }
)")
               .arg(css(tab), css(edge), css(line), css(s.toolBar), css(line), css(s.panel))
               .arg(css(hoverTab), css(hoverEdge));
    // Los campos de la barra de opciones (tipo y tamaño de letra, tamaño del pincel, radio...) con el
    // borde de Paint.NET 5: casi blanco en el tema oscuro y gris oscuro en el claro, recto, más claro
    // bajo el puntero y azul mientras se escribe. Los menús desplegables sin campo, sin borde. La
    // flecha de los que tienen campo, bajo el puntero, como en Windows 10 y Paint.NET 5: azul muy
    // claro con el borde azul; al pulsarla y mientras la lista está abierta («:on»), algo más oscura
    // (sin «:on», al abrirse la lista el puntero ya no está encima y volvía al blanco). «::drop-down»,
    // justo después de QComboBox: Qt solo lo reconoce ahí (detrás de «:editable» pintaba todo el campo).
    const QColor field = s.dark ? QColor(0xf0, 0xf0, 0xf0) : QColor(0x7a, 0x7a, 0x7a);
    const QColor fieldHot = s.dark ? QColor(0xff, 0xff, 0xff) : QColor(0x33, 0x33, 0x33);
    qss += QStringLiteral(R"(
QToolBar#ToolOptionsBar QComboBox:editable, QToolBar#ToolOptionsBar QAbstractSpinBox, QToolBar#ToolOptionsBar QLineEdit {
    border: 1px solid %1; border-radius: 0px; min-height: 20px; padding: 1px 6px; }
QToolBar#ToolOptionsBar QComboBox:editable:hover, QToolBar#ToolOptionsBar QAbstractSpinBox:hover,
QToolBar#ToolOptionsBar QLineEdit:hover { border-color: %2; }
QToolBar#ToolOptionsBar QComboBox:editable:focus, QToolBar#ToolOptionsBar QAbstractSpinBox:focus,
QToolBar#ToolOptionsBar QLineEdit:focus { border-color: %3; }
QToolBar#ToolOptionsBar QComboBox::drop-down:editable:hover { background: #e5f1fb; border: 1px solid #0078d7; }
QToolBar#ToolOptionsBar QComboBox::drop-down:editable:pressed,
QToolBar#ToolOptionsBar QComboBox::drop-down:editable:on { background: #cce4f7; border: 1px solid #005499; }
)")
               .arg(css(field), css(fieldHot), css(edge));
    // Tema oscuro: los desplegables con campo (tipo y tamaño de letra, tamaño del pincel...) como los
    // de Paint.NET 5 (medidos en una captura suya): el texto en un recuadro oscuro con 2 px de blanco
    // alrededor y la flecha gris oscuro sobre una franja blanca. (El campo de texto de dentro no se
    // puede pintar aparte: lo dibuja el desplegable.)
    if (s.dark)
        qss += QStringLiteral(R"(
QToolBar#ToolOptionsBar QComboBox:editable { background: #1e1e1e; color: #ffffff; border: 2px solid #ffffff; border-radius: 0px;
    padding: 0px 2px; min-height: 20px; selection-background-color: %1; selection-color: #ffffff; }
QToolBar#ToolOptionsBar QComboBox:editable:hover { border-color: #ffffff; }
QToolBar#ToolOptionsBar QComboBox:editable:focus { border-color: #ffffff; }
QToolBar#ToolOptionsBar QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 18px;
    border: none; background: #ffffff; }
QToolBar#ToolOptionsBar QComboBox::down-arrow { image: url("%2"); width: 10px; height: 10px; }
QToolBar#ToolOptionsBar QToolButton#OptionsStepper, QToolBar#ToolOptionsBar QToolButton#OptionsStepper:hover,
QToolBar#ToolOptionsBar QToolButton#OptionsStepper:pressed { background: transparent; border: 1px solid transparent; }
)")
                   .arg(css(edge), indicatorImage("down", QColor(0x5c, 0x5c, 0x5c)));
    // Los diálogos de los efectos y ajustes como los de Paint.NET 5 (también en oscuro): Aceptar y
    // Cancelar claros con el borde azul en el de por defecto, los botones de restablecer como un
    // cuadrado blanco con la flecha azul y los campos de número con sus flechas sobre blanco.
    qss += QStringLiteral(R"(
EffectDialog QPushButton { background: #e1e1e1; color: #000000; border: 1px solid #adadad; border-radius: 0px;
    padding: 3px 14px; min-width: 64px; }
EffectDialog QPushButton:hover { background: #e5f1fb; border-color: #0078d7; }
EffectDialog QPushButton:pressed { background: #cce4f7; border-color: #005499; }
EffectDialog QPushButton:default { border: 2px solid #0078d7; padding: 2px 13px; }
EffectDialog QPushButton:disabled { background: #cccccc; color: #838383; border-color: #bfbfbf; }
EffectDialog QToolButton#EffectReset { background: #ffffff; border: 1px solid #adadad; border-radius: 0px; padding: 1px; }
EffectDialog QToolButton#EffectReset:hover { background: #e5f1fb; border-color: #0078d7; }
EffectDialog QToolButton#EffectReset:pressed { background: #cce4f7; border-color: #005499; }
EffectDialog QAbstractSpinBox { border: 1px solid %1; border-radius: 0px; padding: 1px 2px; min-height: 20px; }
EffectDialog QAbstractSpinBox:focus { border-color: #0078d7; }
EffectDialog QAbstractSpinBox::up-button, EffectDialog QAbstractSpinBox::down-button { background: #ffffff; border: none;
    width: 14px; subcontrol-origin: padding; }
EffectDialog QAbstractSpinBox::up-button { subcontrol-position: top right; }
EffectDialog QAbstractSpinBox::down-button { subcontrol-position: bottom right; }
EffectDialog QAbstractSpinBox::up-button:hover, EffectDialog QAbstractSpinBox::down-button:hover { background: #e5f1fb; }
EffectDialog QAbstractSpinBox::up-arrow { image: url("%2"); width: 7px; height: 7px; }
EffectDialog QAbstractSpinBox::down-arrow { image: url("%3"); width: 7px; height: 7px; }
)")
               .arg(css(field), indicatorImage("up", QColor(0x40, 0x40, 0x40)), indicatorImage("down", QColor(0x40, 0x40, 0x40)));
    // Menús y listas desplegables de Paint.NET 5 en oscuro (medidos en una captura suya): más
    // oscuros que la ventana y lo elegido en azul marino con el borde azul.
    if (s.dark)
        qss += QStringLiteral(R"(
QMenu { background: #1c1c1c; }
QMenu::item { border-radius: 0px; }
QMenu::item:selected { background: %1; border-color: %2; }
QComboBox QAbstractItemView { background: #1c1c1c; selection-background-color: %1; }
)")
                   .arg(css(s.ownSelection ? s.selection : QColor(0x15, 0x2f, 0x48)), css(s.ownSelection ? s.selectionBorder : QColor(0x07, 0x54, 0xa1)));
    if (s.dark)
        qss += QStringLiteral(R"(
FloatingPanel QAbstractItemView::indicator { background: #ffffff; border: 1px solid #333333; border-radius: 0px; }
FloatingPanel QAbstractItemView::indicator:checked { background: #ffffff; border-color: #333333; image: url("%1"); }
)")
                   .arg(indicatorImage("check", QColor(0x1e, 0x1e, 0x1e)));
    return qss;
}

} // namespace

// Los degradados de Windows 7 de 7.css: botones, menús, campos, listas, cabeceras, barras de
// herramientas y de progreso.
// Los de Windows XP de XP.css: botones con borde azul oscuro y el naranja bajo el puntero, campos
// con el borde azul, menús con la selección azul, barras de herramientas en degradado y la barra
// de progreso verde a bloques.
QString xpStyleSheet()
{
    return QStringLiteral(R"(
QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:0.86 #ecebe5, stop:1 #d8d0c4);
              border: 1px solid #003c74; border-radius: 3px; color: #000000; padding: 3px 12px; }
QPushButton:hover { border: 2px solid #f8b636; padding: 2px 11px; }
QPushButton:pressed, QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #cdcac3, stop:0.08 #e3e3db,
                    stop:0.94 #e5e5de, stop:1 #f2f2f1); border: 1px solid #003c74; padding: 3px 12px; }
QPushButton:default, QPushButton:focus { border: 2px solid #98b8ea; padding: 2px 11px; }
QPushButton:default:hover, QPushButton:focus:hover { border-color: #f8b636; }
QPushButton:disabled { background: #f5f4ea; border: 1px solid #c9c7ba; color: #a19f94; padding: 3px 12px; }
QComboBox:!editable { background: #ffffff; border: 1px solid #7f9db9; border-radius: 0; color: #000000; }
QComboBox:!editable:hover { border-color: #7f9db9; }
QComboBox::drop-down { width: 16px; margin: 1px; border: 1px solid #b5c8f6; border-radius: 2px;
                       background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #c1d4fe, stop:1 #a8c1f5); }
QComboBox::drop-down:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #e1ebff, stop:1 #bcd1fc); }
QLineEdit, QAbstractSpinBox, QPlainTextEdit, QTextEdit, QComboBox:editable { background: #ffffff; border: 1px solid #7f9db9;
              border-radius: 0; }
QMenuBar { background: #ece9d8; border-color: #aca899; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: #316ac5; color: #ffffff; border-color: #316ac5; }
QMenu { background: #ffffff; border: 1px solid #aca899; padding: 2px; }
QMenu::item:selected { background: #316ac5; color: #ffffff; border: none; border-radius: 0; }
QMenu::separator { height: 1px; background: #aca899; margin: 3px 2px 3px 28px; }
QToolBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #fefefe, stop:0.85 #ece9d8, stop:1 #d8d2bd); }
QToolBar#ToolOptionsBar { border-bottom: 1px solid #aca899; }
QToolButton:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:1 #f0f0ea); border: 1px solid #cecec3;
                    border-radius: 3px; }
QToolButton:checked, QToolButton:pressed { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #dfded6, stop:1 #ebeae3);
                    border: 1px solid #a5a593; border-radius: 3px; }
QStatusBar { background: #ece9d8; border-top: 1px solid #aca899; }
QHeaderView::section { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:0.85 #f3f2ea, stop:1 #e2dfd0);
                       border: none; border-right: 1px solid #c7c5b2; border-bottom: 2px solid #d6d2c2; padding: 2px 8px; color: #000000; }
QAbstractItemView { selection-background-color: #316ac5; selection-color: #ffffff; }
QComboBox QAbstractItemView { background: #ffffff; color: #000000; border: 1px solid #000000; selection-background-color: #316ac5;
                              selection-color: #ffffff; }
QListView::item:selected, QTreeView::item:selected { background: #316ac5; color: #ffffff; border: none; border-radius: 0; }
QGroupBox { border: 1px solid #d0d0bf; border-radius: 4px; margin-top: 8px; padding-top: 6px; }
QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; color: #0046d5; }
QTabWidget::pane { border: 1px solid #919b9c; background: #fcfcfe; }
QTabBar::tab { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:1 #ecebe5); border: 1px solid #919b9c;
               border-bottom: none; padding: 3px 10px; margin-right: 1px; }
QTabBar::tab:selected { background: #fcfcfe; border-top: 3px solid #e68b2c; padding-top: 2px; }
QTabBar::tab:hover:!selected { border-top: 3px solid #ffc73c; padding-top: 1px; }
QProgressBar { background: #ffffff; border: 1px solid #686868; border-radius: 4px; padding: 1px; text-align: center; color: #000000; }
QProgressBar::chunk { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #acedad, stop:0.14 #7be47d, stop:0.28 #4cda50,
                      stop:0.42 #2ed330, stop:0.57 #42d845, stop:0.71 #76e275, stop:0.85 #8fe791, stop:1 #ffffff);
                      width: 8px; margin: 0 1px; }
QScrollBar:vertical { background: #f7f7f2; width: 17px; margin: 17px 0; border: none; }
QScrollBar:horizontal { background: #f7f7f2; height: 17px; margin: 0 17px; border: none; }
QScrollBar::handle { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #c8d6fb, stop:0.5 #bccdf9, stop:1 #b0c4f7);
                     border: 1px solid #a8bbf2; border-radius: 3px; }
QScrollBar::handle:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #c8d6fb, stop:0.5 #bccdf9, stop:1 #b0c4f7); }
QScrollBar::handle:hover { border-color: #d3dff9; }
QScrollBar::handle:vertical { min-height: 20px; }
QScrollBar::handle:horizontal { min-width: 20px; }
QScrollBar::add-line, QScrollBar::sub-line { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #c8d6fb, stop:1 #a8bff4);
                     border: 1px solid #a8bbf2; border-radius: 3px; }
QScrollBar::add-line:vertical { subcontrol-position: bottom; subcontrol-origin: margin; height: 16px; }
QScrollBar::sub-line:vertical { subcontrol-position: top; subcontrol-origin: margin; height: 16px; }
QScrollBar::add-line:horizontal { subcontrol-position: right; subcontrol-origin: margin; width: 16px; }
QScrollBar::sub-line:horizontal { subcontrol-position: left; subcontrol-origin: margin; width: 16px; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
)");
}

// Las hojas de estilo de Windows 7 con los colores del tema: cada color marcado como
// «{papel:#rrggbb}» se mueve lo mismo que se movió ese color del tema respecto al de Windows 7
// ('preset'). Con los colores de siempre la hoja queda igual; con los propios del personalizado,
// los degradados de 7.css toman su tono (botones, barras, menús, selección, campos...).
QString recolored(QString qss, const Spec& s, const Spec& preset)
{
    static const QRegularExpression marked(QStringLiteral("\\{(\\w+):#([0-9a-fA-F]{6})\\}"));
    QString out;
    out.reserve(qss.size());
    qsizetype last = 0;
    for (auto it = marked.globalMatch(qss); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        out += QStringView(qss).mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        const QColor original = QColor::fromString(QLatin1Char('#') + m.captured(2));
        QColor result = original;
        for (const ColorRole& role : kColorRoles) {
            if (QLatin1String(role.key) != m.captured(1))
                continue;
            const QColor from = preset.*role.color, to = s.*role.color;
            if (from.isValid() && to.isValid() && from != to)
                result = QColor(std::clamp(original.red() + to.red() - from.red(), 0, 255),
                                std::clamp(original.green() + to.green() - from.green(), 0, 255),
                                std::clamp(original.blue() + to.blue() - from.blue(), 0, 255));
            break;
        }
        out += result.name();
    }
    out += QStringView(qss).mid(last);
    return out;
}

QString win7StyleSheet(const Spec& s)
{
    return recolored(QStringLiteral(R"(
QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {button:#f2f2f2}, stop:0.45 {button:#f2f2f2}, stop:0.4501 {button:#ebebeb},
              stop:1 {button:#cfcfcf}); border: 1px solid {border:#8e8f8f}; border-radius: 3px; color: {text:#222222}; padding: 3px 12px; }
QPushButton:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#eaf6fd}, stop:0.45 {hover:#eaf6fd}, stop:0.4501 {hover:#bee6fd},
                    stop:1 {hover:#a7d9f5}); border-color: {selectionBorder:#3c7fb1}; }
QPushButton:pressed, QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#e5f4fc}, stop:0.3 {hover:#c4e5f6},
                    stop:0.5 {hover:#c4e5f6}, stop:0.5001 {hover:#98d1ef}, stop:1 {hover:#68b3db}); border-color: {selectionBorder:#6d91ab}; }
QPushButton:default { border-color: {selectionBorder:#3c7fb1}; }
QPushButton:disabled { background: #f4f4f4; border-color: #adb2b5; color: #838383; }
QComboBox:!editable { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {button:#f2f2f2}, stop:0.45 {button:#f2f2f2}, stop:0.4501 {button:#ebebeb},
                      stop:1 {button:#cfcfcf}); border: 1px solid {border:#8e8f8f}; border-radius: 3px; color: {text:#222222}; }
QComboBox:!editable:hover, QComboBox:!editable:on { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#eaf6fd},
                      stop:0.45 {hover:#eaf6fd}, stop:0.4501 {hover:#bee6fd}, stop:1 {hover:#a7d9f5}); border-color: {selectionBorder:#3c7fb1}; }
QLineEdit, QAbstractSpinBox, QPlainTextEdit, QTextEdit, QComboBox:editable { background: {base:#ffffff}; border: 1px solid;
              border-color: #abadb3 #dbdfe6 #e3e9ef #e2e3ea; border-radius: 2px; }
QLineEdit:hover, QAbstractSpinBox:hover, QPlainTextEdit:hover, QTextEdit:hover, QComboBox:editable:hover {
              border-color: #5794bf #b7d5ea #c7e2f1 #c5daed; }
QLineEdit:focus, QAbstractSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus, QComboBox:editable:focus {
              border-color: #3d7bad #a4c9e3 #b7d9ed #b5cfe7; }
QMenuBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {toolBar:#ffffff}, stop:0.2 {toolBar:#ffffff}, stop:0.25 {toolBar:#f1f4fa}, stop:0.43 {toolBar:#f1f4fa},
           stop:0.48 {toolBar:#d4dbee}, stop:1 {toolBar:#e6eaf6}); border-color: #a0afc3; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: {accent:#3399ff}; color: #ffffff; border-color: {accent:#3399ff}; }
QMenu { background: {window:#f0f0f0}; border: 1px solid rgba(0, 0, 0, 102); padding: 2px; }
QMenu::item:selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 rgba(255, 255, 255, 153),
                       stop:0.9 rgba(230, 236, 245, 204), stop:1 rgba(255, 255, 255, 204)); border: 1px solid {hover:#aaddfa};
                       border-radius: 3px; color: #000000; }
QMenu::separator { height: 1px; background: #e0e0e0; margin: 3px 2px 3px 28px; }
QToolBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {toolBar:#fdfeff}, stop:1 {toolBar:#e6ecf4}); }
QToolBar#ToolOptionsBar { border-bottom: 1px solid #a0afc3; }
QToolButton:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#fafcfe}, stop:1 {hover:#e3eefb}); border: 1px solid {hover:#b8d6fb};
                    border-radius: 3px; }
QToolButton:checked, QToolButton:pressed { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {selection:#e0edfa}, stop:1 {selection:#c3dcf6});
                    border: 1px solid {selectionBorder:#7da2ce}; border-radius: 3px; }
QStatusBar { background: {statusBar:#f0f0f0}; border-top: 1px solid #cfcfcf; }
QHeaderView::section { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:0.45 #ffffff, stop:0.4501 #fafafa,
                       stop:1 #f0f0f0); border: 1px solid #d7d7d7; padding: 2px 8px; color: #222222; }
QAbstractItemView { selection-background-color: {selection:#d5e6fb}; selection-color: #000000; }
QComboBox QAbstractItemView { background: {base:#ffffff}; color: #000000; border: 1px solid #646464; selection-background-color: {accent:#3399ff};
                              selection-color: {base:#ffffff}; }
QComboBox QAbstractItemView::item { padding: 1px 3px; border: none; border-radius: 0; }
QComboBox QAbstractItemView::item:selected { background: {accent:#3399ff}; color: {base:#ffffff}; }
QComboBox QAbstractItemView::item:hover:!selected { background: transparent; }
QListView::item:selected, QTreeView::item:selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {selection:#dcebfc},
                       stop:1 {selection:#c1dbfc}); border: 1px solid {selectionBorder:#7da2ce}; border-radius: 3px; color: #000000; }
QListView::item:hover:!selected, QTreeView::item:hover:!selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                       stop:0 {hover:#fafbfd}, stop:1 {hover:#ebf3fd}); border: 1px solid {hover:#b8d6fb}; border-radius: 3px; }
QGroupBox { border: 1px solid #cdd7db; border-radius: 3px; margin-top: 8px; padding-top: 6px; }
QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; }
QProgressBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f3f3f3, stop:0.25 #fcfcfc, stop:0.5 #dbdbdb, stop:1 #cacaca);
               border: 1px solid #8e8f8f; border-radius: 3px; text-align: center; color: #222222; }
QProgressBar::chunk { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #a6f2b3, stop:0.25 #5fe474, stop:0.5 #0bd82c,
                      stop:1 #0bc128); border-radius: 2px; }
QTabWidget::pane { background: {base:#ffffff}; border: 1px solid #8e8f8f; }
QTabBar::tab { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {button:#f2f2f2}, stop:0.45 {button:#f2f2f2}, stop:0.4501 {button:#ebebeb},
               stop:1 {button:#cfcfcf}); border: 1px solid {border:#8e8f8f}; padding: 3px 8px; margin-right: -1px; color: {text:#222222}; }
QTabBar::tab:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#eaf6fd}, stop:0.45 {hover:#eaf6fd}, stop:0.4501 {hover:#bee6fd},
               stop:1 {hover:#a7d9f5}); border-color: {selectionBorder:#3c7fb1}; }
QTabBar::tab:selected { background: {base:#ffffff}; border-bottom-color: {base:#ffffff}; }
QToolTip { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:1 #e4e5f0); color: #575757;
           border: 1px solid #767676; border-radius: 2px; }
QScrollBar:vertical { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #e5e5e5, stop:0.2 #f0f0f0, stop:1 #f0f0f0); width: 17px; margin: 0; }
QScrollBar:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #e5e5e5, stop:0.2 #f0f0f0, stop:1 #f0f0f0); height: 17px; margin: 0; }
QScrollBar::handle { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #f5f5f5, stop:0.45 #f0f0f0, stop:0.4501 #e6e6e6, stop:1 #dedede);
                     border: 1px solid #8e8f8f; border-radius: 3px; min-height: 18px; min-width: 18px; margin: 1px; }
QScrollBar::handle:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f5f5f5, stop:0.45 #f0f0f0, stop:0.4501 #e6e6e6, stop:1 #dedede); }
QScrollBar::handle:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #eaf6fd, stop:0.45 #eaf6fd, stop:0.4501 #bee6fd, stop:1 #a7d9f5);
                           border-color: #3c7fb1; }
QScrollBar::handle:horizontal:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #eaf6fd, stop:0.45 #eaf6fd, stop:0.4501 #bee6fd, stop:1 #a7d9f5); }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: transparent; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QSlider::groove:horizontal { height: 3px; background: #f0f0f0; border: 1px solid #999999; border-bottom-color: #ffffff; }
QSlider::groove:vertical { width: 3px; background: #f0f0f0; border: 1px solid #999999; border-right-color: #ffffff; }
QSlider::handle:horizontal { width: 10px; margin: -8px 0; border: 1px solid #8e8f8f; border-radius: 2px;
                             background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #f2f2f2, stop:0.45 #f2f2f2, stop:0.4501 #ebebeb, stop:1 #cfcfcf); }
QSlider::handle:vertical { height: 10px; margin: 0 -8px; border: 1px solid #8e8f8f; border-radius: 2px;
                           background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f2f2f2, stop:0.45 #f2f2f2, stop:0.4501 #ebebeb, stop:1 #cfcfcf); }
QSlider::handle:hover { border-color: #3c7fb1; background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #eaf6fd, stop:0.45 #eaf6fd,
                        stop:0.4501 #bee6fd, stop:1 #a7d9f5); }
)"), s, windows7());
}

// Windows 7 oscuro: los mismos degradados de cristal de 7.css, en grises oscuros y azules apagados.
QString win7DarkStyleSheet(const Spec& s)
{
    return recolored(QStringLiteral(R"(
QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {button:#4a4e54}, stop:0.45 {button:#44484e}, stop:0.4501 {button:#3a3e44},
              stop:1 {button:#2e3136}); border: 1px solid {border:#5f646b}; border-radius: 3px; color: {text:#ececec}; padding: 3px 12px; }
QPushButton:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#3f5a78}, stop:0.45 {hover:#3a5470}, stop:0.4501 {hover:#2f4862},
                    stop:1 {hover:#284057}); border-color: {selectionBorder:#5c95d0}; }
QPushButton:pressed, QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#2a3f56}, stop:0.3 {hover:#284057},
                    stop:0.5 {hover:#284057}, stop:0.5001 {hover:#213650}, stop:1 {hover:#1c2f45}); border-color: {selectionBorder:#4c7fb4}; }
QPushButton:default { border-color: {selectionBorder:#5c95d0}; }
QPushButton:disabled { background: #33363a; border-color: #45494e; color: #7c7f84; }
QComboBox:!editable { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {button:#4a4e54}, stop:0.45 {button:#44484e}, stop:0.4501 {button:#3a3e44},
                      stop:1 {button:#2e3136}); border: 1px solid {border:#5f646b}; border-radius: 3px; color: {text:#ececec}; }
QComboBox:!editable:hover, QComboBox:!editable:on { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#3f5a78},
                      stop:0.45 {hover:#3a5470}, stop:0.4501 {hover:#2f4862}, stop:1 {hover:#284057}); border-color: {selectionBorder:#5c95d0}; }
QLineEdit, QAbstractSpinBox, QPlainTextEdit, QTextEdit, QComboBox:editable { background: {base:#1e1f22}; border: 1px solid;
              border-color: #5a5f66 #44484e #3e4247 #44484e; border-radius: 2px; color: #ececec; }
QLineEdit:hover, QAbstractSpinBox:hover, QPlainTextEdit:hover, QTextEdit:hover, QComboBox:editable:hover {
              border-color: #4f86c6 #3d5f86 #36547a #3d5f86; }
QLineEdit:focus, QAbstractSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus, QComboBox:editable:focus {
              border-color: #5c95d0 #4677ab #3f6c9c #4677ab; }
QMenuBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {toolBar:#3c4048}, stop:0.2 {toolBar:#3a3e45}, stop:0.25 {toolBar:#33373d}, stop:0.43 {toolBar:#33373d},
           stop:0.48 {toolBar:#2a2d32}, stop:1 {toolBar:#30343a}); border-color: #4a5260; color: #f0f0f0; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: {accent:#3399ff}; color: #ffffff; border-color: {accent:#3399ff}; }
QMenu { background: {window:#2b2d30}; color: {text:#ececec}; border: 1px solid rgba(255, 255, 255, 60); padding: 2px; }
QMenu::item:selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 rgba(92, 149, 208, 110),
                       stop:0.9 rgba(60, 100, 150, 140), stop:1 rgba(92, 149, 208, 120)); border: 1px solid {selectionBorder:#4f86c6};
                       border-radius: 3px; color: #ffffff; }
QMenu::separator { height: 1px; background: #45494e; margin: 3px 2px 3px 28px; }
QToolBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {toolBar:#3a3e45}, stop:1 {toolBar:#2c2f34}); }
QToolBar#ToolOptionsBar { border-bottom: 1px solid #4a5260; }
QToolButton:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#3d4f63}, stop:1 {hover:#2f3f52}); border: 1px solid {selectionBorder:#4f86c6};
                    border-radius: 3px; }
QToolButton:checked, QToolButton:pressed { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {selection:#2c4560}, stop:1 {selection:#223a54});
                    border: 1px solid {selectionBorder:#5c95d0}; border-radius: 3px; }
QStatusBar { background: {statusBar:#2b2d30}; border-top: 1px solid #45494e; }
QHeaderView::section { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #44484e, stop:0.45 #3e4248, stop:0.4501 #383c42,
                       stop:1 #33363b); border: 1px solid #4a4e54; padding: 2px 8px; color: #ececec; }
QAbstractItemView { selection-background-color: {selection:#26476b}; selection-color: #ffffff; }
QComboBox QAbstractItemView { background: {base:#1e1f22}; color: #ececec; border: 1px solid #6a6f76; selection-background-color: {accent:#3399ff};
                              selection-color: #ffffff; }
QComboBox QAbstractItemView::item { padding: 1px 3px; border: none; border-radius: 0; }
QComboBox QAbstractItemView::item:selected { background: {accent:#3399ff}; color: #ffffff; }
QComboBox QAbstractItemView::item:hover:!selected { background: transparent; }
QListView::item:selected, QTreeView::item:selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {selection:#34587f},
                       stop:1 {selection:#284768}); border: 1px solid {selectionBorder:#4f86c6}; border-radius: 3px; color: #ffffff; }
QListView::item:hover:!selected, QTreeView::item:hover:!selected { background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                       stop:0 {hover:#33404e}, stop:1 {hover:#2c3846}); border: 1px solid {hover:#3d5f86}; border-radius: 3px; }
QGroupBox { border: 1px solid #45494e; border-radius: 3px; margin-top: 8px; padding-top: 6px; }
QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 3px; }
QProgressBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3a3d41, stop:0.25 #44474b, stop:0.5 #2e3134, stop:1 #26282b);
               border: 1px solid #5f646b; border-radius: 3px; text-align: center; color: #ececec; }
QProgressBar::chunk { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #a6f2b3, stop:0.25 #5fe474, stop:0.5 #0bd82c,
                      stop:1 #0bc128); border-radius: 2px; }
QTabWidget::pane { background: {base:#1e1f22}; border: 1px solid #5f646b; }
QTabBar::tab { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {button:#4a4e54}, stop:0.45 {button:#44484e}, stop:0.4501 {button:#3a3e44},
               stop:1 {button:#2e3136}); border: 1px solid {border:#5f646b}; padding: 3px 8px; margin-right: -1px; color: {text:#ececec}; }
QTabBar::tab:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {hover:#3f5a78}, stop:0.45 {hover:#3a5470}, stop:0.4501 {hover:#2f4862},
               stop:1 {hover:#284057}); border-color: {selectionBorder:#5c95d0}; }
QTabBar::tab:selected { background: {base:#1e1f22}; border-bottom-color: {base:#1e1f22}; }
QToolTip { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3a3d41, stop:1 #2b2d30); color: #e0e0e0;
           border: 1px solid #6a6f76; border-radius: 2px; }
QScrollBar:vertical { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #232528, stop:0.2 #2b2d30, stop:1 #2b2d30); width: 17px; margin: 0; }
QScrollBar:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #232528, stop:0.2 #2b2d30, stop:1 #2b2d30); height: 17px; margin: 0; }
QScrollBar::handle { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #4a4e54, stop:0.45 #44484e, stop:0.4501 #3a3e44, stop:1 #33363b);
                     border: 1px solid #5f646b; border-radius: 3px; min-height: 18px; min-width: 18px; margin: 1px; }
QScrollBar::handle:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4a4e54, stop:0.45 #44484e, stop:0.4501 #3a3e44, stop:1 #33363b); }
QScrollBar::handle:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #3f5a78, stop:0.45 #3a5470, stop:0.4501 #2f4862, stop:1 #284057);
                           border-color: #5c95d0; }
QScrollBar::handle:horizontal:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #3f5a78, stop:0.45 #3a5470, stop:0.4501 #2f4862, stop:1 #284057); }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: transparent; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QSlider::groove:horizontal { height: 3px; background: #26282b; border: 1px solid #5f646b; }
QSlider::groove:vertical { width: 3px; background: #26282b; border: 1px solid #5f646b; }
QSlider::handle:horizontal { width: 10px; margin: -8px 0; border: 1px solid #5f646b; border-radius: 2px;
                             background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #4a4e54, stop:0.45 #44484e, stop:0.4501 #3a3e44, stop:1 #2e3136); }
QSlider::handle:vertical { height: 10px; margin: 0 -8px; border: 1px solid #5f646b; border-radius: 2px;
                           background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4a4e54, stop:0.45 #44484e, stop:0.4501 #3a3e44, stop:1 #2e3136); }
QSlider::handle:hover { border-color: #5c95d0; }
)"), s, windows7Dark());
}

namespace {

// Alto contraste, como en Windows: los bordes del color del texto; lo elegido, del color de selección
// con su texto; lo de bajo el puntero, con el borde de ese color, y los botones con sus colores.
QString highContrastStyleSheet(const Spec& s)
{
    // Las herramientas elegidas: el fondo algo teñido del color de selección (sus iconos no cambian de
    // color y sobre él entero no se verían) y el borde de ese color.
    // (Las etiquetas de las barras toman el fondo de botón de la barra y, con él, el color del texto de
    // los botones: llevan el del texto.)
    const QString tint = css(mix(s.window, s.selection, 0.3));
    return QStringLiteral(R"(
QToolTip { background: %1; color: %2; border: 1px solid %2; }
QMenu { background: %1; color: %2; border: 1px solid %2; }
QMenuBar::item:selected, QMenuBar::item:pressed, QMenu::item:selected { background: %3; color: %4; border-color: %3; }
QMenu::item:disabled { color: %7; }
QMenu::separator { background: %2; }
QPushButton, QPushButton#ColorsMoreButton { background: %5; color: %6; border: 1px solid %6; }
QPushButton:hover, QPushButton#ColorsMoreButton:hover { background: %5; border-color: %3; }
QPushButton:pressed, QPushButton:checked, QPushButton#ColorsMoreButton:pressed, QPushButton#ColorsMoreButton:checked {
    background: %3; color: %4; border-color: %3; }
QPushButton:disabled { color: %7; border-color: %7; }
QToolButton:hover { background: %1; border: 1px solid %3; }
QToolButton:checked, QToolButton:pressed { background: %8; border: 1px solid %3; }
QToolButton:disabled { color: %7; }
QLineEdit, QAbstractSpinBox, QComboBox, QTextEdit, QPlainTextEdit { background: %1; color: %2; border: 1px solid %2;
    selection-background-color: %3; selection-color: %4; }
QLineEdit:hover, QAbstractSpinBox:hover, QComboBox:hover, QComboBox:on, QLineEdit:focus, QAbstractSpinBox:focus,
QTextEdit:focus, QPlainTextEdit:focus { border-color: %3; }
QLineEdit:disabled, QAbstractSpinBox:disabled, QComboBox:disabled { color: %7; border-color: %7; }
QComboBox QAbstractItemView { background: %1; color: %2; border: 1px solid %2; }
QAbstractItemView { selection-background-color: %3; selection-color: %4; }
QListView::item:selected, QTreeView::item:selected, QTableView::item:selected { background: %3; color: %4; border-color: %3; }
QListView::item:hover:!selected, QTreeView::item:hover:!selected { background: %1; border: 1px solid %3; }
QTabBar::tab { color: %2; border-color: %2; }
QTabBar::tab:selected, QTabBar#ImageStrip::tab:selected { background: %3; color: %4; border-color: %3; }
QTabBar::tab:hover:!selected, QTabBar#ImageStrip::tab:hover:!selected { background: %1; border-color: %3; }
QGroupBox { border-color: %2; }
QCheckBox::indicator, QRadioButton::indicator, QAbstractItemView::indicator, QGroupBox::indicator { border-color: %2; }
QCheckBox::indicator:hover, QRadioButton::indicator:hover, QAbstractItemView::indicator:hover { border-color: %3; }
QCheckBox:disabled, QRadioButton:disabled, QLabel:disabled, QGroupBox:disabled { color: %7; }
QScrollBar::handle { background: %2; }
QScrollBar::handle:hover, QScrollBar::handle:pressed { background: %3; }
QStatusBar { border-top: 1px solid %2; }
QToolBar QLabel, QStatusBar QLabel { color: %2; }
)")
        .arg(css(s.window), css(s.text), css(s.selection), css(s.selectedText), css(s.button), css(s.buttonText),
             css(s.disabledText), tint);
}

} // namespace

// macOS «Old»: dónde acaba el degradado de la barra de arriba (TopRow) y empieza el de la barra de
// opciones, que sigue hasta 'toolBar'.
QColor macOldBarMiddle(const Spec& s)
{
    return mix(s.menuBar, s.toolBar, 0.72);
}

QString styleSheet(const Spec& s)
{
    const int d = int(s.density);
    const int r = s.radius;
    const int pad = std::array{1, 2, 4}[d];
    const int menuV = std::array{3, 4, 6}[d];
    const int menuH = std::array{6, 8, 12}[d];
    const int pushV = std::array{2, 3, 5}[d];
    const int pushH = std::array{8, 12, 16}[d];
    const QColor line = mix(s.toolBar, s.text, s.dark ? 0.18 : 0.14);
    const QColor field = s.dark ? s.border.lighter(125) : s.border.darker(125);
    // Paint.NET en claro: los botones bajo el puntero, celestes como las filas de las listas.
    const QColor buttonHover = s.paintNet ? s.hover : s.dark ? s.button.lighter(122) : mix(s.button, s.accent, 0.10);
    const QColor buttonPressed = mix(s.button, s.accent, s.dark ? 0.35 : 0.22);
    const QColor hoverBorder = mix(s.hover, s.selectionBorder, 0.45);
    const QColor disabled = s.disabledText.isValid() ? s.disabledText : mix(s.text, s.window, 0.55);
    const QColor menu = s.dark ? s.window : mix(s.window, s.base, 0.5);
    const QColor track = mix(s.window, s.base, 0.4);
    const QColor thumb = mix(s.window, s.text, s.dark ? 0.32 : 0.25);
    const QColor sliderTrack = mix(s.window, s.text, s.dark ? 0.55 : 0.3);

    // Botones de las barras: planos (Paint.NET), con marco o redondeados.
    const int toolRadius = s.buttonStyle == ButtonStyle::Rounded ? std::max(r, s.iconSize / 2 + pad + 1) : r;
    const QString toolIdle = s.buttonStyle == ButtonStyle::Framed
                                 ? QStringLiteral("background: %1; border: 1px solid %2;").arg(css(s.button), css(s.border))
                                 : QStringLiteral("background: transparent; border: 1px solid transparent;");

    QString qss = QStringLiteral(R"(
QWidget#TopRow { background: %1; }
QMenuBar { background: %2; color: %3; border: 1px solid %4; border-bottom: none;
           border-top-left-radius: %5px; border-top-right-radius: %5px; padding: 1px 2px; }
QMenuBar::item { background: transparent; padding: %6px %7px; border: 1px solid transparent; border-radius: %5px; }
QMenuBar::item:selected { background: %8; border-color: %9; }
QMenuBar::item:pressed { background: %10; border-color: %11; }
)")
                      .arg(css(s.menuBar), css(s.toolBar), css(s.menuBarText), css(line))
                      .arg(r)
                      .arg(menuV - 1)
                      .arg(menuH)
                      .arg(css(s.hover), css(hoverBorder), css(s.selection), css(s.selectionBorder));

    qss += QStringLiteral(R"(
QMenu { background: %1; color: %2; border: 1px solid %3; padding: 3px; }
QMenu::item { padding: %4px 24px %4px %5px; border: 1px solid transparent; border-radius: %6px; }
QMenu::item:selected { background: %7; border-color: %8; color: %2; }
QMenu::item:disabled { color: %9; }
QMenu::separator { height: 1px; background: %10; margin: 3px 6px; }
QToolTip { background: %11; color: %2; border: 1px solid %3; padding: 2px; }
)")
               .arg(css(menu), css(s.text), css(s.border))
               .arg(menuV)
               .arg(menuH)
               .arg(r)
               .arg(css(s.selection), css(s.selectionBorder), css(disabled), css(line), css(s.base));

    qss += QStringLiteral(R"(
QToolBar { background: %1; border: none; spacing: 2px; padding: 1px 4px; }
QToolBar#ToolOptionsBar { border-bottom: 1px solid %2; }
QToolBar::separator { background: %2; width: 1px; height: 1px; margin: 4px 3px; }
QStatusBar { background: %3; color: %4; border-top: 1px solid %2; }
QStatusBar::item { border: none; }
QToolButton { %5 border-radius: %6px; padding: %7px; color: %4; }
QToolButton:hover { background: %8; border-color: %9; }
QToolButton:checked, QToolButton:pressed { background: %10; border-color: %11; }
QToolButton:disabled { color: %12; }
QToolButton[popupMode="1"] { padding-right: 14px; }
QToolButton[popupMode="2"] { padding-right: 10px; }
QToolButton::menu-indicator { subcontrol-origin: padding; subcontrol-position: center right; }
QToolButton#ImageListButton { padding-right: %7px; }
QToolButton#ImageListButton::menu-indicator { image: none; width: 0px; }
)")
               .arg(css(s.toolBar), css(line), css(s.statusBar), css(s.text), toolIdle)
               .arg(toolRadius)
               .arg(pad)
               .arg(css(s.hover), css(hoverBorder), css(s.selection), css(s.selectionBorder), css(disabled));

    qss += QStringLiteral(R"(
QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: %5px %6px; }
QPushButton:hover { background: %7; border-color: %8; }
QPushButton:pressed, QPushButton:checked { background: %9; border-color: %8; }
QPushButton:default { border-color: %8; }
QPushButton:disabled { color: %10; background: %11; border-color: %12; }
QDialogButtonBox QPushButton { min-width: 72px; }
QComboBox { background: %1; color: %2; border: 1px solid %3; border-radius: %4px; padding: %13px 6px; }
QComboBox:editable { background: %14; border-color: %15; }
QComboBox:hover, QComboBox:on { border-color: %8; }
QComboBox:disabled { color: %10; }
QComboBox QAbstractItemView { background: %14; color: %2; border: 1px solid %3; outline: 0;
                              selection-background-color: %16; selection-color: %2; }
)")
               .arg(css(s.button), css(s.text), css(s.border))
               .arg(r)
               .arg(pushV)
               .arg(pushH)
               .arg(css(buttonHover), css(s.accent), css(buttonPressed), css(disabled), css(mix(s.button, s.window, 0.5)),
                    css(mix(s.border, s.window, 0.5)))
               .arg(std::max(1, pushV - 1))
               .arg(css(s.base), css(field), css(s.selection));

    qss += QStringLiteral(R"(
QLineEdit, QAbstractSpinBox, QPlainTextEdit, QTextEdit {
    background: %1; color: %2; border: 1px solid %3; border-radius: %4px;
    selection-background-color: %5; selection-color: %6; }
QLineEdit { padding: %7px 4px; }
QAbstractSpinBox { padding: %8px 2px; }
QLineEdit:focus, QAbstractSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus { border-color: %5; }
QLineEdit:disabled, QAbstractSpinBox:disabled { color: %9; }
QAbstractItemView { background: %1; color: %2; outline: 0; alternate-background-color: %10;
                    selection-background-color: %11; selection-color: %2; }
QListView::item:selected { background: %11; color: %2; border: 1px solid %12; }
QTreeView::item:selected { background: %11; color: %2; }
QListView::item:hover:!selected, QTreeView::item:hover:!selected { background: %13; }
QHeaderView::section { background: %14; color: %2; border: none; border-right: 1px solid %15;
                       border-bottom: 1px solid %15; padding: 3px 6px; }
)")
               .arg(css(s.base), css(s.text), css(field))
               .arg(r)
               .arg(css(s.accent), css(contrast(s.accent)))
               .arg(std::max(1, pad))
               .arg(std::max(0, pad - 1))
               .arg(css(disabled), css(mix(s.base, s.text, 0.04)), css(s.selection), css(s.selectionBorder),
                    css(s.hover), css(s.window), css(line));

    qss += QStringLiteral(R"(
QScrollBar:vertical { background: %1; width: 14px; margin: 0; border: none; }
QScrollBar:horizontal { background: %1; height: 14px; margin: 0; border: none; }
QScrollBar::handle { background: %2; border-radius: %3px; }
QScrollBar::handle:vertical { min-height: 24px; margin: 3px; }
QScrollBar::handle:horizontal { min-width: 24px; margin: 3px; }
QScrollBar::handle:hover { background: %4; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QSlider::groove:horizontal { height: 2px; background: %5; border: none; }
QSlider::groove:vertical { width: 2px; background: %5; border: none; }
QSlider::handle:horizontal { background: %6; width: 8px; margin: -8px 0; border-radius: 2px; }
QSlider::handle:vertical { background: %6; height: 8px; margin: 0 -8px; border-radius: 2px; }
QSlider::handle:hover { background: %7; }
QSlider::handle:disabled { background: %8; }
QProgressBar { background: %9; color: %10; border: 1px solid %11; border-radius: %12px; text-align: center; }
QProgressBar::chunk { background: %6; }
)")
               .arg(css(track), css(thumb))
               .arg(r > 0 ? 4 : 0)
               .arg(css(thumb.lighter(s.dark ? 130 : 85)), css(sliderTrack), css(s.accent), css(s.accent.lighter(120)),
                    css(disabled), css(s.base), css(s.text), css(s.border))
               .arg(r);

    qss += QStringLiteral(R"(
QTabWidget::pane { border: 1px solid %1; background: %2; top: -1px; }
QTabBar::tab { background: %3; color: %4; border: 1px solid %1; padding: 4px 10px; margin-right: -1px;
               border-top-left-radius: %5px; border-top-right-radius: %5px; }
QTabBar::tab:selected { background: %2; border-bottom-color: %2; }
QTabBar#ImageStrip::tab { background: transparent; border: 1px solid transparent; margin: 2px 1px; padding: 2px 4px;
                          border-radius: %5px; }
QTabBar#ImageStrip::tab:selected { background: %6; border-color: %7; }
QTabBar#ImageStrip::tab:hover:!selected { background: %8; border-color: %9; }
)")
               .arg(css(s.border), css(s.window), css(s.button), css(s.text))
               .arg(r)
               .arg(css(s.selection), css(s.accent), css(s.hover), css(hoverBorder));

    // Casillas: en claro, marca oscura sobre blanco (Windows 10); en oscuro, rellenas de acento.
    const QColor checkFill = s.dark ? s.accent : s.base;
    const QColor checkMark = s.dark ? contrast(s.accent) : s.text;
    const QColor indicatorBorder = s.dark ? mix(s.border, s.text, 0.25) : mix(s.border, s.text, 0.45);
    qss += QStringLiteral(R"(
QCheckBox::indicator, QAbstractItemView::indicator, QGroupBox::indicator {
    width: 13px; height: 13px; border: 1px solid %1; background: %2; border-radius: %3px; }
QRadioButton::indicator { width: 13px; height: 13px; border: 1px solid %1; background: %2; border-radius: 7px; }
QCheckBox::indicator:hover, QRadioButton::indicator:hover, QAbstractItemView::indicator:hover { border-color: %4; }
QCheckBox::indicator:checked, QAbstractItemView::indicator:checked, QGroupBox::indicator:checked {
    background: %5; border-color: %6; image: url("%7"); }
QCheckBox::indicator:indeterminate, QAbstractItemView::indicator:indeterminate {
    background: %5; border-color: %6; image: url("%8"); }
QRadioButton::indicator:checked { image: url("%9"); }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { background: %10; border-color: %11; }
FloatingPanel QAbstractItemView { background: %12; border: none; }
)")
               .arg(css(indicatorBorder), css(s.base))
               .arg(std::min(r, 3))
               .arg(css(s.accent), css(checkFill), css(s.dark ? s.accent : indicatorBorder),
                    indicatorImage("check", checkMark), indicatorImage("partial", checkMark),
                    indicatorImage("dot", s.dark ? s.accent.lighter(130) : s.accent), css(mix(s.base, s.window, 0.5)),
                    css(mix(indicatorBorder, s.window, 0.5)), css(s.panel));

    // Flechas de desplegables y cajas numéricas (con borde propio, Qt ya no las dibuja).
    const QColor arrow = mix(s.text, s.window, 0.25);
    qss += QStringLiteral(R"(
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 18px; border: none; }
QComboBox::down-arrow { image: url("%1"); width: 10px; height: 10px; }
QComboBox::down-arrow:disabled { image: url("%2"); }
QAbstractSpinBox { padding-right: 15px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { subcontrol-origin: border; width: 15px; border: none;
                                                             border-left: 1px solid %3; background: transparent; }
QAbstractSpinBox::up-button { subcontrol-position: top right; }
QAbstractSpinBox::down-button { subcontrol-position: bottom right; }
QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: %4; }
QAbstractSpinBox::up-button:pressed, QAbstractSpinBox::down-button:pressed { background: %5; }
QAbstractSpinBox::up-arrow { image: url("%6"); width: 9px; height: 9px; }
QAbstractSpinBox::down-arrow { image: url("%1"); width: 9px; height: 9px; }
QAbstractSpinBox::up-arrow:disabled, QAbstractSpinBox::up-arrow:off { image: url("%7"); }
QAbstractSpinBox::down-arrow:disabled, QAbstractSpinBox::down-arrow:off { image: url("%2"); }
QToolButton::menu-button { subcontrol-origin: padding; subcontrol-position: center right; width: 12px; border: none;
                           background: transparent; }
QToolButton::menu-arrow { image: url("%1"); width: 8px; height: 8px; }
QToolButton::menu-arrow:disabled { image: url("%2"); }
)")
               .arg(indicatorImage("down", arrow), indicatorImage("down", disabled), css(mix(field, s.base, 0.5)),
                    css(s.hover), css(s.selection), indicatorImage("up", arrow), indicatorImage("up", disabled));
    if (s.classic) {
        qss.remove(QRegularExpression(QStringLiteral("^QPushButton[^{]*\\{[^}]*\\}[^\n]*\n?"), QRegularExpression::MultilineOption));
        qss += classicStyleSheet(s);
    }
    // Tirador de los deslizadores mientras se pulsa (SliderBehavior): del color del texto, como el
    // blanco de Paint.NET en el tema oscuro.
    qss += QStringLiteral("QSlider[kaintPressed=\"true\"]::handle { background: %1; }\n").arg(css(s.text));
    // Botones de las ventanas de la esquina superior derecha, como en Paint.NET: los activos con
    // el acento translúcido sobre la franja y un borde del acento (no el celeste de la selección).
    // Con el color de selección propio, ese.
    const QColor corner = s.ownSelection ? s.selectionBorder : s.accent;
    if (!s.classic)
        qss += QStringLiteral(R"(
QWidget#CornerButtons QToolButton:checked { background: %1; border: 1px solid %2; }
QWidget#CornerButtons QToolButton:checked:hover { background: %3; }
)")
                   .arg(QStringLiteral("rgba(%1, %2, %3, 64)").arg(corner.red()).arg(corner.green()).arg(corner.blue()),
                        css(corner),
                        QStringLiteral("rgba(%1, %2, %3, 96)").arg(corner.red()).arg(corner.green()).arg(corner.blue()));
    // (Con el alto contraste no: sus colores fijos, los de Paint.NET, no se verían.)
    if (s.paintNet && !s.highContrast)
        qss += paintNetStyleSheet(s, line);
    // Azul: las dos barras de herramientas forman un solo degradado de casi blanco a azul claro (la
    // fila de arriba lo pinta bajo la barra principal y sigue en la de opciones), con una línea azul
    // oscura debajo; la franja de botones de las ventanas, azulada.
    if (s.blue)
        qss += QStringLiteral(R"(
QToolBar#MainToolBar { background: transparent; }
QToolBar#ToolOptionsBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ebf1f9, stop:0.65 #dce7f5, stop:1 #dce7f5);
                          border-bottom: 1px solid #365d90; }
QStatusBar { border-top: 1px solid #a9bcd4; }
QWidget#PanelButtons { background: #d5dde7; border-top: 1px solid #58769c; }
)");
    // Windows 7: lo último, para que sus degradados manden. La fila de arriba la pinta ella misma
    // (con la barra de título simulada, deja ver el cristal de Aero del marco en la del título).
    if (s.win7) {
        qss += s.dark ? win7DarkStyleSheet(s) : win7StyleSheet(s);
        qss += QStringLiteral("QWidget#TopRow { background: transparent; }\n");
    }
    // Windows XP: lo mismo, con los de Luna.
    if (s.xp)
        qss += xpStyleSheet();
    // Paint.NET: los deslizadores los dibuja KaintStyle (el tirador azul con punta), no la hoja. Se
    // quita cada regla entera: las de Windows 7 ocupan dos líneas, y la segunda, suelta, estropeaba
    // el resto de la hoja (la flecha de abajo de las cajas numéricas salía con el dibujo de Qt).
    if (s.paintNet && !s.classic)
        qss.remove(QRegularExpression(QStringLiteral("^QSlider[^{]*\\{[^}]*\\}[^\n]*\n?"), QRegularExpression::MultilineOption));
    // macOS «Old» (OS X Lion a Mavericks): la barra de arriba la pinta TopRow en un degradado (el
    // título, los menús y la barra principal, transparentes encima) que sigue en la barra de opciones;
    // los botones de Aqua (blanco a gris claro, el predeterminado y el pulsado en azul) y la barra de
    // estado también en degradado.
    if (s.macOld && !s.highContrast) {
        const QColor mid = macOldBarMiddle(s);
        const QColor edge = s.dark ? QColor(0x26, 0x26, 0x26) : QColor(0xa4, 0xa4, 0xa4);
        const QColor statusTop = s.dark ? QColor(0x4c, 0x4c, 0x4c) : QColor(0xe9, 0xe9, 0xe9);
        const QColor statusBottom = s.dark ? QColor(0x3a, 0x3a, 0x3a) : QColor(0xcf, 0xcf, 0xcf);
        const QColor buttonTop = s.dark ? QColor(0x6a, 0x6a, 0x6a) : QColor(0xff, 0xff, 0xff);
        const QColor buttonBottom = s.dark ? QColor(0x52, 0x52, 0x52) : QColor(0xec, 0xec, 0xec);
        const QColor buttonEdge = s.dark ? QColor(0x2c, 0x2c, 0x2c) : QColor(0xa6, 0xa6, 0xa6);
        const QColor buttonEdgeLow = s.dark ? QColor(0x22, 0x22, 0x22) : QColor(0x8e, 0x8e, 0x8e);
        // El azul de Aqua: el botón predeterminado, con el brillo partido por la mitad, y el pulsado.
        const QColor aquaTop = s.dark ? QColor(0x6d, 0x9c, 0xdc) : QColor(0xd4, 0xe7, 0xfb);
        const QColor aquaMid = s.dark ? QColor(0x4b, 0x7e, 0xc8) : QColor(0xa5, 0xcc, 0xf4);
        const QColor aquaLow = s.dark ? QColor(0x3d, 0x70, 0xbc) : QColor(0x8c, 0xbc, 0xf0);
        const QColor aquaBottom = s.dark ? QColor(0x56, 0x8a, 0xd2) : QColor(0xbd, 0xdb, 0xf8);
        const QColor aquaEdge = s.dark ? QColor(0x23, 0x4a, 0x80) : QColor(0x5b, 0x87, 0xbf);
        qss += QStringLiteral(R"(
QWidget#TopRow { background: transparent; }
QMenuBar { background: transparent; border: none; }
QToolBar#MainToolBar { background: transparent; border: none; }
QToolBar#ToolOptionsBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2); border-bottom: 1px solid %3; }
QStatusBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %4, stop:1 %5); border-top: 1px solid %3; }
QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %6, stop:1 %7); color: %8; border: 1px solid %9;
    border-bottom-color: %10; border-radius: 4px; padding: 3px 14px; }
QPushButton:hover { border-color: %9; border-bottom-color: %10; }
QPushButton:default { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %11, stop:0.5 %12, stop:0.51 %13, stop:1 %14);
    border-color: %15; }
QPushButton:pressed, QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %12, stop:1 %13);
    border-color: %15; }
QPushButton:disabled { background: %16; color: %17; border-color: %18; }
)")
                   .arg(css(mid), css(s.toolBar), css(edge), css(statusTop), css(statusBottom), css(buttonTop),
                        css(buttonBottom), css(s.text), css(buttonEdge))
                   .arg(css(buttonEdgeLow), css(aquaTop), css(aquaMid), css(aquaLow), css(aquaBottom), css(aquaEdge),
                        css(mix(s.button, s.window, 0.5)), css(disabled), css(mix(buttonEdge, s.window, 0.5)));
    }
    // El editor de color de los efectos y complementos (1.3.2), como el ColorWheel de Paint.NET en
    // claro: los valores R, V, A con sus dos botones con recuadro y triángulos rellenos; el que ya no
    // puede subir (255) o bajar (0), con el triángulo gris. En oscuro, Paint.NET se parece a la
    // ventana Colores, así que se quedan como allí. (Los temas de Windows clásico, XP y 7 ya tienen
    // los suyos.)
    if (!s.dark && !s.classic && !s.xp && !s.win7 && !s.highContrast) {
        const QColor spinButton = mix(s.button, s.window, 0.5);
        const QColor spinEdge = mix(field, s.window, 0.35);
        const QColor spinArrow(0x1a, 0x1a, 0x1a);
        const QColor spinOff = mix(s.text, s.window, 0.7);
        qss += QStringLiteral(R"(
InlineColorEditor QAbstractSpinBox { padding-right: 17px; }
InlineColorEditor QAbstractSpinBox::up-button, InlineColorEditor QAbstractSpinBox::down-button { subcontrol-origin: border;
    width: 14px; background: %1; border: 1px solid %2; }
InlineColorEditor QAbstractSpinBox::up-button { subcontrol-position: top right; margin: 1px 1px 0px 0px; }
InlineColorEditor QAbstractSpinBox::down-button { subcontrol-position: bottom right; margin: 0px 1px 1px 0px; }
InlineColorEditor QAbstractSpinBox::up-button:hover, InlineColorEditor QAbstractSpinBox::down-button:hover { background: %3; }
InlineColorEditor QAbstractSpinBox::up-button:pressed, InlineColorEditor QAbstractSpinBox::down-button:pressed { background: %4; }
InlineColorEditor QAbstractSpinBox::up-arrow { image: url("%5"); width: 9px; height: 9px; }
InlineColorEditor QAbstractSpinBox::down-arrow { image: url("%6"); width: 9px; height: 9px; }
InlineColorEditor QAbstractSpinBox::up-arrow:disabled, InlineColorEditor QAbstractSpinBox::up-arrow:off { image: url("%7"); }
InlineColorEditor QAbstractSpinBox::down-arrow:disabled, InlineColorEditor QAbstractSpinBox::down-arrow:off { image: url("%8"); }
)")
                   .arg(css(spinButton), css(spinEdge), css(buttonHover), css(buttonPressed), indicatorImage("tri-up", spinArrow),
                        indicatorImage("tri-down", spinArrow), indicatorImage("tri-up", spinOff), indicatorImage("tri-down", spinOff));
    }
    if (s.dark && !s.classic && !s.xp && !s.win7 && !s.highContrast) {
        // En oscuro, como las casillas de la ventana Colores (no las de los diálogos de efectos, con
        // las flechas sobre blanco).
        const QColor arrow = mix(s.text, s.window, 0.25);
        qss += QStringLiteral(R"(
InlineColorEditor QAbstractSpinBox { padding-right: 15px; }
InlineColorEditor QAbstractSpinBox::up-button, InlineColorEditor QAbstractSpinBox::down-button { subcontrol-origin: border;
    width: 15px; margin: 0px; border: none; border-left: 1px solid %1; background: transparent; }
InlineColorEditor QAbstractSpinBox::up-button { subcontrol-position: top right; }
InlineColorEditor QAbstractSpinBox::down-button { subcontrol-position: bottom right; }
InlineColorEditor QAbstractSpinBox::up-button:hover, InlineColorEditor QAbstractSpinBox::down-button:hover { background: %2; }
InlineColorEditor QAbstractSpinBox::up-button:pressed, InlineColorEditor QAbstractSpinBox::down-button:pressed { background: %3; }
InlineColorEditor QAbstractSpinBox::up-arrow { image: url("%4"); width: 9px; height: 9px; }
InlineColorEditor QAbstractSpinBox::down-arrow { image: url("%5"); width: 9px; height: 9px; }
InlineColorEditor QAbstractSpinBox::up-arrow:disabled, InlineColorEditor QAbstractSpinBox::up-arrow:off { image: url("%6"); }
InlineColorEditor QAbstractSpinBox::down-arrow:disabled, InlineColorEditor QAbstractSpinBox::down-arrow:off { image: url("%7"); }
)")
                   .arg(css(mix(field, s.base, 0.5)), css(s.hover), css(s.selection), indicatorImage("up", arrow),
                        indicatorImage("down", arrow), indicatorImage("up", disabled), indicatorImage("down", disabled));
    }
    // Alto contraste: lo último, para que mande.
    if (s.highContrast)
        qss += highContrastStyleSheet(s);
    return qss;
}

// ---------------------------------------------------------------------------
// Arranque y cambio de tema

void captureSystemDefaults()
{
    g_systemIconTheme = QIcon::themeName();
}

void prepare(Scheme scheme)
{
    g_start = scheme;
    if (scheme == Scheme::Kde)
        return;
    // Sin la configuración del escritorio (estilo, paleta, menú global, cambios de tema de
    // Plasma) y con Fusion, que pinta siempre con los colores de Kaint.
    QApplication::setDesktopSettingsAware(false);
    QApplication::setStyle(createStyle());
}

void initStyle(Scheme scheme)
{
    if (g_systemIconTheme.isEmpty())
        captureSystemDefaults();
    watchSystem();
    if (scheme == Scheme::Kde) {
        g_baseFont = QApplication::font();
        g_baseFontSet = true;
        return;
    }
    if (!dynamic_cast<KaintStyle*>(QApplication::style()))
        QApplication::setStyle(createStyle());
    g_fusion = true;
    g_baseFont = desktopFont();
    g_baseFontSet = true;
    QApplication::setFont(g_baseFont);
}

void apply(Scheme scheme)
{
    installAltShortcuts();
    g_current = scheme;
    g_titleBar = computeTitleBarColor();
    if (g_systemIconTheme.isEmpty())
        captureSystemDefaults();
    if (scheme == Scheme::Kde) {
        // Solo al arrancar con él (cambiar desde o hacia KDE reinicia Kaint): estilo, paleta e
        // iconos de Plasma.
        qApp->setStyleSheet(QString());
        QApplication::setPalette(QPalette());
        if (!g_systemIconTheme.isEmpty())
            QIcon::setThemeName(g_systemIconTheme);
        if (g_baseFontSet) {
            QFont font = g_baseFont;
            if (!g_uiFontFamily.isEmpty())
                font.setFamilies({g_uiFontFamily, g_baseFont.family()});
            if (g_uiFontSize > 0)
                font.setPointSize(g_uiFontSize);
            if (font != QApplication::font())
                QApplication::setFont(font);
        }
        g_active = fromPalette(QApplication::palette());
        emit notifier()->changed();
        return;
    }

    if (!g_fusion && QCoreApplication::instance()) {
        QApplication::setStyle(createStyle());
        g_fusion = true;
    }
    if (scheme == Scheme::Custom) {
        Spec spec = custom();
        // Con el estilo de Windows 7 y sin cristal propio (Personalizar…), el «Color de las
        // ventanas» de Configuración, como en sus temas.
        if (spec.win7 && !spec.classic && !spec.glass.isValid() && g_win7Glass.isValid())
            spec.glass = spec.dark ? followGlass(windows7Dark().glass, windows7().glass, g_win7Glass) : g_win7Glass;
        g_active = resolved(spec);
    }
    else if (scheme == Scheme::Windows98)
        g_active = windows98();
    else if (scheme == Scheme::Windows98Alt)
        g_active = windows98Alt();
    else if (scheme == Scheme::WindowsXP)
        g_active = windowsXP();
    else if (scheme == Scheme::Windows7)
        g_active = withTitleBarColor(withWin7Glass(windows7(), g_win7Glass), g_titleBar);
    else if (scheme == Scheme::Windows7Dark)
        g_active = withTitleBarColor(withWin7Glass(windows7Dark(), g_win7Glass), g_titleBar);
    else if (scheme == Scheme::Windows7Basic || scheme == Scheme::Windows7BasicDark)
        g_active = withWin7Glass(windows7Basic(scheme == Scheme::Windows7BasicDark), g_win7Glass);
    else if (scheme == Scheme::Windows8 || scheme == Scheme::Windows8Dark)
        g_active = windows8(scheme == Scheme::Windows8Dark, g_win8Color);
    else if (scheme == Scheme::WindowsVista || scheme == Scheme::WindowsVistaDark)
        g_active = withTitleBarColor(withWin7Glass(windowsVista(scheme == Scheme::WindowsVistaDark), g_win7Glass), g_titleBar);
    else if (scheme == Scheme::Ubuntu || scheme == Scheme::UbuntuDark)
        g_active = linuxDesktop(QStringLiteral("yaru"), scheme == Scheme::UbuntuDark);
    else if (scheme == Scheme::Gnome || scheme == Scheme::GnomeDark)
        g_active = linuxDesktop(QStringLiteral("adwaita"), scheme == Scheme::GnomeDark);
    else if (scheme == Scheme::Mint || scheme == Scheme::MintDark)
        g_active = linuxDesktop(QStringLiteral("mint"), scheme == Scheme::MintDark);
    else if (scheme == Scheme::Elementary || scheme == Scheme::ElementaryDark)
        g_active = linuxDesktop(QStringLiteral("elementary"), scheme == Scheme::ElementaryDark);
    else if (scheme == Scheme::CachyOS)
        g_active = linuxDesktop(QStringLiteral("cachyos"), true);
    else if (scheme == Scheme::MacSierra || scheme == Scheme::MacSierraDark)
        g_active = g_macOld ? macOsOld(scheme == Scheme::MacSierraDark)
                            : linuxDesktop(QStringLiteral("macos"), scheme == Scheme::MacSierraDark);
    else if (scheme == Scheme::ArtCraft || scheme == Scheme::ArtCraftLight)
        g_active = linuxDesktop(QStringLiteral("artcraft"), scheme == Scheme::ArtCraft);
    else if (scheme == Scheme::Rust)
        g_active = linuxDesktop(QStringLiteral("rust"), true);
    else if (scheme == Scheme::Blue)
        g_active = withTitleBarColor(blue(), g_titleBar);
    else if (g_highContrast > 0 && contrastScheme(scheme))
        g_active = highContrast(g_highContrast == kContrastCustom ? g_contrastCustom : contrastColors(g_highContrast));
    else
        g_active = withTitleBarColor(preset(scheme == Scheme::Dark || (scheme == Scheme::System && systemPrefersDark())),
                                     g_titleBar);
    g_active.paintNet = g_look == Look::PaintNet;
    if (g_active.paintNet) {
        // Paint.NET 5: todo más junto, esquinas rectas, iconos de herramientas algo más pequeños y,
        // con sus temas claro y oscuro, la selección azul de sus listas.
        g_active.radius = 0;
        g_active.density = Density::Compact;
        g_active.toolIconSize = std::min(g_active.toolIconSize, 20);
        if (!retroScheme(scheme) && scheme != Scheme::Custom && !g_active.highContrast) {
            g_active.selection = g_active.dark ? QColor(0x19, 0x5b, 0xa0) : QColor(0xcc, 0xe8, 0xff);
            g_active.selectionBorder = g_active.dark ? QColor(0x00, 0x78, 0xd7) : QColor(0x99, 0xd1, 0xff);
            // Bajo el puntero (herramientas, capas, listas), el celeste de Paint.NET en vez de casi
            // blanco; con el oscuro, su contraparte: el mismo tono, apagado y oscuro (más que el azul
            // de la selección, para que no se confundan).
            g_active.hover = g_active.dark ? QColor(0x28, 0x45, 0x5d) : QColor(0xd4, 0xe5, 0xf3);
        }
        // El botón de cerrar de sus ventanas, el mismo rojo con el tema claro y con el oscuro.
        if ((scheme == Scheme::System || scheme == Scheme::Light || scheme == Scheme::Dark) && !g_active.highContrast)
            g_active.panelClose = QColor(0xc7, 0x50, 0x50);
    }
    // El color de selección propio (temas Claro y Oscuro): el fondo de lo elegido; el borde, más
    // oscuro (claro) o más claro (oscuro), y lo de bajo el puntero, a medio camino del fondo de las
    // ventanas.
    if ((scheme == Scheme::System || scheme == Scheme::Light || scheme == Scheme::Dark) && !g_active.highContrast) {
        const QColor own = g_active.dark ? g_selectionDark : g_selectionLight;
        if (own.isValid()) {
            g_active.selection = own;
            g_active.selectionBorder = g_active.dark ? own.lighter(160) : own.darker(135);
            g_active.hover = mix(own, g_active.panel, 0.55);
            g_active.ownSelection = true;
        }
    }

    if (g_baseFontSet) {
        // Fuente propia: la del personalizado o la de Windows 98.
        const bool ownFont = scheme == Scheme::Custom || retroScheme(scheme);
        QFont font = g_baseFont;
        // Si no está la fuente (Microsoft Sans Serif o Segoe UI en Linux), las más parecidas.
        if (ownFont && !g_active.fontFamily.isEmpty())
            font.setFamilies(g_active.win7 || g_active.metro || !g_active.desktop.isEmpty()
                                 ? QStringList{g_active.fontFamily, QStringLiteral("Cantarell"), QStringLiteral("Noto Sans"),
                                               QStringLiteral("Open Sans"), g_baseFont.family()}
                                 : QStringList{g_active.fontFamily, QStringLiteral("Tahoma"), QStringLiteral("DejaVu Sans"),
                                               QStringLiteral("Arial"), QStringLiteral("Liberation Sans"), g_baseFont.family()});
        if (ownFont && g_active.fontSize > 0)
            font.setPointSize(g_active.fontSize);
        font.setStyleStrategy(ownFont && g_active.pixelFont ? QFont::NoAntialias : QFont::PreferDefault);
        font.setHintingPreference(ownFont && g_active.pixelFont ? QFont::PreferFullHinting : g_baseFont.hintingPreference());
        // La de Configuración manda sobre la del sistema y la del tema.
        if (!g_uiFontFamily.isEmpty())
            font.setFamilies({g_uiFontFamily, g_baseFont.family()});
        if (g_uiFontSize > 0)
            font.setPointSize(g_uiFontSize);
        if (font != QApplication::font())
            QApplication::setFont(font);
    }
    setAppPalette(palette(g_active));
    QIcon::setThemeName(iconThemeFor(g_active));
    const QString qss = styleSheet(g_active);
    if (qApp->styleSheet() != qss)
        qApp->setStyleSheet(qss);
#ifdef Q_OS_WIN
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->isVisible() && ownTitleBar(w))
            styleTitleBar(w, QColor());
#endif
    emit notifier()->changed();
}

void setUnderlineShortcuts(bool always)
{
    if (always == g_underlineAlways)
        return;
    g_underlineAlways = always;
    for (QWidget* w : QApplication::allWidgets())
        w->update();
}

void setLook(Look look)
{
    g_look = look;
}

Look look()
{
    return g_look;
}

bool paintNetLook()
{
    return g_current != Scheme::Kde && g_active.paintNet;
}

void setCustom(const Spec& spec)
{
    g_custom = spec;
    g_customLoaded = true;
    if (g_current == Scheme::Custom)
        apply(Scheme::Custom);
}

Spec custom()
{
    if (!g_customLoaded) {
        g_custom = loadCustom();
        g_customLoaded = true;
    }
    return g_custom;
}

bool needsRestart(Scheme scheme)
{
    // El tema de KDE usa la integración de Plasma, que se decide al arrancar.
    return (scheme == Scheme::Kde) != (g_start == Scheme::Kde);
}

Scheme current()
{
    return g_current;
}

Spec specFor(Scheme scheme)
{
    switch (scheme) {
    case Scheme::Custom:
        return resolved(custom());
    case Scheme::Kde:
        return g_current == Scheme::Kde ? fromPalette(QApplication::palette()) : preset(systemPrefersDark());
    case Scheme::Windows98:
        return windows98();
    case Scheme::Windows98Alt:
        return windows98Alt();
    case Scheme::WindowsXP:
        return windowsXP();
    case Scheme::Windows7:
        return withWin7Glass(windows7(), g_win7Glass);
    case Scheme::Windows7Dark:
        return withWin7Glass(windows7Dark(), g_win7Glass);
    case Scheme::Windows7Basic:
    case Scheme::Windows7BasicDark:
        return withWin7Glass(windows7Basic(scheme == Scheme::Windows7BasicDark), g_win7Glass);
    case Scheme::Windows8:
    case Scheme::Windows8Dark:
        return windows8(scheme == Scheme::Windows8Dark, g_win8Color);
    case Scheme::WindowsVista:
    case Scheme::WindowsVistaDark:
        return withWin7Glass(windowsVista(scheme == Scheme::WindowsVistaDark), g_win7Glass);
    case Scheme::Ubuntu:
    case Scheme::UbuntuDark:
        return linuxDesktop(QStringLiteral("yaru"), scheme == Scheme::UbuntuDark);
    case Scheme::Gnome:
    case Scheme::GnomeDark:
        return linuxDesktop(QStringLiteral("adwaita"), scheme == Scheme::GnomeDark);
    case Scheme::Mint:
    case Scheme::MintDark:
        return linuxDesktop(QStringLiteral("mint"), scheme == Scheme::MintDark);
    case Scheme::Elementary:
    case Scheme::ElementaryDark:
        return linuxDesktop(QStringLiteral("elementary"), scheme == Scheme::ElementaryDark);
    case Scheme::CachyOS:
        return linuxDesktop(QStringLiteral("cachyos"), true);
    case Scheme::MacSierra:
    case Scheme::MacSierraDark:
        return g_macOld ? macOsOld(scheme == Scheme::MacSierraDark)
                        : linuxDesktop(QStringLiteral("macos"), scheme == Scheme::MacSierraDark);
    case Scheme::ArtCraft:
    case Scheme::ArtCraftLight:
        return linuxDesktop(QStringLiteral("artcraft"), scheme == Scheme::ArtCraft);
    case Scheme::Rust:
        return linuxDesktop(QStringLiteral("rust"), true);
    case Scheme::Blue:
        return blue();
    case Scheme::Dark:
        return preset(true);
    case Scheme::Light:
        return preset(false);
    case Scheme::System:
        break;
    }
    return preset(systemPrefersDark());
}

Spec active()
{
    return g_current == Scheme::Kde ? fromPalette(QApplication::palette()) : g_active;
}

namespace {
#ifdef Q_OS_WIN
// El color de énfasis de Windows (AccentColor está en ABGR); con 'onlyIfShown', solo si está activado
// «Mostrar el color de énfasis en las barras de título». En las capturas (--screenpreview), nunca
// el de las barras de título: no deben depender de cómo tenga Windows quien las saca.
QColor windowsAccent(bool onlyIfShown)
{
    if (onlyIfShown && qEnvironmentVariableIsSet("KAINT_SCREENPREVIEW"))
        return {};
    const QSettings dwm(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM"), QSettings::NativeFormat);
    if (onlyIfShown && dwm.value(QStringLiteral("ColorPrevalence")).toInt() != 1)
        return {};
    const auto abgr = quint32(dwm.value(QStringLiteral("AccentColor")).toLongLong());
    if (abgr != 0)
        return QColor(int(abgr & 0xff), int(abgr >> 8 & 0xff), int(abgr >> 16 & 0xff));
    return onlyIfShown ? QColor() : QApplication::palette().color(QPalette::Highlight);
}
#endif

// El color de la barra superior según el tema y la configuración (lee el registro en Windows: se
// calcula al aplicar el tema y al cambiar la configuración de Windows, no en cada repintado).
QColor computeTitleBarColor()
{
    // El tema KDE lleva los colores y el estilo de Plasma: ni el color automático (con él, la franja de
    // los menús salía blanca con Breeze oscuro, 1.3.1) ni el de énfasis.
    if (g_current == Scheme::Kde)
        return {};
    // Alto contraste: la barra de título y la franja de los menús, del fondo (ni el énfasis ni el propio).
    if (g_highContrast > 0 && contrastScheme(g_current))
        return {};
    // Los temas de antes (Windows 98, 98 ALT, XP y 7) no llevan el color de énfasis ni el propio: sus
    // barras son las suyas (el color de énfasis sobre la franja de Luna se veía mal, y con Windows 7
    // el título de las ventanas flotantes salía blanco sobre el cristal claro de Aero).
    if (g_current == Scheme::Windows98 || g_current == Scheme::Windows98Alt || g_current == Scheme::WindowsXP
        || g_current == Scheme::Windows7 || g_current == Scheme::Windows7Dark || int(g_current) >= int(Scheme::Windows8))
        return {};
    // El personalizado con el estilo de Windows 7 o XP, igual.
    if (g_current == Scheme::Custom && (custom().win7 || custom().xp) && !custom().classic)
        return {};
    // El color propio de la barra superior (en Windows, con la barra de título de Kaint).
    if (g_customTitleBar.isValid())
        return g_customTitleBar;
#ifdef Q_OS_WIN
    // «Color del sistema»: el de énfasis de Windows, siempre.
    if (g_systemTitleBar)
        return windowsAccent(false);
    // Con «Mostrar el color de énfasis en las barras de título» de Windows activado, ese.
    if (const QColor accent = windowsAccent(true); accent.isValid())
        return accent;
#endif
    // La del tema (como Paint.NET): negra con los temas oscuros; blanca con los claros y el Azul.
    if (g_autoTitleBar) {
        bool dark = g_current == Scheme::Dark || (g_current == Scheme::System && systemPrefersDark());
        if (g_current == Scheme::Custom)
            dark = custom().dark;
        return dark ? QColor(0, 0, 0) : QColor(0xff, 0xff, 0xff);
    }
    return {};
}
} // namespace

QColor titleBarColor()
{
    return g_titleBar;
}

QColor customTitleBarColor()
{
    return g_customTitleBar;
}

bool setSelectionColors(const QColor& light, const QColor& dark)
{
    const QColor l = light.isValid() ? QColor(light.rgb()) : QColor();
    const QColor d = dark.isValid() ? QColor(dark.rgb()) : QColor();
    const bool changed = l != g_selectionLight || d != g_selectionDark;
    g_selectionLight = l;
    g_selectionDark = d;
    return changed;
}

QColor defaultSelectionColor(bool dark)
{
    return dark ? QColor(0x19, 0x5b, 0xa0) : QColor(0xcc, 0xe8, 0xff);
}

bool setAeroTransparency(bool on)
{
    const bool changed = g_aeroTransparency != on;
    g_aeroTransparency = on;
    return changed;
}

bool setMacOld(bool on)
{
    const bool changed = g_macOld != on;
    g_macOld = on;
    return changed;
}

bool macOld()
{
    return g_macOld;
}

bool setWin7Glass(const QColor& color)
{
    const QColor rgb = color.isValid() ? QColor(color.rgb()) : QColor();
    const bool changed = g_win7Glass != rgb;
    g_win7Glass = rgb;
    return changed;
}

QColor win7Glass()
{
    return g_win7Glass;
}

const std::array<Win7Color, 16>& win7Colors()
{
    static const std::array<Win7Color, 16> colors{{
        {QT_TRANSLATE_NOOP("Theme", "Cielo"), 0x74b8fc},
        {QT_TRANSLATE_NOOP("Theme", "Crepúsculo"), 0x2d5fa8},
        {QT_TRANSLATE_NOOP("Theme", "Mar"), 0x32b4b4},
        {QT_TRANSLATE_NOOP("Theme", "Hoja"), 0x3c9a2e},
        {QT_TRANSLATE_NOOP("Theme", "Lima"), 0x9ccf3c},
        {QT_TRANSLATE_NOOP("Theme", "Sol"), 0xf2cf2a},
        {QT_TRANSLATE_NOOP("Theme", "Calabaza"), 0xf39a1e},
        {QT_TRANSLATE_NOOP("Theme", "Rubor"), 0xee7fae},
        {QT_TRANSLATE_NOOP("Theme", "Rubí"), 0xc8282c},
        {QT_TRANSLATE_NOOP("Theme", "Fucsia"), 0xd63ca8},
        {QT_TRANSLATE_NOOP("Theme", "Violeta"), 0x8a4fc4},
        {QT_TRANSLATE_NOOP("Theme", "Lavanda"), 0xb1a5e2},
        {QT_TRANSLATE_NOOP("Theme", "Topo"), 0x9a8a72},
        {QT_TRANSLATE_NOOP("Theme", "Chocolate"), 0x6e4026},
        {QT_TRANSLATE_NOOP("Theme", "Pizarra"), 0x6d747c},
        {QT_TRANSLATE_NOOP("Theme", "Escarcha"), 0xf4f6f8},
    }};
    return colors;
}

bool setWin8Color(const QColor& color)
{
    const QColor rgbColor = color.isValid() ? QColor(color.rgb()) : QColor();
    const bool changed = g_win8Color != rgbColor;
    g_win8Color = rgbColor;
    return changed;
}

QColor win8Color()
{
    return g_win8Color;
}

bool setWin8AeroLite(bool on)
{
    const bool changed = g_win8AeroLite != on;
    g_win8AeroLite = on;
    return changed;
}

bool win8AeroLite()
{
    return g_win8AeroLite;
}

Contrast contrastColors(int variant)
{
    // Texto, hipervínculos, texto deshabilitado, texto seleccionado y su fondo, texto del botón y su
    // fondo, y fondo. Los de Windows 11 (sus vistas previas de «Temas de contraste»): Acuático,
    // Desierto, Anochecer y Cielo nocturno; el propio, de fábrica, Negro en alto contraste de Windows 10.
    auto make = [](QRgb text, QRgb link, QRgb disabled, QRgb selectedText, QRgb selection, QRgb buttonText, QRgb button,
                   QRgb background) {
        return Contrast{rgb(text), rgb(link), rgb(disabled), rgb(selectedText), rgb(selection), rgb(buttonText), rgb(button),
                        rgb(background)};
    };
    switch (variant) {
    case 1:
        return make(0xffffff, 0x75e9fc, 0xa6a6a6, 0x263b50, 0x8ee3f0, 0xffffff, 0x202020, 0x202020);
    case 2:
        return make(0x3d3d3d, 0x1c5e75, 0x676767, 0xfff5e3, 0x2b2b2b, 0x202020, 0xfffaef, 0xfffaef);
    case 3:
        return make(0xffffff, 0x70ebde, 0xa6a6a6, 0x212d3b, 0xabcff2, 0xb6f6f0, 0x2d3236, 0x2d3236);
    case 4:
        return make(0xffffff, 0x8080ff, 0xa6a6a6, 0x2b2b2b, 0xd6b4fd, 0xffee32, 0x000000, 0x000000);
    default:
        return make(0xffffff, 0xffff00, 0x3ff23f, 0x000000, 0x1aebff, 0xffffff, 0x000000, 0x000000);
    }
}

const char* contrastName(int variant)
{
    switch (variant) {
    case 1:
        return QT_TRANSLATE_NOOP("Theme", "Acuático");
    case 2:
        return QT_TRANSLATE_NOOP("Theme", "Desierto");
    case 3:
        return QT_TRANSLATE_NOOP("Theme", "Anochecer");
    case 4:
        return QT_TRANSLATE_NOOP("Theme", "Cielo nocturno");
    case kContrastCustom:
        return QT_TRANSLATE_NOOP("Theme", "Personalizado");
    default:
        return QT_TRANSLATE_NOOP("Theme", "Desactivado");
    }
}

Contrast contrastFromList(const QList<QColor>& colors)
{
    Contrast c = contrastColors(kContrastCustom);
    for (int i = 0; i < ContrastRoleCount && i < colors.size(); ++i)
        if (colors[i].isValid())
            c[size_t(i)] = QColor(colors[i].rgb());
    return c;
}

// Los de Paint.NET en Windows 10 con los colores de alto contraste: todo del fondo, opaco y recto.
Spec highContrast(const Contrast& c)
{
    const QColor background = c[ContrastBackground], text = c[ContrastText], selection = c[ContrastSelection];
    Spec s = preset(background.lightness() < 128);
    s.highContrast = true;
    s.accent = selection;
    s.window = s.base = s.panel = s.toolBar = s.statusBar = s.menuBar = s.workspace = background;
    s.panelTitle = s.panelTitleEnd = background;
    s.text = s.menuBarText = s.panelTitleText = text;
    s.button = c[ContrastButton];
    s.border = text;
    s.selection = s.selectionBorder = selection;
    s.hover = background;
    s.link = c[ContrastLink];
    s.disabledText = c[ContrastDisabled];
    s.selectedText = c[ContrastSelectedText];
    s.buttonText = c[ContrastButtonText];
    s.radius = 0;
    s.panelOpacity = 100;
    return s;
}

bool contrastScheme(Scheme scheme)
{
    return scheme == Scheme::System || scheme == Scheme::Light || scheme == Scheme::Dark;
}

bool setHighContrast(int variant, const Contrast& custom)
{
    variant = std::clamp(variant, 0, kContrastCustom);
    Contrast own = custom;
    for (QColor& color : own)
        if (color.isValid())
            color = QColor(color.rgb());
    const bool changed = g_highContrast != variant || (variant == kContrastCustom && g_contrastCustom != own);
    g_highContrast = variant;
    g_contrastCustom = own;
    return changed;
}

int highContrast()
{
    return g_highContrast;
}

QColor defaultWin8Color()
{
    return rgb(0x6badf6);
}

const std::array<Win7Color, 15>& win8WindowColors()
{
    // Los de «Color y apariencia» de Windows 8 (la tercera captura), sin negro: el negro solo con
    // «Personalizado».
    static const std::array<Win7Color, 15> colors{{
        {QT_TRANSLATE_NOOP("Theme", "Gris"), 0xababab},       {QT_TRANSLATE_NOOP("Theme", "Celeste"), 0x8acfff},
        {QT_TRANSLATE_NOOP("Theme", "Rosa"), 0xf598d6},       {QT_TRANSLATE_NOOP("Theme", "Amarillo"), 0xf3d240},
        {QT_TRANSLATE_NOOP("Theme", "Lima"), 0xadd85f},       {QT_TRANSLATE_NOOP("Theme", "Turquesa"), 0x78d9d9},
        {QT_TRANSLATE_NOOP("Theme", "Naranja"), 0xffaf51},    {QT_TRANSLATE_NOOP("Theme", "Coral"), 0xff6f6f},
        {QT_TRANSLATE_NOOP("Theme", "Fucsia"), 0xf359a8},     {QT_TRANSLATE_NOOP("Theme", "Verde"), 0x47cf74},
        {QT_TRANSLATE_NOOP("Theme", "Lila"), 0xc48aff},       {QT_TRANSLATE_NOOP("Theme", "Azul"), 0x58b1fc},
        {QT_TRANSLATE_NOOP("Theme", "Lavanda"), 0x9898ff},    {QT_TRANSLATE_NOOP("Theme", "Topo"), 0xc3b5a8},
        {QT_TRANSLATE_NOOP("Theme", "Blanco"), 0xfcfcfc},
    }};
    return colors;
}

const std::array<Win7Color, 16>& win8StartColors()
{
    // Los de la pantalla Inicio de Windows 8 (la segunda captura).
    static const std::array<Win7Color, 16> colors{{
        {QT_TRANSLATE_NOOP("Theme", "Verde azulado"), 0x008299}, {QT_TRANSLATE_NOOP("Theme", "Turquesa intenso"), 0x00a0b1},
        {QT_TRANSLATE_NOOP("Theme", "Azul cobalto"), 0x2672ec},  {QT_TRANSLATE_NOOP("Theme", "Azul cielo"), 0x2e8def},
        {QT_TRANSLATE_NOOP("Theme", "Morado"), 0x8c0095},        {QT_TRANSLATE_NOOP("Theme", "Magenta"), 0xa700ae},
        {QT_TRANSLATE_NOOP("Theme", "Índigo"), 0x5133ab},        {QT_TRANSLATE_NOOP("Theme", "Violeta"), 0x643ebf},
        {QT_TRANSLATE_NOOP("Theme", "Granate"), 0xac193d},       {QT_TRANSLATE_NOOP("Theme", "Carmesí"), 0xbf1e4b},
        {QT_TRANSLATE_NOOP("Theme", "Teja"), 0xd24726},          {QT_TRANSLATE_NOOP("Theme", "Mandarina"), 0xdc572e},
        {QT_TRANSLATE_NOOP("Theme", "Verde bosque"), 0x008a00},  {QT_TRANSLATE_NOOP("Theme", "Verde hoja"), 0x00a600},
        {QT_TRANSLATE_NOOP("Theme", "Azul marino"), 0x094ab2},   {QT_TRANSLATE_NOOP("Theme", "Azul real"), 0x0a5bc4},
    }};
    return colors;
}

bool aeroTransparency()
{
    return g_aeroTransparency && active().win7 && !active().basic && g_current != Scheme::Kde;
}

QColor inactiveTitleBarColor()
{
#ifdef Q_OS_WIN
    // Si se eligió uno en el registro (AccentColorInactive, ABGR), ese (salvo con el color propio).
    const QSettings dwm(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM"), QSettings::NativeFormat);
    const QVariant inactive = dwm.value(QStringLiteral("AccentColorInactive"));
    if (inactive.isValid() && !g_customTitleBar.isValid()) {
        const auto abgr = quint32(inactive.toLongLong());
        return QColor(int(abgr & 0xff), int(abgr >> 8 & 0xff), int(abgr >> 16 & 0xff));
    }
#endif
    // Lo que pone Windows a una ventana inactiva: gris oscuro en el modo oscuro, blanco en el claro.
    return isDark() ? QColor(0x2b, 0x2b, 0x2b) : QColor(0xff, 0xff, 0xff);
}

void setCustomTitleBarColor(const QColor& color)
{
    g_customTitleBar = color.isValid() ? QColor(color.rgb()) : QColor();
}

void setAutomaticTitleBar(bool on)
{
    g_autoTitleBar = on;
}

bool automaticTitleBar()
{
    return g_autoTitleBar;
}

void setSystemTitleBar(bool on)
{
    g_systemTitleBar = on;
}

bool systemTitleBar()
{
    return g_systemTitleBar;
}

void setUiFont(const QString& family, int pointSize)
{
    g_uiFontFamily = family.trimmed();
    // (Menos de 6 puntos no se lee: el del sistema o del tema.)
    g_uiFontSize = pointSize < 6 ? 0 : std::min(pointSize, 24);
}

QString uiFontFamily()
{
    return g_uiFontFamily;
}

int uiFontSize()
{
    return g_uiFontSize;
}

Spec withTitleBarColor(Spec spec, const QColor& titleBar)
{
    // Como Paint.NET: con el color de énfasis en las barras de título, las cabeceras de las
    // ventanas flotantes lo llevan también.
    if (titleBar.isValid()) {
        spec.panelTitle = spec.panelTitleEnd = titleBar;
        spec.panelTitleText = contrast(titleBar);
    }
    return spec;
}

void styleTitleBar(QWidget* window, const QColor& band)
{
#ifdef Q_OS_WIN
    // Modo oscuro de la barra nativa (Windows 10 1809+) y, si no lleva el color de énfasis, el de
    // la franja de los menús (Windows 11; en Windows 10 se ignora).
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    const BOOL dark = isDark();
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
    // Con el color de énfasis, o sin franja (diálogos), el color es el del sistema
    // (DWMWA_COLOR_DEFAULT), también si se activó con Kaint abierto.
    COLORREF caption = 0xFFFFFFFF, text = 0xFFFFFFFF;
    // El color propio de la barra superior (Configuración), también en la barra nativa de Windows 11
    // (Windows 10 no deja cambiarla).
    const QColor own = customTitleBarColor().isValid() || g_systemTitleBar ? titleBarColor() : QColor();
    if (own.isValid() && !g_active.win7 && !g_active.xp && !g_active.classic) {
        caption = RGB(own.red(), own.green(), own.blue());
        text = own.lightness() < 128 ? RGB(255, 255, 255) : RGB(0, 0, 0);
    } else if (!titleBarColor().isValid() && band.isValid()) {
        caption = RGB(band.red(), band.green(), band.blue());
        text = band.lightness() < 128 ? RGB(255, 255, 255) : RGB(0, 0, 0);
    }
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof caption);
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof text);
    // Windows 10 no repinta la barra de una ventana ya abierta hasta que se le pide.
    if (window->isVisible())
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#else
    Q_UNUSED(window);
    Q_UNUSED(band);
#endif
}

#ifdef Q_OS_WIN
namespace {
// Mientras se pide a Windows que la pinte inactiva, ese WM_NCACTIVATE se deja pasar.
bool g_forceInactiveTitle = false;
} // namespace
#endif

bool keepTitleBarActive(QWidget* window, const QByteArray& type, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    Q_UNUSED(window);
    auto* msg = static_cast<MSG*>(message);
    if (type != "windows_generic_MSG" || msg->message != WM_NCACTIVATE || msg->wParam || g_forceInactiveTitle)
        return false;
    // Se pinta activa; si la ventana nueva resulta ser de otro programa, syncTitleBarActivation la
    // vuelve a pintar inactiva.
    *result = DefWindowProcW(msg->hwnd, WM_NCACTIVATE, TRUE, msg->lParam);
    return true;
#else
    Q_UNUSED(window);
    Q_UNUSED(type);
    Q_UNUSED(message);
    Q_UNUSED(result);
    return false;
#endif
}

void syncTitleBarActivation(QWidget* window)
{
#ifdef Q_OS_WIN
    const auto own = reinterpret_cast<HWND>(window->winId());
    const HWND active = GetForegroundWindow();
    DWORD pid = 0;
    if (active)
        GetWindowThreadProcessId(active, &pid);
    if (active && pid == GetCurrentProcessId()) {
        if (active != own)
            SendMessageW(own, WM_NCACTIVATE, TRUE, 0);
        return;
    }
    g_forceInactiveTitle = true;
    SendMessageW(own, WM_NCACTIVATE, FALSE, 0);
    g_forceInactiveTitle = false;
#else
    Q_UNUSED(window);
#endif
}

bool isDark()
{
    const QPalette p = QApplication::palette();
    return p.color(QPalette::Window).lightness() < p.color(QPalette::WindowText).lightness();
}

bool systemPrefersDark()
{
    if (g_systemDark < 0)
        g_systemDark = readSystemScheme() == 1 ? 1 : 0;
    return g_systemDark == 1;
}

void Notifier::systemSettingChanged()
{
    const int before = g_systemDark;
    g_systemDark = readSystemScheme() == 1 ? 1 : 0;
    // Claro, oscuro y sistema llevan el color de énfasis de las barras de título (Windows).
    const bool accented = g_current == Scheme::System || g_current == Scheme::Light || g_current == Scheme::Dark
                       || g_current == Scheme::Blue || g_current == Scheme::Windows7 || g_current == Scheme::Windows7Dark;
    if ((before != g_systemDark && g_current == Scheme::System) || (accented && computeTitleBarColor() != g_titleBar))
        apply(g_current);
}

Notifier* notifier()
{
    static Notifier* instance = [] {
        auto* n = new Notifier(QCoreApplication::instance());
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        // Al cambiar el modo oscuro del sistema (en Android, desde los ajustes rápidos), al momento.
        if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
            QObject::connect(app->styleHints(), &QStyleHints::colorSchemeChanged, n, &Notifier::systemSettingChanged);
#endif
        return n;
    }();
    return instance;
}

// ---------------------------------------------------------------------------
// Fondo del área de trabajo

QColor glassColor(bool translucent, bool focused)
{
    // Desde el cristal de siempre (el de 7.css, claro u oscuro), cada variante con su diferencia:
    // con el color de siempre salen exactamente los de antes, y uno propio los mueve a todos igual.
    const Spec s = active();
    const QColor fallback = s.dark ? rgb(0x3a4452) : rgb(0x7ea7d6);
    const QColor glass = s.glass.isValid() ? s.glass : fallback;
    struct Offset {
        int r, g, b, alpha;
    };
    Offset o{0, 0, 0, 255};
    if (s.dark)
        o = translucent ? (focused ? Offset{-28, -30, -32, 185} : Offset{-18, -24, -32, 150})
                        : (focused ? Offset{0, 0, 0, 255} : Offset{10, 4, -4, 255});
    else
        o = translucent ? (focused ? Offset{-57, -39, -18, 158} : Offset{24, 8, -9, 120})
                        : (focused ? Offset{0, 0, 0, 255} : Offset{54, 33, 10, 255});
    QColor color(std::clamp(fallback.red() + o.r, 0, 255), std::clamp(fallback.green() + o.g, 0, 255),
                 std::clamp(fallback.blue() + o.b, 0, 255));
    // Con un color propio, la variante toma su tono (aclarada u oscurecida como la de siempre).
    if (glass != fallback)
        color = followGlass(color, fallback, glass);
    // Vista: más cristal (deja ver más de lo de detrás).
    if (s.vista && translucent)
        o.alpha = o.alpha * (s.dark ? 64 : 54) / 100;
    color.setAlpha(o.alpha);
    return color;
}

QColor workspaceColor()
{
    return active().workspace;
}

void paintWorkspace(QPainter& p, const QRect& area, const QRect& clip, const QColor& color)
{
    p.fillRect(clip, color.isValid() ? color : workspaceColor());
    if (g_current != Scheme::Kde)
        paintBackgroundImage(p, area, clip, g_active);
}

namespace {

// Fondos animados: GIF, WebP o PNG animados (QMovie) y vídeos (VideoFrames). Se piden al dibujar:
// el primer fotograma arranca la animación, cada fotograma nuevo avisa (Notifier::backgroundFrame)
// y, si pasa un momento sin que nadie lo dibuje (la ventana minimizada, otro fondo), se pausa.
struct Animation {
    QString path;
    QMovie* movie = nullptr;
    VideoFrames* video = nullptr;
    QImage frame;
    qint64 serial = 0;
    QElapsedTimer lastUse;
    bool paused = false;
};

std::vector<std::unique_ptr<Animation>>& animations()
{
    static std::vector<std::unique_ptr<Animation>> list;
    return list;
}

void destroyAnimation(Animation& a)
{
    delete a.movie;
    delete a.video;
    a.movie = nullptr;
    a.video = nullptr;
}

void setAnimationPaused(Animation& a, bool paused)
{
    if (a.paused == paused)
        return;
    a.paused = paused;
    if (a.movie)
        a.movie->setPaused(paused);
    if (a.video)
        a.video->setPaused(paused);
}

// Revisa cada segundo las animaciones: pausa las que no se dibujan y borra las olvidadas.
void watchAnimations()
{
    static QTimer* timer = nullptr;
    if (timer) {
        if (!timer->isActive())
            timer->start();
        return;
    }
    timer = new QTimer(QCoreApplication::instance());
    timer->setInterval(1000);
    // Al cerrar Kaint, los vídeos paran su hilo antes de que se vaya la aplicación.
    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, timer, [] {
        for (auto& a : animations())
            destroyAnimation(*a);
        animations().clear();
    });
    QObject::connect(timer, &QTimer::timeout, [] {
        auto& list = animations();
        for (auto it = list.begin(); it != list.end();) {
            Animation& a = **it;
            if (a.lastUse.elapsed() > 60000) {
                destroyAnimation(a);
                it = list.erase(it);
                continue;
            }
            if (a.lastUse.elapsed() > 1500)
                setAnimationPaused(a, true);
            ++it;
        }
        if (list.empty())
            timer->stop();
    });
    timer->start();
}

// El fotograma actual del fondo animado 'path' (nulo si aún no hay ninguno) y su número.
QImage animationFrame(const QString& path, qint64* serial)
{
    auto& list = animations();
    auto it = std::find_if(list.begin(), list.end(), [&](const auto& a) { return a->path == path; });
    if (it == list.end()) {
        auto a = std::make_unique<Animation>();
        a->path = path;
        Animation* raw = a.get();
        auto deliver = [raw](const QImage& image) {
            raw->frame = image;
            ++raw->serial;
            emit notifier()->backgroundFrame();
        };
        if (VideoFrames::isVideo(path)) {
            // Los fotogramas, como mucho del tamaño de una pantalla grande.
            raw->video = new VideoFrames(path, 2560);
            QObject::connect(raw->video, &VideoFrames::frame, raw->video, deliver);
        } else {
            raw->movie = new QMovie(path);
            raw->movie->setCacheMode(QMovie::CacheNone);
            QObject::connect(raw->movie, &QMovie::frameChanged, raw->movie, [raw, deliver] { deliver(raw->movie->currentImage()); });
            raw->movie->start();
        }
        it = list.insert(list.end(), std::move(a));
        watchAnimations();
    }
    Animation& a = **it;
    a.lastUse.start();
    setAnimationPaused(a, false);
    if (serial)
        *serial = a.serial;
    return a.frame;
}

// Una pasada de desenfoque de caja de 'r' píxeles a cada lado sobre una fila o una columna de 'n'
// píxeles premultiplicados (de 'src' a 'dst', cada uno con su paso). 'wrap': los bordes dan la
// vuelta (el mosaico sigue casando); si no, repiten el píxel del borde.
void boxBlurLine(const QRgb* src, qsizetype sstep, QRgb* dst, qsizetype dstep, int n, int r, bool wrap)
{
    if (r <= 0) {
        for (int i = 0; i < n; ++i)
            dst[i * dstep] = src[i * sstep];
        return;
    }
    auto at = [&](int i) {
        if (wrap) {
            i %= n;
            if (i < 0)
                i += n;
        } else {
            i = std::clamp(i, 0, n - 1);
        }
        return src[i * sstep];
    };
    const quint32 width = quint32(2 * r + 1);
    // (suma * inv + medio) >> 24: la media redondeada, sin dividir en cada píxel.
    const quint32 inv = (1u << 24) / width;
    quint32 a = 0, red = 0, green = 0, blue = 0;
    for (int i = -r; i <= r; ++i) {
        const QRgb c = at(i);
        a += quint32(qAlpha(c));
        red += quint32(qRed(c));
        green += quint32(qGreen(c));
        blue += quint32(qBlue(c));
    }
    for (int i = 0; i < n; ++i) {
        const quint32 alpha = (a * inv + (1u << 23)) >> 24;
        auto channel = [&](quint32 sum) { return int(std::min(alpha, (sum * inv + (1u << 23)) >> 24)); };
        dst[i * dstep] = qRgba(channel(red), channel(green), channel(blue), int(alpha));
        const QRgb out = at(i - r), in = at(i + r + 1);
        a += quint32(qAlpha(in)) - quint32(qAlpha(out));
        red += quint32(qRed(in)) - quint32(qRed(out));
        green += quint32(qGreen(in)) - quint32(qGreen(out));
        blue += quint32(qBlue(in)) - quint32(qBlue(out));
    }
}

// Desenfoque gaussiano de desviación 'sigma' (en píxeles de 'image'): tres pasadas de caja, que se
// le parecen muchísimo y no dependen del radio.
void gaussianBlur(QImage& image, double sigma, bool wrap)
{
    if (sigma <= 0.05 || image.isNull())
        return;
    // Los anchos de las tres cajas cuya suma de varianzas es la de la gaussiana.
    constexpr int passes = 3;
    const double ideal = std::sqrt(12.0 * sigma * sigma / passes + 1.0);
    int lower = int(std::floor(ideal));
    if (lower % 2 == 0)
        --lower;
    lower = std::max(1, lower);
    const int upper = lower + 2;
    const int withLower = int(std::round((12.0 * sigma * sigma - passes * lower * lower - 4.0 * passes * lower - 3.0 * passes)
                                         / (-4.0 * lower - 4.0)));
    const int w = image.width(), h = image.height();
    QImage other(image.size(), image.format());
    const qsizetype stride = image.bytesPerLine() / qsizetype(sizeof(QRgb));
    for (int pass = 0; pass < passes; ++pass) {
        const int r = ((pass < withLower ? lower : upper) - 1) / 2;
        if (r <= 0)
            continue;
        for (int y = 0; y < h; ++y)
            boxBlurLine(reinterpret_cast<const QRgb*>(image.constScanLine(y)), 1, reinterpret_cast<QRgb*>(other.scanLine(y)), 1, w, r,
                        wrap);
        const QRgb* from = reinterpret_cast<const QRgb*>(other.constBits());
        QRgb* to = reinterpret_cast<QRgb*>(image.bits());
        for (int x = 0; x < w; ++x)
            boxBlurLine(from + x, stride, to + x, stride, h, r, wrap);
    }
}

// La imagen 'source' al tamaño 'target' (en píxeles del dispositivo) con un desenfoque gaussiano
// de 'sigma' píxeles del dispositivo. Se desenfoca en pequeño (la mitad de la desviación: rápido
// también con un vídeo de fondo) y se amplía con suavizado, sin los cuadros que dejaba reducir y
// ampliar sin más. 'wrap': mosaico (los bordes dan la vuelta). 'soft': la imagen no llena el área
// (tamaño original, ajustada), así que sus bordes se difuminan hacia fuera, como en la versión
// web; el resultado lleva entonces 'margin' píxeles de más por cada lado.
QImage blurredToSize(const QImage& source, QSize target, double sigma, bool wrap, bool soft, bool animated, QSize* margin)
{
    *margin = QSize(0, 0);
    const double shrink = std::max(animated ? 1.5 : 1.0, sigma / 2.0);
    const QSize smallSize(std::max(1, int(std::ceil(target.width() / shrink))), std::max(1, int(std::ceil(target.height() / shrink))));
    QImage reduced = source.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                       .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const double fx = double(target.width()) / reduced.width(), fy = double(target.height()) / reduced.height();
    // Reducir (media de cada bloque) y ampliar (interpolación lineal) ya desenfocan un poco: la
    // gaussiana pone el resto.
    const double f = std::sqrt(fx * fy);
    const double smallSigma = std::sqrt(std::max(0.0, (sigma / f) * (sigma / f) - (f > 1.01 ? 0.25 : 0.0)));
    QSize pad(0, 0);
    if (soft) {
        const int px = int(std::ceil(3.0 * smallSigma)) + 1;
        pad = QSize(px, px);
        QImage padded(reduced.size() + 2 * pad, QImage::Format_ARGB32_Premultiplied);
        padded.fill(Qt::transparent);
        QPainter pp(&padded);
        pp.setCompositionMode(QPainter::CompositionMode_Source);
        pp.drawImage(pad.width(), pad.height(), reduced);
        pp.end();
        reduced = padded;
    }
    gaussianBlur(reduced, smallSigma, wrap);
    *margin = QSize(int(std::round(pad.width() * fx)), int(std::round(pad.height() * fy)));
    const QSize full = target + 2 * *margin;
    return reduced.size() == full ? reduced : reduced.scaled(full, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// La imagen de fondo con sus retoques (escala de grises y tinte; el desenfoque se hace al tamaño
// de la pantalla, en paintBackgroundImage), en caché. Con los fondos animados, la del fotograma
// actual.
const QPixmap& processedBackground(const Spec& spec, ImageCache& cache)
{
    const bool animated = isAnimatedBackground(spec.workspaceImage);
    qint64 serial = 0;
    QImage frame = animated ? animationFrame(spec.workspaceImage, &serial) : QImage();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                            .arg(spec.workspaceImage)
                            .arg(spec.imageGrayscale)
                            .arg(spec.imageTint.isValid() ? spec.imageTint.name() : QString())
                            .arg(spec.imageTintStrength)
                            .arg(serial);
    if (cache.key == key)
        return cache.image;
    cache = ImageCache();
    cache.key = key;
    QImage image = animated ? frame : QImage(spec.workspaceImage);
    if (image.isNull())
        return cache.image;
    image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (spec.imageGrayscale) {
        for (int y = 0; y < image.height(); ++y) {
            QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const int g = qGray(line[x]);
                line[x] = qRgba(g, g, g, qAlpha(line[x]));
            }
        }
    }
    if (spec.imageTint.isValid() && spec.imageTintStrength > 0) {
        QPainter tp(&image);
        tp.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        tp.setOpacity(spec.imageTintStrength / 100.0);
        tp.fillRect(image.rect(), spec.imageTint);
    }
    cache.image = QPixmap::fromImage(image);
    cache.source = image;
    return cache.image;
}

// Posición de un rectángulo 'size' en 'area' según su alineación en cada eje, en % (0: pegado a
// la izquierda o arriba; 100: a la derecha o abajo), como background-position de CSS.
QPoint aligned(const QRect& area, QSize size, QPoint percent)
{
    return QPoint(area.left() + int(std::lround((area.width() - size.width()) * percent.x() / 100.0)),
                  area.top() + int(std::lround((area.height() - size.height()) * percent.y() / 100.0)));
}

} // namespace

QPoint imageAlignment(const Spec& spec)
{
    // La propia o, sin ella, la de su posición de las nueve (0..8: de arriba a la izquierda a abajo
    // a la derecha, 4 es el centro).
    const int anchor = std::clamp(spec.imageAnchor, 0, 8);
    return QPoint(spec.imageX >= 0 ? std::min(spec.imageX, 100) : (anchor % 3) * 50,
                  spec.imageY >= 0 ? std::min(spec.imageY, 100) : (anchor / 3) * 50);
}

void paintBackgroundImage(QPainter& p, const QRect& area, const QRect& clip, const Spec& spec)
{
    if (spec.workspaceImage.isEmpty() || area.isEmpty())
        return;
    // Una caché para el lienzo y otra para las vistas previas (otro tamaño u otros retoques).
    static ImageCache main, preview;
    ImageCache& cache = &spec == &g_active ? main : preview;
    const QPixmap& image = processedBackground(spec, cache);
    if (image.isNull())
        return;

    p.save();
    p.setClipRect(clip);
    p.setOpacity(std::clamp(spec.imageOpacity, 0, 100) / 100.0);
    const double scale = std::clamp(spec.imageScale, 10, 400) / 100.0;
    const qreal dpr = p.device() ? p.device()->devicePixelRatioF() : 1.0;
    QSize target;
    switch (spec.imageMode) {
    case ImageMode::Tile:
    case ImageMode::Center: target = (QSizeF(image.size()) * scale).toSize().expandedTo(QSize(1, 1)); break;
    case ImageMode::Stretch: target = area.size(); break;
    case ImageMode::Fit: target = image.size().scaled(area.size(), Qt::KeepAspectRatio); break;
    case ImageMode::Fill: target = image.size().scaled(area.size(), Qt::KeepAspectRatioByExpanding); break;
    }
    const bool tile = spec.imageMode == ImageMode::Tile;
    const int blur = std::clamp(spec.imageBlur, 0, 40);
    // El desenfoque va con el tamaño con el que se ve (en píxeles de la pantalla): la misma
    // intensidad con una imagen pequeña que con una enorme reducida.
    const QString scaledKey = QStringLiteral("%1x%2|%3|%4").arg(target.width() * dpr).arg(target.height() * dpr).arg(blur).arg(
        int(spec.imageMode));
    if (cache.scaledKey != scaledKey) {
        cache.scaledKey = scaledKey;
        cache.scaledSize = target * dpr;
        cache.scaledMargin = QPoint(0, 0);
        if (blur > 0) {
            const bool soft = spec.imageMode == ImageMode::Center || spec.imageMode == ImageMode::Fit;
            QSize margin;
            const QImage blurred = blurredToSize(cache.source, cache.scaledSize, blur * dpr, tile, soft,
                                                 isAnimatedBackground(spec.workspaceImage), &margin);
            cache.scaled = QPixmap::fromImage(blurred);
            cache.scaledMargin = QPoint(int(std::lround(margin.width() / dpr)), int(std::lround(margin.height() / dpr)));
        } else {
            cache.scaled = target == image.size() ? image
                                                  : image.scaled(cache.scaledSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        cache.scaled.setDevicePixelRatio(dpr);
    }
    const QPoint origin = aligned(area, target, imageAlignment(spec));
    if (tile) {
        auto wrap = [](int v, int m) { return ((v % m) + m) % m; };
        const QPoint offset(wrap(clip.left() - origin.x(), target.width()), wrap(clip.top() - origin.y(), target.height()));
        p.drawTiledPixmap(clip, cache.scaled, offset);
    } else {
        p.drawPixmap(origin - cache.scaledMargin, cache.scaled);
    }
    p.restore();
}

} // namespace Theme

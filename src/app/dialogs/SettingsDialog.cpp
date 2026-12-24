#include "app/dialogs/SettingsDialog.h"
#include "app/GraphicsInfo.h"
#include "app/SmallScreen.h"

#include "app/AppState.h"
#include "app/Customization.h"
#include "app/DiscordPresence.h"
#include "app/IconPacks.h"
#include "app/dialogs/IconPackEditor.h"
#include "app/Icons.h"
#include "app/Ruler.h"
#include "app/Shortcuts.h"
#include "app/Theme.h"
#include "app/ToolOptionsBar.h"
#include "app/UserFonts.h"
#include "app/WindowFrame.h"
#include "app/collab/CollabController.h"
#include "app/collab/CollabDialogs.h"
#include "app/collab/CollabSession.h"
#include "app/dialogs/DialogExec.h"
#include "app/dialogs/ContrastEditor.h"
#include "app/dialogs/TaskDialog.h"
#include "app/dialogs/ThemeDialog.h"
#include "app/dialogs/ThemeGalleryDialog.h"
#include "app/tools/ToolManager.h"
#include "core/effects/Effect.h"
#include "app/widgets/ColorWidgets.h"
#include "app/widgets/EffectControls.h"
#include "app/widgets/FlowLayout.h"
#include "app/widgets/UnitField.h"
#include "core/CustomShapes.h"
#include "app/dialogs/PluginCatalogDialog.h"
#include "app/dialogs/FeatureSettingsDialog.h"
#include "app/Updater.h"
#include "app/widgets/QuickSearch.h"
#include "app/CustomLanguages.h"
#include "app/dialogs/LanguageEditorDialog.h"
#include "core/plugins/PdnBridge.h"
#include "core/plugins/PluginManager.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QMetaObject>
#include <QJsonObject>
#include <QPointer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QImageReader>
#include <QImageWriter>
#include <QInputDevice>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QAbstractButton>
#include <QTextDocumentFragment>
#include <QMap>
#include <QLocale>
#include <QMessageBox>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QGuiApplication>
#include <QDropEvent>
#include <QMimeData>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QSysInfo>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <thread>

namespace {

// La barra de título de Kaint (y, en Linux, las esquinas redondeadas de Windows 11, que necesitan
// las ventanas translúcidas desde que se crean) se pone o se quita al abrir Kaint: true si lo
// elegido no es lo que hay ahora. Con el tema KDE, siempre la del escritorio. En Windows las
// esquinas las pone el propio Windows 11 al momento.
bool frameNeedsRestart(const AppSettings& s);

} // namespace

bool AppSettings::roundedWindows() const
{
    return windowsVersion == 11;
}

namespace {

bool usesAeroLite(const AppSettings& s)
{
    return s.win8AeroLite && (s.colorScheme == int(Theme::Scheme::Windows8) || s.colorScheme == int(Theme::Scheme::Windows8Dark));
}

// El tema, para lo que se guarda por tema: su número, y Aero Lite y «Old» de macOS aparte (cambian la
// barra de título entera).
QString titleThemeKey(const AppSettings& s)
{
    QString key = QString::number(s.colorScheme);
    if (usesAeroLite(s))
        key += QStringLiteral("-aerolite");
    else if (s.macOld && (s.colorScheme == int(Theme::Scheme::MacSierra) || s.colorScheme == int(Theme::Scheme::MacSierraDark)))
        key += QStringLiteral("-old");
    return key;
}

} // namespace

int AppSettings::titlePosition() const
{
    const QVariant own = titlePositions.value(titleThemeKey(*this));
    if (own.isValid())
        return std::clamp(own.toInt(), 0, 2);
    if (titleAlignment != 0)
        return std::clamp(titleAlignment, 0, 2);
    return usesAeroLite(*this) ? 1 : 0;
}

void AppSettings::setTitlePosition(int position)
{
    titlePositions.insert(titleThemeKey(*this), std::clamp(position, 0, 2));
}

namespace {

bool frameNeedsRestart(const AppSettings& s)
{
    // (Los bordes rectos o redondeados cambian al momento.)
    const bool frame = s.customFrame && s.colorScheme != int(Theme::Scheme::Kde);
    return frame != WindowFrame::enabled();
}

} // namespace

AppSettings AppSettings::load()
{
    QSettings s;
    s.beginGroup(QStringLiteral("settings"));
    AppSettings a;
    auto get = [&](const char* key, auto def) { return s.value(QLatin1String(key), def).template value<decltype(def)>(); };
    a.animations = get("animations", a.animations);
    a.windowAnimation = get("windowAnimation", a.windowAnimation);
    a.windowAnimationMs = std::clamp(get("windowAnimationMs", a.windowAnimationMs), 50, 2000);
    // Los 300 ms de antes eran la duración de fábrica, no una elegida: pasan a la nueva (una sola vez).
    if (a.windowAnimationMs == 300 && !s.contains(QStringLiteral("windowAnimationMs2")))
        a.windowAnimationMs = AppSettings().windowAnimationMs;
    a.aeroTransparency = get("aeroTransparency", a.aeroTransparency);
    a.win7Glass = s.value(QStringLiteral("win7Glass"), QColor()).value<QColor>();
    a.win8Color = s.value(QStringLiteral("win8Color"), QColor()).value<QColor>();
    a.win8AeroLite = s.value(QStringLiteral("win8AeroLite"), false).toBool();
    a.macOld = s.value(QStringLiteral("macOld"), false).toBool();
    a.highContrast = std::clamp(s.value(QStringLiteral("highContrast"), 0).toInt(), 0, Theme::kContrastCustom);
    a.highContrastColors.clear();
    for (const QString& name : s.value(QStringLiteral("highContrastColors")).toStringList())
        a.highContrastColors.append(QColor::fromString(name));
    a.translucentPanels = get("translucentPanels", a.translucentPanels);
    a.translucentOverImage = get("translucentOverImage", a.translucentOverImage);
    a.overscroll = get("overscroll", a.overscroll);
    a.smoothNavigation = get("smoothNavigation", a.smoothNavigation);
    a.smoothDrag = get("smoothDrag", a.smoothDrag);
    a.autoScroll = get("autoScroll", a.autoScroll);
    a.autoSelectVisibleLayer = get("autoSelectVisibleLayer", a.autoSelectVisibleLayer);
    a.coloredToolIcons = get("coloredToolIcons", a.coloredToolIcons);
#ifdef KAINT_ANDROID
    // (Otra clave: antes se guardaba «false» sin usarse, porque en Android siempre era el del sistema.)
    a.systemFileDialogs = get("androidFileDialogs", a.systemFileDialogs);
#else
    a.systemFileDialogs = get("systemFileDialogs", a.systemFileDialogs);
#endif
    a.ownSaveDialog = get("ownSaveDialog", a.ownSaveDialog);
    // 1.3.2: de fábrica, la ventana de guardar del sistema (en kaint.app, la de Kaint). Quien tenía
    // guardado lo de antes sin haberlo elegido (era lo de fábrica) pasa a lo de ahora una vez.
    if (!s.value(QStringLiteral("saveDialog132")).toBool()) {
        const AppSettings factory;
        a.systemFileDialogs = factory.systemFileDialogs;
        a.ownSaveDialog = a.ownSaveDialog || factory.ownSaveDialog;
    }
    a.hardwareAcceleration = get("hardwareAcceleration", a.hardwareAcceleration);
    a.renderDevice = std::clamp(get("renderDevice", a.renderDevice), 0, 3);
    a.advancedColor = get("advancedColor", a.advancedColor);
    a.systemPointer = get("systemPointer", a.systemPointer);
    a.layerDropLine = get("layerDropLine", a.layerDropLine);
    a.layerLockButton = get("layerLockButton", a.layerLockButton);
    a.mobileMode = std::clamp(get("mobileMode", a.mobileMode), 0, 2);
    a.mobilePanels = std::clamp(get("mobilePanels", a.mobilePanels), 0, 1);
    a.mobileHideCovered = get("mobileHideCovered", a.mobileHideCovered);
    a.introAlways = get("introAlways", a.introAlways);
    a.introPath = s.value(QStringLiteral("introPath")).toString();
    a.historyJumpButtons = get("historyJumpButtons", a.historyJumpButtons);
    a.pluginMenuIcons = get("pluginMenuIcons", a.pluginMenuIcons);
    a.browsePlugins = get("browsePlugins", a.browsePlugins);
    a.photocraftExtras = get("photocraftExtras", a.photocraftExtras);
    // De fábrica, .NET si está (Kaint compilado con él y el runtime instalado); si no, Wine si está
    // instalado, y si no, OpenD2D (que solo necesita mono). "pluginSystem" sustituye a
    // "pluginRuntime" (de antes de .NET): quien tenía guardado OpenD2D o Wine pasa a .NET.
    const int factoryRuntime = PdnBridge::availableFor(PdnBridge::Runtime::DotNet) ? int(PdnBridge::Runtime::DotNet)
                               : PdnBridge::winePath().isEmpty()                    ? int(PdnBridge::Runtime::OpenD2D)
                                                                                    : int(PdnBridge::Runtime::Wine);
    a.pluginRuntime = std::clamp(get("pluginSystem", factoryRuntime), 0, 2);
    a.pluginWineFallback = get("pluginWineFallback", a.pluginWineFallback);
    // 1.2.1: lo de fábrica que antes era otra cosa y quedaba guardado sin haberlo elegido (usar Wine
    // con lo que no funciona con los otros, mover las capas en la lista al arrastrarlas y las reglas
    // de Paint.NET) pasa a lo de ahora una sola vez.
    if (!s.contains(QStringLiteral("defaults121"))) {
        a.pluginWineFallback = AppSettings().pluginWineFallback;
        a.layerDropLine = AppSettings().layerDropLine;
    }
    a.wheelChangesValues = get("wheelChangesValues", a.wheelChangesValues);
    a.wheelStep = std::clamp(get("wheelStep", a.wheelStep), 0, 3);
    a.stripFullHeight = get("stripFullHeight", a.stripFullHeight);
    a.boltBaitEffects = s.value(QStringLiteral("boltBaitEffects")).toStringList();
    a.kaintFeatures = s.value(QStringLiteral("kaintFeatures")).toStringList();
    a.spotifyArt = s.value(QStringLiteral("spotifyArt"), true).toBool();
    a.spotifyArtist = s.value(QStringLiteral("spotifyArtist"), true).toBool();
    a.spotifyButtons = s.value(QStringLiteral("spotifyButtons"), true).toBool();
    a.spotifyTextWidth = std::clamp(s.value(QStringLiteral("spotifyTextWidth"), 220).toInt(), 60, 600);
    a.spotifyArtistBelow = s.value(QStringLiteral("spotifyArtistBelow"), true).toBool();
    a.searchMenuBar = s.value(QStringLiteral("searchMenuBar"), true).toBool();
    a.searchEffects = s.value(QStringLiteral("searchEffects"), true).toBool();
    a.searchSettings = s.value(QStringLiteral("searchSettings"), true).toBool();
    a.searchMenus = s.value(QStringLiteral("searchMenus"), false).toBool();
    a.paletteTranslucent = get("paletteTranslucent", a.paletteTranslucent);
    a.panelStyle = std::clamp(get("panelStyle", a.panelStyle), 0, 1);
    a.panelBorder = std::clamp(get("panelBorder", a.panelBorder), 1, 12);
    a.snapPanels = get("snapPanels", a.snapPanels);
    a.uiFontFamily = get("uiFontFamily", a.uiFontFamily);
    // (Menos de 6 puntos no se lee: es «Automático». Antes, un clic en la flecha desde «Automático»
    // dejaba 1 punto y la ventana quedaba ilegible.)
    a.uiFontSize = std::clamp(get("uiFontSize", a.uiFontSize), 0, 24);
    if (a.uiFontSize < 6)
        a.uiFontSize = 0;
    a.titleBarColor = s.value(QStringLiteral("titleBarColor"), QColor()).value<QColor>();
    // 1.2.1: el modo (antes solo había color propio o el del tema). Quien tenía un color propio
    // elegido lo conserva; los demás pasan al automático, el de fábrica.
    if (s.contains(QStringLiteral("titleBarMode"))) {
        const int mode = get("titleBarMode", a.titleBarMode);
        a.titleBarMode = mode == 2 || mode == 3 ? mode : 0;
    } else {
        const bool devBlack = s.contains(QStringLiteral("titleBlack121")) && a.titleBarColor == QColor(0, 0, 0);
        a.titleBarMode = a.titleBarColor.isValid() && !devBlack ? 2 : 0;
    }
#ifndef Q_OS_WIN
    if (a.titleBarMode == 3)
        a.titleBarMode = 0;
#endif
    if (!a.titleBarColor.isValid())
        a.titleBarColor = QColor(0, 0, 0);
    a.programTitle = s.value(QStringLiteral("programTitle")).toString().left(60);
    a.programIcon = s.value(QStringLiteral("programIcon")).toString();
    a.titleVersion = get("titleVersion", a.titleVersion);
    a.selectionColorLight = s.value(QStringLiteral("selectionColorLight"), QColor()).value<QColor>();
    a.selectionColorDark = s.value(QStringLiteral("selectionColorDark"), QColor()).value<QColor>();
    a.uiStyle = std::clamp(get("uiStyle", a.uiStyle), 0, 1);
    a.windowsVersion = get("windowsVersion", a.windowsVersion) == 11 ? 11 : 10;
    // La barra de título de Kaint o la del sistema. Antes no había casilla: los botones -1 («Los del
    // escritorio») eran la del sistema; sin nada elegido, lo de cada sistema.
    // Los automáticos (6) son los de siempre; antes los hacían los de Windows 10 (0): esos pasan a
    // automáticos una vez (titleButtonsAuto), para que con Windows 7 o XP sigan siendo los del tema.
    const int defaultButtons = 6;
    int buttons = s.contains(QStringLiteral("titleButtons")) ? std::clamp(get("titleButtons", defaultButtons), -1, 9)
                                                             : defaultButtons;
    if (buttons == 0 && !s.contains(QStringLiteral("titleButtonsAuto")))
        buttons = 6;
    if (s.contains(QStringLiteral("customWindowFrame")))
        a.customFrame = get("customWindowFrame", a.customFrame);
    else if (buttons < 0)
        a.customFrame = false;
    a.titleButtons = buttons < 0 ? defaultButtons : buttons;
    a.titleButtonsLeft = get("titleButtonsLeft", a.titleButtonsLeft);
    a.titleAlignment = std::clamp(get("titleAlignment", a.titleAlignment), 0, 2);
    a.titlePositions = s.value(QStringLiteral("titlePositions")).toMap();
    a.titleOverlap = std::clamp(get("titleOverlap", a.titleOverlap), 0, 2);
    a.win7PanelClose = std::clamp(get("win7PanelClose", a.win7PanelClose), 0, 2);
    a.win7ExtendedGlass = get("win7ExtendedGlass", a.win7ExtendedGlass);
    a.uiScale = std::clamp(get("uiScale", a.uiScale), 50, 300);
    a.uiStyle = std::clamp(get("uiStyle", a.uiStyle), 0, 1);
    a.cursorStyle = std::clamp(get("cursorStyle", a.cursorStyle), 0, 1);
    a.welcomed = get("welcomed", a.welcomed);
    a.menuMnemonics = get("menuMnemonics", a.menuMnemonics);
    a.colorScheme = std::clamp(get("colorScheme", a.colorScheme), 0, Theme::kLastScheme);
#ifdef Q_OS_WIN
    if (a.colorScheme == int(Theme::Scheme::Kde))
        a.colorScheme = int(Theme::Scheme::System);
#endif
    a.autosaveMinutes = std::clamp(get("autosaveMinutes", a.autosaveMinutes), 0, 120);
    {
        // Inglés, español, portugués de Brasil, italiano, ruso o un idioma personalizado que siga instalado. Sin
        // elegir (el primer inicio: la intro y la bienvenida), el del sistema; si no es ninguno de
        // ellos, inglés.
        const QString system = QLocale::system().name();
        const QString fallback = system.startsWith(QLatin1String("es"))   ? QStringLiteral("es")
                                 : system.startsWith(QLatin1String("pt")) ? QStringLiteral("pt_BR")
                                 : system.startsWith(QLatin1String("it")) ? QStringLiteral("it")
                                 : system.startsWith(QLatin1String("ru")) ? QStringLiteral("ru")
                                                                          : a.language;
        const QString lang = get("language", fallback);
        if (lang.startsWith(QLatin1String("custom:")) && CustomLanguages::find(lang.mid(7)))
            a.language = lang;
        else if (lang == QLatin1String("es") || lang == QLatin1String("pt_BR") || lang == QLatin1String("it")
                 || lang == QLatin1String("ru"))
            a.language = lang;
        else
            a.language = QStringLiteral("en");
    }
    a.reopenLast = get("reopenLast", a.reopenLast);
    a.unit = get("unit", a.unit);
    a.rulers = get("rulers", a.rulers);
    a.rulerStyle = std::clamp(get("rulerStyle", a.rulerStyle), 0, 3);
    if (!s.contains(QStringLiteral("defaults121")))
        a.rulerStyle = AppSettings().rulerStyle;
    a.dropShadow = get("dropShadow", a.dropShadow);
    a.canvasBorderLight = s.value(QStringLiteral("canvasBorderLight"), QColor()).value<QColor>();
    a.canvasBorderDark = s.value(QStringLiteral("canvasBorderDark"), QColor()).value<QColor>();
    // Antes había un solo color para todos los temas: pasa al tema que le corresponde por su
    // brillo (así un fondo oscuro ya no se queda en el tema claro).
    const QColor old = s.value(QStringLiteral("canvasBorder"), QColor()).value<QColor>();
    if (old.isValid() && !s.contains(QStringLiteral("canvasBorderLight")) && !s.contains(QStringLiteral("canvasBorderDark")))
        (old.lightness() < 128 ? a.canvasBorderDark : a.canvasBorderLight) = old;
    a.checkerBrightness = std::clamp(get("checkerboardBrightness", a.checkerBrightness), 0, 255);
    // Se guarda con otro nombre desde la 1.1.7: antes la predeterminada era la última usada y ahora
    // es el pincel (también para quien ya tenía guardada la de antes).
    static_assert(int(ToolId::Paintbrush) == 10, "AppSettings::startTool: el pincel");
    a.startTool = get("startupTool", a.startTool);
    a.hideMoveBox = get("hideMoveBox", a.hideMoveBox);
    a.replacePixels = get("replacePixels", a.replacePixels);
    a.moveContentOnly = get("moveContentOnly", a.moveContentOnly);
    // 1.3.0: el texto editable pasa a venir activado; quien lo tenía guardado desactivado sin haberlo
    // elegido (era lo de fábrica) lo recibe activado una vez.
    a.editableText = s.value(QStringLiteral("defaults130")).toBool() ? get("editableText", a.editableText) : true;
    a.antialiasPopup = std::clamp(get("antialiasPopup", a.antialiasPopup), 0, 2);
    a.askOnceOnClose = get("askOnceOnClose", a.askOnceOnClose);
    a.gifOpenMode = std::clamp(get("gifOpenMode", a.gifOpenMode), 0, 4);
    a.tabletEraser = get("tabletEraser", a.tabletEraser);
    a.touchRotate = get("touchRotate", a.touchRotate);
    a.historyLimitMB = std::max(0, get("historyLimitMB", a.historyLimitMB));
    a.checkUpdates = get("checkUpdates", a.checkUpdates);
    a.updatesBeta = get("updatesBeta", a.updatesBeta);
    a.updateReminder = get("updateReminder", a.updateReminder);
    a.lastUpdateCheck = s.value(QStringLiteral("lastUpdateCheck")).toDateTime();
    a.latestVersion = get("latestVersion", a.latestVersion);
    a.discordEnabled = get("discordEnabled", a.discordEnabled);
    a.discordShowFile = get("discordShowFile", a.discordShowFile);
    a.discordShowLayer = get("discordShowLayer", a.discordShowLayer);
    a.discordShowFileInfo = get("discordShowFileInfo", a.discordShowFileInfo);
    a.discordShowTool = get("discordShowTool", a.discordShowTool);
    a.discordShowElapsed = get("discordShowElapsed", a.discordShowElapsed);
    a.discordShowCollab = get("discordShowCollab", a.discordShowCollab);
    a.discordShowCollabName = get("discordShowCollabName", a.discordShowCollabName);
    a.discordInvites = get("discordInvites", a.discordInvites);
    a.discordJoinRequests = std::clamp(get("discordJoinRequests", a.discordJoinRequests), 0, 2);
    a.discordPartySize = std::clamp(get("discordPartySize", a.discordPartySize), 2, 99);
    a.discordRegisterLaunch = get("discordRegisterLaunch", a.discordRegisterLaunch);
    return a;
}

void AppSettings::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("settings"));
    s.setValue(QStringLiteral("animations"), animations);
    s.setValue(QStringLiteral("windowAnimation"), windowAnimation);
    s.setValue(QStringLiteral("windowAnimationMs"), windowAnimationMs);
    s.setValue(QStringLiteral("windowAnimationMs2"), true);
    s.setValue(QStringLiteral("aeroTransparency"), aeroTransparency);
    s.setValue(QStringLiteral("win7Glass"), win7Glass);
    s.setValue(QStringLiteral("win8Color"), win8Color);
    s.setValue(QStringLiteral("win8AeroLite"), win8AeroLite);
    s.setValue(QStringLiteral("macOld"), macOld);
    s.setValue(QStringLiteral("highContrast"), highContrast);
    QStringList contrastNames;
    for (const QColor& color : highContrastColors)
        contrastNames.append(color.name());
    s.setValue(QStringLiteral("highContrastColors"), contrastNames);
    s.setValue(QStringLiteral("translucentPanels"), translucentPanels);
    s.setValue(QStringLiteral("translucentOverImage"), translucentOverImage);
    s.setValue(QStringLiteral("overscroll"), overscroll);
    s.setValue(QStringLiteral("smoothNavigation"), smoothNavigation);
    s.setValue(QStringLiteral("smoothDrag"), smoothDrag);
    s.setValue(QStringLiteral("autoScroll"), autoScroll);
    s.setValue(QStringLiteral("autoSelectVisibleLayer"), autoSelectVisibleLayer);
    s.setValue(QStringLiteral("coloredToolIcons"), coloredToolIcons);
#ifdef KAINT_ANDROID
    s.setValue(QStringLiteral("androidFileDialogs"), systemFileDialogs);
#else
    s.setValue(QStringLiteral("systemFileDialogs"), systemFileDialogs);
#endif
    s.setValue(QStringLiteral("ownSaveDialog"), ownSaveDialog);
    s.setValue(QStringLiteral("saveDialog132"), true);
    s.setValue(QStringLiteral("hardwareAcceleration"), hardwareAcceleration);
    s.setValue(QStringLiteral("renderDevice"), renderDevice);
    s.setValue(QStringLiteral("advancedColor"), advancedColor);
    s.setValue(QStringLiteral("systemPointer"), systemPointer);
    s.setValue(QStringLiteral("layerDropLine"), layerDropLine);
    s.setValue(QStringLiteral("layerLockButton"), layerLockButton);
    s.setValue(QStringLiteral("mobileMode"), mobileMode);
    s.setValue(QStringLiteral("mobilePanels"), mobilePanels);
    s.setValue(QStringLiteral("mobileHideCovered"), mobileHideCovered);
    s.setValue(QStringLiteral("introAlways"), introAlways);
    s.setValue(QStringLiteral("introPath"), introPath);
    s.setValue(QStringLiteral("historyJumpButtons"), historyJumpButtons);
    s.setValue(QStringLiteral("pluginMenuIcons"), pluginMenuIcons);
    s.setValue(QStringLiteral("browsePlugins"), browsePlugins);
    s.setValue(QStringLiteral("photocraftExtras"), photocraftExtras);
    s.setValue(QStringLiteral("pluginSystem"), pluginRuntime);
    s.setValue(QStringLiteral("pluginWineFallback"), pluginWineFallback);
    s.setValue(QStringLiteral("defaults121"), true);
    s.setValue(QStringLiteral("wheelChangesValues"), wheelChangesValues);
    s.setValue(QStringLiteral("wheelStep"), wheelStep);
    s.setValue(QStringLiteral("stripFullHeight"), stripFullHeight);
    s.setValue(QStringLiteral("boltBaitEffects"), boltBaitEffects);
    s.setValue(QStringLiteral("kaintFeatures"), kaintFeatures);
    s.setValue(QStringLiteral("spotifyArt"), spotifyArt);
    s.setValue(QStringLiteral("spotifyArtist"), spotifyArtist);
    s.setValue(QStringLiteral("spotifyButtons"), spotifyButtons);
    s.setValue(QStringLiteral("spotifyTextWidth"), spotifyTextWidth);
    s.setValue(QStringLiteral("spotifyArtistBelow"), spotifyArtistBelow);
    s.setValue(QStringLiteral("searchMenuBar"), searchMenuBar);
    s.setValue(QStringLiteral("searchEffects"), searchEffects);
    s.setValue(QStringLiteral("searchSettings"), searchSettings);
    s.setValue(QStringLiteral("searchMenus"), searchMenus);
    s.setValue(QStringLiteral("paletteTranslucent"), paletteTranslucent);
    s.remove(QStringLiteral("allPaletteColors"));
    s.setValue(QStringLiteral("panelStyle"), panelStyle);
    s.setValue(QStringLiteral("panelBorder"), panelBorder);
    s.setValue(QStringLiteral("snapPanels"), snapPanels);
    s.setValue(QStringLiteral("uiFontFamily"), uiFontFamily);
    s.setValue(QStringLiteral("uiFontSize"), uiFontSize);
    s.setValue(QStringLiteral("titleBarColor"), titleBarColor);
    s.setValue(QStringLiteral("titleBarMode"), titleBarMode);
    s.setValue(QStringLiteral("programTitle"), programTitle);
    s.setValue(QStringLiteral("programIcon"), programIcon);
    s.setValue(QStringLiteral("titleVersion"), titleVersion);
    s.setValue(QStringLiteral("selectionColorLight"), selectionColorLight);
    s.setValue(QStringLiteral("selectionColorDark"), selectionColorDark);
    s.setValue(QStringLiteral("customWindowFrame"), customFrame);
    s.setValue(QStringLiteral("windows10Frame"), customFrame);
    s.setValue(QStringLiteral("titleButtons"), titleButtons);
    s.setValue(QStringLiteral("titleButtonsAuto"), true);
    s.setValue(QStringLiteral("titleButtonsLeft"), titleButtonsLeft);
    s.setValue(QStringLiteral("titleAlignment"), titleAlignment);
    s.setValue(QStringLiteral("titlePositions"), titlePositions);
    s.setValue(QStringLiteral("titleOverlap"), titleOverlap);
    s.setValue(QStringLiteral("win7PanelClose"), win7PanelClose);
    s.setValue(QStringLiteral("win7ExtendedGlass"), win7ExtendedGlass);
    s.setValue(QStringLiteral("uiScale"), uiScale);
    s.setValue(QStringLiteral("windowsVersion"), windowsVersion);
    s.setValue(QStringLiteral("uiStyle"), uiStyle);
    s.setValue(QStringLiteral("cursorStyle"), cursorStyle);
    s.setValue(QStringLiteral("welcomed"), welcomed);
    s.setValue(QStringLiteral("menuMnemonics"), menuMnemonics);
    s.setValue(QStringLiteral("colorScheme"), colorScheme);
    s.setValue(QStringLiteral("autosaveMinutes"), autosaveMinutes);
    s.setValue(QStringLiteral("language"), language);
    s.setValue(QStringLiteral("reopenLast"), reopenLast);
    s.setValue(QStringLiteral("unit"), unit);
    s.setValue(QStringLiteral("rulers"), rulers);
    s.setValue(QStringLiteral("rulerStyle"), rulerStyle);
    s.setValue(QStringLiteral("dropShadow"), dropShadow);
    s.setValue(QStringLiteral("canvasBorderLight"), canvasBorderLight);
    s.setValue(QStringLiteral("canvasBorderDark"), canvasBorderDark);
    s.remove(QStringLiteral("canvasBorder"));
    s.setValue(QStringLiteral("checkerboardBrightness"), checkerBrightness);
    s.remove(QStringLiteral("checkerBrightness"));
    s.setValue(QStringLiteral("startupTool"), startTool);
    s.setValue(QStringLiteral("hideMoveBox"), hideMoveBox);
    s.setValue(QStringLiteral("replacePixels"), replacePixels);
    s.setValue(QStringLiteral("moveContentOnly"), moveContentOnly);
    s.setValue(QStringLiteral("editableText"), editableText);
    s.setValue(QStringLiteral("defaults130"), true);
    s.setValue(QStringLiteral("antialiasPopup"), antialiasPopup);
    s.setValue(QStringLiteral("askOnceOnClose"), askOnceOnClose);
    s.setValue(QStringLiteral("gifOpenMode"), gifOpenMode);
    s.setValue(QStringLiteral("tabletEraser"), tabletEraser);
    s.setValue(QStringLiteral("touchRotate"), touchRotate);
    s.setValue(QStringLiteral("historyLimitMB"), historyLimitMB);
    s.setValue(QStringLiteral("checkUpdates"), checkUpdates);
    s.setValue(QStringLiteral("updatesBeta"), updatesBeta);
    s.setValue(QStringLiteral("updateReminder"), updateReminder);
    s.setValue(QStringLiteral("lastUpdateCheck"), lastUpdateCheck);
    s.setValue(QStringLiteral("latestVersion"), latestVersion);
    s.setValue(QStringLiteral("discordEnabled"), discordEnabled);
    s.setValue(QStringLiteral("discordShowFile"), discordShowFile);
    s.setValue(QStringLiteral("discordShowLayer"), discordShowLayer);
    s.setValue(QStringLiteral("discordShowFileInfo"), discordShowFileInfo);
    s.setValue(QStringLiteral("discordShowTool"), discordShowTool);
    s.setValue(QStringLiteral("discordShowElapsed"), discordShowElapsed);
    s.setValue(QStringLiteral("discordShowCollab"), discordShowCollab);
    s.setValue(QStringLiteral("discordShowCollabName"), discordShowCollabName);
    s.setValue(QStringLiteral("discordInvites"), discordInvites);
    s.setValue(QStringLiteral("discordJoinRequests"), discordJoinRequests);
    s.setValue(QStringLiteral("discordPartySize"), discordPartySize);
    s.setValue(QStringLiteral("discordRegisterLaunch"), discordRegisterLaunch);
    s.remove(QStringLiteral("discordClientId"));
}

// ---------------------------------------------------------------------------

namespace {

// Página con desplazamiento y un título grande, como las de Paint.NET.
struct PageBox {
    QWidget* widget;
    QVBoxLayout* layout;
};

// En el teléfono, lo que no quepa a lo ancho de la página, en varias líneas (antes los textos se
// cortaban por la derecha y había que desplazar la página de lado para leerlos).
void compactPage(QWidget* page, const QWidget* dialog)
{
    const QScreen* screen = dialog->screen() ? dialog->screen() : QGuiApplication::primaryScreen();
    const int width = screen ? screen->availableGeometry().width() : 360;
    // Sin la columna de los iconos de las secciones, los márgenes y la barra de desplazamiento.
    SmallScreen::wrapLongTexts(page, std::max(160, width - 52 - 64));
}

PageBox makePage(QWidget* parent)
{
    auto* scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget(scroll);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(12, 4, 12, 4);
    scroll->setWidget(content);
    return {scroll, layout};
}

QWidget* sectionHeader(const QString& title, QWidget* parent);

// Un título de varias palabras, en dos líneas parecidas (los botones de las secciones).
QString twoLines(const QString& text, const QFontMetrics& metrics)
{
    int best = -1, width = metrics.horizontalAdvance(text);
    for (int i = text.indexOf(QLatin1Char(' ')); i >= 0; i = text.indexOf(QLatin1Char(' '), i + 1)) {
        const int w = std::max(metrics.horizontalAdvance(text.left(i)), metrics.horizontalAdvance(text.mid(i + 1)));
        if (w < width) {
            width = w;
            best = i;
        }
    }
    return best < 0 ? text : text.left(best) + QLatin1Char('\n') + text.mid(best + 1);
}

// Las secciones de la vista simple: un botón con su icono y su nombre debajo para cada una, todos del
// mismo ancho. Si no caben en una fila, en dos; y con menos sitio (el teléfono), solo los iconos y debajo el
// nombre de la elegida: nunca hay que desplazarlas de lado.
class SectionBar : public QWidget {
public:
    explicit SectionBar(QWidget* parent)
        : QWidget(parent)
        , m_group(new QButtonGroup(this))
        , m_name(new QLabel(this))
    {
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        QFont font = m_name->font();
        font.setBold(true);
        m_name->setFont(font);
        m_name->setAlignment(Qt::AlignCenter);
        connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool on) {
            if (on)
                m_name->setText(m_titles.value(id));
        });
    }

    void addSection(const QString& title, const QIcon& icon)
    {
        auto* b = new QToolButton(this);
        b->setText(twoLines(title, b->fontMetrics()));
        b->setToolTip(title);
        b->setIcon(icon);
        b->setIconSize(QSize(24, 24));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        b->setAutoRaise(true);
        m_group->addButton(b, int(m_buttons.size()));
        m_buttons << b;
        m_titles << title;
        measure();
    }
    QButtonGroup* group() const { return m_group; }

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override
    {
        if (iconsOnly(width))
            return kIconCell + m_name->sizeHint().height() + 3 * kGap;
        const int each = columns(width);
        return (count() + each - 1) / each * (m_cell.height() + kGap) + kGap;
    }
    QSize sizeHint() const override
    {
        const int width = count() * (m_cell.width() + kGap) + kGap;
        return {width, heightForWidth(width)};
    }
    QSize minimumSizeHint() const override { return {count() * (32 + kGap) + kGap, kIconCell}; }

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        arrange();
    }

    void changeEvent(QEvent* e) override
    {
        QWidget::changeEvent(e);
        if (e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange)
            measure();
    }

private:
    static constexpr int kGap = 4;
    static constexpr int kIconCell = 40;

    int count() const { return int(m_buttons.size()); }
    // Lo que pide el botón más ancho, con el nombre.
    void measure()
    {
        m_cell = QSize(72, 0);
        for (QToolButton* b : std::as_const(m_buttons)) {
            const Qt::ToolButtonStyle style = b->toolButtonStyle();
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            m_cell = m_cell.expandedTo(b->sizeHint());
            b->setToolButtonStyle(style);
        }
        updateGeometry();
        arrange();
    }
    // En una fila o en dos parejas (0: ni así).
    int columns(int width) const
    {
        for (const int c : {count(), (count() + 1) / 2})
            if (c * (m_cell.width() + kGap) + kGap <= width)
                return c;
        return 0;
    }
    bool iconsOnly(int width) const { return columns(width) == 0; }
    void arrange()
    {
        if (m_buttons.isEmpty())
            return;
        const bool icons = iconsOnly(width());
        const int each = icons ? count() : columns(width()), height = icons ? kIconCell : m_cell.height();
        for (int i = 0; i < count(); ++i) {
            const int left = kGap + (width() - kGap) * (i % each) / each, right = kGap + (width() - kGap) * (i % each + 1) / each;
            m_buttons[i]->setToolButtonStyle(icons ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextUnderIcon);
            m_buttons[i]->setGeometry(left, kGap + i / each * (height + kGap), right - left - kGap, height);
        }
        m_name->setVisible(icons);
        m_name->setGeometry(0, 2 * kGap + kIconCell, width(), m_name->sizeHint().height());
    }

    QButtonGroup* m_group;
    QList<QToolButton*> m_buttons;
    QStringList m_titles;
    QSize m_cell;
    QLabel* m_name;
};

// Un grupo de opciones de la vista simple: su título y las opciones, en un recuadro.
class SettingsCard : public QWidget {
public:
    SettingsCard(const QString& title, QWidget* parent)
        : QWidget(parent)
        , m_layout(new QVBoxLayout(this))
    {
        m_layout->setContentsMargins(14, 10, 14, 12);
        m_layout->setSpacing(8);
        if (!title.isEmpty()) {
            auto* label = new QLabel(title, this);
            QFont font = label->font();
            font.setBold(true);
            label->setFont(font);
            m_layout->addWidget(label);
        }
    }
    QVBoxLayout* content() const { return m_layout; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const Theme::Spec& theme = Theme::active();
        QColor fill = palette().color(QPalette::Base), line = palette().color(QPalette::WindowText);
        fill.setAlpha(theme.dark ? 90 : 150);
        line.setAlpha(theme.highContrast ? 255 : 48);
        p.setPen(line);
        p.setBrush(theme.highContrast ? QBrush(Qt::NoBrush) : QBrush(fill));
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (theme.classic) {
            p.drawRect(box);
            return;
        }
        p.setRenderHint(QPainter::Antialiasing);
        p.drawRoundedRect(box, 6, 6);
    }

private:
    QVBoxLayout* m_layout;
};

// Interfaz de usuario: la vista simple (cada sección aparte, con un botón arriba, y sus opciones
// agrupadas) o la compacta (todo seguido en una sola página, como antes). Se cambia y se recuerda.
class SectionedPage : public QWidget {
public:
    // Dónde empieza cada grupo de la página: a qué sección y a qué grupo van las filas desde 'start'. Una
    // sección o un grupo que ya salió sigue donde estaba. 'header': el título se ve también en la compacta.
    struct Mark {
        QString section, group;
        bool header = false;
        int start = 0;
    };
    struct Title {
        QString text;
        QIcon icon;
    };

    SectionedPage(const PageBox& page, const QList<Title>& titles, const QList<Mark>& marks, QWidget* parent)
        : QWidget(parent)
    {
        for (const Title& t : titles)
            m_sections.append({t, {}});
        // Las entradas de la página (controles y filas), cada una en su grupo.
        Group* current = nullptr;
        for (int index = 0; page.layout->count() > 0; ++index) {
            for (const Mark& m : marks)
                if (m.start == index)
                    current = &groupOf(m);
            if (!current)
                current = &groupOf({titles.first().text, {}, false, 0});
            QLayoutItem* item = page.layout->takeAt(0);
            Entry e;
            if (item->widget()) {
                e.widget = item->widget();
                delete item;
            } else if (item->layout()) {
                e.layout = item->layout();
            } else {
                e.spacing = item->sizeHint().height();
                delete item;
            }
            current->entries << e;
        }
        m_old = page.widget;
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(4);
        // Cada sección en su botón; el cambio de vista, abajo (se usa poco).
        m_bar = new SectionBar(this);
        m_bar->setObjectName(QStringLiteral("SettingsSections"));
        for (const Section& section : std::as_const(m_sections))
            m_bar->addSection(section.title.text, section.title.icon);
        connect(m_bar->group(), &QButtonGroup::idClicked, this, &SectionedPage::showSection);
        root->addWidget(m_bar);
        auto* bar = new QHBoxLayout;
        bar->setContentsMargins(12, 2, 12, 2);
        bar->addStretch();
        bar->addWidget(new QLabel(SettingsDialog::tr("Vista:"), this));
        auto* group = new QButtonGroup(this);
        const bool simple = QSettings().value(QStringLiteral("settings/interfaceSimpleView"), true).toBool();
        for (const auto& [text, tip, isSimple] :
             {std::tuple{SettingsDialog::tr("Simple"), SettingsDialog::tr("Cada sección aparte, con sus opciones agrupadas"), true},
              std::tuple{SettingsDialog::tr("Compacta"), SettingsDialog::tr("Todo en una sola página"), false}}) {
            auto* b = new QToolButton(this);
            b->setText(text);
            b->setToolTip(tip);
            b->setCheckable(true);
            b->setChecked(isSimple == simple);
            b->setMinimumWidth(80);
            group->addButton(b);
            bar->addWidget(b);
            connect(b, &QToolButton::toggled, this, [this, value = isSimple](bool on) {
                if (!on)
                    return;
                QSettings().setValue(QStringLiteral("settings/interfaceSimpleView"), value);
                arrange(value);
            });
        }
        root->addLayout(bar);
        arrange(simple);
        // La página de antes se queda escondida (sin borrarla): algunos objetos de la página (menús,
        // grupos de botones...) la tienen de padre sin estar en ninguna fila.
        m_old->setParent(this);
        m_old->hide();
    }

    void showSection(int index)
    {
        m_section = std::clamp(index, 0, int(m_sections.size()) - 1);
        if (QAbstractButton* b = m_bar->group()->button(m_section))
            b->setChecked(true);
        if (auto* stack = qobject_cast<QStackedWidget*>(m_body))
            stack->setCurrentIndex(m_section);
    }

private:
    struct Entry {
        QPointer<QWidget> widget;
        QPointer<QLayout> layout;
        int spacing = 0;
    };
    struct Group {
        QString title;
        bool header = false;
        QList<Entry> entries;
    };
    struct Section {
        Title title;
        // (std::list: los grupos no cambian de sitio al añadir otros.)
        std::list<Group> groups;
    };

    Group& groupOf(const Mark& mark)
    {
        for (Section& section : m_sections) {
            if (section.title.text != mark.section)
                continue;
            for (Group& group : section.groups)
                if (group.title == mark.group)
                    return group;
            section.groups.push_back({mark.group, mark.header, {}});
            return section.groups.back();
        }
        Q_ASSERT(false);
        m_sections.append({{mark.section, {}}, {{mark.group, mark.header, {}}}});
        return m_sections.last().groups.back();
    }

    static void add(QVBoxLayout* layout, const Entry& e)
    {
        if (e.widget)
            layout->addWidget(e.widget);
        else if (e.layout)
            layout->addLayout(e.layout);
        else if (e.spacing > 0)
            layout->addSpacing(e.spacing);
    }

    void arrange(bool simple)
    {
        // Cada entrada sale de donde estaba (la vista anterior) y va a la nueva.
        for (Section& section : m_sections)
            for (Group& group : section.groups)
                for (Entry& e : group.entries) {
                    if (e.widget && e.widget->parentWidget() && e.widget->parentWidget()->layout())
                        e.widget->parentWidget()->layout()->removeWidget(e.widget);
                    if (e.layout) {
                        if (auto* owner = qobject_cast<QLayout*>(e.layout->parent()))
                            owner->removeItem(e.layout);
                        e.layout->setParent(nullptr);
                    }
                }
        QWidget* body = nullptr;
        if (simple) {
            auto* stack = new QStackedWidget(this);
            for (const Section& section : std::as_const(m_sections)) {
                PageBox box = makePage(stack);
                box.layout->setContentsMargins(12, 6, 12, 10);
                box.layout->setSpacing(10);
                for (const Group& group : section.groups) {
                    if (group.entries.isEmpty())
                        continue;
                    auto* card = new SettingsCard(group.title, box.widget);
                    for (const Entry& e : group.entries)
                        add(card->content(), e);
                    box.layout->addWidget(card);
                }
                box.layout->addStretch();
                stack->addWidget(box.widget);
            }
            body = stack;
        } else {
            PageBox box = makePage(this);
            for (const Section& section : std::as_const(m_sections)) {
                // El título de la sección, si no empieza ya por el de su primer grupo.
                if (!section.groups.empty() && !section.groups.front().header)
                    box.layout->addWidget(sectionHeader(section.title.text, box.widget));
                for (const Group& group : section.groups) {
                    if (group.header && !group.entries.isEmpty())
                        box.layout->addWidget(sectionHeader(group.title, box.widget));
                    for (const Entry& e : group.entries)
                        add(box.layout, e);
                }
            }
            box.layout->addStretch();
            body = box.widget;
        }
        if (m_body) {
            layout()->replaceWidget(m_body, body);
            m_body->deleteLater();
        } else {
            static_cast<QVBoxLayout*>(layout())->insertWidget(1, body, 1);
        }
        m_body = body;
        m_bar->setVisible(simple);
        showSection(m_section);
    }

    QList<Section> m_sections;
    SectionBar* m_bar = nullptr;
    QWidget* m_old = nullptr;
    QWidget* m_body = nullptr;
    int m_section = 0;
};

// Llama a 'done' cuando el campo pierde el foco (QPlainTextEdit no tiene editingFinished).
class FocusOutFilter : public QObject {
public:
    FocusOutFilter(QObject* parent, std::function<void()> done)
        : QObject(parent)
        , m_done(std::move(done))
    {
    }

    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::FocusOut)
            m_done();
        return false;
    }

private:
    std::function<void()> m_done;
};

// Acepta archivos y carpetas soltados encima (la página Complementos) y se los pasa a 'dropped'.
class PluginDropFilter : public QObject {
public:
    PluginDropFilter(QObject* parent, std::function<void(const QStringList&)> dropped)
        : QObject(parent)
        , m_dropped(std::move(dropped))
    {
    }

    bool eventFilter(QObject*, QEvent* event) override
    {
        switch (event->type()) {
        case QEvent::DragEnter:
        case QEvent::DragMove: {
            auto* e = static_cast<QDropEvent*>(event);
            if (!localPaths(e->mimeData()).isEmpty()) {
                e->setDropAction(Qt::CopyAction);
                e->accept();
                return true;
            }
            return false;
        }
        case QEvent::Drop: {
            auto* e = static_cast<QDropEvent*>(event);
            const QStringList paths = localPaths(e->mimeData());
            if (paths.isEmpty())
                return false;
            e->setDropAction(Qt::CopyAction);
            e->accept();
            m_dropped(paths);
            return true;
        }
        default:
            return false;
        }
    }

private:
    static QStringList localPaths(const QMimeData* mime)
    {
        QStringList paths;
        if (mime && mime->hasUrls())
            for (const QUrl& url : mime->urls())
                if (url.isLocalFile())
                    paths << url.toLocalFile();
        return paths;
    }

    std::function<void(const QStringList&)> m_dropped;
};

QLabel* wrapped(const QString& text, QWidget* parent)
{
    auto* l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}

QWidget* sectionHeader(const QString& title, QWidget* parent)
{
    auto* w = new QWidget(parent);
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 8, 0, 0);
    l->addWidget(new QLabel(title, w));
    auto* line = new QFrame(w);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    l->addWidget(line, 1);
    return w;
}

} // namespace

// El ancho de fábrica.
static constexpr int kWidth = 960;

SettingsDialog::SettingsDialog(const AppSettings& current, ToolManager* tools, QWidget* parent)
    : QDialog(parent)
    , m_settings(current)
{
    // En el teléfono (pantalla estrecha), como una pantalla más de Kaint y no como una ventana: ocupa todo
    // el sitio, sin marco ni barra de título (antes de ponerle el título: con él se le pone el marco).
    const bool compact = SmallScreen::narrow(parent ? parent : this);
    if (compact)
        SmallScreen::fillScreen(this);
    setWindowTitle(tr("Configuración"));
    setWindowIcon(Icons::theme({"configure", "settings-configure"}));

    m_sections = new QListWidget(this);
    m_sections->setIconSize(QSize(24, 24));
    m_sections->setFixedWidth(200);
    m_sections->setSpacing(1);
    m_pages = new QStackedWidget(this);
    auto addPage = [&](const QString& name, std::initializer_list<const char*> icon, QWidget* page) {
        m_sections->addItem(new QListWidgetItem(Icons::theme(icon), name));
        m_pages->addWidget(page);
    };
    // Las páginas que más tardan en crearse (atajos de teclado, diagnósticos, colaboración...) y que
    // no dependen de las demás se crean la primera vez que se abren: así Configuración se abre antes.
    auto addLazyPage = [&](const QString& name, std::initializer_list<const char*> icon, std::function<QWidget*()> create) {
        m_lazyPages.insert(m_pages->count(), std::move(create));
        addPage(name, icon, new QWidget(m_pages));
    };
    addPage(tr("Interfaz de usuario"), {"settings-interface", "preferences-desktop-theme", "preferences-desktop"}, createInterfacePage());
    addPage(tr("Lienzo"), {"settings-canvas", "image-x-generic", "view-preview"}, createCanvasPage());
    addLazyPage(tr("Herramientas"), {"settings-tools", "tools", "draw-brush"}, [this, tools] { return createToolsPage(tools); });
    addLazyPage(tr("Lápiz y tableta"), {"settings-tablet", "input-tablet", "draw-calligraphic"}, [this] { return createTabletPage(); });
    // Como en Paint.NET: con qué se dibuja el lienzo (la GPU o el procesador) y los colores de la pantalla.
    addLazyPage(tr("Gráficos"), {"settings-graphics", "video-display", "preferences-desktop-display"},
                [this] { return createGraphicsPage(); });
#ifndef KAINT_ANDROID
    addLazyPage(tr("Gestión de colores"), {"color-profile", "preferences-desktop-color", "color-management"},
                [this] { return createColorManagementPage(); });
#endif
    addLazyPage(tr("Rendimiento"), {"preferences-system-performance", "speedometer", "cpu"},
                [this] { return createPerformancePage(); });
    addPage(tr("Complementos"), {"settings-plugins", "preferences-plugin", "application-x-addon"}, createPluginsPage());
    addPage(tr("Discord"), {"settings-discord", "discord", "im-user-online"}, createDiscordPage());
    addLazyPage(tr("Colaboración"), {"settings-collab", "collab"}, [this] { return createCollabPage(); });
    addLazyPage(tr("Actualizaciones"), {"settings-updates", "update-none", "system-software-update"}, [this] { return createUpdatesPage(); });
    addLazyPage(tr("Diagnósticos"), {"settings-diagnostics", "tools-report-bug", "dialog-information"},
                [this] { return createDiagnosticsPage(); });
    // Como el grupo propio de paint.js: paquetes de iconos, fuentes, formas y atajos de teclado.
    addPage(tr("Paquetes de iconos"), {"settings-icon-packs", "preferences-desktop-icons", "folder-open"}, createIconPacksPage());
    addPage(tr("Fuentes"), {"settings-fonts", "preferences-desktop-font", "draw-text"}, createFontsPage());
    addPage(tr("Formas"), {"settings-shapes", "shapes", "draw-rectangle"}, createShapesPage());
    addPage(tr("Personalización"), {"settings-customize", "configure-toolbars", "preferences-desktop-theme-global", "configure"},
            createCustomizePage(tools));
    addLazyPage(tr("Atajos de teclado"), {"settings-keyboard", "preferences-desktop-keyboard-shortcut", "input-keyboard"},
                [this] { return createKeyboardPage(); });

    // En el teléfono, como en Kaint.APK de JavaScript: las secciones solo con su icono (su nombre, al dejar
    // el dedo encima) y el de la elegida en el título: «Configuración - Lienzo». Así la página tiene casi
    // todo el ancho.
    QLabel* heading = nullptr;
    QToolButton* backButton = nullptr;
    if (compact) {
        backButton = new QToolButton(this);
        backButton->setObjectName(QStringLiteral("SettingsBack"));
        backButton->setIcon(Icons::theme({"go-previous"}));
        backButton->setIconSize(QSize(24, 24));
        backButton->setMinimumSize(44, 44);
        backButton->setAutoRaise(true);
        backButton->setToolTip(tr("Volver"));
        connect(backButton, &QToolButton::clicked, this, &QDialog::accept);
        heading = new QLabel(this);
        QFont font = heading->font();
        font.setBold(true);
        font.setPointSizeF(font.pointSizeF() * 1.2);
        heading->setFont(font);
        for (int i = 0; i < m_pages->count(); ++i)
            if (!m_lazyPages.contains(i))
                compactPage(m_pages->widget(i), parent ? parent : this);
        m_sections->setFixedWidth(52);
        m_sections->setIconSize(QSize(26, 26));
        m_sections->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        for (int row = 0; row < m_sections->count(); ++row) {
            QListWidgetItem* item = m_sections->item(row);
            item->setToolTip(item->text());
            item->setText(QString());
            item->setSizeHint(QSize(44, 40));
            item->setTextAlignment(Qt::AlignCenter);
        }
    }
    connect(m_sections, &QListWidget::currentRowChanged, this, [this, heading](int row) {
        if (row < 0)
            return;
        ensurePage(row);
        m_pages->setCurrentIndex(row);
        if (heading) {
            setWindowTitle(tr("Configuración") + QStringLiteral(" - ") + m_sections->item(row)->toolTip());
            heading->setText(m_sections->item(row)->toolTip());
        }
    });
    m_sections->setCurrentRow(0);

    // Como Paint.NET, los cambios se aplican al momento: solo hay "Cerrar".
    auto* box = new QDialogButtonBox(this);
    QPushButton* close = box->addButton(tr("Cerrar"), QDialogButtonBox::AcceptRole);
    close->setDefault(true);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    // Reinicio completo: toda la configuración de fábrica (pregunta antes, por si se pulsa sin querer).
    QPushButton* resetEverything = box->addButton(tr("Restablecer toda la configuración…"), QDialogButtonBox::ResetRole);
    resetEverything->setToolTip(tr("Borra toda la configuración de Kaint (tema, ventanas, atajos, herramientas...) y lo "
                                   "reinicia como recién instalado."));
    connect(resetEverything, &QPushButton::clicked, this, [this] {
        QMessageBox ask(QMessageBox::Warning, tr("Restablecer toda la configuración"),
                        tr("Se borrará toda la configuración de Kaint y se reiniciará como recién instalado: el tema, las "
                           "ventanas, los atajos de teclado, las opciones de las herramientas y todo lo demás."),
                        QMessageBox::NoButton, this);
        ask.setInformativeText(tr("Las imágenes abiertas se cerrarán (antes se pregunta si quieres guardar los cambios). Los "
                                  "complementos, las fuentes y los paquetes de iconos instalados se conservan.\n\n¿Restablecer "
                                  "toda la configuración?"));
        QPushButton* yes = ask.addButton(tr("Restablecer y reiniciar"), QMessageBox::DestructiveRole);
        ask.addButton(QMessageBox::Cancel);
        ask.setDefaultButton(QMessageBox::Cancel);
        ask.exec();
        if (ask.clickedButton() != yes)
            return;
        m_resetAll = true;
        accept();
    });

    auto* top = new QHBoxLayout;
    // Barras de búsqueda (sección Kaint de Explorar complementos): buscar entre las opciones.
    if (m_settings.kaintFeatures.contains(QStringLiteral("search")) && m_settings.searchSettings) {
        auto* left = new QVBoxLayout;
        auto* find = new QLineEdit(this);
        find->setPlaceholderText(tr("Buscar en la configuración…"));
        find->setClearButtonEnabled(true);
        connect(find, &QLineEdit::textChanged, this, &SettingsDialog::filterSections);
        if (compact) {
            // La búsqueda, a lo ancho encima de todo (la lista de secciones es muy estrecha).
            top->addWidget(m_sections);
            m_findAbove = find;
        } else {
            find->setFixedWidth(m_sections->width());
            left->addWidget(find);
            left->addWidget(m_sections, 1);
            top->addLayout(left);
        }
    } else {
        top->addWidget(m_sections);
    }
    top->addWidget(m_pages, 1);
    auto* layout = new QVBoxLayout(this);
    if (compact) {
        auto* header = new QHBoxLayout;
        header->addWidget(backButton);
        header->addWidget(heading, 1);
        layout->addLayout(header);
    }
    if (m_findAbove)
        layout->addWidget(m_findAbove);
    layout->addLayout(top, 1);
    layout->addWidget(box);
    if (compact) {
        // Los botones de abajo, uno encima de otro si no caben.
        layout->setContentsMargins(6, 6, 6, 6);
        if (box->sizeHint().width() > width() - 12)
            box->setOrientation(Qt::Vertical);
        return;
    }
    // Tan ancha como para que ninguna página se desplace de lado y algo más alta que antes: en Complementos
    // caben la lista y los detalles del elegido sin barras (sin pasarse de la pantalla).
    const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const QSize room = screen ? screen->availableGeometry().size() - QSize(40, 80) : QSize(kWidth, 720);
    resize(std::min(room.width(), kWidth), std::clamp(room.height(), 600, 720));
    for (int i = 0; i < m_pages->count(); ++i)
        widenFor(i);
}

// La página 'row' entera a lo ancho: si no cabe (otro idioma, una letra más grande...), la ventana crece
// hasta donde deje la pantalla.
void SettingsDialog::widenFor(int row)
{
    if (SmallScreen::narrow(parentWidget() ? parentWidget() : this) || isMaximized())
        return;
    int missing = 0;
    QList<QScrollArea*> areas = m_pages->widget(row)->findChildren<QScrollArea*>();
    if (auto* own = qobject_cast<QScrollArea*>(m_pages->widget(row)))
        areas << own;
    for (const QScrollArea* area : std::as_const(areas)) {
        if (!area->widget() || area->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff)
            continue;
        const int bar = area->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, area) + 2;
        missing = std::max(missing, area->widget()->minimumSizeHint().width() + bar - pageWidth());
    }
    if (missing <= 0)
        return;
    const QScreen* screen = this->screen();
    const int most = screen ? screen->availableGeometry().width() - 40 : width() + missing;
    if (width() < most)
        resize(std::min(most, width() + missing), height());
}

int SettingsDialog::pageWidth() const
{
    const QMargins margins = layout()->contentsMargins();
    return width() - margins.left() - margins.right() - contentsMargins().left() - contentsMargins().right() - m_sections->width()
        - std::max(0, layout()->spacing());
}

void SettingsDialog::showInterfaceSection(int index)
{
    showPage(Page::Interface);
    if (m_showSection)
        m_showSection(index);
}

void SettingsDialog::showPage(Page page)
{
    int row = int(page);
#ifdef KAINT_ANDROID
    // (Sin la página de Gestión de colores.)
    if (row >= int(Page::ColorManagement))
        --row;
#endif
    m_sections->setCurrentRow(row);
}

void SettingsDialog::revealSection(const QString& name)
{
    auto* scroll = qobject_cast<QScrollArea*>(m_pages->currentWidget());
    if (!scroll)
        return;
    if (auto* more = scroll->findChild<QToolButton*>(QStringLiteral("collabMoreToggle")))
        more->setChecked(true);
    // Cuando ya está colocada (al mostrarse el diálogo).
    QTimer::singleShot(50, scroll, [scroll, name] {
        if (QWidget* target = scroll->findChild<QWidget*>(name); target && scroll->widget())
            scroll->verticalScrollBar()->setValue(target->mapTo(scroll->widget(), QPoint(0, 0)).y() - 8);
    });
}

void SettingsDialog::changed()
{
    emit settingsChanged(m_settings);
}

bool SettingsDialog::askRestart(const QString& question, const QString& restartText, const QString& cancelText)
{
    TaskDialog ask(tr("Reiniciar Kaint"), Icons::theme({"view-refresh"}), QImage(), question, this);
    const int restart = ask.addChoice(Icons::theme({"view-refresh"}), tr("Reiniciar ahora"), restartText, true);
    ask.addChoice(Icons::theme({"dialog-cancel", "edit-undo"}), tr("Cancelar"), cancelText);
    return ask.choose() == restart;
}

QWidget* SettingsDialog::createInterfacePage()
{
    PageBox page = makePage(this);
    // Las secciones de la vista simple, en orden, y en qué grupo de cuál va cada opción.
    const QString behaviour = tr("Comportamiento"), appearance = tr("Tema y aspecto"), languageAndFont = tr("Idioma y letra"),
                  program = tr("Programa y colores"), titleBar = tr("Barra de título y ventanas"), startAndClose = tr("Inicio y cierre");
    const QList<SectionedPage::Title> sections{
        {behaviour, Icons::theme({"settings-configure", "configure"})},
        {appearance, Icons::theme({"preferences-desktop-theme"})},
        {languageAndFont, Icons::theme({"preferences-desktop-font", "font"})},
        {program, Icons::theme({"preferences-desktop-color", "color-management"})},
        {titleBar, Icons::theme({"window", "window-new"})},
        {startAndClose, Icons::theme({"system-run", "application-exit"})},
    };
    QList<SectionedPage::Mark> marks;
    auto mark = [&](const QString& section, const QString& group, bool header = false) {
        marks.append({section, group, header, int(page.layout->count())});
    };
    mark(behaviour, tr("Ventanas y animaciones"));
    // Una fila de controles que sigue debajo si no cabe (en el teléfono, sin desplazarse de lado).
    auto flowRow = [](QWidget* parent) {
        auto* row = new FlowLayout(parent);
        row->setCenterLines(true);
        return row;
    };
    auto check = [&](const QString& text, bool AppSettings::*field, const QString& tip = {}) {
        auto* c = new QCheckBox(text, page.widget);
        c->setChecked(m_settings.*field);
        c->setToolTip(tip);
        connect(c, &QCheckBox::toggled, this, [this, field](bool on) {
            m_settings.*field = on;
            changed();
        });
        page.layout->addWidget(c);
        return c;
    };
    QCheckBox* animations = check(tr("Animaciones"), &AppSettings::animations,
          tr("Menús y ventanas que aparecen con un fundido, capas que se deslizan al reordenarlas y otras transiciones."));
    {
        // Debajo, con sangría: la de abrir ventanas, como en Windows, y cuánto dura.
        QCheckBox* windowAnimation = check(tr("Animar las ventanas al abrirse"), &AppSettings::windowAnimation,
                                           tr("Como en Windows: la ventana (Configuración, un ajuste...) aparece desde un "
                                              "poco más pequeña y transparente, rápido al principio y despacio al final."));
        page.layout->removeWidget(windowAnimation);
        auto* duration = new QSpinBox(page.widget);
        duration->setRange(50, 2000);
        duration->setSingleStep(50);
        duration->setValue(m_settings.windowAnimationMs);
        duration->setToolTip(tr("Duración de la animación."));
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(windowAnimation);
        indent->addWidget(withUnit(duration, tr("ms"), {}, page.widget));
        indent->addStretch();
        page.layout->addLayout(indent);
        // (En Wayland también: la animación va dentro de la propia ventana.)
        auto sync = [animations, windowAnimation, duration] {
            windowAnimation->setEnabled(animations->isChecked());
            duration->setEnabled(windowAnimation->isEnabled() && windowAnimation->isChecked());
        };
        sync();
        connect(animations, &QCheckBox::toggled, this, sync);
        connect(windowAnimation, &QCheckBox::toggled, this, sync);
        connect(duration, &QSpinBox::valueChanged, this, [this](int v) {
            m_settings.windowAnimationMs = v;
            changed();
        });
    }
    QCheckBox* translucent = check(tr("Ventanas translúcidas"), &AppSettings::translucentPanels,
                                   tr("Las ventanas flotantes se vuelven translúcidas cuando el puntero no está encima."));
    {
        // Debajo, con sangría: solo mientras tapan la imagen (como Paint.NET).
        QCheckBox* overImage = check(tr("Solo mientras tapan la imagen"), &AppSettings::translucentOverImage,
                                     tr("Como en Paint.NET: una ventana se vuelve translúcida mientras el borde de la imagen la "
                                        "cruza o la imagen queda debajo, y vuelve a ser opaca cuando se aparta de la imagen."));
        page.layout->removeWidget(overImage);
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(overImage);
        page.layout->addLayout(indent);
        overImage->setEnabled(translucent->isChecked());
        connect(translucent, &QCheckBox::toggled, overImage, &QWidget::setEnabled);
    }
    check(tr("Las miniaturas de las imágenes ocupan toda la altura de la parte de arriba"), &AppSettings::stripFullHeight,
          tr("Como en Paint.NET: el recuadro de la imagen actual y el de la que tiene el puntero llegan hasta arriba de la "
             "ventana (también la barra de título). Desactivado, solo la altura de la miniatura."));
    mark(behaviour, tr("Moverse por la imagen"));
    check(tr("Desplazamiento más allá del borde de la imagen (overscroll)"), &AppSettings::overscroll,
          tr("Permite ver un margen alrededor de la imagen; así el zum hacia el cursor funciona también en las esquinas."));
    check(tr("Desplazamiento automático al dibujar en el borde de la ventana"), &AppSettings::autoScroll);
    check(tr("Zum y desplazamiento suaves"), &AppSettings::smoothNavigation,
          tr("Con la rueda del ratón y los botones de zum, el zum y el desplazamiento se animan en lugar de saltar."));
    check(tr("Arrastre suave"), &AppSettings::smoothDrag,
          tr("Al soltar la vista tras arrastrarla (con la mano, el botón central, la barra espaciadora o dos dedos), sigue deslizándose y se frena poco a poco."));
    mark(behaviour, tr("Capas, historial y colores"));
    check(tr("Seleccionar automáticamente la capa visible más cercana tras ocultar una capa"),
          &AppSettings::autoSelectVisibleLayer);
    mark(behaviour, tr("Herramientas, menús y botones"));
    check(tr("Iconos de herramientas con los colores activos"), &AppSettings::coloredToolIcons,
          tr("El cubo de pintura, el pincel, cambiar color y el degradado muestran el color principal y el secundario."));
    check(tr("Subrayar las letras de acceso de los menús"), &AppSettings::menuMnemonics,
          tr("Las letras que abren cada menú y opción con Alt. Desactivado, como en Windows, solo se subrayan al pulsar Alt."));
    check(tr("Usar el puntero del sistema en los cursores con la herramienta en miniatura"), &AppSettings::systemPointer,
          tr("La selección, el degradado, la línea, el texto y las formas muestran la flecha (o la I) del tema de cursores "
             "del escritorio con su icono al lado. Desactivado, la flecha de Kaint."));
    mark(behaviour, tr("Guardar y abrir"));
    {
        // Qué ventana sale al guardar: la del sistema, la de Kaint (como la de Windows 10) o la de Qt.
        enum { FromSystem, FromKaint, FromQt };
        auto* row = new QHBoxLayout;
        auto* dialogs = new QComboBox(page.widget);
        dialogs->setObjectName(QStringLiteral("saveDialog"));
#ifdef KAINT_ANDROID
        dialogs->addItem(tr("La de Kaint", "ventana para guardar"), FromKaint);
        dialogs->addItem(tr("La de Android"), FromSystem);
        dialogs->setItemData(1, tr("El selector de archivos del sistema: llega a todas las carpetas del teléfono, a la tarjeta SD y a "
                                   "Drive."),
                             Qt::ToolTipRole);
#else
        dialogs->addItem(tr("La del sistema", "ventana para guardar"), FromSystem);
        dialogs->setItemData(0, tr("La ventana de siempre de Windows o de tu escritorio de Linux, la misma que usan los demás programas."),
                             Qt::ToolTipRole);
        dialogs->addItem(tr("La de Kaint (como la de Windows 10)"), FromKaint);
#endif
        dialogs->setItemData(dialogs->findData(FromKaint),
                             tr("Al guardar como: los accesos a las carpetas, la barra de dirección con atrás, adelante y subir, «Nueva "
                                "carpeta», solo los archivos del tipo elegido, el aviso antes de reemplazar y la última carpeta usada. En "
                                "el teléfono, a pantalla completa."),
                             Qt::ToolTipRole);
#ifndef KAINT_ANDROID
        dialogs->addItem(tr("La de Qt"), FromQt);
        dialogs->setItemData(2, tr("La que trae Qt, igual en todos los sistemas. También para abrir."), Qt::ToolTipRole);
#endif
        dialogs->setCurrentIndex(std::max(0, dialogs->findData(m_settings.ownSaveDialog       ? FromKaint
                                                               : m_settings.systemFileDialogs ? FromSystem
                                                                                              : FromQt)));
        dialogs->setToolTip(tr("La ventana que sale al guardar una imagen con otro nombre o en otra carpeta."));
        row->addWidget(new QLabel(tr("Ventana para guardar:"), page.widget));
        row->addWidget(dialogs);
        row->addStretch();
        page.layout->addLayout(row);
        connect(dialogs, &QComboBox::activated, this, [this, dialogs](int i) {
            const int chosen = dialogs->itemData(i).toInt();
            m_settings.ownSaveDialog = chosen == FromKaint;
            m_settings.systemFileDialogs = chosen != FromQt;
            changed();
        });
    }
    mark(behaviour, tr("Capas, historial y colores"));
    check(tr("Al arrastrar una capa, marcar con una línea dónde quedará"), &AppSettings::layerDropLine,
          tr("Desactivado, la capa se mueve en la lista con el ratón mientras se arrastra."));
    mark(startAndClose, tr("Al iniciar"), true);
    {
        QCheckBox* intro = check(tr("Mostrar la intro siempre al abrir Kaint"), &AppSettings::introAlways,
                                 tr("Si no, solo la primera vez. Se salta manteniendo pulsada Intro o Espacio."));
        // Debajo, con sangría: el vídeo (el de Kaint o uno propio) y cómo saltarla.
        auto* path = new QLineEdit(m_settings.introPath, page.widget);
        path->setPlaceholderText(tr("La de Kaint"));
        path->setClearButtonEnabled(true);
        path->setToolTip(tr("Un vídeo propio para la intro (MP4, WebM, MKV...). Vacío, la de Kaint."));
        auto* browse = new QPushButton(tr("Examinar…"), page.widget);
        auto* skip = new QLabel(tr("Mantén pulsada Intro o Espacio durante la intro para saltarla."), page.widget);
        skip->setWordWrap(true);
        skip->setForegroundRole(QPalette::PlaceholderText);
        auto* row = new QHBoxLayout;
        row->setContentsMargins(20, 0, 0, 0);
        row->addWidget(new QLabel(tr("Vídeo de la intro:"), page.widget));
        row->addWidget(path, 1);
        row->addWidget(browse);
        page.layout->addLayout(row);
        auto* note = new QHBoxLayout;
        note->setContentsMargins(20, 0, 0, 0);
        note->addWidget(skip, 1);
        page.layout->addLayout(note);
        auto sync = [intro, path, browse, skip] {
            for (QWidget* w : std::initializer_list<QWidget*>{path, browse, skip})
                w->setEnabled(intro->isChecked());
        };
        sync();
        connect(intro, &QCheckBox::toggled, this, sync);
        connect(path, &QLineEdit::textChanged, this, [this](const QString& text) {
            m_settings.introPath = text.trimmed();
            changed();
        });
        connect(browse, &QPushButton::clicked, this, [this, path] {
            const QString file = QFileDialog::getOpenFileName(this, tr("Vídeo de la intro"), path->text(),
                                                              tr("Vídeos (*.mp4 *.webm *.mkv *.mov *.avi *.m4v *.ogv)"));
            if (!file.isEmpty())
                path->setText(file);
        });
    }
    mark(behaviour, tr("Capas, historial y colores"));
    check(tr("Mostrar el candado (bloquear la transparencia) en los botones de Capas"), &AppSettings::layerLockButton,
          tr("Desactivado, la opción está en el menú del clic derecho de cada capa y en el menú Capas."));
    check(tr("Mostrar los botones de ir al principio y al final del historial"), &AppSettings::historyJumpButtons,
          tr("En la ventana Historial, junto a deshacer y rehacer: vuelven a la imagen original o al último cambio."));
    check(tr("Mostrar los colores semitransparentes de la paleta en la vista ampliada de Colores"), &AppSettings::paletteTranslucent,
          tr("Las filas de abajo de la paleta de fábrica, como en Paint.NET. El blanco con que se rellenan las paletas de "
             "menos colores no se muestra nunca."));
    mark(behaviour, tr("Herramientas, menús y botones"));
    // El botón está en Complementos (se muestra o se esconde al momento).
    QCheckBox* browsePlugins = check(tr("Mostrar el botón «Explorar complementos…»"), &AppSettings::browsePlugins,
                                     tr("En Complementos, un botón con una lista de complementos elegidos para Kaint (de "
                                        "Kaint.HTML, PhotoCraft y Paint.NET) que se instalan con un clic."));
    connect(browsePlugins, &QCheckBox::toggled, this, [this](bool on) {
        if (m_browsePluginsButton)
            m_browsePluginsButton->setVisible(on);
    });

    // Modo móvil: el de Kaint.HTML en el teléfono (desactivado de fábrica).
    mark(behaviour, tr("Modo móvil"), true);
    {
        page.layout->addWidget(wrapped(tr("Como Kaint.HTML en el teléfono: los botones se juntan (Archivo en el disquete; "
                                          "las ventanas, Configuración y Ayuda en la rueda; las opciones de la herramienta "
                                          "tras su botón), sin la tira de miniaturas, y las ventanas pueden esconderse en "
                                          "las esquinas, con un asa para sacarlas."),
                                       page.widget));
        auto* modeRow = new QHBoxLayout;
        auto* mode = new QComboBox(page.widget);
        mode->addItem(tr("Desactivado"), 0);
        mode->addItem(tr("Con la ventana estrecha"), 1);
        mode->setItemData(1, tr("Cuando la ventana de Kaint es estrecha (menos de 760 píxeles de ancho)."), Qt::ToolTipRole);
        mode->addItem(tr("Siempre"), 2);
        mode->setCurrentIndex(std::clamp(m_settings.mobileMode, 0, 2));
        modeRow->addWidget(new QLabel(tr("Modo móvil:"), page.widget));
        modeRow->addWidget(mode);
        modeRow->addStretch();
        page.layout->addLayout(modeRow);
        auto* panelsRow = new QHBoxLayout;
        panelsRow->setContentsMargins(20, 0, 0, 0);
        auto* panels = new QComboBox(page.widget);
        panels->addItem(tr("Ocultarse en las esquinas"), 0);
        panels->setItemData(0, tr("Cada ventana se esconde en su esquina con un asa; sale al pulsarla y se vuelve a esconder "
                                  "al pulsar en la imagen."),
                            Qt::ToolTipRole);
        panels->addItem(tr("Ventanas"), 1);
        panels->setItemData(1, tr("Las ventanas flotantes de siempre."), Qt::ToolTipRole);
        panels->setCurrentIndex(std::clamp(m_settings.mobilePanels, 0, 1));
        auto* panelsLabel = new QLabel(tr("Ventanas en el modo móvil:"), page.widget);
        panelsRow->addWidget(panelsLabel);
        panelsRow->addWidget(panels);
        panelsRow->addStretch();
        page.layout->addLayout(panelsRow);
        QCheckBox* covered = check(tr("Al sacar una ventana, esconder las que tape"), &AppSettings::mobileHideCovered);
        page.layout->removeWidget(covered);
        auto* coveredRow = new QHBoxLayout;
        coveredRow->setContentsMargins(20, 0, 0, 0);
        coveredRow->addWidget(covered);
        page.layout->addLayout(coveredRow);
        auto sync = [mode, panels, panelsLabel, covered] {
            const bool on = mode->currentIndex() > 0;
            panels->setEnabled(on);
            panelsLabel->setEnabled(on);
            covered->setEnabled(on && panels->currentIndex() == 0);
        };
        sync();
        connect(mode, &QComboBox::activated, this, [this, mode, sync](int i) {
            m_settings.mobileMode = mode->itemData(i).toInt();
            sync();
            changed();
        });
        connect(panels, &QComboBox::activated, this, [this, panels, sync](int i) {
            m_settings.mobilePanels = panels->itemData(i).toInt();
            sync();
            changed();
        });
    }

    mark(appearance, tr("Tema"));
    // Temas: los cuatro primeros imitan Paint.NET; KDE usa el del escritorio. En Windows no hay
    // tema nativo aparte: claro y oscuro ya son los de Windows, como en Paint.NET.
    FlowLayout* schemeRow = flowRow(nullptr);
    auto* scheme = new QComboBox(page.widget);
    auto addScheme = [scheme](const QString& text, Theme::Scheme id, const QString& tip) {
        scheme->addItem(text, int(id));
        scheme->setItemData(scheme->count() - 1, tip, Qt::ToolTipRole);
    };
    addScheme(tr("Seguir al sistema"), Theme::Scheme::System, tr("Claro u oscuro de Paint.NET, según el modo del escritorio."));
    addScheme(tr("Claro"), Theme::Scheme::Light, {});
    addScheme(tr("Oscuro"), Theme::Scheme::Dark, {});
    addScheme(tr("Azul"), Theme::Scheme::Blue, tr("El claro con las barras en degradado azulado, como el tema Azul de Paint.NET."));
#ifndef Q_OS_WIN
    addScheme(tr("KDE"), Theme::Scheme::Kde, tr("El estilo y los colores reales de Plasma."));
#endif
    addScheme(tr("Windows 8"), Theme::Scheme::Windows8,
              tr("Plano, con el marco ancho y la barra de título del color de las ventanas (se elige abajo) y el título centrado."));
    addScheme(tr("Windows 8 oscuro"), Theme::Scheme::Windows8Dark, tr("El de Windows 8 con el interior oscuro."));
    addScheme(tr("Windows 7"), Theme::Scheme::Windows7, tr("Gris claro con los botones de cristal y el azul de Aero, con los colores de 7.css."));
    addScheme(tr("Windows 7 oscuro"), Theme::Scheme::Windows7Dark,
              tr("El de Windows 7 en grises oscuros, con el cristal ahumado."));
    addScheme(tr("Windows Vista"), Theme::Scheme::WindowsVista,
              tr("El de Windows 7 con más cristal: más transparente, con sus vetas, y cerrar sin rojo hasta pasar por encima."));
    addScheme(tr("Windows Vista oscuro"), Theme::Scheme::WindowsVistaDark, tr("El de Windows Vista con el cristal ahumado."));
    addScheme(tr("Windows XP"), Theme::Scheme::WindowsXP, tr("El beige de Luna con las ventanas azules y los botones de XP, con los colores de XP.css."));
    addScheme(tr("Windows 98"), Theme::Scheme::Windows98, tr("El clásico gris con relieve. También es una plantilla del personalizado."));
    addScheme(tr("Windows 98 ALT"), Theme::Scheme::Windows98Alt,
              tr("El clásico de Windows 2000 y XP, como Paint.NET en Windows XP: gris claro, cabeceras de azul oscuro a celeste y Tahoma."));
    scheme->insertSeparator(scheme->count());
    addScheme(tr("Ubuntu"), Theme::Scheme::Ubuntu, tr("Yaru: el naranja de Ubuntu, botones redondos y la fuente Ubuntu."));
    addScheme(tr("Ubuntu oscuro"), Theme::Scheme::UbuntuDark, tr("Yaru oscuro."));
    addScheme(tr("GNOME"), Theme::Scheme::Gnome, tr("Adwaita: el azul de GNOME y sus botones redondos grises."));
    addScheme(tr("GNOME oscuro"), Theme::Scheme::GnomeDark, tr("Adwaita oscuro."));
    addScheme(tr("CachyOS"), Theme::Scheme::CachyOS,
              tr("El de CachyOS: gris oscuro, el turquesa de su logo y sus botones de ventana finos, en forma de flecha."));
    addScheme(tr("Linux Mint"), Theme::Scheme::Mint, tr("Mint-Y: el verde de Linux Mint."));
    addScheme(tr("Linux Mint oscuro"), Theme::Scheme::MintDark, tr("Mint-Y oscuro."));
    addScheme(tr("elementary OS"), Theme::Scheme::Elementary, tr("El azul arándano de elementary y sus botones redondos."));
    addScheme(tr("elementary OS oscuro"), Theme::Scheme::ElementaryDark, tr("elementary oscuro."));
    addScheme(tr("macOS Sierra"), Theme::Scheme::MacSierra, tr("El gris claro de macOS Sierra, su azul y los tres botones de colores."));
    addScheme(tr("macOS Sierra oscuro"), Theme::Scheme::MacSierraDark, tr("macOS Sierra con el modo oscuro."));
    scheme->insertSeparator(scheme->count());
    addScheme(tr("ArtCraft"), Theme::Scheme::ArtCraft, tr("El de PhotoCraft: gris pizarra, paneles redondeados y el azul de ArtCraft."));
    addScheme(tr("ArtCraft Pro (claro)"), Theme::Scheme::ArtCraftLight, tr("El claro de PhotoCraft."));
    addScheme(tr("Rust"), Theme::Scheme::Rust, tr("Oscuro y cálido, con el naranja óxido."));
    scheme->insertSeparator(scheme->count());
    addScheme(tr("Personalizado"), Theme::Scheme::Custom, tr("Colores, fondo del lienzo y diseño a tu gusto."));
    // Windows 7 Basic no es un tema aparte en la lista: es una opción de Windows 7 (y de su oscuro).
    const auto listedScheme = [](int id) {
        return id == int(Theme::Scheme::Windows7Basic)       ? int(Theme::Scheme::Windows7)
               : id == int(Theme::Scheme::Windows7BasicDark) ? int(Theme::Scheme::Windows7Dark)
                                                             : id;
    };
    // 1.3.1: los temas propios guardados (Mis temas de «Todos los temas…») también en la lista, debajo
    // del personalizado (antes solo había temas de Kaint y no se podían elegir desde aquí). Elegir uno
    // lo pasa al personalizado, como «Usar».
    static constexpr int kOwnTheme = -2;
    const int ownStart = scheme->count();
    auto fillOwn = [this, scheme, ownStart] {
        Q_UNUSED(this); // (en Android no se usa)
        while (scheme->count() > ownStart)
            scheme->removeItem(scheme->count() - 1);
        const QList<ThemeGalleryDialog::Own> own = ThemeGalleryDialog::loadOwn();
        if (own.isEmpty())
            return;
        scheme->insertSeparator(scheme->count());
        for (const ThemeGalleryDialog::Own& t : own) {
            scheme->addItem(t.name, kOwnTheme);
            scheme->setItemData(scheme->count() - 1, t.file, Qt::UserRole + 1);
            scheme->setItemData(scheme->count() - 1, tr("Tema propio (Mis temas)."), Qt::ToolTipRole);
        }
    };
    fillOwn();
    // El tema de ahora en la lista: con el personalizado, el tema propio que se eligió (si sigue igual).
    auto selectCurrent = [this, scheme, listedScheme] {
        int index = -1;
        const QString file = m_settings.colorScheme == int(Theme::Scheme::Custom) ? ThemeGalleryDialog::activeOwnFile() : QString();
        for (int i = 0; i < scheme->count() && !file.isEmpty(); ++i)
            if (scheme->itemData(i).toInt() == kOwnTheme && scheme->itemData(i, Qt::UserRole + 1).toString() == file)
                index = i;
        if (index < 0)
            index = scheme->findData(listedScheme(m_settings.colorScheme));
        scheme->setCurrentIndex(std::max(0, index));
    };
    selectCurrent();
    auto* customize = new QPushButton(tr("Personalizar…"), page.widget);
    customize->setToolTip(tr("Editar el tema personalizado."));
    // La lista tiene más temas de los que caben: la barra de desplazamiento siempre a la vista (sin
    // ella parecía que los de abajo no existían).
    scheme->setMaxVisibleItems(14);
    scheme->view()->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    auto* allThemes = new QPushButton(tr("Todos los temas…"), page.widget);
    allThemes->setToolTip(tr("Los temas de Kaint con una vista previa de cada uno, y tus temas guardados (usar, duplicar, "
                             "cambiar el nombre, borrar, importar y exportar)."));
    schemeRow->addWidget(new QLabel(tr("Tema:"), page.widget));
    schemeRow->addWidget(scheme);
    schemeRow->addWidget(customize);
    schemeRow->addWidget(allThemes);
    page.layout->addLayout(schemeRow);
    // Windows 7 Basic: el de Windows 7 (claro u oscuro) con el marco opaco, sin cristal.
    auto* win7Basic = new QCheckBox(tr("Windows 7 Basic (sin cristal)"), page.widget);
    win7Basic->setToolTip(tr("El tema básico de Windows 7: los mismos controles con el marco opaco, sin cristal."));
    win7Basic->setChecked(m_settings.colorScheme == int(Theme::Scheme::Windows7Basic)
                          || m_settings.colorScheme == int(Theme::Scheme::Windows7BasicDark));
    {
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(win7Basic);
        page.layout->addLayout(indent);
    }
    connect(win7Basic, &QCheckBox::toggled, this, [this](bool on) {
        const int s = m_settings.colorScheme;
        const bool dark = s == int(Theme::Scheme::Windows7Dark) || s == int(Theme::Scheme::Windows7BasicDark);
        const int want = on ? int(dark ? Theme::Scheme::Windows7BasicDark : Theme::Scheme::Windows7Basic)
                            : int(dark ? Theme::Scheme::Windows7Dark : Theme::Scheme::Windows7);
        if (want == s)
            return;
        m_settings.colorScheme = want;
        changed();
    });
    // Windows 7: «Habilitar transparencia», como en Windows 7 (solo con sus temas).
    auto* aeroGlass = new QCheckBox(tr("Habilitar transparencia"), page.widget);
    aeroGlass->setChecked(m_settings.aeroTransparency);
    aeroGlass->setToolTip(tr("Como en Windows 7: el cristal de los marcos de las ventanas deja ver lo que hay detrás. "
                             "Solo con los temas Windows 7."));
    {
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(aeroGlass);
        page.layout->addLayout(indent);
    }
    connect(aeroGlass, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.aeroTransparency = on;
        changed();
    });
    // Windows 7 y Vista: el cristal solo en el marco (como una ventana normal) o extendido por los menús.
    auto* extendedGlass = new QCheckBox(tr("Extender el cristal por la franja de los menús"), page.widget);
    extendedGlass->setChecked(m_settings.win7ExtendedGlass);
    extendedGlass->setToolTip(tr("Desactivado (lo de fábrica), el cristal solo está en el borde y la barra de título, como "
                                 "una ventana de Windows 7. Activado, sigue por la franja de los menús y de las imágenes."));
    {
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(extendedGlass);
        page.layout->addLayout(indent);
    }
    connect(extendedGlass, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.win7ExtendedGlass = on;
        changed();
    });
    // Windows 7: la forma de la X de las ventanas flotantes (Herramientas, Colores...).
    auto* panelCloseRow = new QWidget(page.widget);
    auto* panelClose = new QComboBox(panelCloseRow);
    {
        auto* l = new QHBoxLayout(panelCloseRow);
        l->setContentsMargins(20, 0, 0, 0);
        l->addWidget(new QLabel(tr("Botón de cerrar de las ventanas:"), panelCloseRow));
        l->addWidget(panelClose);
        l->addStretch();
        page.layout->addWidget(panelCloseRow);
    }
    panelClose->addItem(tr("Unido al borde de arriba"), 0);
    panelClose->setItemData(0, tr("El de Windows 7: cuelga del borde de arriba de la ventana, como el de cerrar de los diálogos."),
                            Qt::ToolTipRole);
    panelClose->addItem(tr("Rectángulo"), 1);
    panelClose->setItemData(1, tr("Un rectángulo suelto con la X, con las cuatro esquinas redondeadas."), Qt::ToolTipRole);
    panelClose->addItem(tr("Cuadrado"), 2);
    panelClose->setItemData(2, tr("Un cuadrado suelto con la X, como el de las ventanas de Paint.NET en Windows 7."), Qt::ToolTipRole);
    panelClose->setCurrentIndex(std::max(0, panelClose->findData(m_settings.win7PanelClose)));
    panelClose->setToolTip(tr("La X de las ventanas Herramientas, Historial, Capas y Colores con los temas Windows 7."));
    connect(panelClose, &QComboBox::activated, this, [this, panelClose](int i) {
        m_settings.win7PanelClose = panelClose->itemData(i).toInt();
        changed();
    });
    // Windows 7: el color de las ventanas, como «Color de ventana» de Windows 7 (sus colores o uno
    // propio). También el personalizado con el estilo de Windows 7 (salvo si en Personalizar… se
    // eligió un cristal propio, que manda).
    auto* glassRow = new QWidget(page.widget);
    auto* glassCombo = new QComboBox(glassRow);
    auto* glassColor = new ColorButton(glassRow);
    {
        auto* l = new QHBoxLayout(glassRow);
        l->setContentsMargins(20, 0, 0, 0);
        l->addWidget(new QLabel(tr("Color de las ventanas:"), glassRow));
        l->addWidget(glassCombo);
        l->addWidget(glassColor);
        l->addStretch();
        page.layout->addWidget(glassRow);
    }
    glassRow->setToolTip(tr("Como «Color de ventana» de Windows 7: el cristal de los marcos, la franja de los menús y las "
                            "cabeceras de las ventanas. Solo con los temas Windows 7."));
    auto swatch = [](const QColor& c) {
        QPixmap pm(14, 14);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setPen(QColor(0, 0, 0, 110));
        p.setBrush(c);
        p.drawRect(QRectF(0.5, 0.5, 13, 13));
        return QIcon(pm);
    };
    glassCombo->addItem(swatch(Theme::windows7().glass), tr("Predeterminado"), QColor());
    for (const Theme::Win7Color& c : Theme::win7Colors())
        glassCombo->addItem(swatch(QColor(c.rgb)), QCoreApplication::translate("Theme", c.name), QColor(c.rgb));
    glassCombo->addItem(tr("Personalizado"), QStringLiteral("custom"));
    {
        int index = 0;
        if (m_settings.win7Glass.isValid()) {
            index = glassCombo->count() - 1;
            for (int i = 1; i + 1 < glassCombo->count(); ++i)
                if (glassCombo->itemData(i).value<QColor>().rgb() == m_settings.win7Glass.rgb())
                    index = i;
        }
        glassCombo->setCurrentIndex(index);
    }
    glassColor->setColor(m_settings.win7Glass.isValid() ? m_settings.win7Glass : Theme::windows7().glass);
    glassColor->setVisible(glassCombo->currentIndex() == glassCombo->count() - 1);
    connect(glassCombo, &QComboBox::activated, this, [this, glassCombo, glassColor](int i) {
        const bool own = i == glassCombo->count() - 1;
        glassColor->setVisible(own);
        m_settings.win7Glass = own ? glassColor->color() : glassCombo->itemData(i).value<QColor>();
        changed();
    });
    connect(glassColor, &ColorButton::colorChanged, this, [this, glassColor] {
        m_settings.win7Glass = glassColor->color();
        changed();
    });
    // Windows 8: el color de las ventanas (el marco y la barra de título), como «Color y apariencia»
    // de Windows 8: sus colores (sin negro), los de la pantalla Inicio o uno propio (con negro).
    auto* win8Row = new QWidget(page.widget);
    auto* win8Combo = new QComboBox(win8Row);
    auto* win8Own = new ColorButton(win8Row);
    {
        auto* l = new QHBoxLayout(win8Row);
        l->setContentsMargins(20, 0, 0, 0);
        l->addWidget(new QLabel(tr("Color de las ventanas:"), win8Row));
        l->addWidget(win8Combo);
        l->addWidget(win8Own);
        l->addStretch();
        page.layout->addWidget(win8Row);
    }
    win8Row->setToolTip(tr("Como «Color y apariencia» de Windows 8: el marco y la barra de título de las ventanas. Solo con "
                           "los temas Windows 8."));
    win8Combo->addItem(swatch(Theme::defaultWin8Color()), tr("Predeterminado"), QColor());
    for (const Theme::Win7Color& c : Theme::win8WindowColors())
        win8Combo->addItem(swatch(QColor(c.rgb)), QCoreApplication::translate("Theme", c.name), QColor(c.rgb));
    win8Combo->insertSeparator(win8Combo->count());
    for (const Theme::Win7Color& c : Theme::win8StartColors())
        win8Combo->addItem(swatch(QColor(c.rgb)), QCoreApplication::translate("Theme", c.name), QColor(c.rgb));
    win8Combo->addItem(tr("Personalizado"), QStringLiteral("custom"));
    {
        int index = 0;
        if (m_settings.win8Color.isValid()) {
            index = win8Combo->count() - 1;
            for (int i = 1; i + 1 < win8Combo->count(); ++i)
                if (win8Combo->itemData(i).canConvert<QColor>() && win8Combo->itemData(i).value<QColor>().isValid()
                    && win8Combo->itemData(i).value<QColor>().rgb() == m_settings.win8Color.rgb())
                    index = i;
        }
        win8Combo->setCurrentIndex(index);
    }
    win8Own->setColor(m_settings.win8Color.isValid() ? m_settings.win8Color : Theme::defaultWin8Color());
    win8Own->setVisible(win8Combo->currentIndex() == win8Combo->count() - 1);
    connect(win8Combo, &QComboBox::activated, this, [this, win8Combo, win8Own](int i) {
        const bool own = i == win8Combo->count() - 1;
        win8Own->setVisible(own);
        m_settings.win8Color = own ? win8Own->color() : win8Combo->itemData(i).value<QColor>();
        changed();
    });
    connect(win8Own, &ColorButton::colorChanged, this, [this, win8Own] {
        m_settings.win8Color = win8Own->color();
        changed();
    });
    // Aero Lite: el tema oculto de Windows 8, como opción de sus temas (como Basic con los de Windows 7).
    // (1.3.2: ya no es el marco blanco; con un color de las ventanas elegido lo toma, si no, el celeste.)
    auto* aeroLite = new QCheckBox(tr("Aero Lite"), page.widget);
    aeroLite->setToolTip(tr("El tema Aero Lite de Windows 8: el marco y los botones planos, el título en negro, cerrar en rojo "
                            "apagado y los menús en gris claro. Solo con los temas Windows 8."));
    aeroLite->setChecked(m_settings.win8AeroLite);
    {
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(aeroLite);
        page.layout->addLayout(indent);
    }
    connect(aeroLite, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.win8AeroLite = on;
        changed();
    });
    auto syncWin8 = [this, win8Row, aeroLite] {
        const bool win8 = m_settings.colorScheme == int(Theme::Scheme::Windows8)
                          || m_settings.colorScheme == int(Theme::Scheme::Windows8Dark);
        win8Row->setVisible(win8);
        aeroLite->setVisible(win8);
    };
    syncWin8();
    connect(this, &SettingsDialog::settingsChanged, this, syncWin8);
    // macOS «Old» (1.3.2): como Aero Lite con los de Windows 8, una opción de los temas macOS.
    auto* macOld = new QCheckBox(tr("Old"), page.widget);
    macOld->setToolTip(tr("El aspecto de OS X Lion a Mavericks: la barra de título y la de herramientas en un degradado gris, "
                          "los botones de colores con brillo, los botones de Aqua y la barra de estado en degradado. Solo con "
                          "los temas macOS."));
    macOld->setChecked(m_settings.macOld);
    {
        auto* indent = new QHBoxLayout;
        indent->setContentsMargins(20, 0, 0, 0);
        indent->addWidget(macOld);
        page.layout->addLayout(indent);
    }
    connect(macOld, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.macOld = on;
        changed();
    });
    auto syncMac = [this, macOld] {
        macOld->setVisible(m_settings.colorScheme == int(Theme::Scheme::MacSierra)
                           || m_settings.colorScheme == int(Theme::Scheme::MacSierraDark));
    };
    syncMac();
    connect(this, &SettingsDialog::settingsChanged, this, syncMac);
    // Alto contraste (1.3.1): como Basic con los temas Windows 7, una opción de los temas Claro, Oscuro y
    // Seguir al sistema (los de Windows 10). Los cuatro temas de contraste de Windows 11 y uno propio, que
    // se edita en una ventana como la de Windows 10 («Editar…» parte de los colores del elegido).
    auto* contrastRowWidget = new QWidget(page.widget);
    FlowLayout* contrastRow = flowRow(contrastRowWidget);
    contrastRow->setContentsMargins(20, 0, 0, 0);
    auto* contrastOn = new QCheckBox(tr("Alto contraste"), contrastRowWidget);
    contrastOn->setToolTip(tr("Como los temas de contraste de Windows: el fondo liso, el texto y los bordes muy marcados y "
                              "lo elegido de un color bien distinto."));
    auto* contrastCombo = new QComboBox(contrastRowWidget);
    contrastCombo->setIconSize(QSize(36, 18));
    for (int v = 1; v <= Theme::kContrastCustom; ++v)
        contrastCombo->addItem(ContrastEditor::icon(v == Theme::kContrastCustom ? Theme::contrastFromList(m_settings.highContrastColors)
                                                                               : Theme::contrastColors(v)),
                               QCoreApplication::translate("Theme", Theme::contrastName(v)), v);
    contrastCombo->setCurrentIndex(std::max(0, contrastCombo->findData(m_settings.highContrast)));
    auto* contrastEdit = new QPushButton(tr("Editar…"), contrastRowWidget);
    contrastEdit->setToolTip(tr("Elegir los colores del alto contraste personalizado (texto, hipervínculos, texto deshabilitado, "
                                "texto seleccionado, botones y fondo), partiendo de los del elegido."));
    contrastRow->addWidget(contrastOn);
    contrastRow->addWidget(contrastCombo);
    contrastRow->addWidget(contrastEdit);
    page.layout->addWidget(contrastRowWidget);
    auto syncContrast = [this, contrastRowWidget, contrastOn, contrastCombo, contrastEdit] {
        contrastRowWidget->setVisible(Theme::contrastScheme(Theme::Scheme(m_settings.colorScheme)));
        const bool on = m_settings.highContrast > 0;
        const QSignalBlocker blockOn(contrastOn);
        contrastOn->setChecked(on);
        contrastCombo->setEnabled(on);
        contrastEdit->setEnabled(on);
        // (Apagado, la lista se queda con el último elegido.)
        if (on)
            contrastCombo->setCurrentIndex(std::max(0, contrastCombo->findData(m_settings.highContrast)));
        contrastCombo->setItemIcon(contrastCombo->count() - 1,
                                   ContrastEditor::icon(Theme::contrastFromList(m_settings.highContrastColors)));
    };
    syncContrast();
    connect(this, &SettingsDialog::settingsChanged, this, syncContrast);
    connect(contrastOn, &QCheckBox::toggled, this, [this, contrastCombo](bool on) {
        m_settings.highContrast = on ? contrastCombo->currentData().toInt() : 0;
        changed();
    });
    connect(contrastCombo, &QComboBox::activated, this, [this, contrastCombo](int i) {
        m_settings.highContrast = contrastCombo->itemData(i).toInt();
        changed();
    });
    connect(contrastEdit, &QPushButton::clicked, this, [this] {
        const int variant = m_settings.highContrast > 0 ? m_settings.highContrast : Theme::kContrastCustom;
        ContrastEditor editor(variant == Theme::kContrastCustom ? Theme::contrastFromList(m_settings.highContrastColors)
                                                                : Theme::contrastColors(variant),
                              this);
        if (editor.exec() != QDialog::Accepted)
            return;
        m_settings.highContrast = Theme::kContrastCustom;
        m_settings.highContrastColors.clear();
        for (const QColor& color : editor.colors())
            m_settings.highContrastColors.append(color);
        changed();
    });
    auto syncAeroGlass = [this, aeroGlass, panelCloseRow, glassRow, win7Basic, extendedGlass] {
        // (También el personalizado con el estilo de Windows 7.)
        const bool basic = m_settings.colorScheme == int(Theme::Scheme::Windows7Basic)
                           || m_settings.colorScheme == int(Theme::Scheme::Windows7BasicDark);
        const bool vista = m_settings.colorScheme == int(Theme::Scheme::WindowsVista)
                           || m_settings.colorScheme == int(Theme::Scheme::WindowsVistaDark);
        const bool win7 = basic || vista || m_settings.colorScheme == int(Theme::Scheme::Windows7)
                          || m_settings.colorScheme == int(Theme::Scheme::Windows7Dark)
                          || (m_settings.colorScheme == int(Theme::Scheme::Custom) && Theme::custom().win7 && !Theme::custom().classic);
        // El Basic no tiene cristal: sin «Habilitar transparencia».
        aeroGlass->setEnabled(win7 && !basic);
        aeroGlass->setVisible(win7 && !basic);
        // (El personalizado con el estilo de Windows 7 no tiene versión Basic.)
        win7Basic->setVisible(win7 && !vista && m_settings.colorScheme != int(Theme::Scheme::Custom));
        const QSignalBlocker block(win7Basic);
        win7Basic->setChecked(basic);
        panelCloseRow->setVisible(win7);
        // (También con Vista.)
        extendedGlass->setVisible(win7 && !basic);
        glassRow->setVisible(win7);
    };
    syncAeroGlass();
    connect(this, &SettingsDialog::settingsChanged, this, syncAeroGlass);
    // Al cambiar el estilo del personalizado (Personalizar…).
    connect(Theme::notifier(), &Theme::Notifier::changed, this, syncAeroGlass);

    mark(appearance, tr("Estilo y cursores"));
    // Aspecto: el de Kaint o la recreación de Paint.NET (solo lo visual).
    auto* lookRow = new QHBoxLayout;
    auto* look = new QComboBox(page.widget);
    look->addItem(QStringLiteral("Kaint"), 0);
    look->setItemData(0, tr("El aspecto propio de Kaint."), Qt::ToolTipRole);
    look->addItem(QStringLiteral("Paint.NET"), 1);
    look->setItemData(1, tr("Como Paint.NET 5: más compacto, con las ventanas sin borde y los botones y menús más juntos."),
                      Qt::ToolTipRole);
    look->setCurrentIndex(std::max(0, look->findData(m_settings.uiStyle)));
    look->setToolTip(tr("No se aplica con el tema KDE."));
    lookRow->addWidget(new QLabel(tr("Estilo de la interfaz:"), page.widget));
    lookRow->addWidget(look);
    lookRow->addStretch();
    page.layout->addLayout(lookRow);
    connect(look, &QComboBox::activated, this, [this, look](int i) {
        const int chosen = look->itemData(i).toInt();
        if (chosen == m_settings.uiStyle)
            return;
        m_settings.uiStyle = chosen;
        // La barra de título de Kaint se pone o se quita al abrir Kaint: se ofrece reiniciar si cambia.
        if (frameNeedsRestart(m_settings)
            && askRestart(tr("La barra de título de la ventana cambia al abrir Kaint. ¿Quieres reiniciarlo ahora?"),
                          tr("Kaint se cerrará y se abrirá de nuevo con el estilo elegido. Si hay cambios sin guardar, te lo "
                             "preguntará antes."),
                          tr("Cambiar el estilo ahora y la barra de título la próxima vez que se abra Kaint."))) {
            m_restartRequested = true;
            accept();
            return;
        }
        changed();
    });

    // Cursores: los iconos de Kaint o los de Paint.NET en pixel art.
    auto* cursorRow = new QHBoxLayout;
    auto* cursors = new QComboBox(page.widget);
    cursors->addItem(QStringLiteral("Kaint"), 0);
    cursors->setItemData(0, tr("Los iconos de las herramientas, a la medida del puntero del sistema."), Qt::ToolTipRole);
    cursors->addItem(QStringLiteral("Paint.NET"), 1);
    cursors->setItemData(1, tr("Los de Paint.NET, en pixel art: la cruz con el dibujo de la herramienta."), Qt::ToolTipRole);
    cursors->setCurrentIndex(std::max(0, cursors->findData(m_settings.cursorStyle)));
    cursorRow->addWidget(new QLabel(tr("Cursores:"), page.widget));
    cursorRow->addWidget(cursors);
    cursorRow->addStretch();
    page.layout->addLayout(cursorRow);
    connect(cursors, &QComboBox::activated, this, [this, cursors](int i) {
        m_settings.cursorStyle = cursors->itemData(i).toInt();
        changed();
    });

    FlowLayout* languageRow = flowRow(nullptr);
    auto* language = new QComboBox(page.widget);
    // Inglés, español y los idiomas personalizados instalados.
    auto fillLanguages = [language] {
        const QSignalBlocker block(language);
        language->clear();
        language->addItem(QStringLiteral("English"), QStringLiteral("en"));
        language->addItem(QStringLiteral("Español"), QStringLiteral("es"));
        // Traducido por Mildanner.
        language->addItem(QStringLiteral("Português (Brasil)"), QStringLiteral("pt_BR"));
        // Traducido por giallorosso84.
        language->addItem(QStringLiteral("Italiano"), QStringLiteral("it"));
        language->addItem(QStringLiteral("Русский"), QStringLiteral("ru"));
        for (const CustomLanguages::Language& l : CustomLanguages::list())
            language->addItem(l.name, QStringLiteral("custom:") + l.id);
    };
    fillLanguages();
    language->setCurrentIndex(std::max(0, language->findData(m_settings.language)));
    languageRow->addWidget(new QLabel(tr("Idioma:"), page.widget));
    languageRow->addWidget(language);
    // Idiomas personalizados: importar, crear, editar, exportar y quitar (CustomLanguages).
    auto* importLanguage = new QPushButton(tr("Importar…"), page.widget);
    importLanguage->setToolTip(tr("Importar un idioma personalizado (.kaintlang)"));
    auto* newLanguage = new QPushButton(tr("Nuevo…"), page.widget);
    newLanguage->setToolTip(tr("Crear un idioma personalizado"));
    auto* editLanguage = new QPushButton(tr("Editar…"), page.widget);
    editLanguage->setToolTip(tr("Editar el idioma personalizado elegido"));
    auto* exportLanguage = new QPushButton(tr("Exportar…"), page.widget);
    exportLanguage->setToolTip(tr("Guardar el idioma personalizado elegido en un archivo"));
    auto* removeLanguage = new QPushButton(tr("Quitar"), page.widget);
    removeLanguage->setToolTip(tr("Quitar el idioma personalizado elegido"));
    for (QPushButton* b : {importLanguage, newLanguage, editLanguage, exportLanguage, removeLanguage})
        languageRow->addWidget(b);
    mark(languageAndFont, tr("Idioma"));
    page.layout->addLayout(languageRow);
    page.layout->addWidget(wrapped(tr("En un idioma personalizado, lo que no esté traducido sale en inglés."), page.widget));
    auto chosenCustom = [language]() -> std::optional<CustomLanguages::Language> {
        const QString data = language->currentData().toString();
        return data.startsWith(QLatin1String("custom:")) ? CustomLanguages::find(data.mid(7)) : std::nullopt;
    };
    auto syncLanguageButtons = [chosenCustom, editLanguage, exportLanguage, removeLanguage] {
        const bool own = chosenCustom().has_value();
        editLanguage->setEnabled(own);
        exportLanguage->setEnabled(own);
        removeLanguage->setEnabled(own);
    };
    syncLanguageButtons();
    connect(language, &QComboBox::currentIndexChanged, this, syncLanguageButtons);
    // Tras crear o importar uno: se elige (y se ofrece reiniciar, como al cambiar de idioma).
    auto chooseLanguage = [language, fillLanguages](const QString& data) {
        fillLanguages();
        const int i = language->findData(data);
        if (i >= 0) {
            language->setCurrentIndex(i);
            emit language->activated(i);
        }
    };
    connect(importLanguage, &QPushButton::clicked, this, [this, chooseLanguage] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Importar un idioma"), QString(), tr("Idiomas de Kaint (*.kaintlang *.json)"));
        if (file.isEmpty())
            return;
        QFile f(file);
        QString error;
        std::optional<CustomLanguages::Language> lang;
        if (f.open(QIODevice::ReadOnly))
            lang = CustomLanguages::parse(f.read(32 * 1024 * 1024), &error);
        else
            error = f.errorString();
        if (!lang || !CustomLanguages::save(*lang, &error)) {
            QMessageBox::warning(this, tr("Importar un idioma"), tr("No se pudo importar el idioma: %1").arg(error));
            return;
        }
        chooseLanguage(QStringLiteral("custom:") + lang->id);
    });
    connect(newLanguage, &QPushButton::clicked, this, [this, chooseLanguage] {
        CustomLanguages::Language lang;
        lang.id = QStringLiteral("lang-") + QString::number(QDateTime::currentMSecsSinceEpoch(), 36);
        LanguageEditorDialog dlg(lang, this);
        if (dlg.exec() != QDialog::Accepted)
            return;
        QString error;
        if (!CustomLanguages::save(dlg.language(), &error)) {
            QMessageBox::warning(this, tr("Nuevo idioma"), error);
            return;
        }
        chooseLanguage(QStringLiteral("custom:") + lang.id);
    });
    connect(editLanguage, &QPushButton::clicked, this, [this, chosenCustom, fillLanguages, language] {
        const auto lang = chosenCustom();
        if (!lang)
            return;
        LanguageEditorDialog dlg(*lang, this);
        if (dlg.exec() != QDialog::Accepted)
            return;
        QString error;
        if (!CustomLanguages::save(dlg.language(), &error))
            QMessageBox::warning(this, tr("Editar el idioma"), error);
        const QString data = language->currentData().toString();
        fillLanguages();
        language->setCurrentIndex(std::max(0, language->findData(data)));
    });
    connect(exportLanguage, &QPushButton::clicked, this, [this, chosenCustom] {
        const auto lang = chosenCustom();
        if (!lang)
            return;
        const QString file = QFileDialog::getSaveFileName(this, tr("Exportar el idioma"), lang->name + QStringLiteral(".kaintlang"),
                                                          tr("Idiomas de Kaint (*.kaintlang)"));
        if (file.isEmpty())
            return;
        QSaveFile f(file);
        if (!f.open(QIODevice::WriteOnly) || f.write(CustomLanguages::serialize(*lang)) < 0 || !f.commit())
            QMessageBox::warning(this, tr("Exportar el idioma"), f.errorString());
    });
    connect(removeLanguage, &QPushButton::clicked, this, [this, chosenCustom, fillLanguages, language, syncLanguageButtons] {
        const auto lang = chosenCustom();
        if (!lang || QMessageBox::question(this, tr("Quitar el idioma"), tr("¿Quieres quitar el idioma «%1»?").arg(lang->name)) != QMessageBox::Yes)
            return;
        CustomLanguages::remove(lang->id);
        fillLanguages();
        language->setCurrentIndex(std::max(0, language->findData(m_settings.language)));
        syncLanguageButtons();
    });

    // Fuente de la interfaz: la del sistema (o la del tema) o cualquiera instalada, y su tamaño.
    FlowLayout* fontRow = flowRow(nullptr);
    auto* uiFont = new QComboBox(page.widget);
    uiFont->addItem(tr("La del sistema"), QString());
    for (const QString& family : QFontDatabase::families())
        if (!QFontDatabase::isPrivateFamily(family))
            uiFont->addItem(family, family);
    uiFont->setCurrentIndex(std::max(0, uiFont->findData(m_settings.uiFontFamily)));
    uiFont->setMaxVisibleItems(16);
    uiFont->setToolTip(tr("Letra de los menús, las ventanas y los diálogos. «La del sistema» usa la del escritorio "
                          "(o la del tema personalizado)."));
    auto* uiFontSize = new QSpinBox(page.widget);
    // El mínimo (5) es «Automático»: de ahí, la flecha pasa directamente a 6 puntos.
    uiFontSize->setRange(5, 24);
    uiFontSize->setSpecialValueText(tr("Automático"));
    uiFontSize->setValue(m_settings.uiFontSize < 6 ? 5 : m_settings.uiFontSize);
    uiFontSize->setToolTip(tr("Tamaño de la letra en puntos (Automático: el del sistema o del tema)."));
    fontRow->addWidget(new QLabel(tr("Fuente de la interfaz:"), page.widget));
    fontRow->addWidget(uiFont);
    fontRow->addWidget(withUnit(uiFontSize, tr("pt"), {}, page.widget));
    mark(languageAndFont, tr("Letra y tamaño"));
    page.layout->addLayout(fontRow);
    // Tamaño de la interfaz: todo Kaint (ventanas, menús, iconos, letra) más grande o más pequeño, como
    // el zum del navegador con Kaint.HTML. Qt lo toma al abrir el programa: se ofrece reiniciar.
    {
        auto* scaleRow = new QHBoxLayout;
        auto* scale = new QComboBox(page.widget);
        for (int percent : {67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300})
            scale->addItem(QStringLiteral("%1 %").arg(percent), percent);
        int index = scale->findData(m_settings.uiScale);
        if (index < 0) {
            scale->addItem(QStringLiteral("%1 %").arg(m_settings.uiScale), m_settings.uiScale);
            index = scale->count() - 1;
        }
        scale->setCurrentIndex(index);
        scale->setToolTip(tr("Agranda o achica toda la interfaz (ventanas, menús, iconos y letra), como el zum del navegador "
                             "en Kaint.HTML. Se aplica al abrir Kaint."));
        scaleRow->addWidget(new QLabel(tr("Tamaño de la interfaz:"), page.widget));
        scaleRow->addWidget(scale);
        scaleRow->addStretch();
        page.layout->addLayout(scaleRow);
        connect(scale, &QComboBox::activated, this, [this, scale](int i) {
            const int chosen = scale->itemData(i).toInt();
            if (chosen == m_settings.uiScale)
                return;
            m_settings.uiScale = chosen;
            changed();
            if (askRestart(tr("El tamaño de la interfaz cambia al abrir Kaint. ¿Quieres reiniciarlo ahora?"),
                           tr("Kaint se cerrará y se abrirá de nuevo con el tamaño elegido. Si hay cambios sin guardar, te lo "
                              "preguntará antes."),
                           tr("Usar el tamaño nuevo la próxima vez que se abra Kaint."))) {
                m_restartRequested = true;
                accept();
            }
        });
    }
    connect(uiFont, &QComboBox::activated, this, [this, uiFont](int i) {
        m_settings.uiFontFamily = uiFont->itemData(i).toString();
        changed();
    });
    connect(uiFontSize, &QSpinBox::valueChanged, this, [this](int v) {
        m_settings.uiFontSize = v < 6 ? 0 : v;
        changed();
    });

    // El programa: su nombre en la barra de título y el icono de las ventanas (Kaint o los propios).
    auto* programRowWidget = new QWidget(page.widget);
    auto* programRow = new QHBoxLayout(programRowWidget);
    programRow->setContentsMargins(0, 0, 0, 0);
    auto* programName = new QLineEdit(m_settings.programTitle, page.widget);
    programName->setPlaceholderText(QStringLiteral("Kaint"));
    programName->setMaxLength(60);
    programName->setToolTip(tr("El nombre que sale en la barra de título y en la barra de tareas («imagen.png - Kaint»)."));
    auto* programIcon = new QToolButton(page.widget);
    programIcon->setIconSize(QSize(24, 24));
    programIcon->setToolTip(tr("Elegir el icono de las ventanas (una imagen PNG, JPEG, ICO, SVG...)"));
    auto* programReset = new QPushButton(tr("Restablecer"), page.widget);
    programReset->setToolTip(tr("El nombre y el icono de Kaint."));
    auto syncProgram = [this, programIcon, programReset] {
        QIcon icon;
        if (!m_settings.programIcon.isEmpty())
            icon = QIcon(QPixmap(m_settings.programIcon));
        programIcon->setIcon(icon.isNull() ? Icons::kaint() : icon);
        programReset->setEnabled(!m_settings.programIcon.isEmpty() || !m_settings.programTitle.isEmpty());
    };
    syncProgram();
    connect(programName, &QLineEdit::textChanged, this, [this, syncProgram](const QString& text) {
        m_settings.programTitle = text.trimmed();
        syncProgram();
        changed();
    });
    connect(programIcon, &QToolButton::clicked, this, [this, syncProgram] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Icono del programa"), QString(),
                                                          tr("Imágenes (*.png *.jpg *.jpeg *.bmp *.ico *.svg *.webp *.gif)"));
        if (file.isEmpty())
            return;
        QImage image(file);
        if (image.isNull()) {
            QMessageBox::warning(this, tr("Icono del programa"), tr("No se pudo abrir «%1».").arg(QFileInfo(file).fileName()));
            return;
        }
        // Una copia cuadrada de 256 píxeles como mucho en la carpeta de Kaint (el original puede moverse).
        if (image.width() > 256 || image.height() > 256)
            image = image.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dir);
        const QString target = QDir(dir).filePath(QStringLiteral("program-icon.png"));
        if (!image.save(target, "PNG")) {
            QMessageBox::warning(this, tr("Icono del programa"), tr("No se pudo escribir «%1».").arg(QDir::toNativeSeparators(target)));
            return;
        }
        // (Otro nombre cada vez no hace falta: el icono se vuelve a leer al aplicar.)
        m_settings.programIcon = target;
        syncProgram();
        changed();
    });
    connect(programReset, &QPushButton::clicked, this, [this, programName, syncProgram] {
        m_settings.programIcon.clear();
        programName->setText(QString());
        syncProgram();
        changed();
    });
    programRow->addWidget(new QLabel(tr("Programa:"), page.widget));
    programRow->addWidget(programIcon);
    programRow->addWidget(programName, 1);
    programRow->addWidget(programReset);
    mark(program, tr("Programa"));
    page.layout->addWidget(programRowWidget);
    {
        auto* box = new QCheckBox(tr("Mostrar la versión junto al nombre en la barra de título"), page.widget);
        box->setToolTip(tr("«Kaint v%1». Solo con el nombre de Kaint (no con un nombre propio).").arg(QStringLiteral(KAINT_VERSION)));
        box->setChecked(m_settings.titleVersion);
        connect(box, &QCheckBox::toggled, this, [this](bool on) {
            m_settings.titleVersion = on;
            changed();
        });
        page.layout->addWidget(box);
    }

    // El color de la barra superior (y de las cabeceras de las ventanas), como el color de énfasis
    // en las barras de título de Windows. En Windows, con la barra de título de Kaint (sin ella, la
    // de Windows lleva su color de énfasis).
    auto* titleRowWidget = new QWidget(page.widget);
    FlowLayout* titleRow = flowRow(titleRowWidget);
    titleRow->setContentsMargins(0, 0, 0, 0);
    auto* titleMode = new QComboBox(page.widget);
    titleMode->addItem(tr("La del tema"), 0);
    titleMode->setItemData(0, tr("Como Paint.NET: negra con los temas oscuros y blanca con los claros y el Azul."), Qt::ToolTipRole);
    titleMode->addItem(tr("Color propio"), 2);
    titleMode->setItemData(1, tr("Como «Mostrar el color de énfasis en las barras de título» de Windows: la fila de los menús y "
                                 "las cabeceras de las ventanas llevan este color."),
                           Qt::ToolTipRole);
#ifdef Q_OS_WIN
    titleMode->addItem(tr("Color del sistema"), 3);
    titleMode->setItemData(2, tr("El color de énfasis de Windows (Configuración de Windows > Personalización > Colores)."),
                           Qt::ToolTipRole);
#endif
    titleMode->setCurrentIndex(std::max(0, titleMode->findData(m_settings.titleBarMode)));
    titleMode->setToolTip(tr("El color de la fila de los menús y de las cabeceras de las ventanas (los temas Windows 98, XP, 7 "
                             "y 8 y los de Linux tienen sus propias barras)."));
    auto* titleColor = new ColorButton(page.widget);
    titleColor->setColor(m_settings.titleBarColor.isValid() ? m_settings.titleBarColor : QColor(0, 0, 0));
    titleColor->setEnabled(m_settings.titleBarMode == 2);
    titleRow->addWidget(new QLabel(tr("Barra superior:"), page.widget));
    titleRow->addWidget(titleMode);
    titleRow->addWidget(titleColor);
    mark(program, tr("Colores"));
    page.layout->addWidget(titleRowWidget);
    auto applyTitle = [this, titleMode, titleColor] {
        m_settings.titleBarMode = titleMode->currentData().toInt();
        titleColor->setEnabled(m_settings.titleBarMode == 2);
        m_settings.titleBarColor = titleColor->color();
        changed();
    };
    connect(titleMode, &QComboBox::currentIndexChanged, this, applyTitle);
    connect(titleColor, &ColorButton::colorChanged, this, applyTitle);

    // El color de selección de los temas Claro y Oscuro (lo elegido en las ventanas, la barra
    // superior y las listas): uno para cada modo, así «Seguir al sistema» usa el que toque.
    auto* selectionRowWidget = new QWidget(page.widget);
    FlowLayout* selectionRow = flowRow(selectionRowWidget);
    selectionRow->setContentsMargins(0, 0, 0, 0);
    auto* ownSelection = new QCheckBox(tr("Color de selección propio:"), page.widget);
    ownSelection->setToolTip(tr("El fondo de lo elegido en las ventanas (Herramientas, Colores, Historial, Capas), en la barra "
                                "superior y en las listas, en lugar del azul. Uno para el tema claro y otro para el oscuro "
                                "(«Seguir al sistema» usa el del modo del escritorio)."));
    auto* lightSelection = new ColorButton(page.widget);
    lightSelection->setColor(m_settings.selectionColorLight.isValid() ? m_settings.selectionColorLight
                                                                      : Theme::defaultSelectionColor(false));
    lightSelection->setToolTip(tr("Con el tema claro"));
    auto* darkSelection = new ColorButton(page.widget);
    darkSelection->setColor(m_settings.selectionColorDark.isValid() ? m_settings.selectionColorDark
                                                                    : Theme::defaultSelectionColor(true));
    darkSelection->setToolTip(tr("Con el tema oscuro"));
    auto* resetSelection = new QPushButton(tr("Restablecer"), page.widget);
    resetSelection->setToolTip(tr("Volver al azul de siempre."));
    ownSelection->setChecked(m_settings.selectionColorLight.isValid() || m_settings.selectionColorDark.isValid());
    selectionRow->addWidget(ownSelection);
    selectionRow->addWidget(new QLabel(tr("Claro"), page.widget));
    selectionRow->addWidget(lightSelection);
    selectionRow->addWidget(new QLabel(tr("Oscuro"), page.widget));
    selectionRow->addWidget(darkSelection);
    selectionRow->addWidget(resetSelection);
    page.layout->addWidget(selectionRowWidget);
    auto applySelection = [this, ownSelection, lightSelection, darkSelection, resetSelection] {
        const bool on = ownSelection->isChecked();
        lightSelection->setEnabled(on);
        darkSelection->setEnabled(on);
        resetSelection->setEnabled(on);
        m_settings.selectionColorLight = on ? lightSelection->color() : QColor();
        m_settings.selectionColorDark = on ? darkSelection->color() : QColor();
        changed();
    };
    lightSelection->setEnabled(ownSelection->isChecked());
    darkSelection->setEnabled(ownSelection->isChecked());
    resetSelection->setEnabled(ownSelection->isChecked());
    connect(ownSelection, &QCheckBox::toggled, this, applySelection);
    connect(lightSelection, &ColorButton::colorChanged, this, applySelection);
    connect(darkSelection, &ColorButton::colorChanged, this, applySelection);
    connect(resetSelection, &QPushButton::clicked, this, [lightSelection, darkSelection, ownSelection] {
        lightSelection->setColor(Theme::defaultSelectionColor(false));
        darkSelection->setColor(Theme::defaultSelectionColor(true));
        ownSelection->setChecked(false);
    });
    // Solo con los temas Claro, Oscuro y Seguir al sistema (con el alto contraste no se usa).
    auto syncSelectionRow = [this, selectionRowWidget] {
        const auto scheme = Theme::Scheme(m_settings.colorScheme);
        selectionRowWidget->setVisible(scheme == Theme::Scheme::System || scheme == Theme::Scheme::Light
                                       || scheme == Theme::Scheme::Dark);
        selectionRowWidget->setEnabled(m_settings.highContrast == 0);
    };
    syncSelectionRow();
    connect(this, &SettingsDialog::settingsChanged, this, syncSelectionRow);


    // Paquete de iconos (como en paint.js; se administran en su página).
    FlowLayout* packRow = flowRow(nullptr);
    m_iconPackChoice = new QComboBox(page.widget);
    auto* managePacks = new QPushButton(tr("Administrar…"), page.widget);
    managePacks->setToolTip(tr("Añadir o quitar paquetes de iconos."));
    packRow->addWidget(new QLabel(tr("Paquete de iconos:"), page.widget));
    packRow->addWidget(m_iconPackChoice);
    packRow->addWidget(managePacks);
    mark(program, tr("Iconos"));
    page.layout->addLayout(packRow);
    connect(m_iconPackChoice, &QComboBox::activated, this, [this](int i) {
        IconPacks::activate(m_iconPackChoice->itemData(i).toString());
        refreshIconPacks();
    });
    connect(managePacks, &QPushButton::clicked, this, [this] { showPage(Page::IconPacks); });

    // Barra de título: la de Kaint (con los botones como los de Windows 11, 10, 7, XP o 98 o los de
    // macOS, a la derecha o a la izquierda) o la del sistema (la de Windows o, en Linux, la del
    // escritorio: en KDE, la de Plasma). Con el estilo Paint.NET, además, la recreación de Windows 10
    // u 11 (esquinas redondeadas en modo ventana). Por defecto, la de Kaint en Linux y la del
    // sistema en Windows.
    mark(titleBar, tr("Barra de título"));
    auto* customFrame = new QCheckBox(tr("Usar la barra de título y el marco de ventana de Kaint"), page.widget);
    customFrame->setChecked(m_settings.customFrame);
#ifdef Q_OS_WIN
    customFrame->setToolTip(tr("Las ventanas llevan la barra de título de Kaint, con los botones elegidos. Si se desactiva, "
                               "llevan la de Windows."));
#else
    customFrame->setToolTip(tr("Las ventanas llevan la barra de título de Kaint, con los botones elegidos. Si se desactiva, "
                               "llevan la del escritorio (en KDE, la de Plasma)."));
#endif
    page.layout->addWidget(customFrame);
    auto* titleForm = new QFormLayout;
    titleForm->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    auto* buttonsStyle = new QComboBox(page.widget);
    const struct { int id; QString name; QString tip; } styles[] = {
        {6, tr("Automáticos (los del tema)"), tr("Los del tema: de cristal con Windows 7, planos con Windows 8, los azules de "
                                                 "Luna con Windows XP, en relieve con Windows 98, redondos con los de Linux y, "
                                                 "con los demás (Claro, Oscuro, Azul...), los de Windows 10.")},
        {1, QStringLiteral("Windows 11"), tr("Finos, con el cuadrado de maximizar redondeado.")},
        {0, QStringLiteral("Windows 10"), tr("Los de siempre de Paint.NET: 46 píxeles de ancho y cerrar en rojo.")},
        {2, QStringLiteral("macOS"), tr("Los tres círculos de colores (cerrar, minimizar y zoom).")},
        {3, QStringLiteral("Windows 7"), tr("De cristal, colgando del borde de arriba, con cerrar en rojo.")},
        {4, QStringLiteral("Windows XP"), tr("Los azules de Luna con las esquinas redondeadas y cerrar en naranja.")},
        {5, QStringLiteral("Windows 98"), tr("Grises en relieve.")},
        {7, QStringLiteral("Windows 8"), tr("Planos, con cerrar rojo y ancho colgando del borde de arriba.")},
        {8, tr("GNOME"), tr("Círculos grises, como los de GNOME, Ubuntu, Mint y elementary.")},
        {9, QStringLiteral("CachyOS"), tr("Finos y sin fondo, como los de CachyOS: flechas para minimizar y maximizar y una cruz.")},
    };
    for (const auto& st : styles) {
        buttonsStyle->addItem(st.name, st.id);
        buttonsStyle->setItemData(buttonsStyle->count() - 1, st.tip, Qt::ToolTipRole);
    }
    buttonsStyle->setCurrentIndex(std::max(0, buttonsStyle->findData(m_settings.titleButtons)));
    buttonsStyle->setToolTip(tr("Los botones de cerrar, maximizar o restaurar y minimizar. «Automáticos» usa los del tema "
                                "(Windows 7, XP o 98); los demás se ven igual con cualquier tema."));
    auto* buttonsSide = new QComboBox(page.widget);
    buttonsSide->addItem(tr("A la derecha"), false);
    buttonsSide->addItem(tr("A la izquierda"), true);
    buttonsSide->setCurrentIndex(m_settings.titleButtonsLeft ? 1 : 0);
    auto* recreation = new QComboBox(page.widget);
    recreation->addItem(tr("Rectos"), 10);
    recreation->setItemData(0, tr("Ventanas con las esquinas rectas."), Qt::ToolTipRole);
    recreation->addItem(tr("Redondeados"), 11);
    recreation->setItemData(1, tr("Ventanas con las esquinas algo redondeadas en modo ventana (los temas de Windows 7 las "
                                  "traen por defecto)."),
                            Qt::ToolTipRole);
    recreation->setCurrentIndex(m_settings.windowsVersion == 11 ? 1 : 0);
    titleForm->addRow(tr("Botones de la barra de título:"), buttonsStyle);
    titleForm->addRow(tr("Posición de los botones:"), buttonsSide);
    auto* titleAlign = new QComboBox(page.widget);
    titleAlign->addItem(tr("A la izquierda"), 0);
    titleAlign->addItem(tr("En el centro"), 1);
    titleAlign->addItem(tr("A la derecha"), 2);
    titleAlign->setObjectName(QStringLiteral("titlePosition"));
    titleAlign->setCurrentIndex(m_settings.titlePosition());
    titleAlign->setToolTip(tr("Dónde van el icono y el nombre de Kaint en la barra de título. Cada tema guarda la suya: "
                              "Aero Lite los lleva en el centro y los demás, a la izquierda, hasta que elijas otra."));
    titleForm->addRow(tr("Posición del icono y el nombre (en este tema):"), titleAlign);
    connect(titleAlign, &QComboBox::activated, this, [this, titleAlign](int i) {
        m_settings.setTitlePosition(titleAlign->itemData(i).toInt());
        changed();
    });
    // Al cambiar de tema (o marcar Aero Lite u «Old»), la del tema nuevo.
    connect(this, &SettingsDialog::settingsChanged, titleAlign,
            [this, titleAlign] { titleAlign->setCurrentIndex(m_settings.titlePosition()); });
    // Con el título en el centro, qué hace cuando las miniaturas de las imágenes abiertas llegan a él.
    auto* titleOverlap = new QComboBox(page.widget);
    titleOverlap->setObjectName(QStringLiteral("titleOverlap"));
    titleOverlap->addItem(tr("Se aparta a la derecha"), 0);
    titleOverlap->addItem(tr("Queda detrás de las miniaturas"), 1);
    titleOverlap->addItem(tr("Queda encima de las miniaturas"), 2);
    titleOverlap->setCurrentIndex(m_settings.titleOverlap);
    titleOverlap->setToolTip(tr("Con el icono y el nombre en el centro: qué hacen cuando las miniaturas de las imágenes abiertas llegan "
                                "hasta ellos. Si queda encima, las X de cerrar las imágenes siguen a la vista."));
    titleForm->addRow(tr("Si las miniaturas llegan al centro:"), titleOverlap);
    connect(titleOverlap, &QComboBox::activated, this, [this](int i) {
        m_settings.titleOverlap = i;
        changed();
    });
    auto syncOverlap = [this, titleForm, titleOverlap] { titleForm->setRowVisible(titleOverlap, m_settings.titlePosition() == 1); };
    syncOverlap();
    connect(this, &SettingsDialog::settingsChanged, titleOverlap, syncOverlap);
    page.layout->addLayout(titleForm);
    mark(titleBar, tr("Ventanas"));
    auto* panelForm = new QFormLayout;
    panelForm->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    panelForm->addRow(tr("Bordes:"), recreation);
    // El grosor del borde de las ventanas flotantes (con los bordes redondeados, también con el
    // aspecto de Paint.NET).
    auto* panelBorder = new QSpinBox(page.widget);
    panelBorder->setRange(1, 12);
    panelBorder->setValue(m_settings.panelBorder);
    QWidget* borderField = withUnit(panelBorder, tr("px"), {}, page.widget);
    panelForm->addRow(tr("Grosor del borde de las ventanas:"), borderField);
    page.layout->addLayout(panelForm);
    check(tr("Acoplar las ventanas a los bordes y a las demás ventanas al moverlas"), &AppSettings::snapPanels,
          tr("Al soltar una ventana cerca de un borde del área de trabajo o de otra ventana, se coloca junto a él."));
    // Poner o quitar la barra de Kaint pide reiniciar (los bordes, no: cambian al momento). Si se
    // dice que no, todo vuelve a como estaba (la casilla, los botones de antes y su recreación).
    auto applyTitleChange = [this, customFrame, buttonsStyle, recreation](const AppSettings& before) {
        if (frameNeedsRestart(m_settings)) {
            if (!askRestart(tr("La barra de título de la ventana cambia al abrir Kaint. ¿Quieres reiniciarlo ahora?"),
                            tr("Kaint se cerrará y se abrirá de nuevo con la barra de título elegida. Si hay cambios sin "
                               "guardar, te lo preguntará antes."),
                            tr("Dejar la barra de título como estaba."))) {
                m_settings.customFrame = before.customFrame;
                m_settings.titleButtons = before.titleButtons;
                m_settings.windowsVersion = before.windowsVersion;
                const QSignalBlocker block(customFrame);
                customFrame->setChecked(m_settings.customFrame);
                buttonsStyle->setCurrentIndex(std::max(0, buttonsStyle->findData(m_settings.titleButtons)));
                recreation->setCurrentIndex(m_settings.windowsVersion == 11 ? 1 : 0);
                emit settingsChanged(m_settings);
                return;
            }
            m_restartRequested = true;
            changed();
            accept();
            return;
        }
        changed();
    };
    connect(customFrame, &QCheckBox::toggled, this, [this, applyTitleChange](bool on) {
        const AppSettings before = m_settings;
        m_settings.customFrame = on;
        applyTitleChange(before);
    });
    connect(buttonsStyle, &QComboBox::activated, this, [this, buttonsStyle, applyTitleChange](int i) {
        const AppSettings before = m_settings;
        m_settings.titleButtons = buttonsStyle->itemData(i).toInt();
        applyTitleChange(before);
    });
    connect(buttonsSide, &QComboBox::activated, this, [this, buttonsSide](int i) {
        m_settings.titleButtonsLeft = buttonsSide->itemData(i).toBool();
        changed();
    });
    connect(recreation, &QComboBox::activated, this, [this, recreation, applyTitleChange](int i) {
        const int version = recreation->itemData(i).toInt();
        if (version == m_settings.windowsVersion)
            return;
        const AppSettings before = m_settings;
        // (Solo las esquinas: los botones son los que estén elegidos.)
        m_settings.windowsVersion = version;
        applyTitleChange(before);
    });
    // Los botones, su posición y la recreación solo con la barra de Kaint (y la recreación, con el
    // estilo Paint.NET); con el tema KDE, siempre la barra del escritorio.
    auto syncTitle = [this, titleForm, panelForm, customFrame, recreation, buttonsSide, buttonsStyle] {
        const bool kde = m_settings.colorScheme == int(Theme::Scheme::Kde);
        const bool own = m_settings.customFrame && !kde;
        customFrame->setEnabled(!kde);
        if (kde)
            customFrame->setToolTip(tr("Con el tema KDE, las ventanas llevan la barra de título de Plasma."));
        // (Los bordes valen también para las ventanas flotantes, aunque la barra sea la del sistema.)
        recreation->setEnabled(!kde);
        recreation->setCurrentIndex(m_settings.windowsVersion == 11 ? 1 : 0);
        buttonsSide->setEnabled(own);
        buttonsStyle->setEnabled(own);
        buttonsStyle->setCurrentIndex(std::max(0, buttonsStyle->findData(m_settings.titleButtons)));
        if (QWidget* label = panelForm->labelForField(recreation))
            label->setEnabled(!kde);
        for (QWidget* field : {static_cast<QWidget*>(buttonsSide), static_cast<QWidget*>(buttonsStyle)})
            if (QWidget* label = titleForm->labelForField(field))
                label->setEnabled(own);
    };
    syncTitle();
    connect(this, &SettingsDialog::settingsChanged, this, syncTitle);
#ifdef Q_OS_WIN
    // En Windows, el color propio va con la barra de título de Kaint.
    auto syncTitleColor = [this, titleRowWidget] {
        const bool own = m_settings.customFrame && m_settings.colorScheme != int(Theme::Scheme::Kde);
        titleRowWidget->setEnabled(own);
        titleRowWidget->setToolTip(own ? QString() : tr("Se desbloquea con la barra de título de Kaint."));
    };
    syncTitleColor();
    connect(this, &SettingsDialog::settingsChanged, this, syncTitleColor);
    connect(customFrame, &QCheckBox::toggled, this, syncTitleColor);
#else
    Q_UNUSED(titleRowWidget);
#endif
    // Con el estilo de Paint.NET las ventanas no tienen borde y llevan su propia cabecera: el
    // estilo y el borde no se usan y se ven desactivados (con su etiqueta). El estilo de la
    // interfaz, a su vez, no se aplica con el tema KDE.
    auto updateCompatibility = [this, panelForm, borderField, look] {
        // Con el estilo Paint.NET las ventanas no llevan borde, salvo con los bordes redondeados.
        const bool paintNet = m_settings.uiStyle == 1 && m_settings.colorScheme != int(Theme::Scheme::Kde);
        const bool off = paintNet && !m_settings.roundedWindows();
        const QString why = tr("Con el estilo de interfaz Paint.NET, las ventanas solo llevan borde con «Bordes: Redondeados».");
        borderField->setEnabled(!off);
        borderField->setToolTip(off ? why : tr("Grosor del borde de las ventanas Herramientas, Historial, Capas y Colores."));
        if (QWidget* label = panelForm->labelForField(borderField))
            label->setEnabled(!off);
        look->setEnabled(m_settings.colorScheme != int(Theme::Scheme::Kde));
    };
    updateCompatibility();
    connect(look, &QComboBox::activated, this, updateCompatibility);
    connect(this, &SettingsDialog::settingsChanged, this, updateCompatibility);
    connect(panelBorder, &QSpinBox::valueChanged, this, [this](int v) {
        m_settings.panelBorder = v;
        changed();
    });

    // Entrar en el tema KDE o salir de él, y cambiar el idioma, reinicia Kaint: se pregunta antes
    // y, si no se acepta, se queda como estaba.
    auto chooseScheme = [this, scheme, listedScheme, selectCurrent](int i) {
        Q_UNUSED(scheme); // (en Android no se usan)
        Q_UNUSED(listedScheme);
        // Con Windows 7 Basic marcado, pasar entre Windows 7 y su oscuro sigue siendo Basic.
        const bool basicNow = m_settings.colorScheme == int(Theme::Scheme::Windows7Basic)
                              || m_settings.colorScheme == int(Theme::Scheme::Windows7BasicDark);
        if (basicNow && i == int(Theme::Scheme::Windows7))
            i = int(Theme::Scheme::Windows7Basic);
        else if (basicNow && i == int(Theme::Scheme::Windows7Dark))
            i = int(Theme::Scheme::Windows7BasicDark);
        if (i == m_settings.colorScheme)
            return true;
        if (Theme::needsRestart(Theme::Scheme(i))) {
            const QString question = i == int(Theme::Scheme::Kde)
                                         ? tr("El tema KDE usa la integración de Plasma, que solo se carga al abrir "
                                              "Kaint. ¿Quieres reiniciar Kaint ahora?")
                                         : tr("Para salir del tema KDE hay que reiniciar Kaint. ¿Quieres reiniciarlo "
                                              "ahora?");
            if (askRestart(question, tr("Kaint se cerrará y se abrirá de nuevo con el tema elegido. Si hay cambios sin "
                                        "guardar, te lo preguntará antes."),
                           tr("Seguir con el tema actual."))) {
                m_settings.colorScheme = i;
                m_restartRequested = true;
                accept();
            } else {
                selectCurrent();
            }
            return false;
        }
        // Los temas de Windows 7 traen los bordes redondeados (se pueden volver a poner rectos).
        const auto isWin7 = [](int s) {
            return s == int(Theme::Scheme::Windows7) || s == int(Theme::Scheme::Windows7Dark) || s == int(Theme::Scheme::WindowsVista)
                || s == int(Theme::Scheme::WindowsVistaDark);
        };
        if (isWin7(i) && !isWin7(m_settings.colorScheme))
            m_settings.windowsVersion = 11;
        m_settings.colorScheme = i;
        selectCurrent();
        changed();
        return true;
    };
    connect(scheme, &QComboBox::activated, this, [this, scheme, chooseScheme, fillOwn, selectCurrent](int index) {
        if (scheme->itemData(index).toInt() != kOwnTheme) {
            chooseScheme(scheme->itemData(index).toInt());
            return;
        }
        // Un tema propio: pasa al personalizado (ya aplicado si el personalizado era el activo).
        if (!ThemeGalleryDialog::useOwnFile(scheme->itemData(index, Qt::UserRole + 1).toString())) {
            fillOwn();
            selectCurrent();
            return;
        }
        if (m_settings.colorScheme == int(Theme::Scheme::Custom))
            changed();
        else
            chooseScheme(int(Theme::Scheme::Custom));
        selectCurrent();
    });
    connect(customize, &QPushButton::clicked, this, [this, chooseScheme, selectCurrent] {
        if (!chooseScheme(int(Theme::Scheme::Custom)))
            return;
        ThemeDialog dlg(this);
        // Con colores propios, el personalizado deja de ser el tema guardado que se eligió.
        if (execWithoutDimming(dlg) == QDialog::Accepted) {
            ThemeGalleryDialog::setActiveOwnFile({});
            selectCurrent();
        }
    });
    connect(allThemes, &QPushButton::clicked, this, [this, chooseScheme, fillOwn, selectCurrent] {
        ThemeGalleryDialog dlg(m_settings.colorScheme, this);
        const int result = dlg.exec();
        // (Se pudieron guardar, borrar o importar temas propios.)
        fillOwn();
        if (result != QDialog::Accepted || dlg.chosenScheme() < 0) {
            selectCurrent();
            return;
        }
        // Un tema propio ya está en el personalizado: si era el activo, se vuelve a aplicar.
        if (dlg.chosenScheme() == int(Theme::Scheme::Custom) && m_settings.colorScheme == int(Theme::Scheme::Custom))
            changed();
        chooseScheme(dlg.chosenScheme());
        selectCurrent();
    });
    connect(language, &QComboBox::activated, this, [this, language](int i) {
        const QString chosen = language->itemData(i).toString();
        if (chosen == m_settings.language)
            return;
        if (askRestart(tr("El idioma se cambia al abrir Kaint. ¿Quieres reiniciarlo ahora?"),
                       tr("Kaint se cerrará y se abrirá de nuevo en el idioma elegido. Si hay cambios sin guardar, te "
                          "lo preguntará antes."),
                       tr("Seguir con el idioma actual."))) {
            m_settings.language = chosen;
            m_restartRequested = true;
            accept();
        } else {
            language->setCurrentIndex(language->findData(m_settings.language));
        }
    });

    mark(startAndClose, tr("Al iniciar"), true);
    check(tr("Volver a abrir las imágenes de la última sesión"), &AppSettings::reopenLast);

    // GIF animados: como capas de una imagen (se vuelve a guardar como GIF) o un fotograma por imagen.
    FlowLayout* gifRow = flowRow(nullptr);
    auto* gifOpen = new QComboBox(page.widget);
    gifOpen->addItem(tr("Preguntar"), 0);
    gifOpen->addItem(tr("Como capas"), 1);
    gifOpen->setItemData(1, tr("Cada fotograma es una capa de una sola imagen (se vuelve a guardar como GIF tal cual)."),
                         Qt::ToolTipRole);
    gifOpen->addItem(tr("Como imágenes"), 2);
    gifOpen->setItemData(2, tr("Cada fotograma se abre como una imagen aparte."), Qt::ToolTipRole);
    gifOpen->addItem(tr("Como una sola imagen"), 3);
    gifOpen->setItemData(3, tr("Solo el primer fotograma, como una imagen normal."), Qt::ToolTipRole);
    gifOpen->addItem(tr("Elegir los fotogramas"), 4);
    gifOpen->setItemData(4, tr("Cada vez, elegir qué fotogramas abrir y cómo."), Qt::ToolTipRole);
    gifOpen->setCurrentIndex(std::max(0, gifOpen->findData(m_settings.gifOpenMode)));
    gifRow->addWidget(new QLabel(tr("Al abrir un GIF animado:"), page.widget));
    gifRow->addWidget(gifOpen);
    page.layout->addLayout(gifRow);
    connect(gifOpen, &QComboBox::activated, this, [this, gifOpen](int i) {
        m_settings.gifOpenMode = gifOpen->itemData(i).toInt();
        changed();
    });

    mark(startAndClose, tr("Al cerrar"), true);
    check(tr("Preguntar una sola vez por todas las imágenes sin guardar"), &AppSettings::askOnceOnClose,
          tr("Como en Paint.NET: «No guardar» descarta todas a la vez. Desactivado, se pregunta imagen por imagen."));

    // Copias de recuperación por si Kaint se cierra de golpe.
    mark(startAndClose, tr("Recuperación"), true);
    FlowLayout* autosaveRow = flowRow(nullptr);
    auto* autosave = new QSpinBox(page.widget);
    autosave->setRange(0, 120);
    autosave->setValue(m_settings.autosaveMinutes);
    autosaveRow->addWidget(new QLabel(tr("Guardar una copia de recuperación de las imágenes sin guardar cada:"), page.widget));
    autosaveRow->addWidget(withUnit(autosave, tr("min"), tr("(0: nunca)"), page.widget));
    page.layout->addLayout(autosaveRow);
    connect(autosave, &QSpinBox::valueChanged, this, [this](int v) {
        m_settings.autosaveMinutes = v;
        changed();
    });
    auto* sectioned = new SectionedPage(page, sections, marks, this);
    m_showSection = [sectioned](int index) { sectioned->showSection(index); };
    return sectioned;
}

QWidget* SettingsDialog::createCanvasPage()
{
    PageBox page = makePage(this);
    auto* shadow = new QCheckBox(tr("Proyectar una sombra bajo el lienzo"), page.widget);
    shadow->setChecked(m_settings.dropShadow);
    connect(shadow, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.dropShadow = on;
        changed();
    });
    page.layout->addWidget(shadow);

    // Color del borde del lienzo (el fondo alrededor de la imagen), como en Paint.NET: la casilla
    // activa el selector de color, que se ve en gris mientras está desactivado. Se guarda uno para
    // los temas claros y otro para los oscuros: aquí se edita el del tema actual.
    QColor AppSettings::*field = Theme::isDark() ? &AppSettings::canvasBorderDark : &AppSettings::canvasBorderLight;
    const QColor themeBorder = Theme::active().workspace;
    auto* custom = new QCheckBox(tr("Usar un color personalizado para el borde del lienzo"), page.widget);
    custom->setChecked((m_settings.*field).isValid());
    page.layout->addWidget(custom);

    auto* picker = new QWidget(page.widget);
    picker->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* pickerRow = new QHBoxLayout(picker);
    // El selector, centrado en la página (con un margen a cada lado, no pegado a la izquierda).
    pickerRow->setContentsMargins(0, 0, 0, 4);
    pickerRow->addStretch();
    auto* swatch = new ColorButton(picker);
    swatch->setFixedSize(26, 26);
    swatch->setToolTip(tr("Elegir el color con más opciones"));
    auto* wheel = new ColorWheel(picker);
    wheel->setClockwise(true);
    wheel->setFixedSize(112, 112);
    auto* saturation = new ColorSlider(ColorSlider::Saturation, Qt::Vertical, picker);
    saturation->setFixedSize(16, 112);
    saturation->setToolTip(tr("Saturación"));
    auto* value = new ColorSlider(ColorSlider::Value, Qt::Vertical, picker);
    value->setFixedSize(16, 112);
    value->setToolTip(tr("Brillo"));
    auto* channels = new QGridLayout;
    channels->setVerticalSpacing(2);
    QList<QSpinBox*> spins;
    const QStringList names{tr("R:"), tr("V:"), tr("A:")};
    for (int i = 0; i < 3; ++i) {
        auto* spin = new QSpinBox(picker);
        spin->setRange(0, 255);
        spin->setAlignment(Qt::AlignRight);
        channels->addWidget(new QLabel(names.at(i), picker), i, 0);
        channels->addWidget(spin, i, 1);
        spins << spin;
    }
    auto* resetBorder = new QToolButton(picker);
    resetBorder->setIcon(Icons::theme({"edit-reset", "edit-undo"}));
    resetBorder->setToolTip(tr("Restablecer"));
    channels->addWidget(resetBorder, 3, 1, Qt::AlignLeft);
    pickerRow->addWidget(swatch, 0, Qt::AlignTop);
    pickerRow->addWidget(wheel, 0, Qt::AlignTop);
    pickerRow->addWidget(saturation, 0, Qt::AlignTop);
    pickerRow->addWidget(value, 0, Qt::AlignTop);
    pickerRow->addSpacing(12);
    pickerRow->addLayout(channels);
    pickerRow->addStretch();
    page.layout->addWidget(picker);

    auto border = std::make_shared<QColor>((m_settings.*field).isValid() ? m_settings.*field : themeBorder);
    auto show = [=] {
        const QColor c = *border;
        wheel->setColor(c);
        saturation->setColor(c);
        value->setColor(c);
        {
            const QSignalBlocker b(swatch);
            swatch->setColor(c);
        }
        const int rgb[3] = {c.red(), c.green(), c.blue()};
        for (int i = 0; i < 3; ++i) {
            const QSignalBlocker b(spins.at(i));
            spins.at(i)->setValue(rgb[i]);
        }
    };
    auto store = [this, custom, picker, field, border] {
        picker->setEnabled(custom->isChecked());
        m_settings.*field = custom->isChecked() ? *border : QColor();
        changed();
    };
    auto setBorder = [border, show, store](const QColor& c) {
        QColor opaque = c.toRgb();
        opaque.setAlpha(255);
        *border = opaque;
        show();
        store();
    };
    show();
    picker->setEnabled(custom->isChecked());
    connect(custom, &QCheckBox::toggled, this, store);
    connect(swatch, &ColorButton::colorChanged, this, setBorder);
    connect(wheel, &ColorWheel::colorPicked, this, [setBorder](const QColor& c, Qt::MouseButton) { setBorder(c); });
    connect(saturation, &ColorSlider::valueChanged, this, [border, setBorder](int v) {
        setBorder(QColor::fromHsv(std::max(0, border->hsvHue()), v * 255 / 100, border->value()));
    });
    connect(value, &ColorSlider::valueChanged, this, [border, setBorder](int v) {
        setBorder(QColor::fromHsv(std::max(0, border->hsvHue()), border->hsvSaturation(), v * 255 / 100));
    });
    for (int i = 0; i < 3; ++i)
        connect(spins.at(i), &QSpinBox::valueChanged, this, [border, setBorder, i](int v) {
            QColor c = *border;
            i == 0 ? c.setRed(v) : i == 1 ? c.setGreen(v) : c.setBlue(v);
            setBorder(c);
        });
    connect(resetBorder, &QToolButton::clicked, this, [setBorder, themeBorder] { setBorder(themeBorder); });

    // Brillo del tablero de transparencia (0..1 como en Paint.NET).
    page.layout->addWidget(new QLabel(tr("Brillo de tablero de ajedrez de transparencia"), page.widget));
    auto* row = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal, page.widget);
    slider->setRange(25, 100);
    auto* spin = new QDoubleSpinBox(page.widget);
    spin->setRange(0.25, 1.0);
    spin->setSingleStep(0.05);
    spin->setDecimals(2);
    auto* reset = new QToolButton(page.widget);
    reset->setIcon(Icons::theme({"edit-reset", "edit-undo"}));
    reset->setToolTip(tr("Restablecer"));
    reset->setAutoRaise(true);
    row->addWidget(slider, 1);
    row->addWidget(spin);
    row->addWidget(reset);
    page.layout->addLayout(row);
    auto set = [this, slider, spin](double v) {
        const QSignalBlocker b1(slider), b2(spin);
        slider->setValue(int(std::lround(v * 100)));
        spin->setValue(v);
        m_settings.checkerBrightness = int(std::lround(v * 255));
        changed();
    };
    {
        const QSignalBlocker b1(slider), b2(spin);
        const double v = m_settings.checkerBrightness / 255.0;
        slider->setValue(int(std::lround(v * 100)));
        spin->setValue(v);
    }
    connect(slider, &QSlider::valueChanged, this, [set](int v) { set(v / 100.0); });
    connect(spin, &QDoubleSpinBox::valueChanged, this, set);
    connect(reset, &QToolButton::clicked, this, [set] { set(191 / 255.0); });

    // Regla (Ver > Reglas): según el tema, del color de la barra de herramientas u oscura.
    auto* rulerRow = new QHBoxLayout;
    auto* ruler = new QComboBox(page.widget);
    ruler->addItem(tr("Según el tema"), int(Ruler::Style::Auto));
    ruler->setItemData(0, tr("Oscura con los temas oscuros y del color de la barra de herramientas con los claros."),
                       Qt::ToolTipRole);
    ruler->addItem(tr("Del color de la barra de herramientas"), int(Ruler::Style::ToolBar));
    ruler->addItem(tr("Oscura"), int(Ruler::Style::PaintJs));
    ruler->addItem(tr("Como Paint.NET"), int(Ruler::Style::PaintNet));
    ruler->setItemData(3, tr("Como la regla de Paint.NET 5: las divisiones de una regla de verdad y la unidad en la esquina."),
                       Qt::ToolTipRole);
    ruler->setCurrentIndex(std::max(0, ruler->findData(m_settings.rulerStyle)));
    rulerRow->addWidget(new QLabel(tr("Reglas:"), page.widget));
    rulerRow->addWidget(ruler);
    rulerRow->addStretch();
    page.layout->addLayout(rulerRow);
    connect(ruler, &QComboBox::activated, this, [this, ruler](int i) {
        m_settings.rulerStyle = ruler->itemData(i).toInt();
        changed();
    });
    page.layout->addStretch();
    return page.widget;
}

QWidget* SettingsDialog::createToolsPage(ToolManager* tools)
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Puede elegir la herramienta que está activa cuando inicie Kaint, y qué configuración "
                                      "predeterminada se debe aplicar a los elementos de la barra de herramientas."),
                                   page.widget));
    auto* defaults = new LocalToolSettings(AppState::instance()->toolDefaults(), this);
    connect(defaults, &ToolSettingsModel::changed, this, [defaults] { AppState::instance()->setToolDefaults(defaults->tools()); });

    auto* buttons = new QHBoxLayout;
    auto* load = new QPushButton(tr("Cargar desde barra de htas."), page.widget);
    load->setToolTip(tr("Usa como predeterminadas las opciones que tiene ahora la barra de herramientas."));
    auto* reset = new QPushButton(tr("Restablecer"), page.widget);
    reset->setToolTip(tr("Vuelve a los valores de fábrica de todas las herramientas."));
    connect(load, &QPushButton::clicked, this, [defaults] { defaults->set(AppState::instance()->tools()); });
    connect(reset, &QPushButton::clicked, this, [defaults] { defaults->set(ToolSettings()); });
    buttons->addWidget(load);
    buttons->addWidget(reset);
    buttons->addStretch();
    page.layout->addLayout(buttons);

    auto* startRow = new QHBoxLayout;
    auto* startTool = new QComboBox(page.widget);
    startTool->addItem(tr("La última que se usó"), -1);
    for (Tool* t : tools->tools())
        startTool->addItem(t->icon(), t->name(), int(t->id()));
    startTool->setCurrentIndex(std::max(0, startTool->findData(m_settings.startTool)));
    connect(startTool, &QComboBox::activated, this, [this, startTool](int) {
        m_settings.startTool = startTool->currentData().toInt();
        changed();
    });
    startRow->addWidget(new QLabel(tr("Herramienta predeterminada:"), page.widget));
    startRow->addWidget(startTool);
    startRow->addStretch();
    page.layout->addLayout(startRow);
    {
        // El botón de suavizado de la barra de opciones (como en Paint.NET, con un clic en el icono).
        auto* row = new QHBoxLayout;
        auto* aa = new QComboBox(page.widget);
        aa->addItem(tr("Una ventana que aparece y desaparece con cada clic"), 0);
        aa->addItem(tr("Un menú desplegable"), 1);
        aa->addItem(tr("Un clic lo activa o desactiva (el menú, en la flecha)"), 2);
        aa->setCurrentIndex(std::clamp(m_settings.antialiasPopup, 0, 2));
        connect(aa, &QComboBox::activated, this, [this, aa](int i) {
            m_settings.antialiasPopup = aa->itemData(i).toInt();
            changed();
        });
        // También «Avanzado…» (el pincel avanzado): con la ventana, sus opciones se quedan abiertas
        // mientras se dibuja.
        aa->setToolTip(tr("También para «Avanzado…» del pincel: con la ventana, sus opciones se quedan abiertas mientras "
                          "dibujas, hasta que vuelvas a pulsar el botón."));
        row->addWidget(new QLabel(tr("Suavizado y «Avanzado…»:"), page.widget));
        row->addWidget(aa);
        row->addStretch();
        page.layout->addLayout(row);
    }

    // Pincel avanzado (como Ibis Paint y FireAlpaca): apagado de fábrica; con él, «Avanzado…» en la
    // barra del pincel, la goma y el tampón, y los deslizadores al lado del lienzo.
    {
        page.layout->addWidget(sectionHeader(tr("Pincel"), page.widget));
        auto* advanced = new QCheckBox(tr("Opciones avanzadas del pincel (como Ibis Paint y FireAlpaca)"), page.widget);
        advanced->setToolTip(tr("Añade «Avanzado…» a la barra del pincel, la goma y el tampón: forma y ángulo de la punta, "
                                "flujo, curva de la presión, estabilizador, entrada y salida en punta (manga), presión por "
                                "la velocidad para el dedo o el ratón, variación al azar y los deslizadores de tamaño y "
                                "opacidad al lado del lienzo."));
        advanced->setChecked(AppState::instance()->tools().advancedBrush);
        connect(advanced, &QCheckBox::toggled, this, [defaults](bool on) {
            AppState::instance()->updateTools([on](ToolSettings& t) { t.advancedBrush = on; });
            ToolSettings d = defaults->tools();
            d.advancedBrush = on;
            defaults->set(d);
        });
        page.layout->addWidget(advanced);
    }

    page.layout->addWidget(sectionHeader(tr("Mover y pegar"), page.widget));
    auto check = [&](const QString& text, bool AppSettings::*field, const QString& tip) {
        auto* c = new QCheckBox(text, page.widget);
        c->setChecked(m_settings.*field);
        c->setToolTip(tip);
        connect(c, &QCheckBox::toggled, this, [this, field](bool on) {
            m_settings.*field = on;
            changed();
        });
        page.layout->addWidget(c);
    };
    check(tr("Ocultar el contorno y los tiradores mientras se arrastra"), &AppSettings::hideMoveBox,
          tr("Con Mover píxeles solo queda el icono de mover; con Mover selección desaparecen los "
             "tiradores."));
    check(tr("Los píxeles pegados o movidos reemplazan a los de debajo, también los transparentes"),
          &AppSettings::replacePixels,
          tr("Como en Paint.NET: pegar una imagen con transparencia sobre otra en la misma capa deja ese rectángulo "
             "transparente. Desactivado, se mezclan con lo que hay debajo."));
    check(tr("Sin selección, Mover píxeles toma solo lo que tiene píxeles"), &AppSettings::moveContentOnly,
          tr("Desactivado (lo predeterminado), con todo seleccionado o sin selección se mueve la capa entera. Activado, "
             "el recuadro se ajusta al dibujo de la capa."));
    check(tr("Texto editable: volver a editar el texto con la herramienta Texto al terminarlo"), &AppSettings::editableText,
          tr("Como en GIMP: Kaint recuerda el texto, su fuente, su tamaño, su color y su posición. Si lo cambias como imagen "
             "(otra herramienta o un efecto), antes te avisa; al volver a editarlo como texto, se pierde lo hecho como imagen."));

    // La rueda del ratón sobre los deslizadores (Dureza, Espaciado, Tolerancia, los de los efectos...).
    page.layout->addWidget(sectionHeader(tr("Rueda del ratón"), page.widget));
    auto* wheel = new QCheckBox(tr("Cambiar el valor de los deslizadores con la rueda del ratón"), page.widget);
    wheel->setChecked(m_settings.wheelChangesValues);
    wheel->setToolTip(tr("Con el puntero encima de un deslizador (Dureza, Espaciado, Tolerancia, los de los efectos...), "
                         "la rueda sube o baja su valor; con Mayús va de uno en uno y con Ctrl, diez veces más rápido. "
                         "Desactivado, la rueda desplaza la ventana."));
    auto* wheelStep = new QComboBox(page.widget);
    wheelStep->addItem(tr("El 1 % del recorrido"), 0);
    wheelStep->addItem(tr("Una unidad"), 1);
    wheelStep->addItem(tr("El 5 % del recorrido"), 2);
    wheelStep->addItem(tr("El 10 % del recorrido"), 3);
    wheelStep->setCurrentIndex(std::max(0, wheelStep->findData(m_settings.wheelStep)));
    wheelStep->setEnabled(m_settings.wheelChangesValues);
    auto* wheelRow = new QHBoxLayout;
    auto* wheelStepLabel = new QLabel(tr("Cada paso de la rueda:"), page.widget);
    wheelStepLabel->setEnabled(m_settings.wheelChangesValues);
    wheelRow->addSpacing(20);
    wheelRow->addWidget(wheelStepLabel);
    wheelRow->addWidget(wheelStep);
    wheelRow->addStretch();
    page.layout->addWidget(wheel);
    page.layout->addLayout(wheelRow);
    connect(wheel, &QCheckBox::toggled, this, [this, wheelStep, wheelStepLabel](bool on) {
        m_settings.wheelChangesValues = on;
        wheelStep->setEnabled(on);
        wheelStepLabel->setEnabled(on);
        changed();
    });
    connect(wheelStep, &QComboBox::activated, this, [this, wheelStep](int i) {
        m_settings.wheelStep = wheelStep->itemData(i).toInt();
        changed();
    });

    m_toolDefaults = new ToolOptionsPanel(defaults, page.widget);
    page.layout->addWidget(m_toolDefaults);
    page.layout->addStretch();
    return page.widget;
}

QWidget* SettingsDialog::createTabletPage()
{
    PageBox page = makePage(this);
    auto* eraser = new QCheckBox(tr("Usar la Goma con el extremo borrador del lápiz"), page.widget);
    eraser->setChecked(m_settings.tabletEraser);
    connect(eraser, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.tabletEraser = on;
        changed();
    });
    page.layout->addWidget(eraser);
    page.layout->addWidget(wrapped(tr("Al dar la vuelta al lápiz se activa la herramienta Goma de borrar, y al volver a "
                                      "la punta, la herramienta anterior. La sensibilidad a la presión se activa en la "
                                      "barra de opciones del pincel, la goma y el lápiz."),
                                   page.widget));

    // Dispositivos detectados (Qt 6 los enumera también en Wayland).
    QStringList found;
    for (const QInputDevice* d : QInputDevice::devices())
        if (d->type() == QInputDevice::DeviceType::Stylus || d->type() == QInputDevice::DeviceType::Airbrush
            || d->type() == QInputDevice::DeviceType::Puck)
            found << d->name();
    found.removeDuplicates();
    auto* status = new QLabel(page.widget);
    status->setWordWrap(true);
    if (found.isEmpty())
        status->setText(QStringLiteral("⚠ ") + tr("No se detectó ningún lápiz ni tableta de dibujo."));
    else
        status->setText(tr("Tabletas y lápices detectados:\n%1").arg(found.join(QLatin1Char('\n'))));
    page.layout->addWidget(status);

    const QString settings = QStandardPaths::findExecutable(QStringLiteral("systemsettings"));
    if (!settings.isEmpty()) {
        auto* open = new QPushButton(Icons::theme({"configure", "input-tablet"}), tr("Abrir la configuración de tableta de KDE"),
                                     page.widget);
        connect(open, &QPushButton::clicked, this, [settings] {
            QProcess::startDetached(settings, {QStringLiteral("kcm_tablet")});
        });
        auto* row = new QHBoxLayout;
        row->addWidget(open);
        row->addStretch();
        page.layout->addLayout(row);
    }

    auto* touchTitle = new QLabel(tr("Pantalla táctil"), page.widget);
    QFont bold = touchTitle->font();
    bold.setBold(true);
    touchTitle->setFont(bold);
    page.layout->addSpacing(8);
    page.layout->addWidget(touchTitle);
    auto* rotate = new QCheckBox(tr("Girar la imagen con dos dedos"), page.widget);
    rotate->setChecked(m_settings.touchRotate);
    connect(rotate, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.touchRotate = on;
        changed();
    });
    page.layout->addWidget(rotate);
    page.layout->addWidget(wrapped(tr("Un dedo pinta con la herramienta actual. Con dos se acerca o aleja (pellizcando), se "
                                      "mueve la imagen y, al girarlos, gira (con imán a 0°, 90°, 180° y 270°)."),
                                   page.widget));
    page.layout->addStretch();
    return page.widget;
}

namespace {

// Una línea de Estado (Gráficos y Gestión de colores): un icono pequeño y el texto al lado.
QWidget* statusLine(const QIcon& icon, QLabel** textOut, QWidget* parent)
{
    auto* w = new QWidget(parent);
    auto* row = new QHBoxLayout(w);
    row->setContentsMargins(0, 2, 0, 2);
    auto* mark = new QLabel(w);
    mark->setPixmap(icon.pixmap(16, 16));
    mark->setAlignment(Qt::AlignTop);
    row->addWidget(mark, 0, Qt::AlignTop);
    auto* text = new QLabel(w);
    text->setWordWrap(true);
    text->setTextFormat(Qt::PlainText);
    row->addWidget(text, 1);
    if (textOut)
        *textOut = text;
    return w;
}

// La pila de Ahorro de energía (no hay una en los temas de iconos de Kaint).
QIcon batteryIcon()
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0x3a, 0x3a, 0x3a), 2));
    p.setBrush(Qt::white);
    p.drawRoundedRect(QRectF(9, 5, 14, 24), 2.5, 2.5);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x3a, 0x3a, 0x3a));
    p.drawRect(QRectF(13, 2, 6, 3));
    p.setBrush(QColor(0x2e, 0xb8, 0x3e));
    p.drawRect(QRectF(11.5, 12, 9, 14.5));
    return QIcon(pm);
}

} // namespace

QWidget* SettingsDialog::createGraphicsPage()
{
    PageBox page = makePage(this);
    const QIcon okIcon = Icons::theme({"dialog-ok-apply", "dialog-ok", "emblem-ok"});
    const QIcon infoIcon = Icons::theme({"dialog-information", "help-about"});
    const QIcon warnIcon = Icons::theme({"dialog-warning", "emblem-warning"});

    auto* hardware = new QCheckBox(tr("Utilizar aceleración por hardware en el lienzo"), page.widget);
    hardware->setChecked(m_settings.hardwareAcceleration);
    page.layout->addWidget(hardware);
    page.layout->addWidget(wrapped(tr("La imagen se muestra con la GPU (OpenGL): el zum, el desplazamiento y el giro van más "
                                      "fluidos con imágenes grandes. Desactivarlo reducirá el rendimiento, pero puede resolver "
                                      "problemas de representación o estabilidad causados por controladores antiguos. Antes de "
                                      "desactivarlo, asegúrate de haber instalado los controladores de GPU más recientes."),
                                   page.widget));
#ifndef KAINT_ANDROID
    // (1.3.2: de fábrica, desactivada; Graphics::prepare.)
    page.layout->addWidget(wrapped(tr("Viene desactivada de fábrica: con OpenGL, el controlador de la GPU hace que Kaint use "
                                      "bastante más memoria y, con algunas GPU (AMD sobre todo), el lienzo puede ir a tirones. "
                                      "Actívala si trabajas con imágenes muy grandes y tu GPU va bien con OpenGL."),
                                   page.widget));
#endif
    QLabel* statusText = nullptr;
    auto* status = statusLine(okIcon, &statusText, page.widget);
    auto* statusMark = status->findChild<QLabel*>();
    page.layout->addWidget(status);
    QLabel* pendingText = nullptr;
    auto* pending = statusLine(infoIcon, &pendingText, page.widget);
    pendingText->setText(tr("Los cambios se aplican al reiniciar Kaint."));
    page.layout->addWidget(pending);

    // El dispositivo: en Windows, la misma preferencia que Configuración › Pantalla › Gráficos; en
    // Linux, la GPU dedicada o la integrada (Mesa). macOS y Android lo eligen solos.
#if defined(Q_OS_MACOS) || defined(KAINT_ANDROID)
    constexpr bool chooseDevice = false;
#else
    constexpr bool chooseDevice = true;
#endif
    QComboBox* device = nullptr;
    if (chooseDevice) {
        page.layout->addWidget(sectionHeader(tr("Dispositivo de representación"), page.widget));
        page.layout->addWidget(wrapped(tr("Esto selecciona la GPU con la que Kaint dibuja el lienzo. Elegir la CPU lo dibuja con "
                                          "el procesador, que es bastante más lento con imágenes grandes: solo se recomienda para "
                                          "solucionar problemas."),
                                       page.widget));
        device = new QComboBox(page.widget);
        device->setIconSize(QSize(16, 16));
        auto named = [](const QString& text, const QString& name) {
            return name.isEmpty() ? text : QStringLiteral("%1 (%2)").arg(text, name);
        };
#ifdef Q_OS_WIN
        device->addItem(Icons::theme({"configure", "settings-configure"}),
                        named(tr("Valor predeterminado de Windows"), Graphics::adapterName(Graphics::Device::SystemDefault)),
                        int(Graphics::Device::SystemDefault));
        device->addItem(Icons::theme({"speedometer", "preferences-system-performance"}),
                        named(tr("Rendimiento"), Graphics::adapterName(Graphics::Device::Performance)),
                        int(Graphics::Device::Performance));
        device->addItem(batteryIcon(), named(tr("Ahorro de energía"), Graphics::adapterName(Graphics::Device::PowerSaving)),
                        int(Graphics::Device::PowerSaving));
#else
        device->addItem(Icons::theme({"configure", "settings-configure"}), tr("Predeterminado del sistema"),
                        int(Graphics::Device::SystemDefault));
        device->addItem(Icons::theme({"speedometer", "preferences-system-performance"}), tr("Rendimiento (la GPU dedicada)"),
                        int(Graphics::Device::Performance));
        device->addItem(batteryIcon(), tr("Ahorro de energía (la GPU integrada)"), int(Graphics::Device::PowerSaving));
        device->setItemData(1, tr("Con dos GPU y los controladores de Mesa (DRI_PRIME=1)."), Qt::ToolTipRole);
        device->setItemData(2, tr("Con dos GPU y los controladores de Mesa (DRI_PRIME=0)."), Qt::ToolTipRole);
#endif
        device->addItem(Icons::theme({"cpu", "preferences-system-performance"}), named(tr("CPU"), Graphics::cpuName()),
                        int(Graphics::Device::Cpu));
        device->setCurrentIndex(std::max(0, device->findData(m_settings.renderDevice)));
        device->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        auto* row = new QHBoxLayout;
        row->addWidget(device);
        row->addStretch();
        page.layout->addLayout(row);
    }
    page.layout->addStretch();

    // El estado: lo que pasa en esta sesión (el cambio, al reiniciar).
    auto refresh = [this, hardware, device, statusMark, statusText, pending, okIcon, infoIcon, warnIcon] {
        if (device)
            device->setEnabled(hardware->isChecked());
        const bool restartNeeded = m_settings.hardwareAcceleration != Graphics::startupHardware()
                                   || (m_settings.hardwareAcceleration && m_settings.renderDevice != int(Graphics::startupDevice()));
        pending->setVisible(restartNeeded);
        QIcon icon = infoIcon;
        QString text;
        // (Los motivos son frases con su punto; entre paréntesis, sin él: «(… sin la GPU). El lienzo…».)
        const auto withoutPeriod = [](QString why) {
            while (why.endsWith(QLatin1Char('.')))
                why.chop(1);
            return why;
        };
        if (!Graphics::startupHardware()) {
            text = tr("La aceleración por hardware está desactivada: el lienzo se dibuja con el procesador.");
        } else if (Graphics::startupDevice() == Graphics::Device::Cpu) {
            text = tr("El dispositivo de representación es la CPU: el lienzo se dibuja con el procesador.");
        } else if (!Graphics::useGpu()) {
            icon = warnIcon;
            text = tr("No se pudo usar la aceleración por hardware (%1). El lienzo se dibuja con el procesador.")
                       .arg(withoutPeriod(Graphics::probe().error));
        } else if (!Graphics::canvasActive() && !Graphics::canvasError().isEmpty()) {
            icon = warnIcon;
            text = tr("No se pudo usar la aceleración por hardware (%1). El lienzo se dibuja con el procesador.")
                       .arg(withoutPeriod(Graphics::canvasError()));
        } else {
            icon = okIcon;
            text = tr("La aceleración por hardware se habilitó correctamente utilizando %1.").arg(Graphics::probe().renderer);
        }
        statusMark->setPixmap(icon.pixmap(16, 16));
        statusText->setText(text);
    };
    refresh();

    // Se aplica al abrir Kaint (como en Paint.NET): se ofrece reiniciar.
    auto offerRestart = [this] {
        const bool restartNeeded = m_settings.hardwareAcceleration != Graphics::startupHardware()
                                   || (m_settings.hardwareAcceleration && m_settings.renderDevice != int(Graphics::startupDevice()));
        if (restartNeeded
            && askRestart(tr("La aceleración por hardware cambia al abrir Kaint. ¿Quieres reiniciarlo ahora?"),
                          tr("Kaint se cerrará y se abrirá de nuevo. Si hay cambios sin guardar, te lo preguntará antes."),
                          tr("Usar el cambio la próxima vez que se abra Kaint."))) {
            m_restartRequested = true;
            accept();
        }
    };
    connect(hardware, &QCheckBox::toggled, this, [this, refresh, offerRestart](bool on) {
        m_settings.hardwareAcceleration = on;
        changed();
        refresh();
        offerRestart();
    });
#ifndef KAINT_HAVE_GPU_CANVAS
    hardware->setEnabled(false);
    hardware->setToolTip(Graphics::probe().error);
#endif
    if (device)
        connect(device, &QComboBox::activated, this, [this, device, refresh, offerRestart](int i) {
            const int chosen = device->itemData(i).toInt();
            if (chosen == m_settings.renderDevice)
                return;
            m_settings.renderDevice = chosen;
            // (Windows: la preferencia de GPU del sistema para Kaint.)
            Graphics::applyDevicePreference(Graphics::Device(chosen));
            changed();
            refresh();
            offerRestart();
        });
    return page.widget;
}

QWidget* SettingsDialog::createColorManagementPage()
{
    PageBox page = makePage(this);
    const QIcon infoIcon = Icons::theme({"dialog-information", "help-about"});
    auto addStatus = [&](const QString& text) {
        QLabel* label = nullptr;
        page.layout->addWidget(statusLine(infoIcon, &label, page.widget));
        label->setText(text);
        return label;
    };
#ifdef Q_OS_WIN
    const Graphics::DisplayColor display = Graphics::displayColor(parentWidget() ? parentWidget() : this);
    auto* advanced = new QCheckBox(tr("Colores avanzados de Windows"), page.widget);
    advanced->setChecked(m_settings.advancedColor);
    // Solo con una pantalla en HDR o con gama amplia (y el lienzo con la GPU, que es el que los usa).
#ifdef KAINT_HAVE_GPU_CANVAS
    advanced->setEnabled(display.advancedColor);
#else
    advanced->setEnabled(false);
#endif
    page.layout->addWidget(advanced);
    page.layout->addWidget(wrapped(tr("Esto activa la salida con más bits por canal del lienzo (10 en lugar de 8) y deja que "
                                      "Windows gestione los colores de la pantalla para garantizar la precisión. Se requiere la "
                                      "aceleración por hardware (Gráficos) y una pantalla con alto rango dinámico (HDR) o con "
                                      "gama de colores amplia (WCG), que se activan en la Configuración de Windows."),
                                   page.widget));
    auto* openSettings = new QPushButton(Icons::theme({"configure", "settings-configure"}), tr("Abrir la configuración de pantalla de Windows"),
                                 page.widget);
    connect(openSettings, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:display"))); });
    auto* openRow = new QHBoxLayout;
    openRow->addWidget(openSettings);
    openRow->addStretch();
    page.layout->addLayout(openRow);
    page.layout->addWidget(wrapped(tr("Para activar el alto rango dinámico (HDR), busca la opción «Usar HDR».\n"
                                      "Para activar la gama de colores amplia (WCG), busca «Administrar automáticamente el color "
                                      "de las aplicaciones» en «Perfil de color» o «Pantalla avanzada»."),
                                   page.widget));
#endif
    page.layout->addWidget(sectionHeader(tr("Estado"), page.widget));
#ifdef Q_OS_WIN
    if (!display.known)
        addStatus(tr("No se pudo saber cómo está configurada la pantalla."));
    else if (display.hdr)
        addStatus(tr("La pantalla está configurada para el alto rango dinámico (HDR)."));
    else if (display.advancedColor)
        addStatus(tr("La pantalla usa colores avanzados (gama amplia, %1 bits por canal).").arg(display.bitsPerColor));
    else
        addStatus(tr("La pantalla está configurada para el rango dinámico estándar (SDR). No se pueden activar los colores "
                     "avanzados de Windows."));
#endif
    if (Graphics::highBitDepth() && Graphics::canvasActive())
        addStatus(tr("Kaint funciona en modo sRGB con 10 bits por canal: Windows ajusta los colores a la pantalla."));
    else
        addStatus(tr("Kaint funciona en modo sRGB. Los colores pueden no ser precisos a menos que la pantalla también esté "
                     "configurada para el modo sRGB."));
    addStatus(tr("Las imágenes con otro perfil de color (Adobe RGB, Display P3...) se convierten a sRGB para mostrarlas."));
#ifdef Q_OS_WIN
    addStatus(tr("El formato de la cadena de intercambio es %1.").arg(Graphics::presentFormat()));
    QLabel* pending = addStatus(tr("Los cambios se aplican al reiniciar Kaint."));
    pending->parentWidget()->setVisible(m_settings.advancedColor != Graphics::startupAdvancedColor());
    connect(advanced, &QCheckBox::toggled, this, [this, pending](bool on) {
        m_settings.advancedColor = on;
        changed();
        const bool restartNeeded = on != Graphics::startupAdvancedColor();
        pending->parentWidget()->setVisible(restartNeeded);
        if (restartNeeded
            && askRestart(tr("Los colores avanzados cambian al abrir Kaint. ¿Quieres reiniciarlo ahora?"),
                          tr("Kaint se cerrará y se abrirá de nuevo. Si hay cambios sin guardar, te lo preguntará antes."),
                          tr("Usar el cambio la próxima vez que se abra Kaint."))) {
            m_restartRequested = true;
            accept();
        }
    });
#else
    addStatus(tr("El formato con el que se presenta el lienzo es %1.").arg(Graphics::presentFormat()));
#endif
    page.layout->addStretch();
    return page.widget;
}

QWidget* SettingsDialog::createPerformancePage()
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Kaint pinta y aplica los efectos con el procesador, repartiendo el trabajo entre "
                                      "%1 hilos. El lienzo puede mostrarse con la GPU (Gráficos).").arg(QThread::idealThreadCount()),
                                   page.widget));
    page.layout->addWidget(sectionHeader(tr("Historial"), page.widget));
    auto* row = new QHBoxLayout;
    auto* limit = new QSpinBox(page.widget);
    limit->setRange(0, 1024 * 1024);
    limit->setSingleStep(256);
    limit->setValue(m_settings.historyLimitMB);
    connect(limit, &QSpinBox::valueChanged, this, [this](int v) {
        m_settings.historyLimitMB = v;
        changed();
    });
    row->addWidget(new QLabel(tr("Memoria máxima del historial de cada imagen:"), page.widget));
    row->addWidget(withUnit(limit, tr("MB"), tr("(0: sin límite)"), page.widget));
    row->addStretch();
    page.layout->addLayout(row);
    page.layout->addWidget(wrapped(tr("Si el historial de una imagen ocupa más, se descartan los pasos más antiguos "
                                      "(y se avisa en la barra de estado)."),
                                   page.widget));
    page.layout->addStretch();
    return page.widget;
}

QWidget* SettingsDialog::createPluginsPage()
{
    PageBox page = makePage(this);
    // Cada formato resaltado y, al dejar el puntero encima, de dónde viene (en vez de decirlo en el
    // texto, que ocupaba mucho).
    const struct { const char* ext; QString tip; } formats[] = {
        {".so", tr("De Kaint")},
        {".dll", tr("De Paint.NET")},
        {".wasm", tr("Filtros de PhotoCraft")},
        {".cube", tr("Looks de LightCraft")},
        {".3dl", tr("Looks de LightCraft")},
        {".xmp", tr("Ajustes de LightCraft")},
        {".paintjs", tr("De paint.js (sin acceso a tus archivos ni a internet)")},
    };
    auto* intro = new QLabel(page.widget);
    // El color de los formatos, el del texto del tema activo: se vuelve a poner al cambiar de tema
    // con Configuración abierta (antes se quedaba el de cuando se abrió: negro sobre el fondo oscuro).
    auto fillIntro = [intro, formats] {
        const QColor strong = QApplication::palette().color(QPalette::WindowText);
        QStringList names;
        for (const auto& f : formats)
            names << QStringLiteral("<a href=\"%1\" style=\"color:%2; font-weight:600; text-decoration:none\">%1</a>")
                         .arg(QString::fromLatin1(f.ext), strong.name());
        intro->setText(tr("Complementos de efectos y formatos de archivo instalados (%1). Se guardan en %2; si un "
                          "complemento trae varios archivos, añádelos todos o copia su carpeta ahí. Aparecen en Efectos > "
                          "Complementos.")
                           .arg(tr("%1, %2, %3, %4, %5, %6 y %7")
                                    .arg(names[0], names[1], names[2], names[3], names[4], names[5], names[6]),
                                QDir::toNativeSeparators(PluginManager::instance()->userPath()).toHtmlEscaped()));
    };
    fillIntro();
    connect(Theme::notifier(), &Theme::Notifier::changed, intro, [fillIntro] { QTimer::singleShot(0, fillIntro); });
    intro->setWordWrap(true);
    intro->setTextFormat(Qt::RichText);
    intro->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    connect(intro, &QLabel::linkHovered, intro, [intro, formats](const QString& link) {
        // Sin la mano de los enlaces: no se pulsan, solo explican.
        intro->setCursor(Qt::ArrowCursor);
        for (const auto& f : formats)
            if (link == QLatin1String(f.ext)) {
                QToolTip::showText(QCursor::pos(), f.tip, intro);
                return;
            }
        QToolTip::hideText();
    });
    page.layout->addWidget(intro);

    // Con qué se cargan los complementos de Paint.NET (.dll): OpenD2D (mono con el Direct2D de
    // código abierto) o Wine. En Windows, siempre el .NET Framework del sistema.
    if (PdnBridge::runtimeSelectable()) {
        auto* runtimeRow = new QHBoxLayout;
        auto* runtime = new QComboBox(page.widget);
        runtime->setIconSize(QSize(16, 16));
        runtime->addItem(Icons::theme({"applications-development", "system-run"}), tr(".NET (recomendado)"), 2);
        runtime->setItemData(0, tr("El .NET moderno con la capa de Paint.NET 5: carga también los complementos de Paint.NET 5 "
                                   "(los de GPU, con OpenD2D) y muestra sus ventanas propias en el diálogo de Kaint. Lo que "
                                   "no funcione con él se ejecuta con mono y, si se pide, con Wine."),
                             Qt::ToolTipRole);
        runtime->addItem(Icons::openD2DIcon(), QStringLiteral("OpenD2D (mono)"), 0);
        runtime->setItemData(1, tr("mono con OpenD2D: el Direct2D, DirectWrite y WIC de código abierto en lugar de los de "
                                   "Windows. No necesita nada más que mono."),
                             Qt::ToolTipRole);
        runtime->addItem(Icons::wineIcon(), tr("Wine"), 1);
        runtime->setItemData(2, tr("Los complementos se ejecutan dentro de Wine (con su wine-mono), como un programa de "
                                   "Windows: sus ventanas propias se ven como en Windows."),
                             Qt::ToolTipRole);
        runtime->setCurrentIndex(std::max(0, runtime->findData(m_settings.pluginRuntime)));
        runtime->setToolTip(tr("Con qué se cargan los complementos de Paint.NET (.dll)"));
        auto* test = new QPushButton(Icons::theme({"system-run", "media-playback-start"}), tr("Probar"), page.widget);
        test->setToolTip(tr("Abre el proceso de los complementos con el sistema elegido y dice si funciona"));
        runtimeRow->addWidget(new QLabel(tr("Sistema de complementos de Paint.NET:"), page.widget));
        runtimeRow->addWidget(runtime);
        runtimeRow->addWidget(test);
        runtimeRow->addStretch();
        page.layout->addLayout(runtimeRow);
        // Con OpenD2D, lo que no funcione con mono (un complemento que no carga o un efecto que falla)
        // se ejecuta con Wine, solo eso.
        auto* fallback = new QCheckBox(tr("Usar Wine solo para lo que no funcione con los demás"), page.widget);
        fallback->setIcon(Icons::wineIcon());
        fallback->setChecked(m_settings.pluginWineFallback);
        fallback->setToolTip(tr("Si un complemento no carga con OpenD2D, o uno de sus efectos falla al aplicarse, ese "
                                "complemento o ese efecto se ejecuta con Wine (y se recuerda para la próxima vez); todo lo "
                                "demás sigue con OpenD2D. Hace falta Wine instalado."));
        page.layout->addWidget(fallback);
        auto syncFallback = [this, fallback] {
            const bool wine = !PdnBridge::winePath().isEmpty();
            fallback->setEnabled(m_settings.pluginRuntime != int(PdnBridge::Runtime::Wine) && wine);
            fallback->setText(wine ? tr("Usar Wine solo para lo que no funcione con los demás")
                                   : tr("Usar Wine solo para lo que no funcione con los demás (Wine no está instalado)"));
        };
        syncFallback();
        connect(fallback, &QCheckBox::toggled, this, [this](bool on) {
            m_settings.pluginWineFallback = on;
            changed();
        });
        auto* runtimeStatus = new QLabel(page.widget);
        runtimeStatus->setWordWrap(true);
        runtimeStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
        page.layout->addWidget(runtimeStatus);
        auto describe = [this, runtimeStatus] {
            QStringList parts;
            if (m_settings.pluginRuntime == int(PdnBridge::Runtime::DotNet)) {
                const QString dotnet = PdnBridge::dotnetPath();
                if (PdnBridge::dotnetHostPath().isEmpty())
                    parts << QStringLiteral("⚠ ") + tr("Kaint se compiló sin el sistema .NET (hace falta el SDK de .NET al compilar).");
                else if (PdnBridge::dotnetHostSelfContained())
                    parts << tr(".NET incluido con Kaint");
                else if (QString why; !PdnBridge::availableFor(PdnBridge::Runtime::DotNet, &why))
                    parts << QStringLiteral("⚠ ") + why;
                else if (const QStringList versions = PdnBridge::dotnetRuntimes(); !versions.isEmpty())
                    parts << tr(".NET %1: %2").arg(versions.first(), QDir::toNativeSeparators(dotnet));
                else
                    parts << tr(".NET: %1").arg(QDir::toNativeSeparators(dotnet));
                const QString mono = PdnBridge::monoPath();
                parts << (mono.isEmpty() ? tr("sin mono de respaldo") : tr("respaldo: mono"));
                const QString version = PdnBridge::openD2DVersion();
                if (!PdnBridge::openD2DPath().isEmpty())
                    parts << tr("OpenD2D %1").arg(version.isEmpty() ? QDir::toNativeSeparators(PdnBridge::openD2DPath()) : version);
            } else if (m_settings.pluginRuntime == int(PdnBridge::Runtime::Wine)) {
                const QString wine = PdnBridge::winePath();
                parts << (wine.isEmpty() ? QStringLiteral("⚠ ") + tr("Wine no está instalado (sudo pacman -S wine o sudo apt install wine).")
                                         : tr("Wine: %1").arg(QDir::toNativeSeparators(wine)));
            } else {
                const QString mono = PdnBridge::monoPath();
                parts << (mono.isEmpty() ? QStringLiteral("⚠ ") + tr("mono no está instalado (sudo pacman -S mono libgdiplus).")
                                         : tr("mono: %1").arg(QDir::toNativeSeparators(mono)));
                const QString version = PdnBridge::openD2DVersion();
                parts << (PdnBridge::openD2DPath().isEmpty()
                              ? tr("OpenD2D no se compiló con Kaint (hace falta cargo al compilar): los complementos usan mono sin él.")
                              : tr("OpenD2D %1").arg(version.isEmpty() ? QDir::toNativeSeparators(PdnBridge::openD2DPath()) : version));
            }
            runtimeStatus->setText(parts.join(QStringLiteral(" · ")));
        };
        describe();
        connect(runtime, &QComboBox::activated, this, [this, runtime, describe, syncFallback](int i) {
            m_settings.pluginRuntime = runtime->itemData(i).toInt();
            describe();
            syncFallback();
            changed();
        });
        connect(test, &QPushButton::clicked, this, [this, test, runtimeStatus] {
            test->setEnabled(false);
            runtimeStatus->setText(tr("Probando…"));
            PdnBridge::setRuntime(PdnBridge::Runtime(m_settings.pluginRuntime));
            QPointer<QLabel> label(runtimeStatus);
            QPointer<QPushButton> button(test);
            // En otro hilo: la primera vez Wine tarda unos segundos en arrancar.
            std::thread([label, button] {
                QString error;
                const QJsonObject hello = PdnBridge::instance().hello(&error);
                QString text;
                if (hello.value(QStringLiteral("ok")).toBool()) {
                    const QString d2d = hello.value(QStringLiteral("direct2d")).toString();
                    QString provider = hello.value(QStringLiteral("system")).toString();
                    if (hello.contains(QStringLiteral("opend2d")))
                        provider = QStringLiteral("OpenD2D ") + hello.value(QStringLiteral("opend2d")).toString();
                    text = QStringLiteral("✔ ")
                           + QCoreApplication::translate("SettingsDialog", "Funciona: %1 · Direct2D: %2")
                                 .arg(hello.value(QStringLiteral("runtime")).toString(),
                                      d2d == QLatin1String("ok") ? QStringLiteral("✔ ") + provider
                                                                 : QStringLiteral("✘ (%1)").arg(d2d));
                } else {
                    text = QStringLiteral("✘ ") + (error.isEmpty() ? hello.value(QStringLiteral("error")).toString() : error);
                }
                QMetaObject::invokeMethod(qApp, [label, button, text] {
                    if (label)
                        label->setText(text);
                    if (button)
                        button->setEnabled(true);
                });
            }).detach();
        });
    }

    m_pluginList = new QTreeWidget(page.widget);
    m_pluginList->setHeaderLabels({tr("Complemento"), tr("Tipo"), tr("Estado")});
    // Cada complemento con sus efectos debajo, cada uno con su casilla.
    m_pluginList->setRootIsDecorated(true);
    m_pluginList->setMinimumHeight(160);
    m_pluginList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    page.layout->addWidget(m_pluginList, 1);
    m_pluginDetails = new QPlainTextEdit(page.widget);
    m_pluginDetails->setReadOnly(true);
    m_pluginDetails->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_pluginDetails->setMinimumHeight(110);
    // A medias con la lista: la información de un complemento (ruta, autor, nota, efectos) cabe sin
    // barra de desplazamiento.
    page.layout->addWidget(m_pluginDetails, 1);
    m_showIncompatible = new QCheckBox(tr("Mostrar también los complementos que no son compatibles"), page.widget);
    connect(m_showIncompatible, &QCheckBox::toggled, this, &SettingsDialog::refreshPlugins);
    page.layout->addWidget(m_showIncompatible);
    auto* menuIcons = new QCheckBox(tr("Mostrar el icono de complemento junto a sus efectos en los menús"), page.widget);
    menuIcons->setToolTip(tr("En Ajustes y Efectos, los efectos que vienen de complementos llevan a la derecha la pieza de "
                             "puzle de los complementos."));
    menuIcons->setChecked(m_settings.pluginMenuIcons);
    connect(menuIcons, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.pluginMenuIcons = on;
        changed();
    });
    page.layout->addWidget(menuIcons);
    // Las funciones de PhotoCraft que trae Kaint (desactivadas por defecto).
    auto* extras = new QCheckBox(tr("Activar las funciones de PhotoCraft"), page.widget);
    extras->setToolTip(tr("Más ajustes y efectos (Intensidad, Mapa de degradado, Corrección selectiva, la galería de filtros "
                          "artísticos, de bosquejo y de textura...) y herramientas, de PhotoCraft. En los menús llevan la pieza "
                          "de puzle de los complementos."));
    extras->setChecked(m_settings.photocraftExtras);
    connect(extras, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.photocraftExtras = on;
        changed();
    });
    page.layout->addWidget(extras);

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(Icons::theme({"list-add", "document-import"}), tr("Añadir…"), page.widget);
    add->setToolTip(tr("Copiar complementos (.so, .dll, .wasm, .cube, .3dl, .xmp o .paintjs) a la carpeta de complementos"));
    connect(add, &QPushButton::clicked, this, &SettingsDialog::addPlugins);
    // La lista de complementos elegidos para Kaint (se puede esconder en Interfaz de usuario).
    auto* browse = new QPushButton(Icons::theme({"plugins", "application-x-addon"}), tr("Explorar complementos…"), page.widget);
    browse->setToolTip(tr("Una lista de complementos elegidos y probados para Kaint: los de Kaint.HTML, PhotoCraft y Paint.NET"));
    browse->setVisible(m_settings.browsePlugins);
    m_browsePluginsButton = browse;
    connect(browse, &QPushButton::clicked, this, [this] {
        PluginCatalogDialog dlg(this);
        dlg.setEnabledBuiltins(m_settings.boltBaitEffects);
        dlg.setEnabledFeatures(m_settings.kaintFeatures);
        dlg.setSettings(&m_settings);
        dlg.exec();
        if (dlg.optionsChanged())
            changed();
        if (dlg.enabledBuiltins() != m_settings.boltBaitEffects || dlg.enabledFeatures() != m_settings.kaintFeatures) {
            m_settings.boltBaitEffects = dlg.enabledBuiltins();
            m_settings.kaintFeatures = dlg.enabledFeatures();
            changed();
        }
        refreshPlugins();
    });
    auto* openFolder = new QPushButton(Icons::theme({"folder-open"}), tr("Abrir la carpeta"), page.widget);
    openFolder->setToolTip(tr("Abre la carpeta de complementos"));
    connect(openFolder, &QPushButton::clicked, this, [] {
        const QString dir = PluginManager::instance()->userPath();
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    m_openPluginFolder = new QPushButton(Icons::theme({"document-open-folder", "folder"}), tr("Abrir su carpeta"), page.widget);
    m_openPluginFolder->setToolTip(tr("Abre la carpeta donde está el complemento seleccionado"));
    connect(m_openPluginFolder, &QPushButton::clicked, this, [this] {
        if (QTreeWidgetItem* item = m_pluginList->currentItem())
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(item->data(0, Qt::UserRole).toString()).absolutePath()));
    });
    auto* rescan = new QToolButton(page.widget);
    rescan->setIcon(Icons::theme({"view-refresh"}));
    rescan->setToolTip(tr("Volver a buscar complementos"));
    connect(rescan, &QToolButton::clicked, this, [this] {
        PluginManager::instance()->scan();
        refreshPlugins();
    });
    row->addWidget(add);
    row->addWidget(openFolder);
    row->addWidget(m_openPluginFolder);
    row->addStretch();
    row->addWidget(rescan);
    page.layout->addLayout(row);
    // En su fila: con los demás, la de los botones no cabía a lo ancho.
    auto* catalogRow = new QHBoxLayout;
    catalogRow->addWidget(browse);
    catalogRow->addStretch();
    page.layout->addLayout(catalogRow);
    // Arrastrar archivos o carpetas a la página: se leen y se copian los que son complementos.
    m_pluginDropStatus = wrapped(tr("También puedes arrastrar aquí archivos o carpetas de complementos para añadirlos."), page.widget);
    {
        QPalette dim = m_pluginDropStatus->palette();
        dim.setColor(QPalette::WindowText, dim.color(QPalette::PlaceholderText));
        m_pluginDropStatus->setPalette(dim);
    }
    page.layout->addWidget(m_pluginDropStatus);
    page.widget->setAcceptDrops(true);
    page.widget->installEventFilter(new PluginDropFilter(page.widget, [this](const QStringList& paths) {
        // Fuera del evento de soltar (en Windows, el Explorador espera mientras tanto).
        QTimer::singleShot(0, this, [this, paths] { installDroppedPlugins(paths); });
    }));

    connect(m_pluginList, &QTreeWidget::currentItemChanged, this, &SettingsDialog::showPluginDetails);
    connect(m_pluginList, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (column != 0)
            return;
        const QString id = item->data(0, Qt::UserRole).toString();
        const bool on = item->checkState(0) == Qt::Checked;
        const QString effectId = item->parent() ? item->data(0, Qt::UserRole + 1).toString() : QString();
        // Fuera de la señal de la casilla: activar o desactivar avisa a las listas y a los menús,
        // que se rehacen y borran 'item' mientras Qt todavía lo usa.
        QTimer::singleShot(0, this, [this, id, effectId, on] {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            if (!effectId.isEmpty())
                PluginManager::instance()->setEffectEnabled(id, effectId, on);
            else
                PluginManager::instance()->setEnabled(id, on);
            QApplication::restoreOverrideCursor();
            schedulePluginRefresh();
        });
    });
    // Lo plegado se recuerda mientras el diálogo está abierto (al marcar una casilla la lista se
    // vuelve a llenar).
    connect(m_pluginList, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        m_collapsedPlugins.insert(item->data(0, Qt::UserRole).toString());
    });
    connect(m_pluginList, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        m_collapsedPlugins.remove(item->data(0, Qt::UserRole).toString());
    });
    connect(PluginManager::instance(), &PluginManager::changed, this, &SettingsDialog::schedulePluginRefresh);
    refreshPlugins();
    return page.widget;
}

void SettingsDialog::schedulePluginRefresh()
{
    if (m_pluginRefreshQueued)
        return;
    m_pluginRefreshQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_pluginRefreshQueued = false;
        if (m_pluginList)
            refreshPlugins();
        refreshEffectMenus();
    });
}

void SettingsDialog::ensurePage(int row)
{
    // La de una página que aún no se creó: ahora, en lugar del hueco que la guardaba.
    if (auto create = m_lazyPages.take(row)) {
        QWidget* placeholder = m_pages->widget(row);
        const bool current = m_pages->currentIndex() == row;
        QWidget* page = create();
        if (SmallScreen::narrow(this))
            compactPage(page, this);
        m_pages->insertWidget(row, page);
        m_pages->removeWidget(placeholder);
        placeholder->deleteLater();
        if (current)
            m_pages->setCurrentIndex(row);
        widenFor(row);
    }
}

void SettingsDialog::filterSections(const QString& query)
{
    const QString q = query.simplified();
    int first = -1;
    for (int row = 0; row < m_sections->count(); ++row) {
        bool match = true;
        if (!q.isEmpty()) {
            if (!m_pageText.contains(row)) {
                // Todo lo que se lee en la página: etiquetas, casillas, botones, grupos, listas y
                // las descripciones emergentes.
                ensurePage(row);
                // (En el teléfono, el nombre de la sección está en su descripción emergente.)
                QStringList parts{m_sections->item(row)->text(), m_sections->item(row)->toolTip()};
                for (QWidget* w : m_pages->widget(row)->findChildren<QWidget*>()) {
                    if (auto* l = qobject_cast<QLabel*>(w))
                        parts << QTextDocumentFragment::fromHtml(l->text()).toPlainText();
                    else if (auto* b = qobject_cast<QAbstractButton*>(w))
                        parts << b->text();
                    else if (auto* g = qobject_cast<QGroupBox*>(w))
                        parts << g->title();
                    else if (auto* c = qobject_cast<QComboBox*>(w))
                        for (int i = 0; i < c->count(); ++i)
                            parts << c->itemText(i);
                    if (!w->toolTip().isEmpty())
                        parts << w->toolTip();
                }
                m_pageText.insert(row, parts.join(QLatin1Char(' ')).remove(QLatin1Char('&')));
            }
            match = QuickSearch::matches(m_pageText.value(row), q);
        }
        m_sections->item(row)->setHidden(!match);
        if (match && first < 0)
            first = row;
    }
    if (first >= 0 && (m_sections->currentRow() < 0 || m_sections->currentItem()->isHidden()))
        m_sections->setCurrentRow(first);
}

void SettingsDialog::refreshPlugins()
{
    const QTreeWidgetItem* current = m_pluginList->currentItem();
    const QString selected = current ? current->data(0, Qt::UserRole).toString() : QString();
    const QString selectedEffect = current && current->parent() ? current->data(0, Qt::UserRole + 1).toString() : QString();
    // Se conserva el desplazamiento: marcar o desmarcar una casilla no salta a la seleccionada.
    const QSignalBlocker block(m_pluginList);
    const int scroll = m_pluginList->verticalScrollBar()->value();
    m_pluginList->clear();
    // Las funciones de Kaint activadas (Spotify Controls, Barras de búsqueda), con un botoncito de
    // configuración al lado del nombre.
    for (const QString& feature : std::as_const(m_settings.kaintFeatures)) {
        if (!FeatureSettings::has(feature))
            continue;
        auto* item = new QTreeWidgetItem(m_pluginList);
        item->setText(1, tr("Kaint"));
        item->setText(2, tr("Activado"));
        item->setData(0, Qt::UserRole, QStringLiteral("kaint:") + feature);
        auto* cell = new QWidget(m_pluginList);
        auto* h = new QHBoxLayout(cell);
        h->setContentsMargins(4, 0, 0, 0);
        h->setSpacing(4);
        auto* icon = new QLabel(cell);
        icon->setPixmap(Icons::theme({"plugins", "application-x-addon"}).pixmap(16, 16));
        h->addWidget(icon);
        h->addWidget(new QLabel(FeatureSettings::name(feature), cell));
        auto* configure = new QToolButton(cell);
        configure->setIcon(Icons::theme({"configure", "settings-configure"}));
        configure->setIconSize(QSize(14, 14));
        configure->setAutoRaise(true);
        configure->setToolTip(tr("Configuración de %1").arg(FeatureSettings::name(feature)));
        connect(configure, &QToolButton::clicked, this, [this, feature] {
            if (FeatureSettings::edit(this, feature, m_settings))
                changed();
        });
        h->addWidget(configure);
        h->addStretch(1);
        m_pluginList->setItemWidget(item, 0, cell);
        if (QStringLiteral("kaint:") + feature == selected)
            m_pluginList->setCurrentItem(item);
    }
    for (const PluginInfo& p : PluginManager::instance()->plugins()) {
        const bool incompatible =
            !p.pending && p.effects.isEmpty() && p.fileTypes.isEmpty() && p.webOnlyEffects.isEmpty() && !p.errors.isEmpty();
        if (incompatible && !p.enabled && !m_showIncompatible->isChecked())
            continue;
        auto* item = new QTreeWidgetItem(m_pluginList);
        item->setText(0, p.name.isEmpty() ? p.file : p.name);
        item->setText(1, p.kind);
        QString state;
        if (p.pending)
            state = tr("Examinando…");
        else if (incompatible)
            state = tr("No compatible");
        else if (!p.enabled)
            state = tr("Desactivado");
        else if (!p.errors.isEmpty() && !p.loaded)
            state = tr("Error");
        else if (!p.errors.isEmpty())
            state = tr("Cargado con avisos");
        else if (!p.disabledEffects.isEmpty() && p.effectIds.size() == p.effects.size()) {
            int on = 0;
            for (const QString& e : p.effectIds)
                on += p.effectEnabled(e) ? 1 : 0;
            state = tr("%1 de %n efecto(s)", nullptr, int(p.effects.size())).arg(on);
        } else if (p.effects.isEmpty() && !p.fileTypes.isEmpty())
            state = tr("%n formato(s)", nullptr, int(p.fileTypes.size()));
        else if (p.effects.isEmpty() && !p.webOnlyEffects.isEmpty())
            state = tr("Solo en la versión web");
        else
            state = tr("%n efecto(s)", nullptr, int(p.effects.size()));
        item->setText(2, state);
        item->setIcon(0, Icons::theme(p.errors.isEmpty() ? std::initializer_list<const char*>{"plugins", "application-x-addon"}
                                                          : std::initializer_list<const char*>{"dialog-warning"}));
        if (incompatible && !p.enabled)
            item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
        else
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, p.enabled ? Qt::Checked : Qt::Unchecked);
        item->setData(0, Qt::UserRole, p.id);
        if (p.id == selected && selectedEffect.isEmpty())
            m_pluginList->setCurrentItem(item);
        // Sus efectos, cada uno con su casilla (como en Paint.NET). Con el complemento
        // desactivado se ven en gris, con lo que tenían marcado.
        for (int i = 0; i < p.effects.size() && i < p.effectIds.size(); ++i) {
            const QString& effectId = p.effectIds[i];
            auto* child = new QTreeWidgetItem(item);
            child->setText(0, p.effects[i]);
            child->setText(1, tr("Efecto"));
            const bool on = p.effectEnabled(effectId);
            child->setText(2, on ? tr("Activado") : tr("Desactivado"));
            const QImage icon = p.effectIcons.value(i);
            if (!icon.isNull())
                child->setIcon(0, QIcon(QPixmap::fromImage(icon)));
            child->setFlags((child->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsAutoTristate);
            if (!p.enabled || incompatible)
                child->setFlags(child->flags() & ~Qt::ItemIsEnabled);
            child->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
            child->setData(0, Qt::UserRole, p.id);
            child->setData(0, Qt::UserRole + 1, effectId);
            if (p.id == selected && effectId == selectedEffect)
                m_pluginList->setCurrentItem(child);
        }
        // paint.js: sus formatos de archivo y los efectos que solo funcionan en la versión web
        // (abren una ventana propia hecha para el navegador), sin casilla.
        auto infoChild = [&](const QString& name, const QString& type, const QString& childState, const QIcon& icon) {
            auto* child = new QTreeWidgetItem(item);
            child->setText(0, name);
            child->setText(1, type);
            child->setText(2, childState);
            child->setIcon(0, icon);
            child->setData(0, Qt::UserRole, p.id);
            child->setFlags(child->flags() & ~Qt::ItemIsUserCheckable);
            if (!p.enabled || incompatible)
                child->setFlags(child->flags() & ~Qt::ItemIsEnabled);
        };
        for (const QString& type : p.fileTypes)
            infoChild(type, tr("Formato"), p.loaded ? tr("En Abrir y Guardar como") : tr("Desactivado"),
                      Icons::theme({"image-x-generic", "document-open"}));
        for (int i = 0; i < p.webOnlyEffects.size(); ++i) {
            const QImage icon = p.webOnlyIcons.value(i);
            infoChild(p.webOnlyEffects[i], tr("Efecto"), tr("Solo en la versión web"),
                      icon.isNull() ? QIcon() : QIcon(QPixmap::fromImage(icon)));
            QTreeWidgetItem* child = item->child(item->childCount() - 1);
            child->setToolTip(0, tr("Abre una ventana propia hecha para el navegador, que la versión de escritorio de Kaint no puede "
                                    "mostrar. Úsalo en la versión web de Kaint."));
            child->setForeground(2, palette().color(QPalette::PlaceholderText));
        }
        item->setExpanded(!m_collapsedPlugins.contains(p.id));
    }
    if (!m_pluginList->currentItem() && m_pluginList->topLevelItemCount() > 0) {
        // Si se desmarcó el último efecto de la lista u otro que ya no está, el complemento.
        QTreeWidgetItem* fallback = m_pluginList->topLevelItem(0);
        for (int i = 0; i < m_pluginList->topLevelItemCount(); ++i)
            if (m_pluginList->topLevelItem(i)->data(0, Qt::UserRole).toString() == selected)
                fallback = m_pluginList->topLevelItem(i);
        m_pluginList->setCurrentItem(fallback);
    }
    showPluginDetails();
    m_openPluginFolder->setEnabled(m_pluginList->currentItem() != nullptr
                                   && !m_pluginList->currentItem()->data(0, Qt::UserRole).toString().startsWith(QLatin1String("kaint:")));
    m_pluginList->resizeColumnToContents(1);
    m_pluginList->resizeColumnToContents(2);
    m_pluginList->doItemsLayout();
    m_pluginList->verticalScrollBar()->setValue(scroll);
}

void SettingsDialog::addPlugins()
{
#ifdef KAINT_ANDROID
    // kaint.app: el selector de Android no conoce estas extensiones y no dejaba elegirlas: todos los
    // archivos (los que no sean complementos no se cargan).
    const QString filter;
#else
    const QString filter =
        tr("Complementos (*.dll *.so *.wasm *.cube *.3dl *.xmp *.paintjs);;Complementos de Paint.NET (*.dll);;Complementos de Kaint (*.so);;"
           "Filtros de PhotoCraft (*.wasm);;Looks y ajustes de LightCraft (*.cube *.3dl *.xmp);;Complementos de paint.js (*.paintjs)");
#endif
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Añadir complementos"), QDir::homePath(), filter);
    if (files.isEmpty())
        return;
    PluginManager* pm = PluginManager::instance();
    bool replace = false;
    const QStringList existing = pm->installedAlready(files);
    if (!existing.isEmpty()) {
        QStringList names;
        for (const QString& f : existing)
            names << PluginManager::displayFileName(f);
        const auto answer = QMessageBox::question(
            this, tr("Añadir complementos"),
            tr("Ya hay complementos con estos nombres:\n\n%1\n\n¿Quieres sustituirlos?").arg(names.join(QLatin1Char('\n'))),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
        if (answer == QMessageBox::Cancel)
            return;
        replace = answer == QMessageBox::Yes;
    }
    QStringList errors;
    const QStringList copied = pm->install(files, replace, &errors);
    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Añadir complementos"),
                             tr("No se pudieron copiar:\n\n%1").arg(errors.join(QLatin1Char('\n'))));
    if (copied.isEmpty())
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    pm->scan();
    // Los que se sustituyeron estando cargados, con la versión nueva.
    if (replace)
        for (const QString& f : existing)
            pm->reload(QFileInfo(pm->userPath() + QLatin1Char('/') + PluginManager::displayFileName(f)).absoluteFilePath());
    QApplication::restoreOverrideCursor();
    refreshPlugins();
    for (int i = 0; i < m_pluginList->topLevelItemCount(); ++i) {
        QTreeWidgetItem* item = m_pluginList->topLevelItem(i);
        if (copied.contains(item->data(0, Qt::UserRole).toString())) {
            m_pluginList->setCurrentItem(item);
            break;
        }
    }
}

void SettingsDialog::installDroppedPlugins(const QStringList& paths)
{
    PluginManager* pm = PluginManager::instance();
    const QStringList candidates = PluginManager::dropCandidates(paths);
    QHash<QString, PluginManager::Check> checked;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_pluginDropStatus->setText(tr("Comprobando los complementos…"));
    // Los rápidos aquí; los de Paint.NET, que examina el proceso auxiliar, en otro hilo (la ventana
    // sigue pintándose y dice por cuál va).
    QStringList slow;
    for (const QString& c : candidates) {
        if (PluginManager::isSlowCheck(c))
            slow << c;
        else
            checked.insert(c, pm->check(c));
    }
    if (!slow.isEmpty()) {
        std::atomic_int done{0};
        std::mutex mutex;
        QHash<QString, PluginManager::Check> results;
        std::thread worker([&] {
            for (const QString& s : std::as_const(slow)) {
                const PluginManager::Check r = pm->check(s);
                {
                    std::lock_guard lock(mutex);
                    results.insert(s, r);
                }
                ++done;
            }
        });
        while (done < slow.size()) {
            m_pluginDropStatus->setText(
                tr("Comprobando los complementos de Paint.NET (%1 de %2)…").arg(std::min(done.load() + 1, int(slow.size()))).arg(slow.size()));
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
        }
        worker.join();
        for (auto it = results.constBegin(); it != results.constEnd(); ++it)
            checked.insert(it.key(), it.value());
    }
    QApplication::restoreOverrideCursor();
    const PluginManager::DropPlan plan = pm->planDrop(paths, checked);
    const QString rejected = plan.rejected.isEmpty()
                                 ? QString()
                                 : tr("No se leyeron (no son complementos compatibles o están dañados): %1.")
                                       .arg(plan.rejected.mid(0, 8).join(QStringLiteral(", "))
                                            + (plan.rejected.size() > 8 ? tr(" y %n más", nullptr, int(plan.rejected.size() - 8)) : QString()));
    int plugins = 0;
    for (const auto& item : plan.copy)
        plugins += item.plugin ? 1 : 0;
    if (plugins == 0) {
        m_pluginDropStatus->setText(rejected.isEmpty() ? tr("No había complementos que añadir.") : rejected);
        return;
    }
    bool replace = false;
    const QStringList existing = pm->planConflicts(plan);
    if (!existing.isEmpty()) {
        const auto answer = QMessageBox::question(
            this, tr("Añadir complementos"),
            tr("Ya hay complementos con estos nombres:\n\n%1\n\n¿Quieres sustituirlos?").arg(existing.join(QLatin1Char('\n'))),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
        if (answer == QMessageBox::Cancel) {
            m_pluginDropStatus->clear();
            return;
        }
        replace = answer == QMessageBox::Yes;
    }
    QStringList errors;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QStringList copied = pm->installPlan(plan, replace, &errors);
    pm->scan();
    if (replace)
        for (const QString& target : existing)
            pm->reload(QFileInfo(QDir(pm->userPath()).filePath(target)).absoluteFilePath());
    QApplication::restoreOverrideCursor();
    refreshPlugins();
    for (int i = 0; i < m_pluginList->topLevelItemCount(); ++i)
        if (copied.contains(m_pluginList->topLevelItem(i)->data(0, Qt::UserRole).toString())) {
            m_pluginList->setCurrentItem(m_pluginList->topLevelItem(i));
            m_pluginList->scrollToItem(m_pluginList->topLevelItem(i));
            break;
        }
    QStringList lines{tr("Añadidos: %n complemento(s).", nullptr, int(copied.size()))};
    if (!rejected.isEmpty())
        lines << rejected;
    if (!errors.isEmpty())
        lines << tr("No se pudieron copiar: %1.").arg(errors.join(QStringLiteral(", ")));
    m_pluginDropStatus->setText(lines.join(QLatin1Char(' ')));
}

void SettingsDialog::showPluginDetails()
{
    QTreeWidgetItem* item = m_pluginList->currentItem();
    if (!item) {
        m_pluginDetails->setPlainText(tr("No hay complementos instalados."));
        return;
    }
    const QString id = item->data(0, Qt::UserRole).toString();
    if (m_openPluginFolder)
        m_openPluginFolder->setEnabled(!id.startsWith(QLatin1String("kaint:")));
    if (id.startsWith(QLatin1String("kaint:"))) {
        const QString feature = id.mid(6);
        m_pluginDetails->setPlainText(tr("%1\n\nIncluido en Kaint (sección Kaint de Explorar complementos). Se desactiva desde "
                                         "Explorar complementos; su configuración, con el botón de al lado del nombre.")
                                          .arg(FeatureSettings::name(feature)));
        return;
    }
    for (const PluginInfo& p : PluginManager::instance()->plugins()) {
        if (p.id != id)
            continue;
        QStringList lines;
        lines << QDir::toNativeSeparators(p.id) + (p.version.isEmpty() ? QString() : tr(", versión %1").arg(p.version));
        lines << QString();
        auto field = [&](const QString& name, const QString& value) {
            if (!value.isEmpty())
                lines << QStringLiteral("%1: %2").arg(name, value);
        };
        field(tr("Nombre"), p.name);
        field(tr("Tipo"), p.kind);
        field(tr("Versión"), p.version);
        field(tr("Autor"), p.author);
        field(tr("Derechos de autor"), p.copyright);
        field(tr("Licencia"), p.license);
        field(tr("Sitio web"), p.website);
        field(tr("Descripción"), p.description);
        if (p.kind == QLatin1String("Paint.NET"))
            lines << QString()
                  << tr("Complemento de terceros para Paint.NET, sin modificar: Kaint lo ejecuta con su capa de "
                        "compatibilidad. Su autor no participa en Kaint ni da soporte a este uso.");
        if (!p.effects.isEmpty()) {
            lines << QString() << tr("Efectos:");
            for (int i = 0; i < p.effects.size(); ++i) {
                const bool off = i < p.effectIds.size() && !p.effectEnabled(p.effectIds[i]);
                // Con el respaldo de Wine, los que se ejecutan con Wine.
                const bool wine = i < p.effectIds.size() && PdnBridge::wineFallback()
                                  && (p.wineEffectIds.contains(p.effectIds[i]) || PdnBridge::effectNeedsWine(p.effectIds[i]));
                lines << QStringLiteral("  ") + p.effects[i] + (off ? tr(" (desactivado)") : QString())
                             + (wine ? tr(" (con Wine)") : QString());
            }
        }
        if (!p.fileTypes.isEmpty())
            lines << QString() << tr("Formatos de archivo (en Abrir y Guardar como):") << QStringLiteral("  ") + p.fileTypes.join(QStringLiteral("\n  "));
        if (!p.webOnlyEffects.isEmpty())
            lines << QString()
                  << tr("Solo en la versión web de Kaint (abren una ventana propia hecha para el navegador):")
                  << QStringLiteral("  ") + p.webOnlyEffects.join(QStringLiteral("\n  "));
        if (p.kind == QLatin1String("paint.js"))
            lines << QString()
                  << tr("Complemento de paint.js: Kaint lo ejecuta con su propio motor de JavaScript, sin acceso a tus "
                        "archivos ni a internet.");
        if (!p.errors.isEmpty())
            lines << QString() << tr("Problemas:") << QStringLiteral("  ") + p.errors.join(QStringLiteral("\n  "));
        if (p.pending)
            lines << QString() << tr("Kaint está examinando este complemento…");
        else if (!p.enabled)
            lines << QString() << tr("Este complemento está desactivado. Marca la casilla para cargarlo.");
        m_pluginDetails->setPlainText(lines.join(QLatin1Char('\n')));
        return;
    }
}

// Personalización: en qué menú sale cada efecto (también los de los complementos), qué efectos se
// ocultan y qué herramientas hay en la ventana Herramientas y en qué orden.
QWidget* SettingsDialog::createCustomizePage(ToolManager* tools)
{
    m_toolManager = tools;
    PageBox page = makePage(this);
    Customization* custom = Customization::instance();
    page.layout->addWidget(wrapped(tr("Ordena los menús a tu gusto: mueve cualquier efecto (también los de los complementos) "
                                      "a Ajustes, a Efectos o a otro submenú, por ejemplo a Efectos > Desenfoques, u ocúltalo "
                                      "quitando su casilla. Debajo, las herramientas de la ventana Herramientas."),
                                   page.widget));

    page.layout->addWidget(sectionHeader(tr("Menús de efectos"), page.widget));
    m_effectMenus = new QTreeWidget(page.widget);
    m_effectMenus->setHeaderLabels({tr("Efecto"), tr("Complemento")});
    m_effectMenus->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_effectMenus->setMinimumHeight(240);
    m_effectMenus->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    page.layout->addWidget(m_effectMenus, 2);

    auto* effectButtons = new QHBoxLayout;
    auto* moveTo = new QPushButton(Icons::theme({"go-jump", "transform-move", "edit-move"}), tr("Mover a"), page.widget);
    moveTo->setToolTip(tr("Pasa los efectos elegidos a otro menú o submenú"));
    auto* moveMenu = new QMenu(moveTo);
    moveTo->setMenu(moveMenu);
    auto* resetSelected = new QPushButton(tr("Restablecer"), page.widget);
    resetSelected->setToolTip(tr("Devuelve los efectos elegidos a su sitio de siempre y los muestra"));
    auto* resetAll = new QPushButton(tr("Restablecer todo"), page.widget);
    resetAll->setToolTip(tr("Todos los efectos en su sitio de siempre, sin ninguno oculto"));
    effectButtons->addWidget(moveTo);
    effectButtons->addWidget(resetSelected);
    effectButtons->addStretch();
    effectButtons->addWidget(resetAll);
    page.layout->addLayout(effectButtons);

    auto selectedEffects = [this] {
        QStringList ids;
        for (QTreeWidgetItem* item : m_effectMenus->selectedItems())
            if (item->parent())
                ids << item->data(0, Qt::UserRole).toString();
        return ids;
    };
    auto syncButtons = [this, moveTo, resetSelected, resetAll, selectedEffects] {
        Q_UNUSED(this); // (en Android no se usa)
        const QStringList ids = selectedEffects();
        moveTo->setEnabled(!ids.isEmpty());
        bool changed = false;
        for (const QString& id : ids)
            changed = changed || Customization::instance()->isMoved(id) || Customization::instance()->isHidden(id);
        resetSelected->setEnabled(changed);
        resetAll->setEnabled(Customization::instance()->hasEffectChanges());
    };
    connect(m_effectMenus, &QTreeWidget::itemSelectionChanged, this, syncButtons);
    connect(m_effectMenus, &QTreeWidget::itemChanged, this, [](QTreeWidgetItem* item, int column) {
        if (column != 0 || !item->parent())
            return;
        Customization::instance()->setHidden({item->data(0, Qt::UserRole).toString()}, item->checkState(0) != Qt::Checked);
    });
    connect(moveMenu, &QMenu::aboutToShow, this, [this, moveMenu, selectedEffects] {
        // Ajustes, Efectos y cada submenú que hay (los de Kaint, los de los complementos y los
        // nuevos), y uno nuevo.
        moveMenu->clear();
        QStringList locations{QStringLiteral("adjustments"), QStringLiteral("effects")};
        QStringList submenus;
        for (const Effect* e : Effects::all()) {
            if (e->hidden())
                continue;
            for (const QString& loc : {Customization::defaultLocation(e), Customization::instance()->location(e)})
                if (loc.startsWith(QLatin1String("effects/")) && !submenus.contains(loc))
                    submenus << loc;
        }
        std::sort(submenus.begin(), submenus.end(), [](const QString& a, const QString& b) {
            return Customization::locationName(a).localeAwareCompare(Customization::locationName(b)) < 0;
        });
        auto addTarget = [this, moveMenu, selectedEffects](const QString& loc) {
            moveMenu->addAction(Customization::locationName(loc), this, [this, loc, selectedEffects] {
                Customization::instance()->setLocation(selectedEffects(), loc);
                refreshEffectMenus();
            });
        };
        for (const QString& loc : std::as_const(locations))
            addTarget(loc);
        moveMenu->addSeparator();
        for (const QString& loc : std::as_const(submenus))
            addTarget(loc);
        moveMenu->addSeparator();
        moveMenu->addAction(tr("Nuevo submenú de Efectos…"), this, [this, selectedEffects] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Nuevo submenú"), tr("Nombre del submenú de Efectos:"),
                                                       QLineEdit::Normal, QString(), &ok)
                                     .simplified()
                                     .remove(QLatin1Char('/'));
            if (!ok || name.isEmpty())
                return;
            Customization::instance()->setLocation(selectedEffects(),
                                                   QStringLiteral("effects/") + Customization::submenuKey(name));
            refreshEffectMenus();
        });
    });
    connect(resetSelected, &QPushButton::clicked, this, [this, selectedEffects] {
        Customization::instance()->resetEffects(selectedEffects());
        refreshEffectMenus();
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        Customization::instance()->resetEffects();
        refreshEffectMenus();
    });
    // (Al cambiar los complementos, la lista se rehace con schedulePluginRefresh.)
    connect(PluginManager::instance(), &PluginManager::changed, this, &SettingsDialog::schedulePluginRefresh);
    connect(custom, &Customization::effectMenusChanged, this, syncButtons);

    page.layout->addWidget(sectionHeader(tr("Ventana Herramientas"), page.widget));
    page.layout->addWidget(wrapped(tr("Quita la casilla de las herramientas que no uses y cambia su orden. Sus atajos de "
                                      "teclado siguen funcionando aunque estén ocultas."),
                                   page.widget));
    auto* toolsRow = new QHBoxLayout;
    m_toolOrder = new QListWidget(page.widget);
    m_toolOrder->setIconSize(QSize(20, 20));
    m_toolOrder->setMinimumHeight(220);
    m_toolOrder->setDragDropMode(QAbstractItemView::InternalMove);
    toolsRow->addWidget(m_toolOrder, 1);
    auto* toolButtons = new QVBoxLayout;
    auto* up = new QPushButton(Icons::theme({"go-up", "arrow-up"}), tr("Subir"), page.widget);
    auto* down = new QPushButton(Icons::theme({"go-down", "arrow-down"}), tr("Bajar"), page.widget);
    auto* resetTools = new QPushButton(tr("Restablecer"), page.widget);
    resetTools->setToolTip(tr("Todas las herramientas, en el orden de Paint.NET"));
    toolButtons->addWidget(up);
    toolButtons->addWidget(down);
    toolButtons->addStretch();
    toolButtons->addWidget(resetTools);
    toolsRow->addLayout(toolButtons);
    page.layout->addLayout(toolsRow);
    {
        // Las ventanas Herramientas y Capas (todo desactivado de fábrica).
        struct PanelOption {
            QString text;
            QString tip;
            bool (Customization::*get)() const;
            void (Customization::*set)(bool);
        };
        const QList<PanelOption> options{
            {tr("Ordenar las herramientas arrastrándolas en su ventana"),
             tr("La cabecera de la ventana Herramientas lleva un candado: ábrelo, arrastra cada herramienta a su sitio y "
                "ciérralo para que no se muevan sin querer."),
             &Customization::toolsDragOrder, &Customization::setToolsDragOrder},
            {tr("Botón de maximizar en la ventana Herramientas"),
             tr("Maximizada, ocupa todo el alto del área de trabajo con los iconos más grandes. También con doble clic en "
                "la cabecera."),
             &Customization::toolsMaximize, &Customization::setToolsMaximize},
            {tr("Colores principal y secundario en la ventana Herramientas"),
             tr("Debajo de las herramientas; un clic en uno lo elige con RGB, HSV o su valor hexadecimal."),
             &Customization::toolsColors, &Customization::setToolsColors},
            {tr("Botón de maximizar en la ventana Capas"),
             tr("Maximizada, ocupa todo el alto del área de trabajo (con su ancho). También con doble clic en la cabecera."),
             &Customization::layersMaximize, &Customization::setLayersMaximize},
        };
        QList<std::pair<QCheckBox*, bool (Customization::*)() const>> boxes;
        for (const PanelOption& o : options) {
            auto* box = new QCheckBox(o.text, page.widget);
            box->setToolTip(o.tip);
            box->setChecked((custom->*o.get)());
            const auto set = o.set;
            connect(box, &QCheckBox::toggled, this, [set](bool on) { (Customization::instance()->*set)(on); });
            page.layout->addWidget(box);
            boxes.append({box, o.get});
        }
        // También cambian desde el clic derecho de la ventana Herramientas.
        connect(custom, &Customization::panelOptionsChanged, this, [boxes] {
            for (const auto& [box, get] : boxes) {
                const QSignalBlocker block(box);
                box->setChecked((Customization::instance()->*get)());
            }
        });
    }
    auto saveOrder = [this] {
        QList<int> order;
        for (int i = 0; i < m_toolOrder->count(); ++i)
            order << m_toolOrder->item(i)->data(Qt::UserRole).toInt();
        Customization::instance()->setToolOrder(order);
    };
    auto move = [this, saveOrder](int delta) {
        const int row = m_toolOrder->currentRow();
        if (row < 0 || row + delta < 0 || row + delta >= m_toolOrder->count())
            return;
        const QSignalBlocker block(m_toolOrder);
        QListWidgetItem* item = m_toolOrder->takeItem(row);
        m_toolOrder->insertItem(row + delta, item);
        m_toolOrder->setCurrentRow(row + delta);
        saveOrder();
    };
    connect(up, &QPushButton::clicked, this, [move] { move(-1); });
    connect(down, &QPushButton::clicked, this, [move] { move(+1); });
    connect(resetTools, &QPushButton::clicked, this, [this] {
        Customization::instance()->resetTools();
        refreshToolOrder();
    });
    connect(m_toolOrder->model(), &QAbstractItemModel::rowsMoved, this, [saveOrder] { saveOrder(); });
    connect(m_toolOrder, &QListWidget::itemChanged, this, [](QListWidgetItem* item) {
        Customization::instance()->setToolHidden(item->data(Qt::UserRole).toInt(), item->checkState() != Qt::Checked);
    });
    refreshEffectMenus();
    refreshToolOrder();
    syncButtons();
    return page.widget;
}

void SettingsDialog::refreshEffectMenus()
{
    if (!m_effectMenus)
        return;
    QSet<QString> selected;
    for (QTreeWidgetItem* item : m_effectMenus->selectedItems())
        selected.insert(item->data(0, Qt::UserRole).toString());
    const int scroll = m_effectMenus->verticalScrollBar()->value();
    const QSignalBlocker block(m_effectMenus);
    m_effectMenus->clear();
    const Customization* custom = Customization::instance();
    // Agrupados como en los menús: Ajustes, Efectos y sus submenús, en orden alfabético.
    QMap<QString, QList<const Effect*>> groups;
    for (const Effect* e : Effects::all())
        if (!e->hidden())
            groups[custom->location(e)].append(e);
    QStringList order = groups.keys();
    std::sort(order.begin(), order.end(), [](const QString& a, const QString& b) {
        auto rank = [](const QString& l) { return l == QLatin1String("adjustments") ? 0 : l == QLatin1String("effects") ? 1 : 2; };
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        return Customization::locationName(a).localeAwareCompare(Customization::locationName(b)) < 0;
    });
    for (const QString& loc : std::as_const(order)) {
        auto* group = new QTreeWidgetItem(m_effectMenus);
        group->setText(0, Customization::locationName(loc));
        group->setData(0, Qt::UserRole, QStringLiteral("group:") + loc);
        group->setFlags(Qt::ItemIsEnabled);
        QFont bold = group->font(0);
        bold.setBold(true);
        group->setFont(0, bold);
        QList<const Effect*> effects = groups.value(loc);
        std::sort(effects.begin(), effects.end(), [](const Effect* a, const Effect* b) {
            return a->name().localeAwareCompare(b->name()) < 0;
        });
        for (const Effect* e : std::as_const(effects)) {
            auto* item = new QTreeWidgetItem(group);
            QString name = e->name();
            if (custom->isMoved(e->id()))
                name += tr("  (antes en %1)").arg(Customization::locationName(Customization::defaultLocation(e)));
            item->setText(0, name);
            item->setText(1, e->pluginName());
            QIcon icon = Icons::theme(Icons::effectIcon(e->id(), e->iconName()));
            if (icon.isNull() && !e->iconImage().isNull())
                icon = QIcon(QPixmap::fromImage(e->iconImage()));
            item->setIcon(0, icon);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(0, custom->isHidden(e->id()) ? Qt::Unchecked : Qt::Checked);
            item->setToolTip(0, tr("Quita la casilla para que no salga en los menús"));
            item->setData(0, Qt::UserRole, e->id());
            if (selected.contains(e->id()))
                item->setSelected(true);
        }
        group->setExpanded(true);
    }
    m_effectMenus->resizeColumnToContents(1);
    m_effectMenus->verticalScrollBar()->setValue(scroll);
}

void SettingsDialog::refreshToolOrder()
{
    if (!m_toolOrder || !m_toolManager)
        return;
    const QSignalBlocker block(m_toolOrder);
    const int current = m_toolOrder->currentItem() ? m_toolOrder->currentItem()->data(Qt::UserRole).toInt() : -1;
    m_toolOrder->clear();
    QList<int> defaults;
    for (Tool* t : m_toolManager->tools())
        defaults << int(t->id());
    for (int id : Customization::instance()->toolOrder(defaults)) {
        Tool* t = m_toolManager->tool(ToolId(id));
        if (!t)
            continue;
        auto* item = new QListWidgetItem(t->icon(), t->name(), m_toolOrder);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(Customization::instance()->isToolHidden(id) ? Qt::Unchecked : Qt::Checked);
        item->setData(Qt::UserRole, id);
        if (id == current)
            m_toolOrder->setCurrentItem(item);
    }
}

QWidget* SettingsDialog::createCollabPage()
{
    // Configuración y sesión del modo colaborativo (se guarda aparte: Collab::Settings). Dos vistas
    // con las mismas opciones: la simplificada (por secciones, con las explicaciones a la vista) y la
    // compacta (todo junto en formularios, con las explicaciones en las descripciones emergentes).
    PageBox page = makePage(this);
    CollabController* collab = CollabController::instance();
    auto settings = std::make_shared<Collab::Settings>(collab ? collab->settings() : Collab::Settings::load());
    const std::function<void()> apply = [collab, settings] {
        if (collab)
            collab->applySettings(*settings);
        else
            settings->save();
    };
    // Lo que se cambie en otro sitio (la ventana de la sesión) no se pisa.
    if (collab)
        connect(collab, &CollabController::changed, page.widget, [collab, settings] { *settings = collab->settings(); });

    auto* viewRow = new QHBoxLayout;
    viewRow->setSpacing(0);
    viewRow->addWidget(new QLabel(tr("Vista:"), page.widget));
    viewRow->addSpacing(8);
    auto* simple = new QPushButton(tr("Simplificada"), page.widget);
    simple->setToolTip(tr("Por secciones, con las explicaciones a la vista y lo que menos se cambia en «Más opciones»."));
    auto* compact = new QPushButton(tr("Compacta"), page.widget);
    compact->setToolTip(tr("Todas las opciones juntas en formularios; las explicaciones, en las descripciones emergentes."));
    for (QPushButton* b : {simple, compact}) {
        b->setCheckable(true);
        b->setAutoExclusive(true);
        viewRow->addWidget(b);
    }
    simple->setChecked(!settings->compactView);
    compact->setChecked(settings->compactView);
    viewRow->addStretch();
    page.layout->addLayout(viewRow);

    auto* holder = new QWidget(page.widget);
    auto* holderLayout = new QVBoxLayout(holder);
    holderLayout->setContentsMargins(0, 0, 0, 0);
    page.layout->addWidget(holder);
    page.layout->addStretch();
    auto shown = std::make_shared<QPointer<QWidget>>();
    const std::function<void()> build = [this, holder, holderLayout, shown, settings, apply] {
        if (*shown) {
            (*shown)->hide();
            (*shown)->deleteLater();
        }
        QWidget* view = createCollabView(holder, settings, apply);
        holderLayout->addWidget(view);
        *shown = view;
    };
    auto choose = [settings, apply, build](bool compactView) {
        if (settings->compactView == compactView)
            return;
        settings->compactView = compactView;
        apply();
        build();
    };
    connect(simple, &QPushButton::toggled, this, [choose](bool on) {
        if (on)
            choose(false);
    });
    connect(compact, &QPushButton::toggled, this, [choose](bool on) {
        if (on)
            choose(true);
    });
    build();
    return page.widget;
}

QWidget* SettingsDialog::createCollabView(QWidget* parent, const std::shared_ptr<Collab::Settings>& settings,
                                          const std::function<void()>& apply)
{
    using Collab::Access;
    using Collab::Mode;
    CollabController* collab = CollabController::instance();
    const bool compact = settings->compactView;
    auto* view = new QWidget(parent);
    auto* layout = new QVBoxLayout(view);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(compact ? 4 : 12);

    // Una sección: en la compacta, un título con una línea; en la simplificada, un recuadro.
    auto section = [&](const QString& title) -> QVBoxLayout* {
        if (compact) {
            layout->addWidget(sectionHeader(title, view));
            auto* l = new QVBoxLayout;
            l->setSpacing(6);
            layout->addLayout(l);
            return l;
        }
        auto* box = new QGroupBox(title, view);
        auto* l = new QVBoxLayout(box);
        l->setContentsMargins(12, 12, 12, 12);
        l->setSpacing(6);
        layout->addWidget(box);
        return l;
    };
    // El nombre de un campo en la simplificada (encima, en negrita).
    auto heading = [](const QString& text, QWidget* parentWidget) {
        auto* l = new QLabel(text, parentWidget);
        QFont f = l->font();
        f.setBold(true);
        l->setFont(f);
        return l;
    };
    // Una explicación: a la vista en la simplificada; en la compacta, solo si se pide.
    auto note = [](const QString& text, QWidget* parentWidget, int indent = 0) {
        QLabel* l = wrapped(text, parentWidget);
        l->setContentsMargins(indent, 0, 0, 4);
        return l;
    };
    // Varios widgets en una fila.
    auto row = [](QWidget* parentWidget, std::initializer_list<QWidget*> widgets, bool stretch = true) {
        auto* w = new QWidget(parentWidget);
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        for (QWidget* x : widgets) {
            x->setParent(w);
            l->addWidget(x);
        }
        if (stretch)
            l->addStretch();
        return w;
    };
    // En la simplificada: nombre encima, el campo y su explicación; en la compacta, una fila del
    // formulario (y la explicación como descripción emergente).
    auto field = [&](QVBoxLayout* into, QFormLayout*& form, const QString& label, QWidget* w, const QString& help) {
        if (compact) {
            if (!form) {
                form = new QFormLayout;
                into->addLayout(form);
            }
            if (!help.isEmpty())
                w->setToolTip(help);
            form->addRow(label, w);
            return;
        }
        form = nullptr;
        into->addWidget(heading(label.endsWith(QLatin1Char(':')) ? label.chopped(1) : label, view));
        into->addWidget(w);
        if (!help.isEmpty())
            into->addWidget(note(help, view));
    };
    // Una casilla de la configuración.
    auto option = [&](QVBoxLayout* into, const QString& text, bool Collab::Settings::*member, const QString& help) {
        auto* c = new QCheckBox(text, view);
        c->setChecked((*settings).*member);
        connect(c, &QCheckBox::toggled, view, [settings, apply, member](bool on) {
            (*settings).*member = on;
            apply();
        });
        into->addWidget(c);
        if (compact)
            c->setToolTip(help);
        else if (!help.isEmpty())
            into->addWidget(note(help, view, 22));
        return c;
    };
    auto bigger = [compact](QPushButton* b) {
        if (!compact) {
            b->setIconSize(QSize(20, 20));
            b->setMinimumHeight(b->sizeHint().height() + 6);
        }
        return b;
    };
    const QString modeText[] = {tr("P2P (por Internet)"), tr("Red local (LAN)")};

    // --- Sesión -----------------------------------------------------------------------------
    QVBoxLayout* sessionBox = section(tr("Sesión"));
    if (!compact)
        sessionBox->addWidget(note(tr("Edita la imagen actual con otras personas: tú la hospedas y los demás se unen desde Kaint "
                                      "o desde Kaint para la web. Solo tú guardas la imagen; los invitados pueden exportar una "
                                      "copia."),
                                   view));
    // Conexión: P2P (la predeterminada) o red local.
    auto* modeP2P = new QRadioButton(modeText[0], view);
    auto* modeLan = new QRadioButton(modeText[1], view);
    modeP2P->setToolTip(tr("Con cualquiera, esté donde esté: le das el código de la sesión y la imagen va directa de un "
                           "equipo a otro."));
    modeLan->setToolTip(tr("Con los equipos de tu misma red (casa, oficina, clase): te encuentran en la lista de sesiones "
                           "cercanas o por tu dirección IP."));
    auto* modeGroup = new QButtonGroup(view);
    modeGroup->addButton(modeP2P, int(Mode::P2P));
    modeGroup->addButton(modeLan, int(Mode::Lan));
    (settings->mode == Mode::Lan ? modeLan : modeP2P)->setChecked(true);
    if (compact) {
        auto* form = new QFormLayout;
        form->addRow(tr("Conexión:"), row(view, {modeP2P, modeLan}));
        sessionBox->addLayout(form);
    } else {
        sessionBox->addWidget(heading(tr("Conexión"), view));
        sessionBox->addWidget(modeP2P);
        sessionBox->addWidget(note(modeP2P->toolTip(), view, 22));
        sessionBox->addWidget(modeLan);
        sessionBox->addWidget(note(modeLan->toolTip(), view, 22));
    }

    auto* statusRow = new QHBoxLayout;
    if (!compact) {
        auto* icon = new QLabel(view);
        icon->setPixmap(Icons::theme(QStringLiteral("collab")).pixmap(32, 32));
        icon->setAlignment(Qt::AlignTop);
        statusRow->addWidget(icon);
    }
    auto* status = wrapped(QString(), view);
    QFont statusFont = status->font();
    statusFont.setBold(true);
    status->setFont(statusFont);
    statusRow->addWidget(status, 1);
    sessionBox->addLayout(statusRow);

    auto* buttons = new QWidget(view);
    auto* flow = new FlowLayout(buttons, 6, 6);
    flow->setContentsMargins(0, 0, 0, 0);
    auto* hostButton = bigger(new QPushButton(Icons::theme(QStringLiteral("collab")), tr("Hospedar la imagen actual"), buttons));
    auto* joinButton = bigger(new QPushButton(Icons::theme({"network-connect", "go-next"}), tr("Unirse a una sesión…"), buttons));
    auto* windowButton = bigger(new QPushButton(tr("Ventana de la sesión"), buttons));
    auto* leaveButton = bigger(new QPushButton(buttons));
    for (QPushButton* b : {hostButton, joinButton, windowButton, leaveButton})
        flow->addWidget(b);
    sessionBox->addWidget(buttons);

    // El código de la sesión P2P (al hospedar) y las direcciones de la red local.
    auto* codeBox = new QWidget(view);
    {
        auto* l = new QVBoxLayout(codeBox);
        l->setContentsMargins(0, compact ? 0 : 6, 0, 0);
        l->addWidget(compact ? new QLabel(tr("Código de la sesión:"), codeBox) : heading(tr("Código de la sesión"), codeBox));
    }
    auto* code = new Collab::AddressView(Collab::AddressView::Kind::Code, codeBox);
    codeBox->layout()->addWidget(code);
    codeBox->layout()->addWidget(note(tr("Dáselo a quien quieras invitar: lo escribe en Archivo > Colaboración > P2P > Unirse "
                                         "con un código."),
                                      codeBox));
    sessionBox->addWidget(codeBox);

    auto* lanBox = new QWidget(view);
    auto* lanGrid = new QGridLayout(lanBox);
    lanGrid->setContentsMargins(0, compact ? 0 : 6, 0, 0);
    auto* ownLabel = compact ? new QLabel(tr("Tu dirección:"), lanBox) : heading(tr("Tu dirección en la red local"), lanBox);
    auto* own = new Collab::AddressView(Collab::AddressView::Kind::Address, lanBox);
    auto* webLabel = compact ? new QLabel(tr("Desde un navegador:"), lanBox) : heading(tr("Desde un navegador"), lanBox);
    auto* web = new Collab::AddressView(Collab::AddressView::Kind::Address, lanBox);
    if (compact) {
        lanGrid->addWidget(ownLabel, 0, 0);
        lanGrid->addWidget(own, 0, 1);
        lanGrid->addWidget(webLabel, 1, 0);
        lanGrid->addWidget(web, 1, 1);
        lanGrid->setColumnStretch(1, 1);
    } else {
        lanGrid->addWidget(ownLabel, 0, 0);
        lanGrid->addWidget(own, 1, 0);
        lanGrid->addWidget(webLabel, 2, 0);
        lanGrid->addWidget(web, 3, 0);
        lanGrid->addWidget(note(tr("Los demás te encuentran en Archivo > Colaboración > Red local > Unirse a una sesión (en la "
                                   "lista de sesiones cercanas) o escribiendo esta dirección."),
                                lanBox),
                           4, 0);
    }
    sessionBox->addWidget(lanBox);
    auto* hint = note(Collab::AddressView::hint(), view);
    hint->setForegroundRole(QPalette::PlaceholderText);
    sessionBox->addWidget(hint);

    auto refreshSession = [=] {
        const bool active = collab && collab->isActive();
        const Collab::Session* s = active ? collab->session() : nullptr;
        const bool hosting = active && collab->isHosting();
        status->setText(collab ? collab->statusText() : tr("No disponible."));
        const Mode mode = s ? s->connection() : settings->mode;
        hostButton->setEnabled(collab && !active);
        joinButton->setEnabled(collab && !active);
        joinButton->setText(settings->mode == Mode::P2P ? tr("Unirse con un código…") : tr("Unirse a una sesión…"));
        windowButton->setVisible(active);
        leaveButton->setVisible(active);
        leaveButton->setText(hosting ? tr("Terminar la sesión") : tr("Salir de la sesión"));
        modeP2P->setEnabled(!active);
        modeLan->setEnabled(!active);
        // P2P: el código, mientras se hospeda. Red local: la dirección de este equipo.
        codeBox->setVisible(hosting && mode == Mode::P2P);
        code->setAddress(hosting ? s->sessionCode() : QString());
        lanBox->setVisible(mode == Mode::Lan);
        const QString first = Collab::lanAddresses().value(0);
        const int port = hosting ? s->port() : settings->port;
        const bool serveWeb = hosting ? s->servesWeb() : settings->serveWeb;
        own->setAddress(first.isEmpty() ? QString() : QStringLiteral("%1:%2").arg(first).arg(port));
        web->setAddress(first.isEmpty() ? QString() : QStringLiteral("http://%1:%2/").arg(first).arg(port));
        webLabel->setVisible(serveWeb && !first.isEmpty());
        web->setVisible(serveWeb && !first.isEmpty());
        hint->setVisible(codeBox->isVisibleTo(view) || lanBox->isVisibleTo(view));
    };
    if (collab) {
        connect(hostButton, &QPushButton::clicked, view, [collab, settings] { collab->hostCurrent(settings->mode); });
        connect(joinButton, &QPushButton::clicked, view, [collab, settings] { collab->showJoinDialog(settings->mode); });
        connect(windowButton, &QPushButton::clicked, view, [collab] { collab->showSessionWindow(); });
        connect(leaveButton, &QPushButton::clicked, view, [collab] { collab->leave(true); });
        connect(collab, &CollabController::changed, view, refreshSession);
    }

    // --- Tú ---------------------------------------------------------------------------------
    QVBoxLayout* profileBox = section(tr("Tú"));
    QFormLayout* form = nullptr;
    auto* name = new QLineEdit(settings->name, view);
    name->setPlaceholderText(Collab::Settings().displayName());
    name->setMaxLength(40);
    field(profileBox, form, tr("Nombre en pantalla:"), name, tr("Así te ven los demás: junto a tu puntero y en la lista de participantes."));
    connect(name, &QLineEdit::editingFinished, view, [=] {
        if (settings->name == name->text().trimmed())
            return;
        settings->name = name->text().trimmed();
        apply();
    });
    auto* ownColor = new QCheckBox(tr("Color propio"), view);
    auto* color = new ColorButton(view);
    color->setColor(settings->color.isValid() ? settings->color : Collab::peerColor(1));
    ownColor->setChecked(settings->color.isValid());
    color->setEnabled(ownColor->isChecked());
    field(profileBox, form, tr("Color del puntero:"), row(view, {ownColor, color}),
          tr("Sin marcar, el anfitrión te da uno que no use nadie más."));
    auto applyColor = [=] {
        color->setEnabled(ownColor->isChecked());
        settings->color = ownColor->isChecked() ? color->color() : QColor();
        apply();
    };
    connect(ownColor, &QCheckBox::toggled, view, applyColor);
    connect(color, &ColorButton::colorChanged, view, applyColor);

    auto* idLabel = new QLabel(Collab::deviceCode(), view);
    QFont mono = idLabel->font();
    mono.setFamily(QStringLiteral("monospace"));
    mono.setStyleHint(QFont::Monospace);
    mono.setBold(true);
    idLabel->setFont(mono);
    idLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* copyId = new QPushButton(Icons::theme({"edit-copy"}), tr("Copiar"), view);
    auto* newId = new QPushButton(Icons::theme({"view-refresh"}), tr("Generar otro"), view);
    const QString idHelp = tr("Para entrar en una sesión que solo admite equipos autorizados, dale este ID al anfitrión. El ID no "
                              "viaja por la red: el equipo demuestra que lo tiene sin enviarlo.");
    field(profileBox, form, tr("ID de este equipo:"), row(view, {idLabel, copyId, newId}), idHelp);
    if (compact)
        profileBox->addWidget(note(idHelp, view));
    connect(copyId, &QPushButton::clicked, view, [copyId] {
        QApplication::clipboard()->setText(Collab::deviceCode());
        copyId->setText(tr("Copiado"));
        QTimer::singleShot(1500, copyId, [copyId] { copyId->setText(tr("Copiar")); });
    });
    connect(newId, &QPushButton::clicked, view, [this, idLabel] {
        TaskDialog ask(tr("Generar otro ID"), Icons::theme({"view-refresh"}), QImage(),
                       tr("Los anfitriones que tengan el ID actual en su lista dejarán de reconocer este equipo."), this);
        const int yes = ask.addChoice(Icons::theme({"view-refresh"}), tr("Generar otro"), tr("Cambiar el ID de este equipo."));
        ask.addChoice(Icons::theme({"dialog-cancel"}), tr("Cancelar"), tr("Conservar el ID actual."), true);
        if (ask.choose() == yes)
            idLabel->setText(Collab::regenerateDeviceCode());
    });

    // --- Al hospedar --------------------------------------------------------------------------
    QVBoxLayout* hostBox = section(tr("Al hospedar"));
    form = nullptr;
    auto* sessionName = new QLineEdit(settings->sessionName, view);
    sessionName->setPlaceholderText(tr("Sesión de %1").arg(settings->displayName()));
    sessionName->setMaxLength(60);
    field(hostBox, form, tr("Nombre de la sesión:"), sessionName, tr("El que ven los demás al unirse y en la lista de sesiones cercanas."));
    connect(sessionName, &QLineEdit::editingFinished, view, [=] {
        settings->sessionName = sessionName->text().trimmed();
        apply();
    });

    // Quién puede entrar: una lista en la compacta; opciones con su explicación en la simplificada.
    struct AccessChoice {
        Access access;
        QString title;
        QString help;
    };
    const AccessChoice accessChoices[] = {
        {Access::Free, tr("Libre"), tr("Cualquiera que tenga el código o esté en tu red puede entrar.")},
        {Access::Approve, tr("Con permiso"), tr("Te avisa cuando alguien quiere entrar y tú decides si pasa.")},
        {Access::Password, tr("Con contraseña"), tr("Solo entra quien sepa la contraseña.")},
        {Access::Ids, tr("Solo equipos autorizados"), tr("Solo entran los equipos cuyo ID agregues a la lista.")},
    };
    auto* password = new QLineEdit(settings->password, view);
    password->setEchoMode(QLineEdit::Password);
    password->setPlaceholderText(tr("Contraseña de la sesión"));
    auto* showPassword = password->addAction(Icons::theme({"visibility", "view-visible", "layer-visible-on"}), QLineEdit::TrailingPosition);
    showPassword->setCheckable(true);
    showPassword->setToolTip(tr("Mostrar"));
    connect(showPassword, &QAction::toggled, password,
            [password](bool on) { password->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password); });
    connect(password, &QLineEdit::editingFinished, view, [=] {
        settings->password = password->text();
        apply();
    });

    // Equipos autorizados: ID y un nombre para reconocerlo.
    auto* idsBox = new QWidget(view);
    auto* idsLayout = new QVBoxLayout(idsBox);
    idsLayout->setContentsMargins(compact ? 0 : 22, 0, 0, 0);
    auto* idsTitle = compact ? new QLabel(tr("Equipos autorizados (también entran sin esperar con «Con permiso»):"), idsBox)
                             : heading(tr("Equipos autorizados"), idsBox);
    idsLayout->addWidget(idsTitle);
    QLabel* idsNote = compact ? nullptr : note(QString(), idsBox);
    if (idsNote)
        idsLayout->addWidget(idsNote);
    auto* ids = new QTreeWidget(idsBox);
    ids->setRootIsDecorated(false);
    ids->setHeaderLabels({tr("ID"), tr("Nombre")});
    ids->setMinimumHeight(compact ? 90 : 110);
    ids->setMaximumHeight(160);
    idsLayout->addWidget(ids);
    auto* addId = new QPushButton(Icons::theme({"list-add"}), tr("Agregar…"), idsBox);
    auto* removeId = new QPushButton(Icons::theme({"list-remove"}), tr("Quitar"), idsBox);
    idsLayout->addWidget(row(idsBox, {addId, removeId}));
    auto fillIds = [=] {
        ids->clear();
        for (const QString& line : std::as_const(settings->allowedIds)) {
            auto* item = new QTreeWidgetItem(ids);
            item->setText(0, line.section(QLatin1Char(' '), 0, 0));
            item->setText(1, line.section(QLatin1Char(' '), 1).trimmed());
        }
    };
    fillIds();
    connect(addId, &QPushButton::clicked, view, [=, this] {
        bool ok = false;
        const QString idCode = QInputDialog::getText(this, tr("Agregar equipo"), tr("ID del equipo (lo ve en Configuración > Colaboración):"),
                                                     QLineEdit::Normal, QString(), &ok)
                                   .trimmed()
                                   .toUpper();
        if (!ok || idCode.isEmpty())
            return;
        if (Collab::normalizedCode(idCode).size() != 12) {
            QMessageBox::warning(this, tr("Agregar equipo"), tr("El ID tiene 12 letras y números, como ABCD-EFGH-JKLM."));
            return;
        }
        const QString who = QInputDialog::getText(this, tr("Agregar equipo"), tr("Nombre para reconocerlo (opcional):")).trimmed();
        const QString n = Collab::normalizedCode(idCode);
        const QString pretty = n.left(4) + QLatin1Char('-') + n.mid(4, 4) + QLatin1Char('-') + n.mid(8, 4);
        settings->allowedIds.append(who.isEmpty() ? pretty : pretty + QLatin1Char(' ') + who);
        fillIds();
        apply();
    });
    connect(removeId, &QPushButton::clicked, view, [=] {
        const int index = ids->currentItem() ? ids->indexOfTopLevelItem(ids->currentItem()) : -1;
        if (index < 0)
            return;
        settings->allowedIds.removeAt(index);
        fillIds();
        apply();
    });

    QComboBox* accessCombo = nullptr;
    QWidget* passwordWrap = nullptr;
    // Lo que depende de quién puede entrar (se completa más abajo).
    auto syncAccess = std::make_shared<std::function<void()>>();
    if (compact) {
        accessCombo = new QComboBox(view);
        for (const AccessChoice& c : accessChoices) {
            accessCombo->addItem(c.title, int(c.access));
            accessCombo->setItemData(accessCombo->count() - 1, c.help, Qt::ToolTipRole);
        }
        accessCombo->setCurrentIndex(accessCombo->findData(int(settings->access)));
        field(hostBox, form, tr("Quién puede entrar:"), accessCombo, QString());
        field(hostBox, form, tr("Contraseña:"), password, QString());
        hostBox->addWidget(idsBox);
    } else {
        hostBox->addWidget(heading(tr("¿Quién puede entrar?"), view));
        auto* group = new QButtonGroup(view);
        for (const AccessChoice& c : accessChoices) {
            auto* radio = new QRadioButton(c.title, view);
            group->addButton(radio, int(c.access));
            radio->setChecked(settings->access == c.access);
            hostBox->addWidget(radio);
            hostBox->addWidget(note(c.help, view, 22));
            if (c.access == Access::Password) {
                passwordWrap = new QWidget(view);
                auto* l = new QHBoxLayout(passwordWrap);
                l->setContentsMargins(22, 0, 0, 6);
                password->setParent(passwordWrap);
                password->setMaximumWidth(320);
                l->addWidget(password);
                l->addStretch();
                hostBox->addWidget(passwordWrap);
            }
        }
        hostBox->addWidget(idsBox);
        connect(group, &QButtonGroup::idClicked, view, [settings, apply, syncAccess](int id) {
            settings->access = Access(id);
            apply();
            (*syncAccess)();
        });
    }
    *syncAccess = [=] {
        const Access a = settings->access;
        const bool listUsed = a == Access::Ids || a == Access::Approve;
        if (compact) {
            password->setEnabled(a == Access::Password);
            idsBox->setEnabled(listUsed);
        } else {
            passwordWrap->setVisible(a == Access::Password);
            idsBox->setVisible(listUsed);
            idsNote->setText(a == Access::Ids ? tr("Solo entran estos equipos. Cada persona ve el ID de su equipo en Configuración > "
                                                   "Colaboración.")
                                              : tr("Estos equipos entran sin esperar a que los apruebes."));
        }
    };
    if (accessCombo)
        connect(accessCombo, &QComboBox::currentIndexChanged, view, [=] {
            settings->access = Access(accessCombo->currentData().toInt());
            apply();
            (*syncAccess)();
        });
    (*syncAccess)();

    // Cómo llegan los cambios de los invitados.
    QVBoxLayout* changesBox = compact ? hostBox : section(tr("Cambios de los invitados"));
    option(changesBox, tr("Edición en tiempo real"), &Collab::Settings::realtime,
           tr("Los invitados (con Kaint o con Kaint para la web) cambian la imagen al momento. Sin marcar, sugieren sus cambios "
              "para que los aceptes."));
    option(changesBox, tr("Aceptar automáticamente los cambios sugeridos"), &Collab::Settings::autoAccept,
           tr("Lo que sugieran los invitados se aplica a la imagen sin preguntar."));
    changesBox->addWidget(note(tr("En tiempo real también entre Kaint y Kaint para la web. Con confirmaciones, el invitado edita "
                                  "un borrador con su propio historial y lo sugiere; al aceptarlo, el cambio aparece para todos y "
                                  "en tu historial como «Cambio hecho por…»."),
                               view));

    // --- Más opciones: P2P, red local y la vista -----------------------------------------------
    QVBoxLayout* moreBox = layout;
    QWidget* more = nullptr;
    if (!compact) {
        auto* toggle = new QToolButton(view);
        toggle->setText(tr("Más opciones"));
        toggle->setCheckable(true);
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setArrowType(Qt::RightArrow);
        toggle->setAutoRaise(true);
        toggle->setObjectName(QStringLiteral("collabMoreToggle"));
        layout->addWidget(toggle);
        more = new QWidget(view);
        moreBox = new QVBoxLayout(more);
        moreBox->setContentsMargins(0, 0, 0, 0);
        moreBox->setSpacing(12);
        more->setVisible(false);
        layout->addWidget(more);
        connect(toggle, &QToolButton::toggled, more, [toggle, more](bool on) {
            toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
            more->setVisible(on);
        });
    }
    // «Configuración P2P…» y «Configuración LAN…» (Archivo > Colaboración) llevan a su sección.
    auto moreSection = [&](const QString& title, const QString& id = QString()) -> QVBoxLayout* {
        if (compact) {
            QVBoxLayout* l = section(title);
            if (!id.isEmpty() && layout->count() > 1)
                if (QWidget* header = layout->itemAt(layout->count() - 2)->widget())
                    header->setObjectName(id);
            return l;
        }
        auto* box = new QGroupBox(title, more);
        box->setObjectName(id);
        auto* l = new QVBoxLayout(box);
        l->setContentsMargins(12, 12, 12, 12);
        l->setSpacing(6);
        moreBox->addWidget(box);
        return l;
    };
    // Listas de servidores: uno por línea, con un botón para volver a los predeterminados.
    auto serverList = [&](QVBoxLayout* into, const QString& label, QStringList Collab::Settings::*member,
                          const QStringList& defaults, const QString& help) {
        auto* edit = new QPlainTextEdit(((*settings).*member).join(QLatin1Char('\n')), view);
        edit->setMaximumHeight(edit->fontMetrics().lineSpacing() * 4 + 12);
        edit->setLineWrapMode(QPlainTextEdit::NoWrap);
        auto* reset = new QPushButton(tr("Restablecer"), view);
        reset->setToolTip(tr("Volver a los predeterminados."));
        into->addWidget(compact ? new QLabel(label, view) : heading(label.endsWith(QLatin1Char(':')) ? label.chopped(1) : label, view));
        into->addWidget(edit);
        into->addWidget(row(view, {reset}));
        if (compact)
            edit->setToolTip(help);
        else
            into->addWidget(note(help, view));
        auto store = [=] {
            QStringList lines;
            for (const QString& line : edit->toPlainText().split(QLatin1Char('\n')))
                if (!line.trimmed().isEmpty())
                    lines << line.trimmed();
            if (lines == (*settings).*member)
                return;
            (*settings).*member = lines;
            apply();
        };
        // Al salir del campo (QPlainTextEdit no tiene editingFinished).
        edit->installEventFilter(new FocusOutFilter(edit, store));
        connect(reset, &QPushButton::clicked, view, [=] {
            edit->setPlainText(defaults.join(QLatin1Char('\n')));
            store();
        });
    };

    QVBoxLayout* p2pBox = moreSection(tr("P2P (por Internet)"), QStringLiteral("collabP2PSection"));
    p2pBox->addWidget(note(tr("Los servidores de señalización solo presentan a los equipos (como los rastreadores de WebTorrent): "
                              "la imagen va directa de un equipo a otro, cifrada. El código de la sesión no viaja: solo su "
                              "huella."),
                           view));
    serverList(p2pBox, tr("Servidores de señalización:"), &Collab::Settings::signalServers, Collab::defaultSignalServers(),
               tr("Direcciones wss:// de rastreadores de WebTorrent o de tools/collab-server.mjs (ws://equipo:47913/signal), una "
                  "por línea. Todos los de una sesión tienen que usar al menos uno en común."));
    serverList(p2pBox, tr("Servidores STUN y TURN:"), &Collab::Settings::iceServers, Collab::defaultIceServers(),
               tr("Ayudan a atravesar los routers. «stun:servidor:puerto» o, si una red no deja conectar directamente, un TURN: "
                  "«turn:usuario:contraseña@servidor:puerto»."));

    QVBoxLayout* lanSection = moreSection(tr("Red local (LAN)"), QStringLiteral("collabLanSection"));
    form = nullptr;
    auto* port = new QSpinBox(view);
    port->setRange(1024, 65535);
    port->setValue(settings->port);
    field(lanSection, form, tr("Puerto:"), port,
          tr("Puerto TCP de la sesión en la red local (por defecto %1). Se aplica a la próxima sesión.").arg(Collab::kDefaultPort));
    if (!compact)
        port->setMaximumWidth(120);
    connect(port, &QSpinBox::valueChanged, view, [=](int v) {
        settings->port = v;
        apply();
        refreshSession();
    });
    option(lanSection, tr("Anunciar la sesión en la red local"), &Collab::Settings::announce,
           tr("Aparece al buscar sesiones cercanas. Sin marcar, solo se puede entrar escribiendo la dirección."));
    QCheckBox* serveWeb = option(lanSection, tr("Permitir unirse desde el navegador"), &Collab::Settings::serveWeb,
                                 tr("Los navegadores de la red abren Kaint para la web desde la dirección de la sesión (si está "
                                    "instalado junto a Kaint)."));
    connect(serveWeb, &QCheckBox::toggled, view, refreshSession);

    QVBoxLayout* viewSection = moreSection(tr("Vista"));
    option(viewSection, tr("Mostrar los punteros de los demás"), &Collab::Settings::showCursors,
           tr("Un triángulo del color de cada participante, con su nombre y el icono de su herramienta."));
    option(viewSection, tr("Ver en vivo lo que dibujan los demás"), &Collab::Settings::liveStrokes,
           tr("Mientras alguien pinta, traza una línea o una forma, se ve un esbozo bajo su puntero hasta que llega el "
              "cambio (con los pinceles, el lápiz, la goma, las líneas y las formas)."));
    QVBoxLayout* chatSection = moreSection(tr("Chat"));
    option(chatSection, tr("Chat de la sesión"), &Collab::Settings::chat,
           tr("Mensajes entre los participantes (Archivo > Colaboración > Chat de la sesión, o el botón de la barra de "
              "estado)."));
    option(chatSection, tr("Globos con los mensajes"), &Collab::Settings::chatBubbles,
           tr("Cada mensaje sale un momento en un globo junto al puntero de quien lo escribió."));

    connect(modeGroup, &QButtonGroup::idClicked, view, [settings, apply, refreshSession](int id) {
        settings->mode = Mode(id);
        apply();
        refreshSession();
    });
    refreshSession();
    return view;
}

QWidget* SettingsDialog::createDiscordPage()
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Muestra en tu perfil de Discord en qué estás trabajando con Kaint (Rich "
                                      "Presence). Funciona con la aplicación de Discord abierta en este equipo, también "
                                      "la versión Flatpak o Snap."),
                                   page.widget));
    auto* enabled = new QCheckBox(tr("Mostrar mi actividad en Discord"), page.widget);
    enabled->setChecked(m_settings.discordEnabled);
    page.layout->addWidget(enabled);

    page.layout->addWidget(sectionHeader(tr("Qué se muestra"), page.widget));
    auto* details = new QWidget(page.widget);
    auto* detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    auto option = [&](const QString& text, bool AppSettings::*member) {
        auto* check = new QCheckBox(text, details);
        check->setChecked(m_settings.*member);
        connect(check, &QCheckBox::toggled, this, [this, member](bool on) {
            m_settings.*member = on;
            changed();
        });
        detailsLayout->addWidget(check);
    };
    option(tr("El nombre del archivo"), &AppSettings::discordShowFile);
    option(tr("La capa activa (nombre y posición)"), &AppSettings::discordShowLayer);
    option(tr("El tipo de archivo y el tamaño de la imagen"), &AppSettings::discordShowFileInfo);
    option(tr("La herramienta que estoy usando"), &AppSettings::discordShowTool);
    option(tr("El tiempo que llevo en Kaint"), &AppSettings::discordShowElapsed);

    // El modo colaborativo: lo que se ve y las invitaciones (solo sesiones P2P: el código viaja por
    // Discord y quien entra pasa por la contraseña o la aprobación de la sesión).
    auto* collabHeader = sectionHeader(tr("Modo colaborativo"), details);
    detailsLayout->addSpacing(6);
    detailsLayout->addWidget(collabHeader);
    option(tr("La sesión colaborativa y cuántas personas hay"), &AppSettings::discordShowCollab);
    option(tr("El nombre de la sesión"), &AppSettings::discordShowCollabName);
    auto* invites = new QCheckBox(tr("Invitaciones a mis sesiones P2P y «Pedir unirse»"), details);
    invites->setChecked(m_settings.discordInvites);
    detailsLayout->addWidget(invites);
    auto* inviteOptions = new QWidget(details);
    auto* inviteForm = new QFormLayout(inviteOptions);
    inviteForm->setContentsMargins(20, 0, 0, 0);
    auto* requests = new QComboBox(inviteOptions);
    requests->addItems({tr("Preguntarme"), tr("Aceptarlas siempre"), tr("Rechazarlas siempre")});
    requests->setCurrentIndex(m_settings.discordJoinRequests);
    connect(requests, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_settings.discordJoinRequests = i;
        changed();
    });
    inviteForm->addRow(tr("Solicitudes para unirse:"), requests);
    auto* partySize = new QSpinBox(inviteOptions);
    partySize->setRange(2, 99);
    partySize->setValue(m_settings.discordPartySize);
    partySize->setSuffix(tr(" plazas"));
    connect(partySize, &QSpinBox::valueChanged, this, [this](int v) {
        m_settings.discordPartySize = v;
        changed();
    });
    inviteForm->addRow(tr("Tamaño del grupo en Discord:"), partySize);
    auto* launch = new QCheckBox(tr("Abrir Kaint al aceptar una invitación"), inviteOptions);
    launch->setChecked(m_settings.discordRegisterLaunch);
    connect(launch, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.discordRegisterLaunch = on;
        changed();
    });
    inviteForm->addRow(launch);
    detailsLayout->addWidget(inviteOptions);
    auto* inviteHint = wrapped(tr("Solo con sesiones P2P. Aceptar en Discord no deja entrar de frente: si la sesión tiene "
                                  "contraseña, Kaint la pide, y si apruebas a mano, el invitado espera a que lo aceptes."),
                               details);
    inviteHint->setEnabled(false);
    detailsLayout->addWidget(inviteHint);
    inviteOptions->setEnabled(m_settings.discordInvites);
    connect(invites, &QCheckBox::toggled, this, [this, inviteOptions](bool on) {
        m_settings.discordInvites = on;
        inviteOptions->setEnabled(on);
        changed();
    });
    page.layout->addWidget(details);

    // La aplicación de Discord (su ID) viene de discord.json: no se cambia aquí.
    m_discordStatus = wrapped(QString(), page.widget);
    page.layout->addWidget(m_discordStatus);

    auto sync = [details](bool on) { details->setEnabled(on); };
    sync(m_settings.discordEnabled);
    connect(enabled, &QCheckBox::toggled, this, [this, sync](bool on) {
        m_settings.discordEnabled = on;
        sync(on);
        changed();
    });
    page.layout->addStretch();

    // Abajo, la invitación al servidor de Kaint, con el botón azul de Discord.
    auto* joinRow = new QHBoxLayout;
    auto* joinText = new QLabel(tr("Únete al servidor de Discord"), page.widget);
    QFont joinFont = joinText->font();
    joinFont.setBold(true);
    joinText->setFont(joinFont);
    auto* join = new QPushButton(tr("Unirse"), page.widget);
    join->setObjectName(QStringLiteral("DiscordJoin"));
    join->setCursor(Qt::PointingHandCursor);
    join->setStyleSheet(QStringLiteral(
        "QPushButton#DiscordJoin { background: #5865f2; color: white; border: none; border-radius: 4px;"
        " padding: 5px 16px; font-weight: bold; }"
        "QPushButton#DiscordJoin:hover { background: #4752c4; }"
        "QPushButton#DiscordJoin:pressed { background: #3c45a5; }"));
    connect(join, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://discord.gg/MuErnarMzT"))); });
    joinRow->addWidget(joinText);
    joinRow->addWidget(join);
    joinRow->addStretch();
    page.layout->addLayout(joinRow);
    return page.widget;
}

void SettingsDialog::setDiscordStatus(const QString& text)
{
    if (m_discordStatus)
        m_discordStatus->setText(tr("Estado: %1").arg(text));
}

QWidget* SettingsDialog::createUpdatesPage()
{
    PageBox page = makePage(this);
    QStringList info;
    info << tr("Versión instalada: %1").arg(QStringLiteral(KAINT_VERSION));
#ifdef KAINT_UPDATE_CHECK
    auto* automatic = new QCheckBox(tr("Buscar actualizaciones automáticamente al iniciar Kaint"), page.widget);
    automatic->setChecked(m_settings.checkUpdates);
    connect(automatic, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.checkUpdates = on;
        changed();
    });
    page.layout->addWidget(automatic);
    auto* reminder = new QCheckBox(tr("Avisar cuando haya una versión nueva"), page.widget);
    reminder->setToolTip(tr("Desactivado (o con «No volver a recordar» en el aviso), la versión nueva solo se ve "
                            "aquí; «Buscar ahora» siempre avisa."));
    reminder->setChecked(m_settings.updateReminder);
    reminder->setEnabled(m_settings.checkUpdates);
    connect(reminder, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.updateReminder = on;
        changed();
    });
    connect(automatic, &QCheckBox::toggled, reminder, &QWidget::setEnabled);
    page.layout->addWidget(reminder);
    auto* row = new QHBoxLayout;
    auto* now = new QPushButton(tr("Buscar ahora"), page.widget);
    connect(now, &QPushButton::clicked, this, &SettingsDialog::checkUpdatesRequested);
    row->addWidget(now);
    // «Actualizar ahora» (morado), si la última comprobación encontró una versión más nueva.
    auto newer = [](const QString& candidate, const QString& current) {
        auto parts = [](QString v) {
            v.remove(QRegularExpression(QStringLiteral("^[^0-9]*")));
            QList<int> out;
            for (const QString& p : v.split(QRegularExpression(QStringLiteral("[^0-9]+")), Qt::SkipEmptyParts))
                out << p.toInt();
            return out;
        };
        const QList<int> a = parts(candidate), b = parts(current);
        for (int i = 0; i < std::max(a.size(), b.size()); ++i)
            if (a.value(i) != b.value(i))
                return a.value(i) > b.value(i);
        return false;
    };
    if (!m_settings.latestVersion.isEmpty() && newer(m_settings.latestVersion, QStringLiteral(KAINT_VERSION))) {
        QPushButton* update = Updater::makeButton(page.widget);
        update->setText(tr("Actualizar ahora a la %1").arg(m_settings.latestVersion));
        const QString tag = m_settings.latestVersion;
        connect(update, &QPushButton::clicked, this, [this, tag] { emit updateNowRequested(tag); });
        row->addWidget(update);
    }
    row->addStretch();
    page.layout->addLayout(row);
    auto* beta = new QCheckBox(tr("Buscar también versiones preliminares (beta) de Kaint"), page.widget);
    beta->setChecked(m_settings.updatesBeta);
    connect(beta, &QCheckBox::toggled, this, [this](bool on) {
        m_settings.updatesBeta = on;
        changed();
    });
    page.layout->addWidget(beta);
    info << tr("Las versiones nuevas se publican en %1").arg(QStringLiteral(KAINT_REPOSITORY));
    if (m_settings.lastUpdateCheck.isValid())
        info << tr("Última comprobación: %1 · versión más reciente: %2")
                    .arg(QLocale().toString(m_settings.lastUpdateCheck, QLocale::ShortFormat),
                         m_settings.latestVersion.isEmpty() ? tr("ninguna publicada") : m_settings.latestVersion);
#else
    // Compilado sin la búsqueda en GitHub (Flatpak, paquetes de distribuciones): las versiones
    // nuevas llegan con el gestor de software.
    info << tr("Kaint se actualiza desde el gestor de software del sistema (Discover, GNOME Software "
               "o «flatpak update»).");
#endif
    m_updateStatus = wrapped(info.join(QLatin1Char('\n')), page.widget);
    page.layout->addWidget(m_updateStatus);
    page.layout->addStretch();
    return page.widget;
}

QString SettingsDialog::diagnostics()
{
    QList<std::pair<QString, QString>> rows;
    auto row = [&](const QString& k, const QString& v) { rows.append({k, v}); };
    auto blank = [&] { rows.append({QString(), QString()}); };
    row(QStringLiteral("Application"), QStringLiteral("Kaint v%1").arg(QStringLiteral(KAINT_VERSION)));
    row(QStringLiteral("Build Date"), QStringLiteral(__DATE__ " " __TIME__));
    row(QStringLiteral("Current Date and Time"), QDateTime::currentDateTime().toString(Qt::ISODate));
    row(QStringLiteral("Qt"), QStringLiteral("%1 (compilado con %2)").arg(QString::fromLatin1(qVersion()), QStringLiteral(QT_VERSION_STR)));
    row(QStringLiteral("Repository"), QStringLiteral(KAINT_REPOSITORY));
    blank();
    row(QStringLiteral("Install directory"), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
    row(QStringLiteral("Settings file"), QDir::toNativeSeparators(QSettings().fileName()));
    row(QStringLiteral("Plugins directory"), QDir::toNativeSeparators(PluginManager::instance()->userPath()));
    blank();
    row(QStringLiteral("Language"), QLocale().name());
    row(QStringLiteral("Platform"), QGuiApplication::platformName());
    row(QStringLiteral("Desktop"), qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    row(QStringLiteral("Widget style"), QApplication::style()->name());
    row(QStringLiteral("Icon theme"), QIcon::themeName());
    const QStringList schemes{QStringLiteral("System"), QStringLiteral("Light"), QStringLiteral("Dark"),
                              QStringLiteral("KDE"), QStringLiteral("Custom")};
    row(QStringLiteral("Color scheme"), QStringLiteral("%1 (%2, system %3)")
                                            .arg(schemes.value(int(Theme::current())),
                                                 Theme::isDark() ? QStringLiteral("dark") : QStringLiteral("light"),
                                                 Theme::systemPrefersDark() ? QStringLiteral("dark") : QStringLiteral("light")));
    for (const QScreen* s : QGuiApplication::screens())
        row(QStringLiteral("Display"), QStringLiteral("%1: %2 x %3, %4x, %5 DPI")
                                            .arg(s->name())
                                            .arg(s->size().width())
                                            .arg(s->size().height())
                                            .arg(s->devicePixelRatio())
                                            .arg(qRound(s->logicalDotsPerInch())));
    int tablets = 0;
    for (const QInputDevice* d : QInputDevice::devices())
        if (d->type() == QInputDevice::DeviceType::Stylus || d->type() == QInputDevice::DeviceType::Airbrush)
            ++tablets;
    row(QStringLiteral("Tablets"), QString::number(tablets));
    blank();
    row(QStringLiteral("OS"), QSysInfo::prettyProductName());
    row(QStringLiteral("Kernel"), QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion());
    row(QStringLiteral("CPU"), QStringLiteral("%1, %2 hilos").arg(QSysInfo::currentCpuArchitecture()).arg(QThread::idealThreadCount()));
    QFile meminfo(QStringLiteral("/proc/meminfo"));
    if (meminfo.open(QIODevice::ReadOnly)) {
        const QString text = QString::fromLatin1(meminfo.readAll());
        for (const QString& line : text.split(QLatin1Char('\n')))
            if (line.startsWith(QLatin1String("MemTotal")) || line.startsWith(QLatin1String("MemAvailable")))
                row(QStringLiteral("Memory ") + line.section(QLatin1Char(':'), 0, 0).mid(3), line.section(QLatin1Char(':'), 1).trimmed());
    }
    row(QStringLiteral("mono"), QStandardPaths::findExecutable(QStringLiteral("mono")));
    row(QStringLiteral("dotnet"), QStandardPaths::findExecutable(QStringLiteral("dotnet")));
    blank();
    QStringList readFormats, writeFormats;
    for (const QByteArray& f : QImageReader::supportedImageFormats())
        readFormats << QString::fromLatin1(f);
    for (const QByteArray& f : QImageWriter::supportedImageFormats())
        writeFormats << QString::fromLatin1(f);
    row(QStringLiteral("Image formats (read)"), readFormats.join(QLatin1Char(' ')));
    row(QStringLiteral("Image formats (write)"), writeFormats.join(QLatin1Char(' ')));
    blank();
    const QList<PluginInfo>& plugins = PluginManager::instance()->plugins();
    row(QStringLiteral("Plugins"), QString::number(plugins.size()));
    for (const PluginInfo& p : plugins)
        row(QStringLiteral("    ") + p.file, QStringLiteral("%1, %2%3")
                                             .arg(p.kind, p.enabled ? (p.loaded ? QStringLiteral("loaded") : QStringLiteral("error"))
                                                                    : QStringLiteral("disabled"),
                                                  p.errors.isEmpty() ? QString() : QStringLiteral(" (") + p.errors.join(QStringLiteral("; ")) + QLatin1Char(')')));
    QString out;
    for (const auto& [k, v] : rows)
        out += k.isEmpty() ? QStringLiteral("\n") : QStringLiteral("%1%2\n").arg(k.leftJustified(40), v);
    return out;
}

QWidget* SettingsDialog::createDiagnosticsPage()
{
    PageBox page = makePage(this);
    auto* tree = new QTreeWidget(page.widget);
    tree->setHeaderLabels({QStringLiteral("Item"), QStringLiteral("Value")});
    tree->setRootIsDecorated(false);
    tree->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    const QString text = diagnostics();
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        auto* item = new QTreeWidgetItem(tree);
        item->setText(0, line.left(40).trimmed());
        item->setText(1, line.mid(40));
    }
    tree->resizeColumnToContents(0);
    page.layout->addWidget(tree, 1);
    auto* row = new QHBoxLayout;
    auto* copy = new QPushButton(Icons::theme({"edit-copy"}), tr("Copiar en el portapapeles"), page.widget);
    connect(copy, &QPushButton::clicked, this, [] { QApplication::clipboard()->setText(diagnostics()); });
    auto* folder = new QPushButton(Icons::theme({"folder-open"}), tr("Abrir la carpeta de configuración"), page.widget);
    connect(folder, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(QSettings().fileName()).absolutePath()));
    });
    row->addWidget(copy);
    row->addWidget(folder);
    row->addStretch();
    page.layout->addLayout(row);
    return page.widget;
}

// ---------------------------------------------------------------------------
// Paquetes de iconos, fuentes, formas y atajos de teclado (las páginas propias de paint.js)
// ---------------------------------------------------------------------------

namespace {

QPushButton* actionButton(const QIcon& icon, const QString& text, const QString& tip, QWidget* parent)
{
    auto* b = new QPushButton(icon, text, parent);
    b->setToolTip(tip);
    return b;
}

void openFolder(const QString& dir)
{
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

} // namespace

namespace {

// Vista previa de un paquete: una tira con iconos de los menús y de las herramientas, los del
// paquete o, si no los trae, los de Kaint.
QPixmap iconPackPreview(const QString& folder)
{
    static const char* const files[] = {
        "menu_file_new_icon", "menu_file_open_icon", "menu_file_save_icon", "menu_edit_cut_icon",
        "menu_edit_copy_icon", "menu_edit_paste_icon", "menu_edit_undo_icon", "menu_layers_add_new_layer_icon",
        "menu_image_crop_icon", "menu_utilities_settings_icon", "paint_brush_tool_icon", "zoom_tool_icon",
    };
    constexpr int side = 20, gap = 4;
    const int count = int(std::size(files));
    const qreal dpr = qApp->devicePixelRatio();
    QPixmap strip(QSize(count * (side + gap) - gap, side) * dpr);
    strip.setDevicePixelRatio(dpr);
    strip.fill(Qt::transparent);
    QPainter p(&strip);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = 0; i < count; ++i) {
        const QString name = QString::fromLatin1(files[i]);
        QImage image;
        for (const QString& ext : {QStringLiteral("png"), QStringLiteral("webp")}) {
            if (!folder.isEmpty() && image.isNull())
                image.load(QStringLiteral("%1/icons/%2.%3").arg(folder, name, ext));
        }
        // Las herramientas de Kaint son dibujos; los menús, los PNG incluidos.
        if (image.isNull() && name.endsWith(QLatin1String("_tool_icon")))
            image = Icons::pdn(name == QLatin1String("zoom_tool_icon") ? QStringLiteral("zoom") : QStringLiteral("paintbrush"))
                        .pixmap(QSize(side, side), dpr)
                        .toImage();
        if (image.isNull())
            image.load(QStringLiteral(":/kaint/ui-icons/%1.png").arg(name));
        if (image.isNull())
            continue;
        const QImage scaled = image.scaled(QSize(side, side) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        p.drawImage(QRectF(i * (side + gap) + (side - scaled.width() / dpr) / 2, (side - scaled.height() / dpr) / 2,
                           scaled.width() / dpr, scaled.height() / dpr),
                    scaled);
    }
    return strip;
}

} // namespace

QWidget* SettingsDialog::createIconPacksPage()
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Los paquetes de iconos (archivos .zip con asset-pack.json) cambian los "
                                      "iconos de Kaint, también los de las herramientas. Los iconos que no traiga un "
                                      "paquete siguen siendo los de Kaint. Se guardan en este equipo."),
                                   page.widget));
    m_iconPacks = new QListWidget(page.widget);
    // Cada paquete con su nombre y, debajo, una tira con algunos de sus iconos.
    m_iconPacks->setIconSize(QSize(12 * 24 - 4, 20));
    m_iconPacks->setViewMode(QListView::ListMode);
    m_iconPacks->setSpacing(2);
    m_iconPacks->setMinimumHeight(180);
    page.layout->addWidget(m_iconPacks, 1);
    m_iconPackDetails = wrapped(QString(), page.widget);
    page.layout->addWidget(m_iconPackDetails);

    auto* row = new QHBoxLayout;
    auto* use = actionButton(Icons::theme({"dialog-ok-apply", "dialog-ok"}), tr("Usar"), tr("Usar el paquete elegido"), page.widget);
    auto* add = actionButton(Icons::theme({"list-add", "document-import"}), tr("Añadir…"), tr("Instalar un paquete de iconos (.zip)"),
                             page.widget);
    auto* remove = actionButton(Icons::theme({"list-remove", "edit-delete"}), tr("Quitar"), tr("Desinstalar el paquete elegido"),
                                page.widget);
    auto* folder = actionButton(Icons::theme({"folder-open"}), tr("Abrir la carpeta"), tr("Abre la carpeta de los paquetes de iconos"),
                                page.widget);
    // Crear un paquete propio o cambiar el elegido.
    auto* editor = actionButton(Icons::pdn(QStringLiteral("paintbrush")), tr("Editor"),
                                tr("Crea tu propio paquete de iconos o cambia el elegido (si no es el de Kaint)"), page.widget);
    editor->setObjectName(QStringLiteral("IconPackEditorButton"));
    for (QPushButton* b : {use, add, remove, editor, folder})
        row->addWidget(b);
    row->addStretch();
    page.layout->addLayout(row);

    auto selected = [this] {
        const QListWidgetItem* item = m_iconPacks->currentItem();
        return item ? item->data(Qt::UserRole).toString() : QString();
    };
    auto updateButtons = [this, use, remove, selected] {
        const QString id = selected();
        use->setEnabled(!id.isEmpty() && id != IconPacks::activeId());
        remove->setEnabled(!id.isEmpty() && id != IconPacks::defaultId());
        for (const IconPacks::Pack& p : IconPacks::installed()) {
            if (p.id != id)
                continue;
            QStringList lines;
            if (!p.description.isEmpty())
                lines << p.description;
            if (!p.folder.isEmpty())
                lines << tr("%n imagen(es)", nullptr, p.images);
            m_iconPackDetails->setText(lines.join(QLatin1Char('\n')));
        }
    };
    connect(m_iconPacks, &QListWidget::currentRowChanged, this, updateButtons);
    connect(m_iconPacks, &QListWidget::itemDoubleClicked, use, &QPushButton::click);
    connect(use, &QPushButton::clicked, this, [this, selected, updateButtons] {
        IconPacks::activate(selected());
        refreshIconPacks();
        updateButtons();
    });
    connect(add, &QPushButton::clicked, this, [this, updateButtons] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Añadir un paquete de iconos"), QDir::homePath(),
                                                          tr("Paquetes de iconos (*.zip)"));
        if (file.isEmpty())
            return;
        QString error;
        const QString id = IconPacks::install(file, &error);
        if (id.isEmpty()) {
            QMessageBox::warning(this, tr("Añadir un paquete de iconos"), error);
            return;
        }
        if (!error.isEmpty())
            QMessageBox::information(this, tr("Añadir un paquete de iconos"), error);
        // Como en paint.js, el paquete instalado pasa a usarse.
        IconPacks::activate(id);
        refreshIconPacks();
        updateButtons();
    });
    connect(remove, &QPushButton::clicked, this, [this, selected, updateButtons] {
        const QString id = selected();
        if (id.isEmpty() || id == IconPacks::defaultId())
            return;
        if (QMessageBox::question(this, tr("Quitar el paquete de iconos"), tr("¿Quieres quitar este paquete de iconos?"))
            != QMessageBox::Yes)
            return;
        IconPacks::remove(id);
        refreshIconPacks();
        updateButtons();
    });
    connect(folder, &QPushButton::clicked, this, [] { openFolder(IconPacks::root()); });
    connect(editor, &QPushButton::clicked, this, [this, selected, updateButtons] {
        IconPackEditor dlg(selected(), this);
        dlg.exec();
        refreshIconPacks();
        if (!dlg.savedId().isEmpty())
            for (int i = 0; i < m_iconPacks->count(); ++i)
                if (m_iconPacks->item(i)->data(Qt::UserRole).toString() == dlg.savedId())
                    m_iconPacks->setCurrentRow(i);
        updateButtons();
    });
    refreshIconPacks();
    updateButtons();
    return page.widget;
}

void SettingsDialog::refreshIconPacks()
{
    const QString active = IconPacks::activeId();
    const QList<IconPacks::Pack> packs = IconPacks::installed();
    if (m_iconPackChoice) {
        const QSignalBlocker block(m_iconPackChoice);
        m_iconPackChoice->clear();
        for (const IconPacks::Pack& p : packs)
            m_iconPackChoice->addItem(p.name, p.id);
        m_iconPackChoice->setCurrentIndex(std::max(0, m_iconPackChoice->findData(active)));
    }
    if (!m_iconPacks)
        return;
    const QString current = m_iconPacks->currentItem() ? m_iconPacks->currentItem()->data(Qt::UserRole).toString() : active;
    const QSignalBlocker block(m_iconPacks);
    m_iconPacks->clear();
    for (const IconPacks::Pack& p : packs) {
        QString text = p.name;
        QStringList extra;
        if (!p.author.isEmpty())
            extra << p.author;
        if (!p.version.isEmpty())
            extra << p.version;
        if (!extra.isEmpty())
            text += QStringLiteral(" (%1)").arg(extra.join(QStringLiteral(", ")));
        if (p.id == active)
            text += QStringLiteral(" · ") + tr("en uso");
        auto* item = new QListWidgetItem(text, m_iconPacks);
        item->setData(Qt::UserRole, p.id);
        item->setToolTip(p.description);
        item->setIcon(QIcon(iconPackPreview(p.folder)));
        QFont f = item->font();
        f.setBold(p.id == active);
        item->setFont(f);
        if (p.id == current)
            m_iconPacks->setCurrentItem(item);
    }
}

QWidget* SettingsDialog::createFontsPage()
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Añade fuentes para la herramienta Texto (.ttf, .otf, .ttc, .woff). Se copian a la "
                                      "carpeta de Kaint y solo las usa Kaint: no se instalan en el sistema."),
                                   page.widget));
    m_fonts = new QListWidget(page.widget);
    m_fonts->setMinimumHeight(180);
    m_fonts->setSelectionMode(QAbstractItemView::ExtendedSelection);
    page.layout->addWidget(m_fonts, 1);
    auto* row = new QHBoxLayout;
    auto* add = actionButton(Icons::theme({"list-add", "document-import"}), tr("Añadir fuentes…"), {}, page.widget);
    auto* remove = actionButton(Icons::theme({"list-remove", "edit-delete"}), tr("Quitar"), {}, page.widget);
    auto* clear = actionButton(Icons::theme({"edit-clear-all", "edit-clear"}), tr("Quitar todas"), {}, page.widget);
    auto* folder = actionButton(Icons::theme({"folder-open"}), tr("Abrir la carpeta"), {}, page.widget);
    for (QPushButton* b : {add, remove, clear, folder})
        row->addWidget(b);
    row->addStretch();
    page.layout->addLayout(row);
    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Añadir fuentes"), QDir::homePath(),
                                                                tr("Fuentes (*.ttf *.otf *.ttc *.otc *.woff *.woff2)"));
        if (files.isEmpty())
            return;
        QStringList errors;
        UserFonts::add(files, &errors);
        if (!errors.isEmpty())
            QMessageBox::warning(this, tr("Añadir fuentes"),
                                 tr("No se pudieron añadir:\n\n%1").arg(errors.join(QLatin1Char('\n'))));
        refreshFonts();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        for (const QListWidgetItem* item : m_fonts->selectedItems())
            UserFonts::remove(item->data(Qt::UserRole).toString());
        refreshFonts();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (m_fonts->count() == 0
            || QMessageBox::question(this, tr("Quitar todas"), tr("¿Quieres quitar todas las fuentes añadidas?")) != QMessageBox::Yes)
            return;
        UserFonts::removeAll();
        refreshFonts();
    });
    connect(folder, &QPushButton::clicked, this, [] { openFolder(UserFonts::folder()); });
    refreshFonts();
    return page.widget;
}

void SettingsDialog::refreshFonts()
{
    m_fonts->clear();
    for (const UserFonts::Font& f : UserFonts::installed()) {
        const QString name = QFileInfo(f.file).fileName();
        auto* item = new QListWidgetItem(f.families.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(f.families.join(QStringLiteral(", ")), name),
                                         m_fonts);
        item->setData(Qt::UserRole, f.file);
        if (!f.families.isEmpty()) {
            QFont font = item->font();
            font.setFamilies({f.families.first()});
            item->setFont(font);
        }
    }
    if (m_fonts->count() == 0) {
        auto* empty = new QListWidgetItem(tr("Todavía no has añadido ninguna fuente."), m_fonts);
        empty->setFlags(Qt::NoItemFlags);
    }
}

QWidget* SettingsDialog::createShapesPage()
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Formas de Paint.NET (.xaml) para la herramienta Formas: aparecen en el grupo «Formas "
                                      "personalizadas». Se copian a la carpeta de formas de Kaint."),
                                   page.widget));
    m_shapes = new QListWidget(page.widget);
    m_shapes->setIconSize(QSize(24, 24));
    m_shapes->setMinimumHeight(180);
    m_shapes->setSelectionMode(QAbstractItemView::ExtendedSelection);
    page.layout->addWidget(m_shapes, 1);
    auto* row = new QHBoxLayout;
    auto* add = actionButton(Icons::theme({"list-add", "document-import"}), tr("Añadir formas…"), {}, page.widget);
    auto* remove = actionButton(Icons::theme({"list-remove", "edit-delete"}), tr("Quitar"),
                                tr("Solo se pueden quitar las formas de tu carpeta de formas."), page.widget);
    auto* folder = actionButton(Icons::theme({"folder-open"}), tr("Abrir la carpeta"), {}, page.widget);
    for (QPushButton* b : {add, remove, folder})
        row->addWidget(b);
    row->addStretch();
    page.layout->addLayout(row);
    const QString userDir = CustomShapes::searchPaths().value(0);
    auto changedShapes = [this] {
        CustomShapes::reload();
        emit AppState::instance()->customShapesChanged();
        refreshShapes();
    };
    connect(add, &QPushButton::clicked, this, [this, userDir, changedShapes] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Añadir formas"), QDir::homePath(),
                                                                tr("Formas de Paint.NET (*.xaml)"));
        if (files.isEmpty())
            return;
        QDir().mkpath(userDir);
        QStringList errors;
        for (const QString& file : files) {
            CustomShapes::Shape shape;
            QString error;
            const QString target = QDir(userDir).filePath(QFileInfo(file).fileName());
            if (!CustomShapes::load(file, &shape, &error)) {
                errors << QStringLiteral("%1: %2").arg(QFileInfo(file).fileName(), error);
                continue;
            }
            if (QFileInfo(target) != QFileInfo(file)) {
                QFile::remove(target);
                if (!QFile::copy(file, target))
                    errors << QFileInfo(file).fileName();
            }
        }
        if (!errors.isEmpty())
            QMessageBox::warning(this, tr("Añadir formas"), tr("No se pudieron añadir:\n\n%1").arg(errors.join(QLatin1Char('\n'))));
        changedShapes();
    });
    connect(remove, &QPushButton::clicked, this, [this, userDir, changedShapes] {
        bool any = false;
        for (const QListWidgetItem* item : m_shapes->selectedItems()) {
            const QString file = item->data(Qt::UserRole).toString();
            if (QFileInfo(file).absolutePath() == QFileInfo(userDir).absoluteFilePath())
                any = QFile::remove(file) || any;
        }
        if (any)
            changedShapes();
    });
    connect(folder, &QPushButton::clicked, this, [userDir] { openFolder(userDir); });
    refreshShapes();
    return page.widget;
}

void SettingsDialog::refreshShapes()
{
    m_shapes->clear();
    for (const CustomShapes::Shape& shape : CustomShapes::all()) {
        auto* item = new QListWidgetItem(Icons::customShape(shape.path), shape.name, m_shapes);
        item->setData(Qt::UserRole, shape.file);
        item->setToolTip(QDir::toNativeSeparators(shape.file));
    }
    if (m_shapes->count() == 0) {
        auto* empty = new QListWidgetItem(tr("Todavía no hay formas personalizadas."), m_shapes);
        empty->setFlags(Qt::NoItemFlags);
    }
}

QWidget* SettingsDialog::createKeyboardPage()
{
    PageBox page = makePage(this);
    page.layout->addWidget(wrapped(tr("Haz clic en un atajo y pulsa la combinación de teclas. Con la «x» se queda sin atajo; "
                                      "si otra acción lo usaba, se le quita."),
                                   page.widget));
    m_shortcutSearch = new QLineEdit(page.widget);
    m_shortcutSearch->setPlaceholderText(tr("Buscar acciones"));
    m_shortcutSearch->setClearButtonEnabled(true);
    page.layout->addWidget(m_shortcutSearch);
    m_shortcuts = new QTreeWidget(page.widget);
    m_shortcuts->setColumnCount(3);
    m_shortcuts->setHeaderLabels({tr("Acción"), tr("Atajo"), QString()});
    m_shortcuts->setRootIsDecorated(false);
    m_shortcuts->setUniformRowHeights(true);
    m_shortcuts->setMinimumHeight(260);
    m_shortcuts->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_shortcuts->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_shortcuts->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_shortcuts->header()->resizeSection(1, 200);
    m_shortcuts->header()->setStretchLastSection(false);
    page.layout->addWidget(m_shortcuts, 1);
    auto* row = new QHBoxLayout;
    m_shortcutStatus = new QLabel(page.widget);
    auto* resetAll = actionButton(Icons::theme({"edit-reset", "edit-undo"}), tr("Restablecer todos"),
                                  tr("Volver a los atajos de fábrica de todas las acciones"), page.widget);
    row->addWidget(m_shortcutStatus, 1);
    row->addWidget(resetAll);
    page.layout->addLayout(row);
    connect(m_shortcutSearch, &QLineEdit::textChanged, this, [this](const QString& text) {
        const QString needle = text.trimmed();
        for (int i = 0; i < m_shortcuts->topLevelItemCount(); ++i) {
            QTreeWidgetItem* item = m_shortcuts->topLevelItem(i);
            const auto* edit = qobject_cast<QKeySequenceEdit*>(m_shortcuts->itemWidget(item, 1));
            const QString keys = edit ? edit->keySequence().toString(QKeySequence::NativeText) : QString();
            item->setHidden(!needle.isEmpty() && !item->text(0).contains(needle, Qt::CaseInsensitive)
                            && !keys.contains(needle, Qt::CaseInsensitive));
        }
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        Shortcuts::resetAll();
        refreshShortcuts();
        m_shortcutStatus->setText(tr("Se restablecieron todos los atajos."));
    });
    refreshShortcuts();
    return page.widget;
}

void SettingsDialog::refreshShortcuts()
{
    m_shortcuts->clear();
    for (const Shortcuts::Entry& e : Shortcuts::entries()) {
        auto* item = new QTreeWidgetItem(m_shortcuts, {Shortcuts::displayName(e.action)});
        item->setIcon(0, e.action->icon());
        item->setData(0, Qt::UserRole, e.id);
        auto* edit = new QKeySequenceEdit(e.action->shortcut(), m_shortcuts);
        edit->setMaximumSequenceLength(1);
        edit->setClearButtonEnabled(true);
        if (auto* line = edit->findChild<QLineEdit*>())
            line->setPlaceholderText(tr("Sin atajo"));
        auto* reset = new QToolButton(m_shortcuts);
        reset->setIcon(Icons::theme({"edit-reset", "edit-undo"}));
        reset->setToolTip(tr("Restablecer"));
        reset->setAutoRaise(true);
        reset->setEnabled(!Shortcuts::isDefault(e.id));
        m_shortcuts->setItemWidget(item, 1, edit);
        m_shortcuts->setItemWidget(item, 2, reset);
        const QString id = e.id;
        auto apply = [this, id, edit, reset] {
            QAction* taken = Shortcuts::assign(id, edit->keySequence());
            reset->setEnabled(!Shortcuts::isDefault(id));
            if (!taken) {
                m_shortcutStatus->clear();
                return;
            }
            // La otra acción se queda sin ese atajo: se actualiza su fila.
            m_shortcutStatus->setText(tr("Se quitó el atajo de «%1».").arg(Shortcuts::displayName(taken)));
            for (int i = 0; i < m_shortcuts->topLevelItemCount(); ++i) {
                QTreeWidgetItem* other = m_shortcuts->topLevelItem(i);
                if (other->text(0) != Shortcuts::displayName(taken))
                    continue;
                if (auto* otherEdit = qobject_cast<QKeySequenceEdit*>(m_shortcuts->itemWidget(other, 1))) {
                    const QSignalBlocker block(otherEdit);
                    otherEdit->setKeySequence(taken->shortcut());
                }
                if (auto* otherReset = qobject_cast<QToolButton*>(m_shortcuts->itemWidget(other, 2)))
                    otherReset->setEnabled(!Shortcuts::isDefault(other->data(0, Qt::UserRole).toString()));
            }
        };
        connect(edit, &QKeySequenceEdit::editingFinished, this, apply);
        connect(edit, &QKeySequenceEdit::keySequenceChanged, this, [apply](const QKeySequence& seq) {
            // Al borrarlo con la «x» no hay editingFinished.
            if (seq.isEmpty())
                apply();
        });
        connect(reset, &QToolButton::clicked, this, [this, id, edit, reset] {
            Shortcuts::reset(id);
            const QSignalBlocker block(edit);
            for (const Shortcuts::Entry& entry : Shortcuts::entries())
                if (entry.id == id)
                    edit->setKeySequence(entry.action->shortcut());
            reset->setEnabled(false);
            m_shortcutStatus->clear();
        });
    }
    if (m_shortcutSearch)
        emit m_shortcutSearch->textChanged(m_shortcutSearch->text());
}

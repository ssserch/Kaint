#pragma once

#include <QColor>
#include <QDateTime>
#include <QDialog>
#include <QSet>

#include <QHash>

#include <functional>
#include <memory>

namespace Collab {
struct Settings;
}

class ColorButton;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QTreeWidget;
class ToolManager;
class ToolOptionsPanel;

// Preferencias de la aplicación (se guardan con QSettings).
struct AppSettings {
    // Ventanas con las esquinas redondeadas (en modo ventana): «Bordes: redondeados» (los temas
    // de Windows 7 lo traen por defecto, pero se puede cambiar).
    bool roundedWindows() const;
    // Dónde van el icono y el nombre en la barra de título con el tema actual: lo elegido para él o, si
    // no se ha elegido, lo suyo (Aero Lite, en el centro; los demás, a la izquierda).
    int titlePosition() const;
    void setTitlePosition(int position);
    // Interfaz de usuario
    bool animations = true;
    // Al abrir una ventana (Configuración, un ajuste...), como en Windows: aparece desde un poco
    // más pequeña y transparente. Por defecto en Windows (en Linux la anima el escritorio).
#ifdef Q_OS_WIN
    bool windowAnimation = true;
#else
    bool windowAnimation = false;
#endif
    // 180 ms, como la de Windows 11 (antes 300: la ventana tardaba en poder usarse).
    int windowAnimationMs = 180;
    // Windows 7: «Habilitar transparencia» (el cristal de los marcos deja ver lo de detrás).
    bool aeroTransparency = true;
    // Windows 7: el color de las ventanas de sus temas (no válido: el de siempre).
    QColor win7Glass;
    // Windows 8: el color de las ventanas (no válido: el de fábrica).
    QColor win8Color;
    bool win8AeroLite = false; // Aero Lite con los temas Windows 8
    bool macOld = false;       // «Old» (OS X Lion a Mavericks) con los temas macOS
    // Alto contraste con los temas Claro, Oscuro y Seguir al sistema: 0, sin él; 1-4, los de Windows 11
    // (Acuático, Desierto, Anochecer y Cielo nocturno); 5, el propio, con sus colores (en el orden de
    // Theme::ContrastRole; vacío: los de fábrica).
    int highContrast = 0;
    QList<QColor> highContrastColors;
    bool translucentPanels = true;
    // Como Paint.NET: las ventanas translúcidas solo lo son mientras tapan la imagen (al cruzar
    // su borde o encima de ella); fuera de la imagen, opacas.
    bool translucentOverImage = true;
    bool overscroll = true;
    // Zum y desplazamiento suaves con la rueda y los botones de zum: desactivado de fábrica.
    bool smoothNavigation = false;
    // Arrastre suave: la vista sigue deslizándose al soltarla (con los dedos, siempre fue así).
    bool smoothDrag = true;
    bool autoScroll = true;
    bool autoSelectVisibleLayer = false;
    bool coloredToolIcons = true;
    // Abrir y Guardar como con el diálogo del sistema (el de Firefox y los demás programas) o con
    // el de Qt. De fábrica, el del sistema (1.3.2; en kaint.app solo él llega a las carpetas del teléfono
    // y a Drive).
    bool systemFileDialogs = true;
    // «Guardar como» con el diálogo propio de Kaint, parecido al de Windows 10 (1.3.2, FileSaveDialog): de
    // fábrica, solo en kaint.app.
#ifdef KAINT_ANDROID
    bool ownSaveDialog = true;
#else
    bool ownSaveDialog = false;
#endif
    // Configuración › Gráficos (1.3.1, como en Paint.NET; se aplica al abrir Kaint): el lienzo con
    // la GPU (OpenGL) y qué GPU usa (Graphics::Device: la de Windows, la de alto rendimiento, la de
    // bajo consumo o el procesador). De fábrica, con el procesador (1.3.2, por la memoria y las GPU
    // AMD: Graphics::prepare).
    bool hardwareAcceleration = false;
    int renderDevice = 0;
    // Gestión de colores (Windows): el color avanzado (HDR y gama amplia) si la pantalla lo tiene.
    bool advancedColor = false;
    // Cursores con una miniatura al lado (selección, degradado, línea, texto y formas): la flecha
    // del tema de cursores del sistema o la de Kaint.
    bool systemPointer = true;
    // Capas: al arrastrar una, se mueve en la lista con el ratón; con esto, se queda en su sitio
    // y una línea marca dónde quedará.
    bool layerDropLine = false;
    // El candado (bloquear la transparencia) entre los botones de Capas; si no, en su clic derecho.
    bool layerLockButton = false;
    // Modo móvil, el de Kaint.HTML en el teléfono: 0 desactivado (de fábrica), 1 con la ventana
    // estrecha, 2 siempre. Archivo va en el disquete, las ventanas, Configuración y Ayuda en la rueda,
    // las opciones de la herramienta tras su botón, sin la tira de miniaturas; y las ventanas se
    // esconden en las esquinas con un asa (mobilePanels 0) o siguen como siempre (1).
#ifdef KAINT_ANDROID
    int mobileMode = 2;
#else
    int mobileMode = 0;
#endif
    int mobilePanels = 0;
    // Al sacar una ventana de su esquina, esconder las que tape.
    bool mobileHideCovered = true;
    // La intro al abrir Kaint siempre (si no, solo la primera vez); se salta manteniendo Intro.
    bool introAlways = false;
    // Un vídeo propio para la intro (con introAlways); vacío, el de Kaint.
    QString introPath;
    // Botones de ir al principio y al final del historial, junto a deshacer y rehacer.
    bool historyJumpButtons = false;
    // En los menús Ajustes y Efectos, los efectos de los complementos con el icono de los
    // complementos (la pieza de puzle) a la derecha.
    bool pluginMenuIcons = true;
    // Configuración > Complementos: el botón «Explorar complementos…», con la lista de complementos
    // elegidos para Kaint (los de Kaint.HTML, PhotoCraft y Paint.NET). Se puede esconder con su
    // casilla, en Interfaz de usuario.
    bool browsePlugins = true;
    // Las funciones de PhotoCraft (herramientas, ajustes y efectos): desactivadas por defecto; en
    // los menús llevan la pieza de puzle de los complementos.
    bool photocraftExtras = false;
    // Con qué se cargan los complementos de Paint.NET (.dll) en Linux, macOS y FreeBSD
    // (PdnBridge::Runtime): 0, OpenD2D (mono con el Direct2D de código abierto); 1, Wine.
    // Sistema de los complementos de Paint.NET: 0 OpenD2D, 1 Wine (de fábrica, si está instalado;
    // ver load()).
    int pluginRuntime = 2;
    // Con OpenD2D, lo que no funcione con mono (un complemento o un efecto) se ejecuta con Wine.
    bool pluginWineFallback = true;
    // La rueda del ratón cambia el valor de los deslizadores (Dureza, Tolerancia, los de los
    // efectos...) al pasar por encima; si no, desplaza la ventana. Paso de cada vuelta:
    // 0, el 1 % del recorrido; 1, una unidad; 2, el 5 %; 3, el 10 %.
    bool wheelChangesValues = true;
    int wheelStep = 0;
    // La tira de imágenes a lo alto de toda la fila de arriba (también la de la barra de título):
    // el recuadro de la imagen actual y el de la que tiene el puntero llegan arriba del todo, como en
    // Paint.NET.
    bool stripFullHeight = true;
    // Los efectos que siguen complementos de BoltBait activados desde Explorar complementos.
    QStringList boltBaitEffects;
    // Las funciones de la sección Kaint de Explorar complementos activadas («spotify»: Spotify Controls).
    QStringList kaintFeatures;
    // Configuración de Spotify Controls: carátula, artista, botones y ancho máximo del texto.
    bool spotifyArt = true;
    bool spotifyArtist = true;
    bool spotifyButtons = true;
    int spotifyTextWidth = 220;
    // 1.3.2: el artista debajo del nombre de la canción (con letra más pequeña) o al lado («—»).
    bool spotifyArtistBelow = true;
    // Configuración de Barras de búsqueda («search»): dónde hay barra de búsqueda. En la barra de
    // menús (busca en todos los menús, también con Ctrl+K), arriba de Ajustes y Efectos, en
    // Configuración y en los menús de la barra principal (Archivo, Edición...).
    bool searchMenuBar = true;
    bool searchEffects = true;
    bool searchSettings = true;
    bool searchMenus = false;
    // Colores ampliado: también los colores semitransparentes de la paleta (las filas de abajo de
    // la de fábrica, como en Paint.NET). El blanco de relleno de las paletas cortas nunca se ve.
    bool paletteTranslucent = true;
    // Ventanas flotantes: 0, como las de paint.js (Windows 10); 1, compactas. Grosor del borde
    // en píxeles.
    int panelStyle = 0;
    int panelBorder = 1;
    // Las ventanas flotantes se acoplan a los bordes del área de trabajo y a las demás ventanas al
    // arrastrarlas cerca.
    bool snapPanels = true;
    // Fuente de la interfaz (familia vacía o tamaño 0: los del sistema o del tema).
    QString uiFontFamily;
    int uiFontSize = 0;
    // Linux: color de la barra superior y de las cabeceras de las ventanas, como el de énfasis de
    // Windows (no válido: el del tema).
    QColor titleBarColor;
    // El color de la barra superior y de las cabeceras de las ventanas: 0, el del tema (de fábrica;
    // como Paint.NET: negro con los temas oscuros y blanco con los claros y el Azul); 2, el propio
    // (titleBarColor); 3, el del sistema (Windows: el color de énfasis). (El 1, «automático», se unió
    // al del tema.)
    int titleBarMode = 0;
    // El programa personalizado: el nombre de la barra de título y el icono de las ventanas (una copia
    // en la carpeta de Kaint); vacíos, los de Kaint.
    QString programTitle;
    QString programIcon;
    // La versión junto al nombre en la barra de título («Kaint v1.2.1»; si la última cifra es 0, no
    // se pone: «Kaint v1.2»). Solo con el nombre de Kaint (no con uno propio).
    bool titleVersion = true;
    // Color de selección propio de los temas Claro y Oscuro (no válido: el azul de siempre).
    QColor selectionColorLight;
    QColor selectionColorDark;
    // La ventana principal y los diálogos con la barra de título y el marco de Kaint (con los
    // botones de titleButtons) o con los del sistema: los de Windows o, en Linux, los del escritorio
    // (en KDE, los de Plasma). Por defecto, en Linux sí y en Windows no.
#if defined(Q_OS_WIN) || defined(KAINT_ANDROID)
    bool customFrame = false;
#else
    bool customFrame = true;
#endif
    // Botones de la barra de título de Kaint (WindowFrame::Buttons): 0 Windows 10, 1 Windows 11,
    // 2 macOS, 3 Windows 7, 4 Windows XP, 5 Windows 98, 6 automáticos (los del tema: los de Windows 7
    // con sus temas, los de XP con el de XP... y si no, los de Windows 10 u 11). (Antes, -1 era «la
    // del escritorio»: ahora es customFrame; y 0, Windows 10, hacía de automáticos.)
    int titleButtons = 6;
    // La X de las ventanas flotantes con los temas Windows 7 (WindowFrame::PanelClose7): unida al
    // borde de arriba, rectángulo o cuadrado.
    int win7PanelClose = 1;
    // Windows 7: el cristal extendido por la franja de los menús (si no, solo en el marco).
    bool win7ExtendedGlass = false;
    // Tamaño de toda la interfaz en % (como el zum del navegador en Kaint.HTML); se aplica al abrir Kaint.
    int uiScale = 100;
    // Los botones a la izquierda de la barra de título.
    bool titleButtonsLeft = false;
    // El icono y el nombre de la barra de título: 0 izquierda, 1 centro, 2 derecha. Lo elegido va por
    // tema (titlePositions, con la clave de titleThemeKey); titleAlignment es la única que había hasta la
    // 1.3.1 y vale para los temas en los que no se ha elegido otra.
    int titleAlignment = 0;
    QVariantMap titlePositions;
    // Con el título en el centro, cuando las miniaturas llegan a él (WindowFrame::TitleOverlap): 0 se
    // aparta a la derecha, 1 queda detrás de ellas, 2 queda encima.
    int titleOverlap = 0;
    // Recreación de Windows (solo con el estilo Paint.NET): 10 u 11 (esquinas redondeadas en modo
    // ventana y, por defecto, los botones de Windows 11).
    int windowsVersion = 10;
    // Aspecto de la interfaz: 0, el de Kaint; 1, la recreación de Paint.NET (Theme::Look).
    int uiStyle = 1;
    // Cursores de las herramientas: 0, los de Kaint; 1, los de Paint.NET en pixel art
    // (Icons::CursorStyle).
    int cursorStyle = 1;
    // Se mostró la bienvenida del primer inicio.
#ifdef KAINT_ANDROID
    // En Kaint.APK, la pantalla de inicio de Android hace de bienvenida.
    bool welcomed = true;
#else
    bool welcomed = false;
#endif
    // Subrayar siempre las letras de acceso de los menús (si no, solo con Alt).
    bool menuMnemonics = false;
    int colorScheme = 0;
    QString language = QStringLiteral("en");
    bool reopenLast = false;
    int autosaveMinutes = 5;
    int unit = 0;
    bool rulers = false;
    // Ruler::Style: 0, según el tema; 1, del color de la barra de herramientas; 2, oscura, como la
    // de paint.js (antes el 0 era la oscura).
    int rulerStyle = 3;
    bool dropShadow = true;
    // Color propio del fondo alrededor de la imagen, uno para los temas claros y otro para los
    // oscuros (no válido: el del tema).
    QColor canvasBorderLight;
    QColor canvasBorderDark;
    int checkerBrightness = 191;
    // Herramienta al abrir Kaint (-1: la última que se usó); por defecto, el pincel.
    int startTool = 10; // ToolId::Paintbrush
    // Herramientas Mover: ocultar contorno y tiradores al arrastrar; pegar y mover reemplazando
    // los píxeles de debajo (también los transparentes). Ambas como Paint.NET.
    bool hideMoveBox = true;
    bool replacePixels = true;
    // Mover píxeles sin selección: solo lo que tiene píxeles (si no, toda la capa).
    bool moveContentOnly = false;
    // Texto editable (como en GIMP): se puede volver a editar al terminarlo. Activado de fábrica.
    bool editableText = true;
    // El botón de suavizado: 0 ventana (aparece y desaparece con cada clic), 1 menú, 2 alternar.
    int antialiasPopup = 0;
    // Al cerrar con varias imágenes sin guardar: una sola pregunta para todas (como Paint.NET)
    // o una por imagen.
    bool askOnceOnClose = true;
    // Al abrir un GIF animado: 0, preguntar; 1, como capas (un fotograma por capa); 2, como
    // imágenes (cada fotograma, una imagen aparte).
    // Al abrir un GIF animado: 0 preguntar, 1 como capas, 2 como imágenes, 3 solo el primer
    // fotograma, 4 elegir los fotogramas.
    int gifOpenMode = 0;
    bool tabletEraser = true;
    // Pantalla táctil: girar la imagen con dos dedos.
    bool touchRotate = true;
    int historyLimitMB = 4096;
#ifdef KAINT_ANDROID
    // Las versiones nuevas llegan por la tienda o con otro APK.
    bool checkUpdates = false;
#else
    bool checkUpdates = true;
#endif
    bool updatesBeta = false;
    // Avisar con una ventana cuando la búsqueda automática encuentra una versión nueva (se quita
    // con "No volver a recordar" en el propio aviso).
    bool updateReminder = true;
    QDateTime lastUpdateCheck;
    QString latestVersion;
#ifdef KAINT_ANDROID
    bool discordEnabled = false;
#else
    bool discordEnabled = true;
#endif
    bool discordShowFile = true;
    bool discordShowLayer = true;
    bool discordShowFileInfo = true;
    bool discordShowTool = true;
    bool discordShowElapsed = true;
    // Discord y el modo colaborativo.
    bool discordShowCollab = true;
    bool discordShowCollabName = true;
    bool discordInvites = true;
    // 0: preguntar, 1: aceptar siempre, 2: rechazar siempre (PresenceOptions::JoinRequests).
    int discordJoinRequests = 0;
    int discordPartySize = 8;
    bool discordRegisterLaunch = true;

    static AppSettings load();
    void save() const;
};

// Configuración (Alt+X), como el diálogo de Paint.NET 5: secciones con icono a la izquierda,
// opciones a la derecha y los cambios se aplican al momento.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    enum class Page {
        Interface,
        Canvas,
        Tools,
        Tablet,
        Graphics,
        ColorManagement, // (No en kaint.app: ahí lleva a Gráficos.)
        Performance,
        Plugins,
        Discord,
        Collaboration,
        Updates,
        Diagnostics,
        IconPacks,
        Fonts,
        Shapes,
        Customize,
        Keyboard
    };

    SettingsDialog(const AppSettings& current, ToolManager* tools, QWidget* parent = nullptr);
    AppSettings settings() const { return m_settings; }
    void showPage(Page page);
    // Una sección de Interfaz de usuario con la vista simple (para las capturas).
    void showInterfaceSection(int index);
    // Despliega y lleva a la vista una sección de la página actual (objectName; la de P2P o LAN).
    void revealSection(const QString& name);

    // Se aceptó reiniciar Kaint para aplicar el tema KDE (o salir de él) o el idioma; settings()
    // tiene los valores nuevos.
    bool restartRequested() const { return m_restartRequested; }
    // «Restablecer toda la configuración»: borrarla entera y reiniciar Kaint (como recién instalado).
    bool resetAllRequested() const { return m_resetAll; }

    // Texto de la página Diagnósticos (también se copia al portapapeles).
    static QString diagnostics();
    void setDiscordStatus(const QString& text);

signals:
    void settingsChanged(const AppSettings& settings);
    void checkUpdatesRequested();
    // «Actualizar ahora» (Configuración > Actualizaciones) a la versión 'tag'.
    void updateNowRequested(const QString& tag);

private:
    QWidget* createInterfacePage();
    QWidget* createCanvasPage();
    QWidget* createToolsPage(ToolManager* tools);
    QWidget* createTabletPage();
    QWidget* createGraphicsPage();
    QWidget* createColorManagementPage();
    QWidget* createPerformancePage();
    QWidget* createPluginsPage();
    QWidget* createDiscordPage();
    QWidget* createCollabPage();
    // La vista de la página Colaboración (simplificada o compacta, según la configuración).
    QWidget* createCollabView(QWidget* parent, const std::shared_ptr<Collab::Settings>& settings,
                              const std::function<void()>& apply);
    QWidget* createUpdatesPage();
    QWidget* createDiagnosticsPage();
    QWidget* createIconPacksPage();
    QWidget* createFontsPage();
    QWidget* createShapesPage();
    QWidget* createCustomizePage(ToolManager* tools);
    QWidget* createKeyboardPage();
    void refreshEffectMenus();
    void refreshToolOrder();
    void refreshIconPacks();
    void refreshFonts();
    void refreshShapes();
    void refreshShortcuts();
    void refreshPlugins();
    // Vuelve a llenar las listas de complementos y de menús de efectos cuando cambian los
    // complementos, pero al volver al bucle de eventos: PluginManager::changed llega mientras Qt
    // aún está dentro del itemChanged de la casilla que se marcó, y vaciar la lista entonces
    // borraba ese elemento debajo de Qt (cierre inesperado al activar o desactivar complementos).
    void schedulePluginRefresh();
    bool m_pluginRefreshQueued = false;
    // Páginas que se crean al abrirlas por primera vez (su índice y cómo crearla).
    QHash<int, std::function<QWidget*()>> m_lazyPages;
    // Crea la página 'row' si aún no se creó (las que tardan se crean la primera vez que se abren).
    void ensurePage(int row);
    // La página 'row' entera a lo ancho, sin barra horizontal: la ventana crece si hace falta.
    void widenFor(int row);
    int pageWidth() const;
    std::function<void(int)> m_showSection;
    // Barras de búsqueda: deja en la lista solo las páginas con opciones que coinciden.
    void filterSections(const QString& query);
    QHash<int, QString> m_pageText;
    void showPluginDetails();
    void addPlugins();
    // Lo arrastrado a la página Complementos (archivos y carpetas): se copian los complementos que
    // Kaint puede leer; los incompatibles o dañados, no.
    void installDroppedPlugins(const QStringList& paths);
    class QLabel* m_pluginDropStatus = nullptr;
    void changed();
    bool askRestart(const QString& question, const QString& restartText, const QString& cancelText);

    AppSettings m_settings;
    QListWidget* m_sections;
    QStackedWidget* m_pages;
    // En el teléfono, la búsqueda va encima de todo (no junto a la lista de secciones).
    class QLineEdit* m_findAbove = nullptr;
    QTreeWidget* m_pluginList = nullptr;
    QPlainTextEdit* m_pluginDetails = nullptr;
    QCheckBox* m_showIncompatible = nullptr;
    QPushButton* m_openPluginFolder = nullptr;
    // Complementos de Kaint.HTML (en Complementos); su casilla está en Interfaz de usuario.
    QPushButton* m_browsePluginsButton = nullptr;
    QSet<QString> m_collapsedPlugins;
    QLabel* m_updateStatus = nullptr;
    QLabel* m_discordStatus = nullptr;
    ToolOptionsPanel* m_toolDefaults = nullptr;
    QComboBox* m_iconPackChoice = nullptr;
    QListWidget* m_iconPacks = nullptr;
    QLabel* m_iconPackDetails = nullptr;
    QListWidget* m_fonts = nullptr;
    QListWidget* m_shapes = nullptr;
    QTreeWidget* m_effectMenus = nullptr;
    QListWidget* m_toolOrder = nullptr;
    ToolManager* m_toolManager = nullptr;
    class QLineEdit* m_shortcutSearch = nullptr;
    QTreeWidget* m_shortcuts = nullptr;
    QLabel* m_shortcutStatus = nullptr;
    bool m_restartRequested = false;
    bool m_resetAll = false;
};

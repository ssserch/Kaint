#pragma once

#include "app/DiscordPresence.h"
#include "app/dialogs/SettingsDialog.h"
#include "core/ImageIO.h"
#include "core/Selection.h"
#include "core/effects/Effect.h"

#include <QPointer>
#include <QHash>
#include <QMainWindow>
#include <QSet>
#include <QTimer>

#include <atomic>
#include <memory>

class QPrinter;

#include <functional>
#include <initializer_list>

class Canvas;
class CollabController;
class ColorsPanel;
class Document;
class FloatingPanel;
class HistoryPanel;
class LayersPanel;
class QComboBox;
class QLabel;
class QMenu;
class QMenuBar;
class QProgressBar;
class QSlider;
class QTabBar;
class QPushButton;
class QToolButton;
class QUndoCommand;
class QUndoGroup;
class QUndoStack;
class ToolManager;
class ToolOptionsBar;
class Workspace;
struct DocumentState;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

    // Dibuja la imagen en la página (ajustada a ella o a su tamaño real según los PPP).
    static void renderPrint(QPrinter* printer, const QImage& image, double dpi, bool actualSize);

    void openFiles(const QStringList& paths);
    // Un ZIP, tar o tar.gz: se elige qué imágenes abrir (solo las de formatos que Kaint abre) y se
    // abren como imágenes sin archivo.
    void openArchive(const QString& path);
    void newDefaultDocument();
    void restoreSessionOrNew();
    void startupChecks();
    // Primer inicio: la bienvenida con lo básico de la configuración (tema, estilo, idioma y
    // Rich Presence); después ya no vuelve a salir.
    void showWelcome();
    // Kaint.APK: la pantalla de inicio (Nueva, Abrir, Colaboración y las recientes) encima del editor.
    void showAndroidHome(bool animate = true);
    // Copias de recuperación de las imágenes sin guardar (cada pocos minutos).
    void autosave();
    // Se cerró para reiniciar Kaint (tema KDE o idioma).
    bool restartRequested() const { return m_restartRequested; }
    // Se cerró para restablecer toda la configuración (main() la borra antes de abrir Kaint de nuevo).
    bool resetAllRequested() const { return m_resetAllRequested; }
    // Captura de muestra (--screenpreview): abre las imágenes (la primera queda como actual, las
    // demás en la barra de arriba) y guarda la ventana en 'output'. Devuelve el error, si lo hay.
    // 'popup': en vez de la ventana, un menú abierto ("menu:effects", "menu:effects/<submenú>",
    // "menu:adjustments") o el diálogo de un efecto ("effect:<id>").
    // 'gifEditor': 0 el editor de imágenes, 1 el editor de GIF (estudio), 2 el clásico.
    QString screenPreview(const QStringList& files, const QString& output, int gifEditor = 0, const QString& popup = QString());

protected:
    void changeEvent(QEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* obj, QEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    QAction* makeAction(const QString& text, std::initializer_list<const char*> icons, const QKeySequence& key,
                        std::function<void()> fn, QList<QAction*>* group = nullptr);
    void createTopRow();
    void createActions();
    void createMenus();
    void rebuildEffectMenus();
    void createToolBars();
    void createPanels();
    void createStatusBar();
    void rebuildRecentMenu();

    // Documentos
    void addDocument(Document* doc);
    void setCurrentDocument(Document* doc, bool force = false);
    // 'ask' en falso cierra sin preguntar (ya se preguntó por todas con maybeSaveAll).
    bool closeDocument(Document* doc, bool ask = true);
    bool maybeSave(Document* doc);
    // Pregunta por las imágenes sin guardar de 'docs': con varias, una sola vez por todas (como
    // Paint.NET) o una por una, según la configuración. Falso si se cancela.
    bool maybeSaveAll(const QList<Document*>& docs, bool quitting);
    void updateTab(Document* doc);
    void updateTitle();
    void updateActions();
    void updateStatus();

    // Archivo
    void newImage();
    void open();
    void acquireFromScanner();
    bool save(Document* doc);
    // Con 'suffix' («gif»), ese formato ya elegido (Exportar GIF del editor de GIF).
    bool saveAs(Document* doc, const QString& suffix = {});
    // Archivo > Editor de GIF: la imagen actual pasa de una vista a otra.
    void toggleGifEditor();
    // Archivo > Editor de GIF > Estudio o Clásico: abre ese (o vuelve al editor de imágenes si ya se
    // estaba en él).
    void openGifEditor(bool classic);
    void exportAnimation(const QString& format);
    bool inClassicGifEditor() const;
    // La imagen actual se ve en el editor de GIF.
    bool inGifEditor() const;
    // Ejecuta 'work' en otro hilo sin congelar la ventana (con «label» en una ventana de progreso si
    // tarda); devuelve lo que devuelva.
    // Con 'progress' (de 0 a 1000; -1: sin saber), la barra avanza y la ventana sale enseguida (el
    // renderizado de las animaciones del editor de GIF).
    bool runInBackground(const QString& label, const std::function<bool()>& work,
                         std::shared_ptr<std::atomic<int>> progress = nullptr);
    void updateCentralView();
    bool saveAll();
    // "Guardar todos": nombre, formato y orden de todas las imágenes abiertas en un diálogo.
    void saveAllAs();
    bool writeFile(Document* doc, const QString& requestedPath);
    // Un documento de Android (content://): en un temporal con la extensión del formato y copiado allí.
    bool writeContentDocument(Document* doc, const QString& uri);
    void print();
    bool closeAll(Document* except = nullptr);
    void switchImage(int delta);
    void moveImageTab(int delta);
    void showTabMenu(const QPoint& pos);

    // Edición
    void undo();
    void redo();
    void cut();
    void copy(bool merged);
    void paste();
    void pasteIntoNewLayer();
    void pasteIntoNewImage();
    void selectAll();
    void deselect();
    void copySelection();
    void pasteSelection(SelectionMode mode);
    enum class SelectionReshape { Grow, Shrink, Feather };
    void reshapeSelection(SelectionReshape kind);
    // Guarda el contorno de la selección como una forma personalizada (para dibujarla con Formas).
    void saveSelectionAsShape();
    void invertSelection();
    void eraseSelection(const QString& text);
    void fillSelection();
    QImage clipboardImage() const;
    // Pega 'img' (del portapapeles) flotando con Mover píxeles, con la forma de lo copiado.
    void startPaste(const QImage& img, const QString& text);
    bool ensureCanvasFits(const QImage& image, const QString& title, bool importing = false);

    // Imagen 'dpi' > 0 cambia también la resolución del documento.
    void transformDocument(const QString& text, const QString& icon, QSize newSize,
                           const std::function<QImage(const QImage&, int)>& fn, double dpi = 0);
    void cropToSelection();
    void resizeImage();
    void resizeCanvas();
    // 'background': con qué se rellena lo nuevo de la capa de abajo (inválido: el color secundario).
    void resizeCanvasTo(QSize size, Qt::Alignment anchor, const QString& text, double dpi = 0, QColor background = QColor());
    void flipImage(bool horizontal);
    void rotateImage(int degrees);
    void colorProfile();
    void editAnimation();
    QPrinter* printer();
    void flatten();
    void flattenDocument(Document* doc);

    // Capas
    void addLayer();
    void deleteLayer();
    void duplicateLayer();
    void mergeLayerDown();
    void importLayer();
    // Agrega la imagen como capa nueva sobre la activa (Importar desde archivo, soltar como capa).
    bool importImageAsLayer(const QImage& image, const QString& name);
    void flipLayer(bool horizontal);
    void reduceColors();
    void rotateLayer180();
    void moveLayer(int delta);
    void moveLayerTo(int from, int to);
    void selectLayer(int index);
    void layerProperties();
    void toggleLayerVisibility(int index);
    void toggleAlphaLock();
    void soloLayer(int index);
    void rotateZoomLayer();

    // Efectos
    void runEffect(const Effect* effect, bool repeat);
    EffectContext effectContext() const;

    void push(QUndoCommand* cmd, const QString& icon);
    void finishTool();

    // Configuración
    // 'section': el nombre de una sección de la página que se muestra a la vista (P2P, LAN).
    void showSettings(SettingsDialog::Page page = SettingsDialog::Page::Interface, const QString& section = {});
    void applySettings();
    void updateToolIconColors();
    void applyCanvasAppearance();
    void showImageList();
    void syncLayerWithHistory();
    void applyThemeLayout();
    void restartWith(const AppSettings& settings);
    void offerRecovery();
    void showToolHint(const QString& hint);
    void refreshHint();
    void prepareHistoryJump();
    void syncToolWithHistory();
    QPoint pastePosition(const QImage& image) const;
    void keepOpaque();
    void placeCaptionButtons();
    // La fila de la barra de título cambia de alto al maximizar o restaurar la ventana.
    void updateCaptionRow();
    void repaintTopRow();
    QTimer* m_topRepaint = nullptr;
    void setUnit(int unit);
    void checkForUpdates(bool interactive);
    // «Actualizar ahora»: guarda lo pendiente y actualiza a 'tag' (Updater).
    void updateNow(const QString& tag);
    void checkHistoryMemory();
    // Windows: la barra de título se ve activa mientras la ventana activa sea de Kaint.
    void syncTitleBarActivation();
    // Copia a la carpeta de complementos los filtros, looks y ajustes soltados en la ventana.
    void installDroppedPlugins(const QStringList& files);
    // Imágenes soltadas en la ventana: con una imagen abierta se pregunta, como en Paint.NET, si se
    // abren o se agregan como capas.
    void handleDroppedImages(const QStringList& files, const QImage& image);
    // Con el estilo de Paint.NET, la barra principal tan ancha como la fila de menús.
    void alignMainToolBar();
    // Modo móvil (Configuración > Interfaz de usuario; desactivado de fábrica), como Kaint.HTML en
    // el teléfono: según la configuración y el ancho de la ventana.
    void updateMobileMode();
    void setMobileMode(bool on);
    // La fila de arriba del modo móvil o la de siempre (la barra de menús y la principal).
    void placeTopRow();
    // En el modo móvil, sin la posición del cursor (también al volver del editor de GIF).
    void applyMobileStatusBar();
    PresenceInfo presenceInfo() const;
    void updatePresence();
    void updateCollabActions();

    Canvas* m_canvas;
    Workspace* m_workspace;
    // El área central: el lienzo con sus ventanas o, con Archivo > Editor de GIF, el editor de GIF
    // (cada imagen recuerda en cuál está).
    class QStackedWidget* m_central = nullptr;
    class GifEditor* m_gifEditor = nullptr;
    // El editor de GIF clásico (los fotogramas en tarjetas); las imágenes que se ven en él (también
    // están en m_gifDocs).
    class GifClassicEditor* m_gifClassic = nullptr;
    QSet<Document*> m_gifDocs;
    QSet<Document*> m_classicDocs;
    bool m_optionsHiddenForGif = false;
    // Modo móvil: si está puesto; las ventanas en las esquinas; la rueda con las ventanas,
    // Configuración y Ayuda; el disquete con el menú Archivo; la papelera (borrar la selección); el
    // botón de las opciones de la herramienta, y lo de la barra principal que se esconde.
    bool m_mobile = false;
    class MobilePanels* m_mobilePanels = nullptr;
    class AndroidHome* m_androidHome = nullptr;
    QToolButton* m_mobileMore = nullptr;
    QAction* m_mobileFile = nullptr;
    QAction* m_mobileErase = nullptr;
    QAction* m_optionsToggle = nullptr;
    // La fila de arriba del modo móvil (los menús y la barra en varias líneas, como en Kaint.HTML) y
    // sus opciones de la herramienta: se crean la primera vez que se entra en el modo.
    class MobileTopBar* m_mobileTop = nullptr;
    class ToolOptionsFlow* m_mobileOptions = nullptr;
    QList<QAction*> m_desktopBarActions;
    QList<std::pair<FloatingPanel*, QAction*>> m_panelActions;
    CollabController* m_collab = nullptr;
    ToolManager* m_tools = nullptr;
    ToolOptionsBar* m_options = nullptr;
    QTabBar* m_tabs = nullptr;
    QToolButton* m_listButton = nullptr;
    QUndoGroup* m_undoGroup;

    QList<Document*> m_docs;
    Document* m_doc = nullptr;

    FloatingPanel* m_toolsPanel = nullptr;
    FloatingPanel* m_historyPanel = nullptr;
    FloatingPanel* m_layersPanel = nullptr;
    FloatingPanel* m_colorsPanel = nullptr;
    HistoryPanel* m_history = nullptr;
    HistoryPanel* m_gifHistory = nullptr;
    // Lo de la barra de estado escondido mientras se está en el editor de GIF.
    QList<QPointer<QWidget>> m_statusHiddenForGif;
    LayersPanel* m_layers = nullptr;
    ColorsPanel* m_colors = nullptr;

    QMenuBar* m_menuBar = nullptr;
    QMenu* m_adjustmentsMenu = nullptr;
    QMenu* m_effectsMenu = nullptr;
    QList<QAction*> m_effectActions;
    QList<QMenu*> m_effectSubmenus;
    QWidget* m_cornerButtons = nullptr;
    class QHBoxLayout* m_cornerLayout = nullptr;
    QHash<const QUndoStack*, int> m_historyIndex;
    class QGridLayout* m_topLayout = nullptr;
    // Fila de los menús en la de arriba: 1 con la barra de título simulada (Linux, Paint.NET).
    int m_menuRow = 0;
    class CaptionTitle* m_captionTitle = nullptr;
    class CaptionButtons* m_captionButtons = nullptr;
    // Guarda el sitio de los botones de la ventana en la fila de arriba (ellos van pegados a la esquina).
    QWidget* m_captionSpacer = nullptr;
    int m_captionRow = 0;

    QLabel* m_hintIcon = nullptr;
    // Iconos de la barra de estado (se vuelven a pintar al cambiar de paquete de iconos).
    QList<std::pair<QLabel*, QIcon>> m_statusIcons;
    QLabel* m_hint = nullptr;
    QLabel* m_posLabel = nullptr;
    QLabel* m_selLabel = nullptr;
    QComboBox* m_zoomBox = nullptr;
    // Con la vista girada, cuántos grados (un clic la deja sin girar).
    QToolButton* m_rotationButton = nullptr;
    // El recuadro con los grados sobre el lienzo en el modo móvil (RotationChip).
    QPushButton* m_rotationChip = nullptr;
    QSlider* m_zoomSlider = nullptr;
    QToolButton* m_unitButton = nullptr;
    QProgressBar* m_progress = nullptr;
    AppSettings m_settings;

    QList<QAction*> m_docActions;
    // Atajos que solo tienen sentido en el editor de imágenes (las letras de las herramientas).
    QList<QAction*> m_imageOnlyActions;
    QList<QAction*> m_selActions;
    QHash<QString, QAction*> m_act;
    QMenu* m_recentMenu = nullptr;

    const Effect* m_lastEffect = nullptr;
    // Los efectos de BoltBait activados la última vez que se aplicó la configuración.
    QStringList m_appliedBoltBait;
    // El sistema de complementos de Paint.NET aplicado (-1: todavía ninguno).
    int m_appliedPluginRuntime = -1;
    // Filas que ocupa la tira de imágenes en la fila de arriba.
    int m_tabsColumnRows = 2;
    QHash<QString, ParamValues> m_effectValues;
    QHash<QString, ImageIO::SaveOptions> m_saveOptions;
    QString m_lastDir;

    QTimer m_thumbTimer;
    QSet<Document*> m_thumbDirty;
    QTimer m_historyTimer;
    DiscordPresence* m_discord = nullptr;
    std::unique_ptr<QPrinter> m_printer;
    bool m_printActualSize = false;
    QTimer m_presenceTimer;
    int m_toolBeforeEraser = -1;
    bool m_restartRequested = false;
    bool m_resetAllRequested = false;
    class MediaControls* m_media = nullptr;
    class Layer3D* m_layer3d = nullptr;
    // Barras de búsqueda (sección Kaint de Explorar complementos): el campo de la barra de menús.
    class QuickSearch* m_quickSearch = nullptr;
    void applySearchBars();
    QPoint m_copyOrigin;
    quint64 m_copySignature = 0;
    // Solo en las capturas de la tira (--preview-popup strip): la corona y el equipo de las
    // imágenes que se muestran como de una sesión colaborativa.
    QHash<const Document*, QPair<int, int>> m_previewCollab;
    bool m_syncingHistory = false;
    QString m_toolHint;
    QTimer m_autosaveTimer;
    // Mientras se abren las imágenes de un archivo comprimido: la carpeta temporal donde están.
    QString m_archiveTemp;
};

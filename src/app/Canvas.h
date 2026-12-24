#pragma once

#include "app/Icons.h"
#include "app/Ruler.h"
#include "core/Selection.h"

#include <QAbstractScrollArea>
#include <QColorTransform>
#include <QHash>
#include <QImage>
#include <QPainterPath>
#include <QRegion>
#include <QPixmap>
#include <QElapsedTimer>
#include <QEvent>
#include <QTimer>

#include <optional>

class Document;
class GpuCanvasViewport;
class Tool;
struct ToolEvent;

// Vista del documento: compone las capas en una caché, la dibuja con zoom y desplazamiento y
// reparte los eventos del ratón/tableta a la herramienta activa.
class Canvas : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit Canvas(QWidget* parent = nullptr);

    void setDocument(Document* doc);
    // Con una capa 3D delante, las herramientas que pintan giran, mueven o escalan el modelo.
    void setLayer3D(class Layer3D* controller) { m_layer3d = controller; }
    // Si lo que se arrastra con el botón izquierdo va a la capa 3D (y el cursor es el normal).
    bool routes3D() const;
    // «Mover píxeles» con una capa 3D delante: su cuadro mueve, gira y cambia el tamaño del modelo.
    bool box3D() const;
    Document* document() const { return m_doc; }
    void forgetDocument(Document* doc);

    void setTool(Tool* tool);
    Tool* tool() const { return m_tool; }

    qreal zoom() const { return m_zoom; }
    void setZoom(qreal zoom, std::optional<QPointF> anchor = std::nullopt);
    // Giro de la vista (grados, alrededor del centro), como en Kaint.APK: solo se ve girada; la
    // imagen no cambia. Alt + rueda (Alt+Mayús, de grado en grado) o Ver > Girar la vista.
    void setViewRotation(qreal degrees);
    qreal viewRotation() const { return m_rotation; }
    // Una posición de la ventana (lo que llega del ratón) en las coordenadas de la vista sin girar,
    // que son las que usan las herramientas.
    QPointF toLogical(const QPointF& device) const;
    void zoomIn(std::optional<QPointF> anchor = std::nullopt);
    void zoomOut(std::optional<QPointF> anchor = std::nullopt);
    // Como Paint.NET: «Zum a ventana» deja la imagen como al abrirla (al 100 % si cabe; si no,
    // ajustada a la ventana) y centrada. Con la vista así, las barras de desplazamiento se ocultan y
    // el botón cambia de icono; otro clic vuelve a la vista de antes.
    void zoomToWindow();
    void toggleZoomToWindow();
    qreal windowZoom() const;
    bool atWindowZoom() const;
    void zoomToRect(const QRectF& imageRect);
    void actualSize();
    static const QList<qreal>& zoomPresets();

    qreal scale() const;
    QPointF viewToImage(const QPointF& p) const;
    QPointF imageToView(const QPointF& p) const;
    QRectF imageToView(const QRectF& r) const;
    QTransform imageToViewTransform() const;
    QRect visibleImageRect() const;
    void scrollByView(const QPointF& delta);

    const QImage& composite() const { return m_composite; }
    bool pixelGrid() const { return m_pixelGrid; }
    void setPixelGrid(bool on);
    // Con la vista girada, la imagen suavizada; si no (de fábrica), con sus píxeles nítidos.
    void setSmoothRotation(bool on);

    void updateOverlay();
    // Solo lo que ocupa 'imageRect' (en la imagen) y 'margin' píxeles de la vista alrededor.
    void updateOverlay(const QRectF& imageRect, int margin);
    // Rectángulo de la imagen dibujado como el contorno de una selección rectangular: tinte
    // azul y hormigas en los bordes de los píxeles (la herramienta Zum lo usa para su recuadro).
    void drawMarchingRect(QPainter& p, const QRectF& imageRect, bool tint) const;
    // El contorno de 'sel' con las hormigas de la selección (las mismas, que avanzan): lo que una
    // herramienta está seleccionando (lazo, lazo magnético...) o la selección que arrastra.
    // 'imageTransform': dónde queda en la imagen (al arrastrarla, desplazada).
    void drawSelectionAnts(QPainter& p, const Selection& sel, const QTransform& imageTransform = QTransform()) const;
    // Un trazado (abierto o cerrado) en coordenadas de la imagen con esas hormigas.
    void drawAntsPath(QPainter& p, const QPainterPath& imagePath, const QTransform& imageTransform = QTransform()) const;
    // Hormigas en movimiento también sin selección, mientras una herramienta las dibuja.
    void setOverlayAnts(bool on);
    // Aviso breve junto al puntero, encima de la imagen (a una herramienta le falta algo para
    // empezar: el origen del Tampón de clonar o del Pincel corrector). Se va solo a los pocos
    // segundos; la barra de estado sola pasaba desapercibida.
    void showNotice(const QString& text);
    void updateCursor();
    void setToolCursor(const QCursor& cursor);
    // Con el puntero quieto sobre el lienzo, la herramienta vuelve a elegir su cursor (después de
    // deshacer, por ejemplo: la flecha de girar no se queda si ya no hay nada que girar).
    void refreshToolCursor();

    // Reglas y unidades de medida
    void setRulersVisible(bool on);
    void setRulerStyle(Ruler::Style style);
    bool rulersVisible() const { return m_rulersVisible; }
    void setUnit(Unit unit);
    Unit unit() const { return m_unit; }
    QPointF cursorImagePos() const { return viewToImage(m_mouseView); }
    bool cursorInside() const { return m_mouseInside; }
    // El puntero pasó alguna vez por el lienzo (su última posición sigue valiendo al salir).
    bool cursorSeen() const { return m_mouseSeen; }

    // Punteros de los demás participantes de la sesión colaborativa (en coordenadas de la imagen):
    // un triángulo de su color y, al lado, su nombre con el icono de su herramienta.
    struct RemotePointer {
        QPointF pos;
        QColor color;
        QString name;
        QIcon tool;
        // Lo que está dibujando (modo colaborativo): 1 trazo, 2 línea (del primer punto al último),
        // 3 rectángulo; con su color (no válido: borra) y grosor (píxeles de la imagen).
        int liveKind = 0;
        QVector<QPointF> path;
        QColor liveColor;
        qreal liveSize = 0;
        // Su último mensaje del chat, en un globo junto al puntero.
        QString bubble;
    };
    Qt::MouseButton toolButton() const { return m_toolButton; }
    void setRemotePointers(const QList<RemotePointer>& pointers);

    // Ajustes del lienzo (diálogo Configuración)
    void setAppearance(bool dropShadow, const QColor& border, int checkerBrightness);
    void setOverscroll(bool on);
    // Zum y desplazamiento con la rueda animados (como PhotoCraft).
    void setSmoothNavigation(bool on) { m_smoothNav = on; }
    // Arrastre suave: al soltar la vista tras arrastrarla, sigue con su velocidad y se frena.
    void setSmoothDrag(bool on) { m_smoothDrag = on; }
    // Un arrastre de la vista (la Mano; el botón central y la barra espaciadora van aquí dentro): sus
    // posiciones ('start' al pulsar), para seguir deslizándose al soltar (releasePan) si se eligió.
    void trackPan(const QPointF& viewPos, bool start = false);
    void releasePan();
    bool overscroll() const { return m_overscroll; }
    void setAutoScroll(bool on) { m_autoScroll = on; }
    // Pantalla táctil: girar la imagen con dos dedos (si no, solo se acerca y se mueve).
    void setTouchRotate(bool on) { m_touchRotate = on; }

signals:
    void zoomChanged(qreal zoom);
    // La imagen se movió en la vista (zum, desplazamiento, tamaño o documento): las ventanas
    // flotantes miran si la tapan.
    void viewChanged();
    void rulersVisibilityChanged(bool visible);
    void cursorMoved(QPoint imagePos, bool inside);
    // Se pulsó o se soltó el botón con el que trabaja la herramienta (el modo colaborativo manda
    // el trazo en vivo).
    void toolButtonChanged();
    void deselectRequested();
    void tabletEraserChanged(bool eraser);
    // Se pulsó la unidad en la esquina de las reglas: la que se pide.
    void unitRequested(int unit);

protected:
    bool event(QEvent* e) override;
    bool viewportEvent(QEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;
    void inputMethodEvent(QInputMethodEvent* e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

private:
    struct ViewState {
        qreal zoom = 1;
        QPointF origin;
    };

    QPointF origin() const;
    void originLimits(qreal content, qreal view, qreal* lo, qreal* hi) const;
    void clampOrigin();
    void applyZoom(qreal zoom, std::optional<QPointF> anchor);
    void fitInitial();
    void updateScrollBars();
    void centerOn(const QPointF& imagePoint);
    qreal edgeOrigin(Qt::Orientation axis, bool start) const;
    ToolEvent makeEvent(QMouseEvent* e) const;
    // El botón de la herramienta se soltó sin que llegara el aviso: se suelta ahora.
    void releaseLostButton(QMouseEvent* e);
    // Pincel y demás herramientas de trazos: una flecha mueve el puntero un píxel de la imagen.
    bool nudgePointer(QKeyEvent* e);
    void onPixelsChanged(const QRect& r);
    void onSizeChanged();
    void onSelectionChanged();
    void onColorSpaceChanged();
    void renderRegion(const QRect& r);
    void applyCursor(const QCursor& cursor);
    void nextCursorFrame();
    void drawSelection(QPainter& p) const;
    // Las hormigas de Paint.NET: una línea negra de un píxel de la pantalla y, encima, trazos
    // blancos de cuatro píxeles que avanzan por el contorno. 'path' va en píxeles del dispositivo
    // (el pintor ya está en ellos); 'antialias': suavizado (curvas, diagonales y zum por debajo del
    // 100 %) o nítido en píxeles enteros.
    void strokeAnts(QPainter& p, const QPainterPath& path, bool antialias) const;
    // Contornos cerrados entre píxeles de la imagen (el interior a la derecha de su sentido) como
    // hormigas: con el zum al 100 % o más, en el primer píxel de dentro de la selección por los
    // cuatro lados; por debajo, suavizados (los escalones de menos de un píxel se ven como una
    // línea seguida). 'cacheFor': la selección de la que salen, para no rehacerlos en cada paso.
    void drawAntsLoops(QPainter& p, const QVector<QPolygonF>& loops, const Selection& cacheFor = {},
                       const QTransform& imageTransform = QTransform()) const;
    // Hormigas en píxeles enteros de la pantalla: tramos horizontales o verticales (en píxeles del
    // dispositivo, extremos incluidos), con un patrón que sigue la posición. Solo para selecciones
    // con tantísimos tramos (ruido) que seguir su contorno sería lento.
    void drawAntsSpans(QPainter& p, const QVector<QLine>& spans) const;
    void drawRemotePointers(QPainter& p) const;
    QRect remotePointerRect(const RemotePointer& r) const;
    void drawPixelGrid(QPainter& p, const QRect& src) const;
    QRect brushOutlineRect(const QPointF& center) const;
    void layoutRulers();
    void updateRulers();
    bool keyboardScroll(QKeyEvent* e);
    void updateAutoScroll(const QPointF& viewPos);
    void autoScrollStep();
    void followPointer();
    const QImage& selectionTint() const;

    Document* m_doc = nullptr;
    Tool* m_tool = nullptr;
    QImage m_composite;
    // Configuración › Gráficos: el área de dibujo con OpenGL (nulo si el lienzo va con el procesador).
    GpuCanvasViewport* m_gpu = nullptr;
    // Lo que hace paintEvent (con la GPU, lo llama paintGL del área de dibujo, con su dispositivo):
    // 'area' es lo que se repinta.
    void paintView(QPaintDevice* target, const QRect& area);
    QColorTransform m_toDisplay;
    qreal m_zoom = 1.0;
    qreal m_rotation = 0;
    // Repinta 'r' (en la vista sin girar); con la vista girada, todo.
    void updateView(const QRect& r);
    void updateView(const QRectF& r) { updateView(r.toAlignedRect()); }
    void updateView(const QRegion& r);
    QPointF m_origin;
    bool m_overscroll = true;
    bool m_smoothNav = false;
    bool m_smoothDrag = true;
    // El zum de los botones (zoomIn, zoomOut): animado con el zum suave.
    void zoomStepTo(qreal zoom, std::optional<QPointF> anchor);
    QTimer m_smoothTimer;
    qreal m_zoomTarget = 1.0;
    QPointF m_zoomAnchor;
    bool m_zoomAnimating = false;
    QPointF m_scrollTarget;
    bool m_scrollAnimating = false;
    void smoothStep();
    void smoothZoomBy(qreal factor, const QPointF& anchor);
    void smoothScrollBy(const QPointF& delta);
    bool m_syncingBars = false;
    QSize m_lastViewport;
    bool m_fitPending = false;
    QHash<Document*, ViewState> m_views;

    bool m_panning = false;
    class Layer3D* m_layer3d = nullptr;
    bool m_drag3d = false;
    Qt::MouseButton m_drag3dButton = Qt::LeftButton;
    bool m_spaceDown = false;
    QPointF m_panLast;
    Qt::MouseButton m_toolButton = Qt::NoButton;

    qreal m_pressure = 1.0;
    bool m_tabletDown = false;
    bool m_eraserTip = false;

    bool m_autoScroll = true;
    QTimer m_autoScrollTimer;
    QPointF m_autoScrollDelta;
    QPointF m_lastToolPos;
    // Dónde dejaron las flechas el puntero: la posición exacta en la vista y la redondeada en la
    // pantalla (el movimiento que llega de ella se toma en la exacta).
    QPointF m_nudgeView;
    QPoint m_nudgeGlobal;
    bool m_nudged = false;
    Qt::MouseButtons m_lastButtons;
    Qt::KeyboardModifiers m_lastModifiers;
    QPointF m_mouseView;
    bool m_mouseInside = false;
    bool m_mouseSeen = false;

    // Cursor animado (el puntero del sistema con la miniatura): sus fotogramas y el que se ve.
    QList<Icons::CursorFrame> m_cursorFrames;
    int m_cursorFrame = 0;
    QTimer m_cursorTimer;

    class QLabel* m_notice = nullptr;
    QTimer m_noticeTimer;
    QTimer m_antsTimer;
    int m_antsOffset = 0;
    bool m_overlayAnts = false;
    bool m_pixelGrid = false;
    bool m_smoothRotation = false;
    QPixmap m_checker;
    qreal m_zoomBeforeFit = 0;
    QPointF m_centerBeforeFit;

    // Pantallas táctiles, como Kaint.HTML: un dedo pinta como el botón izquierdo (tras esperar un
    // momento por si llega otro); con dos, pellizcar acerca o aleja, girarlos gira la imagen (con
    // imán a 0°, 90°, 180° y 270°) y arrastrarlos la mueve, todo a la vez, con el punto de la imagen
    // que estaba entre los dedos siempre entre ellos.
    bool handleTouch(class QTouchEvent* e);
    void sendTouchMouse(QEvent::Type type, const QPointF& pos, const QPointF& global);
    void flushTouch();
    // Llegó el segundo dedo con el trazo ya empezado: se termina y, si acababa de empezar, se deshace.
    void abortTouchStroke(const QPointF& pos, const QPointF& global);
    void beginTouchGesture(const QPointF& a, const QPointF& b);
    void updateTouchGesture(const QPointF& a, const QPointF& b);
    // Inercia: al soltar los dedos, la imagen sigue con la velocidad de los últimos 100 ms y se
    // frena poco a poco (se para al tocar, hacer clic o usar la rueda).
    void startFling();
    void flingStep();
    void stopFling();
    QTimer m_flingTimer;
    QElapsedTimer m_flingClock;
    QPointF m_flingVelocity;
    QElapsedTimer m_gestureClock;
    QList<std::pair<qint64, QPointF>> m_gestureSamples;
    bool m_touchRotate = true;
    QTimer m_touchTimer;
    bool m_touchPending = false;
    bool m_touchStroke = false;
    // Tras el gesto, el dedo que queda no pinta hasta levantarlos todos.
    bool m_touchBlocked = false;
    QPointF m_touchPress, m_touchPressGlobal;
    QList<std::pair<QPointF, QPointF>> m_touchMoves;
    QElapsedTimer m_touchStrokeAge;
    struct TouchGesture {
        bool active = false;
        bool rotating = false;
        qreal distance = 1;
        qreal angle = 0;
        qreal zoom = 1;
        qreal rotation = 0;
        QPointF image;
    } m_gesture;
    QList<Qt::MouseButton> m_extraButtons;

    bool m_rulersVisible = false;
    Unit m_unit = Unit::Pixels;
    Ruler* m_hRuler = nullptr;
    Ruler* m_vRuler = nullptr;
    QWidget* m_rulerCorner = nullptr;

    bool m_dropShadow = true;
    QColor m_border;
    mutable QImage m_tint;
    // La selección del tinte guardado (una copia: así sus datos no se liberan y otra selección nueva no
    // puede ocupar la misma dirección, que era la clave de antes; entonces se reutilizaba el tinte de
    // la selección anterior, estirado, y se veía teñido lo que no estaba seleccionado).
    mutable Selection m_tintSelection;
    // El contorno de la selección ya en píxeles del dispositivo, mientras no cambien ella ni la vista.
    mutable struct {
        Selection selection;
        QTransform transform;
        qreal dpr = 0;
        QPainterPath path;
        bool antialias = false;
        // Las celdas de la vista por las que pasa el contorno (lo que repinta el paso de las
        // hormigas); vacía, sin calcular.
        QRegion region;
        bool regionValid = false;
    } m_antsCache;
    QRegion antsRegion() const;
    void forgetSelectionCaches();
    QList<RemotePointer> m_remotePointers;
};

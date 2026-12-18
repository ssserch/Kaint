#pragma once

// Las capas 3D en la ventana: la barra de arriba (girar, mover, tamaño, textura, luz y
// «Renderizar como imagen»), lo que hace el ratón en el lienzo con una capa 3D delante y abrir o
// importar un modelo. Lo que cambia entra en el historial como un cambio de las propiedades de la
// capa (LayerPropsCommand), que vuelve a dibujar la escena.

#include "app/tools/Tool.h"
#include "app/tools/TransformBox.h"
#include "core/Layer.h"
#include "core/Scene3D.h"

#include <QCursor>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QTransform>

#include <functional>
#include <vector>

class Document;
class QAction;
class QCheckBox;
class QComboBox;
class QKeyEvent;
class QLabel;
class QPushButton;
class QSlider;
class ColorButton;
class QPainter;
class QToolBar;
class QUndoCommand;
class QWidget;

class Layer3D : public QObject {
    Q_OBJECT
public:
    using Pusher = std::function<void(QUndoCommand*, const QString& icon)>;
    Layer3D(QWidget* window, Pusher push);

    QToolBar* bar() const { return m_bar; }
    void setDocument(Document* doc);
    // La capa activa es 3D.
    bool active() const;
    static bool isLayer3D(const Layer* layer) { return layer && layer->props.scene3d; }
    // Las herramientas que sirven con una capa 3D delante (las que no cambian sus píxeles: las de
    // selección, el zum, la mano y el cuentagotas). Las demás salen en gris.
    static bool compatible(ToolId id);
    // Se eligió Girar, Mover o Tamaño en la barra: arrastrar cambia el modelo también con una
    // herramienta compatible (hasta que se elige otra herramienta).
    bool engaged() const { return m_engaged; }
    void setEngaged(bool on);
    // Lo que hace el puntero en el lienzo con el modo elegido (para la barra de estado) y su icono.
    QString hint() const;
    QIcon hintIcon() const;

    // El modelo de un archivo en una capa 3D nueva, encima de la activa.
    bool importModel(Document* doc, const QString& path, QWidget* parent);
    // Una capa 3D vacía (para dibujar en ella con el pincel 3D, o combinar otras), encima de la activa.
    void addEmptyLayer(Document* doc);

    // Pincel 3D (la función de la sección Kaint de Explorar complementos): su modo en la barra 3D y
    // su ventana de opciones, que sale con una capa 3D delante. Arrastrar dibuja tubos (u otras
    // secciones) en la escena; los puntos blancos son los nodos del trazo elegido, que se mueven
    // como los de un vector (con Mayús, hacia delante o hacia atrás). Un clic fuera de ellos lo
    // suelta; Ctrl+clic en un trazo lo vuelve a elegir.
    void setBrushAvailable(bool on);
    bool brushAvailable() const { return m_brushAvailable; }
    // El modo Pincel 3D (al elegir el Pincel con una capa 3D delante).
    void chooseBrush();
    // Si la herramienta elegida es el Pincel: el Pincel 3D (y su ventana) solo van con él.
    void setBrushTool(bool on);
    QAction* brushAction() const { return m_brush; }
    QWidget* brushPanel();
    // Lo que el lienzo necesita para los nodos: de la imagen a la vista (antes de press()).
    void setImageToView(const QTransform& t) { m_imageToView = t; }
    void paintOverlay(QPainter& p, const QTransform& imageToView);
    QCursor cursorAt(QPointF viewPos, const QTransform& imageToView);
    // Supr borra el trazo elegido; Esc lo suelta.
    bool brushKey(QKeyEvent* e);
    // Una imagen nueva (fondo blanco) con el modelo en una capa 3D.
    static Document* openModel(const QString& path, QString* error, QStringList* warnings);

    // El ratón en el lienzo (coordenadas de la imagen) con una capa 3D delante.
    void press(QPointF pos, Qt::KeyboardModifiers modifiers);
    void move(QPointF pos, Qt::KeyboardModifiers modifiers);
    void release();
    bool dragging() const { return m_dragging; }

    // «Mover píxeles» con una capa 3D delante (sin Girar, Mover o Tamaño elegidos en la barra): el
    // cuadro de transformación alrededor del modelo, como con los píxeles. Dentro se mueve, con los
    // tiradores cambia el tamaño (sin estirarlo) y justo fuera del borde, o con el botón derecho,
    // gira. 'pos' en la imagen y 'viewPos' en la vista. true si empieza a arrastrar (luego, move y
    // release).
    bool boxPress(QPointF pos, QPointF viewPos, const QTransform& imageToView, bool right);
    QCursor boxCursor(QPointF viewPos, const QTransform& imageToView);
    void paintBox(QPainter& p, const QTransform& imageToView);
    // Las flechas mueven el modelo un píxel (con Mayús, diez).
    bool boxKey(QKeyEvent* e);

signals:
    void message(const QString& text);
    // Cambió si hay una capa 3D delante o si la barra está enganchada.
    void stateChanged();
    // La ventana del pincel 3D debe verse (o no).
    void brushPanelWanted(bool on);
    // Hay que volver a dibujar lo de encima del lienzo (los nodos).
    void overlayChanged();
    // Cambió lo que dice hint() (con el Pincel 3D, al elegir un trazo o soltarlo).
    void hintChanged();

private:
    void refresh();
    Layer* layer() const;
    // Pone la escena nueva en la capa activa (con su paso en el historial).
    void apply(const Scene3D::View& view, const QImage& texture, const QString& text);
    void chooseTexture();
    void lighting();
    void rasterize();
    void boxMove(QPointF pos, Qt::KeyboardModifiers modifiers);
    // Lo que ocupa el modelo dibujado en la capa (en la imagen).
    QRectF modelBounds();
    // Pincel 3D.
    bool brushMode() const;
    void brushPress(QPointF pos, Qt::KeyboardModifiers modifiers);
    void brushMove(QPointF pos, Qt::KeyboardModifiers modifiers);
    void brushRelease();
    // La escena con los trazos cambiados (con su paso en el historial).
    void applyStrokes(const std::vector<Scene3D::Stroke>& strokes, const QString& text);
    Scene3D::Stroke brushStyle() const;
    void syncBrushControls();
    void brushControlsChanged();
    void select(int stroke);
    int strokeAt(QPointF viewPos) const;
    int nodeAt(QPointF viewPos) const;
    void syncBrushPanel();
    // Un trazo con lo elegido en la ventana por los puntos dibujados (en la imagen); 'simplify':
    // solo los nodos que hacen falta.
    Scene3D::Stroke strokeFrom(const std::vector<QPointF>& points, bool simplify) const;

    QWidget* m_window;
    Pusher m_push;
    QPointer<Document> m_doc;
    QToolBar* m_bar = nullptr;
    QAction* m_rotate = nullptr;
    QAction* m_move = nullptr;
    QAction* m_size = nullptr;
    QAction* m_noTexture = nullptr;
    bool m_dragging = false;
    bool m_engaged = false;
    bool m_wasActive = false;
    bool m_moved = false;
    QPointF m_start;
    LayerProps m_before;
    Scene3D::View m_view;
    TransformBox m_box;
    bool m_boxDrag = false;
    TransformBox::Mode m_boxMode = TransformBox::Mode::None;
    qint64 m_boundsKey = 0;
    QRectF m_bounds;

    // Pincel 3D.
    QAction* m_brush = nullptr;
    bool m_brushTool = false;
    bool m_brushAvailable = false;
    bool m_panelShown = false;
    QWidget* m_panel = nullptr;
    ColorButton* m_color = nullptr;
    QSlider* m_thickness = nullptr;
    QComboBox* m_style = nullptr;
    QComboBox* m_finish = nullptr;
    QSlider* m_taper = nullptr;
    QSlider* m_depth = nullptr;
    QCheckBox* m_smooth = nullptr;
    QPushButton* m_deleteStroke = nullptr;
    QPushButton* m_deleteAll = nullptr;
    QLabel* m_selectedLabel = nullptr;
    bool m_syncing = false;
    bool m_applying = false;
    QTransform m_imageToView;
    int m_selected = -1;                                // el trazo elegido
    std::shared_ptr<const Scene3D::Scene> m_selectedIn; // en esta escena
    bool m_hintChosen = false;                          // si hint() habla del trazo elegido
    enum class BrushDrag { None, Draw, Node, Depth } m_brushDrag = BrushDrag::None;
    std::vector<QPointF> m_points; // lo que se dibuja (en la imagen)
    int m_node = -1;
    float m_nodeDepth = 0;
    QPointF m_nodeGrab;
    std::vector<Scene3D::Stroke> m_editing; // los trazos mientras se arrastra un nodo
};

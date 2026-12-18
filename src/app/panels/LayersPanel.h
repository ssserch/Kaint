#pragma once

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

class QAction;
class QListWidget;
class QVariantAnimation;
class Document;
struct Layer;

// Ventana Capas: miniatura, nombre y casilla de visibilidad (a la derecha, como en Paint.NET).
class LayersPanel : public QWidget {
    Q_OBJECT
public:
    LayersPanel(const QList<QAction*>& actions, QWidget* parent = nullptr);
    void setDocument(Document* doc);
    // Con Mover píxeles: Ctrl+clic añade capas que se mueven junto con la activa.
    void setLinkingEnabled(bool on);
    // Al arrastrar una capa: con la línea, la fila se queda en su sitio y una línea marca dónde
    // quedará; si no, la fila sigue al ratón y las demás le van dejando sitio.
    void setDropLineMode(bool on) { m_dropLineMode = on; }
    // El botón del candado (bloquear la transparencia) en la fila de botones. Oculto, la opción sigue
    // en el menú del clic derecho de cada capa (y en el menú Capas).
    void setLockButtonVisible(bool on);
    // Vuelve a hacer las miniaturas (al cambiar el brillo del tablero de la transparencia).
    void refreshThumbnails();
    // La capa 3D vacía: Mayús+clic en el botón de la capa nueva, o su clic derecho (capa normal o 3D).
    void setAddLayer3DAction(QAction* action) { m_addLayer3D = action; }

signals:
    void visibilityToggled(int layerIndex);
    void soloRequested(int layerIndex);
    void propertiesRequested();
    void moveRequested(int from, int to);

protected:
    bool eventFilter(QObject* obj, QEvent* e) override;

private:
    void rebuild();
    void syncSelection();
    void syncLinked();
    void showDropLine(int targetRow);
    int targetRowAt(int y) const;
    void startLiveDrag();
    void updateLiveDrag(int y);
    void finishLiveDrag();
    void updateThumbnails();
    int rowForLayer(int index) const;
    int layerForRow(int row) const;
    void slideMovedRows(const QList<const Layer*>& before);
    // Desliza la fila de 'layer' desde 'offset' píxeles hasta su sitio (al soltarla).
    void glideRow(const Layer* layer, qreal offset);

    void showLayerMenu(const QPoint& globalPos);

    QPointer<Document> m_doc;
    QList<QAction*> m_actions;
    class QToolButton* m_lockButton = nullptr;
    class QToolButton* m_addButton = nullptr;
    QAction* m_addLayer3D = nullptr;
    QListWidget* m_list;
    QTimer m_thumbTimer;
    QSet<int> m_dirty;
    int m_dragRow = -1;
    QPoint m_pressPos;
    bool m_dragging = false;
    bool m_linking = false;
    bool m_linkClick = false;
    QWidget* m_dropLine = nullptr;
    bool m_dropLineMode = false;
    // Arrastre en vivo: la imagen de la fila que sigue al ratón, la fila donde quedaría, la
    // distancia del clic al borde de arriba de la fila y el desplazamiento de las demás.
    class QLabel* m_ghost = nullptr;
    int m_liveTarget = -1;
    int m_grabOffset = 0;
    int m_lastDragY = 0;
    QTimer m_dragScroll;
    QPointer<QVariantAnimation> m_makeRoom;
    // Capa de cada fila en la última reconstrucción (para deslizar las que cambian de sitio).
    QList<const Layer*> m_rowLayers;
    QPointer<QVariantAnimation> m_slide;
    // La capa elegida mientras se desliza a su sitio (subir o bajar capa): su imagen, por encima
    // de las demás filas (si no, la que se cruza con ella la tapaba a medio camino).
    QPointer<class QLabel> m_slideGhost;
    int m_slideRow = -1;
    // De dónde sale cada capa que se desliza y por dónde va (1 al empezar, 0 al llegar): si la lista
    // cambia a mitad (bajar una capa varias veces seguidas), sigue desde donde se veía.
    QHash<const Layer*, qreal> m_slideFrom;
    qreal m_slideAt = 0;
    void endSlideGhost();
};

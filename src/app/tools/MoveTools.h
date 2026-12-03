#pragma once

#include "app/tools/Tool.h"
#include "app/tools/TransformBox.h"
#include "core/Commands.h"

// Mover píxeles: arrastrar mueve, los tiradores escalan (Mayús = proporcional,
// Alt = desde el centro), fuera del cuadro o con el botón derecho se gira (Mayús = de 15 en
// 15°), Ctrl mueve una copia y las flechas desplazan 1 px (Ctrl: 10 px).
class MoveSelectedTool : public Tool {
    Q_OBJECT
public:
    explicit MoveSelectedTool(QObject* parent = nullptr);
    ToolId id() const override { return ToolId::MoveSelected; }
    QString name() const override { return tr("Mover píxeles"); }
    QIcon icon() const override;
    QString hint() const override;
    QKeySequence shortcut() const override { return QKeySequence(Qt::Key_M); }
    quint64 options() const override { return OptInterpolation | OptGamma | OptSelectionQuality | OptFinish; }

    void mousePress(const ToolEvent& e) override;
    void mouseMove(const ToolEvent& e) override;
    void mouseRelease(const ToolEvent& e) override;
    bool keyPress(QKeyEvent* e) override;
    void paintOverlay(QPainter& p) override;
    bool hidesSelectionOutline() const override;
    QRect selectionOutlineRect() const override;
    void finish() override;
    void deactivate() override;
    void historyChanged() override { repaint(); }
    const Layer* editingLayer() const override { return m_active && m_float ? m_float->layer.get() : nullptr; }

    // Píxeles flotantes de la última operación, si se puede continuar con ellos.
    static FloatingPtr currentFloating(Document* doc);
    // 'shape': la forma de lo pegado (en la imagen pegada, de su tamaño); vacía, el rectángulo.
    // 'blend': lo pegado se mezcla con lo de debajo en vez de reemplazarlo (lo que viene de fuera
    // con transparencia: sin esto, lo transparente dejaba un hueco en la capa).
    static void startPaste(Document* doc, const QImage& image, QPoint pos, const QString& text,
                           const Selection& shape = {}, bool blend = false);

private:
    // 'fitContent': con todo el lienzo seleccionado, solo lo que tiene píxeles (como Paint.NET: el
    // recuadro y sus tiradores, en las esquinas del dibujo y no del lienzo).
    FloatingPtr lift(bool keepCopy, LayerPtr layer = nullptr, bool fitContent = false);
    void restoreUnmoved();
    void endMove();
    void applySampling();
    void boxForCurrentState(TransformBox& box) const;
    // Con todo el lienzo seleccionado (o nada), lo que tiene píxeles en la capa activa (sin capas
    // vinculadas, como lift con 'fitContent'); si no, vacío.
    QRect wholeCanvasContent() const;
    void syncBox();
    void applyLive(const QTransform& t);
    void push();
    void nudge(QPoint d);

    bool m_active = false;
    bool m_first = false;
    FloatingPtr m_float;
    // Las otras capas que se mueven a la vez (Ctrl+clic en Capas).
    QList<FloatingPtr> m_extra;
    TransformBox m_box;
    QTransform m_startTransform;
    QTransform m_current;
    Selection m_selectionBefore;
    bool m_pivotDrag = false;
    Selection m_pivotFor;
    // Lo que tiene píxeles la capa activa (para el recuadro con todo el lienzo seleccionado), mientras
    // no cambie su imagen.
    mutable qint64 m_contentKey = 0;
    mutable QRect m_contentRect;
};

class MoveSelectionTool : public Tool {
    Q_OBJECT
public:
    using Tool::Tool;
    ToolId id() const override { return ToolId::MoveSelection; }
    QString name() const override { return tr("Mover selección"); }
    QIcon icon() const override;
    QString hint() const override;
    QKeySequence shortcut() const override { return QKeySequence(Qt::Key_M); }
    bool highlightSelection() const override { return true; }
    quint64 options() const override { return OptMoveSelectionQuality | OptFinish; }

    void mousePress(const ToolEvent& e) override;
    void mouseMove(const ToolEvent& e) override;
    void mouseRelease(const ToolEvent& e) override;
    bool keyPress(QKeyEvent* e) override;
    void paintOverlay(QPainter& p) override;
    void finish() override;
    void deactivate() override;

private:
    bool continuing() const;
    // 'nudge': con las flechas del teclado (los toques seguidos son un solo paso del historial).
    void push(bool nudge = false);
    void syncBox();

    bool m_active = false;
    TransformBox m_box;
    Selection m_base;
    Selection m_result;
    QTransform m_transform;
    Selection m_before;
    bool m_pivotDrag = false;
    Selection m_pivotFor;
};

// Cursor de cada zona de la caja: tiradores, girar (la flecha curva, según el ángulo hacia el
// centro) o mover ('translate', el icono de la herramienta).
QCursor transformCursor(TransformBox::Mode mode, const QCursor& translate, qreal angle = 0);
qreal rotateAngle(const TransformBox& box, const QTransform& imageToView, const QPointF& viewPos);

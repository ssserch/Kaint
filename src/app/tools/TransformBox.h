#pragma once

#include <QPolygonF>
#include <QRectF>
#include <QTransform>

class QPainter;

// Cuadro de transformación al estilo de las herramientas Mover de Paint.NET 5: un rectángulo
// en coordenadas locales más una transformación local -> lienzo.
class TransformBox {
public:
    // Tilt: en 3D, inclinar la lámina.
    enum class Mode { None, Translate, Scale, Rotate, Pivot, ResetPivot, Tilt };
    static constexpr double kRotateBand = 30;
    // Franja junto al contorno (por dentro y por fuera) en la que se estira con la mano.
    static constexpr double kEdgeBand = 6;

    // Conserva el punto de giro si el rectángulo no cambia.
    void set(const QRectF& localRect, const QTransform& toCanvas);
    void resetPivot();
    bool pivotMoved() const;
    QRectF localRect() const { return m_rect; }
    QTransform transform() const { return m_transform; }
    QPolygonF canvasCorners() const;

    // 'inside' indica si el punto cae dentro del cuadro (aunque no toque un tirador).
    Mode hit(const QPointF& viewPos, const QTransform& imageToView, bool rightButton, int* handle, bool* inside = nullptr) const;
    void begin(Mode mode, int handle, const QPointF& canvasPos);
    Mode mode() const { return m_mode; }
    QTransform update(const QPointF& canvasPos, Qt::KeyboardModifiers modifiers);
    void end() { m_mode = Mode::None; }
    double rotationDegrees() const;
    QPointF pivot() const { return m_transform.map(m_localPivot); }

    // Partes que se dibujan (al arrastrar, las herramientas Mover ocultan algunas).
    enum Part { Outline = 1, BoxHandles = 2, PivotPoint = 4, MoveIcon = 8, AllParts = 15 };
    void draw(QPainter& p, const QTransform& imageToView, int parts = AllParts) const;
    // El botón de volver a centrar el punto de giro con el puntero encima. Devuelve si cambió.
    // Snap (funciones de PhotoCraft): al mover, los bordes y el centro de lo que se mueve se pegan a
    // estas líneas (en píxeles del lienzo) si quedan a 'tolerance' o menos; Ctrl mueve libre.
    struct SnapTarget {
        double pos, from, to;  // la línea y lo que ocupa en el otro eje
    };
    struct SnapLine {
        bool vertical;
        double pos, from, to;
    };
    void setSnapTargets(const QList<SnapTarget>& xs, const QList<SnapTarget>& ys, double tolerance)
    {
        m_snapX = xs;
        m_snapY = ys;
        m_snapTol = tolerance;
        m_snapLines.clear();
    }
    void clearSnap()
    {
        m_snapX.clear();
        m_snapY.clear();
        m_snapTol = 0;
        m_snapLines.clear();
    }
    // Las alineaciones del arrastre en curso (para dibujarlas en magenta).
    const QList<SnapLine>& snapLines() const { return m_snapLines; }
    // Deformar (funciones de PhotoCraft): cada esquina se mueve sola y pone la imagen en perspectiva.
    void setWarp(bool on) { m_warp = on; }
    // 3D: lo que se mueve es una lámina fina; arrastrándola (dentro o por sus tiradores) se inclina
    // hacia el puntero, con perspectiva. El icono de mover la mueve y por fuera se gira, como siempre.
    void set3D(bool on) { m_3d = on; }
    // La inclinación de 'ax' grados (arriba y abajo) y 'ay' (a los lados) de 'rect', alrededor de su
    // centro y con la cámara a 1,5 veces su tamaño (en las coordenadas de 'rect').
    static QTransform tiltTransform(const QRectF& rect, double ax, double ay);
    bool setResetHot(bool hot)
    {
        if (m_resetHot == hot)
            return false;
        m_resetHot = hot;
        return true;
    }
    // El botón de devolver el punto de giro al centro, pulsado (como los botones, actúa al soltarlo).
    void setResetPressed(bool pressed) { m_resetPressed = pressed; }
    bool resetPressed() const { return m_resetPressed; }

    // Píxel a píxel: sin giro (o girado 90° o 270°), las esquinas del rectángulo transformado
    // quedan en píxeles enteros; con otros giros no se toca (girar alrededor del punto central no
    // tiembla).
    static QTransform snappedToPixels(const QTransform& t, const QRectF& localRect);

private:
    QRectF m_rect;
    QTransform m_transform;
    Mode m_mode = Mode::None;
    int m_handle = -1;
    QTransform m_start;
    QPointF m_startPos;
    QPointF m_pivot;
    QPointF m_localPivot;
    bool m_resetHot = false;
    bool m_resetPressed = false;
    QList<SnapTarget> m_snapX, m_snapY;
    double m_snapTol = 0;
    QList<SnapLine> m_snapLines;
    bool m_warp = false;
    bool m_3d = false;
    QPointF resetButtonView(const QTransform& imageToView) const;
};

#pragma once

#include <QCursor>
#include <QIcon>
#include <QKeySequence>
#include <QObject>
#include <QPointF>

class Canvas;
class Document;
struct Layer;
class QPainter;
class QKeyEvent;
class QInputMethodEvent;

enum class ToolId {
    RectSelect,
    MoveSelected,
    LassoSelect,
    MoveSelection,
    EllipseSelect,
    Zoom,
    MagicWand,
    Pan,
    PaintBucket,
    Gradient,
    Paintbrush,
    Eraser,
    Pencil,
    ColorPicker,
    CloneStamp,
    Recolor,
    Text,
    Line,
    Shapes,
    // Las de PhotoCraft (al final: los números de las anteriores no cambian).
    MagneticLasso,
    ObjectSelection,
    Remove,
    Patch,
    HealingBrush,
    SpotHealing,
    // Las de retoque de PhotoCraft (Desenfocar, Enfocar, Sobreexponer y Subexponer).
    Blur,
    Sharpen,
    Dodge,
    Burn,
};

// Paso del historial que su herramienta puede retomar (degradado): al volver a él en el
// historial, se edita otra vez.
class EditableStep {
public:
    virtual ~EditableStep() = default;
    virtual ToolId tool() const = 0;
};

struct ToolEvent {
    QPointF pos;
    QPointF viewPos;
    Qt::MouseButton button = Qt::NoButton;
    Qt::MouseButtons buttons;
    Qt::KeyboardModifiers modifiers;
    qreal pressure = 1.0;

    QPoint pixel() const;
};

class Tool : public QObject {
    Q_OBJECT
public:
    enum Option : quint64 {
        OptBrushSize = 1u << 0,
        OptHardness = 1u << 1,
        OptAntialias = 1u << 2,
        OptBlend = 1u << 3,
        OptFill = 1u << 4,
        OptTolerance = 1u << 5,
        OptFloodMode = 1u << 6,
        OptSampling = 1u << 7,
        OptSelectionMode = 1u << 8,
        OptGradient = 1u << 9,
        OptShape = 1u << 10,
        OptShapeStyle = 1u << 11,
        OptText = 1u << 12,
        OptDash = 1u << 13,
        OptPicker = 1u << 14,
        OptFinish = 1u << 15,
        OptPressure = 1u << 16,
        OptSpacing = 1u << 17,
        OptSmoothing = 1u << 18,
        OptSelectionQuality = 1u << 19,
        OptToleranceAlpha = 1u << 20,
        OptRectMode = 1u << 21,
        OptGradientRepeat = 1u << 22,
        OptCurve = 1u << 23,
        OptCornerRadius = 1u << 24,
        OptInterpolation = 1u << 25,
        OptRecolorSampling = 1u << 26,
        OptLineCaps = 1u << 27,
        OptSampleSize = 1u << 28,
        OptAfterSelect = 1u << 29,
        OptGamma = 1u << 30,
        OptMoveSelectionQuality = 1u << 31,
        OptFillAccumulate = 1ull << 32,
        // Las herramientas de PhotoCraft.
        OptMagnetic = 1ull << 33,
        OptObjectFinder = 1ull << 34,
        OptRetouchSampling = 1ull << 35,
        OptRemoveEach = 1ull << 36,
        OptPatch = 1ull << 37,
        OptHealAligned = 1ull << 38,
        OptSpotType = 1ull << 39,
        // Simetría y formas rápidas (pincel, goma y lápiz).
        OptSymmetry = 1ull << 40,
        // Sobreexponer/Subexponer y Desenfocar/Enfocar (PhotoCraft).
        OptToneRange = 1ull << 41,
        OptExposure = 1ull << 42,
        OptProtectTones = 1ull << 43,
        OptRetouchStrength = 1ull << 44,
        OptProtectDetail = 1ull << 45,
    };

    explicit Tool(QObject* parent = nullptr) : QObject(parent) {}

    virtual ToolId id() const = 0;
    virtual QString name() const = 0;
    virtual QIcon icon() const = 0;
    virtual QString hint() const = 0;
    virtual QKeySequence shortcut() const = 0;
    virtual quint64 options() const { return 0; }
    // Una de las herramientas de PhotoCraft (se ven si están activadas en Configuración > Complementos).
    virtual bool isExtra() const { return false; }

    virtual void activate(Canvas* canvas) { m_canvas = canvas; }
    virtual void deactivate() { m_canvas = nullptr; }
    Canvas* canvas() const { return m_canvas; }
    Document* document() const;

    virtual void mousePress(const ToolEvent&) {}
    virtual void mouseMove(const ToolEvent&) {}
    virtual void mouseRelease(const ToolEvent&) {}
    virtual void extraButton(const ToolEvent&, bool /*pressed*/) {}
    virtual bool keyPress(QKeyEvent*) { return false; }
    // Las flechas mueven el puntero un píxel de la imagen (Ctrl: diez), pintando si hay un botón
    // pulsado: el pincel y demás herramientas de trazos.
    virtual bool arrowKeysMovePointer() const { return false; }
    virtual void inputMethod(QInputMethodEvent*) {}
    virtual bool wantsKeyboard() const { return false; }
    virtual QRectF inputCursorRect() const { return {}; }

    // Dibujo de ayudas sobre el lienzo, en coordenadas del widget.
    virtual void paintOverlay(QPainter&) {}
    // Como en Paint.NET, el icono de la herramienta con el punto activo en su punta.
    virtual QCursor cursor() const;
    virtual qreal brushOutlineDiameter() const { return 0; }

    // Tiñe de azul el interior de la selección (herramientas de selección).
    virtual bool highlightSelection() const { return false; }
    // Oculta el contorno de la selección (Mover píxeles mientras se arrastra).
    virtual bool hidesSelectionOutline() const { return false; }
    // Con todo el lienzo seleccionado, el rectángulo que se ve como contorno en su lugar (Mover
    // píxeles: lo que tiene píxeles, donde están sus tiradores); vacío, la selección tal cual.
    virtual QRect selectionOutlineRect() const { return {}; }

    // Termina la operación en curso (botón "Terminar", Intro, cambio de herramienta...).
    virtual void finish() {}
    virtual bool isBusy() const { return false; }
    // Capa que la operación en curso está cambiando (en la sesión colaborativa, lo que llega de
    // otros para ella espera a que termine).
    virtual const Layer* editingLayer() const { return nullptr; }

    // Antes de deshacer, rehacer o saltar en el historial (las que guardan cada paso en él solo
    // registran lo pendiente) y después (para retomar un paso editable).
    virtual void beforeHistoryJump() { finish(); }
    virtual void historyChanged() {}

signals:
    void hintChanged(const QString& hint);

protected:
    void repaint() const;
    // Aviso junto al puntero, encima de la imagen (Canvas::showNotice): lo que falta para empezar.
    void notice(const QString& text) const;

    Canvas* m_canvas = nullptr;
};

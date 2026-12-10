#pragma once

#include <memory>

#include "app/tools/Tool.h"
#include "core/LayerEdit.h"

#include <QStringList>
#include <QTimer>

class QFontMetricsF;
class QWidget;

namespace TextToolDetail {
struct TextState;
struct TextRecord;
} // namespace TextToolDetail

// Texto editable hasta que se termina (Esc, botón Terminar, clic fuera del texto o cambio de
// herramienta), como en Paint.NET: cursor con flechas, Inicio/Fin, Ctrl para saltar palabras,
// clic dentro del texto para mover el cursor y el tirador (o el botón derecho) para mover el
// texto. Al volver a uno de sus pasos en el historial se sigue editando.
class TextTool : public Tool {
    Q_OBJECT
public:
    explicit TextTool(QObject* parent = nullptr);
    ToolId id() const override { return ToolId::Text; }
    QString name() const override { return tr("Texto"); }
    QIcon icon() const override;
    QString hint() const override;
    QKeySequence shortcut() const override { return QKeySequence(Qt::Key_T); }
    quint64 options() const override { return OptText | OptAntialias | OptBlend | OptSelectionQuality | OptFinish; }
    QCursor cursor() const override;

    void mousePress(const ToolEvent& e) override;
    void mouseMove(const ToolEvent& e) override;
    void mouseRelease(const ToolEvent& e) override;
    bool keyPress(QKeyEvent* e) override;
    void inputMethod(QInputMethodEvent* e) override;
    bool wantsKeyboard() const override { return m_edit.isActive(); }
    QRectF inputCursorRect() const override;
    void paintOverlay(QPainter& p) override;
    void deactivate() override;
    void finish() override;
    bool isBusy() const override { return m_edit.isActive(); }
    const Layer* editingLayer() const override { return m_edit.isActive() ? m_edit.layer().get() : nullptr; }
    void beforeHistoryJump() override;
    void historyChanged() override;

    // Inserta texto en la posición del cursor (Pegar mientras se escribe).
    void insertText(const QString& text);

    // Texto editable (Configuración > Herramientas; AppState::preferences().editableText): Kaint
    // recuerda cada texto terminado y un clic con la herramienta Texto encima lo vuelve a editar.
    // Cambiarlo como imagen (otra herramienta, un efecto) no avisa: queda en el historial (el paso
    // que lo cambió lleva «texto convertido en imagen»; al deshacerlo, vuelve a ser texto).
    static bool hasEditableText(Document* doc);
    // Tras cada cambio del historial: marca el paso que convirtió un texto en imagen.
    static void noteHistory(Document* doc);
    // Volver a editar como texto uno que se cambió como imagen: el aviso de que se perderá lo hecho
    // como imagen (como en GIMP). true con «Editar como texto».
    static bool confirmTextReedit(QWidget* parent);
    // Texto editable en el archivo (OpenRaster, como las capas de texto del XCF de GIMP): antes de
    // guardar, los textos de cada capa van a Layer::editableTexts; al abrir, vuelven a ser textos que
    // se pueden editar con la herramienta Texto.
    static void storeTexts(Document* doc);
    static void adoptTexts(Document* doc);

private:
    QFont font() const;
    void render();
    void changed();
    bool commitLive();
    void leave();
    void touch();
    void setInputMethodEnabled(bool on);
    QStringList displayLines() const;
    qreal lineLeft(const QFontMetricsF& fm, const QString& line) const;
    QRectF caretRect() const;
    QPoint positionAt(const QPointF& imagePos) const;
    QPointF moveIcon() const;
    void ensureCaretVisible();
    // Texto editable: retoma el texto recordado bajo 'pos' (con el aviso si se cambió como imagen).
    bool reopen(Document* doc, const QPointF& pos);
    void remember();
    void applyState(const TextToolDetail::TextState& state);

    LayerEdit m_edit;
    QPointF m_pos;
    QStringList m_lines;
    int m_line = 0;
    int m_col = 0;
    QString m_preedit;
    QRectF m_bounds;
    QTimer m_blink;
    bool m_caretOn = true;
    bool m_dragging = false;
    QPointF m_grab;
    // Edición retomada desde el historial; pasos propios en curso; opciones restauradas.
    bool m_resumed = false;
    bool m_pushing = false;
    bool m_restoring = false;
    // Texto editable: lo que se recordará al terminar (TextTool.cpp).
    std::shared_ptr<TextToolDetail::TextRecord> m_pendingRecord;
};

#pragma once

#include "core/Document.h"
#include "core/Parallel.h"
#include "core/effects/Effect.h"

#include <QDialog>
#include <QHash>
#include <QElapsedTimer>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

// Diálogo generado a partir de los parámetros del efecto, como el IndirectUI de Paint.NET:
// título con línea, deslizador + caja numérica + restablecer, selector de ángulo, de centro
// sobre la miniatura, color, semilla, parámetros vinculados y los editores de Curvas y
// Niveles.
class EffectDialog : public QDialog {
    Q_OBJECT
public:
    EffectDialog(const Effect& effect, const ParamValues& initial, const QImage& source, const QRect& roi,
                 QWidget* parent = nullptr);
    ParamValues values() const { return m_values; }

signals:
    void valuesChanged(const ParamValues& values);
    // La casilla Vista previa: si la imagen muestra el efecto mientras se ajusta.
    void previewToggled(bool shown);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void set(const QString& key, const QVariant& value);
    void updateReadOnly();
    // Historial del diálogo (Ctrl+Z / Ctrl+Y): cada paso guarda los valores de antes.
    void closeStep();
    void stepHistory(bool redo);

    ParamValues m_values;
    QList<EffectParam> m_params;
    QHash<QString, std::function<void(const QVariant&)>> m_setters;
    bool m_linking = false;
    QHash<QString, QWidget*> m_containers;
    QHash<QString, QWidget*> m_bodies;
    QList<class QPushButton*> m_extraButtons;
    class QCheckBox* m_preview = nullptr;
    QList<ParamValues> m_undo;
    QList<ParamValues> m_redo;
    ParamValues m_committed;
    bool m_stepOpen = false;
    bool m_restoring = false;
    QTimer m_stepTimer;
};

// Calcula la vista previa en un hilo aparte y la muestra en el lienzo. Con un efecto rápido, la
// imagen sigue al deslizador mientras se arrastra; uno lento se cancela si el usuario sigue
// moviéndolo.
class EffectPreview : public QObject {
    Q_OBJECT
public:
    EffectPreview(Document* doc, LayerPtr layer, const Effect& effect, const EffectContext& ctx);
    ~EffectPreview() override;

    void request(const ParamValues& values);
    // Ver el efecto en la imagen o la imagen sin él (la casilla Vista previa del diálogo).
    void setShown(bool shown);
    QImage finalResult(const ParamValues& values, QWidget* parent);

signals:
    void progress(int permille);

private:
    void start();
    void stop();
    void onFinished(const QImage& result, const ParamValues& values, bool cancelled, int generation);
    QRect previewArea() const;
    // Lo que tarda se va viendo por partes, como en Paint.NET: las filas ya calculadas encima de lo
    // que se veía (EffectProgress::takeRows).
    void showFinishedRows();

    Document* m_doc;
    LayerPtr m_layer;
    const Effect& m_effect;
    EffectContext m_ctx;
    QImage m_source;
    Selection m_selection;

    QTimer m_debounce;
    QTimer m_progressTimer;
    // Lo que tardó el último cálculo terminado: los rápidos no se cancelan ni esperan (la vista
    // previa sigue al deslizador mientras se arrastra, como en Paint.NET).
    QElapsedTimer m_runClock;
    qint64 m_lastDuration = -1;
    ParamValues m_pending;
    bool m_hasPending = false;
    std::shared_ptr<parallel::Task> m_task;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::shared_ptr<EffectProgress> m_progress;
    bool m_running = false;
    int m_generation = 0;
    QImage m_lastResult;
    ParamValues m_lastValues;
    bool m_shown = true;
    // Lo que se ve mientras se calcula (en el formato del cálculo), cuándo se enseñó por última vez
    // y lo que costó (para no quitarle a la interfaz más de una quinta parte del tiempo).
    QImage m_partial;
    QElapsedTimer m_partialClock;
    qint64 m_partialCost = 0;
};

// Aplica un efecto en otro hilo con una ventana de progreso cancelable (Repetir efecto,
// efectos sin opciones). Devuelve nulo si se cancela.
QImage applyEffectWithProgress(const Effect& effect, const QImage& src, const Selection& selection,
                               const ParamValues& values, EffectContext ctx, QWidget* parent);

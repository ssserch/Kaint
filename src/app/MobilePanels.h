#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QSize>

#include <functional>

class FloatingPanel;
class QAction;
class QVariantAnimation;
class QWidget;

// Modo móvil (Configuración > Interfaz de usuario), como Kaint.HTML en el teléfono, con las
// ventanas «ocultas en las esquinas»: cada una se queda escondida en su esquina, con un asa
// alargada con su icono pegada al borde. Al pulsar el asa (o su botón, F5...), la ventana sale por
// ese lado; se vuelve a esconder con el asa (que queda junto a ella), con su ×, al pulsar en el
// lienzo o, en Herramientas, al elegir una herramienta. Al salir del modo, cada ventana vuelve a
// donde estaba.
class MobilePanels : public QObject {
    Q_OBJECT
public:
    MobilePanels(QWidget* workspace, QWidget* canvasViewport, QObject* parent = nullptr);
    // La ventana y su botón de la esquina (su icono va en el asa; queda marcado si está fuera).
    void addPanel(FloatingPanel* panel, QAction* action);
    void setActive(bool on);
    bool isActive() const { return m_active; }
    // Al sacar una ventana, esconder las que tape (ella o su asa).
    void setHideCovered(bool on) { m_hideCovered = on; }
    bool isOpen(FloatingPanel* panel) const { return m_open.contains(panel); }
    bool hasOpen() const { return !m_open.isEmpty(); }
    void setOpen(FloatingPanel* panel, bool open);
    void collapseAll();
    // Con animate, las ventanas que salen o se esconden se deslizan desde su borde (como en
    // Kaint.HTML, 180 ms; sin animaciones en Configuración, de golpe).
    void relayout(bool animate = false);

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    struct Entry {
        FloatingPanel* panel = nullptr;
        QAction* action = nullptr;
        class QAbstractButton* handle = nullptr;
    };
    const Entry* entry(const FloatingPanel* panel) const;
    void syncAction(const Entry& e);
    // Lo que cabe de la ventana: el área menos un carril a cada lado para las asas.
    QSize fitted(const Entry& e, QSize room) const;
    // Lo que se ve de una ventana abierta, con su asa al lado.
    QRect zone(const Entry& e) const;
    void scheduleRelayout();
    // Lleva w a target (deslizándose si animate) y luego llama a done.
    void slide(QWidget* w, QPoint target, bool animate, const std::function<void()>& done = {});
    void stopSlides();

    QWidget* m_workspace;
    QList<Entry> m_entries;
    // Las abiertas, en el orden en que salieron (la última, delante).
    QList<FloatingPanel*> m_open;
    // El tamaño de cada ventana sin encoger (el que tenía o el que tomó por su cuenta: más
    // herramientas, Colores ampliado...).
    QHash<const FloatingPanel*, QSize> m_natural;
    bool m_active = false;
    bool m_hideCovered = true;
    bool m_relayouting = false;
    bool m_relayoutQueued = false;
    QHash<QWidget*, QPointer<QVariantAnimation>> m_slides;
    QHash<QWidget*, QPoint> m_slideTo;
    // Donde quedan (al terminar de deslizarse) cada ventana abierta y cada asa.
    QHash<const QWidget*, QRect> m_targets;
};

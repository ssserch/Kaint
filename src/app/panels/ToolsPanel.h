#pragma once

#include "app/Workspace.h"

#include <QWidget>

#include <functional>

class QButtonGroup;
class QToolButton;
class ToolManager;
class Tool;

// Ventana Herramientas: rejilla de iconos como en Paint.NET.
class ToolsPanel : public QWidget, public PanelContent {
    Q_OBJECT
public:
    explicit ToolsPanel(ToolManager* manager, QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    QSize fitSize(QSize proposed, Qt::Orientations changed) const override;
    QVariant layoutState() const override { return m_columns; }
    QSize sizeForLayout(const QVariant& state) const override;
    int columnsFor(int width) const;
    int columns() const { return columnsFor(width()); }
    void setIconSize(int size);

protected:
    void resizeEvent(QResizeEvent* e) override;
    void changeEvent(QEvent* e) override;
    void leaveEvent(QEvent* e) override;

private:
    void onToolChanged(Tool* tool);
    // Al cambiar de ventana (Alt+Tab, otro programa, otra imagen) con el puntero encima de un botón,
    // Qt no siempre le avisa de que el puntero se fue y se quedaba pintado como «encima»: parecía que
    // había dos herramientas elegidas. Se vuelve a mirar qué botón tiene de verdad el puntero.
    void refreshHover();
    QSize cell() const;
    QSize sizeFor(int columns) const;
    void layoutButtons();
    // Aplica 'change' (herramientas o iconos) y ajusta la ventana a la rejilla con las mismas
    // columnas.
    void refit(const std::function<void()>& change);
    // Orden y herramientas ocultas de Configuración > Personalización.
    void applyCustomization();

    ToolManager* m_manager;
    QButtonGroup* m_group;
    // Todos los botones y, en el orden elegido, los que se ven.
    QList<QToolButton*> m_all;
    QList<QToolButton*> m_buttons;
    int m_columns = 2;
};

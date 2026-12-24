#pragma once

#include "app/Workspace.h"

#include <QWidget>

#include <functional>

class QButtonGroup;
class QToolButton;
class ColorSwatches;
class PanelTitleButton;
class ToolManager;
class Tool;

// Ventana Herramientas: rejilla de iconos como en Paint.NET. Con las opciones de Personalización
// (todas desactivadas de fábrica): ordenar las herramientas arrastrándolas (con el candado de la
// cabecera abierto), maximizarla a todo el alto del área de trabajo (las celdas y los iconos crecen
// para llenarla) y los colores principal y secundario debajo de las herramientas.
class ToolsPanel : public QWidget, public PanelContent {
    Q_OBJECT
public:
    explicit ToolsPanel(ToolManager* manager, QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    QSize fitSize(QSize proposed, Qt::Orientations changed) const override;
    QVariant layoutState() const override { return m_columns; }
    QSize sizeForLayout(const QVariant& state) const override;
    QSize maximizedSize(int height) const override;
    void setMaximized(bool on) override;
    // Las columnas para una ventana de 'width' de ancho, con las mínimas para que quepan a lo alto
    // (para el tamaño de la ventana).
    int columnsFor(int width) const;
    // Las columnas que caben en 'width', sin más (para colocar los botones).
    int fittingColumns(int width) const;
    // 1.3.2: las de la rejilla tal como está, las que caben en su ancho. Antes eran las de
    // columnsFor(), que dependen del alto del área en ese momento: al abrir Kaint, con el área todavía
    // pequeña, los botones se colocaban en 3 columnas dentro de una ventana de 2 (la tercera quedaba
    // fuera y sobraba sitio abajo) y así se quedaban.
    int columns() const { return fittingColumns(width()); }
    void setIconSize(int size);
    // Una etiqueta pequeña al lado del icono de una herramienta («3D» en el Pincel con el Pincel 3D en
    // una capa 3D); vacía, sin ella.
    void setToolBadge(int toolId, const QString& text);
    // El candado de la cabecera (lo pone MainWindow en la de su ventana).
    QAbstractButton* lockButton() const;
    // «Personalizar…» del menú del clic derecho (abre Configuración > Personalización).
    std::function<void()> onCustomize;

protected:
    void resizeEvent(QResizeEvent* e) override;
    void changeEvent(QEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void onToolChanged(Tool* tool);
    // Al cambiar de ventana (Alt+Tab, otro programa, otra imagen) con el puntero encima de un botón,
    // Qt no siempre le avisa de que el puntero se fue y se quedaba pintado como «encima»: parecía que
    // había dos herramientas elegidas. Se vuelve a mirar qué botón tiene de verdad el puntero.
    void refreshHover();
    // Tamaño de una celda con los iconos de siempre (maximizada, el de antes de maximizar).
    QSize cell() const;
    QSize sizeFor(int columns) const;
    void layoutButtons();
    // Aplica 'change' (herramientas o iconos) y ajusta la ventana a la rejilla con las mismas
    // columnas.
    void refit(const std::function<void()>& change);
    // Orden y herramientas ocultas de Configuración > Personalización.
    void applyCustomization();
    // El candado, los colores y el modo de ordenar (Personalización).
    void applyPanelOptions();
    // Lo que ocupan los colores debajo de la rejilla (0 sin ellos).
    int colorsHeight() const;
    // Las columnas mínimas para que todas quepan a lo alto en el área de las ventanas (con una sola
    // columna en una pantalla baja, la ventana se salía por arriba o por abajo).
    int minColumns() const;
    // Maximizada: columnas, filas, celda e icono para un contenido de 'height' de alto.
    struct MaxLayout {
        int columns = 1;
        int rows = 1;
        QSize cell;
        int icon = 22;
    };
    MaxLayout maxLayout(int height) const;
    // Dónde quedaría una herramienta soltada en 'pos': el índice (entre las visibles) delante del
    // que va.
    int dropIndexAt(const QPoint& pos) const;
    void startDrag(QToolButton* button);

    ToolManager* m_manager;
    QButtonGroup* m_group;
    // Todos los botones y, en el orden elegido, los que se ven.
    QList<QToolButton*> m_all;
    QList<QToolButton*> m_buttons;
    int m_columns = 2;
    int m_iconSide = 22;
    bool m_maximized = false;
    mutable QSize m_baseCell;
    // La rejilla tal como se colocó (para saber dónde se suelta una herramienta).
    int m_layoutColumns = 1;
    QSize m_layoutCell;
    int m_layoutX = 0;
    PanelTitleButton* m_lock = nullptr;
    ColorSwatches* m_swatches = nullptr;
    bool m_showColors = false;
    bool m_unlocked = false;
    QToolButton* m_pressed = nullptr;
    QPoint m_pressPos;
    int m_dropIndex = -1;
};

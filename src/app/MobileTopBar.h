#pragma once

#include <QWidget>

class QAction;
class QGridLayout;
class QToolBar;
class QToolButton;
class FlowLayout;

// Modo móvil: la fila de arriba como la de Kaint.HTML en el teléfono. Arriba, los menús (botones
// que pasan a otra línea si no caben) con la rueda a la derecha; debajo, los botones de la barra
// principal (también en las líneas que hagan falta) con la flecha de la lista de imágenes. Las
// opciones de la herramienta, al desplegarlas, flotan debajo, sobre el lienzo (dentro de la fila la
// hacían más alta y el lienzo se movía al abrirlas y cerrarlas). Antes eran la barra de menús y la principal, que
// en un teléfono no cabían: lo que sobraba iba a un botón «»» que en Android salía vacío (un
// rectángulo azul), Efectos se abría desde él y el botón de las opciones quedaba escondido.
class MobileTopBar : public QWidget {
public:
    explicit MobileTopBar(QWidget* parent);

    // Un botón por menú de 'menus' (las acciones de la barra de menús, con su menú); cada uno se ve
    // si su acción se ve (Archivo, escondido en el modo móvil, va en el disquete).
    void setMenus(const QList<QAction*>& menus);
    // Los botones de 'bar' (siguen a sus acciones: icono, activado, marcado y si se ven).
    void setToolBar(QToolBar* bar);
    // La rueda (a la derecha de los menús), la flecha de la lista de imágenes (a la derecha de los
    // botones) y las opciones de la herramienta (flotando debajo de la fila).
    void setCorner(QWidget* corner);
    void setListButton(QWidget* list);
    void setOptions(QWidget* options);
    // Lo de los menús: la franja de su color llega hasta su borde de abajo.
    QWidget* menuRow() const { return m_menus; }

protected:
    bool event(QEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void fitHeight();
    void placeOptions();

    QGridLayout* m_grid;
    QWidget* m_menus;
    FlowLayout* m_menuFlow;
    QWidget* m_tools;
    FlowLayout* m_toolFlow;
    QWidget* m_options = nullptr;
};

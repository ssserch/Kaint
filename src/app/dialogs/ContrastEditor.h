#pragma once

#include "app/Theme.h"

#include <QDialog>
#include <QIcon>

class ContrastPanel;

// El alto contraste propio, como «Contraste alto» de Windows 10: un rectángulo por color (texto,
// hipervínculos, texto deshabilitado, texto seleccionado y su fondo, texto del botón y su fondo, y
// fondo) con cómo se ve al lado. Al pulsar un rectángulo sale la cuadrícula de colores de Windows (y
// «Más colores…»). La ventana se pinta con los colores elegidos, así se ve el resultado al momento.
class ContrastEditor : public QDialog {
    Q_OBJECT
public:
    explicit ContrastEditor(const Theme::Contrast& colors, QWidget* parent = nullptr);
    Theme::Contrast colors() const;

    // La muestra de unos colores para las listas: el fondo con el borde del color del texto y tres
    // puntos (texto, selección y texto del botón), como las vistas previas de Windows 11.
    static QIcon icon(const Theme::Contrast& colors);

private:
    ContrastPanel* m_panel = nullptr;
};

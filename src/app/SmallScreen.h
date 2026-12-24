#pragma once

class QWidget;

// Pantallas pequeñas y táctiles (Kaint.APK en C++, tabletas, portátiles con poca pantalla).
namespace SmallScreen {

// Filtro de toda la aplicación:
//  · Ninguna ventana de diálogo más grande que la pantalla: se encoge hasta caber (centrada) y, si lo
//    de dentro no cabe, se desplaza (los botones de abajo quedan fijos). En el teléfono, la
//    Configuración y otras ventanas se cortaban, como en Kaint.APK de JavaScript antes de ajustarlas.
//  · Al levantar el dedo, el botón tocado deja de verse «con el puntero encima» (en las pantallas
//    táctiles no hay puntero: el último botón tocado parecía quedarse pulsado).
void install();

// Si la pantalla de 'w' es estrecha (el teléfono): menos de 720 píxeles de ancho disponibles.
bool narrow(const QWidget* w);

// Ajusta ya la ventana 'dialog' a su pantalla (lo mismo que hace el filtro al mostrarla).
void fit(QWidget* dialog);

// 'dialog', a pantalla completa: ocupa todo el sitio (sin el que tapan las barras de Android), sin marco, y
// lo sigue al girar el teléfono. Antes de ponerle el título (WindowFrame le pone el marco con él).
void fillScreen(QWidget* dialog);

// Si las listas se desplazan arrastrándolas con el dedo (en Android; en el escritorio, con
// KAINT_KINETIC).
bool kinetic();

// Lo de 'root' que no quepa en 'width' píxeles de ancho pasa a varias líneas (como en Kaint.HTML):
// los textos largos de las casillas y de los botones de opción (en una etiqueta a su lado, que
// también se pulsa), las etiquetas largas y las listas desplegables anchas. Para la Configuración
// en el teléfono, que se cortaba por la derecha.
void wrapLongTexts(QWidget* root, int width);

} // namespace SmallScreen

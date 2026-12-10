#pragma once

#include <QString>

class QPushButton;
class QWidget;

// «Actualizar ahora» (el botón morado del aviso de versión nueva y de Configuración >
// Actualizaciones). Según cómo se instaló Kaint:
// · Compilado (Linux, FreeBSD, macOS): descarga el código de la versión nueva con git en la
//   carpeta de Kaint (o en una temporal si no se puede escribir ahí), lo compila con CMake, lo
//   instala encima del actual (con pkexec si la carpeta es del sistema), borra el código y reinicia
//   Kaint.
// · AppImage: descarga el AppImage nuevo de la versión, lo pone en lugar del actual y reinicia.
// · Windows: descarga el instalador de la versión y lo abre (Kaint se cierra para que instale).
// Mientras, la ventana queda en gris y no se puede cerrar, con un aviso «Actualizando» que tampoco
// se puede cerrar. Al abrirse la versión nueva sale «Actualizado con éxito»; si falla, el aviso
// con el registro.
namespace Updater {

// Vacío si se puede actualizar desde Kaint; si no, por qué (para el botón desactivado).
QString unavailableReason();
// El botón morado «Actualizar ahora».
QPushButton* makeButton(QWidget* parent);
// Empieza a actualizar a 'tag' (la etiqueta de la versión, «v1.3.0»).
void start(QWidget* window, const QString& tag);
bool running();
// Al iniciar Kaint: el resultado de la última actualización, si la hubo.
void reportPrevious(QWidget* window);

} // namespace Updater

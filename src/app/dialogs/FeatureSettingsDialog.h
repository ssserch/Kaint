#pragma once

#include <QString>

class QWidget;
struct AppSettings;

// La configuración de los complementos de Kaint (la sección Kaint de Explorar complementos): por
// ahora la tienen Spotify Controls y Barras de búsqueda. Se abre con el botón de al lado de
// «Activar» y con el botoncito de al lado de su nombre en Configuración > Complementos.
namespace FeatureSettings {

// Si la función tiene configuración.
bool has(const QString& feature);
// Su nombre («Spotify Controls», «Barras de búsqueda»).
QString name(const QString& feature);
// Abre la ventana con su configuración, que cambia 'settings'; true si se aceptó con cambios.
bool edit(QWidget* parent, const QString& feature, AppSettings& settings);

} // namespace FeatureSettings

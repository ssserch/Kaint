#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>

// Los efectos de los paquetes de paint.js del catálogo hechos para Kaint (Kaint Looks y PhotoCraft
// Render), en C++: en Kaint de escritorio (y en Kaint.APK en C++) se ejecutan aquí en vez de en
// QuickJS, que no tiene JIT y tardaba de medio segundo a más de uno con una imagen de 400 × 300.
// Hacen los mismos cálculos que el plugin.js de cada paquete (en la web se usa ese), con los mismos
// valores y las mismas semillas; solo para la versión del paquete que se portó.
namespace CatalogEffects {

// ¿Tiene versión en C++ el efecto 'effectId' del paquete 'pluginId' en su versión 'version'?
bool has(const QString& pluginId, const QString& version, const QString& effectId);

// 'rgba' y 'out': w × h × 4 bytes (RGBA sin premultiplicar); 'out' empieza siendo una copia de
// 'rgba' (como el destination de paint.js). 'script': el plugin.js del paquete (Lens Flare saca de
// él las tablas de los objetivos). 'progress' recibe de 0 a 1. Devuelve false si se canceló o no
// se pudo (entonces, mejor el plugin.js).
bool render(const QString& pluginId, const QString& effectId, const uint8_t* rgba, int w, int h, const QJsonObject& values,
            uint8_t* out, const QByteArray& script, const std::function<void(double)>& progress, const std::atomic_bool& cancel);

// Para las pruebas: false hace que se use siempre el plugin.js (para comparar los dos).
void setEnabled(bool on);
bool enabled();

} // namespace CatalogEffects

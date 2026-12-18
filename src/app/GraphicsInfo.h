#pragma once

#include <QString>

class QWidget;

// Configuración › Gráficos y Gestión de colores (1.3.1, como las de Paint.NET): con qué se dibuja el
// lienzo (la GPU, con OpenGL, o el procesador), qué GPU usa Kaint y cómo está la pantalla.
namespace Graphics {

// El dispositivo de representación elegido (AppSettings::renderDevice).
enum class Device { SystemDefault = 0, Performance = 1, PowerSaving = 2, Cpu = 3 };

// Antes de crear la aplicación: lo que se guardó en Configuración (la aceleración y el dispositivo se
// aplican al abrir Kaint). Fuera de Windows, elige la GPU dedicada o la integrada con DRI_PRIME
// (Mesa), si el usuario no la eligió ya.
void prepare(int argc, char** argv);

// Si el lienzo debe dibujarse con la GPU en esta sesión (pedido en Configuración y OpenGL funciona).
bool useGpu();

// Lo que se supo al probar OpenGL (una vez por sesión): si funciona, con qué tarjeta y por qué no.
struct Probe {
    bool tried = false;
    bool ok = false;
    QString renderer;
    QString version;
    QString error;
};
const Probe& probe();

// El lienzo avisa de si de verdad dibuja con la GPU (y si OpenGL falló después).
void setCanvasActive(bool on, const QString& error = QString());
bool canvasActive();
QString canvasError();

// Lo que pidió Configuración al abrir Kaint (para saber si un cambio necesita reiniciar).
bool startupHardware();
Device startupDevice();

// Nombres: el de la tarjeta que daría cada preferencia de Windows (DXGI; vacío fuera de Windows o si
// no se sabe) y el del procesador.
QString adapterName(Device device);
QString cpuName();

// Windows: la preferencia de GPU de Kaint (Configuración › Pantalla › Gráficos de Windows, la misma
// lista); se aplica al abrirlo. Fuera de Windows no hace nada (DRI_PRIME, en prepare).
void applyDevicePreference(Device device);

// La pantalla en la que está 'window' (Windows: DXGI). 'known' falso si no se pudo saber.
struct DisplayColor {
    bool known = false;
    bool hdr = false;
    bool advancedColor = false;
    int bitsPerColor = 8;
};
DisplayColor displayColor(const QWidget* window);

// Gestión de colores: el color avanzado pedido al abrir Kaint y si alguna pantalla lo tiene activado
// en Windows (HDR o gama amplia). Con los dos y la GPU, el lienzo sale con 10 bits por canal.
bool startupAdvancedColor();
bool anyAdvancedColorDisplay();
bool highBitDepth();

// El formato con el que se presenta el lienzo («BGRA UINT8 sRGB»...): el de OpenGL lo pone el lienzo
// al empezar a dibujar con la GPU.
QString presentFormat();
void setCanvasFormat(const QString& format);

} // namespace Graphics

#pragma once

#include <QJsonObject>

#include <atomic>
#include <cstdint>
#include <functional>

// Tiled Palette Quant (de rilden, MIT; https://rilden.github.io/tiledpalettequant/) en C++: el
// mismo algoritmo que el complemento paint.js del catálogo (kaint.tiledpalettequant), que en Kaint
// de escritorio se ejecuta aquí en vez de en QuickJS (sin JIT tardaba minutos y parecía colgado).
// Los valores son los del diálogo del complemento (tileWidth, tileHeight, numPalettes...).
namespace TiledPaletteQuant {

inline constexpr const char* kPluginId = "kaint.tiledpalettequant";
inline constexpr const char* kEffectId = "quantize";

// 'rgba' y 'out': w × h × 4 bytes (RGBA sin premultiplicar). 'progress' recibe de 0 a 1. Devuelve
// false si se canceló.
bool render(const uint8_t* rgba, int w, int h, const QJsonObject& values, uint8_t* out,
            const std::function<void(double)>& progress, const std::atomic_bool& cancel);

} // namespace TiledPaletteQuant

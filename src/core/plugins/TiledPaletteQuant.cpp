// Tiled Palette Quant: Copyright (c) 2022 rilden, licencia MIT
// (https://github.com/rilden/tiledpalettequant). Porte a C++ para Kaint: el mismo algoritmo que
// plugins/kaint/src/tiled-palette-quant/plugin.js (que es el de rilden sin cambios), sin lo que solo
// servía para mostrar el progreso en su página (las imágenes intermedias y ordenar las paletas).
#include "core/plugins/TiledPaletteQuant.h"

#include <QJsonValue>
#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <utility>
#include <vector>

namespace TiledPaletteQuant {
namespace {

using Color = std::array<double, 3>;
using Palette = std::vector<Color>;
using Palettes = std::vector<Palette>;

enum class Zero { Unique, Shared, TransparentFromTransparent, TransparentFromColor };
enum class Dither { Off, Fast, Slow };

struct Cancelled {};

struct Options {
    int tileWidth = 8;
    int tileHeight = 8;
    int numPalettes = 8;
    int colorsPerPalette = 4;
    int bitsPerChannel = 5;
    double fractionOfPixels = 0.1;
    Zero colorZero = Zero::Unique;
    Color colorZeroValue{0, 0, 0};
    Dither dither = Dither::Off;
    double ditherWeight = 0.5;
    std::array<std::array<int, 2>, 2> pattern{{{0, 2}, {3, 1}}};
    int ditherPixels = 4;
};

struct Pixel {
    int tile = 0;
    Color color{};
    int x = 0;
    int y = 0;
};

struct Tile {
    std::vector<Color> colors;
    std::vector<int> counts;
    std::vector<Pixel> pixels;
};

struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> data;
};

// alpha = 255 / (2 ** n - 1)
constexpr double kAlphaValues[] = {0, 255, 85, 36.42857, 17, 8.22581, 4.04762, 2.00787, 1};

// Math.round de JavaScript (los .5, hacia arriba).
double jsRound(double v)
{
    return std::floor(v + 0.5);
}

double toNbit(double value, int n)
{
    const double alpha = kAlphaValues[std::clamp(n, 1, 8)];
    return jsRound(jsRound(value / alpha) * alpha);
}

void toNbitColor(Color& color, int n)
{
    for (double& v : color)
        v = toNbit(v, n);
}

double colorDistance(const Color& a, const Color& b)
{
    const double dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
    return 2 * dr * dr + 4 * dg * dg + db * db;
}

void moveColorCloser(Color& color, const Color& target, double alpha)
{
    for (int i = 0; i < 3; ++i)
        color[i] = (1 - alpha) * color[i] + alpha * target[i];
}

double brightness(const Color& c)
{
    return 0.299 * c[0] * c[0] + 0.587 * c[1] * c[1] + 0.114 * c[2] * c[2];
}

template<class V>
int maxIndex(const V& values)
{
    int m = 0;
    for (int i = 1; i < int(values.size()); ++i)
        if (values[i] > values[m])
            m = i;
    return m;
}

template<class V>
int minIndex(const V& values)
{
    int m = 0;
    for (int i = 1; i < int(values.size()); ++i)
        if (values[i] < values[m])
            m = i;
    return m;
}

// El color más cercano (de atrás hacia delante: con un empate, el de más atrás), y su distancia.
std::pair<int, double> closestColor(const Palette& palette, const Color& color, int skip = -1)
{
    int best = -1;
    double bestDist = 0;
    for (int i = int(palette.size()) - 1; i >= 0; --i) {
        if (i == skip)
            continue;
        const double d = colorDistance(palette[i], color);
        if (best < 0 || d < bestDist) {
            best = i;
            bestDist = d;
        }
    }
    return {std::max(0, best), bestDist};
}

class Quantizer {
public:
    Quantizer(const Options& options, const std::atomic_bool& cancel, const std::function<void(double)>& progress)
        : m_opt(options)
        , m_cancel(cancel)
        , m_progress(progress)
    {
    }

    std::vector<uint8_t> run(const Image& image)
    {
        const bool useDither = m_opt.dither != Dither::Off;
        Image reduced = image;
        if (!useDither)
            for (uint8_t& v : reduced.data)
                v = uint8_t(toNbit(v, m_opt.bitsPerChannel));
        m_tiles = extractTiles(reduced);
        for (const Tile& tile : m_tiles)
            m_pixels.insert(m_pixels.end(), tile.pixels.begin(), tile.pixels.end());
        if (m_pixels.empty())
            return image.data;
        m_order.resize(m_pixels.size());
        for (size_t i = 0; i < m_order.size(); ++i)
            m_order[i] = int(i);
        m_current = int(m_order.size()) - 1;

        double iterations = m_opt.fractionOfPixels * double(m_pixels.size());
        double alpha = 0.3;
        double finalAlpha = 0.05;
        if (m_opt.dither == Dither::Slow) {
            iterations /= 5;
            alpha = 0.1;
            finalAlpha = 0.02;
        }
        const double minColorFactor = 0.5, minPaletteFactor = 0.5;
        const int replaceIterations = 10;
        double prog[4] = {25, 65, 90, 100};
        if (useDither)
            prog[3] = 94;

        Palettes palettes = colorQuantize1Color();
        int startIndex = 2;
        if (m_opt.colorZero == Zero::Shared)
            startIndex += 1;
        int endIndex = m_opt.colorsPerPalette;
        if (m_opt.colorZero == Zero::TransparentFromColor || m_opt.colorZero == Zero::TransparentFromTransparent)
            endIndex -= 1;
        report(prog[0] / m_opt.numPalettes);
        for (int numColors = startIndex; numColors <= endIndex; ++numColors) {
            expandPalettesByOneColor(palettes);
            report(prog[0] * numColors / m_opt.colorsPerPalette);
        }
        double minMse = meanSquareError(palettes);
        Palettes minPalettes = palettes;
        for (int i = 0; i < replaceIterations; ++i) {
            palettes = replaceWeakestColors(palettes, minColorFactor, minPaletteFactor);
            for (double it = 0; it < iterations; ++it) {
                checkCancel(int(it));
                movePalettesCloser(palettes, m_pixels[next()], alpha);
            }
            const double mse = meanSquareError(palettes);
            if (mse < minMse) {
                minMse = mse;
                minPalettes = palettes;
            }
            report(prog[0] + (prog[1] - prog[0]) * (i + 1) / replaceIterations);
        }
        palettes = minPalettes;
        if (!useDither)
            palettes = reducePalettes(palettes);
        const double finalIterations = iterations * 10;
        double nextUpdate = iterations;
        for (double it = 0; it < finalIterations; ++it) {
            checkCancel(int(it));
            movePalettesCloser(palettes, m_pixels[next()], finalAlpha);
            if (it >= nextUpdate) {
                nextUpdate += iterations;
                report(prog[1] + (prog[2] - prog[1]) * it / finalIterations);
            }
        }
        report(prog[2]);
        if (!useDither) {
            palettes = reducePalettes(palettes);
            for (int i = 0; i < 3; ++i) {
                palettes = kMeans(palettes);
                report(prog[2] + (prog[3] - prog[2]) * (i + 1) / 3);
            }
        }
        palettes = reducePalettes(palettes);
        return quantizeTiles(palettes, reduced, useDither);
    }

private:
    void report(double percent)
    {
        if (m_progress)
            m_progress(std::clamp(percent / 100.0, 0.0, 1.0));
    }
    void checkCancel(int i) const
    {
        if ((i & 255) == 0 && m_cancel.load(std::memory_order_relaxed))
            throw Cancelled{};
    }

    // RandomShuffle: los píxeles en un orden al azar, otro al acabar cada vuelta.
    int next()
    {
        if (++m_current >= int(m_order.size())) {
            const int n = int(m_order.size());
            for (int i = 0; i < n; ++i) {
                const int index = i + int(m_rng() % uint32_t(n - i));
                std::swap(m_order[i], m_order[index]);
            }
            m_current = 0;
        }
        return m_order[m_current];
    }

    struct DitherChoice {
        int index = 0;
        double distance = 0;
        Color target{};
    };
    DitherChoice closestColorDither(const Palette& palette, const Color& color, int x, int y) const
    {
        Color error{0, 0, 0};
        Color linear = color;
        for (double& v : linear)
            v = v * v;
        struct Candidate {
            int index;
            double distance;
            double brightness;
        };
        std::array<Candidate, 4> candidates{};
        Color c{};
        for (int i = 0; i < m_opt.ditherPixels; ++i) {
            for (int k = 0; k < 3; ++k)
                c[k] = std::sqrt(std::clamp(linear[k] + error[k] * m_opt.ditherWeight, 0.0, 255.0 * 255.0));
            const auto [index, distance] = closestColor(palette, c);
            const Color& chosen = palette[index];
            candidates[i] = {index, distance, brightness(chosen)};
            Color reducedColor = chosen;
            toNbitColor(reducedColor, m_opt.bitsPerChannel);
            for (int k = 0; k < 3; ++k)
                error[k] += linear[k] - reducedColor[k] * reducedColor[k];
        }
        for (int i = 0; i < m_opt.ditherPixels - 1; ++i)
            for (int j = i + 1; j < m_opt.ditherPixels; ++j)
                if (candidates[i].brightness > candidates[j].brightness)
                    std::swap(candidates[i], candidates[j]);
        const Candidate& pick = candidates[m_opt.pattern[x & 1][y & 1]];
        // (El original guarda el mismo color comparado en todos los candidatos: el último.)
        return {pick.index, pick.distance, c};
    }

    double paletteDistance(const Palette& palette, const Tile& tile) const
    {
        double sum = 0;
        for (size_t i = 0; i < tile.colors.size(); ++i)
            sum += tile.counts[i] * closestColor(palette, tile.colors[i]).second;
        return sum;
    }
    double paletteDistanceDither(const Palette& palette, const Tile& tile) const
    {
        double sum = 0;
        for (const Pixel& p : tile.pixels)
            sum += closestColorDither(palette, p.color, p.x, p.y).distance;
        return sum;
    }
    // La paleta más cercana a la tesela (sin 'skip') y su distancia.
    std::pair<int, double> closestPalette(const Palettes& palettes, const Tile& tile, bool dither, int skip = -1) const
    {
        int best = -1;
        double bestDist = 0;
        for (int i = 0; i < int(palettes.size()); ++i) {
            if (i == skip)
                continue;
            const double d = dither ? paletteDistanceDither(palettes[i], tile) : paletteDistance(palettes[i], tile);
            if (best < 0 || d < bestDist) {
                best = i;
                bestDist = d;
            }
        }
        return {std::max(0, best), bestDist};
    }
    int closestPaletteIndex(const Palettes& palettes, const Tile& tile, bool dither) const
    {
        return palettes.size() == 1 ? 0 : closestPalette(palettes, tile, dither).first;
    }

    void movePalettesCloser(Palettes& palettes, const Pixel& pixel, double alpha) const
    {
        const int shared = m_opt.colorZero == Zero::Shared ? 0 : -1;
        const Tile& tile = m_tiles[pixel.tile];
        int paletteIndex = 0, colorIndex = 0;
        Color target = pixel.color;
        if (m_opt.dither == Dither::Slow) {
            paletteIndex = closestPaletteIndex(palettes, tile, true);
            const DitherChoice choice = closestColorDither(palettes[paletteIndex], pixel.color, pixel.x, pixel.y);
            colorIndex = choice.index;
            target = choice.target;
        } else {
            paletteIndex = closestPaletteIndex(palettes, tile, false);
            colorIndex = closestColor(palettes[paletteIndex], pixel.color).first;
        }
        if (colorIndex != shared)
            moveColorCloser(palettes[paletteIndex][colorIndex], target, alpha);
    }

    Palettes reducePalettes(const Palettes& palettes) const
    {
        Palettes result = palettes;
        for (Palette& p : result)
            for (Color& c : p)
                toNbitColor(c, m_opt.bitsPerChannel);
        return result;
    }

    Palettes replaceWeakestColors(const Palettes& palettes, double minColorFactor, double minPaletteFactor) const
    {
        const bool slow = m_opt.dither == Dither::Slow;
        std::vector<int> closestIndex(m_tiles.size(), 0);
        int maxPaletteIndex = 0, minPaletteIndex = 0;
        std::vector<double> totalPaletteMse(palettes.size(), 0.0), removedPaletteMse(palettes.size(), 0.0);
        if (palettes.size() > 1) {
            for (size_t j = 0; j < m_tiles.size(); ++j) {
                checkCancel(int(j));
                const auto [index, minDistance] = closestPalette(palettes, m_tiles[j], slow);
                totalPaletteMse[index] += minDistance;
                closestIndex[j] = index;
                removedPaletteMse[index] += closestPalette(palettes, m_tiles[j], slow, index).second;
            }
            maxPaletteIndex = maxIndex(totalPaletteMse);
            minPaletteIndex = minIndex(removedPaletteMse);
        }
        Palettes result = palettes;
        if (palettes[0].size() > 1) {
            std::vector<std::vector<double>> totalColorMse, secondColorMse;
            for (const Palette& p : palettes) {
                totalColorMse.emplace_back(p.size(), 0.0);
                secondColorMse.emplace_back(p.size(), 0.0);
            }
            for (size_t j = 0; j < m_tiles.size(); ++j) {
                const Tile& tile = m_tiles[j];
                const int p = closestIndex[j];
                const Palette& pal = palettes[p];
                if (slow) {
                    for (const Pixel& pixel : tile.pixels) {
                        const DitherChoice first = closestColorDither(pal, pixel.color, pixel.x, pixel.y);
                        totalColorMse[p][first.index] += first.distance;
                        Palette remaining;
                        for (int i = 0; i < int(pal.size()); ++i)
                            if (i != first.index)
                                remaining.push_back(pal[i]);
                        secondColorMse[p][first.index] += closestColorDither(remaining, pixel.color, pixel.x, pixel.y).distance;
                    }
                } else {
                    for (size_t i = 0; i < tile.colors.size(); ++i) {
                        const auto [minColorIndex, minDist] = closestColor(pal, tile.colors[i]);
                        totalColorMse[p][minColorIndex] += minDist * tile.counts[i];
                        secondColorMse[p][minColorIndex] += closestColor(pal, tile.colors[i], minColorIndex).second * tile.counts[i];
                    }
                }
            }
            const int shared = m_opt.colorZero == Zero::Shared ? 0 : -1;
            for (size_t p = 0; p < palettes.size(); ++p) {
                const int maxColorIndex = maxIndex(totalColorMse[p]);
                const int minColorIndex = minIndex(secondColorMse[p]);
                const bool replace = minColorIndex != maxColorIndex && minColorIndex != shared
                                     && secondColorMse[p][minColorIndex] < minColorFactor * totalColorMse[p][maxColorIndex];
                if (replace)
                    result[p][minColorIndex] = palettes[p][maxColorIndex];
            }
        }
        if (minPaletteIndex != maxPaletteIndex && removedPaletteMse[minPaletteIndex] < minPaletteFactor * totalPaletteMse[maxPaletteIndex])
            result[minPaletteIndex] = result[maxPaletteIndex];
        return result;
    }

    Palettes kMeans(const Palettes& palettes) const
    {
        std::vector<std::vector<double>> counts;
        Palettes sums;
        for (const Palette& p : palettes) {
            counts.emplace_back(p.size(), 0.0);
            sums.emplace_back(p.size(), Color{0, 0, 0});
        }
        for (size_t t = 0; t < m_tiles.size(); ++t) {
            checkCancel(int(t));
            const Tile& tile = m_tiles[t];
            if (m_opt.dither == Dither::Slow) {
                const int p = closestPaletteIndex(palettes, tile, true);
                for (const Pixel& pixel : tile.pixels) {
                    const int c = closestColorDither(palettes[p], pixel.color, pixel.x, pixel.y).index;
                    counts[p][c] += 1;
                    for (int k = 0; k < 3; ++k)
                        sums[p][c][k] += pixel.color[k];
                }
            } else {
                const int p = closestPaletteIndex(palettes, tile, false);
                for (size_t i = 0; i < tile.colors.size(); ++i) {
                    const int c = closestColor(palettes[p], tile.colors[i]).first;
                    counts[p][c] += tile.counts[i];
                    for (int k = 0; k < 3; ++k)
                        sums[p][c][k] += tile.colors[i][k] * tile.counts[i];
                }
            }
        }
        const int shared = m_opt.colorZero == Zero::Shared ? 0 : -1;
        for (size_t i = 0; i < sums.size(); ++i)
            for (size_t j = 0; j < sums[i].size(); ++j) {
                if (counts[i][j] == 0 || int(j) == shared)
                    sums[i][j] = palettes[i][j];
                else
                    for (double& v : sums[i][j])
                        v /= counts[i][j];
            }
        return sums;
    }

    double meanSquareError(const Palettes& palettes) const
    {
        double total = 0, count = 0;
        for (size_t t = 0; t < m_tiles.size(); ++t) {
            checkCancel(int(t));
            const Tile& tile = m_tiles[t];
            const Palette& pal = palettes[closestPaletteIndex(palettes, tile, false)];
            for (size_t i = 0; i < tile.colors.size(); ++i) {
                total += closestColor(pal, tile.colors[i]).second * tile.counts[i];
                count += tile.counts[i];
            }
        }
        return count > 0 ? total / count : 0;
    }

    Palettes colorQuantize1Color()
    {
        double iterations = m_opt.fractionOfPixels * double(m_pixels.size());
        double alpha = 0.3;
        if (m_opt.dither == Dither::Slow) {
            iterations /= 5;
            alpha = 0.1;
        }
        Color avg{0, 0, 0};
        for (const Pixel& p : m_pixels)
            for (int k = 0; k < 3; ++k)
                avg[k] += p.color[k];
        for (double& v : avg)
            v /= double(m_pixels.size());
        Palettes palettes{{avg}};
        if (m_opt.colorZero == Zero::Shared)
            palettes[0] = {m_opt.colorZeroValue, avg};
        int splitIndex = 0;
        for (int numPalettes = 2; numPalettes <= m_opt.numPalettes; ++numPalettes) {
            palettes.push_back(palettes[splitIndex]);
            for (double it = 0; it < iterations; ++it) {
                checkCancel(int(it));
                movePalettesCloser(palettes, m_pixels[next()], alpha);
            }
            std::vector<double> distance(numPalettes, 0.0);
            for (const Tile& tile : m_tiles) {
                const auto [index, d] = closestPalette(palettes, tile, false);
                distance[index] += d;
            }
            splitIndex = maxIndex(distance);
        }
        return palettes;
    }

    void expandPalettesByOneColor(Palettes& palettes)
    {
        double iterations = m_opt.fractionOfPixels * double(m_pixels.size());
        double alpha = 0.3;
        if (m_opt.dither == Dither::Slow) {
            iterations /= 5;
            alpha = 0.1;
        }
        const size_t numColors = palettes[0].size() + 1;
        std::vector<int> splitIndexes(palettes.size(), 0);
        if (numColors > 2) {
            std::vector<std::vector<double>> total(palettes.size(), std::vector<double>(numColors, 0.0));
            for (size_t t = 0; t < m_tiles.size(); ++t) {
                checkCancel(int(t));
                const Tile& tile = m_tiles[t];
                const int p = closestPaletteIndex(palettes, tile, false);
                for (size_t i = 0; i < tile.colors.size(); ++i) {
                    const auto [index, d] = closestColor(palettes[p], tile.colors[i]);
                    total[p][index] += tile.counts[i] * d;
                }
            }
            for (size_t i = 0; i < palettes.size(); ++i)
                splitIndexes[i] = maxIndex(total[i]);
        }
        for (size_t i = 0; i < palettes.size(); ++i)
            palettes[i].push_back(palettes[i][splitIndexes[i]]);
        for (double it = 0; it < iterations; ++it) {
            checkCancel(int(it));
            movePalettesCloser(palettes, m_pixels[next()], alpha);
        }
    }

    bool skipped(const Image& image, int x, int y, const Color& color) const
    {
        if (m_opt.colorZero == Zero::TransparentFromColor && color == m_opt.colorZeroValue)
            return true;
        return m_opt.colorZero == Zero::TransparentFromTransparent && image.data[size_t(4) * (size_t(y) * image.width + x) + 3] < 255;
    }
    static Color colorAt(const Image& image, int x, int y)
    {
        const size_t i = size_t(4) * (size_t(y) * image.width + x);
        return {double(image.data[i]), double(image.data[i + 1]), double(image.data[i + 2])};
    }
    Tile extractTile(const Image& image, int startX, int startY) const
    {
        Tile tile;
        const int endX = std::min(startX + m_opt.tileWidth, image.width);
        const int endY = std::min(startY + m_opt.tileHeight, image.height);
        for (int y = startY; y < endY; ++y)
            for (int x = startX; x < endX; ++x) {
                const Color color = colorAt(image, x, y);
                if (skipped(image, x, y, color))
                    continue;
                tile.pixels.push_back({0, color, x, y});
                const auto found = std::find(tile.colors.begin(), tile.colors.end(), color);
                if (found != tile.colors.end()) {
                    ++tile.counts[size_t(found - tile.colors.begin())];
                } else {
                    tile.colors.push_back(color);
                    tile.counts.push_back(1);
                }
            }
        return tile;
    }
    std::vector<Tile> extractTiles(const Image& image) const
    {
        std::vector<Tile> tiles;
        for (int y = 0; y < image.height; y += m_opt.tileHeight) {
            checkCancel(0);
            for (int x = 0; x < image.width; x += m_opt.tileWidth) {
                Tile tile = extractTile(image, x, y);
                if (tile.colors.empty())
                    continue;
                for (Pixel& p : tile.pixels)
                    p.tile = int(tiles.size());
                tiles.push_back(std::move(tile));
            }
        }
        return tiles;
    }

    std::vector<uint8_t> quantizeTiles(const Palettes& palettes, const Image& image, bool useDither) const
    {
        const Palettes reducedPalettes = reducePalettes(palettes);
        Color transparentColor = m_opt.colorZeroValue;
        // (Así en el original: el color transparente se reduce si hay tramado.)
        if (m_opt.dither != Dither::Off)
            toNbitColor(transparentColor, m_opt.bitsPerChannel);
        std::vector<uint8_t> out(image.data.size());
        for (int startY = 0; startY < image.height; startY += m_opt.tileHeight) {
            checkCancel(0);
            for (int startX = 0; startX < image.width; startX += m_opt.tileWidth) {
                const Tile tile = extractTile(image, startX, startY);
                int paletteIndex = 0;
                if (!tile.colors.empty())
                    paletteIndex = closestPaletteIndex(reducedPalettes, tile, useDither);
                const Palette& palette = reducedPalettes[paletteIndex];
                const int endX = std::min(startX + m_opt.tileWidth, image.width);
                const int endY = std::min(startY + m_opt.tileHeight, image.height);
                for (int y = startY; y < endY; ++y)
                    for (int x = startX; x < endX; ++x) {
                        const size_t i = size_t(4) * (size_t(y) * image.width + x);
                        const Color color = colorAt(image, x, y);
                        if ((m_opt.colorZero == Zero::TransparentFromTransparent && image.data[i + 3] < 255)
                            || (m_opt.colorZero == Zero::TransparentFromColor && color == transparentColor)) {
                            std::copy_n(image.data.begin() + i, 4, out.begin() + i);
                            continue;
                        }
                        const int c = useDither ? closestColorDither(palette, color, x, y).index : closestColor(palette, color).first;
                        for (int k = 0; k < 3; ++k)
                            out[i + k] = uint8_t(std::clamp(jsRound(palette[c][k]), 0.0, 255.0));
                        out[i + 3] = 255;
                    }
            }
        }
        return out;
    }

    Options m_opt;
    const std::atomic_bool& m_cancel;
    const std::function<void(double)>& m_progress;
    std::vector<Tile> m_tiles;
    std::vector<Pixel> m_pixels;
    std::vector<int> m_order;
    int m_current = 0;
    // Semilla fija: la vista previa y el resultado al aceptar son iguales.
    std::mt19937 m_rng{20220101u};
};

int intValue(const QJsonObject& values, const char* key, int fallback, int lo, int hi)
{
    const QJsonValue v = values.value(QLatin1String(key));
    return std::clamp(v.isDouble() ? int(std::lround(v.toDouble())) : v.isString() ? v.toString().toInt() : fallback, lo, hi);
}

Options readOptions(const QJsonObject& values)
{
    Options o;
    o.tileWidth = intValue(values, "tileWidth", 8, 1, 32);
    o.tileHeight = intValue(values, "tileHeight", 8, 1, 32);
    o.numPalettes = intValue(values, "numPalettes", 8, 1, 16);
    o.colorsPerPalette = intValue(values, "colorsPerPalette", 4, 2, 256);
    o.bitsPerChannel = intValue(values, "bitsPerChannel", 5, 1, 8);
    o.fractionOfPixels = intValue(values, "fraction", 10, 1, 100) / 100.0;
    const QString zero = values.value(QLatin1String("colorZero")).toString();
    QString dither = values.value(QLatin1String("dither")).toString();
    // El preset de la Mega Drive (de homeless).
    if (values.value(QLatin1String("preset")).toString() == QLatin1String("genesis")) {
        o.tileWidth = o.tileHeight = 8;
        o.numPalettes = 1;
        o.colorsPerPalette = 16;
        o.bitsPerChannel = 3;
        o.colorZero = Zero::Shared;
        dither = QStringLiteral("fast");
    } else {
        o.colorZero = zero == QLatin1String("shared")             ? Zero::Shared
                      : zero == QLatin1String("transparent")      ? Zero::TransparentFromTransparent
                      : zero == QLatin1String("transparentColor") ? Zero::TransparentFromColor
                                                                  : Zero::Unique;
    }
    o.dither = dither == QLatin1String("fast") ? Dither::Fast : dither == QLatin1String("slow") ? Dither::Slow : Dither::Off;
    QString hex = values.value(QLatin1String("colorZeroValue")).toString();
    if (hex.startsWith(QLatin1Char('#')))
        hex.remove(0, 1);
    bool ok = false;
    const uint rgb = hex.size() == 6 ? hex.toUInt(&ok, 16) : 0;
    if (ok)
        o.colorZeroValue = {double((rgb >> 16) & 255), double((rgb >> 8) & 255), double(rgb & 255)};
    o.ditherWeight = intValue(values, "ditherWeight", 50, 0, 100) / 100.0;
    const QString pattern = values.value(QLatin1String("ditherPattern")).toString();
    if (pattern == QLatin1String("horizontal4"))
        o.pattern = {{{0, 3}, {1, 2}}};
    else if (pattern == QLatin1String("vertical4"))
        o.pattern = {{{0, 1}, {3, 2}}};
    else if (pattern == QLatin1String("diagonal2"))
        o.pattern = {{{0, 1}, {1, 0}}};
    else if (pattern == QLatin1String("horizontal2"))
        o.pattern = {{{0, 1}, {0, 1}}};
    else if (pattern == QLatin1String("vertical2"))
        o.pattern = {{{0, 0}, {1, 1}}};
    o.ditherPixels = pattern.endsWith(QLatin1Char('2')) ? 2 : 4;
    return o;
}

} // namespace

bool render(const uint8_t* rgba, int w, int h, const QJsonObject& values, uint8_t* out, const std::function<void(double)>& progress,
            const std::atomic_bool& cancel)
{
    Image image;
    image.width = w;
    image.height = h;
    image.data.assign(rgba, rgba + size_t(w) * size_t(h) * 4);
    try {
        Quantizer q(readOptions(values), cancel, progress);
        const std::vector<uint8_t> result = q.run(image);
        std::copy(result.begin(), result.end(), out);
    } catch (const Cancelled&) {
        return false;
    }
    return true;
}

} // namespace TiledPaletteQuant

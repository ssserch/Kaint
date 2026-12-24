#pragma once

#ifdef KAINT_HAVE_QTMULTIMEDIA

#include <QImage>
#include <QTransform>
#include <QVideoFrame>
#include <QVideoFrameFormat>

#include <algorithm>

namespace kaint {

// Pasa un fotograma de vídeo a QImage en la CPU. QVideoFrame::toImage() convierte de YUV a RGB
// creando un contexto OpenGL (QRhi), y eso carga el controlador de la GPU (Mesa + LLVM, unos
// 150 MB) que ya no se descarga hasta cerrar Kaint: bastaba con ver la intro una vez. Aquí se
// hacen a mano los formatos que dan los decodificadores (YUV 4:2:0 / 4:2:2 planar y NV12/NV21);
// el resto sigue yendo por toImage().
inline QImage videoFrameToImage(QVideoFrame frame)
{
    using F = QVideoFrameFormat;
    if (!frame.isValid())
        return {};
    const F::PixelFormat pf = frame.pixelFormat();
    if (pf != F::Format_YUV420P && pf != F::Format_YV12 && pf != F::Format_YUV422P && pf != F::Format_NV12
        && pf != F::Format_NV21)
        return frame.toImage();
    if (!frame.map(QVideoFrame::ReadOnly))
        return frame.toImage();

    const int w = frame.width();
    const int h = frame.height();
    QImage out(w, h, QImage::Format_RGB32);
    if (out.isNull()) {
        frame.unmap();
        return {};
    }

    const F format = frame.surfaceFormat();
    const bool bt709 = format.colorSpace() == F::ColorSpace_BT709 || (format.colorSpace() != F::ColorSpace_BT601 && h >= 720);
    const bool full = format.colorRange() == F::ColorRange_Full;
    // Coeficientes en coma fija 16.16.
    auto k = [](double v) { return int(v * 65536.0 + 0.5); };
    const int yOffset = full ? 0 : 16;
    const int kY = full ? k(1.0) : k(1.164383);
    const int kRV = full ? k(bt709 ? 1.5748 : 1.402) : k(bt709 ? 1.792741 : 1.596027);
    const int kGU = full ? k(bt709 ? 0.187324 : 0.344136) : k(bt709 ? 0.213249 : 0.391762);
    const int kGV = full ? k(bt709 ? 0.468124 : 0.714136) : k(bt709 ? 0.532909 : 0.812968);
    const int kBU = full ? k(bt709 ? 1.8556 : 1.772) : k(bt709 ? 2.112402 : 2.017232);

    const uchar* yPlane = frame.bits(0);
    const int yStride = frame.bytesPerLine(0);
    const uchar* uPlane = nullptr;
    const uchar* vPlane = nullptr;
    int cStride = 0;
    int cStep = 1;
    int cShift = 1; // 4:2:0: una fila de croma cada dos
    switch (pf) {
    case F::Format_YV12:
        vPlane = frame.bits(1);
        uPlane = frame.bits(2);
        cStride = frame.bytesPerLine(1);
        break;
    case F::Format_NV12:
    case F::Format_NV21:
        uPlane = frame.bits(1) + (pf == F::Format_NV21 ? 1 : 0);
        vPlane = frame.bits(1) + (pf == F::Format_NV12 ? 1 : 0);
        cStride = frame.bytesPerLine(1);
        cStep = 2;
        break;
    default: // YUV420P, YUV422P
        uPlane = frame.bits(1);
        vPlane = frame.bits(2);
        cStride = frame.bytesPerLine(1);
        cShift = pf == F::Format_YUV422P ? 0 : 1;
        break;
    }

    for (int y = 0; y < h; ++y) {
        const uchar* Y = yPlane + qsizetype(y) * yStride;
        const uchar* U = uPlane + qsizetype(y >> cShift) * cStride;
        const uchar* V = vPlane + qsizetype(y >> cShift) * cStride;
        auto* o = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int c = (x >> 1) * cStep;
            const int l = (int(Y[x]) - yOffset) * kY + 32768;
            const int u = int(U[c]) - 128;
            const int v = int(V[c]) - 128;
            const int r = std::clamp((l + kRV * v) >> 16, 0, 255);
            const int g = std::clamp((l - kGU * u - kGV * v) >> 16, 0, 255);
            const int b = std::clamp((l + kBU * u) >> 16, 0, 255);
            o[x] = 0xff000000u | (uint(r) << 16) | (uint(g) << 8) | uint(b);
        }
    }
    frame.unmap();

    // Lo que toImage() también aplica: filas de abajo arriba, espejo y giro (vídeos de móvil).
    const bool flipV = format.scanLineDirection() == F::BottomToTop;
    const bool flipH = frame.mirrored();
    if (flipV || flipH)
        out = out.transformed(QTransform::fromScale(flipH ? -1 : 1, flipV ? -1 : 1));
    if (const int degrees = static_cast<int>(frame.rotation()))
        out = out.transformed(QTransform().rotate(degrees));
    return out;
}

} // namespace kaint

#endif

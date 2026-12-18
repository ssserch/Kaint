#pragma once

#ifdef KAINT_HAVE_GPU_CANVAS

#include <QImage>
#include <QOpenGLFunctions>
#include <QOpenGLWidget>
#include <QRegion>

#include <functional>
#include <memory>
#include <vector>

class QOpenGLShaderProgram;
class QPaintDevice;
class QPainter;

// El lienzo con la GPU (Configuración › Gráficos, 1.3.1): el área de dibujo de Canvas es este
// QOpenGLWidget. Canvas sigue pintando con QPainter (el fondo, la selección, lo de las herramientas;
// con OpenGL, en la GPU) y la imagen la dibuja aquí con texturas: se suben solo los trozos que
// cambian (Canvas::renderRegion) y el zum, el desplazamiento y el giro los hace la GPU, que con
// imágenes grandes es donde el procesador se quedaba corto.
class GpuCanvasViewport : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    explicit GpuCanvasViewport(QWidget* parent = nullptr);
    ~GpuCanvasViewport() override;

    // La imagen que se dibuja (premultiplicada, la de Canvas): cambiar de imagen o de tamaño la
    // vuelve a subir entera; 'markDirty', solo ese trozo.
    void setImage(const QImage* image);
    void markDirty(const QRect& imageRect);
    // Dibuja la imagen en 'target' (coordenadas de la vista, con la transformación del pintor:
    // el giro). Devuelve falso si OpenGL no está listo (Canvas la dibuja entonces con QPainter).
    bool drawImage(QPainter& p, const QRectF& target, bool smooth);
    // Quién pinta la vista (Canvas, con QPainter sobre el dispositivo que se le pasa): desde paintGL.
    void setPainter(std::function<void(QPaintDevice*)> paint) { m_paint = std::move(paint); }

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    struct Tile {
        QRect rect;
        unsigned int texture = 0;
    };
    void releaseGL();
    void ensureTiles();
    void upload();

    const QImage* m_image = nullptr;
    QSize m_imageSize;
    QRegion m_dirty;
    std::vector<Tile> m_tiles;
    std::unique_ptr<QOpenGLShaderProgram> m_program;
    int m_tileSize = 2048;
    bool m_ready = false;
    std::vector<uchar> m_buffer;
    std::function<void(QPaintDevice*)> m_paint;
};

#endif

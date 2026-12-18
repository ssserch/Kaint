#include "app/GpuCanvas.h"

#ifdef KAINT_HAVE_GPU_CANVAS

#include "app/GraphicsInfo.h"

#include <QOpenGLContext>
#include <QOpenGLPaintDevice>
#include <QOpenGLShaderProgram>
#include <QPaintEngine>
#include <QPainter>

#include <algorithm>
#include <cstring>

namespace {

// GLSL 1.00 (OpenGL 2.0 y OpenGL ES 2.0). La imagen es ARGB32 premultiplicada: en memoria B, G, R, A,
// que se suben como RGBA y se colocan en su sitio al leerlas (.bgra).
const char* kVertex = R"(
attribute vec2 position;
attribute vec2 texcoord;
uniform mat3 matrix;
varying vec2 uv;
void main() {
    vec3 p = matrix * vec3(position, 1.0);
    gl_Position = vec4(p.xy, 0.0, 1.0);
    uv = texcoord;
}
)";

const char* kFragment = R"(
#ifdef GL_ES
precision mediump float;
#endif
uniform sampler2D image;
varying vec2 uv;
void main() {
    gl_FragColor = texture2D(image, uv).bgra;
}
)";

constexpr GLenum kRgb10A2 = 0x8059; // GL_RGB10_A2 (no está en las cabeceras de OpenGL ES 2.0)

} // namespace

GpuCanvasViewport::GpuCanvasViewport(QWidget* parent)
    : QOpenGLWidget(parent)
{
    // Gestión de colores › Colores avanzados de Windows, con una pantalla HDR o de gama amplia: el
    // lienzo con 10 bits por canal (Windows compone la ventana con más precisión).
    if (Graphics::highBitDepth()) {
        QSurfaceFormat f = format();
        f.setRedBufferSize(10);
        f.setGreenBufferSize(10);
        f.setBlueBufferSize(10);
        f.setAlphaBufferSize(2);
        setFormat(f);
        setTextureFormat(kRgb10A2);
    }
}

GpuCanvasViewport::~GpuCanvasViewport()
{
    if (context()) {
        makeCurrent();
        releaseGL();
        doneCurrent();
    }
}

void GpuCanvasViewport::initializeGL()
{
    initializeOpenGLFunctions();
    // Un contexto nuevo (la primera vez, o si Qt lo vuelve a crear al cambiar de ventana): las
    // texturas del anterior ya no valen.
    m_tiles.clear();
    m_imageSize = QSize();
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, [this] {
        makeCurrent();
        releaseGL();
        doneCurrent();
    }, Qt::DirectConnection);
    GLint maxSize = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    m_tileSize = std::clamp(int(maxSize), 256, 4096);
    m_program = std::make_unique<QOpenGLShaderProgram>();
    m_ready = m_program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertex)
              && m_program->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragment) && m_program->link();
    QString error;
    if (!m_ready) {
        error = m_program->log().trimmed();
        m_program.reset();
    }
    // Con qué sale el lienzo: 8 bits por canal en sRGB o, con el color avanzado, 10.
    Graphics::setCanvasFormat(textureFormat() == kRgb10A2 ? QStringLiteral("RGB10A2 UNORM sRGB (OpenGL)")
                                                          : QStringLiteral("RGBA UINT8 sRGB (OpenGL)"));
    Graphics::setCanvasActive(m_ready, error);
}

void GpuCanvasViewport::paintGL()
{
    if (!m_paint)
        return;
    // Directamente en el búfer de este widget (el que está activo en paintGL): un QPainter abierto
    // sobre el widget, al sacar una captura de la ventana (grab), Qt lo desvía al pintor de la
    // captura y lo de OpenGL quedaba aparte.
    const qreal dpr = devicePixelRatioF();
    QOpenGLPaintDevice device(QSize(qRound(width() * dpr), qRound(height() * dpr)));
    device.setDevicePixelRatio(dpr);
    m_paint(&device);
}

void GpuCanvasViewport::releaseGL()
{
    for (Tile& t : m_tiles)
        if (t.texture)
            glDeleteTextures(1, &t.texture);
    m_tiles.clear();
    m_imageSize = QSize();
    m_program.reset();
    m_ready = false;
}

void GpuCanvasViewport::setImage(const QImage* image)
{
    m_image = image;
    m_imageSize = QSize();
}

void GpuCanvasViewport::markDirty(const QRect& imageRect)
{
    if (m_image)
        m_dirty += imageRect.intersected(m_image->rect());
}

void GpuCanvasViewport::ensureTiles()
{
    if (!m_image || m_image->isNull()) {
        for (Tile& t : m_tiles)
            glDeleteTextures(1, &t.texture);
        m_tiles.clear();
        return;
    }
    if (m_image->size() == m_imageSize && !m_tiles.empty())
        return;
    for (Tile& t : m_tiles)
        glDeleteTextures(1, &t.texture);
    m_tiles.clear();
    m_imageSize = m_image->size();
    for (int y = 0; y < m_imageSize.height(); y += m_tileSize)
        for (int x = 0; x < m_imageSize.width(); x += m_tileSize) {
            Tile t;
            t.rect = QRect(x, y, std::min(m_tileSize, m_imageSize.width() - x), std::min(m_tileSize, m_imageSize.height() - y));
            glGenTextures(1, &t.texture);
            glBindTexture(GL_TEXTURE_2D, t.texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.rect.width(), t.rect.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            m_tiles.push_back(t);
        }
    m_dirty = QRegion(m_image->rect());
}

void GpuCanvasViewport::upload()
{
    if (m_dirty.isEmpty() || !m_image || m_image->format() != QImage::Format_ARGB32_Premultiplied)
        return;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    for (const Tile& t : m_tiles) {
        const QRegion part = m_dirty.intersected(t.rect);
        if (part.isEmpty())
            continue;
        glBindTexture(GL_TEXTURE_2D, t.texture);
        for (const QRect& r : part) {
            // Fila a fila en un búfer seguido (OpenGL ES 2.0 no sabe saltar el resto de cada fila).
            const size_t rowBytes = size_t(r.width()) * 4;
            m_buffer.resize(rowBytes * size_t(r.height()));
            for (int y = 0; y < r.height(); ++y)
                std::memcpy(m_buffer.data() + size_t(y) * rowBytes, m_image->constScanLine(r.top() + y) + size_t(r.left()) * 4, rowBytes);
            glTexSubImage2D(GL_TEXTURE_2D, 0, r.left() - t.rect.left(), r.top() - t.rect.top(), r.width(), r.height(), GL_RGBA,
                            GL_UNSIGNED_BYTE, m_buffer.data());
        }
    }
    m_dirty = QRegion();
    // (Lo que ocupaba el búfer de una subida grande no se queda reservado.)
    if (m_buffer.size() > (size_t(16) << 20))
        std::vector<uchar>().swap(m_buffer);
}

bool GpuCanvasViewport::drawImage(QPainter& p, const QRectF& target, bool smooth)
{
    if (!m_ready || !m_program || !m_image || m_image->isNull() || target.isEmpty() || width() <= 0 || height() <= 0)
        return false;
    p.beginNativePainting();
    // La textura que tenía enlazada el pintor (la del fondo a cuadros...): QPainter cree que sigue ahí
    // y, si se deja otra, la siguiente vez no la vuelve a enlazar (el fondo no se pintaba).
    GLint previousTexture = 0;
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    ensureTiles();
    upload();
    // De la imagen a la vista (con el giro del pintor) y de la vista a OpenGL (-1 a 1, y hacia arriba).
    const QTransform toView = QTransform::fromScale(target.width() / m_image->width(), target.height() / m_image->height())
                              * QTransform::fromTranslate(target.left(), target.top());
    const QTransform toGl(2.0 / width(), 0, 0, -2.0 / height(), -1, 1);
    const QTransform m = toView * p.transform() * toGl;
    const GLfloat matrix[9] = {GLfloat(m.m11()), GLfloat(m.m12()), 0, GLfloat(m.m21()), GLfloat(m.m22()), 0,
                               GLfloat(m.dx()),  GLfloat(m.dy()),  1};
    // Lo que OpenGL dibuja directamente no respeta el recorte del pintor: si Qt pide repintar solo
    // un trozo, se limita a ese trozo (si no, la imagen se mezclaría otra vez con la anterior).
    const QRegion clip = p.paintEngine() ? p.paintEngine()->systemClip() : QRegion();
    const qreal dpr = devicePixelRatioF();
    const QRect device(0, 0, qRound(width() * dpr), qRound(height() * dpr));
    const QRect scissor = clip.boundingRect().intersected(device);
    const bool scissored = !clip.isEmpty() && scissor != device;
    if (scissored) {
        if (scissor.isEmpty()) {
            glBindTexture(GL_TEXTURE_2D, GLuint(previousTexture));
            p.endNativePainting();
            return true;
        }
        glEnable(GL_SCISSOR_TEST);
        glScissor(scissor.x(), device.height() - scissor.bottom() - 1, scissor.width(), scissor.height());
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    m_program->bind();
    glUniformMatrix3fv(m_program->uniformLocation("matrix"), 1, GL_FALSE, matrix);
    m_program->setUniformValue("image", 0);
    glActiveTexture(GL_TEXTURE0);
    const int position = m_program->attributeLocation("position");
    const int texcoord = m_program->attributeLocation("texcoord");
    m_program->enableAttributeArray(position);
    m_program->enableAttributeArray(texcoord);
    const GLint filter = smooth ? GL_LINEAR : GL_NEAREST;
    for (const Tile& t : m_tiles) {
        glBindTexture(GL_TEXTURE_2D, t.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        const GLfloat x0 = GLfloat(t.rect.left()), y0 = GLfloat(t.rect.top());
        const GLfloat x1 = x0 + GLfloat(t.rect.width()), y1 = y0 + GLfloat(t.rect.height());
        const GLfloat vertices[8] = {x0, y0, x1, y0, x0, y1, x1, y1};
        static const GLfloat uvs[8] = {0, 0, 1, 0, 0, 1, 1, 1};
        glVertexAttribPointer(GLuint(position), 2, GL_FLOAT, GL_FALSE, 0, vertices);
        glVertexAttribPointer(GLuint(texcoord), 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    m_program->disableAttributeArray(position);
    m_program->disableAttributeArray(texcoord);
    m_program->release();
    glBindTexture(GL_TEXTURE_2D, GLuint(previousTexture));
    if (scissored)
        glDisable(GL_SCISSOR_TEST);
    p.endNativePainting();
    return true;
}

#endif

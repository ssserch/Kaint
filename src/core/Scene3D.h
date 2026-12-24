#pragma once

// Capas 3D: un modelo (glTF/GLB, OBJ con su MTL, FBX, COLLADA) que se ve en la capa desde un ángulo, con un
// tamaño, una posición y una luz. La capa guarda la escena (inmutable, como el Motion::Clip del
// editor de GIF: para cambiarla se pone otra, así entra en el historial como cualquier propiedad) y
// sus píxeles son la escena dibujada; «Renderizar como imagen» la quita y deja solo los píxeles.

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector2D>
#include <QVector3D>

#include <functional>
#include <memory>
#include <vector>

namespace Scene3D {

struct Material {
    QString name;
    QColor color = Qt::white;
    QImage texture; // ARGB32 (sin premultiplicar); nula: solo el color
    // Brillo (Blinn-Phong): cuánto y lo concentrado que es; metálico, del color del material.
    float specular = 0.0f;
    float shininess = 32.0f;
    bool metal = false;
    bool stroke = false; // de un trazo del pincel 3D: la textura elegida a mano no lo tapa
};

struct Vertex {
    QVector3D pos;
    QVector3D normal; // nula: la de la cara
    QVector2D uv;
};

// Triángulos sueltos (cada tres vértices, uno), ya en el espacio del mundo.
struct Model {
    QString name;
    std::vector<Vertex> vertices;
    std::vector<int> materialOf; // uno por triángulo (-1: el blanco)
    std::vector<Material> materials;
    QVector3D center;
    float radius = 1.0f;
    QStringList warnings; // texturas que faltan...

    int triangleCount() const { return int(vertices.size() / 3); }
    void finish(); // calcula el centro y el radio
};

struct View {
    float yaw = 30.0f;   // grados, alrededor del eje vertical
    float pitch = -20.0f; // grados, alrededor del horizontal
    float roll = 0.0f;
    float scale = 1.0f;  // 1: el modelo ocupa unos cuatro quintos del lado menor
    QPointF offset;      // píxeles desde el centro del lienzo
    bool perspective = true;
    // Luz: dirección (grados), color, intensidad y luz ambiente (0..1).
    float lightYaw = -40.0f;
    float lightPitch = 45.0f;
    QColor lightColor = Qt::white;
    float lightIntensity = 1.0f;
    float ambient = 0.35f;
    bool smooth = true; // texturas suavizadas (bilineal) o píxeles
    bool operator==(const View&) const = default;
};

// Un trazo del pincel 3D: un tubo (o una cinta, un cuadrado o una estrella) que pasa por sus nodos,
// en el espacio del modelo. El grosor es el del radio, en partes del radio del modelo.
struct Stroke {
    enum class Style { Tube, Ribbon, Square, Star };
    enum class Finish { Matte, Glossy, Metal };
    std::vector<QVector3D> nodes;
    QColor color = QColor(0x2f, 0x7f, 0xe6);
    float thickness = 0.04f;
    float taper = 0.0f; // 0..1: lo finas que acaban las puntas
    Style style = Style::Tube;
    Finish finish = Finish::Glossy;
    bool smooth = true; // curva suave entre los nodos (si no, rectas)
    bool operator==(const Stroke&) const = default;
};

struct Scene {
    std::shared_ptr<const Model> model;
    View view;
    QImage texture; // la textura elegida a mano (nula: las del modelo)
    QString source; // nombre del archivo
    std::vector<Stroke> strokes; // lo dibujado con el pincel 3D
};

// El modelo de una capa 3D vacía (para dibujar en ella con el pincel 3D): sin triángulos, con el
// centro en el origen y radio 1.
std::shared_ptr<const Model> emptyModel();
// La malla de los trazos, añadida a 'into' (un material por trazo). 'radius': el del modelo.
void addStrokes(Model& into, const std::vector<Stroke>& strokes, float radius);
// De la escena a la capa (de tamaño 'size') y al revés. 'depth': hacia la cámara, en píxeles de la
// capa (0: el plano que pasa por el centro del modelo, de frente).
QPointF project(const Scene& scene, QSize size, const QVector3D& point, float* depth = nullptr);
QVector3D unproject(const Scene& scene, QSize size, QPointF pos, float depth);
// Lo que mide en la capa una unidad del espacio del modelo (sin perspectiva).
float pixelsPerUnit(const Scene& scene, QSize size);
// Combinar con la inferior dos capas 3D: el modelo y los trazos de 'upper' pasan a 'lower', donde
// se veían (en el sitio de la capa, con el giro, el tamaño y la posición de cada una).
Scene merged(const Scene& lower, const Scene& upper, QSize size);

// Los formatos 3D que se abren (sin punto, en minúsculas).
const QStringList& suffixes();
bool isModelFile(const QString& path);
// Filtro para los diálogos de abrir («Modelos 3D (*.glb *.gltf ...)»).
QString openFilter();

// Lee el modelo. 'companion' da los archivos que lo acompañan por su nombre relativo (el .mtl y las
// texturas del .obj, el .bin del .gltf...); vacío si no está.
std::shared_ptr<Model> load(const QByteArray& data, const QString& suffix, const std::function<QByteArray(const QString&)>& companion,
                            QString* error);
// Desde el disco: los acompañantes, junto al archivo.
std::shared_ptr<Model> loadFile(const QString& path, QString* error);

// Dibuja la escena en una imagen del tamaño dado (fondo transparente, kLayerFormat). 'fast': sin
// suavizar los bordes (mientras se gira o se mueve con el ratón).
QImage render(const Scene& scene, QSize size, bool fast = false);

} // namespace Scene3D

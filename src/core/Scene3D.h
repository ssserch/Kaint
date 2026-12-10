#pragma once

// Capas 3D: un modelo (glTF/GLB, OBJ con su MTL, FBX) que se ve en la capa desde un ángulo, con un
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

struct Scene {
    std::shared_ptr<const Model> model;
    View view;
    QImage texture; // la textura elegida a mano (nula: las del modelo)
    QString source; // nombre del archivo
};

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

#include "app/Layer3D.h"

#include "app/Icons.h"
#include "app/dialogs/DialogExec.h"
#include "app/tools/MoveTools.h"
#include "app/widgets/EffectControls.h"
#include "core/Commands.h"
#include "core/Document.h"
#include "core/ImageIO.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineF>
#include <QMessageBox>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QToolBar>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <utility>

Layer3D::Layer3D(QWidget* window, Pusher push)
    : QObject(window)
    , m_window(window)
    , m_push(std::move(push))
{
    m_bar = new QToolBar(tr("Capa 3D"), window);
    m_bar->setObjectName(QStringLiteral("layer3dBar"));
    m_bar->setMovable(false);
    m_bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    auto* title = new QLabel(QStringLiteral("<b>3D</b>  "), m_bar);
    title->setStyleSheet(QStringLiteral("color: #d03030;"));
    m_bar->addWidget(title);
    // Lo que hace arrastrar en el lienzo (con Mayús, mover; con Ctrl, el tamaño).
    auto* modes = new QActionGroup(this);
    m_rotate = m_bar->addAction(Icons::theme({"object-rotate-right", "transform-rotate"}), tr("Girar"));
    m_move = m_bar->addAction(Icons::theme({"transform-move", "move"}), tr("Mover"));
    m_size = m_bar->addAction(Icons::theme({"transform-scale", "zoom-fit-best"}), tr("Tamaño"));
    m_brush = m_bar->addAction(Icons::theme({"draw-brush", "draw-freehand", "tool_brush"}), tr("Pincel 3D"));
    m_brush->setVisible(false);
    for (QAction* a : {m_rotate, m_move, m_size, m_brush}) {
        a->setCheckable(true);
        modes->addAction(a);
        connect(a, &QAction::triggered, this, [this] {
            const bool was = m_engaged;
            setEngaged(true);
            if (was == m_engaged)
                emit stateChanged();   // (otro modo: cambia lo que dice la barra de estado)
        });
    }
    m_rotate->setChecked(true);
    m_rotate->setToolTip(tr("Arrastra en el lienzo para girar el modelo (con Mayús, se mueve; con Ctrl, cambia de tamaño)."));
    m_move->setToolTip(tr("Arrastra en el lienzo para mover el modelo."));
    m_size->setToolTip(tr("Arrastra hacia arriba o hacia abajo para cambiar el tamaño del modelo."));
    m_brush->setToolTip(tr("Arrastra en el lienzo para dibujar un tubo en 3D. Arrastra los puntos blancos (los nodos) para moverlos "
                           "(con Mayús, hacia delante o hacia atrás); un clic fuera de ellos suelta el trazo y Ctrl+clic en un "
                           "trazo lo vuelve a elegir."));
    m_bar->addSeparator();
    m_bar->addAction(Icons::theme({"image-x-generic", "insert-image"}), tr("Textura…"), this, &Layer3D::chooseTexture)
        ->setToolTip(tr("Elige una imagen como textura de todo el modelo."));
    m_noTexture = m_bar->addAction(tr("Texturas del modelo"), this, [this] {
        if (Layer* l = layer())
            apply(l->props.scene3d->view, QImage(), tr("Textura del modelo 3D"));
    });
    m_noTexture->setToolTip(tr("Vuelve a las texturas que trae el modelo."));
    m_bar->addAction(Icons::theme({"weather-clear", "light"}), tr("Iluminación…"), this, &Layer3D::lighting);
    m_bar->addAction(Icons::theme({"view-refresh"}), tr("Restablecer la vista"), this, [this] {
        if (Layer* l = layer()) {
            Scene3D::View v;
            const Scene3D::View& old = l->props.scene3d->view;
            // La luz se queda como está: solo el ángulo, el tamaño y la posición.
            v.lightYaw = old.lightYaw;
            v.lightPitch = old.lightPitch;
            v.lightColor = old.lightColor;
            v.lightIntensity = old.lightIntensity;
            v.ambient = old.ambient;
            v.perspective = old.perspective;
            v.smooth = old.smooth;
            apply(v, l->props.scene3d->texture, tr("Restablecer la vista 3D"));
        }
    });
    m_bar->addSeparator();
    // (Como acción, no como QPushButton: la barra va en la fila de la de la herramienta y no debe
    // ser más alta que ella; si no, el lienzo se movía al elegir una capa 3D.)
    m_bar->addAction(Icons::theme({"insert-image", "image-x-generic"}), tr("Renderizar como imagen"), this, &Layer3D::rasterize)
        ->setToolTip(tr("Convierte la capa 3D en una capa normal con lo que se ve ahora (ya se puede pintar en ella)."));
    m_bar->hide();
}

bool Layer3D::compatible(ToolId id)
{
    switch (id) {
    case ToolId::RectSelect:
    case ToolId::LassoSelect:
    case ToolId::EllipseSelect:
    case ToolId::MoveSelection:
    // (Mueve, gira y cambia el tamaño del modelo con su cuadro: Layer3D::boxPress.)
    case ToolId::MoveSelected:
    case ToolId::MagicWand:
    case ToolId::MagneticLasso:
    case ToolId::ObjectSelection:
    case ToolId::Zoom:
    case ToolId::Pan:
    case ToolId::ColorPicker: return true;
    default: return false;
    }
}

QString Layer3D::hint() const
{
    // El Pincel 3D, con lo de su botón en dos partes: entero no cabía en la barra de estado (con 1600 de
    // ancho se cortaba en «Ctrl+»).
    if (brushMode())
        return m_hintChosen ? tr("Arrastra los nodos (los puntos blancos) para moverlos, con Mayús hacia delante o hacia "
                                 "atrás; un clic fuera de ellos suelta el trazo.")
                            : tr("Arrastra en el lienzo para dibujar un tubo en 3D; Ctrl+clic en un trazo lo vuelve a elegir.");
    const QAction* mode = m_move->isChecked() ? m_move : m_size->isChecked() ? m_size : m_rotate;
    return mode->toolTip();
}

QIcon Layer3D::hintIcon() const
{
    const QAction* mode = brushMode() ? m_brush : m_move->isChecked() ? m_move : m_size->isChecked() ? m_size : m_rotate;
    return mode->icon();
}

void Layer3D::setEngaged(bool on)
{
    on = on && active();
    if (on == m_engaged)
        return;
    m_engaged = on;
    emit stateChanged();
}

void Layer3D::setDocument(Document* doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_dragging = false;
    m_doc = doc;
    if (m_doc) {
        connect(m_doc, &Document::activeLayerChanged, this, &Layer3D::refresh);
        connect(m_doc, &Document::layersChanged, this, &Layer3D::refresh);
    }
    refresh();
}

Layer* Layer3D::layer() const
{
    Layer* l = m_doc ? m_doc->activeLayer() : nullptr;
    return isLayer3D(l) ? l : nullptr;
}

bool Layer3D::active() const
{
    return layer() != nullptr;
}

void Layer3D::refresh()
{
    Layer* l = layer();
    m_bar->setVisible(l != nullptr);
    if (l)
        m_noTexture->setEnabled(!l->props.scene3d->texture.isNull());
    const bool now = l != nullptr;
    if (!now)
        m_engaged = false;
    // El trazo elegido era de otra escena (otra capa, deshacer...): ya no lo está.
    if (m_selected >= 0 && !m_applying && (!l || l->props.scene3d != m_selectedIn))
        select(-1);
    if (now != m_wasActive) {
        m_wasActive = now;
        emit stateChanged();
    }
    syncBrushPanel();
}

void Layer3D::apply(const Scene3D::View& view, const QImage& texture, const QString& text)
{
    Layer* l = layer();
    if (!l)
        return;
    const LayerProps before = l->props;
    if (before.scene3d->view == view && before.scene3d->texture.cacheKey() == texture.cacheKey())
        return;
    auto scene = std::make_shared<Scene3D::Scene>(*before.scene3d);
    scene->view = view;
    scene->texture = texture;
    LayerProps after = before;
    after.scene3d = scene;
    m_push(new LayerPropsCommand(m_doc, m_doc->activeIndex(), before, after, text), QStringLiteral("layer-properties"));
}

namespace {

// La capa nueva con el modelo (nula con 'error').
LayerPtr modelLayer(const QString& path, const QString& name, QSize size, QString* error, QStringList* warnings)
{
    auto model = Scene3D::loadFile(path, error);
    if (!model)
        return {};
    if (warnings)
        *warnings = model->warnings;
    auto scene = std::make_shared<Scene3D::Scene>();
    scene->model = model;
    scene->source = QFileInfo(path).fileName();
    auto layer = std::make_shared<Layer>(name, size);
    layer->props.scene3d = scene;
    layer->image = Scene3D::render(*scene, size);
    return layer;
}

void showWarnings(QWidget* parent, const QString& file, const QStringList& warnings)
{
    if (warnings.isEmpty())
        return;
    QStringList unique = warnings;
    unique.removeDuplicates();
    if (unique.size() > 8)
        unique = unique.mid(0, 8) << QStringLiteral("…");
    QMessageBox::information(parent, QObject::tr("Modelo 3D"),
                             QObject::tr("«%1» se abrió, pero:\n\n%2").arg(file, unique.join(QLatin1Char('\n'))));
}

} // namespace

bool Layer3D::importModel(Document* doc, const QString& path, QWidget* parent)
{
    if (!doc)
        return false;
    QString error;
    QStringList warnings;
    const LayerPtr l = modelLayer(path, doc->nextLayerName(), doc->size(), &error, &warnings);
    if (!l) {
        QMessageBox::critical(parent, tr("No se pudo importar"), tr("No se pudo abrir «%1»:\n%2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    m_push(new InsertLayerCommand(doc, doc->activeIndex() + 1, l, tr("Importar modelo 3D")), QStringLiteral("document-import"));
    showWarnings(parent, QFileInfo(path).fileName(), warnings);
    return true;
}

Document* Layer3D::openModel(const QString& path, QString* error, QStringList* warnings)
{
    const QSize size(1280, 960);
    Document* doc = Document::createBlank(size, Qt::white);
    const LayerPtr l = modelLayer(path, doc->nextLayerName(), size, error, warnings);
    if (!l) {
        delete doc;
        return nullptr;
    }
    doc->replaceState(size, {doc->layerPtr(0), l}, 1);
    doc->setUntitledName(QFileInfo(path).completeBaseName());
    doc->undoStack()->clear();
    return doc;
}

void Layer3D::press(QPointF pos, Qt::KeyboardModifiers modifiers)
{
    Layer* l = layer();
    if (!l)
        return;
    if (brushMode() && !m_boxDrag) {
        brushPress(pos, modifiers);
        return;
    }
    m_dragging = true;
    m_moved = false;
    m_start = pos;
    m_before = l->props;
    m_view = l->props.scene3d->view;
}

void Layer3D::move(QPointF pos, Qt::KeyboardModifiers modifiers)
{
    Layer* l = layer();
    if (!m_dragging || !l || !m_before.scene3d)
        return;
    if (m_boxDrag) {
        boxMove(pos, modifiers);
        return;
    }
    if (m_brushDrag != BrushDrag::None) {
        brushMove(pos, modifiers);
        return;
    }
    const QPointF d = pos - m_start;
    Scene3D::View v = m_before.scene3d->view;
    const bool moving = (modifiers & Qt::ShiftModifier) || m_move->isChecked();
    const bool sizing = (modifiers & Qt::ControlModifier) || (m_size->isChecked() && !moving);
    // (Los grados por píxel, según el tamaño de la imagen: girar media vuelta es cruzarla.)
    const double perPixel = 180.0 / std::max(200, std::min(m_doc->size().width(), m_doc->size().height()));
    if (sizing) {
        v.scale = float(std::clamp(v.scale * std::exp(-d.y() * 0.004), 0.02, 50.0));
    } else if (moving) {
        v.offset += d;
    } else {
        v.yaw = float(std::fmod(v.yaw + d.x() * perPixel, 360.0));
        v.pitch = float(std::clamp(v.pitch + d.y() * perPixel, -180.0, 180.0));
    }
    if (v == m_view)
        return;
    m_view = v;
    m_moved = true;
    // Mientras se arrastra, sin suavizar (más rápido); al soltar se dibuja bien.
    Scene3D::Scene preview = *m_before.scene3d;
    preview.view = v;
    l->image = Scene3D::render(preview, m_doc->size(), true);
    m_doc->notifyPixelsChanged(l, m_doc->rect());
}

void Layer3D::release()
{
    if (!m_dragging)
        return;
    m_dragging = false;
    if (m_brushDrag != BrushDrag::None) {
        brushRelease();
        return;
    }
    const bool box = std::exchange(m_boxDrag, false);
    const TransformBox::Mode mode = m_boxMode;
    m_box.end();
    Layer* l = layer();
    if (!l || !m_moved || l->props.scene3d != m_before.scene3d)
        return;
    const bool moving = box ? mode == TransformBox::Mode::Translate : m_move->isChecked();
    const bool sizing = box ? mode == TransformBox::Mode::Scale : m_size->isChecked();
    apply(m_view, m_before.scene3d->texture, moving ? tr("Mover el modelo 3D") : sizing ? tr("Tamaño del modelo 3D") : tr("Girar el modelo 3D"));
}

QRectF Layer3D::modelBounds()
{
    Layer* l = layer();
    if (!l)
        return {};
    if (l->image.cacheKey() != m_boundsKey) {
        m_boundsKey = l->image.cacheKey();
        const QImage img = l->image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
        for (int y = 0; y < img.height(); ++y) {
            const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                if (qAlpha(row[x]) == 0)
                    continue;
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = y;
            }
        }
        m_bounds = x1 < 0 ? QRectF() : QRectF(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    }
    return m_bounds;
}

bool Layer3D::boxPress(QPointF pos, QPointF viewPos, const QTransform& imageToView, bool right)
{
    const QRectF bounds = modelBounds();
    if (!layer() || bounds.isEmpty())
        return false;
    // (Conserva el punto de giro movido mientras el modelo no cambie.)
    m_box.set(bounds, QTransform());
    int handle = -1;
    const TransformBox::Mode mode = m_box.hit(viewPos, imageToView, right, &handle);
    if (mode == TransformBox::Mode::ResetPivot) {
        m_box.resetPivot();
        return false;
    }
    if (mode == TransformBox::Mode::None)
        return false;
    press(pos, {});
    m_boxDrag = true;
    m_boxMode = mode;
    m_box.begin(mode, handle, pos);
    return true;
}

void Layer3D::boxMove(QPointF pos, Qt::KeyboardModifiers modifiers)
{
    Layer* l = layer();
    // El tamaño, siempre proporcional (el modelo no se estira).
    if (m_boxMode == TransformBox::Mode::Scale)
        modifiers |= Qt::ShiftModifier;
    const QTransform m = m_box.update(pos, modifiers);
    if (m_boxMode == TransformBox::Mode::Pivot)
        return;
    // Lo que hace el cuadro con la imagen es mover, girar y escalar alrededor de un punto: el
    // centro del modelo va donde lo lleva y el giro y la escala son los de la vista.
    const double det = m.m11() * m.m22() - m.m12() * m.m21();
    if (det <= 1e-9)
        return;
    Scene3D::View v = m_before.scene3d->view;
    const QPointF center(m_doc->size().width() / 2.0, m_doc->size().height() / 2.0);
    v.offset = m.map(center + v.offset) - center;
    v.scale = float(std::clamp(v.scale * std::sqrt(det), 0.02, 50.0));
    v.roll = float(std::remainder(v.roll - qRadiansToDegrees(std::atan2(m.m12(), m.m11())), 360.0));
    if (v == m_view)
        return;
    m_view = v;
    m_moved = true;
    Scene3D::Scene preview = *m_before.scene3d;
    preview.view = v;
    l->image = Scene3D::render(preview, m_doc->size(), true);
    m_doc->notifyPixelsChanged(l, m_doc->rect());
}

QCursor Layer3D::boxCursor(QPointF viewPos, const QTransform& imageToView)
{
    const QRectF bounds = modelBounds();
    if (bounds.isEmpty())
        return Qt::ArrowCursor;
    m_box.set(bounds, QTransform());
    int handle = -1;
    const TransformBox::Mode mode = m_box.hit(viewPos, imageToView, false, &handle);
    const QPointF c = imageToView.map(m_box.pivot());
    return transformCursor(mode, Qt::SizeAllCursor, std::atan2(c.y() - viewPos.y(), c.x() - viewPos.x()));
}

void Layer3D::paintBox(QPainter& p, const QTransform& imageToView)
{
    if (!m_boxDrag) {
        const QRectF bounds = modelBounds();
        if (bounds.isEmpty())
            return;
        m_box.set(bounds, QTransform());
    }
    m_box.draw(p, imageToView, m_boxDrag ? TransformBox::Outline : TransformBox::AllParts);
}

bool Layer3D::boxKey(QKeyEvent* e)
{
    Layer* l = layer();
    if (!l || m_dragging)
        return false;
    const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    QPointF d;
    switch (e->key()) {
    case Qt::Key_Left: d = QPointF(-step, 0); break;
    case Qt::Key_Right: d = QPointF(step, 0); break;
    case Qt::Key_Up: d = QPointF(0, -step); break;
    case Qt::Key_Down: d = QPointF(0, step); break;
    default: return false;
    }
    Scene3D::View v = l->props.scene3d->view;
    v.offset += d;
    apply(v, l->props.scene3d->texture, tr("Mover el modelo 3D"));
    return true;
}

void Layer3D::chooseTexture()
{
    Layer* l = layer();
    if (!l)
        return;
    const QString path = QFileDialog::getOpenFileName(m_window, tr("Textura del modelo 3D"), QString(), ImageIO::openFilter());
    if (path.isEmpty())
        return;
    QString error;
    QImage img;
    if (Document* d = ImageIO::load(path, &error)) {
        img = d->flattened();
        delete d;
    }
    if (img.isNull()) {
        QMessageBox::critical(m_window, tr("Textura del modelo 3D"), tr("No se pudo abrir «%1»:\n%2").arg(QFileInfo(path).fileName(), error));
        return;
    }
    if (img.width() > 4096 || img.height() > 4096)
        img = img.scaled(4096, 4096, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(kLayerFormat);
    if (Layer* again = layer())
        apply(again->props.scene3d->view, img, tr("Textura del modelo 3D"));
}

void Layer3D::lighting()
{
    Layer* l = layer();
    if (!l)
        return;
    const LayerProps before = l->props;
    Scene3D::View v = before.scene3d->view;
    const Scene3D::View defaults;
    // Como el diálogo de un efecto: cada valor con su barra, su número y su botón de restablecer, y
    // sin oscurecer la ventana (es una vista previa en el lienzo).
    QDialog dlg(m_window);
    dlg.setWindowTitle(tr("Iluminación del modelo 3D"));
    auto* column = new QVBoxLayout(&dlg);
    column->setSpacing(4);
    QList<std::function<void()>> resets;
    auto row = [&](const QString& label, int min, int max, int value, int fallback, const QString& suffix) {
        column->addWidget(new QLabel(label, &dlg));
        auto* line = new QHBoxLayout;
        auto* slider = new QSlider(Qt::Horizontal, &dlg);
        slider->setRange(min, max);
        slider->setValue(value);
        slider->setMinimumWidth(240);
        auto* spin = new QSpinBox(&dlg);
        spin->setRange(min, max);
        spin->setValue(value);
        spin->setSuffix(suffix);
        auto* reset = new QToolButton(&dlg);
        reset->setIcon(Icons::theme({"edit-reset", "edit-undo", "view-refresh"}));
        reset->setToolTip(tr("Restablecer"));
        reset->setAutoRaise(true);
        connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        connect(reset, &QToolButton::clicked, slider, [slider, fallback] { slider->setValue(fallback); });
        resets << [slider, fallback] { slider->setValue(fallback); };
        line->addWidget(slider, 1);
        line->addWidget(spin);
        line->addWidget(reset);
        column->addLayout(line);
        return slider;
    };
    QSlider* yaw = row(tr("Dirección de la luz (horizontal):"), -180, 180, int(std::lround(v.lightYaw)),
                       int(std::lround(defaults.lightYaw)), QStringLiteral("°"));
    QSlider* pitch = row(tr("Dirección de la luz (vertical):"), -90, 90, int(std::lround(v.lightPitch)),
                         int(std::lround(defaults.lightPitch)), QStringLiteral("°"));
    QSlider* intensity = row(tr("Intensidad:"), 0, 200, int(std::lround(v.lightIntensity * 100)),
                             int(std::lround(defaults.lightIntensity * 100)), QStringLiteral(" %"));
    QSlider* ambient = row(tr("Luz ambiente:"), 0, 100, int(std::lround(v.ambient * 100)), int(std::lround(defaults.ambient * 100)),
                           QStringLiteral(" %"));
    auto* colorLine = new QHBoxLayout;
    colorLine->addWidget(new QLabel(tr("Color de la luz:"), &dlg));
    auto* color = new ColorButton(&dlg);
    color->setColor(v.lightColor);
    colorLine->addWidget(color);
    colorLine->addStretch(1);
    column->addLayout(colorLine);
    auto* perspective = new QCheckBox(tr("Perspectiva (lo lejano se ve más pequeño)"), &dlg);
    perspective->setChecked(v.perspective);
    auto* smooth = new QCheckBox(tr("Texturas suavizadas"), &dlg);
    smooth->setChecked(v.smooth);
    column->addWidget(perspective);
    column->addWidget(smooth);
    column->addSpacing(6);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dlg);
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    // Vista previa en el lienzo mientras se mueve.
    auto preview = [&] {
        v.lightYaw = float(yaw->value());
        v.lightPitch = float(pitch->value());
        v.lightIntensity = intensity->value() / 100.0f;
        v.ambient = ambient->value() / 100.0f;
        v.lightColor = color->color();
        v.perspective = perspective->isChecked();
        v.smooth = smooth->isChecked();
        if (Layer* now = layer()) {
            Scene3D::Scene s = *before.scene3d;
            s.view = v;
            now->image = Scene3D::render(s, m_doc->size(), true);
            m_doc->notifyPixelsChanged(now, m_doc->rect());
        }
    };
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dlg, [&] {
        for (const auto& reset : std::as_const(resets))
            reset();
        color->setColor(defaults.lightColor);
        perspective->setChecked(defaults.perspective);
        smooth->setChecked(defaults.smooth);
        preview();
    });
    for (QSlider* s : {yaw, pitch, intensity, ambient})
        connect(s, &QSlider::valueChanged, &dlg, preview);
    connect(perspective, &QCheckBox::toggled, &dlg, preview);
    connect(smooth, &QCheckBox::toggled, &dlg, preview);
    connect(color, &ColorButton::colorChanged, &dlg, preview);
    const bool ok = execWithoutDimming(dlg) == QDialog::Accepted;
    Layer* now = layer();
    if (!now || now->props.scene3d != before.scene3d)
        return;
    // Lo de antes otra vez (la vista previa no entra en el historial) y, si se aceptó, el cambio.
    now->image = Scene3D::render(*before.scene3d, m_doc->size());
    m_doc->notifyPixelsChanged(now, m_doc->rect());
    if (ok)
        apply(v, before.scene3d->texture, tr("Iluminación del modelo 3D"));
}

void Layer3D::rasterize()
{
    Layer* l = layer();
    if (!l)
        return;
    const LayerProps before = l->props;
    LayerProps after = before;
    after.scene3d.reset();
    m_push(new LayerPropsCommand(m_doc, m_doc->activeIndex(), before, after, tr("Renderizar como imagen")),
           QStringLiteral("layer-properties"));
}

void Layer3D::addEmptyLayer(Document* doc)
{
    if (!doc)
        return;
    auto scene = std::make_shared<Scene3D::Scene>();
    scene->model = Scene3D::emptyModel();
    auto l = std::make_shared<Layer>(doc->nextLayerName(), doc->size());
    l->props.scene3d = scene;
    l->image = Scene3D::render(*scene, doc->size());
    m_push(new InsertLayerCommand(doc, doc->activeIndex() + 1, l, tr("Agregar nueva capa 3D")), QStringLiteral("layer-new"));
}

// --- Pincel 3D ----------------------------------------------------------------------------------

namespace {

// Lo cerca (en la vista) que hay que hacer clic de un nodo para agarrarlo, o de un trazo para elegirlo.
constexpr qreal kNodeReach = 8.0;

// Douglas-Peucker: los puntos que hacen falta para seguir lo dibujado con 'tolerance' píxeles.
void simplifyRange(const std::vector<QPointF>& pts, size_t a, size_t b, qreal tolerance, std::vector<bool>& keep)
{
    if (b <= a + 1)
        return;
    const QPointF d = pts[b] - pts[a];
    const qreal len = std::hypot(d.x(), d.y());
    qreal worst = -1;
    size_t at = a;
    for (size_t i = a + 1; i < b; ++i) {
        const QPointF p = pts[i] - pts[a];
        const qreal dist = len > 1e-9 ? std::abs(p.x() * d.y() - p.y() * d.x()) / len : std::hypot(p.x(), p.y());
        if (dist > worst) {
            worst = dist;
            at = i;
        }
    }
    if (worst <= tolerance)
        return;
    keep[at] = true;
    simplifyRange(pts, a, at, tolerance, keep);
    simplifyRange(pts, at, b, tolerance, keep);
}

qreal segmentDistance(QPointF p, QPointF a, QPointF b)
{
    const QPointF d = b - a;
    const qreal len2 = d.x() * d.x() + d.y() * d.y();
    const qreal t = len2 > 0 ? std::clamp(((p.x() - a.x()) * d.x() + (p.y() - a.y()) * d.y()) / len2, 0.0, 1.0) : 0.0;
    const QPointF q = a + d * t - p;
    return std::hypot(q.x(), q.y());
}

} // namespace

bool Layer3D::brushMode() const
{
    return m_brushAvailable && m_brushTool && m_brush->isChecked() && active();
}

void Layer3D::setBrushAvailable(bool on)
{
    if (on == m_brushAvailable)
        return;
    m_brushAvailable = on;
    m_brush->setVisible(on);
    // Con el pincel instalado, arrastrar en una capa 3D dibuja (girar sigue en la barra).
    if (on) {
        m_brush->setChecked(true);
    } else {
        if (m_brush->isChecked())
            m_rotate->setChecked(true);
        select(-1);
    }
    syncBrushPanel();
    emit stateChanged();
}

void Layer3D::setBrushTool(bool on)
{
    if (on == m_brushTool)
        return;
    m_brushTool = on;
    // Con otra herramienta: sin trazo elegido ni nodos a la vista.
    if (!on)
        select(-1);
    syncBrushPanel();
    emit overlayChanged();
    emit stateChanged();
}

void Layer3D::chooseBrush()
{
    if (!m_brushAvailable || m_brush->isChecked())
        return;
    m_brush->setChecked(true);
    emit stateChanged();
}

void Layer3D::syncBrushPanel()
{
    const bool want = m_brushAvailable && m_brushTool && active();
    if (want == m_panelShown)
        return;
    m_panelShown = want;
    emit brushPanelWanted(want);
}

QWidget* Layer3D::brushPanel()
{
    if (m_panel)
        return m_panel;
    m_panel = new QWidget;
    auto* column = new QVBoxLayout(m_panel);
    column->setContentsMargins(8, 6, 8, 8);
    column->setSpacing(4);
    auto* draw = new QToolButton(m_panel);
    draw->setDefaultAction(m_brush);
    draw->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    draw->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    column->addWidget(draw);
    auto* form = new QFormLayout;
    form->setContentsMargins(0, 4, 0, 0);
    const Scene3D::Stroke defaults;
    m_color = new ColorButton(m_panel);
    m_color->setColor(defaults.color);
    m_color->setToolTip(tr("El color del trazo."));
    form->addRow(tr("Color:"), m_color);
    auto slider = [this](int min, int max, int value, const QString& tip) {
        auto* s = new QSlider(Qt::Horizontal, m_panel);
        s->setRange(min, max);
        s->setValue(value);
        s->setToolTip(tip);
        s->setMinimumWidth(130);
        return s;
    };
    m_thickness = slider(1, 200, int(std::lround(defaults.thickness * 1000)), tr("El grosor del trazo."));
    form->addRow(tr("Grosor:"), m_thickness);
    m_style = new QComboBox(m_panel);
    m_style->addItems({tr("Tubo"), tr("Cinta"), tr("Cuadrado"), tr("Estrella")});
    m_style->setToolTip(tr("La forma del trazo por dentro: redonda, plana, cuadrada o de estrella."));
    form->addRow(tr("Estilo:"), m_style);
    m_finish = new QComboBox(m_panel);
    m_finish->addItems({tr("Mate"), tr("Brillante"), tr("Metálico")});
    m_finish->setCurrentIndex(int(defaults.finish));
    form->addRow(tr("Acabado:"), m_finish);
    m_taper = slider(0, 100, 0, tr("Lo finas que acaban las puntas del trazo."));
    form->addRow(tr("Puntas finas:"), m_taper);
    m_depth = slider(-100, 100, 0,
                     tr("A qué profundidad se dibujan los trazos nuevos: 0 es el centro de la escena; más, más cerca; menos, más lejos."));
    form->addRow(tr("Profundidad:"), m_depth);
    column->addLayout(form);
    m_smooth = new QCheckBox(tr("Curva suave entre los nodos"), m_panel);
    m_smooth->setChecked(defaults.smooth);
    column->addWidget(m_smooth);
    m_selectedLabel = new QLabel(m_panel);
    m_selectedLabel->setWordWrap(true);
    m_selectedLabel->setStyleSheet(QStringLiteral("color: palette(placeholder-text);"));
    column->addWidget(m_selectedLabel);
    auto* buttons = new QHBoxLayout;
    m_deleteStroke = new QPushButton(tr("Eliminar el trazo"), m_panel);
    m_deleteAll = new QPushButton(tr("Eliminar todos"), m_panel);
    buttons->addWidget(m_deleteStroke);
    buttons->addWidget(m_deleteAll);
    column->addLayout(buttons);
    column->addStretch(1);
    connect(m_color, &ColorButton::colorChanged, this, [this] { brushControlsChanged(); });
    for (QSlider* s : {m_thickness, m_taper}) {
        connect(s, &QSlider::valueChanged, this, [this, s] {
            if (!s->isSliderDown())
                brushControlsChanged();
        });
        connect(s, &QSlider::sliderReleased, this, [this] { brushControlsChanged(); });
    }
    for (QComboBox* c : {m_style, m_finish})
        connect(c, &QComboBox::currentIndexChanged, this, [this] { brushControlsChanged(); });
    connect(m_smooth, &QCheckBox::toggled, this, [this] { brushControlsChanged(); });
    connect(m_deleteStroke, &QPushButton::clicked, this, [this] {
        Layer* l = layer();
        if (!l || m_selected < 0 || m_selected >= int(l->props.scene3d->strokes.size()))
            return;
        std::vector<Scene3D::Stroke> strokes = l->props.scene3d->strokes;
        strokes.erase(strokes.begin() + m_selected);
        select(-1);
        applyStrokes(strokes, tr("Eliminar un trazo 3D"));
    });
    connect(m_deleteAll, &QPushButton::clicked, this, [this] {
        Layer* l = layer();
        if (!l || l->props.scene3d->strokes.empty())
            return;
        select(-1);
        applyStrokes({}, tr("Eliminar los trazos 3D"));
    });
    syncBrushControls();
    return m_panel;
}

Scene3D::Stroke Layer3D::brushStyle() const
{
    Scene3D::Stroke s;
    if (!m_panel)
        return s;
    s.color = m_color->color();
    s.thickness = m_thickness->value() / 1000.0f;
    s.style = Scene3D::Stroke::Style(m_style->currentIndex());
    s.finish = Scene3D::Stroke::Finish(m_finish->currentIndex());
    s.taper = m_taper->value() / 100.0f;
    s.smooth = m_smooth->isChecked();
    return s;
}

void Layer3D::syncBrushControls()
{
    Layer* l = layer();
    const int count = l ? int(l->props.scene3d->strokes.size()) : 0;
    const bool chosen = l && m_selected >= 0 && m_selected < count;
    if (chosen != m_hintChosen) {
        m_hintChosen = chosen;
        emit hintChanged();
    }
    if (!m_panel)
        return;
    m_deleteStroke->setEnabled(chosen);
    m_deleteAll->setEnabled(count > 0);
    m_selectedLabel->setText(chosen ? tr("Trazo elegido (%n nodos): lo que cambies aquí se le aplica.", nullptr,
                                         int(l->props.scene3d->strokes[size_t(m_selected)].nodes.size()))
                                    : tr("Sin trazo elegido: lo de aquí es para el próximo que dibujes."));
}

void Layer3D::brushControlsChanged()
{
    if (m_syncing)
        return;
    Layer* l = layer();
    if (!l || m_selected < 0 || m_selected >= int(l->props.scene3d->strokes.size()))
        return;
    std::vector<Scene3D::Stroke> strokes = l->props.scene3d->strokes;
    Scene3D::Stroke& s = strokes[size_t(m_selected)];
    const Scene3D::Stroke style = brushStyle();
    s.color = style.color;
    s.thickness = style.thickness;
    s.style = style.style;
    s.finish = style.finish;
    s.taper = style.taper;
    s.smooth = style.smooth;
    if (s == l->props.scene3d->strokes[size_t(m_selected)])
        return;
    applyStrokes(strokes, tr("Cambiar el trazo 3D"));
}

void Layer3D::select(int stroke)
{
    Layer* l = layer();
    if (!l || stroke >= int(l->props.scene3d->strokes.size()))
        stroke = -1;
    m_selected = stroke;
    m_selectedIn = stroke >= 0 ? l->props.scene3d : nullptr;
    // Lo de la ventana, el del trazo elegido.
    if (stroke >= 0 && m_panel) {
        const Scene3D::Stroke& s = l->props.scene3d->strokes[size_t(stroke)];
        m_syncing = true;
        m_color->setColor(s.color);
        m_thickness->setValue(int(std::lround(s.thickness * 1000)));
        m_style->setCurrentIndex(int(s.style));
        m_finish->setCurrentIndex(int(s.finish));
        m_taper->setValue(int(std::lround(s.taper * 100)));
        m_smooth->setChecked(s.smooth);
        m_syncing = false;
    }
    syncBrushControls();
    emit overlayChanged();
}

void Layer3D::applyStrokes(const std::vector<Scene3D::Stroke>& strokes, const QString& text)
{
    Layer* l = layer();
    if (!l)
        return;
    const LayerProps before = l->props;
    auto scene = std::make_shared<Scene3D::Scene>(*before.scene3d);
    scene->strokes = strokes;
    LayerProps after = before;
    after.scene3d = scene;
    const int keep = m_selected;
    m_applying = true;
    m_push(new LayerPropsCommand(m_doc, m_doc->activeIndex(), before, after, text), QStringLiteral("draw-brush"));
    m_applying = false;
    if (keep >= 0 && keep < int(strokes.size()) && layer() && layer()->props.scene3d == scene) {
        m_selected = keep;
        m_selectedIn = scene;
    } else {
        m_selected = -1;
        m_selectedIn.reset();
    }
    syncBrushControls();
    emit overlayChanged();
}

Scene3D::Stroke Layer3D::strokeFrom(const std::vector<QPointF>& points, bool simplify) const
{
    Scene3D::Stroke s = brushStyle();
    Layer* l = layer();
    if (!l || points.empty())
        return s;
    std::vector<QPointF> use = points;
    if (simplify && points.size() > 2) {
        // (Unos 2,5 píxeles de la vista, con el zum que haya.)
        const qreal zoom = std::max(1e-3, std::hypot(m_imageToView.m11(), m_imageToView.m12()));
        std::vector<bool> keep(points.size(), false);
        keep.front() = keep.back() = true;
        simplifyRange(points, 0, points.size() - 1, std::max(0.5, 2.5 / zoom), keep);
        use.clear();
        for (size_t i = 0; i < points.size(); ++i)
            if (keep[i])
                use.push_back(points[i]);
    }
    const Scene3D::Scene& scene = *l->props.scene3d;
    const QSize size = m_doc->size();
    const float radius = scene.model ? scene.model->radius : 1.0f;
    const float depth = m_depth ? m_depth->value() / 100.0f * Scene3D::pixelsPerUnit(scene, size) * radius : 0.0f;
    for (const QPointF& p : use)
        s.nodes.push_back(Scene3D::unproject(scene, size, p, depth));
    return s;
}

int Layer3D::nodeAt(QPointF viewPos) const
{
    Layer* l = layer();
    if (!l || m_selected < 0 || m_selected >= int(l->props.scene3d->strokes.size()))
        return -1;
    const Scene3D::Scene& scene = *l->props.scene3d;
    int best = -1;
    qreal bestDist = kNodeReach;
    const std::vector<QVector3D>& nodes = scene.strokes[size_t(m_selected)].nodes;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const QPointF p = m_imageToView.map(Scene3D::project(scene, m_doc->size(), nodes[i]));
        const qreal d = std::hypot(p.x() - viewPos.x(), p.y() - viewPos.y());
        if (d <= bestDist) {
            bestDist = d;
            best = int(i);
        }
    }
    return best;
}

int Layer3D::strokeAt(QPointF viewPos) const
{
    Layer* l = layer();
    if (!l)
        return -1;
    const Scene3D::Scene& scene = *l->props.scene3d;
    const QSize size = m_doc->size();
    const qreal zoom = std::hypot(m_imageToView.m11(), m_imageToView.m12());
    const float radius = scene.model ? scene.model->radius : 1.0f;
    // (De arriba abajo: el último dibujado, delante.)
    for (int i = int(scene.strokes.size()) - 1; i >= 0; --i) {
        const Scene3D::Stroke& s = scene.strokes[size_t(i)];
        const qreal reach = std::max(kNodeReach, s.thickness * radius * Scene3D::pixelsPerUnit(scene, size) * zoom);
        QPointF last;
        for (size_t k = 0; k < s.nodes.size(); ++k) {
            const QPointF p = m_imageToView.map(Scene3D::project(scene, size, s.nodes[k]));
            if (segmentDistance(viewPos, k ? last : p, p) <= reach)
                return i;
            last = p;
        }
    }
    return -1;
}

void Layer3D::brushPress(QPointF pos, Qt::KeyboardModifiers modifiers)
{
    Layer* l = layer();
    if (!l)
        return;
    m_dragging = true;
    m_moved = false;
    m_start = pos;
    m_before = l->props;
    const QPointF view = m_imageToView.map(pos);
    const Scene3D::Scene& scene = *l->props.scene3d;
    if (m_selected >= 0 && m_selected < int(scene.strokes.size())) {
        const int node = nodeAt(view);
        if (node >= 0) {
            m_node = node;
            m_editing = scene.strokes;
            const QPointF at = Scene3D::project(scene, m_doc->size(), m_editing[size_t(m_selected)].nodes[size_t(node)], &m_nodeDepth);
            m_nodeGrab = at - pos;
            m_brushDrag = (modifiers & Qt::ShiftModifier) ? BrushDrag::Depth : BrushDrag::Node;
            return;
        }
        // Fuera de los puntos blancos: se suelta el trazo (como los vectores).
        select(-1);
        if (!(modifiers & Qt::ControlModifier)) {
            m_dragging = false;
            return;
        }
    }
    if (modifiers & Qt::ControlModifier) {
        select(strokeAt(view));
        m_dragging = false;
        return;
    }
    m_brushDrag = BrushDrag::Draw;
    m_points = {pos};
}

void Layer3D::brushMove(QPointF pos, Qt::KeyboardModifiers)
{
    Layer* l = layer();
    if (!l || !m_before.scene3d)
        return;
    const QSize size = m_doc->size();
    Scene3D::Scene preview = *m_before.scene3d;
    if (m_brushDrag == BrushDrag::Draw) {
        if (QLineF(m_points.back(), pos).length() < 1.5)
            return;
        m_points.push_back(pos);
        preview.strokes.push_back(strokeFrom(m_points, false));
    } else {
        if (m_selected < 0 || m_selected >= int(m_editing.size()))
            return;
        QVector3D& node = m_editing[size_t(m_selected)].nodes[size_t(m_node)];
        if (m_brushDrag == BrushDrag::Node) {
            node = Scene3D::unproject(*m_before.scene3d, size, pos + m_nodeGrab, m_nodeDepth);
        } else {
            // Con Mayús: hacia delante (arriba) o hacia atrás (abajo), en el mismo sitio de la pantalla.
            node = Scene3D::unproject(*m_before.scene3d, size, m_start + m_nodeGrab, m_nodeDepth - float(pos.y() - m_start.y()) * 1.5f);
        }
        preview.strokes = m_editing;
        emit overlayChanged();
    }
    m_moved = true;
    l->image = Scene3D::render(preview, size, true);
    m_doc->notifyPixelsChanged(l, m_doc->rect());
}

void Layer3D::brushRelease()
{
    const BrushDrag drag = std::exchange(m_brushDrag, BrushDrag::None);
    Layer* l = layer();
    if (!l || l->props.scene3d != m_before.scene3d) {
        m_points.clear();
        m_editing.clear();
        return;
    }
    if (drag == BrushDrag::Draw) {
        std::vector<Scene3D::Stroke> strokes = m_before.scene3d->strokes;
        strokes.push_back(strokeFrom(m_points, true));
        m_points.clear();
        applyStrokes(strokes, tr("Pincel 3D"));
        select(int(strokes.size()) - 1);
        return;
    }
    const std::vector<Scene3D::Stroke> edited = std::exchange(m_editing, {});
    if (m_moved)
        applyStrokes(edited, tr("Mover un nodo 3D"));
    else
        emit overlayChanged();
}

void Layer3D::paintOverlay(QPainter& p, const QTransform& imageToView)
{
    Layer* l = layer();
    if (!l || m_selected < 0)
        return;
    const bool dragging = m_brushDrag == BrushDrag::Node || m_brushDrag == BrushDrag::Depth;
    const std::vector<Scene3D::Stroke>& strokes = dragging ? m_editing : l->props.scene3d->strokes;
    if (m_selected >= int(strokes.size()))
        return;
    const Scene3D::Scene& scene = dragging && m_before.scene3d ? *m_before.scene3d : *l->props.scene3d;
    QPolygonF poly;
    for (const QVector3D& node : strokes[size_t(m_selected)].nodes)
        poly << imageToView.map(Scene3D::project(scene, m_doc->size(), node));
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0, 0, 0, 150), 1, Qt::DashLine));
    p.drawPolyline(poly);
    for (int i = 0; i < poly.size(); ++i) {
        const bool held = dragging && i == m_node;
        p.setPen(QPen(QColor(20, 20, 20), 1.3));
        p.setBrush(held ? QColor(0x3d, 0x8b, 0xfd) : QColor(Qt::white));
        p.drawEllipse(poly[i], 4.5, 4.5);
    }
}

QCursor Layer3D::cursorAt(QPointF viewPos, const QTransform& imageToView)
{
    if (!brushMode())
        return Qt::ArrowCursor;
    m_imageToView = imageToView;
    if (m_selected >= 0 && nodeAt(viewPos) >= 0)
        return Qt::SizeAllCursor;
    return Qt::CrossCursor;
}

bool Layer3D::brushKey(QKeyEvent* e)
{
    if (m_selected < 0 || !layer())
        return false;
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        std::vector<Scene3D::Stroke> strokes = layer()->props.scene3d->strokes;
        if (m_selected < int(strokes.size())) {
            strokes.erase(strokes.begin() + m_selected);
            select(-1);
            applyStrokes(strokes, tr("Eliminar un trazo 3D"));
        }
        return true;
    }
    if (e->key() == Qt::Key_Escape) {
        select(-1);
        return true;
    }
    return false;
}

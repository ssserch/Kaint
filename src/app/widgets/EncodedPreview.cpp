#include "app/widgets/EncodedPreview.h"

#include "app/Icons.h"
#include "core/ImageIO.h"
#include "core/Parallel.h"
#include "core/Raster.h"

#include <QApplication>
#include <QBuffer>
#include <QPointer>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QMouseEvent>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>


namespace {
constexpr QSize kFitBox(340, 260);

// La paleta de un BMP de 8 bits o menos, en el orden del archivo.
QList<QRgb> bmpPalette(const QByteArray& data)
{
    QList<QRgb> colors;
    if (data.size() < 54 || data[0] != 'B' || data[1] != 'M')
        return colors;
    auto u32 = [&](int at) { return quint32(uchar(data[at])) | quint32(uchar(data[at + 1])) << 8 | quint32(uchar(data[at + 2])) << 16
                                    | quint32(uchar(data[at + 3])) << 24; };
    const quint32 dib = u32(14);
    const int bits = uchar(data[28]) | uchar(data[29]) << 8;
    if (bits > 8 || dib < 40)
        return colors;
    quint32 count = u32(46);
    if (count == 0 || count > (1u << bits))
        count = 1u << bits;
    const qsizetype at = 14 + dib;
    for (quint32 i = 0; i < count && at + qsizetype(i) * 4 + 4 <= data.size(); ++i) {
        const qsizetype p = at + qsizetype(i) * 4;
        colors << qRgb(uchar(data[p + 2]), uchar(data[p + 1]), uchar(data[p]));
    }
    return colors;
}
}

EncodedPreview::EncodedPreview(const QString& path, QWidget* parent)
    : QWidget(parent)
    , m_path(path)
{
    m_image = new QLabel(this);
    m_image->setAlignment(Qt::AlignCenter);
    m_image->installEventFilter(this);
    auto* scroll = new QScrollArea(this);
    scroll->setWidget(m_image);
    scroll->setWidgetResizable(true);
    scroll->setMinimumSize(360, 280);
    m_zoom = new QComboBox(this);
    m_zoom->addItem(tr("Ajustar"), 0);
    for (int z : {100, 200, 400})
        m_zoom->addItem(QStringLiteral("%1 %").arg(z), z);
    connect(m_zoom, &QComboBox::currentIndexChanged, this, [this] { showFrame(m_index); });

    // Reproducir el GIF (con sus duraciones y repeticiones).
    m_play = new QToolButton(this);
    m_play->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_play->setAutoRaise(true);
    m_play->setEnabled(false);
    m_frameLabel = new QLabel(this);
    m_playTimer.setSingleShot(true);
    connect(&m_playTimer, &QTimer::timeout, this, &EncodedPreview::nextFrame);
    connect(m_play, &QToolButton::clicked, this, [this] { setPlaying(!isPlaying()); });
    setPlaying(false);

    auto* zoomRow = new QHBoxLayout;
    zoomRow->addWidget(new QLabel(tr("Vista previa:"), this));
    zoomRow->addStretch();
    zoomRow->addWidget(m_zoom);
    auto* playRow = new QHBoxLayout;
    playRow->addWidget(m_play);
    playRow->addWidget(m_frameLabel);
    playRow->addStretch();
    const bool animation = ImageIO::isAnimation(path);
    m_play->setVisible(animation);
    m_frameLabel->setVisible(animation);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(zoomRow);
    layout->addWidget(scroll, 1);
    layout->addLayout(playRow);

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &EncodedPreview::start);
}

EncodedPreview::~EncodedPreview()
{
    m_playTimer.stop();
    ++m_generation;
    // Lo que se esté codificando termina solo (todo lo que usa son copias): antes se esperaba aquí y,
    // con un formato lento (AVIF, JPEG XL...) o una animación larga, la ventana se quedaba colgada al
    // cerrarla o al pulsar Aceptar.
    if (m_thread.joinable())
        m_thread.detach();
}

void EncodedPreview::request(Encoder encoder, int loops)
{
    m_encoder = std::move(encoder);
    m_loops = loops;
    emit statusChanged(tr("Tamaño del archivo: calculando…"));
    m_pending = true;
    // Hasta que la ventana se ve, no se codifica (antes empezaba mientras se abría y la trababa).
    if (m_shown)
        m_debounce.start(120);
}

void EncodedPreview::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (m_shown)
        return;
    m_shown = true;
    if (m_pending)
        m_debounce.start(160);
}

void EncodedPreview::start()
{
    if (m_running || !m_pending || !m_encoder)
        return;
    if (m_thread.joinable())
        m_thread.join();
    m_pending = false;
    m_running = true;
    const int generation = ++m_generation;
    m_thread = std::thread([self = QPointer<EncodedPreview>(this), generation, encoder = m_encoder, path = m_path] {
        // Con menos prioridad que la interfaz (también en Windows): la ventana sigue fluida mientras
        // se codifica.
        parallel::enterBackground();
        QString error;
        QByteArray data = encoder(&error);
        // Se vuelve a leer lo codificado: así la vista previa es exactamente el archivo.
        QList<Gif::Frame> frames;
        if (!data.isEmpty() && ImageIO::isAnimation(path)) {
            frames = Gif::decode(data).frames;
        } else if (!data.isEmpty() && ImageIO::isIcon(path)) {
            QBuffer buffer(&data);
            QImageReader reader(&buffer, "ico");
            QImage largest;
            for (int i = 0; i < std::max(1, reader.imageCount()); ++i) {
                if (i > 0 && !reader.jumpToImage(i))
                    break;
                const QImage img = reader.read();
                if (img.width() > largest.width())
                    largest = img;
            }
            if (!largest.isNull())
                frames << Gif::Frame{largest, 100};
        } else if (!data.isEmpty()) {
            // Con los lectores de Kaint para TGA, DDS y QOI (Qt no siempre puede).
            const QImage decoded = ImageIO::decode(data, path);
            if (!decoded.isNull())
                frames << Gif::Frame{decoded, 100};
        }
        const qint64 bytes = data.size();
        const QList<QRgb> palette = bmpPalette(data);
        QList<QImage> fits;
        for (const Gif::Frame& f : std::as_const(frames)) {
            const QSize box = f.image.size().scaled(kFitBox, Qt::KeepAspectRatio).boundedTo(f.image.size()).expandedTo(QSize(1, 1));
            fits << (box == f.image.size() ? f.image : f.image.scaled(box, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        }
        // (A través de la aplicación: la vista previa puede haberse cerrado mientras tanto.)
        QMetaObject::invokeMethod(
            qApp,
            [self, frames, fits, bytes, error, generation, palette] {
                if (self)
                    self->onEncoded(frames, fits, bytes, error, generation, palette);
            },
            Qt::QueuedConnection);
    });
}

void EncodedPreview::onEncoded(const QList<Gif::Frame>& frames, const QList<QImage>& fits, qint64 bytes, const QString& error,
                               int generation, const QList<QRgb>& palette)
{
    if (generation != m_generation)
        return;
    m_running = false;
    if (m_thread.joinable())
        m_thread.join();
    m_frames = frames;
    m_fits = fits;
    m_palette = palette;
    emit statusChanged(error.isEmpty() ? tr("Tamaño del archivo: %1").arg(QLocale().formattedDataSize(bytes))
                                       : tr("No se pudo codificar: %1").arg(error));
    m_index = std::clamp(m_index, 0, std::max(0, int(m_frames.size()) - 1));
    m_play->setEnabled(m_frames.size() > 1);
    if (m_frames.size() < 2)
        setPlaying(false);
    showFrame(m_index);
    emit encoded();
    if (m_pending && !m_debounce.isActive())
        start();
}

void EncodedPreview::setPicking(bool on)
{
    m_picking = on;
    m_image->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
}

bool EncodedPreview::eventFilter(QObject* watched, QEvent* e)
{
    // Cuentagotas: el píxel de lo guardado bajo el clic.
    if (watched == m_image && m_picking && e->type() == QEvent::MouseButtonPress && m_index >= 0 && m_index < m_frames.size()) {
        const auto* me = static_cast<QMouseEvent*>(e);
        const QPixmap pm = m_image->pixmap();
        const QImage& image = m_frames[m_index].image;
        if (pm.isNull() || image.isNull())
            return true;
        const QSize shown = pm.deviceIndependentSize().toSize();
        const QPoint origin((m_image->width() - shown.width()) / 2, (m_image->height() - shown.height()) / 2);
        const QPoint at = me->position().toPoint() - origin;
        if (at.x() < 0 || at.y() < 0 || at.x() >= shown.width() || at.y() >= shown.height())
            return true;
        const int x = std::clamp(at.x() * image.width() / std::max(1, shown.width()), 0, image.width() - 1);
        const int y = std::clamp(at.y() * image.height() / std::max(1, shown.height()), 0, image.height() - 1);
        if (onPick)
            onPick(image.pixel(x, y));
        return true;
    }
    return QWidget::eventFilter(watched, e);
}

void EncodedPreview::showFrame(int index)
{
    m_frameLabel->setText(m_frames.size() > 1 ? tr("Fotograma %1 de %2").arg(index + 1).arg(m_frames.size()) : QString());
    if (index < 0 || index >= m_frames.size())
        return;
    m_index = index;
    const int zoom = m_zoom->currentData().toInt();
    // «Ajustar»: la ya reducida en segundo plano.
    const QImage& image = zoom == 0 && index < m_fits.size() ? m_fits[index] : m_frames[index].image;
    QSize s = image.size();
    if (zoom == 0)
        s = s.scaled(kFitBox, Qt::KeepAspectRatio).boundedTo(image.size()).expandedTo(QSize(1, 1));
    else
        s = s * zoom / 100;
    QPixmap pm(s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.fillRect(pm.rect(), QBrush(Raster::checkerboard(8)));
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom == 0);
    p.drawImage(pm.rect(), image);
    p.end();
    m_image->setPixmap(pm);
}

void EncodedPreview::setPlaying(bool playing)
{
    if (playing && m_frames.size() > 1) {
        // Las repeticiones del archivo: sin fin, una vez o tantas más.
        m_playsLeft = m_loops == 0 ? -1 : (m_loops < 0 ? 1 : m_loops + 1);
        if (m_index >= m_frames.size() - 1)
            showFrame(0);
        m_playTimer.start(std::max(Gif::kMinDelayMs, m_frames[m_index].delayMs));
    } else {
        m_playTimer.stop();
    }
    const bool on = isPlaying();
    m_play->setIcon(Icons::theme({on ? "media-playback-pause" : "media-playback-start"}));
    m_play->setText(on ? tr("Pausa") : tr("Reproducir"));
}

void EncodedPreview::nextFrame()
{
    if (m_frames.size() < 2)
        return setPlaying(false);
    int next = m_index + 1;
    if (next >= m_frames.size()) {
        if (m_playsLeft > 0 && --m_playsLeft == 0)
            return setPlaying(false);
        next = 0;
    }
    showFrame(next);
    m_playTimer.start(std::max(Gif::kMinDelayMs, m_frames[next].delayMs));
}

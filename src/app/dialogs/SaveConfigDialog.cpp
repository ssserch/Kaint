#include "app/dialogs/SaveConfigDialog.h"

#include "app/Icons.h"
#include "app/Theme.h"
#include "app/dialogs/DialogButtons.h"
#include "app/widgets/BarSlider.h"
#include "app/widgets/PaletteGrid.h"
#include "app/widgets/UnitField.h"
#include "core/Raster.h"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

bool SaveConfigDialog::hasOptions(const QString& path)
{
    return ImageIO::supportsQuality(path) || ImageIO::hasBitDepth(path) || ImageIO::isAnimation(path)
           || ImageIO::isIcon(path);
}

SaveConfigDialog::SaveConfigDialog(const QImage& flattened, const QString& path, const ImageIO::SaveOptions& initial,
                                   QWidget* parent, const QList<Gif::Frame>& frames, const QList<ImageSource>& sources)
    : QDialog(parent)
    , m_image(flattened)
    , m_path(path)
    , m_frames(frames)
    , m_layerFrames(frames)
    , m_sources(sources.size() > 1 ? sources : QList<ImageSource>())
{
    for (int i = 0; i < m_sources.size(); ++i) {
        m_sourceOrder << i;
        m_sourceOn << true;
    }
    setWindowTitle(tr("Opciones de guardado: %1").arg(QFileInfo(path).suffix().toUpper()));
    setWindowIcon(Icons::theme({"document-save"}));

    auto* form = new QFormLayout;
    if (ImageIO::supportsQuality(path)) {
        m_quality = new BarSlider(1, 100, QString(), this);
        m_quality->setValue(initial.quality);
        connect(m_quality, &BarSlider::valueChanged, this, &SaveConfigDialog::schedule);
        form->addRow(tr("Calidad:"), m_quality);
    }
    if (ImageIO::hasBitDepth(path)) {
        m_depth = new QComboBox(this);
        const bool bmp = QFileInfo(path).suffix().compare(QLatin1String("bmp"), Qt::CaseInsensitive) == 0;
        m_depth->addItem(tr("Automática"), 0);
        // De más a menos bits. BMP: también 32 (con transparencia, como Paint.NET), 16 (sin
        // transparencia) y con paleta de 16, 4 y 2 colores.
        if (ImageIO::supportsAlpha(path) || bmp)
            m_depth->addItem(tr("32 bits"), 32);
        m_depth->addItem(tr("24 bits"), 24);
        if (bmp)
            m_depth->addItem(tr("16 bits"), 16);
        m_depth->addItem(tr("8 bits"), 8);
        if (bmp) {
            m_depth->addItem(tr("4 bits (16 colores)"), 4);
            m_depth->addItem(tr("2 bits (4 colores)"), 2);
            m_depth->addItem(tr("1 bit (2 colores)"), 1);
        }
        m_depth->setCurrentIndex(std::max(0, m_depth->findData(initial.bitDepth)));
        connect(m_depth, &QComboBox::currentIndexChanged, this, [this] {
            updateControls();
            schedule();
        });
        form->addRow(tr("Profundidad de bits:"), m_depth);
        m_quantization = new QComboBox(this);
        m_quantization->addItem(tr("Octree"), 1);
        m_quantization->addItem(tr("Corte a la mediana"), 0);
        m_quantization->setCurrentIndex(std::max(0, m_quantization->findData(initial.quantization)));
        connect(m_quantization, &QComboBox::currentIndexChanged, this, &SaveConfigDialog::schedule);
        form->addRow(tr("Algoritmo de cuantización:"), m_quantization);
        m_dither = new BarSlider(0, 8, QString(), this);
        m_dither->setValue(initial.dither);
        connect(m_dither, &BarSlider::valueChanged, this, &SaveConfigDialog::schedule);
        form->addRow(tr("Nivel de tramado:"), m_dither);
        if (ImageIO::supportsAlpha(path)) {
            m_threshold = new BarSlider(0, 255, QString(), this);
            m_threshold->setValue(initial.alphaThreshold);
            connect(m_threshold, &BarSlider::valueChanged, this, &SaveConfigDialog::schedule);
            form->addRow(tr("Umbral de transparencia:"), m_threshold);
            m_thresholdNote = new QLabel(tr("Los píxeles que tengan un valor del canal alfa menor que el umbral serán "
                                            "totalmente transparentes."),
                                         this);
            m_thresholdNote->setWordWrap(true);
            form->addRow(m_thresholdNote);
        }
        if (QFileInfo(path).suffix().compare(QLatin1String("bmp"), Qt::CaseInsensitive) == 0) {
            m_raw = new QComboBox(this);
            m_raw->addItem(tr("Con cabecera BMP"), false);
            m_raw->addItem(tr("Sin cabecera (RAW binario)"), true);
            m_raw->setToolTip(tr("Sin cabecera: solo los píxeles, de arriba abajo y sin relleno al final de las filas (con "
                                 "paleta, los índices de 1, 2, 4 u 8 bits juntos), para los programas de tiles y sprites."));
            m_raw->setCurrentIndex(initial.rawPixels ? 1 : 0);
            connect(m_raw, &QComboBox::currentIndexChanged, this, &SaveConfigDialog::schedule);
            form->addRow(tr("Archivo:"), m_raw);
            // La paleta del archivo: se ordena arrastrando y el cuentagotas elige el color transparente.
            m_paletteRow = new QWidget(this);
            auto* paletteLayout = new QVBoxLayout(m_paletteRow);
            paletteLayout->setContentsMargins(0, 0, 0, 0);
            m_paletteBar = new PaletteGrid(m_paletteRow);
            m_paletteBar->markFirst = true;
            m_paletteBar->setToolTip(tr("Arrastra un color sobre otro para cambiarlos de sitio en la paleta."));
            m_paletteBar->onSwapped = [this](int a, int b) {
                QList<QRgb> order = m_paletteBar->colors();
                order.swapItemsAt(a, b);
                m_paletteOrder = order;
                m_paletteBar->setColors(order);
                schedule();
            };
            m_pick = new QToolButton(m_paletteRow);
            m_pick->setIcon(Icons::theme({"color-picker", "gtk-color-picker"}));
            m_pick->setText(tr("Color transparente..."));
            m_pick->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            m_pick->setCheckable(true);
            m_pick->setToolTip(tr("Cuentagotas: haz clic en la vista previa en el color que es transparente; pasa al índice 0 "
                                  "de la paleta (el transparente de los tiles y sprites)."));
            auto* paletteTitle = new QLabel(tr("Paleta (arrastra para ordenar):"), m_paletteRow);
            paletteLayout->addWidget(paletteTitle);
            paletteLayout->addWidget(m_paletteBar);
            paletteLayout->addWidget(m_pick, 0, Qt::AlignLeft);
            form->addRow(m_paletteRow);
        }
    }
    m_paletteOrder = initial.paletteOrder;
    if (ImageIO::supportsInterlace(path)) {
        m_interlaced = new QCheckBox(tr("Entrelazado"), this);
        m_interlaced->setToolTip(tr("La imagen se ve entera a baja resolución mientras se carga (Adam7)."));
        m_interlaced->setChecked(initial.interlaced);
        connect(m_interlaced, &QCheckBox::toggled, this, &SaveConfigDialog::schedule);
        form->addRow(tr("Otras opciones:"), m_interlaced);
    }

    if (ImageIO::isAnimation(path)) {
        if (m_frames.size() > 1 || !m_sources.isEmpty()) {
            // Con varias imágenes abiertas, los fotogramas pueden ser las capas (lo de siempre) o
            // las imágenes que se elijan.
            if (!m_sources.isEmpty()) {
                m_frameSource = new QComboBox(this);
                m_frameSource->addItem(tr("Las capas de esta imagen"), 0);
                m_frameSource->setItemData(0, tr("Cada capa visible es un fotograma (la de abajo, el primero)."), Qt::ToolTipRole);
                m_frameSource->addItem(tr("Imágenes abiertas"), 1);
                m_frameSource->setItemData(1, tr("Cada imagen abierta que elijas es un fotograma, en el orden que quieras."),
                                           Qt::ToolTipRole);
                m_chooseImages = new QPushButton(Icons::theme({"view-list-icons", "image-x-generic"}), tr("Elegir imágenes…"), this);
                m_chooseImages->setToolTip(tr("Qué imágenes abiertas van en el GIF y en qué orden"));
                auto* sourceRow = new QWidget(this);
                auto* sourceLayout = new QHBoxLayout(sourceRow);
                sourceLayout->setContentsMargins(0, 0, 0, 0);
                sourceLayout->addWidget(m_frameSource, 1);
                sourceLayout->addWidget(m_chooseImages);
                form->addRow(tr("Fotogramas:"), sourceRow);
                connect(m_frameSource, &QComboBox::activated, this, [this](int i) {
                    const bool images = m_frameSource->itemData(i).toInt() == 1;
                    if (images && !m_fromImages && !chooseImages()) {
                        m_frameSource->setCurrentIndex(0);
                        return;
                    }
                    setFromImages(images);
                });
                connect(m_chooseImages, &QPushButton::clicked, this, [this] {
                    if (chooseImages())
                        setFromImages(true);
                });
            }
            m_animation = new QCheckBox(tr("Animación: cada capa visible es un fotograma"), this);
            m_animation->setToolTip(tr("La capa de abajo es el primer fotograma. La duración de cada uno va en el "
                                       "nombre de la capa, p. ej. «Fotograma 1 (100ms)» (Imagen > Animación)."));
            m_animation->setChecked(initial.animation);
            connect(m_animation, &QCheckBox::toggled, this, [this] {
                updateControls();
                schedule();
            });
            form->addRow(m_animation);
            m_delay = new QSpinBox(this);
            m_delay->setRange(Gif::kMinDelayMs, 60000);
            m_delay->setSingleStep(10);
            m_delay->setValue(initial.frameDelay);
            m_delay->setToolTip(tr("Para las capas que no indican su duración en el nombre"));
            connect(m_delay, &QSpinBox::valueChanged, this, &SaveConfigDialog::schedule);
            form->addRow(tr("Duración de los fotogramas:"), withUnit(m_delay, tr("ms")));
            m_loopForever = new QCheckBox(tr("Repetir sin fin"), this);
            m_loopForever->setChecked(initial.loops == 0);
            m_loops = new QSpinBox(this);
            m_loops->setRange(0, 65535);
            m_loops->setValue(std::max(0, initial.loops));
            connect(m_loopForever, &QCheckBox::toggled, this, [this] {
                updateControls();
                schedule();
            });
            connect(m_loops, &QSpinBox::valueChanged, this, &SaveConfigDialog::schedule);
            form->addRow(m_loopForever);
            form->addRow(tr("Repeticiones:"), withUnit(m_loops, tr("veces más"), tr("(0: una sola vez)")));
            // Las capas ocultas, como fotogramas solo si se pide.
            m_showHidden = initial.gifHiddenLayers;
            m_hiddenButton = new QPushButton(this);
            connect(m_hiddenButton, &QPushButton::clicked, this, [this] { setShowHidden(!m_showHidden); });
            form->addRow(m_hiddenButton);
            m_advanced = defaultAdvanced();
            m_advanced.quantization = initial.quantization;
            m_advanced.globalPalette = initial.gifGlobalPalette;
            m_advanced.stack = initial.gifStack;
            m_advanced.effects = initial.gifEffects;
            m_advancedButton = new QPushButton(Icons::theme({"configure", "settings-configure"}), tr("Configuración avanzada…"), this);
            m_advancedButton->setToolTip(tr("Fotogramas uno por uno (duración, omitir, copiar), paleta global, fundidos "
                                            "y fondo, como en ezgif."));
            connect(m_advancedButton, &QPushButton::clicked, this, &SaveConfigDialog::showAdvanced);
            form->addRow(m_advancedButton);
        }
        m_dither = new BarSlider(0, 8, QString(), this);
        m_dither->setValue(initial.dither);
        connect(m_dither, &BarSlider::valueChanged, this, &SaveConfigDialog::schedule);
        form->addRow(tr("Nivel de tramado:"), m_dither);
        m_threshold = new BarSlider(0, 255, QString(), this);
        m_threshold->setValue(initial.alphaThreshold);
        connect(m_threshold, &BarSlider::valueChanged, this, &SaveConfigDialog::schedule);
        form->addRow(tr("Umbral de transparencia:"), m_threshold);
    }
    if (ImageIO::isIcon(path)) {
        auto* sizes = new QWidget(this);
        auto* grid = new QGridLayout(sizes);
        grid->setContentsMargins(0, 0, 0, 0);
        int i = 0;
        for (int s : Ico::standardSizes()) {
            auto* check = new QCheckBox(QStringLiteral("%1 × %1").arg(s), sizes);
            check->setChecked(initial.icoSizes.contains(s));
            check->setProperty("kaintIcoSide", s);
            connect(check, &QCheckBox::toggled, this, &SaveConfigDialog::schedule);
            grid->addWidget(check, i / 2, i % 2);
            m_icoSizes << check;
            ++i;
        }
        form->addRow(tr("Tamaños:"), sizes);
    }

    m_size = new QLabel(this);
    m_previewPane = new EncodedPreview(path, this);
    connect(m_previewPane, &EncodedPreview::statusChanged, this, [this](const QString& text) {
        // Sin cabecera: el tamaño de los píxeles solos (la vista previa codifica el BMP entero).
        if (m_raw && m_raw->currentData().toBool() && m_previewPane->frameCount() > 0) {
            int depth = m_depth ? m_depth->currentData().toInt() : 0;
            if (depth == 0)
                depth = ImageIO::automaticBitDepth(m_image);
            const qint64 w = m_image.width(), h = m_image.height();
            const qint64 row = depth <= 8 ? (w * depth + 7) / 8 : w * (depth / 8);
            m_size->setText(tr("Tamaño del archivo: %1 (sin cabecera)").arg(QLocale().formattedDataSize(row * h)));
            return;
        }
        m_size->setText(text);
    });
    if (m_paletteBar) {
        connect(m_previewPane, &EncodedPreview::encoded, this, [this] { m_paletteBar->setColors(m_previewPane->palette()); });
        connect(m_pick, &QToolButton::toggled, m_previewPane, &EncodedPreview::setPicking);
        m_previewPane->onPick = [this](QRgb picked) {
            QList<QRgb> order = m_paletteBar->colors();
            int at = -1;
            for (int i = 0; i < order.size(); ++i)
                if ((order[i] & 0xffffffu) == (picked & 0xffffffu))
                    at = i;
            m_pick->setChecked(false);
            if (at <= 0)
                return;
            order.swapItemsAt(0, at);
            m_paletteOrder = order;
            m_paletteBar->setColors(order);
            schedule();
        };
    }

    auto* side = new QVBoxLayout;
    side->addLayout(form);
    side->addStretch();
    side->addWidget(m_size);

    auto* top = new QHBoxLayout;
    top->addLayout(side);
    top->addWidget(m_previewPane, 1);

    auto* box = okCancelButtons(this);
    // Predeterminado deja la ventana como recién abierta con los valores de fábrica: también
    // los fotogramas de la configuración avanzada y las capas ocultas.
    auto* defaults = box->addButton(tr("Predeterminado"), QDialogButtonBox::ResetRole);
    connect(defaults, &QPushButton::clicked, this, [this] {
        m_hiddenLocked = false;
        loadOptions(ImageIO::SaveOptions());
    });

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top, 1);
    layout->addWidget(box);
    resize(720, 440);
    updateControls();
    schedule();
}

SaveConfigDialog::~SaveConfigDialog() = default;

void SaveConfigDialog::loadOptions(const ImageIO::SaveOptions& o)
{
    if (m_quality)
        m_quality->setValue(o.quality);
    if (m_depth)
        m_depth->setCurrentIndex(std::max(0, m_depth->findData(o.bitDepth)));
    if (m_dither)
        m_dither->setValue(o.dither);
    if (m_threshold)
        m_threshold->setValue(o.alphaThreshold);
    if (m_quantization)
        m_quantization->setCurrentIndex(std::max(0, m_quantization->findData(o.quantization)));
    if (m_interlaced)
        m_interlaced->setChecked(o.interlaced);
    if (m_animation)
        m_animation->setChecked(o.animation);
    if (m_delay)
        m_delay->setValue(o.frameDelay);
    if (m_loopForever) {
        m_loopForever->setChecked(o.loops == 0);
        m_loops->setValue(std::max(0, o.loops));
    }
    if (m_advancedButton) {
        if (!m_hiddenLocked)
            m_showHidden = o.gifHiddenLayers;
        m_advanced = defaultAdvanced();
        m_advanced.quantization = o.quantization;
        m_advanced.globalPalette = o.gifGlobalPalette;
        m_advanced.stack = o.gifStack;
        m_advanced.effects = o.gifEffects;
    }
    for (QCheckBox* c : std::as_const(m_icoSizes))
        c->setChecked(o.icoSizes.contains(c->property("kaintIcoSide").toInt()));
    if (m_raw)
        m_raw->setCurrentIndex(o.rawPixels ? 1 : 0);
    m_paletteOrder = o.paletteOrder;
    updateControls();
    schedule();
}

ImageIO::SaveOptions SaveConfigDialog::options() const
{
    ImageIO::SaveOptions o;
    if (m_quality)
        o.quality = m_quality->value();
    if (m_depth)
        o.bitDepth = m_depth->currentData().toInt();
    if (m_dither)
        o.dither = m_dither->value();
    if (m_threshold)
        o.alphaThreshold = m_threshold->value();
    if (m_quantization)
        o.quantization = m_quantization->currentData().toInt();
    if (m_interlaced)
        o.interlaced = m_interlaced->isChecked();
    if (m_raw)
        o.rawPixels = m_raw->currentData().toBool();
    o.paletteOrder = m_paletteOrder;
    // Sin animación posible (una sola capa) no se guarda "sin animación" para la próxima vez.
    if (m_animation)
        o.animation = m_animation->isEnabled() ? m_animation->isChecked() : true;
    if (m_delay)
        o.frameDelay = m_delay->value();
    if (m_loopForever)
        o.loops = m_loopForever->isChecked() ? 0 : (m_loops->value() == 0 ? -1 : m_loops->value());
    if (m_advancedButton) {
        o = withAdvanced(o, m_advanced);
        o.gifHiddenLayers = m_showHidden;
    }
    if (!m_icoSizes.isEmpty()) {
        o.icoSizes.clear();
        for (QCheckBox* c : m_icoSizes)
            if (c->isChecked())
                o.icoSizes << c->property("kaintIcoSide").toInt();
    }
    return o;
}

ImageIO::SaveOptions SaveConfigDialog::withAdvanced(ImageIO::SaveOptions o, const Advanced& a)
{
    o.quantization = a.quantization;
    o.gifGlobalPalette = a.globalPalette;
    o.gifStack = a.stack;
    o.gifEffects = a.effects;
    // Como en ezgif, el primero como fondo solo cuenta si no se apilan los fotogramas.
    if (a.stack)
        o.gifEffects.firstAsBackground = o.gifEffects.firstOnlyAsBackground = false;
    return o;
}

QList<Gif::Frame> SaveConfigDialog::framesOf(const Advanced& a) const
{
    QList<Gif::Frame> frames;
    for (const FrameEntry& e : a.entries)
        if (!e.skip && e.source >= 0 && e.source < m_frames.size())
            frames << Gif::Frame{m_frames[e.source].image, e.delayMs};
    // Con todos omitidos se guarda al menos el primero.
    if (frames.isEmpty() && !a.entries.isEmpty())
        frames << Gif::Frame{m_frames.value(a.entries.first().source).image, a.entries.first().delayMs};
    return frames;
}

QList<Gif::Frame> SaveConfigDialog::animationFrames() const
{
    if (!m_animation || !m_animation->isChecked())
        return {};
    return framesOf(m_advanced);
}

EncodedPreview::Encoder SaveConfigDialog::encoder(const ImageIO::SaveOptions& options, const QList<Gif::Frame>& frames) const
{
    // (La vista previa, siempre con cabecera: sin ella no se podría volver a leer.)
    ImageIO::SaveOptions o = options;
    o.rawPixels = false;
    return [image = m_image, path = m_path, options = o, frames](QString* error) {
        if (!frames.isEmpty())
            return ImageIO::encodeAnimation(frames, options, error);
        return ImageIO::encode(ImageIO::prepare(image, path, options), path, options, error);
    };
}

SaveConfigDialog::Advanced SaveConfigDialog::defaultAdvanced() const
{
    Advanced a;
    for (int i = 0; i < m_frames.size(); ++i)
        if (!m_frames[i].hidden || m_showHidden)
            a.entries << FrameEntry{i, m_frames[i].delayMs, false};
    return a;
}

void SaveConfigDialog::setShowHidden(bool on)
{
    if (on == m_showHidden || (!on && m_hiddenLocked))
        return;
    m_showHidden = on;
    QList<FrameEntry>& entries = m_advanced.entries;
    if (on) {
        // Cada capa oculta entra en su sitio: tras el último fotograma de una capa de debajo.
        for (int i = 0; i < m_frames.size(); ++i) {
            if (!m_frames[i].hidden)
                continue;
            int at = 0;
            for (int k = 0; k < entries.size(); ++k)
                if (entries[k].source < i)
                    at = k + 1;
            entries.insert(at, FrameEntry{i, m_frames[i].delayMs, false});
        }
    } else {
        entries.removeIf([this](const FrameEntry& e) { return m_frames.value(e.source).hidden; });
    }
    updateHiddenButton();
    schedule();
}

void SaveConfigDialog::updateHiddenButton()
{
    if (!m_hiddenButton)
        return;
    const bool any = std::any_of(m_frames.cbegin(), m_frames.cend(), [](const Gif::Frame& f) { return f.hidden; });
    m_hiddenButton->setText(m_showHidden ? tr("Ocultar las capas ocultas") : tr("Mostrar capas ocultas"));
    m_hiddenButton->setIcon(Icons::eye(!m_showHidden));
    m_hiddenButton->setEnabled(any && (m_animation && m_animation->isChecked()) && !(m_showHidden && m_hiddenLocked));
    if (!any)
        m_hiddenButton->setToolTip(tr("La imagen no tiene capas ocultas."));
    else if (m_showHidden && m_hiddenLocked)
        m_hiddenButton->setToolTip(tr("Editaste los fotogramas en la configuración avanzada con las capas ocultas: se "
                                      "quedan hasta que cierres este diálogo."));
    else
        m_hiddenButton->setToolTip(tr("Las capas ocultas también son fotogramas del GIF."));
}

void SaveConfigDialog::updateControls()
{
    // El GIF siempre es de 8 bits.
    // (Y los BMP con paleta de 1, 2 y 4 bits.)
    const int depth = m_depth ? m_depth->currentData().toInt() : 0;
    const bool eight = depth == 8 || depth == 4 || depth == 2 || depth == 1 || ImageIO::isAnimation(m_path);
    if (m_dither)
        m_dither->setEnabled(eight);
    if (m_threshold)
        m_threshold->setEnabled(eight);
    if (m_thresholdNote)
        m_thresholdNote->setEnabled(eight);
    if (m_quantization)
        m_quantization->setEnabled(eight);
    if (m_paletteRow)
        m_paletteRow->setVisible(eight);
    // Con las capas, solo hay animación con dos o más; con las imágenes, siempre.
    if (m_animation) {
        const bool possible = m_fromImages || m_layerFrames.size() > 1;
        if (!possible)
            m_animation->setChecked(false);
        m_animation->setEnabled(possible);
    }
    if (m_chooseImages)
        m_chooseImages->setEnabled(m_fromImages);
    const bool animated = m_animation && m_animation->isChecked();
    // Con su unidad al lado: se activa la fila entera.
    if (m_delay)
        m_delay->parentWidget()->setEnabled(animated);
    if (m_loopForever)
        m_loopForever->setEnabled(animated);
    if (m_loops)
        m_loops->parentWidget()->setEnabled(animated && !m_loopForever->isChecked());
    if (m_advancedButton)
        m_advancedButton->setEnabled(animated);
    updateHiddenButton();
}

void SaveConfigDialog::setFromImages(bool on)
{
    m_fromImages = on;
    m_frames = on ? framesFromImages() : m_layerFrames;
    if (m_frameSource)
        m_frameSource->setCurrentIndex(on ? 1 : 0);
    if (m_animation) {
        m_animation->setText(on ? tr("Animación: cada imagen elegida es un fotograma") : tr("Animación: cada capa visible es un fotograma"));
        m_animation->setToolTip(on ? tr("La primera imagen de la lista es el primer fotograma. La duración de cada una va en el "
                                        "nombre de su capa o se cambia en la configuración avanzada.")
                                   : tr("La capa de abajo es el primer fotograma. La duración de cada uno va en el "
                                        "nombre de la capa, p. ej. «Fotograma 1 (100ms)» (Imagen > Animación)."));
        if (on)
            m_animation->setChecked(true);
    }
    // Los fotogramas de la configuración avanzada vuelven a ser los de la lista nueva.
    m_hiddenLocked = false;
    if (on)
        m_showHidden = false;
    const Advanced previous = m_advanced;
    m_advanced = defaultAdvanced();
    m_advanced.quantization = previous.quantization;
    m_advanced.globalPalette = previous.globalPalette;
    m_advanced.stack = previous.stack;
    m_advanced.effects = previous.effects;
    updateControls();
    schedule();
}

QList<Gif::Frame> SaveConfigDialog::framesFromImages() const
{
    // Las de otro tamaño se centran en un lienzo del tamaño de la más grande.
    QSize canvas(1, 1);
    for (int i : m_sourceOrder)
        if (m_sourceOn.value(i))
            canvas = canvas.expandedTo(m_sources[i].image.size());
    QList<Gif::Frame> frames;
    for (int i : m_sourceOrder) {
        if (!m_sourceOn.value(i))
            continue;
        const QImage& image = m_sources[i].image;
        QImage frame = image.convertToFormat(QImage::Format_ARGB32);
        if (image.size() != canvas) {
            frame = QImage(canvas, QImage::Format_ARGB32);
            frame.fill(Qt::transparent);
            QPainter p(&frame);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(QPoint((canvas.width() - image.width()) / 2, (canvas.height() - image.height()) / 2), image);
        }
        frames << Gif::Frame{frame, m_sources[i].delayMs};
    }
    return frames;
}

bool SaveConfigDialog::chooseImages()
{
    // Como la configuración avanzada: las imágenes una al lado de otra, con su miniatura, para
    // elegir cuáles van y su orden. Se edita una copia; Aceptar la aplica.
    m_previewPane->setPlaying(false);
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Imágenes del GIF"));
    dlg.setWindowIcon(Icons::theme({"view-list-icons", "image-x-generic"}));
    QList<int> order = m_sourceOrder;
    QList<bool> on = m_sourceOn;
    QList<QPixmap> thumbs;
    for (const ImageSource& src : std::as_const(m_sources)) {
        QPixmap pm(src.image.size().scaled(QSize(96, 72), Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
        QPainter p(&pm);
        p.fillRect(pm.rect(), QBrush(Raster::checkerboard(6)));
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(pm.rect(), src.image);
        thumbs << pm;
    }
    auto* intro = new QLabel(tr("Marca las imágenes abiertas que forman el GIF y ordénalas con las flechas: cada una es un "
                                "fotograma, de izquierda a derecha. Después puedes ajustar cada fotograma en la "
                                "configuración avanzada."),
                             &dlg);
    intro->setWordWrap(true);
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea(&dlg);
    scroll->setWidget(box);
    scroll->setWidgetResizable(true);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFixedHeight(200);
    auto* count = new QLabel(&dlg);
    auto* note = new QLabel(tr("Las imágenes de otro tamaño se centran en un lienzo del tamaño de la más grande."), &dlg);
    note->setEnabled(false);
    note->setWordWrap(true);
    auto* buttons = okCancelButtons(&dlg);
    auto* all = buttons->addButton(tr("Todas"), QDialogButtonBox::ResetRole);
    auto* none = buttons->addButton(tr("Ninguna"), QDialogButtonBox::ResetRole);
    QPushButton* ok = nullptr;
    for (QAbstractButton* b : buttons->buttons())
        if (buttons->buttonRole(b) == QDialogButtonBox::AcceptRole)
            ok = qobject_cast<QPushButton*>(b);
    std::function<void()> rebuild;
    auto sync = [&] {
        const int n = int(std::count(on.cbegin(), on.cend(), true));
        count->setText(tr("%n imagen(es) en el GIF", nullptr, n));
        if (ok)
            ok->setEnabled(n > 0);
    };
    rebuild = [&] {
        while (QLayoutItem* item = row->takeAt(0)) {
            if (QWidget* w = item->widget())
                w->deleteLater();
            delete item;
        }
        for (int k = 0; k < order.size(); ++k) {
            const int i = order[k];
            auto* card = new QFrame(box);
            card->setFrameShape(QFrame::StyledPanel);
            auto* v = new QVBoxLayout(card);
            v->setContentsMargins(6, 6, 6, 6);
            v->setSpacing(3);
            auto* number = new QLabel(tr("N.º %1").arg(k + 1), card);
            number->setAlignment(Qt::AlignCenter);
            auto* thumb = new QLabel(card);
            thumb->setPixmap(thumbs[i]);
            thumb->setAlignment(Qt::AlignCenter);
            thumb->setFixedSize(100, 76);
            thumb->setEnabled(on[i]);
            auto* name = new QLabel(card);
            name->setText(name->fontMetrics().elidedText(m_sources[i].name, Qt::ElideMiddle, 100));
            name->setToolTip(m_sources[i].name);
            name->setAlignment(Qt::AlignCenter);
            auto* include = new QCheckBox(tr("Incluir"), card);
            include->setChecked(on[i]);
            QObject::connect(include, &QCheckBox::toggled, card, [&, i, thumb](bool checked) {
                on[i] = checked;
                thumb->setEnabled(checked);
                sync();
            });
            auto* arrows = new QHBoxLayout;
            auto* left = new QToolButton(card);
            left->setIcon(Icons::theme({"go-previous", "arrow-left"}));
            left->setToolTip(tr("Antes"));
            left->setEnabled(k > 0);
            auto* right = new QToolButton(card);
            right->setIcon(Icons::theme({"go-next", "arrow-right"}));
            right->setToolTip(tr("Después"));
            right->setEnabled(k + 1 < order.size());
            QObject::connect(left, &QToolButton::clicked, card, [&, k] {
                order.swapItemsAt(k, k - 1);
                QMetaObject::invokeMethod(&dlg, [&] { rebuild(); }, Qt::QueuedConnection);
            });
            QObject::connect(right, &QToolButton::clicked, card, [&, k] {
                order.swapItemsAt(k, k + 1);
                QMetaObject::invokeMethod(&dlg, [&] { rebuild(); }, Qt::QueuedConnection);
            });
            arrows->addWidget(left);
            arrows->addStretch();
            arrows->addWidget(include);
            arrows->addStretch();
            arrows->addWidget(right);
            v->addWidget(number);
            v->addWidget(thumb);
            v->addWidget(name);
            v->addLayout(arrows);
            row->addWidget(card);
        }
        row->addStretch();
        sync();
    };
    QObject::connect(all, &QPushButton::clicked, &dlg, [&] {
        on.fill(true);
        rebuild();
    });
    QObject::connect(none, &QPushButton::clicked, &dlg, [&] {
        on.fill(false);
        rebuild();
    });
    auto* layout = new QVBoxLayout(&dlg);
    layout->addWidget(intro);
    layout->addWidget(scroll);
    layout->addWidget(count);
    layout->addWidget(note);
    layout->addWidget(buttons);
    rebuild();
    dlg.resize(640, 360);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    m_sourceOrder = order;
    m_sourceOn = on;
    return true;
}

void SaveConfigDialog::schedule()
{
    const ImageIO::SaveOptions o = options();
    m_previewPane->request(encoder(o, animationFrames()), o.loops);
}

void SaveConfigDialog::showAdvanced()
{
    // Como el editor de GIF de ezgif: los fotogramas uno por uno (duración, omitir, copiar, quitar las
    // copias y moverlos), rangos, el orden (al revés, ida y vuelta) y la velocidad, opciones del GIF y
    // efectos, con su vista previa. Se edita una copia; Aceptar la
    // aplica.
    m_previewPane->setPlaying(false);
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Configuración avanzada del GIF"));
    dlg.setWindowIcon(Icons::theme({"configure", "settings-configure"}));
    Advanced adv = m_advanced;
    int allDelay = m_delay ? m_delay->value() : ImageIO::SaveOptions().frameDelay;
    const int loops = options().loops;
    QString plays = loops == 0 ? QString() : QString::number(loops < 0 ? 1 : loops + 1);

    QList<QPixmap> thumbs;
    for (const Gif::Frame& f : std::as_const(m_frames)) {
        QPixmap pm(f.image.size().scaled(QSize(96, 72), Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
        QPainter p(&pm);
        p.fillRect(pm.rect(), QBrush(Raster::checkerboard(6)));
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(pm.rect(), f.image);
        thumbs << pm;
    }
    // Omitir con el rojo de cerrar del tema y copiar con el acento, como los botones de ezgif.
    const Theme::Spec theme = Theme::active();
    auto buttonStyle = [](const QColor& c) {
        const QColor text = c.lightness() < 160 ? QColor(Qt::white) : QColor(Qt::black);
        return QStringLiteral("QPushButton { background: %1; color: %2; border: none; border-radius: 3px; padding: 3px 10px; }"
                              "QPushButton:hover { background: %3; }")
            .arg(c.name(), text.name(), c.lighter(115).name());
    };
    const QString skipStyle = buttonStyle(theme.panelClose);
    const QString enableStyle = buttonStyle(theme.accent);

    // Fotogramas
    auto* framesBox = new QWidget;
    auto* framesRow = new QHBoxLayout(framesBox);
    framesRow->setContentsMargins(0, 0, 0, 0);
    auto* framesScroll = new QScrollArea(&dlg);
    framesScroll->setWidget(framesBox);
    framesScroll->setWidgetResizable(true);
    framesScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    framesScroll->setFixedHeight(190);

    // Rangos
    auto* rangeBox = new QGroupBox(tr("Activar u omitir varios fotogramas"), &dlg);
    auto* rangeGrid = new QGridLayout(rangeBox);
    auto* from = new QSpinBox(rangeBox);
    auto* to = new QSpinBox(rangeBox);
    auto* every = new QSpinBox(rangeBox);
    auto* skipRange = new QPushButton(tr("Omitir rango"), rangeBox);
    auto* enableRange = new QPushButton(tr("Activar rango"), rangeBox);
    auto* skipEvery = new QPushButton(tr("Omitir cada N.º"), rangeBox);
    auto* enableEvery = new QPushButton(tr("Activar cada N.º"), rangeBox);
    skipRange->setStyleSheet(skipStyle);
    skipEvery->setStyleSheet(skipStyle);
    enableRange->setStyleSheet(enableStyle);
    enableEvery->setStyleSheet(enableStyle);
    from->setValue(1);
    to->setValue(5);
    every->setValue(2);
    rangeGrid->addWidget(new QLabel(tr("Desde:"), rangeBox), 0, 0);
    rangeGrid->addWidget(from, 0, 1);
    rangeGrid->addWidget(new QLabel(tr("Hasta:"), rangeBox), 0, 2);
    rangeGrid->addWidget(to, 0, 3);
    rangeGrid->addWidget(skipRange, 0, 4);
    rangeGrid->addWidget(enableRange, 0, 5);
    rangeGrid->addWidget(new QLabel(tr("Cada:"), rangeBox), 1, 0);
    rangeGrid->addWidget(every, 1, 1);
    rangeGrid->addWidget(skipEvery, 1, 4);
    rangeGrid->addWidget(enableEvery, 1, 5);
    rangeGrid->setColumnStretch(6, 1);

    // Orden y velocidad: al revés, ida y vuelta (como un bumerán) y más rápido o más lento sin perder
    // la duración propia de cada fotograma.
    auto* orderBox = new QGroupBox(tr("Orden y velocidad"), &dlg);
    auto* orderRow = new QHBoxLayout(orderBox);
    auto* reverse = new QPushButton(Icons::theme({"media-seek-backward", "go-previous"}), tr("Invertir el orden"), orderBox);
    reverse->setToolTip(tr("El último fotograma pasa a ser el primero."));
    auto* boomerang = new QPushButton(Icons::theme({"media-playlist-repeat", "view-refresh"}), tr("Ida y vuelta"), orderBox);
    boomerang->setToolTip(tr("Añade los fotogramas al revés al final (sin repetir el último ni el primero): la animación va "
                             "y vuelve, como un bumerán."));
    auto* faster = new QPushButton(tr("Más rápido (×2)"), orderBox);
    faster->setToolTip(tr("La mitad de duración en cada fotograma (cada uno conserva su proporción)."));
    auto* slower = new QPushButton(tr("Más lento (×½)"), orderBox);
    slower->setToolTip(tr("El doble de duración en cada fotograma."));
    orderRow->addWidget(reverse);
    orderRow->addWidget(boomerang);
    orderRow->addSpacing(12);
    orderRow->addWidget(faster);
    orderRow->addWidget(slower);
    orderRow->addStretch();

    // Opciones del GIF
    auto* gifBox = new QGroupBox(tr("Opciones del GIF"), &dlg);
    auto* gifGrid = new QGridLayout(gifBox);
    auto* delayAll = new QSpinBox(gifBox);
    delayAll->setRange(Gif::kMinDelayMs, 60000);
    delayAll->setSingleStep(10);
    auto* fps = new QLabel(gifBox);
    auto hint = [gifBox](const QString& text) {
        auto* l = new QLabel(text, gifBox);
        l->setEnabled(false);
        l->setWordWrap(true);
        return l;
    };
    auto* loopsEdit = new QLineEdit(gifBox);
    loopsEdit->setValidator(new QIntValidator(1, 65536, loopsEdit));
    loopsEdit->setMaximumWidth(90);
    auto* globalPalette = new QCheckBox(tr("Usar una paleta global"), gifBox);
    auto* quantization = new QComboBox(gifBox);
    quantization->addItem(tr("Octree"), 1);
    quantization->addItem(tr("Corte a la mediana"), 0);
    quantization->setToolTip(tr("Cómo se eligen los 256 colores de la paleta. Octree es el de Paint.NET; el corte a la "
                                "mediana reparte mejor los degradados."));
    auto* delayRow = new QHBoxLayout;
    delayRow->addWidget(delayAll);
    delayRow->addWidget(new QLabel(tr("ms"), gifBox));
    delayRow->addWidget(fps);
    delayRow->addWidget(hint(tr("(cambiarla pone esta duración a todos los fotogramas)")), 1);
    gifGrid->addWidget(new QLabel(tr("Duración:"), gifBox), 0, 0);
    gifGrid->addLayout(delayRow, 0, 1);
    auto* loopsRow = new QHBoxLayout;
    loopsRow->addWidget(loopsEdit);
    loopsRow->addWidget(hint(tr("(vacío: se repite sin fin)")), 1);
    gifGrid->addWidget(new QLabel(tr("Reproducciones:"), gifBox), 1, 0);
    gifGrid->addLayout(loopsRow, 1, 1);
    auto* paletteRow = new QHBoxLayout;
    paletteRow->addWidget(globalPalette);
    paletteRow->addWidget(hint(tr("(los mismos colores en todos los fotogramas: el archivo ocupa menos)")), 1);
    gifGrid->addLayout(paletteRow, 2, 0, 1, 2);
    auto* quantRow = new QHBoxLayout;
    quantRow->addWidget(quantization);
    quantRow->addStretch();
    gifGrid->addWidget(new QLabel(tr("Cuantización:"), gifBox), 3, 0);
    gifGrid->addLayout(quantRow, 3, 1);

    // Efectos (las opciones de cada uno solo se ven con él marcado, como en ezgif)
    auto* effectsBox = new QGroupBox(tr("Efectos"), &dlg);
    auto* effects = new QVBoxLayout(effectsBox);
    auto indented = [effectsBox](QBoxLayout* into) {
        auto* frame = new QFrame(effectsBox);
        frame->setFrameShape(QFrame::StyledPanel);
        auto* l = new QVBoxLayout(frame);
        l->setContentsMargins(10, 6, 10, 6);
        auto* row = new QHBoxLayout;
        row->addSpacing(18);
        row->addWidget(frame, 1);
        into->addLayout(row);
        return std::pair{frame, l};
    };
    auto* crossfade = new QCheckBox(tr("Fundido entre fotogramas"), effectsBox);
    effects->addWidget(crossfade);
    auto [fadeFrame, fadeLayout] = indented(effects);
    auto* fadeDelay = new QSpinBox(fadeFrame);
    fadeDelay->setRange(Gif::kMinDelayMs, 2000);
    fadeDelay->setSingleStep(10);
    auto* fadeCount = new QSpinBox(fadeFrame);
    fadeCount->setRange(2, 20);
    auto* fadeLast = new QCheckBox(tr("No fundir el último fotograma con el primero"), fadeFrame);
    auto* fadeForm = new QFormLayout;
    fadeForm->addRow(tr("Duración del fundido:"), withUnit(fadeDelay, tr("ms")));
    auto* countRow = new QHBoxLayout;
    countRow->addWidget(fadeCount);
    countRow->addWidget(new QLabel(QStringLiteral("(2-20)"), fadeFrame));
    countRow->addStretch();
    fadeForm->addRow(tr("Fotogramas del fundido:"), countRow);
    fadeLayout->addLayout(fadeForm);
    fadeLayout->addWidget(fadeLast);

    auto* noStack = new QCheckBox(tr("No apilar los fotogramas"), effectsBox);
    auto* noStackRow = new QHBoxLayout;
    noStackRow->addWidget(noStack);
    noStackRow->addWidget(hint(tr("(cada fotograma se borra al mostrar el siguiente; para imágenes con fondo "
                                  "transparente)")),
                          1);
    effects->addLayout(noStackRow);
    auto [bgFrame, bgLayout] = indented(effects);
    auto* firstBackground = new QCheckBox(tr("Usar el primer fotograma como fondo"), bgFrame);
    bgLayout->addWidget(firstBackground);
    auto [zeroFrame, zeroLayout] = indented(bgLayout);
    auto* firstOnly = new QCheckBox(tr("Duración 0 para el primer fotograma (no mostrarlo solo)"), zeroFrame);
    zeroLayout->addWidget(firstOnly);

    // Vista previa con lo que hay en la ventana (aún sin aplicar), para ir viendo cada cambio.
    auto* preview = new EncodedPreview(m_path, &dlg);
    auto* status = new QLabel(&dlg);
    connect(preview, &EncodedPreview::statusChanged, status, &QLabel::setText);
    auto refresh = [&] {
        ImageIO::SaveOptions o = withAdvanced(options(), adv);
        o.frameDelay = allDelay;
        const int count = plays.toInt();
        o.loops = plays.isEmpty() ? 0 : (count <= 1 ? -1 : count - 1);
        preview->request(encoder(o, framesOf(adv)), o.loops);
    };

    // Tarjeta de cada fotograma (se rehacen al omitir, copiar o cambiar la duración de todos).
    std::function<void()> rebuild = [&] {
        const int scroll = framesScroll->horizontalScrollBar()->value();
        while (QLayoutItem* item = framesRow->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        for (int i = 0; i < adv.entries.size(); ++i) {
            const FrameEntry& e = adv.entries[i];
            auto* card = new QFrame(framesBox);
            card->setFrameShape(QFrame::StyledPanel);
            // Los que no se muestran, algo más oscuros.
            if (e.skip) {
                QPalette pal = card->palette();
                pal.setColor(QPalette::Window, pal.color(QPalette::Window).darker(118));
                card->setPalette(pal);
                card->setAutoFillBackground(true);
            }
            auto* v = new QVBoxLayout(card);
            v->setContentsMargins(6, 4, 6, 6);
            v->setSpacing(4);
            // El ojo, como en la lista de capas: abierto se muestra, cerrado no va en el GIF.
            auto* eye = new QToolButton(card);
            eye->setObjectName(QStringLiteral("frameEye"));
            eye->setAutoRaise(true);
            eye->setIcon(Icons::eye(!e.skip));
            eye->setToolTip(e.skip ? tr("No se muestra: clic para mostrarlo") : tr("Se muestra: clic para ocultarlo"));
            const bool fromHidden = m_frames.value(e.source).hidden;
            auto* number = new QLabel(fromHidden ? tr("%1 · capa oculta").arg(i + 1) : QString::number(i + 1), card);
            auto* head = new QHBoxLayout;
            head->addWidget(number);
            head->addStretch();
            head->addWidget(eye);
            auto* thumb = new QLabel(card);
            thumb->setAlignment(Qt::AlignCenter);
            thumb->setFixedSize(100, 76);
            QPixmap pm = thumbs.value(e.source);
            if (e.skip && !pm.isNull()) {
                QPainter p(&pm);
                p.fillRect(pm.rect(), QColor(0, 0, 0, 110));
                p.end();
            }
            thumb->setPixmap(pm);
            thumb->setToolTip(e.skip ? tr("Omitido: no va en el GIF") : QString());
            connect(eye, &QToolButton::clicked, &dlg, [&adv, &rebuild, &dlg, i] {
                adv.entries[i].skip = !adv.entries[i].skip;
                QTimer::singleShot(0, &dlg, [&rebuild] { rebuild(); });
            });
            auto* delay = new QSpinBox(card);
            delay->setRange(Gif::kMinDelayMs, 60000);
            delay->setSingleStep(10);
            delay->setValue(e.delayMs > 0 ? e.delayMs : allDelay);
            delay->setEnabled(!e.skip);
            connect(delay, &QSpinBox::valueChanged, &dlg, [&adv, &refresh, i](int ms) {
                adv.entries[i].delayMs = ms;
                refresh();
            });
            auto* delayRow = new QHBoxLayout;
            delayRow->addWidget(new QLabel(tr("Duración:"), card));
            delayRow->addWidget(delay);
            delayRow->addWidget(new QLabel(tr("ms"), card));
            auto* skip = new QPushButton(e.skip ? tr("Activar") : tr("Omitir"), card);
            skip->setStyleSheet(e.skip ? enableStyle : skipStyle);
            auto* copy = new QPushButton(tr("Copiar"), card);
            copy->setStyleSheet(enableStyle);
            copy->setToolTip(tr("Repite este fotograma justo después"));
            connect(skip, &QPushButton::clicked, &dlg, [&adv, &rebuild, &dlg, i] {
                adv.entries[i].skip = !adv.entries[i].skip;
                QTimer::singleShot(0, &dlg, [&rebuild] { rebuild(); });
            });
            connect(copy, &QPushButton::clicked, &dlg, [&adv, &rebuild, &dlg, i] {
                FrameEntry twin = adv.entries[i];
                twin.skip = false;
                adv.entries.insert(i + 1, twin);
                QTimer::singleShot(0, &dlg, [&rebuild] { rebuild(); });
            });
            // Mover el fotograma a un lado (cambia el orden del GIF) y quitar las copias.
            auto* left = new QToolButton(card);
            left->setArrowType(Qt::LeftArrow);
            left->setAutoRaise(true);
            left->setToolTip(tr("Mover este fotograma antes"));
            left->setEnabled(i > 0);
            auto* right = new QToolButton(card);
            right->setArrowType(Qt::RightArrow);
            right->setAutoRaise(true);
            right->setToolTip(tr("Mover este fotograma después"));
            right->setEnabled(i + 1 < adv.entries.size());
            connect(left, &QToolButton::clicked, &dlg, [&adv, &rebuild, &dlg, i] {
                adv.entries.move(i, i - 1);
                QTimer::singleShot(0, &dlg, [&rebuild] { rebuild(); });
            });
            connect(right, &QToolButton::clicked, &dlg, [&adv, &rebuild, &dlg, i] {
                adv.entries.move(i, i + 1);
                QTimer::singleShot(0, &dlg, [&rebuild] { rebuild(); });
            });
            const auto copies = std::count_if(adv.entries.cbegin(), adv.entries.cend(),
                                              [&e](const FrameEntry& other) { return other.source == e.source; });
            auto* buttons = new QHBoxLayout;
            buttons->addWidget(left);
            buttons->addWidget(skip);
            buttons->addWidget(copy);
            if (copies > 1) {
                // Una copia (o el original, si hay copias) se puede quitar del todo.
                auto* remove = new QToolButton(card);
                remove->setIcon(Icons::theme({"edit-delete", "list-remove"}));
                remove->setAutoRaise(true);
                remove->setToolTip(tr("Quitar esta copia del fotograma"));
                connect(remove, &QToolButton::clicked, &dlg, [&adv, &rebuild, &dlg, i] {
                    adv.entries.removeAt(i);
                    QTimer::singleShot(0, &dlg, [&rebuild] { rebuild(); });
                });
                buttons->addWidget(remove);
            }
            buttons->addWidget(right);
            v->addLayout(head);
            v->addWidget(thumb, 0, Qt::AlignHCenter);
            v->addLayout(delayRow);
            v->addLayout(buttons);
            framesRow->addWidget(card);
        }
        framesRow->addStretch();
        const int n = std::max(1, int(adv.entries.size()));
        from->setRange(1, n);
        to->setRange(1, n);
        every->setRange(2, std::max(2, n));
        QTimer::singleShot(0, framesScroll, [framesScroll, scroll] { framesScroll->horizontalScrollBar()->setValue(scroll); });
        refresh();
    };
    auto updateEffects = [&] {
        fadeFrame->setVisible(crossfade->isChecked());
        bgFrame->setVisible(noStack->isChecked());
        zeroFrame->setVisible(noStack->isChecked() && firstBackground->isChecked());
    };
    auto updateFps = [&] { fps->setText(tr("(%1 FPS)").arg(QLocale().toString(1000.0 / allDelay, 'f', 2))); };
    // Pone en los controles lo de 'adv' (al abrir y con Predeterminado).
    auto load = [&] {
        const QSignalBlocker b(delayAll);
        delayAll->setValue(allDelay);
        loopsEdit->setText(plays);
        globalPalette->setChecked(adv.globalPalette);
        quantization->setCurrentIndex(std::max(0, quantization->findData(adv.quantization)));
        crossfade->setChecked(adv.effects.crossfade);
        fadeDelay->setValue(adv.effects.fadeDelayMs);
        fadeCount->setValue(std::clamp(adv.effects.fadeFrames, 2, 20));
        fadeLast->setChecked(!adv.effects.fadeLastToFirst);
        noStack->setChecked(!adv.stack);
        firstBackground->setChecked(adv.effects.firstAsBackground);
        firstOnly->setChecked(adv.effects.firstOnlyAsBackground);
        updateEffects();
        updateFps();
        rebuild();
    };

    auto mark = [&](bool skipIt, auto pick) {
        for (int i = 0; i < adv.entries.size(); ++i)
            if (pick(i))
                adv.entries[i].skip = skipIt;
        rebuild();
    };
    auto inRange = [&](int i) { return i + 1 >= std::min(from->value(), to->value()) && i + 1 <= std::max(from->value(), to->value()); };
    auto isNth = [&](int i) { return (i + 1) % every->value() == 0; };
    connect(skipRange, &QPushButton::clicked, &dlg, [&] { mark(true, inRange); });
    connect(enableRange, &QPushButton::clicked, &dlg, [&] { mark(false, inRange); });
    connect(skipEvery, &QPushButton::clicked, &dlg, [&] { mark(true, isNth); });
    connect(enableEvery, &QPushButton::clicked, &dlg, [&] { mark(false, isNth); });
    connect(reverse, &QPushButton::clicked, &dlg, [&] {
        std::reverse(adv.entries.begin(), adv.entries.end());
        rebuild();
    });
    connect(boomerang, &QPushButton::clicked, &dlg, [&] {
        const QList<FrameEntry> forward = adv.entries;
        for (qsizetype i = forward.size() - 2; i >= 1; --i)
            adv.entries << forward[i];
        rebuild();
    });
    auto scaleSpeed = [&](double factor) {
        for (FrameEntry& e : adv.entries)
            e.delayMs = std::clamp(int(std::lround((e.delayMs > 0 ? e.delayMs : allDelay) * factor)), Gif::kMinDelayMs, 60000);
        rebuild();
    };
    connect(faster, &QPushButton::clicked, &dlg, [&] { scaleSpeed(0.5); });
    connect(slower, &QPushButton::clicked, &dlg, [&] { scaleSpeed(2.0); });
    connect(delayAll, &QSpinBox::valueChanged, &dlg, [&](int ms) {
        allDelay = ms;
        for (FrameEntry& e : adv.entries)
            e.delayMs = ms;
        updateFps();
        rebuild();
    });
    connect(loopsEdit, &QLineEdit::textChanged, &dlg, [&](const QString& text) {
        plays = text;
        refresh();
    });
    connect(globalPalette, &QCheckBox::toggled, &dlg, [&](bool on) {
        adv.globalPalette = on;
        refresh();
    });
    connect(quantization, &QComboBox::currentIndexChanged, &dlg, [&] {
        adv.quantization = quantization->currentData().toInt();
        refresh();
    });
    connect(crossfade, &QCheckBox::toggled, &dlg, [&](bool on) {
        adv.effects.crossfade = on;
        updateEffects();
        refresh();
    });
    connect(fadeDelay, &QSpinBox::valueChanged, &dlg, [&](int ms) {
        adv.effects.fadeDelayMs = ms;
        refresh();
    });
    connect(fadeCount, &QSpinBox::valueChanged, &dlg, [&](int n) {
        adv.effects.fadeFrames = n;
        refresh();
    });
    connect(fadeLast, &QCheckBox::toggled, &dlg, [&](bool on) {
        adv.effects.fadeLastToFirst = !on;
        refresh();
    });
    connect(noStack, &QCheckBox::toggled, &dlg, [&](bool on) {
        adv.stack = !on;
        updateEffects();
        refresh();
    });
    connect(firstBackground, &QCheckBox::toggled, &dlg, [&](bool on) {
        adv.effects.firstAsBackground = on;
        updateEffects();
        refresh();
    });
    connect(firstOnly, &QCheckBox::toggled, &dlg, [&](bool on) {
        adv.effects.firstOnlyAsBackground = on;
        refresh();
    });

    auto* box = okCancelButtons(&dlg);
    auto* defaults = box->addButton(tr("Predeterminado"), QDialogButtonBox::ResetRole);
    connect(defaults, &QPushButton::clicked, &dlg, [&] {
        adv = defaultAdvanced();
        allDelay = ImageIO::SaveOptions().frameDelay;
        plays.clear();
        load();
    });

    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(framesScroll);
    layout->addWidget(rangeBox);
    layout->addWidget(orderBox);
    layout->addWidget(gifBox);
    layout->addWidget(effectsBox);
    layout->addStretch();
    auto* page = new QScrollArea(&dlg);
    page->setWidget(content);
    page->setWidgetResizable(true);
    page->setFrameShape(QFrame::NoFrame);
    auto* side = new QVBoxLayout;
    side->addWidget(preview, 1);
    side->addWidget(status);
    auto* columns = new QHBoxLayout;
    columns->addWidget(page, 1);
    columns->addLayout(side);
    auto* outer = new QVBoxLayout(&dlg);
    outer->addLayout(columns, 1);
    outer->addWidget(box);
    dlg.resize(1160, 720);
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;

    // Con las capas ocultas a la vista y algo cambiado en los fotogramas, ya no se pueden
    // quitar de la lista hasta volver a abrir este diálogo.
    if (m_showHidden && adv.entries != m_advanced.entries)
        m_hiddenLocked = true;
    m_advanced = adv;
    updateHiddenButton();
    if (m_delay)
        m_delay->setValue(allDelay);
    if (m_loopForever && m_loops) {
        const int count = plays.toInt();
        m_loopForever->setChecked(plays.isEmpty());
        if (!plays.isEmpty())
            m_loops->setValue(std::max(0, count - 1));
    }
    updateControls();
    schedule();
}

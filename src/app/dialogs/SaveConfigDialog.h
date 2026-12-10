#pragma once

#include "app/widgets/EncodedPreview.h"
#include "core/ImageIO.h"

#include <QDialog>
#include <QImage>

class BarSlider;
class PaletteGrid;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QToolButton;

// "Opciones de guardado" de Paint.NET: opciones del formato (calidad, profundidad de
// bits, tramado, umbral de transparencia) con una vista previa del resultado y el tamaño que
// ocupará el archivo.
class SaveConfigDialog : public QDialog {
    Q_OBJECT
public:
    // Una imagen abierta que puede ser un fotograma del GIF (al hacerlo "por imágenes").
    struct ImageSource {
        QString name;
        QImage image;
        // Duración en el nombre de su capa (0: la predeterminada).
        int delayMs = 0;
    };

    // 'sources': las imágenes abiertas; con dos o más, el GIF se puede hacer con ellas en vez de con
    // las capas.
    SaveConfigDialog(const QImage& flattened, const QString& path, const ImageIO::SaveOptions& initial,
                     QWidget* parent = nullptr, const QList<Gif::Frame>& frames = {},
                     const QList<ImageSource>& sources = {});
    ~SaveConfigDialog() override;
    ImageIO::SaveOptions options() const;
    // Fotogramas del GIF animado tal como quedaron en la configuración avanzada (sin los omitidos,
    // con las copias y sus duraciones); vacío si no se guarda como animación.
    QList<Gif::Frame> animationFrames() const;

    // Hay algo que configurar para este formato.
    static bool hasOptions(const QString& path);

private:
    // Un fotograma de la configuración avanzada: cuál de los originales, su duración (0: la
    // predeterminada) y si se omite.
    struct FrameEntry {
        int source = 0;
        int delayMs = 0;
        bool skip = false;

        bool operator==(const FrameEntry&) const = default;
    };
    // Lo que se edita en la configuración avanzada.
    struct Advanced {
        QList<FrameEntry> entries;
        int quantization = 1;
        bool globalPalette = false;
        bool stack = false;
        Gif::Effects effects;
    };

    void schedule();
    // Pone en los controles las opciones 'o' (Predeterminado).
    void loadOptions(const ImageIO::SaveOptions& o);
    void updateControls();
    void showAdvanced();
    // "Mostrar capas ocultas": añade o quita sus fotogramas de la lista.
    void setShowHidden(bool on);
    // Fotogramas de las capas de la imagen o de las imágenes abiertas elegidas.
    void setFromImages(bool on);
    // Elegir qué imágenes abiertas van en el GIF y en qué orden (como la configuración avanzada).
    bool chooseImages();
    QList<Gif::Frame> framesFromImages() const;
    void updateHiddenButton();
    // Los fotogramas que quedan con 'a' (sin omitidos, con copias y duraciones).
    QList<Gif::Frame> framesOf(const Advanced& a) const;
    // 'o' con las opciones del GIF de 'a' (paleta, apilado, efectos).
    static ImageIO::SaveOptions withAdvanced(ImageIO::SaveOptions o, const Advanced& a);
    // Lo que codifica la vista previa con esas opciones y fotogramas (vacíos: la imagen acoplada).
    EncodedPreview::Encoder encoder(const ImageIO::SaveOptions& options, const QList<Gif::Frame>& frames) const;
    Advanced defaultAdvanced() const;

    QImage m_image;
    QString m_path;
    BarSlider* m_quality = nullptr;
    QComboBox* m_depth = nullptr;
    BarSlider* m_dither = nullptr;
    BarSlider* m_threshold = nullptr;
    QComboBox* m_quantization = nullptr;
    QLabel* m_thresholdNote = nullptr;
    QCheckBox* m_interlaced = nullptr;
    QCheckBox* m_animation = nullptr;
    QSpinBox* m_delay = nullptr;
    QCheckBox* m_loopForever = nullptr;
    QSpinBox* m_loops = nullptr;
    QList<QCheckBox*> m_icoSizes;
    QList<Gif::Frame> m_frames;
    QList<Gif::Frame> m_layerFrames;
    QList<ImageSource> m_sources;
    // Orden de las imágenes y cuáles van en el GIF.
    QList<int> m_sourceOrder;
    QList<bool> m_sourceOn;
    bool m_fromImages = false;
    QComboBox* m_frameSource = nullptr;
    QPushButton* m_chooseImages = nullptr;
    Advanced m_advanced;
    QPushButton* m_advancedButton = nullptr;
    QPushButton* m_hiddenButton = nullptr;
    bool m_showHidden = false;
    // Se editaron los fotogramas en la configuración avanzada con las capas ocultas a la vista:
    // se quedan en la lista hasta cerrar este diálogo.
    bool m_hiddenLocked = false;
    // BMP: con o sin cabecera, y la paleta (8 bits o menos) ordenada a mano con el color
    // transparente (cuentagotas) en el índice 0.
    QComboBox* m_raw = nullptr;
    QWidget* m_paletteRow = nullptr;
    PaletteGrid* m_paletteBar = nullptr;
    QToolButton* m_pick = nullptr;
    QList<QRgb> m_paletteOrder;
    QLabel* m_size;
    EncodedPreview* m_previewPane;
};

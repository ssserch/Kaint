#pragma once

#include "core/Layer.h"

#include <QDialog>
#include <QHash>
#include <QImage>

class Document;
class QComboBox;
class QLabel;
class QSpinBox;
class PaletteGrid;

// Imagen > Reducir colores (como en GIMP o IrfanView): la capa con 2 a 256 colores (los de un BMP
// de 1, 2, 4 u 8 bits), con su paleta a la vista. Un clic en un color de la paleta lo cambia por
// otro (todos los píxeles de ese color). Se ve en el lienzo mientras se elige.
class ReduceColorsDialog : public QDialog {
    Q_OBJECT
public:
    ReduceColorsDialog(Document* doc, LayerPtr layer, QWidget* parent = nullptr);
    ~ReduceColorsDialog() override;

    // La capa con los colores reducidos (y los cambios de la paleta).
    QImage result() const { return m_result; }
    // Los colores de la paleta en el orden elegido (con los cambios).
    QList<QRgb> paletteOrder() const;

private:
    void recompute();
    void applyEdits();
    void editColor(int index);
    void sortPalette(bool byHue);

    Document* m_doc;
    LayerPtr m_layer;
    QImage m_source;
    QImage m_quantized;
    QImage m_result;
    QList<QRgb> m_palette;
    QHash<QRgb, QRgb> m_edits;
    QComboBox* m_colors = nullptr;
    QComboBox* m_algorithm = nullptr;
    QSpinBox* m_dither = nullptr;
    QLabel* m_count = nullptr;
    PaletteGrid* m_grid = nullptr;
};

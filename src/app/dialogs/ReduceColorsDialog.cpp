#include "app/dialogs/ReduceColorsDialog.h"
#include "app/widgets/PaletteGrid.h"

#include "app/dialogs/DialogButtons.h"
#include "core/Document.h"
#include "core/effects/Effect.h"

#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <tuple>

ReduceColorsDialog::ReduceColorsDialog(Document* doc, LayerPtr layer, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
    , m_layer(std::move(layer))
    , m_source(m_layer->image)
{
    setWindowTitle(tr("Reducir colores"));
    auto* form = new QFormLayout;
    m_colors = new QComboBox(this);
    for (const auto& [n, text] : {std::pair{2, tr("2 colores (1 bit)")}, std::pair{4, tr("4 colores (2 bits)")},
                                  std::pair{16, tr("16 colores (4 bits)")}, std::pair{256, tr("256 colores (8 bits)")}})
        m_colors->addItem(text, n);
    m_colors->setCurrentIndex(2);
    form->addRow(tr("Colores:"), m_colors);
    m_algorithm = new QComboBox(this);
    m_algorithm->addItem(tr("Octree"), 1);
    m_algorithm->addItem(tr("Corte a la mediana"), 0);
    form->addRow(tr("Paleta:"), m_algorithm);
    m_dither = new QSpinBox(this);
    m_dither->setRange(0, 8);
    m_dither->setValue(0);
    m_dither->setToolTip(tr("0, sin tramado (colores planos, como el pixel art); hasta 8, más tramado."));
    form->addRow(tr("Tramado:"), m_dither);

    m_count = new QLabel(this);
    m_grid = new PaletteGrid(this);
    m_grid->onClicked = [this](int i) { editColor(i); };
    // Arrastrar un color sobre otro los intercambia (el orden de la paleta al guardar con paleta).
    m_grid->onSwapped = [this](int a, int b) {
        if (a >= 0 && b >= 0 && a < m_palette.size() && b < m_palette.size()) {
            m_palette.swapItemsAt(a, b);
            applyEdits();
        }
    };
    m_grid->markFirst = true;
    auto* byLight = new QPushButton(tr("Ordenar por brillo"), this);
    auto* byHue = new QPushButton(tr("Ordenar por matiz"), this);
    connect(byLight, &QPushButton::clicked, this, [this] { sortPalette(false); });
    connect(byHue, &QPushButton::clicked, this, [this] { sortPalette(true); });
    auto* sortRow = new QHBoxLayout;
    sortRow->addWidget(m_count, 1);
    sortRow->addWidget(byLight);
    sortRow->addWidget(byHue);

    auto* note = new QLabel(tr("Un clic en un color de la paleta lo cambia por otro; arrastra un color sobre otro para "
                               "cambiarlos de sitio (el primero es el índice 0, el transparente de los tiles). Al guardar "
                               "como BMP, PNG o GIF de 8 bits o menos, se usan estos colores en este orden."),
                            this);
    note->setWordWrap(true);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Paleta:"), this));
    layout->addWidget(m_grid);
    layout->addLayout(sortRow);
    layout->addWidget(note);
    layout->addWidget(okCancelButtons(this));

    connect(m_colors, &QComboBox::currentIndexChanged, this, &ReduceColorsDialog::recompute);
    connect(m_algorithm, &QComboBox::currentIndexChanged, this, &ReduceColorsDialog::recompute);
    connect(m_dither, &QSpinBox::valueChanged, this, &ReduceColorsDialog::recompute);
    recompute();
}

ReduceColorsDialog::~ReduceColorsDialog()
{
    m_doc->clearPreview();
}

void ReduceColorsDialog::recompute()
{
    const Effect* quantize = Effects::find(QStringLiteral("quantize"));
    if (!quantize)
        return;
    const int colors = m_colors->currentData().toInt();
    bool transparent = false;
    for (int y = 0; y < m_source.height() && !transparent; ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(m_source.constScanLine(y));
        for (int x = 0; x < m_source.width(); ++x)
            if (qAlpha(row[x]) < 128) {
                transparent = true;
                break;
            }
    }
    ParamValues v = Effects::defaults(*quantize);
    // (Con transparencia, uno de los colores es el transparente.)
    v.insert(QStringLiteral("colors"), std::max(2, transparent ? colors - 1 : colors));
    v.insert(QStringLiteral("algorithm"), m_algorithm->currentData().toInt());
    v.insert(QStringLiteral("dither"), m_dither->value());
    const std::atomic_bool never{false};
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_quantized = Effects::apply(*quantize, m_source, Selection(), v, EffectContext(), never).convertToFormat(kLayerFormat);
    QApplication::restoreOverrideCursor();
    m_palette.clear();
    QSet<QRgb> seen;
    for (int y = 0; y < m_quantized.height() && m_palette.size() < 256; ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(m_quantized.constScanLine(y));
        for (int x = 0; x < m_quantized.width(); ++x) {
            if (qAlpha(row[x]) == 0)
                continue;
            if (!seen.contains(row[x])) {
                seen.insert(row[x]);
                m_palette << row[x];
            }
        }
    }
    m_edits.clear();
    applyEdits();
}

void ReduceColorsDialog::applyEdits()
{
    m_result = m_quantized;
    if (!m_edits.isEmpty())
        for (int y = 0; y < m_result.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(m_result.scanLine(y));
            for (int x = 0; x < m_result.width(); ++x) {
                const auto it = m_edits.constFind(row[x]);
                if (it != m_edits.constEnd())
                    row[x] = it.value();
            }
        }
    QList<QRgb> shown;
    for (QRgb c : std::as_const(m_palette))
        shown << m_edits.value(c, c);
    m_grid->setColors(shown);
    m_count->setText(m_palette.size() == 1 ? tr("1 color") : tr("%1 colores").arg(m_palette.size()));
    m_doc->setPreview(m_layer.get(), m_result);
}

void ReduceColorsDialog::editColor(int index)
{
    if (index < 0 || index >= m_palette.size())
        return;
    const QRgb original = m_palette[index];
    const QColor current = QColor::fromRgba(m_edits.value(original, original));
    const QColor chosen = QColorDialog::getColor(current, this, tr("Color de la paleta"));
    if (!chosen.isValid())
        return;
    QColor opaque = chosen;
    opaque.setAlpha(qAlpha(original));
    m_edits.insert(original, opaque.rgba());
    applyEdits();
}

void ReduceColorsDialog::sortPalette(bool byHue)
{
    std::stable_sort(m_palette.begin(), m_palette.end(), [this, byHue](QRgb a, QRgb b) {
        const QColor ca = QColor::fromRgba(m_edits.value(a, a)), cb = QColor::fromRgba(m_edits.value(b, b));
        if (byHue)
            return std::tuple(ca.hslHue(), ca.lightness()) < std::tuple(cb.hslHue(), cb.lightness());
        return ca.lightness() < cb.lightness();
    });
    applyEdits();
}

QList<QRgb> ReduceColorsDialog::paletteOrder() const
{
    QList<QRgb> order;
    for (QRgb c : m_palette)
        order << m_edits.value(c, c);
    return order;
}

#include "app/dialogs/ReduceColorsDialog.h"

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

// La paleta: los colores en filas de 16; un clic en uno lo cambia.
class PaletteGrid : public QWidget {
public:
    explicit PaletteGrid(QWidget* parent)
        : QWidget(parent)
    {
        setMouseTracking(true);
        setMinimumSize(sizeHint());
    }

    std::function<void(int)> onClicked;

    void setColors(const QList<QRgb>& colors)
    {
        m_colors = colors;
        setMinimumSize(sizeHint());
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        const int rows = std::max(1, int((m_colors.size() + kColumns - 1) / kColumns));
        return QSize(kColumns * kCell + 1, rows * kCell + 1);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        for (int i = 0; i < m_colors.size(); ++i) {
            const QRect r = cellRect(i);
            p.fillRect(r, QColor(m_colors[i]));
            p.setPen(i == m_hover ? palette().color(QPalette::Highlight) : palette().color(QPalette::Mid));
            p.drawRect(r.adjusted(0, 0, -1, -1));
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        const int i = cellAt(e->position().toPoint());
        if (i != m_hover) {
            m_hover = i;
            update();
        }
        if (i >= 0)
            setToolTip(QColor(m_colors[i]).name(QColor::HexRgb).toUpper());
    }

    void leaveEvent(QEvent*) override
    {
        m_hover = -1;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        const int i = cellAt(e->position().toPoint());
        if (e->button() == Qt::LeftButton && i >= 0 && onClicked)
            onClicked(i);
    }

private:
    static constexpr int kColumns = 16;
    static constexpr int kCell = 18;

    QRect cellRect(int i) const { return QRect((i % kColumns) * kCell, (i / kColumns) * kCell, kCell + 1, kCell + 1); }

    int cellAt(QPoint pos) const
    {
        for (int i = 0; i < m_colors.size(); ++i)
            if (cellRect(i).adjusted(0, 0, -1, -1).contains(pos))
                return i;
        return -1;
    }

    QList<QRgb> m_colors;
    int m_hover = -1;
};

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
    auto* byLight = new QPushButton(tr("Ordenar por brillo"), this);
    auto* byHue = new QPushButton(tr("Ordenar por matiz"), this);
    connect(byLight, &QPushButton::clicked, this, [this] { sortPalette(false); });
    connect(byHue, &QPushButton::clicked, this, [this] { sortPalette(true); });
    auto* sortRow = new QHBoxLayout;
    sortRow->addWidget(m_count, 1);
    sortRow->addWidget(byLight);
    sortRow->addWidget(byHue);

    auto* note = new QLabel(tr("Un clic en un color de la paleta lo cambia por otro. Al guardar como BMP, PNG o GIF de 8 "
                               "bits o menos, se usan estos colores."),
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

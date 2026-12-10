#include "app/tools/TextTool.h"
#include <vector>
#include <algorithm>
#include <QPushButton>
#include <QMessageBox>

#include "app/Animations.h"
#include "app/AppState.h"
#include "app/Canvas.h"
#include "app/GifEditor.h"
#include "app/Icons.h"
#include "app/tools/EditableSteps.h"
#include "app/tools/Handles.h"
#include "app/tools/ShapeTools.h"
#include "core/BlendMode.h"
#include "core/Raster.h"
#include "core/Zalgo.h"
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QClipboard>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QUndoStack>

#include <cmath>

namespace {

bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

// Posición del siguiente/anterior límite de palabra en la línea.
int wordRight(const QString& s, int col)
{
    const int n = int(s.size());
    while (col < n && !isWordChar(s[col]))
        ++col;
    while (col < n && isWordChar(s[col]))
        ++col;
    return col;
}

int wordLeft(const QString& s, int col)
{
    while (col > 0 && !isWordChar(s[col - 1]))
        --col;
    while (col > 0 && isWordChar(s[col - 1]))
        --col;
    return col;
}

} // namespace

namespace TextToolDetail {

// Texto, posición y opciones con los que se escribió.
struct TextState : ToolStepState {
    QPointF pos;
    QStringList lines;
};

} // namespace TextToolDetail

namespace {

using TextToolDetail::TextState;


// Paso del texto ("Texto", "Editar texto"): es el paso en vivo mientras se escribe y, al
// registrarlo, guarda el estado y la capa de antes para seguir editando al volver a él.
class TextStepCommand : public QUndoCommand, public EditableStep, public HistoryStep {
public:
    ToolId tool() const override { return ToolId::Text; }
    void set(LayerPtr layer, std::shared_ptr<const TextState> state, const QImage& base, const QRect& area)
    {
        m_layer = std::move(layer);
        m_state = std::move(state);
        m_base = base;
        m_area = area;
    }
    bool editable() const { return m_state && !m_base.isNull(); }
    const LayerPtr& layer() const { return m_layer; }
    const TextState& state() const { return *m_state; }
    const QImage& base() const { return m_base; }
    QRect area() const { return m_area; }
    qint64 memoryBytes() const override { return 0; }
    void releaseMemory() override
    {
        m_base = QImage();
        m_released = true;
    }

private:
    LayerPtr m_layer;
    std::shared_ptr<const TextState> m_state;
    QImage m_base;
    QRect m_area;
};

} // namespace

// Texto editable: lo que se recuerda de cada texto terminado.
struct TextToolDetail::TextRecord {
    std::weak_ptr<Layer> layer;
    const QUndoStack* stack = nullptr;
    // El paso del historial con el que quedó (si se deshace, el texto ya no está).
    const QUndoCommand* step = nullptr;
    QRect area;
    // Lo que había debajo y cómo quedó el área justo al terminarlo.
    QImage under;
    QImage drawn;
    std::shared_ptr<const TextState> state;
    // Ya cambiado como imagen la última vez que se miró el historial (TextTool::noteHistory).
    bool wasChanged = false;
    // Abierto de un archivo: no tiene paso en el historial (vive mientras viva su capa).
    bool loaded = false;
};

namespace {

using TextToolDetail::TextRecord;

std::vector<TextRecord>& textRecords()
{
    static std::vector<TextRecord> records;
    return records;
}

bool alive(const TextRecord& r)
{
    if (r.loaded)
        return !r.layer.expired() && r.stack;
    if (r.layer.expired() || !r.stack || !r.step)
        return false;
    for (int i = 0; i < r.stack->index(); ++i)
        if (r.stack->command(i) == r.step)
            return true;
    return false;
}

void pruneRecords()
{
    auto& list = textRecords();
    list.erase(std::remove_if(list.begin(), list.end(), [](const TextRecord& r) { return !alive(r); }), list.end());
}

// Si el área ya no es como quedó el texto (se pintó encima, se estiró, un efecto...).
bool changedAsImage(const TextRecord& r)
{
    const LayerPtr layer = r.layer.lock();
    return !layer || layer->image.copy(r.area) != r.drawn;
}

} // namespace

namespace {

QJsonArray colorJson(const QColor& c)
{
    return {c.red(), c.green(), c.blue(), c.alpha()};
}

QColor jsonColor(const QJsonValue& v, const QColor& fallback)
{
    const QJsonArray a = v.toArray();
    return a.size() == 4 ? QColor(std::clamp(a[0].toInt(), 0, 255), std::clamp(a[1].toInt(), 0, 255), std::clamp(a[2].toInt(), 0, 255),
                                  std::clamp(a[3].toInt(), 0, 255))
                         : fallback;
}

} // namespace

// (El mismo JSON que la versión web: TextTool.js.)
void TextTool::storeTexts(Document* doc)
{
    if (!doc)
        return;
    pruneRecords();
    for (int i = 0; i < doc->layerCount(); ++i) {
        const LayerPtr layer = doc->layerPtr(i);
        if (!layer)
            continue;
        QJsonArray texts;
        for (const TextRecord& r : textRecords()) {
            if (r.layer.lock() != layer || r.stack != doc->undoStack() || !r.state)
                continue;
            const TextState& st = *r.state;
            const ToolSettings& s = st.settings;
            QByteArray png;
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            r.under.save(&buffer, "PNG");
            texts.append(QJsonObject{
                {QStringLiteral("area"), QJsonArray{r.area.x(), r.area.y(), r.area.width(), r.area.height()}},
                {QStringLiteral("pos"), QJsonArray{st.pos.x(), st.pos.y()}},
                {QStringLiteral("text"), st.lines.join(QLatin1Char('\n'))},
                {QStringLiteral("primary"), colorJson(st.primary)},
                {QStringLiteral("secondary"), colorJson(st.secondary)},
                {QStringLiteral("fontFamily"), s.fontFamily},
                {QStringLiteral("fontSize"), s.fontSize},
                {QStringLiteral("fontMetric"), s.fontMetric == FontMetric::Fixed96 ? QStringLiteral("fixed96") : QStringLiteral("points")},
                {QStringLiteral("textRendering"), s.textRendering == TextRendering::SharpModern    ? QStringLiteral("sharpModern")
                                                  : s.textRendering == TextRendering::SharpClassic ? QStringLiteral("sharpClassic")
                                                                                                   : QStringLiteral("smooth")},
                {QStringLiteral("bold"), s.bold},
                {QStringLiteral("italic"), s.italic},
                {QStringLiteral("underline"), s.underline},
                {QStringLiteral("strikeout"), s.strikeout},
                {QStringLiteral("zalgo"), s.zalgo},
                {QStringLiteral("zalgoType"), s.zalgoType},
                {QStringLiteral("textAlign"), s.textAlign == TextAlign::Center  ? QStringLiteral("center")
                                              : s.textAlign == TextAlign::Right ? QStringLiteral("right")
                                                                                : QStringLiteral("left")},
                {QStringLiteral("antialias"), s.antialias},
                {QStringLiteral("blend"), blendModeOraName(s.blend)},
                {QStringLiteral("under"), QString::fromLatin1(png.toBase64())},
                {QStringLiteral("changed"), changedAsImage(r)}});
        }
        layer->editableTexts = texts.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(texts).toJson(QJsonDocument::Compact));
    }
}

void TextTool::adoptTexts(Document* doc)
{
    if (!doc)
        return;
    for (int i = 0; i < doc->layerCount(); ++i) {
        const LayerPtr layer = doc->layerPtr(i);
        if (!layer || layer->editableTexts.isEmpty())
            continue;
        const QJsonArray texts = QJsonDocument::fromJson(layer->editableTexts.toUtf8()).array();
        layer->editableTexts.clear();
        for (const QJsonValue& v : texts) {
            const QJsonObject o = v.toObject();
            const QJsonArray a = o.value(QLatin1String("area")).toArray();
            const QRect area(a.at(0).toInt(), a.at(1).toInt(), a.at(2).toInt(), a.at(3).toInt());
            QImage under;
            under.loadFromData(QByteArray::fromBase64(o.value(QLatin1String("under")).toString().toLatin1()), "PNG");
            if (area.isEmpty() || !layer->image.rect().contains(area) || under.size() != area.size())
                continue;
            auto st = std::make_shared<TextState>();
            st->settings = AppState::instance()->tools();
            ToolSettings& s = st->settings;
            s.fontFamily = o.value(QLatin1String("fontFamily")).toString(s.fontFamily);
            s.fontSize = std::clamp(o.value(QLatin1String("fontSize")).toDouble(s.fontSize), 1.0, 2000.0);
            s.fontMetric = o.value(QLatin1String("fontMetric")).toString() == QLatin1String("fixed96") ? FontMetric::Fixed96 : FontMetric::Points;
            const QString rendering = o.value(QLatin1String("textRendering")).toString();
            s.textRendering = rendering == QLatin1String("sharpModern")    ? TextRendering::SharpModern
                              : rendering == QLatin1String("sharpClassic") ? TextRendering::SharpClassic
                                                                           : TextRendering::Smooth;
            s.bold = o.value(QLatin1String("bold")).toBool();
            s.italic = o.value(QLatin1String("italic")).toBool();
            s.underline = o.value(QLatin1String("underline")).toBool();
            s.strikeout = o.value(QLatin1String("strikeout")).toBool();
            s.zalgo = o.value(QLatin1String("zalgo")).toBool();
            s.zalgoType = o.value(QLatin1String("zalgoType")).toInt(1);
            const QString align = o.value(QLatin1String("textAlign")).toString();
            s.textAlign = align == QLatin1String("center") ? TextAlign::Center : align == QLatin1String("right") ? TextAlign::Right : TextAlign::Left;
            s.antialias = o.value(QLatin1String("antialias")).toBool(true);
            s.blend = blendModeFromOra(o.value(QLatin1String("blend")).toString());
            st->primary = jsonColor(o.value(QLatin1String("primary")), Qt::black);
            st->secondary = jsonColor(o.value(QLatin1String("secondary")), Qt::white);
            const QJsonArray pos = o.value(QLatin1String("pos")).toArray();
            st->pos = QPointF(pos.at(0).toDouble(), pos.at(1).toDouble());
            st->lines = o.value(QLatin1String("text")).toString().split(QLatin1Char('\n'));
            TextRecord r;
            r.layer = layer;
            r.stack = doc->undoStack();
            r.area = area;
            r.under = under.convertToFormat(kLayerFormat);
            // (Si ya se había cambiado como imagen, sigue así: al volver a editarlo, el aviso.)
            r.drawn = o.value(QLatin1String("changed")).toBool() ? QImage() : layer->image.copy(area);
            r.state = st;
            r.wasChanged = r.drawn.isNull();
            r.loaded = true;
            textRecords().push_back(std::move(r));
        }
    }
}

namespace {

// Los textos del editor de GIF (la capa es el texto) ya cambiados como imagen la última vez que se
// miró el historial.
std::vector<std::pair<std::weak_ptr<Layer>, bool>>& gifTextStates()
{
    static std::vector<std::pair<std::weak_ptr<Layer>, bool>> list;
    return list;
}

} // namespace

bool TextTool::hasEditableText(Document* doc)
{
    if (!doc || !AppState::instance()->preferences().editableText || !doc->activeLayer())
        return false;
    pruneRecords();
    const LayerPtr layer = doc->activeLayerPtr();
    for (const TextRecord& r : textRecords())
        if (r.stack == doc->undoStack() && r.layer.lock() == layer && !changedAsImage(r))
            return true;
    return layer->props.gifText && GifEditor::textIntact(layer.get(), doc->size());
}

void TextTool::noteHistory(Document* doc)
{
    // Como GIMP, sin aviso: si el último paso cambió como imagen un texto que estaba intacto, ese
    // paso lo dice en el historial (con la herramienta Texto se puede volver a editar, con el aviso
    // de que se perderá lo hecho como imagen).
    if (!doc || !AppState::instance()->preferences().editableText)
        return;
    pruneRecords();
    QUndoStack* stack = doc->undoStack();
    bool converted = false;
    for (TextRecord& r : textRecords()) {
        if (r.stack != stack)
            continue;
        const bool now = changedAsImage(r);
        converted = converted || (now && !r.wasChanged);
        r.wasChanged = now;
    }
    // (Del editor de GIF, solo la capa activa: comprobarlo dibuja el texto.)
    auto& gif = gifTextStates();
    gif.erase(std::remove_if(gif.begin(), gif.end(), [](const auto& g) { return g.first.expired(); }), gif.end());
    const LayerPtr active = doc->activeLayerPtr();
    if (active && active->props.gifText) {
        const bool now = !GifEditor::textIntact(active.get(), doc->size());
        auto it = std::find_if(gif.begin(), gif.end(), [&active](const auto& g) { return g.first.lock() == active; });
        if (it == gif.end())
            gif.emplace_back(active, now);
        else {
            converted = converted || (now && !it->second);
            it->second = now;
        }
    }
    // Solo un paso nuevo (al rehacerlo ya lo lleva).
    const int index = stack->index();
    if (!converted || index == 0 || index != stack->count())
        return;
    auto* step = const_cast<QUndoCommand*>(stack->command(index - 1));
    const QString mark = tr("texto convertido en imagen");
    if (!step || step->text().contains(mark))
        return;
    const QString text = QStringLiteral("%1 (%2)").arg(step->text(), mark);
    HistoryIcons::registerIcon(text, HistoryIcons::iconFor(step->text()));
    step->setText(text);
}

bool TextTool::confirmTextReedit(QWidget* parent)
{
    QMessageBox ask(QMessageBox::Warning, tr("Editar el texto"), tr("Este texto se cambió como imagen."), QMessageBox::NoButton, parent);
    ask.setInformativeText(tr("Si lo vuelves a editar como texto, perderá todo lo que le hiciste como imagen (por ejemplo, "
                              "si lo estiraste): solo conservará el texto, su tamaño, su color y su posición."));
    QPushButton* edit = ask.addButton(tr("Editar como texto"), QMessageBox::AcceptRole);
    ask.addButton(QMessageBox::Cancel);
    ask.exec();
    return ask.clickedButton() == edit;
}

void TextTool::remember()
{
    // Al terminar un texto (con Texto editable): lo escrito, sus opciones, el área, lo que había
    // debajo y cómo quedó.
    if (!AppState::instance()->preferences().editableText || !m_edit.isActive() || m_lines.join(QString()).trimmed().isEmpty())
        return;
    Document* doc = m_edit.document();
    const LayerPtr layer = m_edit.layer();
    const QRect area = m_bounds.adjusted(-2, -2, 2, 2).toAlignedRect() & layer->image.rect();
    if (area.isEmpty())
        return;
    TextRecord r;
    r.layer = layer;
    r.stack = doc->undoStack();
    r.area = area;
    r.under = m_edit.before().copy(area);
    auto st = std::make_shared<TextState>();
    st->settings = AppState::instance()->tools();
    st->primary = AppState::instance()->primary();
    st->secondary = AppState::instance()->secondary();
    st->pos = m_pos;
    st->lines = m_lines;
    r.state = st;
    m_pendingRecord = std::make_shared<TextRecord>(std::move(r));
}

bool TextTool::reopen(Document* doc, const QPointF& pos)
{
    pruneRecords();
    auto& list = textRecords();
    auto find = [&](const LayerPtr& layer) {
        for (int i = int(list.size()) - 1; i >= 0; --i)
            if (list[i].layer.lock() == layer && list[i].stack == doc->undoStack() && list[i].area.contains(pos.toPoint()))
                return i;
        return -1;
    };
    // El texto de la capa activa; si ahí no hay, el de la capa visible más alta que tenga uno (como
    // GIMP: un clic en un texto lo edita y su capa pasa a ser la activa).
    LayerPtr layer = doc->activeLayerPtr();
    int found = find(layer);
    for (int k = doc->layerCount() - 1; found < 0 && k >= 0; --k) {
        const LayerPtr other = doc->layerPtr(k);
        if (other && other != layer && other->props.visible && (found = find(other)) >= 0) {
            layer = other;
            doc->setActiveIndex(k);
        }
    }
    for (int i = found; i >= 0; i = -1) {
        const TextRecord r = list[i];
        if (changedAsImage(r) && !confirmTextReedit(canvas()))
            return true;
        list.erase(list.begin() + i);
        // Lo de debajo en el sitio del texto; el resto de la capa, como está ahora.
        QImage base = layer->image.copy();
        {
            QPainter p(&base);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(r.area.topLeft(), r.under);
        }
        applyState(*r.state);
        m_edit.resume(doc, layer, base, r.area);
        m_pos = r.state->pos;
        m_lines = r.state->lines.isEmpty() ? QStringList{QString()} : r.state->lines;
        m_line = int(m_lines.size()) - 1;
        m_col = int(m_lines[m_line].size());
        m_preedit.clear();
        m_dragging = false;
        m_resumed = true;
        m_caretOn = true;
        m_blink.start();
        setInputMethodEnabled(true);
        render();
        changed();
        emit hintChanged(hint());
        return true;
    }
    return false;
}

void TextTool::applyState(const TextToolDetail::TextState& st)
{
    m_restoring = true;
    AppState::instance()->updateTools([&st](ToolSettings& s) {
        const ToolSettings& o = st.settings;
        s.fontFamily = o.fontFamily;
        s.fontSize = o.fontSize;
        s.bold = o.bold;
        s.italic = o.italic;
        s.underline = o.underline;
        s.zalgo = o.zalgo;
        s.zalgoType = o.zalgoType;
        s.strikeout = o.strikeout;
        s.textAlign = o.textAlign;
        s.fontMetric = o.fontMetric;
        s.textRendering = o.textRendering;
        s.antialias = o.antialias;
        s.blend = o.blend;
    });
    AppState::instance()->setPrimary(st.primary);
    AppState::instance()->setSecondary(st.secondary);
    m_restoring = false;
}

TextTool::TextTool(QObject* parent)
    : Tool(parent)
{
    m_blink.setInterval(530);
    // Sin animaciones el cursor no parpadea (como en paint.js).
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_caretOn = !m_caretOn || !Animations::enabled();
        repaint();
    });
    auto refresh = [this] {
        if (m_edit.isActive() && !m_restoring)
            changed();
    };
    connect(AppState::instance(), &AppState::toolSettingsChanged, this, refresh);
    connect(AppState::instance(), &AppState::colorsChanged, this, refresh);
}

QIcon TextTool::icon() const { return Icons::tool(QStringLiteral("text"), Icons::theme({"draw-text", "tool-text"})); }

QCursor TextTool::cursor() const
{
    if (Icons::cursorStyle() == Icons::CursorStyle::PaintNet)
        return Tool::cursor();
    return Icons::miniToolCursor(QStringLiteral("text"), true);
}

QString TextTool::hint() const
{
    return m_edit.isActive()
             ? tr("Escribe el texto. Flechas, Inicio y Fin mueven el cursor; arrastra el tirador o con el botón "
                  "derecho para moverlo. Esc o Terminar: aplicar.")
             : tr("Haz clic donde quieras empezar a escribir con el color principal.");
}

QFont TextTool::font() const
{
    const ToolSettings& s = AppState::instance()->tools();
    QFont f = s.fontFamily.isEmpty() ? QGuiApplication::font() : QFont(s.fontFamily);
    const double dpi = (s.fontMetric == FontMetric::Points && document()) ? document()->dpi() : 96.0;
    f.setPixelSize(std::max(1, int(std::lround(s.fontSize * dpi / 72.0))));
    f.setBold(s.bold);
    f.setItalic(s.italic);
    f.setUnderline(s.underline);
    f.setStrikeOut(s.strikeout);
    f.setStyleStrategy(s.antialias ? QFont::PreferAntialias : QFont::NoAntialias);
    switch (s.textRendering) {
    case TextRendering::Smooth: f.setHintingPreference(QFont::PreferNoHinting); break;
    case TextRendering::SharpModern: f.setHintingPreference(QFont::PreferVerticalHinting); break;
    case TextRendering::SharpClassic: f.setHintingPreference(QFont::PreferFullHinting); break;
    }
    return f;
}

void TextTool::setInputMethodEnabled(bool on)
{
    if (!canvas())
        return;
    canvas()->setAttribute(Qt::WA_InputMethodEnabled, on);
    QGuiApplication::inputMethod()->update(Qt::ImEnabled | Qt::ImCursorRectangle);
}

QStringList TextTool::displayLines() const
{
    QStringList lines = m_lines;
    if (!m_preedit.isEmpty())
        lines[m_line].insert(m_col, m_preedit);
    return lines;
}

qreal TextTool::lineLeft(const QFontMetricsF& fm, const QString& line) const
{
    const qreal w = fm.horizontalAdvance(line);
    switch (AppState::instance()->tools().textAlign) {
    case TextAlign::Left: return m_pos.x();
    case TextAlign::Center: return m_pos.x() - std::round(w / 2);
    case TextAlign::Right: return m_pos.x() - w;
    }
    return m_pos.x();
}

QPoint TextTool::positionAt(const QPointF& p) const
{
    const QFontMetricsF fm(font());
    const int line = std::clamp(int(std::floor((p.y() - m_pos.y()) / fm.lineSpacing())), 0, int(m_lines.size()) - 1);
    const QString& s = m_lines[line];
    const qreal x = p.x() - lineLeft(fm, s);
    int best = 0;
    qreal bestDist = std::abs(x);
    for (int c = 1; c <= s.size(); ++c) {
        const qreal d = std::abs(fm.horizontalAdvance(s.left(c)) - x);
        if (d < bestDist) {
            bestDist = d;
            best = c;
        }
    }
    return QPoint(best, line);
}

void TextTool::mousePress(const ToolEvent& e)
{
    Document* doc = document();
    if (!doc || !doc->activeLayer())
        return;
    if (m_edit.isActive()) {
        if (e.button == Qt::RightButton || Handles::hit(e.viewPos, moveIcon(), 11)) {
            m_dragging = true;
            m_grab = e.pos;
            return;
        }
        const qreal margin = QFontMetricsF(font()).height();
        if (e.button == Qt::LeftButton && m_bounds.adjusted(-margin, -margin, margin, margin).contains(e.pos)) {
            const QPoint at = positionAt(e.pos);
            m_col = at.x();
            m_line = at.y();
            touch();
            return;
        }
    }
    if (e.button != Qt::LeftButton)
        return;
    finish();
    if (AppState::instance()->preferences().editableText && reopen(doc, e.pos))
        return;
    m_edit.begin(doc, doc->activeLayerPtr());
    m_resumed = false;
    m_pos = QPointF(std::round(e.pos.x()), std::round(e.pos.y()));
    m_lines = QStringList{QString()};
    m_line = m_col = 0;
    m_preedit.clear();
    m_caretOn = true;
    m_blink.start();
    setInputMethodEnabled(true);
    render();
    emit hintChanged(hint());
}

void TextTool::mouseMove(const ToolEvent& e)
{
    if (m_dragging) {
        m_pos += e.pos - m_grab;
        m_grab = e.pos;
        render();
        return;
    }
    if (canvas())
        canvas()->setToolCursor(m_edit.isActive() && Handles::hit(e.viewPos, moveIcon(), 11) ? QCursor(Qt::SizeAllCursor)
                                                                                                : cursor());
}

void TextTool::mouseRelease(const ToolEvent&)
{
    if (m_dragging) {
        m_dragging = false;
        m_pos = QPointF(std::round(m_pos.x()), std::round(m_pos.y()));
        changed();
    }
}

void TextTool::insertText(const QString& text)
{
    if (!m_edit.isActive() || text.isEmpty())
        return;
    QString t = text;
    t.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    t.replace(QLatin1Char('\t'), QLatin1String("    "));
    const QStringList parts = t.split(QLatin1Char('\n'));
    QString& cur = m_lines[m_line];
    const QString tail = cur.mid(m_col);
    cur.truncate(m_col);
    cur += parts.first();
    for (int i = 1; i < parts.size(); ++i)
        m_lines.insert(++m_line, parts[i]);
    m_col = int(m_lines[m_line].size());
    m_lines[m_line] += tail;
    changed();
}

bool TextTool::keyPress(QKeyEvent* e)
{
    if (!m_edit.isActive())
        return false;
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    QString& cur = m_lines[m_line];
    switch (e->key()) {
    case Qt::Key_Escape:
        finish();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (ctrl) {
            finish();
            return true;
        }
        m_lines.insert(m_line + 1, cur.mid(m_col));
        m_lines[m_line].truncate(m_col);
        ++m_line;
        m_col = 0;
        changed();
        return true;
    case Qt::Key_Backspace:
        if (m_col > 0) {
            int from = ctrl ? wordLeft(cur, m_col) : m_col - 1;
            if (!ctrl && from > 0 && cur[from].isLowSurrogate())
                --from;
            cur.remove(from, m_col - from);
            m_col = from;
        } else if (m_line > 0) {
            m_col = int(m_lines[m_line - 1].size());
            m_lines[m_line - 1] += cur;
            m_lines.removeAt(m_line--);
        }
        changed();
        return true;
    case Qt::Key_Delete:
        if (m_col < cur.size()) {
            int to = ctrl ? wordRight(cur, m_col) : m_col + 1;
            if (!ctrl && to < cur.size() && cur[to].isLowSurrogate())
                ++to;
            cur.remove(m_col, to - m_col);
        } else if (m_line + 1 < m_lines.size()) {
            cur += m_lines[m_line + 1];
            m_lines.removeAt(m_line + 1);
        }
        changed();
        return true;
    case Qt::Key_Left:
        if (m_col > 0)
            m_col = ctrl ? wordLeft(cur, m_col) : m_col - (m_col > 1 && cur[m_col - 1].isLowSurrogate() ? 2 : 1);
        else if (m_line > 0)
            m_col = int(m_lines[--m_line].size());
        touch();
        return true;
    case Qt::Key_Right:
        if (m_col < cur.size())
            m_col = ctrl ? wordRight(cur, m_col) : m_col + (cur[m_col].isHighSurrogate() ? 2 : 1);
        else if (m_line + 1 < m_lines.size()) {
            ++m_line;
            m_col = 0;
        }
        touch();
        return true;
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int target = m_line + (e->key() == Qt::Key_Up ? -1 : 1);
        if (target >= 0 && target < m_lines.size()) {
            const QRectF c = caretRect();
            const QPoint at = positionAt(QPointF(c.left(), c.top() + (target - m_line + 0.5) * c.height()));
            m_line = target;
            m_col = at.x();
        }
        touch();
        return true;
    }
    case Qt::Key_Home:
        if (ctrl)
            m_line = 0;
        m_col = 0;
        touch();
        return true;
    case Qt::Key_End:
        if (ctrl)
            m_line = int(m_lines.size()) - 1;
        m_col = int(m_lines[m_line].size());
        touch();
        return true;
    case Qt::Key_Tab:
        return true;
    case Qt::Key_V:
        if (ctrl) {
            insertText(QGuiApplication::clipboard()->text());
            return true;
        }
        break;
    default:
        break;
    }
    const QString t = e->text();
    if (!t.isEmpty() && !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) && t.front().isPrint()) {
        insertText(t);
        return true;
    }
    return false;
}

void TextTool::inputMethod(QInputMethodEvent* e)
{
    if (!m_edit.isActive())
        return;
    m_preedit = e->preeditString();
    if (!e->commitString().isEmpty())
        insertText(e->commitString());
    else
        render();
}

void TextTool::touch()
{
    m_caretOn = true;
    m_blink.start();
    ensureCaretVisible();
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    repaint();
}

void TextTool::render()
{
    const ToolSettings& s = AppState::instance()->tools();
    const QFont f = font();
    const QFontMetricsF fm(f);
    const QStringList lines = displayLines();
    const qreal ls = fm.lineSpacing();

    // Zalgo: las mismas letras con sus marcas (no ocupan ancho: el cursor y la alineación son los de
    // siempre); cada letra lleva siempre las mismas, según su sitio.
    QStringList drawn = lines;
    if (s.zalgo)
        for (int i = 0; i < drawn.size(); ++i)
            drawn[i] = Zalgo::apply(lines[i], Zalgo::Type(s.zalgoType), quint32(i) * 7919u);

    QRectF bounds(m_pos, QSizeF(1, ls));
    for (int i = 0; i < lines.size(); ++i) {
        const qreal left = lineLeft(fm, lines[i]);
        const QPointF origin(left, m_pos.y() + fm.ascent() + i * ls);
        bounds |= fm.boundingRect(lines[i]).translated(origin);
        bounds |= QRectF(left, m_pos.y() + i * ls, fm.horizontalAdvance(lines[i]), ls);
        if (s.zalgo && drawn[i] != lines[i]) {
            // Las marcas suben y bajan mucho más que la línea.
            QPainterPath outline;
            outline.addText(origin, f, drawn[i]);
            bounds |= outline.boundingRect();
        }
    }
    m_bounds = bounds;

    const AppState* app = AppState::instance();
    renderVector(m_edit, bounds.adjusted(-2, -2, 2, 2).toAlignedRect(), [&](QPainter& p, bool coverage) {
        p.setRenderHint(QPainter::TextAntialiasing, s.antialias);
        p.setFont(f);
        p.setPen(QPen(coverage ? QBrush(Qt::black) : Raster::patternBrush(0, app->primary(), app->secondary()), 1));
        for (int i = 0; i < lines.size(); ++i)
            p.drawText(QPointF(lineLeft(fm, lines[i]), m_pos.y() + fm.ascent() + i * ls), drawn[i]);
    });
    touch();
}

QRectF TextTool::caretRect() const
{
    const QFontMetricsF fm(font());
    const QStringList lines = displayLines();
    const QString& line = lines[m_line];
    const qreal x = lineLeft(fm, line) + fm.horizontalAdvance(line.left(m_col + int(m_preedit.size())));
    return QRectF(x, m_pos.y() + m_line * fm.lineSpacing(), 1, fm.lineSpacing());
}

QRectF TextTool::inputCursorRect() const
{
    if (!m_edit.isActive() || !canvas())
        return {};
    return canvas()->imageToView(caretRect());
}

QPointF TextTool::moveIcon() const
{
    // Debajo y a la derecha del final del texto, como el tirador de Paint.NET.
    return Handles::moveIconPos(canvas()->imageToView(m_bounds));
}

void TextTool::ensureCaretVisible()
{
    if (!canvas())
        return;
    const QRectF c = canvas()->imageToView(caretRect()).adjusted(-20, -20, 20, 20);
    const QRectF view = canvas()->viewport()->rect();
    QPointF d;
    if (c.right() > view.right())
        d.rx() = c.right() - view.right();
    else if (c.left() < view.left())
        d.rx() = c.left() - view.left();
    if (c.bottom() > view.bottom())
        d.ry() = c.bottom() - view.bottom();
    else if (c.top() < view.top())
        d.ry() = c.top() - view.top();
    if (!d.isNull())
        canvas()->scrollByView(d);
}

void TextTool::paintOverlay(QPainter& p)
{
    if (!m_edit.isActive())
        return;
    const QRectF box = canvas()->imageToView(m_bounds.adjusted(-3, -3, 3, 3));
    p.setPen(QPen(QColor(0, 120, 215), 0, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRect(box);
    if (m_caretOn) {
        const QRectF c = canvas()->imageToView(caretRect());
        p.fillRect(QRectF(c.left(), c.top(), std::max(1.5, canvas()->scale()), c.height()), QColor(0, 120, 215));
    }
    Handles::draw(p, moveIcon(), Handles::Shape::Move);
}

void TextTool::changed()
{
    // Lo escrito aparece en el historial al momento ("Editar texto" si se retomó).
    render();
    if ((m_lines.join(QString()).isEmpty() && !m_resumed) || m_edit.liveStep())
        return;
    m_pushing = true;
    m_edit.showInHistory(m_resumed ? tr("Editar texto") : name(), QStringLiteral("text"), new TextStepCommand);
    m_pushing = false;
}

bool TextTool::commitLive()
{
    // Registra el paso en vivo con el estado para retomarlo; la edición sigue abierta desde él.
    Document* doc = m_edit.document();
    const LayerPtr layer = m_edit.layer();
    const QImage base = m_edit.before();
    const QRect area = m_edit.touchedArea();
    QString text = m_resumed ? tr("Editar texto") : name();
    if (auto* step = dynamic_cast<TextStepCommand*>(m_edit.liveStep())) {
        auto st = std::make_shared<TextState>();
        st->settings = AppState::instance()->tools();
        st->primary = AppState::instance()->primary();
        st->secondary = AppState::instance()->secondary();
        st->pos = m_pos;
        st->lines = m_lines;
        step->set(layer, st, base, area);
        text = step->text();
    }
    // Sin paso en vivo (retomado sin cambios) solo se registra lo que haya cambiado.
    m_pushing = true;
    const bool done = m_edit.commit(text, QStringLiteral("text"));
    m_pushing = false;
    m_edit.resume(doc, layer, base, area);
    m_resumed = true;
    return done;
}

void TextTool::leave()
{
    m_edit.detach();
    m_lines.clear();
    m_preedit.clear();
    m_dragging = false;
    m_resumed = false;
    m_blink.stop();
    setInputMethodEnabled(false);
    emit hintChanged(hint());
    repaint();
}

void TextTool::finish()
{
    if (!m_edit.isActive())
        return;
    m_preedit.clear();
    m_dragging = false;
    if (m_lines.join(QString()).trimmed().isEmpty() && !m_resumed) {
        m_edit.cancel();
    } else {
        render();
        Document* doc = m_edit.document();
        remember();
        const LayerPtr layer = m_edit.layer();
        if (commitLive()) {
            const QString text = tr("Finalizar texto");
            HistoryIcons::registerIcon(text, QStringLiteral("text"));
            m_pushing = true;
            doc->undoStack()->push(new QUndoCommand(text));
            m_pushing = false;
        }
        // Texto editable: queda recordado con el último paso (si se deshace, se olvida).
        if (m_pendingRecord) {
            const QUndoStack* stack = doc->undoStack();
            m_pendingRecord->step = stack->index() > 0 ? stack->command(stack->index() - 1) : nullptr;
            m_pendingRecord->drawn = layer->image.copy(m_pendingRecord->area);
            if (m_pendingRecord->step)
                textRecords().push_back(*m_pendingRecord);
            m_pendingRecord.reset();
        }
    }
    leave();
}

void TextTool::beforeHistoryJump()
{
    // Lo escrito se registra; el historial decide si se retoma.
    if (!m_edit.liveStep())
        return;
    m_preedit.clear();
    render();
    commitLive();
}

void TextTool::historyChanged()
{
    if (m_pushing)
        return;
    Document* doc = document();
    const QUndoStack* stack = doc ? doc->undoStack() : nullptr;
    const auto* step = stack && stack->index() > 0 ? dynamic_cast<const TextStepCommand*>(stack->command(stack->index() - 1))
                                                   : nullptr;
    if (!step || !step->editable()) {
        if (m_edit.isActive())
            leave();
        return;
    }
    // Se vuelve a un texto: su fuente, opciones y colores (que pasan a ser los actuales), y el
    // cursor al final para seguir escribiendo.
    const TextState& st = step->state();
    applyState(st);
    m_edit.resume(doc, step->layer(), step->base(), step->area());
    m_pos = st.pos;
    m_lines = st.lines.isEmpty() ? QStringList{QString()} : st.lines;
    m_line = int(m_lines.size()) - 1;
    m_col = int(m_lines[m_line].size());
    m_preedit.clear();
    m_dragging = false;
    m_resumed = true;
    m_caretOn = true;
    m_blink.start();
    setInputMethodEnabled(true);
    render();
    emit hintChanged(hint());
}

void TextTool::deactivate()
{
    finish();
    Tool::deactivate();
}

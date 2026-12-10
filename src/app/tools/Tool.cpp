#include "app/tools/Tool.h"

#include "app/Canvas.h"
#include "app/Icons.h"

#include <QHash>
#include <QSet>

#include <cmath>

QPoint ToolEvent::pixel() const
{
    return QPoint(int(std::floor(pos.x())), int(std::floor(pos.y())));
}

Document* Tool::document() const
{
    return m_canvas ? m_canvas->document() : nullptr;
}

void Tool::repaint() const
{
    if (m_canvas)
        m_canvas->updateOverlay();
}

void Tool::notice(const QString& text) const
{
    if (m_canvas)
        m_canvas->showNotice(text);
}

QCursor Tool::cursor() const
{
    // Estilo Paint.NET: sus cursores en pixel art (la cruz sola en las que dibujan con el contorno
    // del pincel o de la forma); las dos de mover usan el puntero de mover del sistema.
    if (Icons::cursorStyle() == Icons::CursorStyle::PaintNet) {
        static const QHash<int, QString> pixel{
            {int(ToolId::RectSelect), QStringLiteral("rectselect")},
            {int(ToolId::LassoSelect), QStringLiteral("cross")},
            {int(ToolId::EllipseSelect), QStringLiteral("ellipseselect")},
            {int(ToolId::Zoom), QStringLiteral("zoom")},
            {int(ToolId::MagicWand), QStringLiteral("magicwand")},
            {int(ToolId::PaintBucket), QStringLiteral("paintbucket")},
            {int(ToolId::Gradient), QStringLiteral("cross")},
            {int(ToolId::Paintbrush), QStringLiteral("cross")},
            {int(ToolId::Eraser), QStringLiteral("eraser")},
            {int(ToolId::Pencil), QStringLiteral("pencil")},
            {int(ToolId::ColorPicker), QStringLiteral("colorpicker")},
            {int(ToolId::CloneStamp), QStringLiteral("clonestamp")},
            {int(ToolId::Recolor), QStringLiteral("recolor")},
            {int(ToolId::Text), QStringLiteral("text")},
            {int(ToolId::Line), QStringLiteral("cross")},
            {int(ToolId::Shapes), QStringLiteral("cross")},
            {int(ToolId::MagneticLasso), QStringLiteral("cross")},
            {int(ToolId::ObjectSelection), QStringLiteral("rectselect")},
            {int(ToolId::Patch), QStringLiteral("cross")},
            {int(ToolId::Remove), QStringLiteral("cross")},
            {int(ToolId::HealingBrush), QStringLiteral("cross")},
            {int(ToolId::SpotHealing), QStringLiteral("cross")},
            {int(ToolId::Blur), QStringLiteral("cross")},
            {int(ToolId::Sharpen), QStringLiteral("cross")},
            {int(ToolId::Dodge), QStringLiteral("cross")},
            {int(ToolId::Burn), QStringLiteral("cross")},
        };
        if (id() == ToolId::MoveSelected || id() == ToolId::MoveSelection)
            return QCursor(Qt::SizeAllCursor);
        if (const auto it = pixel.constFind(int(id())); it != pixel.cend())
            return Icons::pixelCursor(*it);
    }
    static const QHash<int, QString> names{
        {int(ToolId::RectSelect), QStringLiteral("rectangleselect")},
        {int(ToolId::MoveSelected), QStringLiteral("moveselectedpixels")},
        {int(ToolId::LassoSelect), QStringLiteral("lassoselect")},
        {int(ToolId::MoveSelection), QStringLiteral("moveselection")},
        {int(ToolId::EllipseSelect), QStringLiteral("ellipseselect")},
        {int(ToolId::Zoom), QStringLiteral("zoom")},
        {int(ToolId::MagicWand), QStringLiteral("magicwand")},
        {int(ToolId::PaintBucket), QStringLiteral("paintbucket")},
        {int(ToolId::Gradient), QStringLiteral("gradient")},
        {int(ToolId::Paintbrush), QStringLiteral("paintbrush")},
        {int(ToolId::Eraser), QStringLiteral("eraser")},
        {int(ToolId::Pencil), QStringLiteral("pencil")},
        {int(ToolId::ColorPicker), QStringLiteral("colorpicker")},
        {int(ToolId::CloneStamp), QStringLiteral("clonestamp")},
        {int(ToolId::Recolor), QStringLiteral("recolor")},
        {int(ToolId::Line), QStringLiteral("linecurve")},
        {int(ToolId::Shapes), QStringLiteral("shapes")},
        {int(ToolId::MagneticLasso), QStringLiteral("magneticlasso")},
        {int(ToolId::ObjectSelection), QStringLiteral("objectselection")},
        {int(ToolId::Remove), QStringLiteral("remove")},
        {int(ToolId::Patch), QStringLiteral("patch")},
        {int(ToolId::HealingBrush), QStringLiteral("healingbrush")},
        {int(ToolId::SpotHealing), QStringLiteral("spothealing")},
        {int(ToolId::Blur), QStringLiteral("blurtool")},
        {int(ToolId::Sharpen), QStringLiteral("sharpentool")},
        {int(ToolId::Dodge), QStringLiteral("dodgetool")},
        {int(ToolId::Burn), QStringLiteral("burntool")},
    };
    // Como en Paint.NET, con estas se sigue viendo el puntero y el icono va a su lado en miniatura.
    static const QSet<int> mini{int(ToolId::RectSelect), int(ToolId::LassoSelect), int(ToolId::EllipseSelect),
                                int(ToolId::Gradient), int(ToolId::Line), int(ToolId::MagneticLasso),
                                int(ToolId::ObjectSelection), int(ToolId::Patch)};
    const auto it = names.constFind(int(id()));
    if (it == names.cend())
        return QCursor(Qt::CrossCursor);
    return mini.contains(int(id())) ? Icons::miniToolCursor(*it) : Icons::toolCursor(*it);
}

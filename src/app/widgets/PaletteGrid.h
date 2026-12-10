#pragma once

#include "core/Raster.h"

#include <QColor>
#include <QMouseEvent>
#include <QPainter>
#include <QWidget>

#include <functional>

// La paleta de una imagen con paleta: los colores en filas de 16. Un clic en uno avisa (onClicked);
// arrastrar uno sobre otro los intercambia (onSwapped), para ordenarla a mano. Con 'markFirst', el
// primero lleva el damero de lo transparente en una esquina (el índice 0 de los tiles).
class PaletteGrid : public QWidget {
public:
    explicit PaletteGrid(QWidget* parent)
        : QWidget(parent)
    {
        setMouseTracking(true);
        setMinimumSize(sizeHint());
    }

    std::function<void(int)> onClicked;
    std::function<void(int, int)> onSwapped;
    bool markFirst = false;

    void setColors(const QList<QRgb>& colors)
    {
        m_colors = colors;
        setMinimumSize(sizeHint());
        updateGeometry();
        update();
    }
    const QList<QRgb>& colors() const { return m_colors; }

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
            if (qAlpha(m_colors[i]) < 255)
                p.fillRect(r, QBrush(Raster::checkerboard(4)));
            p.fillRect(r, QColor::fromRgba(m_colors[i]));
            if (i == 0 && markFirst) {
                const QRect corner(r.right() - 7, r.top() + 1, 7, 7);
                p.fillRect(corner, QBrush(Raster::checkerboard(2)));
            }
            const bool target = m_pressed >= 0 && m_dragging && i == m_hover;
            p.setPen(i == m_hover || i == m_pressed ? palette().color(QPalette::Highlight) : palette().color(QPalette::Mid));
            p.drawRect(r.adjusted(0, 0, -1, -1));
            if (target)
                p.drawRect(r.adjusted(1, 1, -2, -2));
        }
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) {
            m_pressed = cellAt(e->position().toPoint());
            m_pressPos = e->position().toPoint();
            m_dragging = false;
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        const int i = cellAt(e->position().toPoint());
        if (m_pressed >= 0 && (e->position().toPoint() - m_pressPos).manhattanLength() > 4 && onSwapped) {
            m_dragging = true;
            setCursor(Qt::ClosedHandCursor);
        }
        if (i != m_hover) {
            m_hover = i;
            update();
        }
        if (i >= 0)
            setToolTip(QStringLiteral("%1  ·  %2").arg(i).arg(QColor(m_colors[i]).name(QColor::HexRgb).toUpper()));
    }

    void leaveEvent(QEvent*) override
    {
        m_hover = -1;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        const int i = cellAt(e->position().toPoint());
        const int from = m_pressed;
        const bool dragged = m_dragging;
        m_pressed = -1;
        m_dragging = false;
        unsetCursor();
        update();
        if (e->button() != Qt::LeftButton || i < 0)
            return;
        if (dragged) {
            if (from >= 0 && from != i && onSwapped)
                onSwapped(from, i);
        } else if (onClicked) {
            onClicked(i);
        }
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
    int m_pressed = -1;
    QPoint m_pressPos;
    bool m_dragging = false;
};

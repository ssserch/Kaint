#pragma once

#include <QEvent>
#include <QFontMetrics>
#include <QLabel>
#include <QProgressDialog>
#include <QResizeEvent>
#include <QShowEvent>

#include <algorithm>

// QProgressDialog con la barra de título de Kaint (WindowFrame): Qt coloca el texto desde arriba
// del todo, sin contar el margen de la barra de título, y quedaba encima del título. Aquí el texto
// empieza debajo de ella y la ventana es lo bastante ancha para que se lea su título.
class ProgressDialog : public QProgressDialog {
public:
    using QProgressDialog::QProgressDialog;

    QSize sizeHint() const override
    {
        QSize s = QProgressDialog::sizeHint();
        const QMargins m = contentsMargins();
        s.rheight() += m.top() + m.bottom();
        s.rwidth() += m.left() + m.right();
        // El título entero, con sitio para el botón de cerrar.
        s.setWidth(std::max(s.width(), QFontMetrics(font()).horizontalAdvance(windowTitle()) + 120));
        return s;
    }

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QProgressDialog::resizeEvent(e);
        placeLabel();
    }
    void showEvent(QShowEvent* e) override
    {
        QProgressDialog::showEvent(e);
        if (width() < sizeHint().width() || height() < sizeHint().height())
            resize(size().expandedTo(sizeHint()));
        placeLabel();
    }
    void changeEvent(QEvent* e) override
    {
        QProgressDialog::changeEvent(e);
        if (e->type() == QEvent::StyleChange || e->type() == QEvent::ContentsRectChange) {
            if (isVisible() && (width() < sizeHint().width() || height() < sizeHint().height()))
                resize(size().expandedTo(sizeHint()));
            placeLabel();
        }
    }

private:
    void placeLabel()
    {
        const QMargins m = contentsMargins();
        QLabel* label = findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly);
        if (!label)
            return;
        QRect r = label->geometry();
        const int top = m.top() + 4;
        if (r.top() < top) {
            r.setTop(top);
            label->setGeometry(r.adjusted(m.left(), 0, -m.right(), 0));
        }
    }
};

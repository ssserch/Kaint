#pragma once

#include <QApplication>
#include <QInputDevice>
#include <QMouseEvent>
#include <QPointer>
#include <QTouchEvent>
#include <QWidget>

#include <functional>

// Las ventanas pequeñas que se quedan abiertas mientras se dibuja (la del suavizado y la de
// «Avanzado…», estilo «una ventana que aparece y desaparece con cada clic»): con el dedo se cierran
// al tocar fuera de ellas y de su botón, como un menú (1.3.1: en Kaint.App no había forma de
// cerrarlas sin volver al botón). En Android, siempre; en el escritorio, solo si el toque viene de
// una pantalla táctil: con el ratón siguen abiertas mientras se pinta, como antes.
class OutsideCloser : public QObject {
public:
    OutsideCloser(QWidget* window, QWidget* anchor, std::function<void()> close)
        : QObject(window)
        , m_window(window)
        , m_anchor(anchor)
        , m_close(std::move(close))
    {
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        Q_UNUSED(watched);
        if (!m_window || !m_window->isVisible())
            return false;
        QPoint global;
        bool touch = false;
        switch (e->type()) {
        case QEvent::MouseButtonPress: {
            auto* m = static_cast<QMouseEvent*>(e);
            global = m->globalPosition().toPoint();
            touch = m->device() && m->device()->type() == QInputDevice::DeviceType::TouchScreen;
            break;
        }
        case QEvent::TouchBegin: {
            auto* t = static_cast<QTouchEvent*>(e);
            if (t->points().isEmpty())
                return false;
            global = t->points().first().globalPosition().toPoint();
            touch = true;
            break;
        }
        default:
            return false;
        }
#ifndef Q_OS_ANDROID
        if (!touch)
            return false;
#else
        Q_UNUSED(touch);
#endif
        if (m_window->rect().contains(m_window->mapFromGlobal(global)))
            return false;
        if (m_anchor && m_anchor->isVisible() && m_anchor->rect().contains(m_anchor->mapFromGlobal(global)))
            return false;
        // Un menú o una lista que se abrió desde la ventana (sus desplegables) no cuenta como fuera.
        if (QWidget* popup = QApplication::activePopupWidget(); popup && popup->rect().contains(popup->mapFromGlobal(global)))
            return false;
        m_close();
        return false;
    }

private:
    QPointer<QWidget> m_window;
    QPointer<QWidget> m_anchor;
    std::function<void()> m_close;
};

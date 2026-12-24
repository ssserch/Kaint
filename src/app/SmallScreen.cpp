#include "app/SmallScreen.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPainter>
#include <QRadioButton>
#include <QStyle>
#include <QStyleOptionButton>
#include <QApplication>
#include <QPlainTextEdit>
#include <QScroller>
#include <QScrollerProperties>
#include <QTextEdit>
#include <QBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHoverEvent>
#include <QInputDevice>
#include <QMouseEvent>
#include <QPointer>
#include <QScreen>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QWindow>

#include <algorithm>

namespace {

constexpr int kMargin = 8;

QRect available(const QWidget* w)
{
    const QScreen* s = w->screen() ? w->screen() : QGuiApplication::primaryScreen();
    QRect area = s ? s->availableGeometry() : QRect();
    // Android (kaint.app) dibuja la ventana de borde a borde: la barra de estado, la de navegación y
    // el recorte de la cámara tapaban lo de arriba y lo de abajo de las ventanas largas, que no se
    // veían enteras (1.3.1). Lo que tapan, según la ventana principal (ocupa la pantalla).
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    // (QWindow::safeAreaMargins() es de Qt 6.9: la AppImage y Debian compilan con Qt 6.8, que no lo
    // tiene; allí basta la zona disponible de la pantalla, porque solo Android dibuja de borde a borde.)
    const QWidget* main = w->parentWidget() ? w->parentWidget()->window() : QApplication::activeWindow();
    if (!main || main == w)
        for (QWidget* top : QApplication::topLevelWidgets())
            if (top != w && top->isVisible() && !qobject_cast<QDialog*>(top) && top->windowHandle()) {
                main = top;
                break;
            }
    if (main && main != w && main->windowHandle() && area.isValid()) {
        const QMargins safe = main->windowHandle()->safeAreaMargins();
        // (En coordenadas de la ventana principal: solo lo que cae dentro de la zona disponible.)
        const QRect frame = main->geometry();
        const QRect covered = frame.marginsRemoved(safe);
        if (!safe.isNull() && covered.isValid())
            area = area.intersected(covered);
    }
#endif
    return area;
}

// Lo de dentro de la ventana, en un área con desplazamiento; los botones de abajo (Aceptar,
// Cerrar...), fuera, siempre a la vista.
void wrapInScroll(QWidget* dialog)
{
    QLayout* layout = dialog->layout();
    if (!layout || dialog->property("kaintScrollWrapped").toBool())
        return;
    QWidget* buttons = nullptr;
    if (auto* box = qobject_cast<QBoxLayout*>(layout); box && box->count() > 1)
        if (QWidget* last = box->itemAt(box->count() - 1)->widget(); qobject_cast<QDialogButtonBox*>(last)) {
            box->removeWidget(last);
            buttons = last;
        }
    // Qt pasa el diseño (con sus controles) a la ventana nueva; si no pudiera, todo se queda como estaba.
    auto* inner = new QWidget(dialog);
    inner->setLayout(layout);
    if (inner->layout() != layout) {
        delete inner;
        if (buttons)
            if (auto* box = qobject_cast<QBoxLayout*>(layout))
                box->addWidget(buttons);
        return;
    }
    dialog->setProperty("kaintScrollWrapped", true);
    auto* scroll = new QScrollArea(dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setWidget(inner);
    auto* outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(0, 0, 0, buttons ? 8 : 0);
    outer->setSpacing(6);
    outer->addWidget(scroll, 1);
    if (buttons) {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(8, 0, 8, 0);
        row->addWidget(buttons);
        outer->addLayout(row);
    }
}

// Las listas y páginas con desplazamiento se arrastran con el dedo (con inercia), como en Kaint.APK de
// JavaScript: en Android solo se podía mover su barra, finísima (la Configuración no se dejaba
// desplazar). No en las que tienen arrastres propios: el lienzo, la línea de tiempo del editor de GIF
// (propiedad «kaintNoKinetic»), las listas que se ordenan arrastrando ni las listas desplegables.
bool kineticWanted(QObject* o)
{
    auto* area = qobject_cast<QAbstractScrollArea*>(o);
    if (!area || area->property("kaintKinetic").toBool() || area->property("kaintNoKinetic").toBool())
        return false;
    if (area->window() && area->window()->inherits("QComboBoxPrivateContainer"))
        return false;
    if (qobject_cast<QScrollArea*>(area))
        return true;
    if (auto* view = qobject_cast<QAbstractItemView*>(area))
        return !view->dragEnabled();
    if (auto* text = qobject_cast<QTextEdit*>(area))
        return text->isReadOnly();
    if (auto* text = qobject_cast<QPlainTextEdit*>(area))
        return text->isReadOnly();
    return false;
}

bool kineticEnabled()
{
#ifdef KAINT_ANDROID
    return true;
#else
    static const bool on = qEnvironmentVariableIsSet("KAINT_KINETIC");
    return on;
#endif
}

void makeKinetic(QAbstractScrollArea* area)
{
    area->setProperty("kaintKinetic", true);
    if (auto* view = qobject_cast<QAbstractItemView*>(area)) {
        view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    }
    QScroller::grabGesture(area->viewport(), QScroller::LeftMouseButtonGesture);
    QScrollerProperties props = QScroller::scroller(area->viewport())->scrollerProperties();
    props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy, QScrollerProperties::OvershootAlwaysOff);
    props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy, QScrollerProperties::OvershootWhenScrollable);
    props.setScrollMetric(QScrollerProperties::MousePressEventDelay, 0.12);
    QScroller::scroller(area->viewport())->setScrollerProperties(props);
}

// Casillas y botones de opción con el texto en varias líneas: el mismo control (otras partes de
// Kaint lo cambian de sitio o lo buscan), dibujado aquí con el texto partido y con el alto que pida
// ese texto con su ancho.
class WrapPainter : public QObject {
public:
    using QObject::QObject;

    static QStyleOptionButton option(const QAbstractButton* button)
    {
        QStyleOptionButton opt;
        opt.initFrom(button);
        if (button->isDown())
            opt.state |= QStyle::State_Sunken;
        const auto* check = qobject_cast<const QCheckBox*>(button);
        if (check && check->checkState() == Qt::PartiallyChecked)
            opt.state |= QStyle::State_NoChange;
        else
            opt.state |= button->isChecked() ? QStyle::State_On : QStyle::State_Off;
        return opt;
    }

    static bool radio(const QAbstractButton* button) { return qobject_cast<const QRadioButton*>(button) != nullptr; }

    // Dónde va el texto: a la derecha de la casilla, en todo el ancho que quede.
    static QRect textRect(const QAbstractButton* button)
    {
        const QStyleOptionButton opt = option(button);
        const QStyle* style = button->style();
        const QRect indicator = style->subElementRect(radio(button) ? QStyle::SE_RadioButtonIndicator : QStyle::SE_CheckBoxIndicator, &opt, button);
        const int spacing = style->pixelMetric(radio(button) ? QStyle::PM_RadioButtonLabelSpacing : QStyle::PM_CheckBoxLabelSpacing, &opt, button);
        return QRect(indicator.right() + 1 + spacing, 1, std::max(20, button->width() - indicator.right() - 1 - spacing - 2), button->height() - 2);
    }

    static QString text(const QAbstractButton* button) { return button->text(); }

    static void fitHeight(QAbstractButton* button)
    {
        const QRect r = textRect(button);
        const int textHeight = button->fontMetrics()
                                   .boundingRect(QRect(0, 0, r.width(), 100000), Qt::TextWordWrap | Qt::TextHideMnemonic, text(button))
                                   .height();
        const int h = std::max(button->style()->pixelMetric(QStyle::PM_IndicatorHeight) + 4, textHeight + 4);
        if (button->minimumHeight() != h)
            button->setMinimumHeight(h);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        auto* button = static_cast<QAbstractButton*>(watched);
        if (e->type() == QEvent::Resize) {
            fitHeight(button);
        } else if (e->type() == QEvent::Paint) {
            QPainter p(button);
            QStyleOptionButton opt = option(button);
            QStyle* style = button->style();
            const QRect r = textRect(button);
            QStyleOptionButton indicator = opt;
            indicator.rect = style->subElementRect(radio(button) ? QStyle::SE_RadioButtonIndicator : QStyle::SE_CheckBoxIndicator, &opt, button);
            // La casilla, a la altura de la primera línea.
            indicator.rect.moveTop(r.top() + std::max(0, (button->fontMetrics().height() - indicator.rect.height()) / 2) + 1);
            style->drawPrimitive(radio(button) ? QStyle::PE_IndicatorRadioButton : QStyle::PE_IndicatorCheckBox, &indicator, &p, button);
            p.setPen(button->palette().color(button->isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
            p.drawText(r.adjusted(0, 1, 0, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap | Qt::TextHideMnemonic, text(button));
            return true;
        }
        return false;
    }
};

// Las filas de las listas desplegables, del alto de un dedo (Kaint.APK de JavaScript abre el selector
// de Android, con filas grandes): con las del escritorio era difícil tocar la buena. Las separaciones,
// una línea.
class TouchComboDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static bool separator(const QModelIndex& index)
    {
        return index.data(Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator");
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (!separator(index))
            return QStyledItemDelegate::paint(p, option, index);
        p->save();
        p->setPen(option.palette.color(QPalette::Mid));
        const int y = option.rect.center().y();
        p->drawLine(option.rect.left() + 6, y, option.rect.right() - 6, y);
        p->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (separator(index))
            return QSize(1, 9);
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(std::max(size.height(), 40));
        return size;
    }
};

// Solo las de serie (QComboBox las cambia por otras de serie al cambiar de estilo; las propias de
// cada lista, como las de las fuentes, se quedan).
void touchCombo(QComboBox* combo)
{
    const char* cls = combo->itemDelegate() ? combo->itemDelegate()->metaObject()->className() : "";
    if (qstrcmp(cls, "QComboMenuDelegate") == 0 || qstrcmp(cls, "QComboBoxDelegate") == 0)
        combo->setItemDelegate(new TouchComboDelegate(combo));
}

class Filter : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (e->type() == QEvent::Show && kineticEnabled() && kineticWanted(watched))
            makeKinetic(static_cast<QAbstractScrollArea*>(watched));
        if (e->type() == QEvent::Polish && kineticEnabled())
            if (auto* combo = qobject_cast<QComboBox*>(watched))
                touchCombo(combo);
        if (e->type() == QEvent::Show) {
            if (auto* dialog = qobject_cast<QDialog*>(watched); dialog && dialog->isWindow()) {
                // Cuando ya tiene su tamaño (algunas lo eligen al mostrarse).
                QPointer<QWidget> guard(dialog);
                QTimer::singleShot(0, dialog, [guard] {
                    if (guard && guard->isVisible())
                        SmallScreen::fit(guard);
                });
            }
        } else if (e->type() == QEvent::Resize) {
            // Una ventana que crece después de abrirse (otra página, «Más opciones»...) y ya no cabe en
            // la pantalla: se vuelve a encajar (en kaint.app, lo de abajo quedaba fuera, 1.3.1).
            if (auto* dialog = qobject_cast<QDialog*>(watched); dialog && dialog->isWindow() && dialog->isVisible()
                                                                 && !dialog->property("kaintFitPending").toBool()) {
                const QRect area = available(dialog);
                const QSize size = static_cast<QResizeEvent*>(e)->size();
                if (area.isValid() && (size.width() > area.width() || size.height() > area.height())) {
                    dialog->setProperty("kaintFitPending", true);
                    QPointer<QWidget> guard(dialog);
                    QTimer::singleShot(0, dialog, [guard] {
                        if (!guard)
                            return;
                        guard->setProperty("kaintFitPending", false);
                        if (guard->isVisible())
                            SmallScreen::fit(guard);
                    });
                }
            }
        } else if (e->type() == QEvent::MouseButtonRelease) {
            auto* w = qobject_cast<QWidget*>(watched);
            // En Android, siempre (allí casi nunca hay ratón, y por si el toque llega sin su dispositivo).
#ifdef KAINT_ANDROID
            const bool touch = true;
#else
            const auto* me = static_cast<QMouseEvent*>(e);
            const bool touch = me->device() && me->device()->type() == QInputDevice::DeviceType::TouchScreen;
#endif
            if (w && touch) {
                // Después de que el botón reciba el toque: ya no está «bajo el puntero».
                QPointer<QWidget> guard(w);
                QTimer::singleShot(0, qApp, [guard] {
                    if (!guard || !guard->testAttribute(Qt::WA_UnderMouse))
                        return;
                    guard->setAttribute(Qt::WA_UnderMouse, false);
                    if (guard->testAttribute(Qt::WA_Hover)) {
                        QHoverEvent leave(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), QPointF(-1, -1));
                        QCoreApplication::sendEvent(guard, &leave);
                    }
                    if (guard) {
                        QEvent leave(QEvent::Leave);
                        QCoreApplication::sendEvent(guard, &leave);
                    }
                    if (guard)
                        guard->update();
                });
            }
        }
        return false;
    }
};

} // namespace

namespace SmallScreen {

void install()
{
    static Filter* filter = nullptr;
    if (filter)
        return;
    filter = new Filter(qApp);
    qApp->installEventFilter(filter);
}

bool kinetic()
{
    return kineticEnabled();
}

void wrapLongTexts(QWidget* root, int width)
{
    static WrapPainter* painter = nullptr;
    if (!painter)
        painter = new WrapPainter(qApp);
    for (QAbstractButton* button : root->findChildren<QAbstractButton*>()) {
        if ((!qobject_cast<QCheckBox*>(button) && !qobject_cast<QRadioButton*>(button)) || button->text().isEmpty()
            || button->property("kaintWrapped").toBool() || button->sizeHint().width() <= width / 2)
            continue;
        button->setProperty("kaintWrapped", true);
        // Puede encoger (sin pedir como mínimo todo el texto en una línea) y crece a lo alto.
        button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        button->setMinimumWidth(std::min(button->sizeHint().width(), 90));
        button->installEventFilter(painter);
        WrapPainter::fitHeight(button);
    }
    // (También las que van con controles en su fila: «Ventanas en el modo móvil: [lista]».)
    for (QLabel* label : root->findChildren<QLabel*>())
        if (!label->wordWrap() && label->pixmap().isNull() && label->sizeHint().width() > width / 3)
            label->setWordWrap(true);
    for (QComboBox* combo : root->findChildren<QComboBox*>())
        if (combo->sizeHint().width() > width / 2) {
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(8);
            // (La lista guarda el mínimo que calculó antes: este manda.)
            combo->setMinimumWidth(std::min(combo->sizeHint().width(), width / 2));
        }
}

bool narrow(const QWidget* w)
{
    const QRect area = w ? available(w) : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry() : QRect());
    return area.isValid() && area.width() < 720;
}

void fit(QWidget* dialog)
{
    if (!dialog || !dialog->isWindow())
        return;
    const QRect area = available(dialog);
    if (!area.isValid())
        return;
    if (dialog->property("kaintFillScreen").toBool()) {
        // Lo que no quepa (el teléfono apaisado, con poco alto), desplazándose.
        const QSize minimum = dialog->minimumSizeHint();
        if (minimum.width() > area.width() || minimum.height() > area.height())
            wrapInScroll(dialog);
        dialog->setMinimumSize(dialog->minimumSize().boundedTo(area.size()));
        dialog->setGeometry(area);
        return;
    }
    // El marco de la ventana (la barra de título del sistema) también tiene que caber.
    const QSize frame = dialog->frameGeometry().size() - dialog->geometry().size();
    const QSize room = (area.size() - QSize(2 * kMargin, 2 * kMargin) - frame).expandedTo(QSize(200, 160));
    if (dialog->width() <= room.width() && dialog->height() <= room.height())
        return;
    const QSize minimum = dialog->minimumSizeHint();
    if (minimum.width() > room.width() || minimum.height() > room.height()) {
        // Los botones de abajo, uno encima de otro si en fila no caben.
        for (QDialogButtonBox* box : dialog->findChildren<QDialogButtonBox*>())
            if (box->sizeHint().width() > room.width())
                box->setOrientation(Qt::Vertical);
        wrapInScroll(dialog);
        if (QLayout* layout = dialog->layout())
            layout->activate();
    }
    dialog->setMinimumSize(dialog->minimumSize().boundedTo(room));
    dialog->resize(dialog->size().boundedTo(room));
    QRect g = dialog->frameGeometry();
    g.moveCenter(area.center());
    dialog->move(g.topLeft());
}

void fillScreen(QWidget* dialog)
{
    dialog->setProperty("kaintFillScreen", true);
    dialog->setWindowFlag(Qt::FramelessWindowHint);
    if (const QRect area = available(dialog); area.isValid())
        dialog->setGeometry(area);
    // Al girar el teléfono (la ventana principal ya cambió: de ella sale lo que tapan las barras).
    QScreen* screen = dialog->screen() ? dialog->screen() : QGuiApplication::primaryScreen();
    if (screen)
        QObject::connect(screen, &QScreen::availableGeometryChanged, dialog, [dialog] {
            QTimer::singleShot(0, dialog, [dialog] {
                if (dialog->isVisible())
                    fit(dialog);
            });
        });
}

} // namespace SmallScreen

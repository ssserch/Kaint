#include "app/widgets/QuickSearch.h"

#include <QAction>
#include <QApplication>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QScreen>
#include <QShortcut>
#include <QTimer>
#include <QWidgetAction>

namespace {

QString folded(const QString& text)
{
    // Sin tildes ni mayúsculas: «configuracion» encuentra «Configuración».
    QString out;
    const QString decomposed = text.normalized(QString::NormalizationForm_D);
    out.reserve(decomposed.size());
    for (QChar c : decomposed)
        if (c.category() != QChar::Mark_NonSpacing)
            out += c.toLower();
    return out;
}

} // namespace

QString QuickSearch::plain(const QString& actionText)
{
    QString t = actionText;
    t.replace(QLatin1String("&&"), QLatin1String("\x01"));
    t.remove(QLatin1Char('&'));
    t.replace(QLatin1Char('\x01'), QLatin1Char('&'));
    t.remove(QStringLiteral("…"));
    if (t.endsWith(QLatin1String("...")))
        t.chop(3);
    const int tab = int(t.indexOf(QLatin1Char('\t')));
    if (tab >= 0)
        t.truncate(tab);
    return t.trimmed();
}

bool QuickSearch::matches(const QString& text, const QString& query)
{
    const QString haystack = folded(text);
    const QStringList words = folded(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString& w : words)
        if (!haystack.contains(w))
            return false;
    return !words.isEmpty();
}

QList<QuickSearch::Found> QuickSearch::collect(QMenu* menu, const QString& prefix)
{
    QList<Found> out;
    if (!menu)
        return out;
    // Los que se rellenan al abrirse (Abrir recientes...) y aún están vacíos: se avisa antes.
    if (menu->actions().isEmpty())
        emit menu->aboutToShow();
    for (QAction* a : menu->actions()) {
        if (a->isSeparator() || !a->isVisible() || qobject_cast<QWidgetAction*>(a))
            continue;
        const QString name = plain(a->text());
        if (name.isEmpty())
            continue;
        const QString path = prefix.isEmpty() ? name : prefix + QStringLiteral(" › ") + name;
        if (a->menu())
            out << collect(a->menu(), path);
        else
            out << Found{a, path};
    }
    return out;
}

QuickSearch::QuickSearch(QMenuBar* bar, QWidget* parent)
    : QLineEdit(parent)
    , m_bar(bar)
{
    setObjectName(QStringLiteral("QuickSearch"));
    setPlaceholderText(tr("Buscar en los menús (Ctrl+K)"));
    setClearButtonEnabled(true);
    setMaximumWidth(240);
    setMinimumWidth(120);
    m_popup = new QListWidget(this);
    m_popup->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint);
    m_popup->setFocusPolicy(Qt::NoFocus);
    m_popup->setUniformItemSizes(true);
    m_popup->hide();
    connect(m_popup, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { run(m_popup->row(item)); });
    connect(this, &QLineEdit::textChanged, this, &QuickSearch::updateResults);
    connect(this, &QLineEdit::returnPressed, this, [this] { run(std::max(0, m_popup->currentRow())); });
    auto* shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_K), window());
    shortcut->setContext(Qt::WindowShortcut);
    connect(shortcut, &QShortcut::activated, this, [this] {
        if (!isVisible())
            return;
        setFocus(Qt::ShortcutFocusReason);
        selectAll();
    });
}

void QuickSearch::updateResults()
{
    m_popup->clear();
    m_found.clear();
    const QString query = text().trimmed();
    if (query.isEmpty() || !m_bar) {
        m_popup->hide();
        return;
    }
    QList<Found> all;
    for (QAction* top : m_bar->actions())
        if (top->menu() && top->isVisible())
            all << collect(top->menu(), plain(top->text()));
    for (const Found& f : std::as_const(all)) {
        if (!f.action || !matches(f.path + QLatin1Char(' ') + f.action->toolTip(), query))
            continue;
        m_found << f;
        auto* item = new QListWidgetItem(f.action->icon(), f.path, m_popup);
        if (!f.action->isEnabled())
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        if (m_found.size() >= 40)
            break;
    }
    if (m_found.isEmpty()) {
        auto* none = new QListWidgetItem(tr("Nada coincide con la búsqueda."), m_popup);
        none->setFlags(Qt::NoItemFlags);
    } else {
        m_popup->setCurrentRow(0);
    }
    const int rows = std::min(12, std::max(1, int(m_popup->count())));
    const int rowHeight = std::max(20, m_popup->sizeHintForRow(0));
    const int width = std::max(this->width(), std::min(520, m_popup->sizeHintForColumn(0) + 40));
    QPoint at = mapToGlobal(QPoint(0, height()));
    if (QScreen* screen = this->screen()) {
        const QRect area = screen->availableGeometry();
        at.setX(std::clamp(at.x() + this->width() - width, area.left(), std::max(area.left(), area.right() - width)));
    }
    m_popup->setGeometry(QRect(at, QSize(width, rows * rowHeight + 2 * m_popup->frameWidth() + 4)));
    m_popup->show();
    m_popup->raise();
}

void QuickSearch::run(int row)
{
    if (row < 0 || row >= m_found.size())
        return;
    QPointer<QAction> action = m_found[row].action;
    m_popup->hide();
    clear();
    clearFocus();
    if (action && action->isEnabled())
        QTimer::singleShot(0, action, [action] {
            if (action)
                action->trigger();
        });
}

void QuickSearch::keyPressEvent(QKeyEvent* event)
{
    if (m_popup->isVisible() && (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up)) {
        const int count = int(m_found.size());
        if (count > 0) {
            const int step = event->key() == Qt::Key_Down ? 1 : -1;
            m_popup->setCurrentRow((m_popup->currentRow() + step + count) % count);
        }
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        m_popup->hide();
        clear();
        clearFocus();
        return;
    }
    QLineEdit::keyPressEvent(event);
}

void QuickSearch::focusOutEvent(QFocusEvent* event)
{
    QLineEdit::focusOutEvent(event);
    // (Un clic en la lista no le quita el foco: no lo tiene.)
    QTimer::singleShot(150, this, [this] {
        if (!hasFocus())
            m_popup->hide();
    });
}

namespace MenuSearch {

namespace {

constexpr const char* kAction = "kaintSearchAction";
constexpr const char* kOriginal = "kaintSearchOriginal";
constexpr const char* kNone = "kaintSearchNone";

QWidgetAction* searchAction(QMenu* menu)
{
    return menu->property(kAction).value<QWidgetAction*>();
}

// Deja el menú como estaba (sin tocar el campo de búsqueda, que perdería el foco).
void restore(QMenu* menu)
{
    const QVariant saved = menu->property(kOriginal);
    if (!saved.isValid())
        return;
    menu->setProperty(kOriginal, QVariant());
    QWidgetAction* own = searchAction(menu);
    for (QAction* a : menu->actions())
        if (a != own)
            menu->removeAction(a);
    for (QAction* a : saved.value<QList<QAction*>>())
        if (a != own)
            menu->addAction(a);
}

// Solo lo que coincide (también lo de los submenús), debajo del campo. Las acciones se quitan del
// menú y se vuelven a poner (no se esconden: la misma acción puede estar en una barra).
void filter(QMenu* menu, const QString& query)
{
    restore(menu);
    if (query.trimmed().isEmpty())
        return;
    QWidgetAction* own = searchAction(menu);
    const QList<QAction*> original = menu->actions();
    QList<QuickSearch::Found> found;
    for (QAction* a : original) {
        if (a == own || a->isSeparator() || !a->isVisible())
            continue;
        const QString name = QuickSearch::plain(a->text());
        if (a->menu())
            found << QuickSearch::collect(a->menu(), name);
        else if (!name.isEmpty())
            found << QuickSearch::Found{a, name};
    }
    menu->setProperty(kOriginal, QVariant::fromValue(original));
    for (QAction* a : original)
        if (a != own)
            menu->removeAction(a);
    int shown = 0;
    for (const QuickSearch::Found& f : std::as_const(found)) {
        if (!f.action || !QuickSearch::matches(f.path, query) || menu->actions().contains(f.action))
            continue;
        menu->addAction(f.action);
        if (++shown >= 60)
            break;
    }
    if (!shown) {
        auto* none = menu->property(kNone).value<QAction*>();
        if (!none) {
            none = new QAction(QuickSearch::tr("Nada coincide con la búsqueda."), own);
            none->setEnabled(false);
            menu->setProperty(kNone, QVariant::fromValue(none));
        }
        menu->addAction(none);
    }
}

} // namespace

void attach(QMenu* menu)
{
    if (!menu || menu->property("kaintSearchAttached").toBool())
        return;
    menu->setProperty("kaintSearchAttached", true);
    if (menu->property("kaintSearchConnected").toBool())
        return;
    menu->setProperty("kaintSearchConnected", true);
    auto ensure = [menu] {
        if (!menu->property("kaintSearchAttached").toBool())
            return;
        QWidgetAction* action = searchAction(menu);
        if (!action) {
            // De la ventana, no del menú: los menús de efectos se vacían con clear() al recargarse.
            action = new QWidgetAction(menu->parent() ? menu->parent() : menu);
            auto* box = new QWidget;
            auto* h = new QHBoxLayout(box);
            h->setContentsMargins(6, 3, 6, 3);
            auto* edit = new QLineEdit(box);
            edit->setPlaceholderText(QuickSearch::tr("Buscar…"));
            edit->setClearButtonEnabled(true);
            h->addWidget(edit);
            action->setDefaultWidget(box);
            menu->setProperty(kAction, QVariant::fromValue(action));
            QObject::connect(edit, &QLineEdit::textChanged, menu, [menu](const QString& text) { filter(menu, text); });
            QObject::connect(edit, &QLineEdit::returnPressed, menu, [menu, action] {
                for (QAction* a : menu->actions())
                    if (a != action && a->isVisible() && !a->isSeparator() && a->isEnabled() && !a->menu()) {
                        QPointer<QAction> target = a;
                        // Se cierran todos los menús y luego se ejecuta.
                        QWidget* top = menu;
                        while (auto* parentMenu = qobject_cast<QMenu*>(top->parentWidget()))
                            top = parentMenu;
                        top->close();
                        menu->close();
                        QTimer::singleShot(0, target, [target] {
                            if (target)
                                target->trigger();
                        });
                        return;
                    }
            });
            QObject::connect(menu, &QMenu::aboutToHide, edit, [menu, edit] {
                QTimer::singleShot(0, edit, [menu, edit] {
                    const QSignalBlocker block(edit);
                    edit->clear();
                    restore(menu);
                });
            });
        }
        const QList<QAction*> actions = menu->actions();
        if (actions.value(0) != action) {
            menu->insertAction(actions.value(0), action);
            menu->insertSeparator(actions.value(0));
        }
        if (auto* edit = action->defaultWidget()->findChild<QLineEdit*>())
            QTimer::singleShot(0, edit, [edit] { edit->setFocus(Qt::PopupFocusReason); });
    };
    QObject::connect(menu, &QMenu::aboutToShow, menu, ensure);
}

void detach(QMenu* menu)
{
    if (!menu || !menu->property("kaintSearchAttached").toBool())
        return;
    menu->setProperty("kaintSearchAttached", false);
    if (QWidgetAction* action = searchAction(menu)) {
        restore(menu);
        const QList<QAction*> actions = menu->actions();
        const int at = int(actions.indexOf(action));
        menu->removeAction(action);
        if (at >= 0 && at + 1 < actions.size() && actions[at + 1]->isSeparator())
            menu->removeAction(actions[at + 1]);
        menu->setProperty(kAction, QVariant());
        action->deleteLater();
    }
}

} // namespace MenuSearch

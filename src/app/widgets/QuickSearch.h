#pragma once

#include <QLineEdit>
#include <QList>
#include <QPointer>

class QAction;
class QListWidget;
class QMenu;
class QMenuBar;

// Complemento «Barras de búsqueda» (sección Kaint de Explorar complementos).
//
// QuickSearch: un campo en la barra de menús que busca en todos los menús (con la ruta: «Imagen ›
// Girar 90°»); Intro o un clic ejecuta la acción. Ctrl+K lo enfoca.
class QuickSearch : public QLineEdit {
    Q_OBJECT
public:
    explicit QuickSearch(QMenuBar* bar, QWidget* parent = nullptr);

    // Las acciones de 'menu' y de sus submenús, con su ruta («Archivo › Exportar › PNG»), sin
    // separadores ni las que no se ven.
    struct Found {
        QPointer<QAction> action;
        QString path;
    };
    static QList<Found> collect(QMenu* menu, const QString& prefix);
    // Si 'text' contiene todas las palabras de 'query' (sin tildes ni mayúsculas).
    static bool matches(const QString& text, const QString& query);
    static QString plain(const QString& actionText);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    void updateResults();
    void run(int row);

    QMenuBar* m_bar = nullptr;
    QListWidget* m_popup = nullptr;
    QList<Found> m_found;
};

// La barra de búsqueda arriba de un menú (Ajustes, Efectos...): al escribir, el menú enseña solo lo
// que coincide, también lo de sus submenús; Intro ejecuta lo primero.
namespace MenuSearch {
void attach(QMenu* menu);
void detach(QMenu* menu);
} // namespace MenuSearch

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <functional>

class Document;
class QAction;
class QScrollArea;
class QVariantAnimation;

// Las imágenes recientes de Kaint.APK: en Android no se puede volver a abrir un archivo por su
// ruta (el selector da permisos solo para esa vez), así que se guarda una copia de cada imagen con
// sus capas (OpenRaster) en los datos de la aplicación, con su miniatura y su fondo difuminado. Cada
// una en su carpeta: recents/<clave>/<nombre>.ora, thumb.jpg, background.jpg y meta.json.
namespace AndroidRecents {

struct Entry {
    QString key;
    QString name;
    QString file;  // la copia .ora
    QString thumb;
    QString background;
    qint64 time = 0;
};

QString directory();
// Las recientes, la última primero.
QList<Entry> list();
// Guarda (o pone al principio) la imagen si cambió desde la última vez. Las que pasan de 12 se borran.
void remember(const Document* doc);
void forget(const QString& key);

} // namespace AndroidRecents

// Kaint.App (Kaint.APK en C++): la pantalla de inicio al abrir la app, igual que la de la versión
// de JavaScript (Welcome.js): de fondo, la última imagen editada muy difuminada (o dos luces suaves
// del acento) que entra acercándose; en el centro, el logo, el nombre, la versión y las tarjetas
// Nueva, Abrir (las recientes en grande y un botón para importar) y Colaboración (su menú); abajo,
// las recientes; arriba, el engranaje con la configuración de esta pantalla. Cada parte entra
// subiendo y apareciendo, una tras otra; al elegir algo, lo de encima se va agrandándose un poco y
// la pantalla se desvanece. Va encima de la ventana principal (es hija suya) y la tapa entera; todo
// se dibuja y se coloca aquí (sin hojas de estilo ni diseños de Qt), con las medidas de Kaint.HTML.
class AndroidHome : public QWidget {
    Q_OBJECT
public:
    struct Hooks {
        std::function<void()> newImage;
        std::function<void()> importFiles;
        std::function<void(const QString&)> openFile;
        std::function<QList<QAction*>()> collabActions;
        std::function<QList<Document*>()> documents;
    };

    AndroidHome(QWidget* window, Hooks hooks);

    // Si se muestra al abrir la app (su engranaje: «Mostrar esta pantalla al abrir Kaint»).
    static bool showAtStart();
    // Aparece encima del editor (con animate, con su entrada; las recientes se vuelven a leer).
    void present(bool animate = true);
    // Se va (como en la versión de JavaScript) y después llama a then.
    void leave(const std::function<void()>& then = {});
    // Guarda en las recientes las imágenes abiertas que tengan algo.
    void rememberOpen();

    // El botón Atrás de Android: con la pantalla de inicio fuera, primero cierra lo que haya abierto
    // (closeSomething devuelve true si cerró algo) y si no, vuelve a la pantalla de inicio; con ella
    // a la vista, Android cierra la app como siempre.
    void installBackKey(std::function<bool()> closeSomething);

    // Al abrir la app, el aviso de que Kaint.App (Kaint.APK en C++) está en beta y en qué se
    // diferencia del Kaint.APK de siempre, con «No mostrar otra vez». Va encima de todo en 'window'.
    // Devuelve el aviso (nullptr si se pidió no volver a mostrarlo).
    static QWidget* showBetaNotice(QWidget* window);

protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void render();
    void showOpenPage();
    void clearCenter();
    void buildBottom();
    QWidget* part(QWidget* w, int step);
    QWidget* recentItem(const AndroidRecents::Entry& entry, QWidget* parent);
    QScrollArea* recentArea(bool horizontal);
    void relayout();
    void place(QWidget* w, const QRect& r);
    void startTicker();
    void tick();
    void finishLeave();
    void makeBackdrop();
    void setRemoving(bool on);
    void forgetRecent(const AndroidRecents::Entry& entry);
    void openRecent(const AndroidRecents::Entry& entry);
    void settingsMenu();
    QMargins safeArea() const;

    Hooks m_hooks;
    QList<AndroidRecents::Entry> m_recents;
    bool m_openPage = false;
    bool m_removing = false;
    bool m_leaving = false;
    bool m_snapshotting = false;
    bool m_rootFade = true;
    std::function<bool()> m_closeSomething;
    std::function<void()> m_then;

    // Lo de encima (la portada o Abrir). Las partes del centro se cambian al pasar de una a otra;
    // el engranaje y las recientes de abajo se quedan, como en la versión de JavaScript.
    QPointer<QWidget> m_gear;
    QPointer<QWidget> m_logo, m_title, m_version, m_back, m_openTitle, m_empty, m_import, m_label;
    QList<QPointer<QWidget>> m_cards;
    QPointer<QScrollArea> m_strip, m_grid;
    QList<QPointer<QWidget>> m_center;
    QList<QPointer<QWidget>> m_parts;

    // El tiempo de las animaciones: la entrada de cada parte, el fondo y la salida.
    QElapsedTimer m_clock;
    qint64 m_presentTime = -100000;
    qint64 m_leaveTime = -1;
    QVariantAnimation* m_ticker = nullptr;
    QPixmap m_backdrop;   // el fondo ya preparado (la imagen difuminada o las luces), un 16 % mayor
    QPixmap m_snapshot;   // lo de encima al irse
};

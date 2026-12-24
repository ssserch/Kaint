#pragma once

#include <QColor>
#include <QList>
#include <QPointer>
#include <QRect>
#include <QWidget>

#include <functional>

class QPainter;

// La barra de título y el marco de Kaint (Configuración > Barra de título; por defecto en Linux sí y
// en Windows no): las ventanas sin la barra de título del sistema, con una propia como la de
// Windows 10 (del color de la franja de los menús: negra con los temas oscuros, o el color propio
// de la barra superior o el de énfasis de Windows), un borde fino y sombra alrededor (la de KWin o
// la de Windows). Se mueven y cambian de tamaño con el gestor de ventanas (startSystemMove y
// startSystemResize). Los diálogos la llevan dibujada encima de su contenido; la ventana principal,
// en su fila de arriba (CaptionTitle y CaptionButtons).
namespace WindowFrame {

// Se decide al arrancar (la opción de Configuración, salvo con el tema KDE): los diálogos que se
// creen desde entonces llevan el marco.
void setEnabled(bool on);
bool enabled();

// Prepara 'window' antes de mostrarla por primera vez: sin la decoración del sistema, translúcida
// para la sombra y con sus márgenes. 'titleBar': si el marco dibuja también la barra de título (la
// ventana principal la pone en su propia fila).
void decorate(QWidget* window, bool titleBar = true);
bool isDecorated(const QWidget* window);

// Estilo de los botones de la barra de título (minimizar, maximizar o restaurar y cerrar).
// Auto: los del tema (Windows 7, XP o 98 con sus temas) y, con los demás, los de autoFallback.
// Windows8 y Gnome (los redondos de los escritorios de Linux) van detrás de Auto: los números de los
// de antes se guardan en la configuración.
// (1.3.2) WindowsVista: los automáticos del tema Windows Vista (más bajos y estrechos que los de
// Windows 7, con sus símbolos); no se elige en Configuración, va al final para no mover los demás.
enum class Buttons { Windows10, Windows11, MacOS, Windows7, WindowsXP, Windows98, Auto, Windows8, Gnome, CachyOS, WindowsVista };
void setButtons(Buttons style);
Buttons buttons();
// Los automáticos con un tema sin botones propios (los de Windows 10, o los de 11 con «Bordes:
// redondeados»).
void setAutoFallback(Buttons style);
// El que se dibuja: con el tema Windows 98, «Windows 10» (el predeterminado) son los de Windows 98.
Buttons effectiveButtons();
// Los botones a la izquierda de la barra (en el orden cerrar, minimizar, maximizar) o a la derecha.
void setButtonsOnLeft(bool on);
bool buttonsOnLeft();
// Dónde van el icono y el nombre de Kaint en la barra de título: 0 a la izquierda (lo de fábrica),
// 1 en el centro, 2 a la derecha.
void setTitleAlignment(int alignment);
int titleAlignment();
// Con el título en el centro, qué pasa cuando las miniaturas de las imágenes abiertas llegan a él: se
// aparta a la derecha (desaparece y aparece allí), se queda detrás de ellas o encima (las X de cerrar,
// por encima de él).
enum class TitleOverlap { MoveAside, Behind, Above };
void setTitleOverlap(TitleOverlap overlap);
TitleOverlap titleOverlap();
// Recreación de Windows 11 (estilo Paint.NET): esquinas redondeadas en modo ventana. Cambia al
// momento: en Linux las ventanas con el marco de Kaint son siempre translúcidas (liveCorners) y en
// Windows las redondea el propio Windows 11 (roundedCorners() es entonces false).
void setRoundedCorners(bool on);
bool roundedCorners();
// Linux: las ventanas con el marco de Kaint se crean translúcidas aunque tengan las esquinas rectas,
// para poder redondearlas sin volver a abrir Kaint.
bool liveCorners();
// Las ventanas con el marco de Kaint se vuelven a dibujar (cambió el estilo o el lado de los botones).
void refreshAll();

// Maximizada (o a pantalla completa) de verdad: el botón de maximizar muestra entonces el de
// restaurar. En Windows se pregunta al sistema: al arrastrar la barra de título de una ventana
// maximizada, Windows la restaura él mismo.
bool isMaximized(const QWidget* window);
// Maximiza o restaura según el estado real (a pantalla completa, sale de ella).
void toggleMaximized(QWidget* window);
// La barra de título (o una franja que hace de ella) de 'window': a pantalla completa, arrastrarla
// sale de pantalla completa y deja la ventana bajo el puntero, como Windows con las maximizadas, y
// un doble clic sale de ella.
void watchCaption(QWidget* caption);

// Rectángulos de minimizar (0), maximizar (1) y cerrar (2) dentro de la fila 'area' de la barra de
// título; con 'closeOnly' (los diálogos), solo el de cerrar.
QList<QRect> buttonRects(const QRect& area, bool closeOnly);
// Ancho que ocupan los botones (con sus márgenes) en una fila de ese alto.
int buttonsWidth(int rowHeight, bool closeOnly);
// Un botón: 'which' 0 minimizar, 1 maximizar, 2 cerrar; 'groupHot', el puntero sobre alguno (los de
// macOS muestran entonces sus dibujos); 'alone', el único botón (el de cerrar de los diálogos).
void paintButton(QPainter& p, const QRect& box, int which, bool maximized, bool hot, bool down, bool active, bool groupHot,
                 bool alone = false);

// Colores de la barra de título (activa o no) y del borde.
QColor titleColor();
QColor titleTextColor(bool active);
// Aero Lite: el color de la fila de la barra de título de la ventana principal (activa o no), que va
// aparte de la franja de los menús; con los demás temas, inválido (la fila es de la franja).
QColor captionRowColor(bool active);
// Con el tema Windows 98, la barra de título es la de Windows 98: degradado azul, botones grises en
// relieve y el título en negrita; con el tema Windows XP, la de Luna.
bool classicTitle();
bool lunaTitle();
void paintClassicTitle(QPainter& p, const QRect& r, bool active);
// Con el tema Windows 7 (claro u oscuro), la barra de título de Aero: en la ventana principal, el
// cristal lo pinta el marco y su fila de arriba lo deja ver.
bool aeroTitle();
// El cristal del marco de la ventana principal con Windows 7 (el color, el reflejo de lado a lado y
// el brillo de la barra de título, a la medida de la ventana) en 'r' de 'widget', una parte de su
// fila de arriba: la barra de título y la franja de los menús siguen el cristal de los lados.
void paintMainGlass(QPainter& p, const QRect& r, const QWidget* widget);
// La ventana principal con Windows 7 o Vista y «Habilitar transparencia» (y creada translúcida): su
// cristal deja ver lo de detrás.
bool mainGlass(const QWidget* window);
// El título sobre el cristal de Aero, con su halo (claro detrás del texto oscuro y al revés), alineado
// a la izquierda y centrado en 'r'.
void paintAeroTitleText(QPainter& p, const QRect& r, const QString& text, bool active);
// El botón de cerrar de las ventanas flotantes con el estilo de 'style' (Windows 98, XP o 7, suelto).
// La X de las ventanas flotantes (Herramientas, Colores...) con los temas Windows 7: unida al borde
// de arriba (cuelga de él, como la de cerrar de los diálogos), un rectángulo suelto o un cuadrado
// suelto (como las de Paint.NET en Windows 7).
enum class PanelClose7 { Hanging = 0, Rectangle = 1, Square = 2 };
// Windows 7 y Vista: el cristal solo en el marco y la barra de título, como una ventana normal (lo de
// fábrica), o extendido también por la franja de los menús.
void setAeroExtended(bool on);
bool aeroExtended();
void setPanelClose7(PanelClose7 shape);
PanelClose7 panelClose7();
void paintPanelClose(QPainter& p, const QRect& box, Buttons style, bool hot, bool down);

} // namespace WindowFrame

// Icono y título de la ventana principal en la barra de título simulada (con «…» si no cabe). Un
// arrastre la mueve y un doble clic la maximiza o la restaura.
class CaptionTitle : public QWidget {
public:
    explicit CaptionTitle(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    // Se vuelve a colocar y a pintar (también la fila, que puede tenerlo en el centro).
    void refresh();
    // La tira de miniaturas, a la que puede llegar el título del centro, y cómo se pintan (en coordenadas
    // de la fila) sus X de cerrar, que van por encima de él.
    struct Strip {
        QPointer<QWidget> widget;
        std::function<void(QPainter&)> paintClose;
    };
    void setStrip(const Strip& strip);

protected:
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    bool event(QEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    // El título en el centro (titleAlignment 1) es un widget aparte, hijo de la fila, que es la que llega
    // de lado a lado: este solo mide lo que los menús.
    class Centered;
    Centered* centered() const;
    void placeCentered();

    bool m_watching = false;
    QPointer<QWidget> m_centered;
    Strip m_strip;
};

// Minimizar, maximizar (o restaurar) y cerrar con el estilo elegido (WindowFrame::Buttons): los de
// Windows 10 u 11 (46 px de ancho, el fondo se aclara bajo el puntero y el de cerrar se vuelve
// rojo), los semáforos de macOS, los de cristal de Windows 7, los de Windows XP o los de Windows 98.
class CaptionButtons : public QWidget {
public:
    explicit CaptionButtons(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    // Alto de la fila de la barra de título de 'window'. Con los estilos de Windows 10 y 11, el de
    // las ventanas de Windows (y el de Paint.NET): 30 px y, maximizada o a pantalla completa, 23.
    static int rowHeight(const QWidget* window);

    static constexpr int kWidth = 46;

protected:
    void paintEvent(QPaintEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    bool event(QEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void resetState();
    QRect buttonRect(int i) const;
    int buttonAt(const QPoint& pos) const;
    bool groupHot() const;
    bool m_watching = false;
    int m_hover = -1;
    int m_pressed = -1;
};

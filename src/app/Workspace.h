#pragma once

#include <QAbstractButton>
#include <QFrame>
#include <QPointer>
#include <QVariant>

class QAbstractButton;
class QLabel;
class QPainter;
class Canvas;

// Contenido de panel que decide su propio tamaño al redimensionarlo (la rejilla de
// herramientas encaja sus columnas).
class PanelContent {
public:
    virtual ~PanelContent() = default;
    virtual QSize fitSize(QSize proposed, Qt::Orientations changed) const = 0;
    // Distribución que se guarda en vez del tamaño en píxeles (columnas, escala), para que no
    // se estropee si cambian los iconos o la fuente; tamaño del contenido para una guardada.
    virtual QVariant layoutState() const = 0;
    virtual QSize sizeForLayout(const QVariant& state) const = 0;
    // Maximizada (a todo el alto del área de trabajo): el tamaño del contenido para ese alto (no
    // válido: el ancho de antes) y el aviso de que se maximizó o se restauró.
    virtual QSize maximizedSize(int height) const
    {
        Q_UNUSED(height);
        return {};
    }
    virtual void setMaximized(bool on) { Q_UNUSED(on); }
};

// Botón pequeño de la cabecera de las ventanas flotantes, dibujado con el color del título:
// maximizar (marcado: restaurar) o el candado (marcado: abierto).
class PanelTitleButton : public QAbstractButton {
public:
    enum class Glyph { Maximize, Lock };
    explicit PanelTitleButton(Glyph glyph, QWidget* parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    Glyph m_glyph;
};

// Panel flotante dentro del área de trabajo (Herramientas, Historial, Capas, Colores).
class FloatingPanel : public QFrame {
    Q_OBJECT
public:
    enum Corner { TopLeft, TopRight, BottomLeft, BottomRight };
    // Aspecto del marco: inspirado en Windows 10 (cabecera alta, botón de cerrar cuadrado y
    // esquinas algo redondeadas, como Paint.NET) o el compacto de Kaint.
    enum class Style { Windows10, Compact };

    FloatingPanel(const QString& id, const QString& title, QWidget* content, QWidget* parent);

    QString id() const { return m_id; }
    QString title() const { return m_fullTitle; }
    QWidget* content() const { return m_content; }
    void setAnchor(Corner corner, QPoint offset);
    void reposition();
    void setResizable(bool on) { m_resizable = on; }
    bool isResizable() const { return m_resizable; }
    // Botón de maximizar (Configuración > Personalización): maximizada, la ventana ocupa todo el
    // alto del área de trabajo, pegada a su lado; no se arrastra ni cambia de tamaño hasta
    // restaurarla (con el botón o con doble clic en la cabecera).
    void setMaximizable(bool on);
    bool isMaximizable() const { return m_maximizable; }
    void setMaximized(bool on);
    bool isMaximized() const { return m_maximized; }
    // Otro botón en la cabecera, delante de los de maximizar y cerrar (el candado de Herramientas).
    void addTitleButton(QAbstractButton* button);
    // Modo móvil: acoplada en su esquina. Quien la acopla la coloca (setGeometry) y la muestra o la
    // esconde; no se arrastra ni cambia de tamaño. Al soltarla vuelve a donde estaba, con su
    // tamaño y visibilidad (y es lo que se guarda mientras tanto).
    void setDocked(bool on);
    bool isDocked() const { return m_docked; }
    // La esquina de la ventana (acoplada, la que tenía antes).
    Corner corner() const { return m_docked ? m_dockSaved.corner : m_corner; }
    QRect workArea() const { return area(); }
    // Fuera de la ventana principal (1.3.2, como en Paint.NET; issue #17): al soltarla fuera de
    // Kaint pasa a ser una ventana propia (siempre encima de Kaint, se oculta al minimizarlo) que se
    // puede llevar a otro monitor; al soltarla otra vez sobre el área de trabajo vuelve dentro.
    // Recuerda dónde estaba y vuelve dentro si ese monitor ya no está. No en Wayland (ahí una
    // aplicación no puede colocar sus ventanas) ni en Android.
    static bool canDetach();
    bool isDetached() const { return m_detached; }
    void setDetached(bool on, QPoint globalTopLeft = {});
    // Al mostrarse la ventana de Kaint: las que se guardaron fuera salen donde estaban (si su
    // monitor sigue conectado).
    void restoreDetached();
    // Si ya no queda en ningún monitor (se desconectó): vuelve dentro.
    void ensureOnScreen();

    void saveState() const;
    void restoreState(Corner defaultCorner, QPoint defaultOffset, QSize defaultSize);
    // Si sigue en el sitio de fábrica (nadie la ha movido).
    bool atDefaultPlace() const { return m_corner == m_defaultCorner && m_offset == m_defaultOffset; }
    void resetToDefault();
    void setTranslucent(bool on);
    // Como en Paint.NET: con la translucidez solo sobre la imagen, la ventana se vuelve
    // translúcida mientras tapa parte de la imagen (al cruzar su borde o encima de ella) y opaca
    // cuando queda del todo fuera.
    static void setTranslucentOverImageOnly(bool on);
    static bool translucentOverImageOnly();
    void setOverImage(bool on);
    bool overImage() const { return m_overImage; }
    // Se muestra delante de las demás con un fundido (si hay animaciones).
    void showAnimated();
    void fitToContent();
    // El tamaño del contenido según el de la ventana (sin la cabecera ni el marco), y la ventana a
    // la medida de un contenido de 'content'. No dependen de que el contenido ya esté colocado (al
    // abrir Kaint, todavía no lo está).
    QSize contentSize() const;
    void resizeForContent(QSize content);

    // Grosor mínimo del borde que se puede arrastrar para cambiar el tamaño.
    static constexpr int kBorder = 5;
    // Estilo y grosor (en píxeles) del borde de todas las ventanas; se aplica con applyChrome().
    static void setChrome(Style style, int border, bool rounded = false);
    static Style chromeStyle();
    static int chromeBorder();
    void applyChrome();
    // Acoplar las ventanas a los bordes del área de trabajo y a las demás al arrastrarlas.
    static void setSnapping(bool on);

signals:
    void closed();
    void maximizedChanged(bool maximized);

protected:
    bool eventFilter(QObject* obj, QEvent* e) override;
    bool event(QEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    void updateColors();
    void updateAnchorFromGeometry();
    Qt::Edges edgesAt(const QPoint& pos) const;
    void updateEdgeCursor(Qt::Edges edges);
    QRect constrained(const QRect& proposed, Qt::Edges edges) const;
    // Posición de arriba a la izquierda acoplada a un borde o a otra ventana cercanos.
    QPoint snapped(QPoint pos) const;
    QSize chromeSize() const;
    int titleInset() const;
    // Los marcos de Windows XP (Luna) y Windows 7 (cristal de Aero).
    void paintFrame(QPainter& p, bool luna);
    void paintMetroFrame(QPainter& p);
    // Zona del área de trabajo donde puede estar la ventana (sin tapar las reglas).
    QRect area() const;
    // Con los temas de Paint.NET y el personalizado (no con el de KDE ni el clásico).
    bool windows10() const;
    // Grosor del borde dibujado y de la franja para cambiar el tamaño.
    int borderWidth() const;
    int grip() const;
    void updateTitleText();
    qreal restingOpacity() const;
    void fadeOpacity(qreal from, qreal to);
    // Maximizada: el alto del área (y el ancho que pida el contenido) y su sitio.
    void applyMaximizedGeometry();
    // La ventana como estaba (al maximizarla o acoplarla) y cómo volver a ella.
    struct Placement {
        Corner corner = TopLeft;
        QPoint offset;
        QSize size;
        QVariant layout;
        bool visible = true;
    };
    Placement currentPlacement() const;
    void restorePlacement(const Placement& placement);
    // El área de trabajo (aunque esté fuera, cuando su padre es la ventana de Kaint).
    class Workspace* workspace() const;
    // Fuera: se devuelve la activación a Kaint (los atajos y el título activo) salvo si se está
    // escribiendo en un campo de la ventana.
    void returnActivation();

    QString m_id;
    QString m_fullTitle;
    QWidget* m_titleBar = nullptr;
    QLabel* m_title = nullptr;
    QAbstractButton* m_close = nullptr;
    QWidget* m_content = nullptr;
    Corner m_corner = TopLeft;
    QPoint m_offset;
    bool m_dragging = false;
    bool m_resizable = true;
    Qt::Edges m_resizeEdges;
    QPoint m_pressGlobal;
    QRect m_pressGeometry;
    QPoint m_dragOffset;
    QPoint m_dragGrab;
    Corner m_defaultCorner = TopLeft;
    QPoint m_defaultOffset;
    QSize m_defaultSize;
    class QGraphicsOpacityEffect* m_opacity = nullptr;
    bool m_translucent = false;
    bool m_overImage = false;
    QPointer<class QVariantAnimation> m_fade;
    bool m_maximizable = false;
    bool m_maximized = false;
    // Guardada maximizada: se maximiza en cuanto tenga el botón.
    bool m_wantMaximized = false;
    bool m_applyingMaximized = false;
    PanelTitleButton* m_maximize = nullptr;
    Placement m_restore;
    bool m_docked = false;
    bool m_dockWasMaximized = false;
    Placement m_dockSaved;
    QPointer<class Workspace> m_workspace;
    bool m_detached = false;
    // Guardada fuera: dónde (en la pantalla) y si falta sacarla al mostrarse Kaint.
    bool m_wantDetached = false;
    QPoint m_detachedPos;
    // Arrastrándola fuera: la cabecera recibe el ratón aunque cambie de ventana.
    bool m_grabbing = false;
};

// Contenedor: el lienzo ocupa todo y los paneles flotan encima.
class Workspace : public QWidget {
    Q_OBJECT
public:
    explicit Workspace(Canvas* canvas, QWidget* parent = nullptr);
    FloatingPanel* addPanel(const QString& id, const QString& title, QWidget* content, FloatingPanel::Corner corner,
                            QPoint offset, QSize size, bool resizable = true);
    QList<FloatingPanel*> panels() const { return m_panels; }
    void saveState() const;
    void resetPanels();
    void setTranslucentPanels(bool on);
    void setTranslucentOverImageOnly(bool on);
    // Marca las ventanas que tapan la imagen (para la translucidez solo sobre la imagen).
    void updatePanelsOverImage();
    void setPanelChrome(FloatingPanel::Style style, int border, bool rounded = false);
    // Zona para las ventanas: todo el área de trabajo menos las reglas, si se ven.
    QRect panelArea() const;

protected:
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    Canvas* m_canvas;
    QList<FloatingPanel*> m_panels;
};

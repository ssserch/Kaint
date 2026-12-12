#pragma once

#include "app/AppState.h"
#include "app/tools/Tool.h"

#include <QToolBar>

#include <functional>

class BarSlider;
class ChoiceButton;
class FontChooser;
class QActionGroup;
class QButtonGroup;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QToolButton;
class Tool;
class ToolManager;

// Opciones de herramienta que editan los controles: las actuales (AppState, barra de opciones)
// o una copia aparte (los valores predeterminados de Configuración > Herramientas).
class ToolSettingsModel : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual const ToolSettings& tools() const = 0;
    virtual void update(const std::function<void(ToolSettings&)>& f) = 0;

signals:
    void changed();
};

// Las opciones actuales de la aplicación.
class AppToolSettings : public ToolSettingsModel {
    Q_OBJECT
public:
    explicit AppToolSettings(QObject* parent = nullptr);
    const ToolSettings& tools() const override { return AppState::instance()->tools(); }
    void update(const std::function<void(ToolSettings&)>& f) override { AppState::instance()->updateTools(f); }
};

// Una copia propia de las opciones.
class LocalToolSettings : public ToolSettingsModel {
    Q_OBJECT
public:
    explicit LocalToolSettings(const ToolSettings& initial, QObject* parent = nullptr)
        : ToolSettingsModel(parent)
        , m_tools(initial)
    {
    }
    const ToolSettings& tools() const override { return m_tools; }
    void update(const std::function<void(ToolSettings&)>& f) override
    {
        f(m_tools);
        emit changed();
    }
    void set(const ToolSettings& s)
    {
        m_tools = s;
        emit changed();
    }

private:
    ToolSettings m_tools;
};

// Crea los controles de todas las opciones de herramienta con los textos de la barra de
// Paint.NET 5 y las secciones de su Configuración > Herramientas (Pincel y relleno, Forma y
// estilo, Selección...).
class ToolOptionsEditor : public QObject {
    Q_OBJECT
public:
    struct Item {
        QWidget* widget;
        quint64 mask;
    };
    struct Group {
        QString key;
        quint64 option;
        int section;
        QList<Item> items;
    };

    ToolOptionsEditor(ToolSettingsModel* model, QWidget* parent);
    static QStringList sectionNames();
    const QList<Group>& groups() const { return m_groups; }
    ToolSettingsModel* model() const { return m_model; }
    static bool groupApplies(const QString& key, const ToolSettings& s);
    // El botón Seleccionar sujeto (Selección de objetos): lo conecta la barra de herramientas.
    std::function<void()> onSelectSubject;
    // Cómo se elige el suavizado (ToolOptionsBar::setAntialiasPopup).
    void setAntialiasPopup(int style);

private:
    void sync();
    // Las formas personalizadas al final del selector de formas.
    void addCustomShapes();
    QWidget* label(const QString& text);
    QToolButton* textToggle(const QString& text, const QString& tip, const std::function<void(QFont&)>& style);
    QWidget* steppers(QWidget* inner, const std::function<void(int)>& step);
    QComboBox* numberCombo(const QList<double>& presets, double min, double max, int decimals,
                           const std::function<void(double)>& set);
    void add(const QString& key, quint64 option, int section, const QList<QWidget*>& widgets);
    void addItems(const QString& key, quint64 option, int section, const QList<Item>& items);

    ToolSettingsModel* m_model;
    QWidget* m_parent;
    QList<Group> m_groups;

    QButtonGroup* m_selectionModes;
    ChoiceButton* m_rectMode;
    QDoubleSpinBox* m_fixedWidth;
    QDoubleSpinBox* m_fixedHeight;
    QLabel* m_fixedWidthUnit;
    QLabel* m_fixedHeightUnit;
    ChoiceButton* m_afterSelect;
    QComboBox* m_size;
    BarSlider* m_hardness;
    BarSlider* m_spacing;
    ChoiceButton* m_smoothing;
    ChoiceButton* m_shape;
    ChoiceButton* m_shapeStyle;
    QComboBox* m_cornerRadius;
    QButtonGroup* m_curves;
    ChoiceButton* m_startCap;
    ChoiceButton* m_endCap;
    ChoiceButton* m_dash;
    QButtonGroup* m_gradientTypes;
    ChoiceButton* m_gradientMode;
    ChoiceButton* m_gradientRepeat;
    FontChooser* m_font;
    QComboBox* m_fontSize;
    ChoiceButton* m_fontMetric;
    QToolButton* m_bold;
    QToolButton* m_italic;
    QToolButton* m_underline;
    // Zalgo, con la flecha de sus tipos.
    QToolButton* m_zalgo;
    QActionGroup* m_zalgoTypes;
    QToolButton* m_strikeout;
    QButtonGroup* m_align;
    ChoiceButton* m_textRendering;
    BarSlider* m_tolerance;
    ChoiceButton* m_toleranceAlpha;
    ChoiceButton* m_accumulate;
    ChoiceButton* m_flood;
    ChoiceButton* m_sampling;
    ChoiceButton* m_pickerSampling;
    ChoiceButton* m_pickerSize;
    ChoiceButton* m_pickerAfter;
    QButtonGroup* m_recolorSampling;
    ChoiceButton* m_interpolation;
    ChoiceButton* m_gamma;
    ChoiceButton* m_antialias;
    ChoiceButton* m_moveQuality = nullptr;
    ChoiceButton* m_selectionQuality;
    QToolButton* m_pressure;
    ChoiceButton* m_symmetry;
    QToolButton* m_quickShape;
    ChoiceButton* m_blend;
    ChoiceButton* m_fill;
    // Las herramientas de PhotoCraft.
    QComboBox* m_magneticWidth;
    class ChoiceButton* m_moveWarp = nullptr;
    QToolButton* m_moveSnap = nullptr;
    BarSlider* m_magneticContrast;
    BarSlider* m_magneticFrequency;
    ChoiceButton* m_objectFinder;
    QToolButton* m_selectSubject;
    ChoiceButton* m_retouchSampling;
    ChoiceButton* m_removeEach;
    ChoiceButton* m_patchMode;
    ChoiceButton* m_patchSource;
    BarSlider* m_patchStructure;
    BarSlider* m_patchColor;
    ChoiceButton* m_healAligned;
    ChoiceButton* m_spotType;
    ChoiceButton* m_toneRange;
    BarSlider* m_exposure;
    QToolButton* m_protectTones;
    BarSlider* m_retouchStrength;
    QToolButton* m_protectDetail;
};

// Segunda fila de la barra de herramientas: "Herramienta: [icono]" y las opciones que use la
// herramienta activa, como en Paint.NET, con el botón "Acabado" al final.
class ToolOptionsBar : public QToolBar {
    Q_OBJECT
public:
    explicit ToolOptionsBar(ToolManager* manager, QWidget* parent = nullptr);

    // Orden de los grupos de una herramienta en la barra de Paint.NET 5 ("|" = separador).
    // Vacío: el orden de las secciones.
    static QStringList order(ToolId id);
    // El botón de suavizado: 0 una ventana que aparece y desaparece con cada clic (lo de fábrica),
    // 1 el menú desplegable, 2 un clic en el icono lo activa o desactiva (el menú, en la flecha).
    void setAntialiasPopup(int style);

private:
    void onToolChanged(Tool* tool);
    void updateDependent();
    // La altura fija (la del control más alto): se vuelve a calcular al cambiar de tema (antes solo
    // al abrir Kaint, y con otro tema la barra quedaba más alta de lo necesario).
    void fitHeight();

    ToolManager* m_manager;
    ToolOptionsEditor* m_editor;
    QToolButton* m_toolButton;
    struct Shown {
        QAction* action;
        quint64 mask;
    };
    struct BarGroup {
        QString key;
        QAction* separator;
        QList<Shown> items;
        bool shown = false;
        bool separatorWanted = false;
    };
    QList<BarGroup> m_groups;
    QAction* m_finishSeparator = nullptr;
    QAction* m_finish = nullptr;
    // El menú de herramientas (las de PhotoCraft solo con ellas activadas).
    QList<QPair<Tool*, QAction*>> m_toolActions;
};

// Modo móvil: las opciones de la herramienta activa, como las de la barra, pero en las líneas que
// hagan falta (como Kaint.HTML en el teléfono): en una barra, lo que no cabía se cortaba por la
// derecha. Cada etiqueta va con su control (no se separan al pasar a otra línea).
class ToolOptionsFlow : public QWidget {
    Q_OBJECT
public:
    explicit ToolOptionsFlow(ToolManager* manager, QWidget* parent = nullptr);
    void setAntialiasPopup(int style);

protected:
    // Flota sobre el lienzo: con el fondo de la barra y una línea debajo.
    void paintEvent(QPaintEvent* e) override;

private:
    void onToolChanged(Tool* tool);
    void updateDependent();

    ToolManager* m_manager;
    ToolOptionsEditor* m_editor;
    class FlowLayout* m_flow;
    QWidget* m_toolBox;
    QToolButton* m_toolButton;
    struct Part {
        QWidget* widget;
        quint64 mask;
    };
    struct Unit {
        QWidget* box;
        QList<Part> parts;
    };
    struct FlowGroup {
        QString key;
        QWidget* separator;
        QList<Unit> units;
        bool shown = false;
        bool separatorWanted = false;
    };
    QList<FlowGroup> m_groups;
    QWidget* m_finishSeparator;
    QWidget* m_finish;
    QList<QPair<Tool*, QAction*>> m_toolActions;
};

// Todas las opciones, por secciones (Configuración > Herramientas).
class ToolOptionsPanel : public QWidget {
    Q_OBJECT
public:
    explicit ToolOptionsPanel(ToolSettingsModel* model, QWidget* parent = nullptr);
};

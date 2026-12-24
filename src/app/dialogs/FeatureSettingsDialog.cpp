#include "app/dialogs/FeatureSettingsDialog.h"

#include "app/Icons.h"
#include "app/dialogs/SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

namespace FeatureSettings {

namespace {

// Los textos, en el contexto «FeatureSettings» de las traducciones. (1.3.2: lupdate solo los
// encuentra con tr(); con la función propia de antes no los leía.)
struct FeatureText {
    Q_DECLARE_TR_FUNCTIONS(FeatureSettings)
};

} // namespace

bool has(const QString& feature)
{
    return feature == QLatin1String("spotify") || feature == QLatin1String("search");
}

QString name(const QString& feature)
{
    if (feature == QLatin1String("spotify"))
        return QStringLiteral("Spotify Controls");
    if (feature == QLatin1String("search"))
        return FeatureText::tr("Barras de búsqueda");
    return feature;
}

bool edit(QWidget* parent, const QString& feature, AppSettings& settings)
{
    if (!has(feature))
        return false;
    QDialog dlg(parent);
    dlg.setWindowTitle(FeatureText::tr("Configuración de %1").arg(name(feature)));
    dlg.setWindowIcon(Icons::theme({"configure", "settings-configure"}));
    auto* layout = new QVBoxLayout(&dlg);
    AppSettings edited = settings;
    if (feature == QLatin1String("spotify")) {
        layout->addWidget(new QLabel(FeatureText::tr("Qué se ve de la canción que suena, arriba a la derecha:"), &dlg));
        auto* art = new QCheckBox(FeatureText::tr("La carátula"), &dlg);
        art->setChecked(edited.spotifyArt);
        auto* artist = new QCheckBox(FeatureText::tr("El artista"), &dlg);
        artist->setChecked(edited.spotifyArtist);
        // Dónde va el artista: debajo del nombre de la canción (como en Spotify) o al lado.
        auto* place = new QComboBox(&dlg);
        place->addItem(FeatureText::tr("Debajo del nombre de la canción"));
        place->addItem(FeatureText::tr("Al lado del nombre de la canción"));
        place->setCurrentIndex(edited.spotifyArtistBelow ? 0 : 1);
        place->setEnabled(artist->isChecked());
        QObject::connect(artist, &QCheckBox::toggled, place, &QWidget::setEnabled);
        auto* buttons = new QCheckBox(FeatureText::tr("Los botones de anterior, reproducir o pausar y siguiente"), &dlg);
        buttons->setChecked(edited.spotifyButtons);
        auto* width = new QSpinBox(&dlg);
        width->setRange(60, 600);
        width->setSingleStep(20);
        width->setSuffix(FeatureText::tr(" px"));
        width->setValue(edited.spotifyTextWidth);
        layout->addWidget(art);
        layout->addWidget(artist);
        auto* placeRow = new QHBoxLayout;
        placeRow->setContentsMargins(24, 0, 0, 0);
        placeRow->addWidget(place, 1);
        layout->addLayout(placeRow);
        layout->addWidget(buttons);
        auto* form = new QFormLayout;
        form->addRow(FeatureText::tr("Ancho máximo del texto:"), width);
        layout->addLayout(form);
        auto* note = new QLabel(FeatureText::tr("Si el nombre no cabe, se desplaza como un rótulo."), &dlg);
        QPalette dim = note->palette();
        dim.setColor(QPalette::WindowText, dim.color(QPalette::PlaceholderText));
        note->setPalette(dim);
        note->setWordWrap(true);
        layout->addWidget(note);
        // (Los punteros, copiados: son variables de este bloque y la ventana se acepta después,
        // fuera de él. Con [&] se leían ya liberadas y Kaint se cerraba al pulsar Aceptar.)
        QObject::connect(&dlg, &QDialog::accepted, &dlg, [&edited, art, artist, place, buttons, width] {
            edited.spotifyArt = art->isChecked();
            edited.spotifyArtist = artist->isChecked();
            edited.spotifyArtistBelow = place->currentIndex() == 0;
            edited.spotifyButtons = buttons->isChecked();
            edited.spotifyTextWidth = width->value();
        });
    } else {
        layout->addWidget(new QLabel(FeatureText::tr("Dónde hay barra de búsqueda:"), &dlg));
        auto* bar = new QCheckBox(FeatureText::tr("En la barra de menús: busca en todos los menús y opciones (también con Ctrl+K)"), &dlg);
        bar->setChecked(edited.searchMenuBar);
        auto* effects = new QCheckBox(FeatureText::tr("Arriba de los menús Ajustes y Efectos"), &dlg);
        effects->setChecked(edited.searchEffects);
        auto* menus = new QCheckBox(FeatureText::tr("Arriba de los demás menús (Archivo, Edición, Ver, Imagen, Capas...)"), &dlg);
        menus->setChecked(edited.searchMenus);
        auto* options = new QCheckBox(FeatureText::tr("En Configuración (busca entre todas las opciones)"), &dlg);
        options->setChecked(edited.searchSettings);
        for (QCheckBox* c : {bar, effects, menus, options})
            layout->addWidget(c);
        auto* note = new QLabel(FeatureText::tr("Explorar complementos siempre tiene su barra de búsqueda."), &dlg);
        QPalette dim = note->palette();
        dim.setColor(QPalette::WindowText, dim.color(QPalette::PlaceholderText));
        note->setPalette(dim);
        note->setWordWrap(true);
        layout->addWidget(note);
        QObject::connect(&dlg, &QDialog::accepted, &dlg, [&edited, bar, effects, menus, options] {
            edited.searchMenuBar = bar->isChecked();
            edited.searchEffects = effects->isChecked();
            edited.searchMenus = menus->isChecked();
            edited.searchSettings = options->isChecked();
        });
    }
    layout->addStretch(1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(box);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    const bool changed = edited.spotifyArt != settings.spotifyArt || edited.spotifyArtist != settings.spotifyArtist
                         || edited.spotifyButtons != settings.spotifyButtons || edited.spotifyTextWidth != settings.spotifyTextWidth
                         || edited.spotifyArtistBelow != settings.spotifyArtistBelow
                         || edited.searchMenuBar != settings.searchMenuBar || edited.searchEffects != settings.searchEffects
                         || edited.searchMenus != settings.searchMenus || edited.searchSettings != settings.searchSettings;
    settings = edited;
    return changed;
}

} // namespace FeatureSettings

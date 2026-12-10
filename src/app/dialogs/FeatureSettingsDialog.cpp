#include "app/dialogs/FeatureSettingsDialog.h"

#include "app/Icons.h"
#include "app/dialogs/SettingsDialog.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

namespace FeatureSettings {

namespace {

QString trf(const char* text)
{
    return QCoreApplication::translate("FeatureSettings", text);
}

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
        return trf("Barras de búsqueda");
    return feature;
}

bool edit(QWidget* parent, const QString& feature, AppSettings& settings)
{
    if (!has(feature))
        return false;
    QDialog dlg(parent);
    dlg.setWindowTitle(trf("Configuración de %1").arg(name(feature)));
    dlg.setWindowIcon(Icons::theme({"configure", "settings-configure"}));
    auto* layout = new QVBoxLayout(&dlg);
    AppSettings edited = settings;
    if (feature == QLatin1String("spotify")) {
        layout->addWidget(new QLabel(trf("Qué se ve de la canción que suena, arriba a la derecha:"), &dlg));
        auto* art = new QCheckBox(trf("La carátula"), &dlg);
        art->setChecked(edited.spotifyArt);
        auto* artist = new QCheckBox(trf("El artista (junto al nombre de la canción)"), &dlg);
        artist->setChecked(edited.spotifyArtist);
        auto* buttons = new QCheckBox(trf("Los botones de anterior, reproducir o pausar y siguiente"), &dlg);
        buttons->setChecked(edited.spotifyButtons);
        auto* width = new QSpinBox(&dlg);
        width->setRange(60, 600);
        width->setSingleStep(20);
        width->setSuffix(trf(" px"));
        width->setValue(edited.spotifyTextWidth);
        for (QWidget* w : {static_cast<QWidget*>(art), static_cast<QWidget*>(artist), static_cast<QWidget*>(buttons)})
            layout->addWidget(w);
        auto* form = new QFormLayout;
        form->addRow(trf("Ancho máximo del texto:"), width);
        layout->addLayout(form);
        QObject::connect(&dlg, &QDialog::accepted, &dlg, [&] {
            edited.spotifyArt = art->isChecked();
            edited.spotifyArtist = artist->isChecked();
            edited.spotifyButtons = buttons->isChecked();
            edited.spotifyTextWidth = width->value();
        });
    } else {
        layout->addWidget(new QLabel(trf("Dónde hay barra de búsqueda:"), &dlg));
        auto* bar = new QCheckBox(trf("En la barra de menús: busca en todos los menús y opciones (también con Ctrl+K)"), &dlg);
        bar->setChecked(edited.searchMenuBar);
        auto* effects = new QCheckBox(trf("Arriba de los menús Ajustes y Efectos"), &dlg);
        effects->setChecked(edited.searchEffects);
        auto* menus = new QCheckBox(trf("Arriba de los demás menús (Archivo, Edición, Ver, Imagen, Capas...)"), &dlg);
        menus->setChecked(edited.searchMenus);
        auto* options = new QCheckBox(trf("En Configuración (busca entre todas las opciones)"), &dlg);
        options->setChecked(edited.searchSettings);
        for (QCheckBox* c : {bar, effects, menus, options})
            layout->addWidget(c);
        auto* note = new QLabel(trf("Explorar complementos siempre tiene su barra de búsqueda."), &dlg);
        QPalette dim = note->palette();
        dim.setColor(QPalette::WindowText, dim.color(QPalette::PlaceholderText));
        note->setPalette(dim);
        note->setWordWrap(true);
        layout->addWidget(note);
        QObject::connect(&dlg, &QDialog::accepted, &dlg, [&] {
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
                         || edited.searchMenuBar != settings.searchMenuBar || edited.searchEffects != settings.searchEffects
                         || edited.searchMenus != settings.searchMenus || edited.searchSettings != settings.searchSettings;
    settings = edited;
    return changed;
}

} // namespace FeatureSettings

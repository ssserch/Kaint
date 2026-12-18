#pragma once

#include "app/Theme.h"

#include <QDialog>

class QListWidget;
class QListWidgetItem;
class QPushButton;

// «Todos los temas» (Configuración > Interfaz de usuario, junto a Personalizar…): los temas de
// Kaint con una vista previa de cada uno, y los temas propios guardados (el personalizado con un
// nombre), que se pueden usar, duplicar, renombrar, borrar, importar y exportar.
class ThemeGalleryDialog : public QDialog {
    Q_OBJECT
public:
    ThemeGalleryDialog(int currentScheme, QWidget* parent = nullptr);
    // El tema elegido (-1: ninguno). Con un tema propio, Theme::Scheme::Custom (el personalizado ya
    // tiene sus colores).
    int chosenScheme() const { return m_chosen; }

    // Miniatura de la ventana de Kaint con los colores de 'spec' (menús, barra, lienzo y una ventana).
    static QPixmap preview(const Theme::Spec& spec, QSize size);

    // Los temas propios guardados (Mis temas), por nombre: también salen en la lista «Tema:» de
    // Configuración (1.3.1: antes solo se veían aquí).
    struct Own {
        QString file;
        QString name;
        Theme::Spec spec;
    };
    static QList<Own> loadOwn();
    // El último tema propio que se usó (su archivo), mientras el personalizado siga siendo ese.
    static QString activeOwnFile();
    static void setActiveOwnFile(const QString& file);
    // Pasa el tema propio guardado en 'file' al personalizado (como «Usar»).
    static bool useOwnFile(const QString& file);

private:
    static QString libraryDir();
    bool saveOwn(const QString& file, const QString& name, const Theme::Spec& spec);
    void reloadOwn(const QString& select = {});
    const Own* currentOwn() const;
    void useOwn();
    void saveCurrentCustom();
    void duplicateOwn();
    void renameOwn();
    void deleteOwn();
    void importOwn();
    void exportOwn();
    void updateButtons();

    int m_chosen = -1;
    QListWidget* m_builtIn = nullptr;
    QListWidget* m_own = nullptr;
    QList<Own> m_ownThemes;
    QPushButton* m_use = nullptr;
    QPushButton* m_duplicate = nullptr;
    QPushButton* m_rename = nullptr;
    QPushButton* m_delete = nullptr;
    QPushButton* m_export = nullptr;
};

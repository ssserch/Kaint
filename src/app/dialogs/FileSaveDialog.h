#pragma once

#include <QDialog>
#include <QStringList>

class QAbstractProxyModel;
class QComboBox;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QToolButton;
class QTreeView;

// «Guardar como» propio de Kaint (1.3.2), parecido al de Windows 10: los accesos a la izquierda
// (Escritorio, Documentos, Imágenes, Descargas y las unidades; en Android, el almacenamiento interno,
// Descargas e Imágenes), la barra de dirección con atrás, adelante y subir, «Nueva carpeta», la
// lista de la carpeta con solo los archivos del tipo elegido, el nombre y el tipo, y Guardar y
// Cancelar. Avisa antes de reemplazar un archivo y recuerda la última carpeta. En el escritorio es
// una ventana; en el teléfono, a pantalla completa. Las opciones del formato (la calidad de JPG...)
// se eligen después, en «Opciones de guardado», como siempre.
// Va desactivado de fábrica (Configuración › Interfaz de usuario): con él desactivado, se usa el
// diálogo de siempre (el del sistema, el de Qt o el selector de Android).
class FileSaveDialog : public QDialog {
    Q_OBJECT
public:
    // 'filters': los de QFileDialog («Imagen PNG (*.png);;...»); 'selectedFilter', el elegido.
    FileSaveDialog(const QString& title, const QString& suggestion, const QString& filters, const QString& selectedFilter,
                   QWidget* parent = nullptr);

    QString selectedFile() const { return m_result; }
    QString selectedFilter() const;

    void accept() override;

    // Como QFileDialog::getSaveFileName: con la opción activada, este; si no, el de siempre.
    // 'untitled': la imagen no tiene archivo (la carpeta propuesta es la de siempre, no la suya):
    // entonces se abre en la última carpeta usada en este diálogo.
    static QString getSaveFileName(QWidget* parent, const QString& caption, const QString& suggestion, const QString& filters,
                                   QString* selectedFilter = nullptr, bool untitled = false);
    // La opción de Configuración (MainWindow la aplica).
    static void setEnabled(bool on);
    static bool isEnabled();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void navigate(const QString& dir, bool record = true);
    void goBack();
    void goForward();
    void goUp();
    void newFolder();
    void filterChanged();
    void sortAgain();
    void activated(const QModelIndex& index);
    void navigateFromAddress();
    bool knownExtension(const QString& suffix) const;
    void clicked(const QModelIndex& index);
    void updateButtons();
    void addPlaces();
    QStringList patterns() const;
    QStringList extensions() const;

    QFileSystemModel* m_model = nullptr;
    QAbstractProxyModel* m_proxy = nullptr;
    QTreeView* m_view = nullptr;
    QListWidget* m_places = nullptr;
    QLineEdit* m_address = nullptr;
    QLineEdit* m_name = nullptr;
    QComboBox* m_type = nullptr;
    QLabel* m_note = nullptr;
    QToolButton* m_back = nullptr;
    QToolButton* m_forward = nullptr;
    QToolButton* m_up = nullptr;
    QPushButton* m_save = nullptr;
    QStringList m_filters;
    QStringList m_history;
    int m_historyAt = -1;
    QString m_dir;
    QString m_result;
};

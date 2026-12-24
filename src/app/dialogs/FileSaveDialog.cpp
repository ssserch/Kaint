#include "app/dialogs/FileSaveDialog.h"

#include "app/Icons.h"
#include "app/SmallScreen.h"
#include "app/dialogs/SaveConfigDialog.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIdentityProxyModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScroller>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

namespace {

bool g_enabled = false;

const QString& lastFolderKey()
{
    static const QString key = QStringLiteral("saveDialog/lastFolder");
    return key;
}

// Las extensiones de un filtro («Imagen PNG (*.png *.PNG)» → png).
QStringList extensionsOf(const QString& filter)
{
    QStringList out;
    static const QRegularExpression pattern(QStringLiteral("\\*\\.([A-Za-z0-9_+-]+)"));
    for (auto it = pattern.globalMatch(filter); it.hasNext();) {
        const QString ext = it.next().captured(1).toLower();
        if (!out.contains(ext))
            out << ext;
    }
    return out;
}

// Los títulos de las columnas y el tipo de cada archivo en el idioma de Kaint (los de
// QFileSystemModel van en el del sistema, o en inglés), como en Windows 10: «Carpeta de archivos»
// y «Archivo PNG».
class HeaderProxy : public QIdentityProxyModel {
public:
    using QIdentityProxyModel::QIdentityProxyModel;

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
            switch (section) {
            case 0:
                return FileSaveDialog::tr("Nombre");
            case 1:
                return FileSaveDialog::tr("Tamaño");
            case 2:
                return FileSaveDialog::tr("Tipo");
            case 3:
                return FileSaveDialog::tr("Fecha de modificación");
            default:
                break;
            }
        }
        return QIdentityProxyModel::headerData(section, orientation, role);
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (index.column() == 2 && role == Qt::DisplayRole) {
            const auto* model = static_cast<const QFileSystemModel*>(sourceModel());
            const QFileInfo info = model->fileInfo(mapToSource(index));
            if (info.isDir())
                return FileSaveDialog::tr("Carpeta de archivos");
            return info.suffix().isEmpty() ? FileSaveDialog::tr("Archivo") : FileSaveDialog::tr("Archivo %1").arg(info.suffix().toUpper());
        }
        return QIdentityProxyModel::data(index, role);
    }
};

// El icono de un acceso: el del tema y, si no hay, el del sistema.
QIcon placeIcon(std::initializer_list<const char*> names, QAbstractFileIconProvider::IconType fallback)
{
    QIcon icon = Icons::system(names);
    if (icon.isNull())
        icon = QFileIconProvider().icon(fallback);
    return icon;
}

// En Windows, «C:» a secas es la carpeta actual de esa unidad: aquí es su raíz, como en el Explorador.
QString driveRoot(const QString& text)
{
#ifdef Q_OS_WIN
    if (text.size() == 2 && text.at(0).isLetter() && text.at(1) == QLatin1Char(':'))
        return text + QLatin1Char('/');
#endif
    return text;
}

// Los nombres que Windows no admite. (Con «foto:1.png» se creaba un archivo «foto» vacío y la imagen
// quedaba dentro de él, en un flujo NTFS que no se ve.)
bool validName(const QString& text)
{
#ifdef Q_OS_WIN
    static const QRegularExpression drive(QStringLiteral("^[A-Za-z]:[\\\\/]"));
    static const QRegularExpression bad(QStringLiteral("[<>:\"|?*]"));
    static const QRegularExpression reserved(QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\\..*)?$"),
                                             QRegularExpression::CaseInsensitiveOption);
    const QString rest = QString(text).remove(drive);
    return !rest.contains(bad) && !QFileInfo(rest).fileName().contains(reserved);
#else
    Q_UNUSED(text);
    return true;
#endif
}

// Si se puede escribir 'path': se abre de verdad (en Android y en Windows, los permisos de la carpeta no
// lo dicen todo). El que no existía se borra.
bool canWrite(const QString& path)
{
    QFile file(path);
    const bool existed = file.exists();
    if (!file.open(existed ? QIODevice::ReadWrite : QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    file.close();
    if (!existed)
        file.remove();
    return true;
}

bool phoneLayout(const QWidget* parent)
{
#ifdef KAINT_ANDROID
    Q_UNUSED(parent);
    return true;
#else
    // (En el escritorio, con KAINT_ANDROID_EXPORT=1, como en kaint.app, para probarlo.)
    static const bool android = qEnvironmentVariableIsSet("KAINT_ANDROID_EXPORT");
    return android || (parent && SmallScreen::narrow(parent));
#endif
}

} // namespace

void FileSaveDialog::setEnabled(bool on)
{
    g_enabled = on;
}

bool FileSaveDialog::isEnabled()
{
    return g_enabled;
}

QString FileSaveDialog::getSaveFileName(QWidget* parent, const QString& caption, const QString& suggestion, const QString& filters,
                                        QString* selectedFilter, bool untitled)
{
    if (!g_enabled)
        return QFileDialog::getSaveFileName(parent, caption, suggestion, filters, selectedFilter);
    // Una imagen sin archivo, en la última carpeta en la que se guardó con este diálogo.
    QString start = suggestion;
    const QString last = QSettings().value(lastFolderKey()).toString();
    if (untitled && !last.isEmpty() && QFileInfo(last).isDir())
        start = last + QLatin1Char('/') + QFileInfo(suggestion).fileName();
    FileSaveDialog dlg(caption, start, filters, selectedFilter ? *selectedFilter : QString(), parent);
    if (dlg.exec() != QDialog::Accepted)
        return {};
    if (selectedFilter)
        *selectedFilter = dlg.selectedFilter();
    return dlg.selectedFile();
}

FileSaveDialog::FileSaveDialog(const QString& title, const QString& suggestion, const QString& filters, const QString& selectedFilter,
                               QWidget* parent)
    : QDialog(parent)
    , m_filters(filters.split(QStringLiteral(";;"), Qt::SkipEmptyParts))
{
    setWindowTitle(title);
    setObjectName(QStringLiteral("kaintFileSaveDialog"));
    const bool phone = phoneLayout(parent);
    auto* layout = new QVBoxLayout(this);

    // La barra de dirección: atrás, adelante, subir y la carpeta (se puede escribir otra).
    auto* bar = new QHBoxLayout;
    bar->setSpacing(2);
    auto tool = [this, phone](const QIcon& icon, const QString& tip) {
        auto* b = new QToolButton(this);
        b->setIcon(icon);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setIconSize(phone ? QSize(24, 24) : QSize(16, 16));
        return b;
    };
    m_back = tool(Icons::theme({"go-previous"}), tr("Atrás (Alt+Izquierda)"));
    m_forward = tool(Icons::theme({"go-next"}), tr("Adelante (Alt+Derecha)"));
    m_up = tool(Icons::theme({"go-up"}), tr("Subir un nivel (Alt+Arriba)"));
    m_address = new QLineEdit(this);
    m_address->setToolTip(tr("La carpeta en la que se guarda. Escribe otra y pulsa Intro para ir a ella."));
    bar->addWidget(m_back);
    bar->addWidget(m_forward);
    bar->addWidget(m_up);
    bar->addSpacing(4);
    bar->addWidget(m_address, 1);
    layout->addLayout(bar);

    // La barra de órdenes: «Nueva carpeta».
    auto* commands = new QHBoxLayout;
    auto* folderButton = new QPushButton(Icons::theme({"folder-new"}), tr("Nueva carpeta"), this);
    folderButton->setFlat(true);
    folderButton->setToolTip(tr("Crea una carpeta aquí y deja escribir su nombre."));
    commands->addWidget(folderButton);
    commands->addStretch();
    layout->addLayout(commands);

    // Los accesos y la lista de la carpeta (en el teléfono, los accesos en una fila encima).
    m_places = new QListWidget(this);
    m_places->setIconSize(phone ? QSize(24, 24) : QSize(16, 16));
    m_places->setUniformItemSizes(false);
    if (phone) {
        m_places->setFlow(QListView::LeftToRight);
        m_places->setWrapping(false);
        m_places->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_places->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_places->setFixedHeight(fontMetrics().height() + 34);
        m_places->setSpacing(4);
    }
    m_model = new QFileSystemModel(this);
    // (Sin solo lectura: «Nueva carpeta» y cambiar su nombre.)
    m_model->setReadOnly(false);
    m_model->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Drives);
    // Los archivos de otros tipos, ocultos (no en gris).
    m_model->setNameFilterDisables(false);
    m_proxy = new HeaderProxy(this);
    m_proxy->setSourceModel(m_model);
    m_view = new QTreeView(this);
    m_view->setModel(m_proxy);
    m_view->setRootIsDecorated(false);
    m_view->setItemsExpandable(false);
    m_view->setUniformRowHeights(true);
    m_view->setSortingEnabled(true);
    m_view->sortByColumn(0, Qt::AscendingOrder);
    m_view->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_view->setSelectionMode(QAbstractItemView::SingleSelection);
    m_view->setAllColumnsShowFocus(true);
    // Las columnas de Windows 10: nombre, fecha de modificación, tipo y tamaño.
    QHeaderView* header = m_view->header();
    header->moveSection(3, 1);
    header->moveSection(3, 2);
    header->setStretchLastSection(false);
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    header->resizeSection(3, 150);
    header->resizeSection(2, 120);
    header->resizeSection(1, 90);
    if (phone) {
        // En el teléfono, solo el nombre y el tamaño.
        m_view->setColumnHidden(2, true);
        m_view->setColumnHidden(3, true);
        m_view->setIconSize(QSize(24, 24));
    }
    if (SmallScreen::kinetic())
        QScroller::grabGesture(m_view->viewport(), QScroller::LeftMouseButtonGesture);
    if (phone) {
        layout->addWidget(m_places);
        layout->addWidget(m_view, 1);
    } else {
        auto* split = new QSplitter(Qt::Horizontal, this);
        split->setChildrenCollapsible(false);
        split->addWidget(m_places);
        split->addWidget(m_view);
        split->setStretchFactor(0, 0);
        split->setStretchFactor(1, 1);
        split->setSizes({180, 620});
        layout->addWidget(split, 1);
    }

    // El nombre y el tipo.
    auto* grid = new QGridLayout;
    auto* nameLabel = new QLabel(tr("&Nombre:"), this);
    m_name = new QLineEdit(this);
    nameLabel->setBuddy(m_name);
    auto* typeLabel = new QLabel(tr("&Tipo:"), this);
    m_type = new QComboBox(this);
    m_type->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_type->setMinimumContentsLength(phone ? 12 : 30);
    typeLabel->setBuddy(m_type);
    for (const QString& f : std::as_const(m_filters))
        m_type->addItem(f);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    {
        QPalette pal = m_note->palette();
        pal.setColor(QPalette::WindowText, pal.color(QPalette::PlaceholderText));
        m_note->setPalette(pal);
    }
    grid->addWidget(nameLabel, 0, 0);
    grid->addWidget(m_name, 0, 1);
    grid->addWidget(typeLabel, 1, 0);
    grid->addWidget(m_type, 1, 1);
    grid->addWidget(m_note, 2, 1);
    grid->setColumnStretch(1, 1);
    layout->addLayout(grid);

    // Guardar y Cancelar (como en Windows, Guardar a la izquierda).
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    m_save = new QPushButton(tr("&Guardar"), this);
    m_save->setDefault(true);
    auto* cancel = new QPushButton(tr("Cancelar"), this);
    buttons->addWidget(m_save);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);

    connect(m_back, &QToolButton::clicked, this, &FileSaveDialog::goBack);
    connect(m_forward, &QToolButton::clicked, this, &FileSaveDialog::goForward);
    connect(m_up, &QToolButton::clicked, this, &FileSaveDialog::goUp);
    connect(m_address, &QLineEdit::returnPressed, this, &FileSaveDialog::navigateFromAddress);
    connect(folderButton, &QPushButton::clicked, this, &FileSaveDialog::newFolder);
    connect(m_places, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        navigate(item->data(Qt::UserRole).toString());
    });
    // (Con doble clic: con el clic simple de KDE, «activated» guardaría con un solo clic en un archivo.)
    connect(m_view, &QTreeView::doubleClicked, this, &FileSaveDialog::activated);
    connect(m_view, &QTreeView::clicked, this, &FileSaveDialog::clicked);
    connect(m_type, &QComboBox::currentIndexChanged, this, &FileSaveDialog::filterChanged);
    // La carpeta nueva, con su nombre, en su sitio (las carpetas, primero y en orden).
    connect(m_model, &QFileSystemModel::fileRenamed, this, &FileSaveDialog::sortAgain);
    connect(m_name, &QLineEdit::textChanged, this, &FileSaveDialog::updateButtons);
    connect(m_save, &QPushButton::clicked, this, &FileSaveDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &FileSaveDialog::reject);

    // Lo propuesto: la carpeta, el nombre y el tipo.
    const QFileInfo info(suggestion);
    const int typeIndex = std::max(0, static_cast<int>(m_filters.indexOf(selectedFilter)));
    {
        const QSignalBlocker block(m_type);
        m_type->setCurrentIndex(typeIndex);
    }
    m_name->setText(info.fileName());
    addPlaces();
    filterChanged();
    const QString dir = info.absolutePath();
    navigate(!suggestion.isEmpty() && QFileInfo(dir).isDir() ? dir : QDir::homePath());
    m_name->setFocus();
    m_name->setSelection(0, static_cast<int>(info.completeBaseName().size()));

    if (phone) {
        // A pantalla completa (también donde no se maximiza la ventana: ocupa la zona libre).
        if (const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen())
            setGeometry(screen->availableGeometry());
        setWindowState(Qt::WindowMaximized);
    } else {
        QSize size(860, 560);
        if (const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen()) {
            const QRect area = screen->availableGeometry();
            size = size.boundedTo(QSize(area.width() * 9 / 10, area.height() * 9 / 10));
        }
        resize(size);
    }
}

QString FileSaveDialog::selectedFilter() const
{
    return m_filters.value(m_type->currentIndex());
}

QStringList FileSaveDialog::extensions() const
{
    return extensionsOf(selectedFilter());
}

QStringList FileSaveDialog::patterns() const
{
    QStringList out;
    for (const QString& ext : extensions())
        out << QStringLiteral("*.") + ext;
    return out;
}

bool FileSaveDialog::knownExtension(const QString& suffix) const
{
    const QString s = suffix.toLower();
    return std::any_of(m_filters.begin(), m_filters.end(), [&s](const QString& f) { return extensionsOf(f).contains(s); });
}

void FileSaveDialog::addPlaces()
{
    auto add = [this](const QString& name, const QString& path, const QIcon& icon) {
        if (path.isEmpty() || !QFileInfo(path).isDir())
            return;
        const QString clean = QDir::cleanPath(path);
        for (int i = 0; i < m_places->count(); ++i)
            if (m_places->item(i)->data(Qt::UserRole).toString() == clean)
                return;
        auto* item = new QListWidgetItem(icon, name, m_places);
        item->setData(Qt::UserRole, clean);
        item->setToolTip(QDir::toNativeSeparators(clean));
    };
#ifdef KAINT_ANDROID
    // El almacenamiento compartido del teléfono (Android solo deja escribir en él donde lo permite:
    // las imágenes en Imágenes y DCIM, cualquier archivo en Descargas).
    QString internal = QStringLiteral("/storage/emulated/0");
    if (!QFileInfo(internal).isDir())
        internal = qEnvironmentVariable("EXTERNAL_STORAGE", QStringLiteral("/sdcard"));
    add(tr("Almacenamiento interno"), internal, placeIcon({"phone", "drive-removable-media"}, QFileIconProvider::Drive));
    add(tr("Descargas"), internal + QStringLiteral("/Download"), placeIcon({"folder-download"}, QFileIconProvider::Folder));
    add(tr("Imágenes"), internal + QStringLiteral("/Pictures"), placeIcon({"folder-pictures"}, QFileIconProvider::Folder));
    add(tr("DCIM (cámara)"), internal + QStringLiteral("/DCIM"), placeIcon({"folder-image", "folder-pictures"}, QFileIconProvider::Folder));
    add(tr("Documentos"), internal + QStringLiteral("/Documents"), placeIcon({"folder-documents"}, QFileIconProvider::Folder));
#else
    add(tr("Escritorio"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
        placeIcon({"user-desktop"}, QFileIconProvider::Desktop));
    add(tr("Documentos"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        placeIcon({"folder-documents"}, QFileIconProvider::Folder));
    add(tr("Imágenes"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
        placeIcon({"folder-pictures"}, QFileIconProvider::Folder));
    add(tr("Descargas"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
        placeIcon({"folder-download"}, QFileIconProvider::Folder));
    add(tr("Carpeta personal"), QDir::homePath(), placeIcon({"user-home"}, QFileIconProvider::Folder));
    // Las unidades: en Windows, C:, D:...; en Linux y macOS, la raíz y los discos montados.
#ifdef Q_OS_WIN
    for (const QFileInfo& drive : QDir::drives()) {
        const QString root = drive.absoluteFilePath();
        const QStorageInfo storage(root);
        const QString letter = QDir::toNativeSeparators(root).remove(QLatin1Char('\\'));
        const QString label = storage.isValid() && !storage.displayName().isEmpty() && storage.displayName() != root
                                  ? QStringLiteral("%1 (%2)").arg(storage.displayName(), letter)
                                  : letter;
        add(label, root, placeIcon({"drive-harddisk"}, QFileIconProvider::Drive));
    }
#else
    add(tr("Sistema de archivos"), QStringLiteral("/"), placeIcon({"drive-harddisk"}, QFileIconProvider::Drive));
    for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
        const QString root = storage.rootPath();
        if (!storage.isValid() || !storage.isReady() || storage.isReadOnly())
            continue;
        if (!(root.startsWith(QLatin1String("/run/media/")) || root.startsWith(QLatin1String("/media/"))
              || root.startsWith(QLatin1String("/mnt/")) || root.startsWith(QLatin1String("/Volumes/"))))
            continue;
        add(storage.displayName().isEmpty() ? QFileInfo(root).fileName() : storage.displayName(), root,
            placeIcon({"drive-removable-media", "drive-harddisk"}, QFileIconProvider::Drive));
    }
#endif
#endif
}

void FileSaveDialog::navigate(const QString& path, bool record)
{
    const QString dir = QDir::cleanPath(QDir(path).absolutePath());
    if (!QFileInfo(dir).isDir()) {
        QApplication::beep();
        return;
    }
    m_dir = dir;
    if (record) {
        m_history = m_history.mid(0, m_historyAt + 1);
        if (m_history.isEmpty() || m_history.constLast() != dir)
            m_history << dir;
        m_historyAt = static_cast<int>(m_history.size()) - 1;
    }
    const QModelIndex root = m_model->setRootPath(dir);
    m_view->setRootIndex(m_proxy->mapFromSource(root));
    m_view->clearSelection();
    m_address->setText(QDir::toNativeSeparators(dir));
    {
        const QSignalBlocker block(m_places);
        m_places->clearSelection();
        for (int i = 0; i < m_places->count(); ++i)
            if (m_places->item(i)->data(Qt::UserRole).toString() == dir) {
                m_places->setCurrentRow(i);
                break;
            }
    }
    updateButtons();
}

void FileSaveDialog::navigateFromAddress()
{
    QString text = m_address->text().trimmed();
    if (text.startsWith(QLatin1Char('~')))
        text = QDir::homePath() + text.mid(1);
    text = driveRoot(text);
    if (QFileInfo(text).isDir())
        navigate(text);
    else {
        QApplication::beep();
        m_address->setText(QDir::toNativeSeparators(m_dir));
    }
}

void FileSaveDialog::goBack()
{
    if (m_historyAt > 0)
        navigate(m_history.at(--m_historyAt), false);
}

void FileSaveDialog::goForward()
{
    if (m_historyAt + 1 < m_history.size())
        navigate(m_history.at(++m_historyAt), false);
}

void FileSaveDialog::goUp()
{
    QDir dir(m_dir);
    if (dir.cdUp())
        navigate(dir.absolutePath());
}

void FileSaveDialog::newFolder()
{
    const QString base = tr("Nueva carpeta");
    QString name = base;
    for (int n = 2; QFileInfo::exists(m_dir + QLatin1Char('/') + name); ++n)
        name = QStringLiteral("%1 (%2)").arg(base).arg(n);
    const QModelIndex created = m_model->mkdir(m_model->index(m_dir), name);
    if (!created.isValid()) {
        QMessageBox::warning(this, windowTitle(), tr("No se pudo crear una carpeta en «%1».").arg(QDir::toNativeSeparators(m_dir)));
        return;
    }
    sortAgain();
    const QModelIndex index = m_proxy->mapFromSource(created);
    m_view->setCurrentIndex(index);
    m_view->scrollTo(index);
    m_view->setFocus();
    m_view->edit(index);
}

void FileSaveDialog::sortAgain()
{
    // QFileSystemModel no vuelve a ordenar por la misma columna (como mucho, da la vuelta a la lista) y
    // la carpeta nueva se quedaba al final: primero, por otra.
    const int section = m_view->header()->sortIndicatorSection();
    const Qt::SortOrder order = m_view->header()->sortIndicatorOrder();
    m_model->sort(section == 0 ? 1 : 0, order);
    m_view->sortByColumn(section, order);
}

void FileSaveDialog::filterChanged()
{
    m_model->setNameFilters(patterns());
    // Con otro tipo, la extensión del nombre pasa a la suya («foto.png» con JPEG → «foto.jpg»).
    const QStringList exts = extensions();
    const QString name = m_name->text();
    const QString suffix = QFileInfo(name).suffix().toLower();
    if (!exts.isEmpty() && !suffix.isEmpty() && !exts.contains(suffix) && knownExtension(suffix))
        m_name->setText(name.left(name.size() - suffix.size()) + exts.first());
    // Las opciones del formato se eligen al guardar (Opciones de guardado).
    const bool options = !exts.isEmpty() && SaveConfigDialog::hasOptions(QStringLiteral("x.") + exts.first());
    m_note->setText(options ? tr("Al guardar se eligen sus opciones (como la calidad o la profundidad de color).") : QString());
    m_note->setVisible(options);
}

void FileSaveDialog::clicked(const QModelIndex& index)
{
    const QFileInfo info = m_model->fileInfo(m_proxy->mapToSource(index));
    if (info.isFile())
        m_name->setText(info.fileName());
}

void FileSaveDialog::activated(const QModelIndex& index)
{
    const QFileInfo info = m_model->fileInfo(m_proxy->mapToSource(index));
    if (info.isDir()) {
        navigate(info.absoluteFilePath());
    } else if (info.isFile()) {
        m_name->setText(info.fileName());
        accept();
    }
}

void FileSaveDialog::updateButtons()
{
    m_back->setEnabled(m_historyAt > 0);
    m_forward->setEnabled(m_historyAt + 1 < m_history.size());
    m_up->setEnabled(QDir(m_dir).cdUp() || !QDir(m_dir).isRoot());
    m_save->setEnabled(!m_name->text().trimmed().isEmpty());
}

void FileSaveDialog::keyPressEvent(QKeyEvent* event)
{
    if (event->modifiers() == Qt::AltModifier) {
        if (event->key() == Qt::Key_Left) {
            goBack();
            return;
        }
        if (event->key() == Qt::Key_Right) {
            goForward();
            return;
        }
        if (event->key() == Qt::Key_Up) {
            goUp();
            return;
        }
    }
    // Retroceso en la lista: subir (como en el Explorador).
    if (event->key() == Qt::Key_Backspace && m_view->hasFocus()) {
        goUp();
        return;
    }
    QDialog::keyPressEvent(event);
}

void FileSaveDialog::accept()
{
    QWidget* focus = QApplication::focusWidget();
    // Intro en la barra de dirección: ir a esa carpeta (no guardar).
    if (focus == m_address)
        return;
    // Intro escribiendo el nombre de una carpeta nueva: solo ese nombre.
    if (focus && focus != m_view && m_view->isAncestorOf(focus))
        return;
    // Intro en la lista: abrir la carpeta elegida o guardar con el archivo elegido.
    if (focus == m_view && m_view->currentIndex().isValid() && m_view->selectionModel()->isSelected(m_view->currentIndex())) {
        const QFileInfo info = m_model->fileInfo(m_proxy->mapToSource(m_view->currentIndex()));
        if (info.isDir()) {
            navigate(info.absoluteFilePath());
            return;
        }
        if (info.isFile())
            m_name->setText(info.fileName());
    }
    QString text = m_name->text().trimmed();
    if (text.isEmpty())
        return;
    if (text.startsWith(QLatin1Char('~')))
        text = QDir::homePath() + text.mid(1);
    text = driveRoot(text);
    if (!validName(text)) {
        QMessageBox::warning(this, windowTitle(),
                             tr("«%1» no es un nombre válido: en Windows no puede llevar < > : \" | ? * ni ser un nombre reservado "
                                "(CON, NUL, COM1…).").arg(text));
        return;
    }
    QString path = QDir::cleanPath(QDir::isAbsolutePath(text) ? text : m_dir + QLatin1Char('/') + text);
    // El nombre de una carpeta: se entra en ella.
    if (QFileInfo(path).isDir()) {
        navigate(path);
        m_name->clear();
        return;
    }
    // Sin extensión (o con una que no es de imagen, «foto.v2»), la del tipo elegido.
    const QStringList exts = extensions();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (!exts.isEmpty() && (suffix.isEmpty() || !knownExtension(suffix)))
        path += QLatin1Char('.') + exts.first();
    const QFileInfo info(path);
    if (!QFileInfo(info.absolutePath()).isDir()) {
        QMessageBox::warning(this, windowTitle(), tr("La carpeta «%1» no existe.").arg(QDir::toNativeSeparators(info.absolutePath())));
        return;
    }
    // Donde no se puede escribir (Android solo deja en algunas carpetas), se dice ya: la ventana sigue abierta
    // para elegir otra.
    if (!canWrite(path)) {
        QString text = tr("No se puede guardar «%1» en esta carpeta. Elige otra.").arg(info.fileName());
#ifdef KAINT_ANDROID
        text += QStringLiteral("\n\n") + tr("Android deja guardar imágenes en Imágenes y DCIM, y cualquier archivo en Descargas y Documentos.");
#endif
        QMessageBox::warning(this, windowTitle(), text);
        return;
    }
    if (info.exists()) {
        QMessageBox box(QMessageBox::Warning, tr("Confirmar Guardar como"),
                        tr("«%1» ya existe.\n¿Quieres reemplazarlo?").arg(info.fileName()), QMessageBox::NoButton, this);
        QPushButton* yes = box.addButton(tr("Sí"), QMessageBox::YesRole);
        QPushButton* no = box.addButton(tr("No"), QMessageBox::NoRole);
        box.setDefaultButton(no);
        box.exec();
        if (box.clickedButton() != yes)
            return;
    }
    m_result = info.absoluteFilePath();
    QSettings().setValue(lastFolderKey(), info.absolutePath());
    QDialog::accept();
}

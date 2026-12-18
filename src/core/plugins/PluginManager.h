#pragma once

#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QStringList>

#include <atomic>
#include <thread>

class Effect;
namespace PaintJs {
struct FileType;
}

// Información de un complemento (Configuración > Complementos).
struct PluginInfo {
    QString id;
    QString file;
    QString name;
    QString kind;
    QString version;
    QString author;
    QString copyright;
    QString website;
    QString description;
    bool enabled = false;
    bool loaded = false;
    bool pending = false;
    // Nombres, identificadores e iconos de sus efectos (en el mismo orden).
    QStringList effects;
    QStringList effectIds;
    QList<QImage> effectIcons;
    // Paint.NET con el respaldo de Wine: los identificadores de los efectos que se ejecutan con
    // Wine (no cargan con mono).
    QStringList wineEffectIds;
    // Efectos que el usuario desactivó (el resto del complemento sigue cargado).
    QStringList disabledEffects;
    QStringList errors;
    // paint.js: el identificador del paquete (el de plugin.json), sus formatos de archivo
    // ("Photoshop (*.psd)") y los efectos que solo funcionan en la versión web (abren una ventana
    // propia hecha para el navegador), con sus iconos.
    QString packageId;
    QString license;
    QStringList fileTypes;
    QStringList webOnlyEffects;
    QList<QImage> webOnlyIcons;

    bool effectEnabled(const QString& effectId) const { return !disabledEffects.contains(effectId); }
};

// Busca, carga y descarga los complementos de efectos: · Bibliotecas .so con la API C de Kaint
// (KaintPlugin.h). · Filtros .wasm de PhotoCraft y looks (.cube, .3dl) y ajustes de revelado
// (.xmp) de LightCraft (CraftPlugins). · Paquetes .paintjs de paint.js, con efectos y formatos
// de archivo (PaintJs).
class PluginManager : public QObject {
    Q_OBJECT
public:
    static PluginManager* instance();
    ~PluginManager() override;

    // Carpetas donde se buscan complementos.
    QStringList searchPaths() const;
    QString userPath() const;

    // Copia complementos (.so o .dll, y sus bibliotecas de apoyo) a la carpeta del usuario.
    QStringList install(const QStringList& files, bool replace, QStringList* errors = nullptr);
    QStringList installedAlready(const QStringList& files) const;
    // El nombre de un archivo, también el de un documento de Android (content://, lo que da su
    // selector en kaint.app): su nombre visible, el que lleva la extensión.
    static QString displayFileName(const QString& path);

    // --- Arrastrar archivos y carpetas a Configuración > Complementos ---
    // Si un archivo es un complemento que Kaint puede cargar, sin instalarlo: Compatible, una
    // biblioteca de apoyo de otro (Library) o no (no es de Kaint, no es compatible o está dañado).
    // Los de Paint.NET los examina el proceso auxiliar y tardan (isSlowCheck): se llaman desde otro hilo.
    enum class Check { Compatible, Library, Incompatible };
    Check check(const QString& path) const;
    static bool isSlowCheck(const QString& path);
    // Los archivos con extensión de complemento entre lo arrastrado (también dentro de las carpetas).
    static QStringList dropCandidates(const QStringList& paths);
    // Qué copiar a la carpeta de complementos: los compatibles y, de una carpeta, sus bibliotecas y
    // archivos de apoyo (cada grupo de complementos en su subcarpeta); los demás no se copian.
    struct DropPlan {
        struct Item {
            QString source;
            QString target; // relativo a la carpeta de complementos
            bool plugin = false;
        };
        QList<Item> copy;
        QStringList rejected; // nombres de lo que no se pudo leer
    };
    DropPlan planDrop(const QStringList& paths, const QHash<QString, Check>& checked) const;
    // Lo que ya existe en la carpeta de complementos (para preguntar si se sustituye).
    QStringList planConflicts(const DropPlan& plan) const;
    // Copia el plan; devuelve las rutas de los complementos copiados.
    QStringList installPlan(const DropPlan& plan, bool replace, QStringList* errors = nullptr);

    // Busca los complementos y carga los activados. Se puede volver a llamar.
    void scan();
    bool scanned() const { return m_scanned; }
    // Cambió el sistema de complementos de Paint.NET (OpenD2D o Wine): lo que se sabía de cada
    // .dll vale para el otro sistema, así que se vuelven a revisar (los ya cargados siguen igual:
    // su próximo efecto ya va con el nuevo).
    void runtimeChanged();
    const QList<PluginInfo>& plugins() const { return m_plugins; }
    void setEnabled(const QString& id, bool on);
    // Activa o desactiva un solo efecto de un complemento (sus menús lo muestran u ocultan).
    void setEffectEnabled(const QString& pluginId, const QString& effectId, bool on);
    // Vuelve a leer un complemento que se sustituyó por otra versión (si no, seguiría cargada la
    // de antes hasta reiniciar Kaint).
    void reload(const QString& id);

    // Pruebas: sustituye las carpetas de búsqueda y la caché.
    void setPathsForTesting(const QStringList& userPaths, const QString& cacheFile);
    void waitForInspection();
    void shutdown();

signals:
    void changed();

private:
    explicit PluginManager(QObject* parent = nullptr);
    struct Candidate {
        QString path;
        QString root;
    };
    QList<Candidate> findCandidates() const;
    QString settingsKey(const PluginInfo& info) const;
    QString effectsKey(const PluginInfo& info) const;
    // Añade a los menús los efectos cargados del complemento que estén activados.
    void registerEffects(const PluginInfo& info, const QList<Effect*>& effects) const;
    void readNative(PluginInfo& info, bool keepLoaded);
    void readCraft(PluginInfo& info, bool keepLoaded);
    void readPaintJs(PluginInfo& info, bool keepLoaded);
    void fillFromInspection(PluginInfo& info, const QJsonObject& reply);
    // Los formatos de archivo (FileType) de un complemento de Paint.NET examinado con .NET.
    static QList<PaintJs::FileType> pdnFileTypes(const QString& assembly, const QJsonObject& reply);
    void load(PluginInfo& info);
    void unload(PluginInfo& info);
    void startInspection(const QStringList& paths);
    void onInspected(const QString& path, const QJsonObject& reply, const QString& error);
    QJsonObject cachedReply(const QString& path) const;
    void storeReply(const QString& path, const QJsonObject& reply);
    QString cacheFile() const;
    void loadCache();
    void saveCache() const;

    QList<PluginInfo> m_plugins;
    QHash<QString, QString> m_roots;
    QStringList m_testUserPaths;
    QString m_testCache;
    bool m_testing = false;
    struct Loaded;
    QList<Loaded*> m_loaded;
    QJsonObject m_cache;
    bool m_cacheLoaded = false;
    bool m_scanned = false;
    std::thread m_inspector;
    std::atomic_bool m_stopInspection{false};
    std::atomic_bool m_inspecting{false};
    QStringList m_queued;
};

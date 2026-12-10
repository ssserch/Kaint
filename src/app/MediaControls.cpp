#include "app/MediaControls.h"

#include <algorithm>

#include "app/Icons.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

// En Windows se usa siempre la ventana de Spotify y las teclas multimedia, aunque el Qt de Windows
// traiga Qt DBus (y windows.h define «interface» como «struct», lo que rompe bus.interface()).
#if defined(KAINT_HAVE_DBUS) && !defined(Q_OS_WIN)
#define KAINT_MEDIA_MPRIS
#endif

#ifdef KAINT_MEDIA_MPRIS
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#endif

#ifdef Q_OS_WIN
#include <QImage>

#include <windows.h>
#include <objidl.h>

#include <atomic>
#include <condition_variable>
#include <iterator>
#include <mutex>
#include <thread>
#endif

namespace {

#ifdef KAINT_MEDIA_MPRIS
const QString kService = QStringLiteral("org.mpris.MediaPlayer2.spotify");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
#endif

#ifdef Q_OS_WIN
// La ventana principal de Spotify: su título es «Artista - Canción» mientras suena (en pausa,
// «Spotify» o «Spotify Premium»).
struct SpotifyWindow {
    QString title;
    HWND hwnd = nullptr;
    bool found = false;
};

BOOL CALLBACK findSpotify(HWND hwnd, LPARAM data)
{
    auto* out = reinterpret_cast<SpotifyWindow*>(data);
    if (!IsWindowVisible(hwnd))
        return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return TRUE;
    wchar_t path[MAX_PATH];
    DWORD size = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok || !QString::fromWCharArray(path, int(size)).endsWith(QLatin1String("Spotify.exe"), Qt::CaseInsensitive))
        return TRUE;
    wchar_t title[512];
    const int n = GetWindowTextW(hwnd, title, 512);
    if (n <= 0)
        return TRUE;
    out->title = QString::fromWCharArray(title, n);
    out->hwnd = hwnd;
    out->found = true;
    return FALSE;
}

// Una orden (APPCOMMAND_MEDIA_...) solo a la ventana de Spotify: las teclas multimedia las recibe
// quien Windows quiera (un vídeo de YouTube en el navegador, por ejemplo).
void sendToSpotifyWindow(int command)
{
    SpotifyWindow w;
    EnumWindows(findSpotify, reinterpret_cast<LPARAM>(&w));
    if (w.hwnd)
        SendMessageW(w.hwnd, WM_APPCOMMAND, WPARAM(w.hwnd), MAKELPARAM(0, command));
}

} // namespace

// --- Controles multimedia del sistema (Windows 10 y 11) ------------------------------------
// Las interfaces de WinRT que hacen falta, declaradas a mano con los identificadores y el orden de
// windows.media.control.h y windows.storage.streams.h del SDK de Windows: así compila igual con
// MinGW y con MSVC, sin C++/WinRT. Sus funciones se buscan al arrancar el hilo (Windows 7 no las
// tiene: entonces queda el título de la ventana).
// Fuera del espacio de nombres anónimo, como en las cabeceras del SDK: dentro, GCC (-O2 o más) sabe
// que ninguna clase del programa las implementa, da por imposible llamarlas y cambiaba la llamada a
// RequestAsync por un salto a __cxa_pure_virtual (que no existe): Kaint se cerraba al abrirse con
// Spotify Controls activado.
namespace KaintWinRT {
using String = void*; // HSTRING

struct Inspectable : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetIids(ULONG* count, IID** iids) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRuntimeClassName(String* name) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTrustLevel(int* level) = 0;
};
// Windows.Foundation.IAsyncInfo (Status: 0 en curso, 1 terminada, 2 cancelada, 3 error).
struct AsyncInfo : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Id(UINT32* id) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Status(int* status) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT* code) = 0;
    virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
const IID kAsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
// IAsyncOperation<T> de una interfaz T (solo hace falta GetResults).
struct AsyncOperation : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(void** result) = 0;
};
// IVectorView<T>
struct VectorView : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32 index, void** item) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32* size) = 0;
};
// Windows.Storage.Streams.IRandomAccessStreamReference
struct StreamReference : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE OpenReadAsync(AsyncOperation** operation) = 0;
};
// Windows.Media.Control.IGlobalSystemMediaTransportControlsSessionPlaybackInfo (4, sonando).
struct PlaybackInfo : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Controls(Inspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PlaybackStatus(int* value) = 0;
};
// ...SessionMediaProperties
struct MediaProperties : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Title(String* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Subtitle(String* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AlbumArtist(String* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Artist(String* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AlbumTitle(String* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TrackNumber(INT32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Genres(Inspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AlbumTrackCount(INT32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PlaybackType(Inspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Thumbnail(StreamReference** value) = 0;
};
// ...Session
struct Session : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_SourceAppUserModelId(String* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetMediaPropertiesAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTimelineProperties(Inspectable** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPlaybackInfo(PlaybackInfo** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryPlayAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryPauseAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryStopAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryRecordAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryFastForwardAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryRewindAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TrySkipNextAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TrySkipPreviousAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryChangeChannelUpAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryChangeChannelDownAsync(AsyncOperation** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryTogglePlayPauseAsync(AsyncOperation** operation) = 0;
};
// ...SessionManager
struct SessionManager : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE GetCurrentSession(Session** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSessions(VectorView** result) = 0;
};
struct SessionManagerStatics : Inspectable {
    virtual HRESULT STDMETHODCALLTYPE RequestAsync(AsyncOperation** operation) = 0;
};
const IID kSessionManagerStatics = {0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}};

// La interfaz se suelta al salir.
template <typename T>
struct Ref {
    T* p = nullptr;
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() { reset(); }
    void reset()
    {
        if (p)
            p->Release();
        p = nullptr;
    }
    T* operator->() const { return p; }
    T** put()
    {
        reset();
        return &p;
    }
    void** putVoid() { return reinterpret_cast<void**>(put()); }
    explicit operator bool() const { return p != nullptr; }
};

// Espera a que termine 'op' (como mucho 'ms', o hasta que se pida salir) y deja su resultado en 'out'.
template <typename T>
bool waitFor(AsyncOperation* op, Ref<T>& out, const std::atomic_bool& quit, int ms = 3000)
{
    out.reset();
    Ref<AsyncInfo> info;
    if (!op || FAILED(op->QueryInterface(kAsyncInfo, info.putVoid())) || !info)
        return false;
    int status = 0;
    for (int waited = 0; SUCCEEDED(info->get_Status(&status)) && status == 0; waited += 10) {
        if (quit || waited >= ms) {
            info->Cancel();
            return false;
        }
        Sleep(10);
    }
    return status == 1 && SUCCEEDED(op->GetResults(out.putVoid())) && out;
}

// Espera a que termine 'op' sin leer su resultado (las órdenes de reproducir, siguiente...).
inline void waitDone(AsyncOperation* op, const std::atomic_bool& quit, int ms = 2000)
{
    Ref<AsyncInfo> info;
    if (!op || FAILED(op->QueryInterface(kAsyncInfo, info.putVoid())) || !info)
        return;
    int status = 0;
    for (int waited = 0; SUCCEEDED(info->get_Status(&status)) && status == 0 && !quit && waited < ms; waited += 10)
        Sleep(10);
}
} // namespace KaintWinRT

namespace {
namespace rt = KaintWinRT;
#endif

// La carátula pequeña, con las esquinas algo redondeadas.
QPixmap rounded(const QPixmap& source, int side, qreal dpr)
{
    QPixmap out(QSize(side, side) * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, side, side), 3, 3);
    p.setClipPath(clip);
    p.drawPixmap(QRect(0, 0, side, side), source);
    return out;
}

} // namespace

#ifdef Q_OS_WIN
// El hilo que lee la sesión de Spotify de los controles multimedia del sistema (las operaciones de
// WinRT son asíncronas: se esperan aquí, no en la interfaz).
struct MediaControls::SystemMedia {
    struct Track {
        bool found = false;
        QString title, artist, key;
        bool playing = false;
        // Solo si cambió la canción (la de 'key'; si no, la interfaz ya la tiene).
        QImage cover;
    };

    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    std::atomic_bool quit{false};
    bool wanted = false;
    bool fresh = false;
    // La orden que falta mandar a Spotify (Command; None, ninguna).
    enum Command { None, PlayPause, Next, Previous };
    Command command = None;
    // Si hay controles multimedia del sistema: -1, todavía no se sabe; 0, no (Windows 7 y 8); 1, sí.
    int available = -1;
    Track result;
    // La canción cuya carátula ya se ve.
    QString coverKey;

    ~SystemMedia() { finish(); }

    void start(MediaControls* owner)
    {
        if (thread.joinable())
            return;
        quit = false;
        thread = std::thread([this, owner] { run(owner); });
    }
    void finish()
    {
        {
            std::lock_guard lock(mutex);
            quit = true;
        }
        wake.notify_all();
        if (thread.joinable())
            thread.join();
    }
    void request()
    {
        {
            std::lock_guard lock(mutex);
            wanted = true;
        }
        wake.notify_all();
    }
    void send(Command c)
    {
        {
            std::lock_guard lock(mutex);
            command = c;
            wanted = true;
        }
        wake.notify_all();
    }
    int state()
    {
        std::lock_guard lock(mutex);
        return available;
    }

    void run(MediaControls* owner);
};

void MediaControls::SystemMedia::run(MediaControls* owner)
{
    using RoInitializeFn = HRESULT(WINAPI*)(int);
    using RoUninitializeFn = void(WINAPI*)();
    using RoGetActivationFactoryFn = HRESULT(WINAPI*)(rt::String, REFIID, void**);
    using WindowsCreateStringFn = HRESULT(WINAPI*)(LPCWSTR, UINT32, rt::String*);
    using WindowsDeleteStringFn = HRESULT(WINAPI*)(rt::String);
    using WindowsGetStringRawBufferFn = LPCWSTR(WINAPI*)(rt::String, UINT32*);
    using CreateStreamFn = HRESULT(WINAPI*)(IUnknown*, REFIID, void**);
    HMODULE combase = LoadLibraryW(L"combase.dll");
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    auto find = [](HMODULE module, const char* name) { return module ? reinterpret_cast<void*>(GetProcAddress(module, name)) : nullptr; };
    const auto roInitialize = reinterpret_cast<RoInitializeFn>(find(combase, "RoInitialize"));
    const auto roUninitialize = reinterpret_cast<RoUninitializeFn>(find(combase, "RoUninitialize"));
    const auto getFactory = reinterpret_cast<RoGetActivationFactoryFn>(find(combase, "RoGetActivationFactory"));
    const auto createString = reinterpret_cast<WindowsCreateStringFn>(find(combase, "WindowsCreateString"));
    const auto deleteString = reinterpret_cast<WindowsDeleteStringFn>(find(combase, "WindowsDeleteString"));
    const auto rawBuffer = reinterpret_cast<WindowsGetStringRawBufferFn>(find(combase, "WindowsGetStringRawBuffer"));
    const auto createStream = reinterpret_cast<CreateStreamFn>(find(shcore, "CreateStreamOverRandomAccessStream"));
    const bool loaded = roInitialize && roUninitialize && getFactory && createString && deleteString && rawBuffer && createStream;
    // (RO_INIT_MULTITHREADED: las esperas no necesitan bucle de mensajes.)
    const bool initialized = loaded && SUCCEEDED(roInitialize(1));
    auto text = [&](rt::String s) {
        UINT32 length = 0;
        const wchar_t* chars = s ? rawBuffer(s, &length) : nullptr;
        QString out = chars ? QString::fromWCharArray(chars, int(length)) : QString();
        if (s)
            deleteString(s);
        return out;
    };

    rt::Ref<rt::SessionManager> manager;
    if (initialized) {
        static const wchar_t kClass[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
        rt::String name = nullptr;
        rt::Ref<rt::SessionManagerStatics> statics;
        rt::Ref<rt::AsyncOperation> op;
        if (SUCCEEDED(createString(kClass, UINT32(std::size(kClass) - 1), &name))
            && SUCCEEDED(getFactory(name, rt::kSessionManagerStatics, statics.putVoid())) && statics
            && SUCCEEDED(statics->RequestAsync(op.put())))
            rt::waitFor(op.p, manager, quit);
        if (name)
            deleteString(name);
    }

    std::unique_lock lock(mutex);
    available = manager ? 1 : 0;
    while (true) {
        wake.wait(lock, [this] { return quit || wanted; });
        if (quit)
            break;
        wanted = false;
        const QString haveCover = coverKey;
        const Command order = command;
        command = None;
        lock.unlock();

        Track t;
        rt::Ref<rt::VectorView> sessions;
        UINT32 count = 0;
        if (manager && SUCCEEDED(manager->GetSessions(sessions.put())) && sessions && SUCCEEDED(sessions->get_Size(&count))) {
            // La sesión de Spotify (Spotify.exe o la de la Microsoft Store), aunque suene otra cosa.
            rt::Ref<rt::Session> session;
            for (UINT32 i = 0; i < count && !session; ++i) {
                rt::Ref<rt::Session> candidate;
                rt::String app = nullptr;
                if (SUCCEEDED(sessions->GetAt(i, candidate.putVoid())) && candidate && SUCCEEDED(candidate->get_SourceAppUserModelId(&app))
                    && text(app).contains(QLatin1String("spotify"), Qt::CaseInsensitive))
                    std::swap(session.p, candidate.p);
            }
            // Los botones: la orden va a la sesión de Spotify, no a lo que esté sonando.
            if (session && order != None) {
                rt::Ref<rt::AsyncOperation> done;
                const HRESULT hr = order == Next       ? session->TrySkipNextAsync(done.put())
                                   : order == Previous ? session->TrySkipPreviousAsync(done.put())
                                                       : session->TryTogglePlayPauseAsync(done.put());
                if (SUCCEEDED(hr))
                    rt::waitDone(done.p, quit);
            }
            rt::Ref<rt::AsyncOperation> op;
            rt::Ref<rt::MediaProperties> props;
            if (session && SUCCEEDED(session->TryGetMediaPropertiesAsync(op.put())) && rt::waitFor(op.p, props, quit)) {
                rt::String title = nullptr, artist = nullptr;
                props->get_Title(&title);
                props->get_Artist(&artist);
                t.title = text(title);
                t.artist = text(artist);
                t.key = t.title + QLatin1Char('\n') + t.artist;
                t.found = !t.title.isEmpty() || !t.artist.isEmpty();
                rt::Ref<rt::PlaybackInfo> playback;
                int status = 0;
                if (SUCCEEDED(session->GetPlaybackInfo(playback.put())) && playback && SUCCEEDED(playback->get_PlaybackStatus(&status)))
                    t.playing = status == 4;
                // La carátula (la que enseña Windows en el volumen), solo al cambiar de canción.
                rt::Ref<rt::StreamReference> thumbnail;
                rt::Ref<rt::AsyncOperation> open;
                rt::Ref<rt::Inspectable> stream;
                rt::Ref<IStream> bytes;
                if (t.found && t.key != haveCover && SUCCEEDED(props->get_Thumbnail(thumbnail.put())) && thumbnail
                    && SUCCEEDED(thumbnail->OpenReadAsync(open.put())) && rt::waitFor(open.p, stream, quit)
                    && SUCCEEDED(createStream(stream.p, __uuidof(IStream), bytes.putVoid())) && bytes) {
                    QByteArray data;
                    char chunk[16384];
                    ULONG read = 0;
                    while (data.size() < 8 * 1024 * 1024 && SUCCEEDED(bytes->Read(chunk, sizeof(chunk), &read)) && read > 0)
                        data.append(chunk, qsizetype(read));
                    t.cover = QImage::fromData(data);
                }
            }
        }

        lock.lock();
        result = t;
        fresh = true;
        QMetaObject::invokeMethod(owner, [owner] { owner->applySystemMedia(); }, Qt::QueuedConnection);
    }
    lock.unlock();
    manager.reset();
    if (initialized)
        roUninitialize();
    if (shcore)
        FreeLibrary(shcore);
    if (combase)
        FreeLibrary(combase);
}
#endif

MediaControls::MediaControls(QWidget* parent)
    : QWidget(parent)
    , m_net(new QNetworkAccessManager(this))
{
    setObjectName(QStringLiteral("MediaControls"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 0, 8, 0);
    layout->setSpacing(4);
    m_art = new QLabel(this);
    m_art->setFixedSize(22, 22);
    m_text = new QLabel(this);
    m_text->setMaximumWidth(220);
    m_text->setMinimumWidth(40);
    auto button = [this](const QIcon& icon, const QString& tip, const char* method) {
        auto* b = new QToolButton(this);
        b->setIcon(icon);
        b->setIconSize(QSize(14, 14));
        b->setAutoRaise(true);
        b->setToolTip(tip);
        connect(b, &QToolButton::clicked, this, [this, method] { command(method); });
        return b;
    };
    m_prev = button(Icons::theme({"media-skip-backward"}), tr("Anterior"), "Previous");
    m_play = button(Icons::theme({"media-playback-start"}), tr("Reproducir o pausar"), "PlayPause");
    m_next = button(Icons::theme({"media-skip-forward"}), tr("Siguiente"), "Next");
    layout->addWidget(m_art);
    layout->addWidget(m_text);
    layout->addWidget(m_prev);
    layout->addWidget(m_play);
    layout->addWidget(m_next);
    m_timer.setInterval(1500);
    connect(&m_timer, &QTimer::timeout, this, &MediaControls::poll);
    hide();
}

MediaControls::~MediaControls()
{
#ifdef Q_OS_WIN
    // (Antes que nada más: el hilo deja de avisar a este objeto.)
    m_system.reset();
#endif
}

void MediaControls::setEnabledFeature(bool on)
{
    m_enabled = on;
    if (on) {
        m_timer.start();
        poll();
    } else {
        m_timer.stop();
#ifdef Q_OS_WIN
        m_system.reset();
#endif
        hide();
    }
}

void MediaControls::poll()
{
    if (!m_enabled)
        return;
#ifdef KAINT_MEDIA_MPRIS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface() || !bus.interface()->isServiceRegistered(kService)) {
        hide();
        return;
    }
    QDBusInterface props(kService, kPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus);
    const QDBusReply<QDBusVariant> status = props.call(QStringLiteral("Get"), kPlayer, QStringLiteral("PlaybackStatus"));
    const QDBusReply<QDBusVariant> meta = props.call(QStringLiteral("Get"), kPlayer, QStringLiteral("Metadata"));
    if (!meta.isValid()) {
        hide();
        return;
    }
    QVariantMap map;
    meta.value().variant().value<QDBusArgument>() >> map;
    QString artist;
    const QVariant artists = map.value(QStringLiteral("xesam:artist"));
    if (artists.canConvert<QDBusArgument>()) {
        QStringList list;
        artists.value<QDBusArgument>() >> list;
        artist = list.join(QStringLiteral(", "));
    } else {
        artist = artists.toStringList().join(QStringLiteral(", "));
    }
    setTrack(map.value(QStringLiteral("xesam:title")).toString(), artist,
             status.isValid() && status.value().variant().toString() == QLatin1String("Playing"),
             map.value(QStringLiteral("mpris:artUrl")).toString());
#elif defined(Q_OS_WIN)
    // Los controles multimedia del sistema, en su hilo (lo que lea llega a applySystemMedia). Sin
    // ellos, el título de la ventana (recorrer todas las ventanas cada vez, en la interfaz, era lo
    // que más costaba: con ellos no hace falta).
    if (!m_system)
        m_system = std::make_unique<SystemMedia>();
    m_system->start(this);
    m_system->request();
    if (m_system->state() != 1)
        pollWindow();
#else
    hide();
#endif
}

#ifdef Q_OS_WIN
void MediaControls::pollWindow()
{
    SpotifyWindow w;
    EnumWindows(findSpotify, reinterpret_cast<LPARAM>(&w));
    if (!w.found) {
        hide();
        return;
    }
    // «Artista - Canción»; en pausa, solo «Spotify...».
    const int dash = int(w.title.indexOf(QStringLiteral(" - ")));
    if (dash > 0)
        setTrack(w.title.mid(dash + 3), w.title.left(dash), true, QString());
    else
        setTrack(tr("En pausa"), QStringLiteral("Spotify"), false, QString());
}

void MediaControls::applySystemMedia()
{
    if (!m_system || !m_enabled)
        return;
    SystemMedia::Track t;
    {
        std::lock_guard lock(m_system->mutex);
        if (!m_system->fresh || m_system->available != 1)
            return;
        m_system->fresh = false;
        t = m_system->result;
    }
    // (Sin sesión de Spotify: cerrado o sin nada cargado.)
    if (!t.found) {
        hide();
        return;
    }
    // (Con otra canción, setTrack vuelve a poner el icono hasta que llega su carátula.)
    setTrack(t.title, t.artist, t.playing, QStringLiteral("smtc:") + t.key);
    if (!t.cover.isNull()) {
        m_art->setPixmap(rounded(QPixmap::fromImage(t.cover), 22, devicePixelRatioF()));
        std::lock_guard lock(m_system->mutex);
        m_system->coverKey = t.key;
    }
}
#endif

void MediaControls::setTrack(const QString& title, const QString& artist, bool playing, const QString& artUrl)
{
    if (title.isEmpty() && artist.isEmpty()) {
        hide();
        return;
    }
    m_title = title;
    m_artist = artist;
    const QString text = artist.isEmpty() || !m_showArtist ? title : QStringLiteral("%1 — %2").arg(title, artist);
    m_text->setText(m_text->fontMetrics().elidedText(text, Qt::ElideRight, m_text->maximumWidth()));
    m_text->setToolTip(text);
    m_play->setIcon(Icons::theme({playing ? "media-playback-pause" : "media-playback-start"}));
    // La carátula (de los servidores de Spotify, en https): solo cuando cambia.
    if (artUrl != m_artUrl) {
        m_artUrl = artUrl;
        m_art->setPixmap(Icons::theme({"spotify", "audio-x-generic", "media-optical-audio"}).pixmap(22, 22));
        if (artUrl.startsWith(QLatin1String("https://"))) {
            QNetworkRequest request{QUrl(artUrl)};
            request.setTransferTimeout(10000);
            QNetworkReply* reply = m_net->get(request);
            connect(reply, &QNetworkReply::finished, this, [this, reply, artUrl] {
                reply->deleteLater();
                QPixmap pm;
                if (reply->error() == QNetworkReply::NoError && artUrl == m_artUrl && pm.loadFromData(reply->read(2 * 1024 * 1024)))
                    m_art->setPixmap(rounded(pm, 22, devicePixelRatioF()));
            });
        }
    }
    m_art->setVisible(m_showArt);
    for (QToolButton* b : {m_prev, m_play, m_next})
        b->setVisible(m_showButtons);
    show();
}

void MediaControls::setOptions(bool art, bool artist, bool buttons, int textWidth)
{
    m_showArt = art;
    m_showArtist = artist;
    m_showButtons = buttons;
    m_text->setMaximumWidth(std::clamp(textWidth, 60, 600));
    m_art->setVisible(art);
    for (QToolButton* b : {m_prev, m_play, m_next})
        b->setVisible(buttons);
    if (!m_title.isEmpty() || !m_artist.isEmpty()) {
        const QString text = m_artist.isEmpty() || !artist ? m_title : QStringLiteral("%1 — %2").arg(m_title, m_artist);
        m_text->setText(m_text->fontMetrics().elidedText(text, Qt::ElideRight, m_text->maximumWidth()));
    }
}

void MediaControls::command(const char* method)
{
#ifdef KAINT_MEDIA_MPRIS
    QDBusInterface player(kService, kPath, kPlayer, QDBusConnection::sessionBus());
    player.call(QString::fromLatin1(method));
#elif defined(Q_OS_WIN)
    // Solo a Spotify: con los controles del sistema, a su sesión; si no (Windows 7 y 8), a su ventana.
    const QByteArray m(method);
    if (m_system && m_system->state() == 1)
        m_system->send(m == "Next"       ? SystemMedia::Next
                       : m == "Previous" ? SystemMedia::Previous
                                         : SystemMedia::PlayPause);
    else
        sendToSpotifyWindow(m == "Next" ? APPCOMMAND_MEDIA_NEXTTRACK : m == "Previous" ? APPCOMMAND_MEDIA_PREVIOUSTRACK : APPCOMMAND_MEDIA_PLAY_PAUSE);
#else
    Q_UNUSED(method);
#endif
    QTimer::singleShot(300, this, &MediaControls::poll);
}

#include "app/MediaControls.h"

#include "app/Icons.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

#ifdef KAINT_HAVE_DBUS
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusVariant>
#endif

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

#ifdef KAINT_HAVE_DBUS
const QString kService = QStringLiteral("org.mpris.MediaPlayer2.spotify");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
#endif

#ifdef Q_OS_WIN
// La ventana principal de Spotify: su título es «Artista - Canción» mientras suena (en pausa,
// «Spotify» o «Spotify Premium»).
struct SpotifyWindow {
    QString title;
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
    out->found = true;
    return FALSE;
}

void sendMediaKey(WORD key)
{
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = key;
    inputs[1] = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}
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

void MediaControls::setEnabledFeature(bool on)
{
    m_enabled = on;
    if (on) {
        m_timer.start();
        poll();
    } else {
        m_timer.stop();
        hide();
    }
}

void MediaControls::poll()
{
    if (!m_enabled)
        return;
#ifdef KAINT_HAVE_DBUS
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
#else
    hide();
#endif
}

void MediaControls::setTrack(const QString& title, const QString& artist, bool playing, const QString& artUrl)
{
    if (title.isEmpty() && artist.isEmpty()) {
        hide();
        return;
    }
    const QString text = artist.isEmpty() ? title : QStringLiteral("%1 — %2").arg(title, artist);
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
    m_art->setVisible(true);
    show();
}

void MediaControls::command(const char* method)
{
#ifdef KAINT_HAVE_DBUS
    QDBusInterface player(kService, kPath, kPlayer, QDBusConnection::sessionBus());
    player.call(QString::fromLatin1(method));
#elif defined(Q_OS_WIN)
    const QByteArray m(method);
    sendMediaKey(m == "Next" ? VK_MEDIA_NEXT_TRACK : m == "Previous" ? VK_MEDIA_PREV_TRACK : VK_MEDIA_PLAY_PAUSE);
#else
    Q_UNUSED(method);
#endif
    QTimer::singleShot(300, this, &MediaControls::poll);
}

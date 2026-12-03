#pragma once

#include <QPixmap>
#include <QTimer>
#include <QWidget>

class QLabel;
class QNetworkAccessManager;
class QToolButton;

// Complemento «Spotify Controls» (sección Kaint de Explorar complementos, de SSSerch): en la parte
// de arriba, la canción que suena en Spotify (carátula pequeña, nombre y artista) con los botones
// de anterior, reproducir o pausar y siguiente. En Linux con MPRIS (D-Bus, sin cuentas ni
// contraseñas); en Windows, el título de la ventana de Spotify y las teclas multimedia (sin
// carátula). Sin Spotify abierto no se ve.
class MediaControls : public QWidget {
    Q_OBJECT
public:
    explicit MediaControls(QWidget* parent = nullptr);

    // Encendido desde Explorar complementos (AppSettings::kaintFeatures contiene "spotify").
    void setEnabledFeature(bool on);

private:
    void poll();
    void command(const char* method);
    void setTrack(const QString& title, const QString& artist, bool playing, const QString& artUrl);

    QLabel* m_art = nullptr;
    QLabel* m_text = nullptr;
    QToolButton* m_prev = nullptr;
    QToolButton* m_play = nullptr;
    QToolButton* m_next = nullptr;
    QTimer m_timer;
    QNetworkAccessManager* m_net = nullptr;
    QString m_artUrl;
    bool m_enabled = false;
};

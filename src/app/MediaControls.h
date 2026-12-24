#pragma once

#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include <memory>

class QLabel;
class QNetworkAccessManager;
class QToolButton;
class MarqueeText;

// Complemento «Spotify Controls» (sección Kaint de Explorar complementos, de SSSerch): en la parte
// de arriba, la canción que suena en Spotify (carátula pequeña, nombre y artista) con los botones
// de anterior, reproducir o pausar y siguiente. En Linux con MPRIS (D-Bus, sin cuentas ni
// contraseñas); en Windows, los controles multimedia del sistema (lo que enseña el volumen de
// Windows: canción, artista y carátula) y las teclas multimedia; sin ellos (Windows 7 y 8), el
// título de la ventana de Spotify, sin carátula. Sin Spotify abierto no se ve.
class MediaControls : public QWidget {
    Q_OBJECT
public:
    explicit MediaControls(QWidget* parent = nullptr);
    ~MediaControls() override;

    // Encendido desde Explorar complementos (AppSettings::kaintFeatures contiene "spotify").
    void setEnabledFeature(bool on);
    // Su configuración (el botón de al lado de «Activar»): la carátula, el artista (y si va debajo
    // del nombre de la canción o al lado), los botones y el ancho máximo del texto.
    void setOptions(bool art, bool artist, bool buttons, int textWidth, bool artistBelow = true);

private:
    void poll();
    void command(const char* method);
    void setTrack(const QString& title, const QString& artist, bool playing, const QString& artUrl);
#ifdef Q_OS_WIN
    // Lo último que leyó el hilo de los controles multimedia del sistema.
    void applySystemMedia();
    // Sin ellos: el título de la ventana de Spotify.
    void pollWindow();
    struct SystemMedia;
    std::unique_ptr<SystemMedia> m_system;
#endif

    QLabel* m_art = nullptr;
    // El nombre de la canción y el artista: lo que no cabe se desplaza como un rótulo.
    MarqueeText* m_text = nullptr;
    QToolButton* m_prev = nullptr;
    QToolButton* m_play = nullptr;
    QToolButton* m_next = nullptr;
    QTimer m_timer;
    QNetworkAccessManager* m_net = nullptr;
    QString m_artUrl;
    bool m_enabled = false;
    bool m_showArt = true;
    bool m_showArtist = true;
    bool m_showButtons = true;
    bool m_artistBelow = true;
    QString m_title;
    QString m_artist;
};

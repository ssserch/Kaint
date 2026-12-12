#include "app/AndroidHome.h"

#include "app/Animations.h"
#include "app/Icons.h"
#include "core/Document.h"
#include "core/ImageIO.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QScrollerProperties>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr int kMaxRecents = 12;
constexpr char kStampProperty[] = "kaintRecentStamp";
constexpr char kKeyProperty[] = "kaintRecentKey";

// Las partes que entran una tras otra (.wl-in de Kaint.HTML): su turno (--d), cuándo nacieron,
// dónde van y con qué opacidad se dibujan.
constexpr char kStep[] = "homeStep";
constexpr char kBorn[] = "homeBorn";
constexpr char kBase[] = "homeBase";
constexpr char kOpacity[] = "homeOpacity";
constexpr qint64 kLongAgo = -1000000;

// Medidas de kaint.css (.welcome-*).
constexpr int kThumb = 100;    // .welcome-recent img: 100 × 100
constexpr int kBadgeRoom = 6;  // la X de quitar sale 6 px por arriba y por la derecha
constexpr int kGridGap = 14;   // .welcome-open-grid
constexpr int kLogoPad = 24;   // sitio alrededor del logo para su sombra

bool setting(const char* key)
{
    return QSettings().value(QLatin1String("android/") + QLatin1String(key), true).toBool();
}

// La imagen sobre blanco, reducida a 'side' como mucho.
QImage reduced(const QImage& source, int side)
{
    const double k = std::min(1.0, double(side) / std::max(source.width(), source.height()));
    QImage out(std::max(1, int(source.width() * k)), std::max(1, int(source.height() * k)), QImage::Format_RGB32);
    out.fill(Qt::white);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(out.rect(), source);
    return out;
}

// cubic-bezier(x1, y1, x2, y2) de CSS.
QEasingCurve bezier(qreal x1, qreal y1, qreal x2, qreal y2)
{
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(QPointF(x1, y1), QPointF(x2, y2), QPointF(1, 1));
    return c;
}

// La curva de las entradas (cubic-bezier(.2,.8,.2,1)) y «ease» de CSS, para t de 0 a 1 (recortado).
qreal quick(qreal t)
{
    static const QEasingCurve c = bezier(0.2, 0.8, 0.2, 1);
    return c.valueForProgress(std::clamp(t, 0.0, 1.0));
}

qreal ease(qreal t)
{
    static const QEasingCurve c = bezier(0.25, 0.1, 0.25, 1);
    return c.valueForProgress(std::clamp(t, 0.0, 1.0));
}

QColor white(qreal alpha)
{
    return QColor(255, 255, 255, int(std::round(255 * alpha)));
}

// La opacidad con la que se dibuja una parte: la suya por la de lo que la contiene, hasta la
// pantalla de inicio (su fundido al aparecer).
qreal pieceOpacity(const QWidget* w)
{
    qreal o = 1;
    for (; w; w = w->parentWidget()) {
        const QVariant v = w->property(kOpacity);
        if (v.isValid())
            o *= v.toReal();
        if (qobject_cast<const AndroidHome*>(w))
            break;
    }
    return o;
}

// La letra de w por k (como «1.3em») con el peso dado.
QFont em(const QWidget* w, qreal k, int weight = QFont::Normal)
{
    QFont f = w->font();
    if (f.pixelSize() > 0)
        f.setPixelSize(std::max(1, int(std::round(f.pixelSize() * k))));
    else
        f.setPointSizeF(f.pointSizeF() * k);
    f.setWeight(QFont::Weight(weight));
    return f;
}

// La letra más pequeña si el texto no cabe en 'width' (las tarjetas en pantallas estrechas).
QFont fitted(QFont f, const QString& text, qreal width)
{
    const qreal w = QFontMetricsF(f).horizontalAdvance(text);
    if (w <= width || w <= 0)
        return f;
    const qreal k = std::max(0.7, width / w);
    if (f.pixelSize() > 0)
        f.setPixelSize(std::max(1, int(f.pixelSize() * k)));
    else
        f.setPointSizeF(f.pointSizeF() * k);
    return f;
}

// Difumina reduciendo y volviendo a ampliar (basta para las sombras).
QImage blurred(const QImage& image, qreal radius)
{
    const qreal k = std::clamp(1.5 / std::max<qreal>(radius, 1), 0.02, 1.0);
    const QImage small = image.scaled(std::max(1, int(std::round(image.width() * k))), std::max(1, int(std::round(image.height() * k))),
                                      Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return small.scaled(image.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// Una sombra como drop-shadow o box-shadow: la silueta de 'image' en negro con 'alpha', difuminada
// 'blur' px. Tiene blurPad(blur, dpr) de más por cada lado.
qreal blurPad(qreal blur, qreal dpr)
{
    return std::ceil(blur * dpr) / dpr;
}

QImage shadowOf(QImage image, qreal blur, qreal alpha)
{
    const qreal dpr = image.devicePixelRatio();
    image.setDevicePixelRatio(1);
    const int pad = int(std::ceil(blur * dpr));
    QImage img(image.width() + 2 * pad, image.height() + 2 * pad, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.drawImage(pad, pad, image);
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(img.rect(), QColor(0, 0, 0, int(255 * alpha)));
    }
    QImage out = blurred(img, blur * dpr);
    out.setDevicePixelRatio(dpr);
    return out;
}

QImage roundedImage(const QSizeF& size, qreal radius, qreal dpr)
{
    QImage img((size * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    p.drawRoundedRect(QRectF(QPointF(), size), radius, radius);
    return img;
}

// El icono en blanco (el engranaje sobre el fondo oscuro).
QPixmap tinted(const QIcon& icon, int side, qreal dpr)
{
    QPixmap pm = icon.pixmap(QSize(side, side), dpr);
    if (pm.isNull())
        return pm;
    QPainter p(&pm);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(QRectF(0, 0, pm.width(), pm.height()), Qt::white);
    return pm;
}

// Una parte de la pantalla: se dibuja con su opacidad (la de su entrada) y, si se puede pulsar, al
// pulsarla se encoge un poco (transform: scale() en :active, transition 0.15s).
class Piece : public QAbstractButton {
public:
    explicit Piece(QWidget* parent, qreal downScale = 1, bool clickable = true)
        : QAbstractButton(parent)
        , m_downScale(downScale)
    {
        setFocusPolicy(Qt::NoFocus);
        if (clickable) {
            setCursor(Qt::PointingHandCursor);
            QObject::connect(this, &QAbstractButton::pressed, this, [this] { animatePress(1); });
            QObject::connect(this, &QAbstractButton::released, this, [this] { animatePress(0); });
        } else {
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }
    }

protected:
    virtual void draw(QPainter& p, const QRectF& r) = 0;
    qreal pressAmount() const { return m_press; }
    void animatePress(qreal to)
    {
        if (m_anim)
            m_anim->stop();
        QPointer<Piece> self(this);
        m_anim = Animations::run(this, m_press, to, 150, bezier(0.25, 0.1, 0.25, 1), [self](qreal v) {
            if (self) {
                self->m_press = v;
                self->update();
            }
        });
    }
    void paintEvent(QPaintEvent*) override
    {
        const qreal o = pieceOpacity(this);
        if (o <= 0.004)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setRenderHint(QPainter::TextAntialiasing);
        p.setOpacity(o);
        if (m_press > 0 && m_downScale != 1) {
            const qreal s = 1 - (1 - m_downScale) * m_press;
            const QPointF c = QRectF(rect()).center();
            p.translate(c);
            p.scale(s, s);
            p.translate(-c);
        }
        draw(p, QRectF(rect()));
    }

private:
    qreal m_downScale;
    qreal m_press = 0;
    QPointer<QVariantAnimation> m_anim;
};

// Un texto: el nombre, la versión (en su píldora), «Recientes», el título de Abrir y el aviso de
// que no hay recientes.
class TextPiece : public Piece {
public:
    TextPiece(const QString& text, QFont font, qreal alpha, QWidget* parent, int flags = Qt::AlignCenter, qreal letterSpacing = 0)
        : Piece(parent, 1, false)
        , m_alpha(alpha)
        , m_flags(flags)
    {
        if (letterSpacing != 0)
            font.setLetterSpacing(QFont::AbsoluteSpacing, letterSpacing * QFontInfo(font).pixelSize());
        setFont(font);
        setText(text);
    }
    // .welcome-version: padding 2px 10px; border-radius 10px; fondo blanco al 12 %.
    void setPill(bool on) { m_pill = on; }

protected:
    void draw(QPainter& p, const QRectF& r) override
    {
        if (m_pill) {
            p.setPen(Qt::NoPen);
            p.setBrush(white(0.12));
            p.drawRoundedRect(r, std::min<qreal>(10, r.height() / 2), std::min<qreal>(10, r.height() / 2));
        }
        p.setFont(font());
        p.setPen(white(m_alpha));
        p.drawText(r, m_flags, text());
    }

private:
    qreal m_alpha;
    int m_flags;
    bool m_pill = false;
};

// El logo (.welcome-logo: 92 px con drop-shadow(0 10px 24px rgba(0,0,0,.45))). El widget es mayor
// para que quepa la sombra: kLogoPad por los lados y arriba, y 10 más por abajo.
class LogoPiece : public Piece {
public:
    explicit LogoPiece(QWidget* parent)
        : Piece(parent, 1, false)
    {
    }

protected:
    void draw(QPainter& p, const QRectF& r) override
    {
        const QRectF logo = r.adjusted(kLogoPad, kLogoPad, -kLogoPad, -kLogoPad - 10);
        const int side = int(std::round(logo.width()));
        if (side <= 0)
            return;
        const qreal dpr = devicePixelRatioF();
        if (m_side != side || m_dpr != dpr) {
            m_side = side;
            m_dpr = dpr;
            m_logo = Icons::app().pixmap(QSize(side, side), dpr).toImage().scaled(QSize(side, side) * dpr, Qt::KeepAspectRatio,
                                                                                  Qt::SmoothTransformation);
            m_logo.setDevicePixelRatio(dpr);
            m_shadow = shadowOf(m_logo, 24, 0.45);
        }
        const qreal pad = blurPad(24, dpr);
        p.drawImage(logo.topLeft() + QPointF(-pad, 10 - pad), m_shadow);
        p.drawImage(logo.topLeft(), m_logo);
    }

private:
    int m_side = 0;
    qreal m_dpr = 0;
    QImage m_logo;
    QImage m_shadow;
};

// Nueva, Abrir y Colaboración (.welcome-action): una tarjeta de cristal redondeada con el icono en un
// cuadro blanco con sombra (.welcome-circle) y el texto debajo; la de Nueva, azul.
class CardPiece : public Piece {
public:
    CardPiece(const QIcon& icon, const QString& text, bool primary, QWidget* parent)
        : Piece(parent, 0.96)
        , m_primary(primary)
    {
        setIcon(icon);
        setText(text);
        setFont(em(parent, 1, QFont::DemiBold));
    }
    static int heightFor(const QFont& f) { return 18 + 56 + 10 + QFontMetrics(f).height() + 14; }

protected:
    void draw(QPainter& p, const QRectF& r) override
    {
        const QRectF box = r.adjusted(0.5, 0.5, -0.5, -0.5);
        if (m_primary) {
            // linear-gradient(160deg, rgba(0,120,215,.55), rgba(0,90,170,.35)).
            const qreal a = qDegreesToRadians(160.0);
            const QPointF dir(std::sin(a), -std::cos(a));
            const qreal len = std::abs(box.width() * std::sin(a)) + std::abs(box.height() * std::cos(a));
            QLinearGradient g(box.center() - dir * len / 2, box.center() + dir * len / 2);
            g.setColorAt(0, QColor(0, 120, 215, 140));
            g.setColorAt(1, QColor(0, 90, 170, 89));
            p.setBrush(g);
            p.setPen(QPen(QColor(120, 190, 255, 115), 1));
        } else {
            p.setBrush(white(0.08 + 0.10 * pressAmount()));
            p.setPen(QPen(white(0.14), 1));
        }
        p.drawRoundedRect(box, 20, 20);
        const QRectF square(std::round(r.center().x() - 28), r.top() + 18, 56, 56);
        const qreal dpr = devicePixelRatioF();
        if (m_shadow.isNull() || m_dpr != dpr) {
            m_dpr = dpr;
            m_shadow = shadowOf(roundedImage(QSizeF(56, 56), 18, dpr), 16, 0.25);
        }
        const qreal pad = blurPad(16, dpr);
        p.drawImage(square.topLeft() + QPointF(-pad, 6 - pad), m_shadow);
        p.setPen(Qt::NoPen);
        p.setBrush(white(0.92));
        p.drawRoundedRect(square, 18, 18);
        icon().paint(&p, square.adjusted(12, 12, -12, -12).toRect());
        p.setFont(fitted(font(), text(), r.width() - 12));
        p.setPen(Qt::white);
        p.drawText(QRectF(r.left() + 4, square.bottom() + 10, r.width() - 8, std::max<qreal>(0, r.bottom() - square.bottom() - 10)),
                   Qt::AlignHCenter | Qt::AlignTop, text());
    }

private:
    bool m_primary;
    qreal m_dpr = 0;
    QImage m_shadow;
};

// El engranaje y «‹ Volver» (.welcome-gear, .welcome-back): un círculo (o una píldora con texto) de
// cristal que al pulsarlo se encoge un poco y se aclara.
class GlassButton : public Piece {
public:
    explicit GlassButton(QWidget* parent)
        : Piece(parent, 0.94)
    {
    }

protected:
    void draw(QPainter& p, const QRectF& r) override
    {
        const QRectF box = r.adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(white(0.18), 1));
        p.setBrush(white(0.10 + 0.10 * pressAmount()));
        p.drawRoundedRect(box, box.height() / 2, box.height() / 2);
        if (!icon().isNull()) {
            const qreal dpr = devicePixelRatioF();
            if (m_pixmap.isNull() || m_dpr != dpr) {
                m_dpr = dpr;
                m_pixmap = tinted(icon(), 22, dpr);
            }
            p.drawPixmap(QRectF(r.center() - QPointF(11, 11), QSizeF(22, 22)), m_pixmap, QRectF(m_pixmap.rect()));
        } else {
            p.setFont(font());
            p.setPen(Qt::white);
            p.drawText(r, Qt::AlignCenter, text());
        }
    }

private:
    qreal m_dpr = 0;
    QPixmap m_pixmap;
};

// «Importar del dispositivo…» (.welcome-import): una píldora azul con el icono y el texto en negrita.
class ImportPiece : public Piece {
public:
    explicit ImportPiece(QWidget* parent)
        : Piece(parent, 0.96)
    {
        setObjectName(QStringLiteral("HomeImport"));
        setFont(em(parent, 1, QFont::Bold));
    }
    int naturalWidth() const { return 22 + 20 + 8 + QFontMetrics(font()).horizontalAdvance(text()) + 22; }
    int naturalHeight() const { return 12 + std::max(20, QFontMetrics(font()).height()) + 12; }

protected:
    void draw(QPainter& p, const QRectF& r) override
    {
        const QRectF box = r.adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(QColor(120, 190, 255, 115), 1));
        p.setBrush(QColor(0, 120, 215, int(115 + 50 * pressAmount())));
        const qreal radius = std::min<qreal>(24, box.height() / 2);
        p.drawRoundedRect(box, radius, radius);
        const QFontMetrics fm(font());
        const QString t = fm.elidedText(text(), Qt::ElideRight, std::max(0, int(r.width()) - 72));
        const qreal tw = fm.horizontalAdvance(t);
        const qreal x = std::round(r.center().x() - (20 + 8 + tw) / 2);
        icon().paint(&p, QRect(int(x), int(std::round(r.center().y() - 10)), 20, 20));
        p.setFont(font());
        p.setPen(Qt::white);
        p.drawText(QRectF(x + 28, r.top(), tw + 4, r.height()), Qt::AlignVCenter | Qt::AlignLeft, t);
    }
};

// Una reciente (.welcome-recent): la miniatura de 100 × 100 con el nombre debajo. Mantenerla pulsada
// (o el clic derecho) avisa para mostrar las X de quitar; con ellas a la vista, la miniatura tiembla
// (recent-wiggle).
class RecentTile : public Piece {
public:
    RecentTile(const AndroidRecents::Entry& entry, QWidget* parent)
        : Piece(parent, 0.95)
        , m_thumb(entry.thumb)
    {
        setObjectName(QStringLiteral("HomeRecent"));
        setText(entry.name);
        setToolTip(entry.name);
        setFont(em(parent, 0.85));
        m_hold.setSingleShot(true);
        m_hold.setInterval(550);
        QObject::connect(&m_hold, &QTimer::timeout, this, [this] {
            if (scrolling())
                return;
            m_long = true;
            if (onLongPress)
                onLongPress();
        });
    }
    std::function<void()> onLongPress;
    static int heightFor(const QFont& f) { return kThumb + 6 + QFontMetrics(f).height(); }

    void setWiggle(bool on)
    {
        if (!on || !Animations::enabled()) {
            if (m_wiggle)
                m_wiggle->stop();
            m_angle = 0;
            update();
            return;
        }
        if (!m_wiggle) {
            // rotate(-1.5deg) ↔ rotate(1.5deg), 0.28s ease-in-out alternate.
            m_wiggle = new QVariantAnimation(this);
            m_wiggle->setStartValue(-1.5);
            m_wiggle->setKeyValueAt(0.5, 1.5);
            m_wiggle->setEndValue(-1.5);
            m_wiggle->setDuration(560);
            m_wiggle->setEasingCurve(QEasingCurve::InOutSine);
            m_wiggle->setLoopCount(-1);
            QObject::connect(m_wiggle, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
                m_angle = v.toReal();
                update();
            });
        }
        m_wiggle->start();
        m_wiggle->setCurrentTime(QRandomGenerator::global()->bounded(m_wiggle->duration()));
    }

protected:
    void draw(QPainter& p, const QRectF& r) override
    {
        const QRectF img(r.left() + 0.5, r.top() + 0.5, kThumb - 1, kThumb - 1);
        p.save();
        if (m_angle != 0) {
            p.translate(img.center());
            p.rotate(m_angle);
            p.translate(-img.center());
        }
        QPainterPath clip;
        clip.addRoundedRect(img, 14, 14);
        p.fillPath(clip, Qt::white);
        if (!m_thumb.isNull()) {
            // object-fit: cover.
            const QSizeF fit = QSizeF(m_thumb.size()).scaled(img.size(), Qt::KeepAspectRatioByExpanding);
            p.save();
            p.setClipPath(clip);
            p.drawImage(QRectF(img.center() - QPointF(fit.width() / 2, fit.height() / 2), fit), m_thumb);
            p.restore();
        }
        p.setPen(QPen(white(0.16), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(clip);
        p.restore();
        p.setFont(font());
        p.setPen(white(0.9));
        const QString name = QFontMetrics(font()).elidedText(text(), Qt::ElideRight, int(r.width()));
        p.drawText(QRectF(r.left(), r.top() + kThumb + 6, r.width(), std::max<qreal>(0, r.height() - kThumb - 6)),
                   Qt::AlignHCenter | Qt::AlignTop, name);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        m_long = false;
        m_pressPos = e->position().toPoint();
        m_hold.start();
        QAbstractButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if ((e->position().toPoint() - m_pressPos).manhattanLength() > 10)
            m_hold.stop();
        QAbstractButton::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        m_hold.stop();
        if (m_long) {
            m_long = false;
            setDown(false);
            animatePress(0);
            return;
        }
        QAbstractButton::mouseReleaseEvent(e);
    }
    void contextMenuEvent(QContextMenuEvent*) override
    {
        m_hold.stop();
        if (onLongPress)
            onLongPress();
    }

private:
    // Si la tira o la cuadrícula se está desplazando con el dedo (entonces no es mantener pulsada).
    bool scrolling() const
    {
        for (const QWidget* w = parentWidget(); w; w = w->parentWidget()) {
            if (QScroller::hasScroller(const_cast<QWidget*>(w))) {
                const QScroller::State s = QScroller::scroller(const_cast<QWidget*>(w))->state();
                if (s == QScroller::Dragging || s == QScroller::Scrolling)
                    return true;
            }
        }
        return false;
    }

    QImage m_thumb;
    QTimer m_hold;
    QPoint m_pressPos;
    bool m_long = false;
    QVariantAnimation* m_wiggle = nullptr;
    qreal m_angle = 0;
};

// La X roja de cada reciente (.welcome-recent-remove: 26 px, borde blanco de 2 px, sombra). Dibujada
// aquí (los caracteres de símbolos no están en todas las fuentes de Android y salía un cuadro
// vacío). Aparece creciendo con un pequeño rebote y se va encogiendo.
class RemoveBadge : public QAbstractButton {
public:
    explicit RemoveBadge(QWidget* parent)
        : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(28, 30);
    }

    void pop(bool in, int delay = 0)
    {
        if (m_anim)
            m_anim->stop();
        if (in && isHidden()) {
            m_scale = 0;
            show();
        } else if (!in && isHidden()) {
            return;
        }
        const qreal from = m_scale;
        QPointer<RemoveBadge> guard(this);
        auto start = [guard, in, from] {
            if (!guard)
                return;
            guard->m_anim = Animations::run(guard, from, in ? 1.0 : 0.0, in ? 260 : 140, in ? QEasingCurve::OutBack : QEasingCurve::InCubic,
                                            [guard](qreal v) {
                                                if (guard) {
                                                    guard->m_scale = v;
                                                    guard->update();
                                                }
                                            },
                                            [guard, in] {
                                                if (guard && !in)
                                                    guard->hide();
                                            });
        };
        if (delay > 0 && Animations::enabled())
            QTimer::singleShot(delay, this, start);
        else
            start();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (m_scale <= 0.01)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(pieceOpacity(this));
        const QRectF circle(1, 0, 26, 26);
        const QPointF c = circle.center();
        p.translate(c);
        p.scale(m_scale, m_scale);
        p.translate(-c);
        // box-shadow: 0 2px 6px rgba(0,0,0,.35), a grandes rasgos.
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 3; ++i) {
            p.setBrush(QColor(0, 0, 0, 30 - i * 8));
            p.drawEllipse(circle.translated(0, 2).adjusted(-i, -i, i, i));
        }
        p.setBrush(isDown() ? QColor(0xa8, 0x24, 0x28) : QColor(0xd1, 0x34, 0x38));
        p.setPen(QPen(Qt::white, 2));
        p.drawEllipse(circle.adjusted(1, 1, -1, -1));
        // ✕ (13 px).
        p.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap));
        const qreal k = 3.6;
        p.drawLine(c + QPointF(-k, -k), c + QPointF(k, k));
        p.drawLine(c + QPointF(k, -k), c + QPointF(-k, k));
    }

private:
    qreal m_scale = 1;
    QPointer<QVariantAnimation> m_anim;
};

// El aviso de la beta: una tarjeta en el centro sobre la ventana oscurecida, con el estilo de la
// pantalla de inicio. Entra subiendo y apareciendo y se va con un fundido. La tarjeta se coloca a mano
// (su alto según el ancho, con el texto ajustado) para que nunca quede cortada.
class BetaNotice : public QWidget {
public:
    explicit BetaNotice(QWidget* window)
        : QWidget(window)
    {
        setObjectName(QStringLiteral("KaintBetaNotice"));
        setAttribute(Qt::WA_DeleteOnClose);
        setStyleSheet(QStringLiteral(
            "#BetaCard { background: #161920; border: 1px solid rgba(255,255,255,40); border-radius: 20px; }"
            "#BetaCard QLabel, #BetaCard QCheckBox { color: white; background: transparent; }"
            "#BetaCard QLabel#BetaPill { color: #1b1b1b; background: #ffb340; border-radius: 9px; padding: 1px 8px;"
            " font-weight: bold; }"
            "#BetaCard QPushButton { color: white; background: rgba(0,120,215,200); border: 1px solid rgba(120,190,255,115);"
            " border-radius: 20px; min-height: 38px; padding: 0 22px; font-weight: bold; }"
            "#BetaCard QPushButton:pressed { background: rgba(0,90,170,230); }"));
        window->installEventFilter(this);
        m_card = new QFrame(this);
        m_card->setObjectName(QStringLiteral("BetaCard"));

        auto* l = new QVBoxLayout(m_card);
        l->setContentsMargins(20, 18, 20, 16);
        l->setSpacing(10);
        auto* head = new QHBoxLayout;
        head->setSpacing(10);
        auto* logo = new QLabel(m_card);
        logo->setPixmap(Icons::app().pixmap(44, 44));
        auto* name = new QLabel(QStringLiteral("Kaint.App"), m_card);
        QFont nf = name->font();
        nf.setPointSizeF(nf.pointSizeF() * 1.5);
        nf.setWeight(QFont::DemiBold);
        name->setFont(nf);
        auto* pill = new QLabel(QStringLiteral("BETA"), m_card);
        pill->setObjectName(QStringLiteral("BetaPill"));
        head->addWidget(logo);
        head->addWidget(name);
        head->addWidget(pill, 0, Qt::AlignVCenter);
        head->addStretch();
        l->addLayout(head);
        auto text = [this, l](const QString& t, bool dim) {
            auto* label = new QLabel(t, m_card);
            label->setWordWrap(true);
            if (dim)
                label->setStyleSheet(QStringLiteral("color: rgba(255,255,255,190);"));
            l->addWidget(label);
        };
        text(AndroidHome::tr("Esta versión de Kaint para Android está en BETA: puede que le falten cosas o que tenga errores."), false);
        text(AndroidHome::tr("A diferencia del Kaint.APK normal (hecho en JavaScript, a partir de Kaint.HTML), esta versión está escrita "
                             "en C++: es el mismo Kaint del escritorio, más fluido. Su posible nombre nuevo es «Kaint.App»."),
             true);
        auto* noAgain = new QCheckBox(AndroidHome::tr("No mostrar otra vez"), m_card);
        noAgain->setObjectName(QStringLiteral("BetaNoAgain"));
        auto* ok = new QPushButton(AndroidHome::tr("Entendido"), m_card);
        ok->setObjectName(QStringLiteral("BetaOk"));
        ok->setCursor(Qt::PointingHandCursor);
        m_bottom = new QBoxLayout(QBoxLayout::LeftToRight);
        m_bottom->setSpacing(10);
        m_bottom->addWidget(noAgain, 1);
        m_bottom->addWidget(ok);
        l->addSpacing(4);
        l->addLayout(m_bottom);
        connect(ok, &QPushButton::clicked, this, [this, noAgain] {
            if (noAgain->isChecked())
                QSettings().setValue(QStringLiteral("android/betaNoticeHidden"), true);
            dismiss();
        });
        setGeometry(window->rect());
    }

    void appear()
    {
        raise();
        show();
        layoutCard();
        if (!Animations::enabled())
            return;
        auto* fade = new QGraphicsOpacityEffect(this);
        fade->setOpacity(0);
        setGraphicsEffect(fade);
        QPointer<QGraphicsOpacityEffect> guard(fade);
        Animations::run(this, 0, 1, 500, Animations::listMoveCurve(), [this, guard](qreal t) {
            if (guard)
                guard->setOpacity(t);
            m_offset = int(std::round(16 * (1 - t)));
            layoutCard();
        }, [this] {
            setGraphicsEffect(nullptr);
            m_offset = 0;
            layoutCard();
        });
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter(this).fillRect(rect(), QColor(5, 7, 12, 150));
    }
    void mousePressEvent(QMouseEvent* e) override { e->accept(); }
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (watched == parentWidget() && e->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return false;
    }
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        layoutCard();
    }

private:
    void layoutCard()
    {
        const int w = std::max(0, std::min(420, width() - 32));
        // En pantallas muy estrechas, la casilla encima del botón.
        m_bottom->setDirection(w < 300 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        QLayout* l = m_card->layout();
        l->invalidate();
        int h = l->hasHeightForWidth() ? l->heightForWidth(w) : l->sizeHint().height();
        h = std::min(std::max(h, l->minimumSize().height()), std::max(0, height() - 32));
        m_card->setGeometry((width() - w) / 2, (height() - h) / 2 + m_offset, w, h);
    }
    void dismiss()
    {
        if (m_leaving)
            return;
        m_leaving = true;
        if (!Animations::enabled()) {
            close();
            return;
        }
        auto* fade = new QGraphicsOpacityEffect(this);
        setGraphicsEffect(fade);
        QPointer<QGraphicsOpacityEffect> guard(fade);
        Animations::run(this, 1, 0, 200, QEasingCurve::InCubic, [guard](qreal t) {
            if (guard)
                guard->setOpacity(t);
        }, [this] { close(); });
    }

    QFrame* m_card = nullptr;
    QBoxLayout* m_bottom = nullptr;
    int m_offset = 0;
    bool m_leaving = false;
};

// Cuánto ha entrado una parte (0 → 1) en el momento now.
qreal entered(const QWidget* w, qint64 now)
{
    const QVariant born = w->property(kBorn);
    if (!born.isValid())
        return 1;
    return quick(double(now - born.toLongLong() - (w->property(kStep).toInt() * 70 + 80)) / 500.0);
}

} // namespace

QWidget* AndroidHome::showBetaNotice(QWidget* window)
{
    if (!window || QSettings().value(QStringLiteral("android/betaNoticeHidden"), false).toBool())
        return nullptr;
    auto* notice = new BetaNotice(window);
    notice->appear();
    return notice;
}

// --- Recientes ---------------------------------------------------------------------------------

namespace AndroidRecents {

QString directory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/recents");
}

QList<Entry> list()
{
    QList<Entry> out;
    const QDir root(directory());
    for (const QString& key : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDir dir(root.filePath(key));
        QFile meta(dir.filePath(QStringLiteral("meta.json")));
        if (!meta.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(meta.readAll()).object();
        Entry e;
        e.key = key;
        e.name = o.value(QStringLiteral("name")).toString();
        e.file = dir.filePath(o.value(QStringLiteral("file")).toString());
        e.thumb = dir.filePath(QStringLiteral("thumb.jpg"));
        e.background = dir.filePath(QStringLiteral("background.jpg"));
        e.time = qint64(o.value(QStringLiteral("time")).toDouble());
        if (QFileInfo::exists(e.file))
            out << e;
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.time > b.time; });
    return out;
}

void forget(const QString& key)
{
    if (!key.isEmpty() && !key.contains(QLatin1Char('/')))
        QDir(directory() + QLatin1Char('/') + key).removeRecursively();
}

void remember(const Document* doc)
{
    if (!doc || qint64(doc->size().width()) * doc->size().height() > 64'000'000)
        return;
    auto* mutableDoc = const_cast<Document*>(doc);
    // Solo si cambió desde la última vez (si no, cada vez que se sale de la app se guardaría entera).
    const QString stamp = QStringLiteral("%1/%2").arg(doc->undoStack()->index()).arg(doc->undoStack()->count());
    if (doc->property(kStampProperty).toString() == stamp)
        return;
    QString key = doc->property(kKeyProperty).toString();
    // Una copia abierta de las recientes sigue en su carpeta.
    const QFileInfo opened(doc->filePath());
    if (key.isEmpty() && !doc->filePath().isEmpty() && opened.absolutePath().startsWith(directory() + QLatin1Char('/')))
        key = opened.dir().dirName();
    if (key.isEmpty())
        key = QString::number(QDateTime::currentMSecsSinceEpoch(), 36) + QLatin1Char('-')
              + QString::number(QRandomGenerator::global()->bounded(46656, 1679616), 36);
    QDir dir(directory() + QLatin1Char('/') + key);
    if (!dir.mkpath(QStringLiteral(".")))
        return;
    QString name = QFileInfo(doc->displayName()).completeBaseName();
    name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|%]")), QStringLiteral("_"));
    if (name.trimmed().isEmpty())
        name = QStringLiteral("Kaint");
    const QString file = dir.filePath(name + QStringLiteral(".ora"));
    if (!(file == doc->filePath() && !doc->isModified())) {
        const QString part = dir.filePath(QStringLiteral("saving.ora"));
        QString error;
        if (!ImageIO::save(doc, part, 100, &error)) {
            QFile::remove(part);
            return;
        }
        for (const QString& old : dir.entryList({QStringLiteral("*.ora")}, QDir::Files))
            if (old != QLatin1String("saving.ora"))
                QFile::remove(dir.filePath(old));
        QFile::rename(part, file);
    }
    const QImage flat = doc->flattened();
    reduced(flat, 220).save(dir.filePath(QStringLiteral("thumb.jpg")), "JPG", 82);
    reduced(flat, 720).save(dir.filePath(QStringLiteral("background.jpg")), "JPG", 82);
    QFile meta(dir.filePath(QStringLiteral("meta.json")));
    if (meta.open(QIODevice::WriteOnly | QIODevice::Truncate))
        meta.write(QJsonDocument(QJsonObject{{QStringLiteral("name"), name},
                                             {QStringLiteral("file"), QFileInfo(file).fileName()},
                                             {QStringLiteral("time"), double(QDateTime::currentMSecsSinceEpoch())}})
                       .toJson(QJsonDocument::Compact));
    mutableDoc->setProperty(kKeyProperty, key);
    mutableDoc->setProperty(kStampProperty, stamp);
    const QList<Entry> all = list();
    for (int i = kMaxRecents; i < all.size(); ++i)
        forget(all[i].key);
}

} // namespace AndroidRecents

// --- La pantalla ----------------------------------------------------------------------------------

AndroidHome::AndroidHome(QWidget* window, Hooks hooks)
    : QWidget(window)
    , m_hooks(std::move(hooks))
{
    setObjectName(QStringLiteral("AndroidHome"));
    setAttribute(Qt::WA_StyledBackground, false);
    // Las listas de recientes, sin fondo ni borde (el tema de Kaint pinta las de siempre).
    setStyleSheet(QStringLiteral(
        "#AndroidHome QScrollArea, #AndroidHome QScrollArea > QWidget > QWidget { background: transparent; border: none; }"));
    m_clock.start();
    window->installEventFilter(this);
    // Un toque fuera de las recientes deja de mostrar las X (y el botón Atrás: installBackKey).
    qApp->installEventFilter(this);
    setGeometry(window->rect());
    hide();
}

bool AndroidHome::showAtStart()
{
    return setting("welcome");
}

void AndroidHome::present(bool animate)
{
    m_leaving = false;
    m_leaveTime = -1;
    m_snapshot = QPixmap();
    m_removing = false;
    m_then = {};
    m_recents = AndroidRecents::list();
    // Sin animate (al abrir la app) aparece de golpe, pero el fondo y cada parte entran igual.
    m_rootFade = animate;
    m_presentTime = Animations::enabled() ? m_clock.elapsed() : kLongAgo;
    setGeometry(parentWidget()->rect());
    makeBackdrop();
    render();
    raise();
    show();
    setFocus();
    startTicker();
}

void AndroidHome::leave(const std::function<void()>& then)
{
    if (m_leaving || isHidden())
        return;
    m_leaving = true;
    m_then = then;
    if (!Animations::enabled()) {
        finishLeave();
        return;
    }
    // Lo de encima, tal como se ve, en una imagen: se agranda un poco y se desvanece mientras la
    // pantalla se va (.kaint-welcome.leaving).
    const qreal dpr = devicePixelRatioF();
    QPixmap snap(QSize(int(std::ceil(width() * dpr)), int(std::ceil(height() * dpr))));
    snap.setDevicePixelRatio(dpr);
    snap.fill(Qt::transparent);
    const QVariant root = property(kOpacity);
    setProperty(kOpacity, 1.0);
    m_snapshotting = true;
    QWidget::render(&snap, QPoint(), QRegion(rect()), QWidget::DrawChildren);
    m_snapshotting = false;
    setProperty(kOpacity, root);
    m_snapshot = snap;
    for (QWidget* child : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        child->hide();
    m_leaveTime = m_clock.elapsed();
    startTicker();
}

void AndroidHome::finishLeave()
{
    if (m_ticker)
        m_ticker->stop();
    hide();
    m_leaving = false;
    m_leaveTime = -1;
    m_snapshot = QPixmap();
    if (const std::function<void()> then = std::exchange(m_then, {}))
        then();
}

void AndroidHome::rememberOpen()
{
    if (!m_hooks.documents)
        return;
    for (Document* doc : m_hooks.documents())
        if (doc && (doc->isModified() || !doc->filePath().isEmpty() || doc->property(kKeyProperty).isValid()))
            AndroidRecents::remember(doc);
}

void AndroidHome::installBackKey(std::function<bool()> closeSomething)
{
    m_closeSomething = std::move(closeSomething);
    qApp->installEventFilter(this);
}

QMargins AndroidHome::safeArea() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (const QWindow* w = window()->windowHandle())
        return w->safeAreaMargins();
#endif
    return {};
}

void AndroidHome::makeBackdrop()
{
    // .welcome-backdrop: inset -8% (un 16 % mayor que la pantalla). La última imagen reducida a 32 px
    // y ampliada (ya queda difuminada, como blurredBackground() de Welcome.js) o, sin ella, dos luces
    // suaves del acento sobre casi negro. Se prepara una vez; al entrar solo se escala.
    const QSizeF full(width() * 1.16, height() * 1.16);
    if (full.isEmpty()) {
        m_backdrop = QPixmap();
        return;
    }
    QImage source;
    if (setting("welcomeBackground") && !m_recents.isEmpty()) {
        const QImage big(m_recents.first().background);
        if (!big.isNull())
            source = big.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    // Es borroso: no hace falta toda la resolución de la pantalla.
    const qreal dpr = std::min<qreal>(devicePixelRatioF(), 1.5);
    QImage img((full * dpr).toSize(), QImage::Format_RGB32);
    img.setDevicePixelRatio(dpr);
    QPainter p(&img);
    const QRectF all(QPointF(), full);
    p.fillRect(all, QColor(0x0b, 0x0d, 0x12));
    if (!source.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSizeF fit = QSizeF(source.size()).scaled(full, Qt::KeepAspectRatioByExpanding);
        p.drawImage(QRectF(QPointF((full.width() - fit.width()) / 2, (full.height() - fit.height()) / 2), fit), source);
    } else {
        // radial-gradient(60% 45% at 20% 15%, rgba(0,120,215,.35), transparent 70%) y
        // radial-gradient(55% 40% at 85% 85%, rgba(31,209,185,.22), transparent 70%).
        auto glow = [&](qreal cx, qreal cy, qreal rx, qreal ry, QColor color) {
            QRadialGradient g(QPointF(0, 0), 1);
            g.setColorAt(0, color);
            color.setAlpha(0);
            g.setColorAt(0.7, color);
            g.setColorAt(1, color);
            QBrush brush(g);
            brush.setTransform(QTransform::fromTranslate(cx * full.width(), cy * full.height()).scale(rx * full.width(), ry * full.height()));
            p.fillRect(all, brush);
        };
        glow(0.20, 0.15, 0.60, 0.45, QColor(0, 120, 215, 89));
        glow(0.85, 0.85, 0.55, 0.40, QColor(31, 209, 185, 56));
    }
    p.end();
    m_backdrop = QPixmap::fromImage(img);
}

void AndroidHome::paintEvent(QPaintEvent*)
{
    if (m_snapshotting)
        return;
    QPainter p(this);
    const qint64 now = m_clock.elapsed();
    // .kaint-welcome: opacity 0.25s al aparecer; al irse, 0.28s después de 0.12s.
    const qreal root = m_leaving ? 1 - ease(double(now - m_leaveTime - 120) / 280.0)
                                 : (m_rootFade ? ease(double(now - m_presentTime) / 250.0) : 1.0);
    if (root <= 0)
        return;
    p.setOpacity(root);
    p.fillRect(rect(), QColor(0x0b, 0x0d, 0x12));
    const QPointF center = QRectF(rect()).center();
    if (!m_backdrop.isNull()) {
        // El fondo se acerca (scale 1.12 → 1 en 1.6s) y aparece (0.6s).
        const double t = double(now - m_presentTime);
        const qreal s = 1.12 - 0.12 * quick(t / 1600.0);
        p.save();
        p.setOpacity(root * ease(t / 600.0));
        p.translate(center);
        p.scale(s, s);
        p.translate(-center);
        const QSizeF size = QSizeF(m_backdrop.size()) / m_backdrop.devicePixelRatio();
        p.drawPixmap(QPointF(center.x() - size.width() / 2, center.y() - size.height() / 2), m_backdrop);
        p.restore();
    }
    // .welcome-shade: el texto se lee sobre cualquier imagen.
    QLinearGradient shade(0, 0, 0, height());
    shade.setColorAt(0, QColor(5, 7, 12, 140));
    shade.setColorAt(0.4, QColor(5, 7, 12, 89));
    shade.setColorAt(1, QColor(5, 7, 12, 204));
    p.fillRect(rect(), shade);
    if (m_leaving && !m_snapshot.isNull()) {
        const double e = double(now - m_leaveTime);
        p.setOpacity(root * (1 - ease(e / 200.0)));
        const qreal s = 1 + 0.04 * ease(e / 300.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.translate(center);
        p.scale(s, s);
        p.translate(-center);
        p.drawPixmap(QPointF(0, 0), m_snapshot);
    }
}

void AndroidHome::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if (isVisible())
        makeBackdrop();
    relayout();
}

void AndroidHome::mousePressEvent(QMouseEvent* e)
{
    // Lo de debajo (el editor) no recibe nada mientras se ve la pantalla de inicio.
    e->accept();
}

bool AndroidHome::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == parentWidget() && e->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
        return false;
    }
    if (m_removing && e->type() == QEvent::MouseButtonPress) {
        auto* w = qobject_cast<QWidget*>(watched);
        if (w && (w == this || isAncestorOf(w))) {
            bool inItem = false;
            for (QWidget* p = w; p && p != this; p = p->parentWidget())
                if (p->objectName() == QLatin1String("HomeRecentItem"))
                    inItem = true;
            if (!inItem)
                setRemoving(false);
        }
        return false;
    }
    // La rueda del ratón mueve la tira de recientes a lo ancho.
    if (e->type() == QEvent::Wheel && m_strip && watched == m_strip->viewport()) {
        const QPoint d = static_cast<QWheelEvent*>(e)->angleDelta();
        QScrollBar* bar = m_strip->horizontalScrollBar();
        bar->setValue(bar->value() - (std::abs(d.x()) > std::abs(d.y()) ? d.x() : d.y()));
        return true;
    }
    if ((e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Back) {
        if (!m_closeSomething)
            return false;
        auto* w = qobject_cast<QWidget*>(watched);
        // Los diálogos y los menús se cierran solos con Atrás; con la pantalla de inicio a la vista,
        // Android cierra la app.
        if (!w || w->window() != window() || QApplication::activePopupWidget() || QApplication::activeModalWidget() || isVisible())
            return false;
        if (e->type() == QEvent::KeyRelease) {
            if (!m_closeSomething()) {
                rememberOpen();
                present();
            }
        }
        return true;
    }
    return false;
}

QWidget* AndroidHome::part(QWidget* w, int step)
{
    // .wl-in con --d: step. Entra subiendo 16 px y apareciendo, 70 ms después de la anterior.
    w->setProperty(kStep, step);
    w->setProperty(kBorn, Animations::enabled() ? m_clock.elapsed() : kLongAgo);
    w->setProperty(kOpacity, Animations::enabled() ? 0.0 : 1.0);
    m_parts << w;
    w->show();
    return w;
}

void AndroidHome::place(QWidget* w, const QRect& r)
{
    if (!w)
        return;
    w->setProperty(kBase, r);
    const qreal e = entered(w, m_clock.elapsed());
    w->setGeometry(r.translated(0, int(std::round(16 * (1 - e)))));
}

void AndroidHome::startTicker()
{
    if (!Animations::enabled()) {
        tick();
        return;
    }
    if (!m_ticker) {
        // Marca el paso de todas las animaciones de la pantalla (al ritmo de la del sistema).
        m_ticker = new QVariantAnimation(this);
        m_ticker->setStartValue(0.0);
        m_ticker->setEndValue(1.0);
        m_ticker->setDuration(1000);
        m_ticker->setLoopCount(-1);
        connect(m_ticker, &QVariantAnimation::valueChanged, this, &AndroidHome::tick);
    }
    tick();
    if (m_ticker->state() != QAbstractAnimation::Running && (m_leaving || isVisible()))
        m_ticker->start();
}

void AndroidHome::tick()
{
    const qint64 now = m_clock.elapsed();
    if (m_leaving) {
        update();
        if (now - m_leaveTime >= 420)
            finishLeave();
        return;
    }
    bool busy = now - m_presentTime < 1600;
    setProperty(kOpacity, m_rootFade ? ease(double(now - m_presentTime) / 250.0) : 1.0);
    m_parts.removeAll(nullptr);
    for (const QPointer<QWidget>& w : std::as_const(m_parts)) {
        const qreal e = entered(w, now);
        if (e < 1)
            busy = true;
        w->setProperty(kOpacity, e);
        const QRect base = w->property(kBase).toRect();
        if (base.isValid())
            w->move(base.topLeft() + QPoint(0, int(std::round(16 * (1 - e)))));
    }
    update();
    if (!busy && m_ticker)
        m_ticker->stop();
}

void AndroidHome::clearCenter()
{
    // Se borran después: la que se pulsó (Volver, una X...) sigue en su clic.
    for (const QPointer<QWidget>& w : std::as_const(m_center)) {
        if (!w)
            continue;
        m_parts.removeAll(w);
        w->hide();
        w->deleteLater();
    }
    m_center.clear();
    m_cards.clear();
    m_logo = m_title = m_version = m_back = m_openTitle = m_empty = m_import = nullptr;
    m_grid = nullptr;
}

void AndroidHome::render()
{
    // La portada (render() de Welcome.js): todo de nuevo y cada parte con su turno.
    m_openPage = false;
    clearCenter();
    if (m_gear) {
        m_gear->hide();
        m_gear->deleteLater();
    }
    auto* gear = new GlassButton(this);
    gear->setObjectName(QStringLiteral("HomeGear"));
    gear->setIcon(Icons::theme({"configure", "settings-configure"}));
    gear->setToolTip(tr("Configurar esta pantalla"));
    connect(gear, &QAbstractButton::clicked, this, &AndroidHome::settingsMenu);
    gear->show();
    m_gear = gear;

    m_logo = part(new LogoPiece(this), 0);
    m_title = part(new TextPiece(QStringLiteral("Kaint"), em(this, 2.6, QFont::Light), 1, this, Qt::AlignCenter, 0.03), 1);
    auto* version = new TextPiece(QStringLiteral("v%1").arg(QStringLiteral(KAINT_VERSION)), em(this, 0.85), 1, this);
    version->setPill(true);
    m_version = part(version, 2);
    auto card = [this](std::initializer_list<const char*> icon, const QString& text, bool primary, int step) {
        auto* c = new CardPiece(Icons::theme(icon), text, primary, this);
        part(c, step);
        m_cards << c;
        return c;
    };
    connect(card({"document-new"}, tr("Nueva"), true, 3), &QAbstractButton::clicked, this, [this] {
        if (m_hooks.newImage)
            m_hooks.newImage();
        leave();
    });
    connect(card({"document-open"}, tr("Abrir"), false, 4), &QAbstractButton::clicked, this, &AndroidHome::showOpenPage);
    connect(card({"collab", "system-users"}, tr("Colaboración"), false, 5), &QAbstractButton::clicked, this, [this] {
        leave([this] {
            if (!m_hooks.collabActions)
                return;
            auto* menu = new QMenu(parentWidget());
            menu->setAttribute(Qt::WA_DeleteOnClose);
            for (QAction* a : m_hooks.collabActions()) {
                if (a)
                    menu->addAction(a);
                else
                    menu->addSeparator();
            }
            const QWidget* w = parentWidget();
            menu->popup(w->mapToGlobal(QPoint(w->width() / 2 - menu->sizeHint().width() / 2, w->height() / 3)));
        });
    });
    m_center << m_logo << m_title << m_version;
    for (const QPointer<QWidget>& c : std::as_const(m_cards))
        m_center << c;
    buildBottom();
    relayout();
    startTicker();
}

void AndroidHome::buildBottom()
{
    // Abajo, las recientes (.welcome-bottom, con su turno: 6).
    for (QWidget* w : {m_label.data(), static_cast<QWidget*>(m_strip.data())}) {
        if (w) {
            m_parts.removeAll(w);
            w->hide();
            w->deleteLater();
        }
    }
    m_label = nullptr;
    m_strip = nullptr;
    if (!setting("welcomeRecents") || m_recents.isEmpty())
        return;
    m_label = part(new TextPiece(tr("Recientes"), em(this, 0.95, QFont::Bold), 0.85, this, Qt::AlignLeft | Qt::AlignVCenter), 6);
    m_strip = recentArea(true);
    part(m_strip, 6);
}

void AndroidHome::showOpenPage()
{
    // Abrir: las recientes en grande y el botón para importar del dispositivo. El engranaje y las
    // recientes de abajo se quedan; solo cambia el centro.
    m_openPage = true;
    clearCenter();
    auto* back = new GlassButton(this);
    back->setObjectName(QStringLiteral("HomeBack"));
    back->setFont(em(this, 1.3));
    back->setText(QStringLiteral("‹ ") + tr("Volver"));
    connect(back, &QAbstractButton::clicked, this, &AndroidHome::render);
    m_back = part(back, 0);
    m_openTitle = part(new TextPiece(tr("Abrir"), em(this, 1.3, QFont::Bold), 1, this, Qt::AlignLeft | Qt::AlignVCenter), 0);
    m_center << m_back << m_openTitle;
    if (m_recents.isEmpty()) {
        m_empty = part(new TextPiece(tr("Todavía no hay imágenes recientes."), em(this, 1), 0.8, this, Qt::AlignCenter | Qt::TextWordWrap), 1);
        m_center << m_empty;
    } else {
        m_grid = recentArea(false);
        part(m_grid, 1);
        m_center << m_grid.data();
    }
    auto* import = new ImportPiece(this);
    import->setIcon(Icons::theme({"document-open"}));
    import->setText(tr("Importar del dispositivo…"));
    connect(import, &QAbstractButton::clicked, this, [this] {
        // El selector de archivos se abre encima; si se elige algo, el editor queda a la vista.
        leave([this] {
            if (m_hooks.importFiles)
                m_hooks.importFiles();
        });
    });
    m_import = part(import, 2);
    m_center << m_import;
    relayout();
    startTicker();
}

QWidget* AndroidHome::recentItem(const AndroidRecents::Entry& entry, QWidget* parent)
{
    // .welcome-recent-item: la reciente y su X (que sale un poco por arriba y por la derecha).
    auto* item = new QWidget(parent);
    item->setObjectName(QStringLiteral("HomeRecentItem"));
    auto* tile = new RecentTile(entry, item);
    const int tileH = RecentTile::heightFor(tile->font());
    item->setFixedSize(kThumb + 2 * kBadgeRoom, tileH + kBadgeRoom);
    tile->setGeometry(kBadgeRoom, kBadgeRoom, kThumb, tileH);
    connect(tile, &QAbstractButton::clicked, this, [this, entry] {
        // Con las X a la vista, un toque las esconde (no abre la imagen).
        if (m_removing) {
            setRemoving(false);
            return;
        }
        openRecent(entry);
    });
    tile->onLongPress = [this] { setRemoving(true); };
    tile->setWiggle(m_removing);
    auto* remove = new RemoveBadge(item);
    remove->setObjectName(QStringLiteral("HomeRemove"));
    remove->setToolTip(tr("Quitar de las imágenes recientes"));
    remove->move(item->width() - remove->width(), 0);
    remove->setVisible(m_removing);
    connect(remove, &QAbstractButton::clicked, this, [this, entry] { forgetRecent(entry); });
    return item;
}

QScrollArea* AndroidHome::recentArea(bool horizontal)
{
    // La tira de abajo (a lo ancho) o la cuadrícula de Abrir (hacia abajo), sin barras: se desplazan
    // con el dedo. Las recientes se colocan en relayout().
    auto* area = new QScrollArea(this);
    area->setObjectName(horizontal ? QStringLiteral("HomeStrip") : QStringLiteral("HomeGrid"));
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(false);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setAutoFillBackground(false);
    area->viewport()->setAutoFillBackground(false);
    area->setProperty("kaintNoKinetic", true);
    auto* inner = new QWidget(area);
    for (const AndroidRecents::Entry& entry : std::as_const(m_recents))
        recentItem(entry, inner);
    area->setWidget(inner);
    inner->setAutoFillBackground(false);
    QScroller::grabGesture(area->viewport(), QScroller::LeftMouseButtonGesture);
    QScroller* scroller = QScroller::scroller(area->viewport());
    QScrollerProperties sp = scroller->scrollerProperties();
    sp.setScrollMetric(QScrollerProperties::MousePressEventDelay, 0.12);
    sp.setScrollMetric(horizontal ? QScrollerProperties::VerticalOvershootPolicy : QScrollerProperties::HorizontalOvershootPolicy,
                       QVariant::fromValue(QScrollerProperties::OvershootAlwaysOff));
    scroller->setScrollerProperties(sp);
    if (horizontal)
        area->viewport()->installEventFilter(this);
    return area;
}

void AndroidHome::relayout()
{
    // Las medidas de kaint.css: arriba el engranaje, abajo las recientes y en medio, centrado, lo demás.
    const QMargins sa = safeArea();
    const int W = width();
    const int H = height();
    const int top = std::max(14, sa.top());
    if (m_gear)
        m_gear->setGeometry(W - 16 - sa.right() - 42, top, 42, 42);
    const int left = 18 + sa.left();
    const int right = W - 18 - sa.right();
    const int tileH = RecentTile::heightFor(em(this, 0.85));
    int bottom = H;
    if (m_strip && m_label) {
        // .welcome-bottom: padding 10px 0 max(16px, safe); la tira: padding 10px 18px 4px, gap 12px.
        const int labelH = QFontMetrics(m_label->font()).height();
        const int stripH = 10 + tileH + 4;
        bottom = H - (10 + labelH + stripH + std::max(16, sa.bottom()));
        place(m_label, QRect(left, bottom + 10, right - left, labelH));
        place(m_strip, QRect(sa.left(), bottom + 10 + labelH, W - sa.left() - sa.right(), stripH));
        if (QWidget* inner = m_strip->widget()) {
            int x = 18 - kBadgeRoom;
            for (QWidget* item : inner->findChildren<QWidget*>(QStringLiteral("HomeRecentItem"), Qt::FindDirectChildrenOnly)) {
                item->move(x, 10 - kBadgeRoom);
                x += item->width();
            }
            inner->resize(x + 18 - kBadgeRoom, stripH);
        }
    }
    const QRect content(left, top + 42, std::max(0, right - left), std::max(0, bottom - top - 42));
    const int cx = content.left() + content.width() / 2;
    if (!m_openPage) {
        if (!m_title || !m_version)
            return;
        // .welcome-content: gap 6px; el logo, el nombre (margin-top 6px), la versión (margin-bottom
        // 30px) y las tarjetas. Si no cabe (el móvil girado), el logo se encoge o se esconde.
        const int titleH = QFontMetrics(m_title->font()).height();
        const QFontMetrics vfm(m_version->font());
        const QSize pill(vfm.horizontalAdvance(static_cast<QAbstractButton*>(m_version.data())->text()) + 20, vfm.height() + 4);
        const int cardH = CardPiece::heightFor(em(this, 1, QFont::DemiBold));
        const int rest = 6 + titleH + 6 + pill.height() + 30 + 6 + cardH;
        int logo = 92;
        if (logo + 6 + rest > content.height())
            logo = std::max(0, content.height() - rest - 6);
        if (logo < 48)
            logo = 0;
        const int total = (logo ? logo + 6 : 0) + rest;
        int y = content.top() + std::max(0, (content.height() - total) / 2);
        if (m_logo) {
            m_logo->setVisible(logo > 0);
            place(m_logo, QRect(cx - logo / 2 - kLogoPad, y - kLogoPad, logo + 2 * kLogoPad, logo + 2 * kLogoPad + 10));
        }
        if (logo)
            y += logo + 6;
        y += 6;
        place(m_title, QRect(content.left(), y, content.width(), titleH));
        y += titleH + 6;
        place(m_version, QRect(cx - pill.width() / 2, y, pill.width(), pill.height()));
        y += pill.height() + 30 + 6;
        // .welcome-actions: tres columnas, gap 12px, width min(520px, 100%).
        const int gridW = std::min(520, content.width());
        const int cardW = std::max(0, (gridW - 24) / 3);
        int x = cx - gridW / 2;
        for (const QPointer<QWidget>& c : std::as_const(m_cards)) {
            place(c, QRect(x, y, cardW, cardH));
            x += cardW + 12;
        }
        return;
    }
    if (!m_back || !m_openTitle || !m_import)
        return;
    // .welcome-open: width min(720px, 100%), gap 14px, padding-top 8px, centrado.
    const int openW = std::min(720, content.width());
    const int x0 = content.left() + (content.width() - openW) / 2;
    const int headH = 42;
    const int backW = QFontMetrics(m_back->font()).horizontalAdvance(static_cast<QAbstractButton*>(m_back.data())->text()) + 28;
    auto* import = static_cast<ImportPiece*>(m_import.data());
    const int importH = import->naturalHeight();
    const int importW = std::min(openW, import->naturalWidth());
    const int fixed = 8 + headH + 14 + 14 + importH;
    int middleH = 0;
    if (m_grid) {
        // .welcome-open-grid: repeat(auto-fill, minmax(100px, 1fr)), gap 14px, centradas en su celda.
        const int cols = std::max(1, (openW + kGridGap) / (kThumb + kGridGap));
        const qreal cellW = (openW - kGridGap * (cols - 1)) / qreal(cols);
        QWidget* inner = m_grid->widget();
        const QList<QWidget*> items = inner->findChildren<QWidget*>(QStringLiteral("HomeRecentItem"), Qt::FindDirectChildrenOnly);
        const int rows = std::max(1, int((items.size() + cols - 1) / cols));
        const int naturalH = rows * tileH + (rows - 1) * kGridGap;
        middleH = std::min(naturalH, std::max(tileH, content.height() - fixed));
        for (int i = 0; i < items.size(); ++i) {
            const int col = i % cols;
            const int row = i / cols;
            items[i]->move(int(std::round(col * (cellW + kGridGap) + (cellW - kThumb) / 2)), row * (tileH + kGridGap));
        }
        inner->resize(openW + 2 * kBadgeRoom, naturalH + kBadgeRoom);
    } else if (m_empty) {
        middleH = QFontMetrics(m_empty->font()).boundingRect(QRect(0, 0, openW, 10000), Qt::AlignCenter | Qt::TextWordWrap,
                                                             static_cast<QAbstractButton*>(m_empty.data())->text()).height();
    }
    int y = content.top() + std::max(0, (content.height() - fixed - middleH) / 2) + 8;
    place(m_back, QRect(x0, y, backW, headH));
    place(m_openTitle, QRect(x0 + backW + 14, y, std::max(0, openW - backW - 14), headH));
    y += headH + 14;
    if (m_grid)
        place(m_grid, QRect(x0 - kBadgeRoom, y - kBadgeRoom, openW + 2 * kBadgeRoom, middleH + kBadgeRoom));
    else
        place(m_empty, QRect(x0, y, openW, middleH));
    y += middleH + 14;
    place(m_import, QRect(x0 + (openW - importW) / 2, y, importW, importH));
}

void AndroidHome::setRemoving(bool on)
{
    const bool changed = on != m_removing;
    m_removing = on;
    // Las X aparecen una tras otra con un rebote (y se van a la vez); las miniaturas tiemblan.
    int i = 0;
    for (QAbstractButton* b : findChildren<QAbstractButton*>(QStringLiteral("HomeRemove"))) {
        auto* badge = static_cast<RemoveBadge*>(b);
        if (changed)
            badge->pop(on, on ? 35 * i++ : 0);
        else
            badge->setVisible(on);
    }
    for (QAbstractButton* t : findChildren<QAbstractButton*>(QStringLiteral("HomeRecent")))
        static_cast<RecentTile*>(t)->setWiggle(on);
}

void AndroidHome::openRecent(const AndroidRecents::Entry& entry)
{
    leave([this, entry] {
        if (m_hooks.openFile)
            m_hooks.openFile(entry.file);
    });
}

void AndroidHome::forgetRecent(const AndroidRecents::Entry& entry)
{
    // Pregunta si quitarla (con «No volver a preguntar»).
    QSettings settings;
    if (!settings.value(QStringLiteral("android/recentRemoveNoAsk"), false).toBool()) {
        QMessageBox box(QMessageBox::Question, tr("Imágenes recientes"),
                        tr("¿Quitar «%1» de las imágenes recientes?").arg(entry.name.isEmpty() ? QStringLiteral("Kaint") : entry.name),
                        QMessageBox::NoButton, this);
        QPushButton* remove = box.addButton(tr("Quitar"), QMessageBox::AcceptRole);
        box.addButton(tr("Cancelar"), QMessageBox::RejectRole);
        auto* noAsk = new QCheckBox(tr("No volver a preguntar"), &box);
        box.setCheckBox(noAsk);
        box.exec();
        if (box.clickedButton() != remove)
            return;
        if (noAsk->isChecked())
            settings.setValue(QStringLiteral("android/recentRemoveNoAsk"), true);
    }
    AndroidRecents::forget(entry.key);
    const bool first = !m_recents.isEmpty() && m_recents.first().key == entry.key;
    m_recents.removeIf([&entry](const AndroidRecents::Entry& e) { return e.key == entry.key; });
    if (first)
        makeBackdrop();
    // Se vuelve a pintar lo que se ve; las X siguen a la vista mientras queden recientes.
    m_removing = m_removing && !m_recents.isEmpty();
    if (m_openPage) {
        buildBottom();
        showOpenPage();
    } else {
        render();
    }
    update();
}

void AndroidHome::settingsMenu()
{
    // Las opciones de esta pantalla (el engranaje de arriba).
    QMenu menu(this);
    auto item = [&menu](const QString& text, const char* key) {
        QAction* a = menu.addAction(text);
        a->setCheckable(true);
        a->setChecked(setting(key));
        a->setData(QLatin1String("android/") + QLatin1String(key));
        return a;
    };
    item(tr("Mostrar las imágenes recientes"), "welcomeRecents");
    item(tr("Fondo con la última imagen editada"), "welcomeBackground");
    menu.addSeparator();
    item(tr("Mostrar esta pantalla al abrir Kaint"), "welcome");
    QPoint at = QCursor::pos();
    if (m_gear)
        at = m_gear->mapToGlobal(QPoint(m_gear->width() - menu.sizeHint().width(), m_gear->height() + 6));
    QAction* chosen = menu.exec(at);
    if (!chosen)
        return;
    QSettings().setValue(chosen->data().toString(), chosen->isChecked());
    makeBackdrop();
    render();
    update();
}

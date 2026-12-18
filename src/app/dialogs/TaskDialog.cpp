#include "app/dialogs/TaskDialog.h"

#include "core/Raster.h"

#include <QCommandLinkButton>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace {

// Miniatura sobre tablero de ajedrez (se ve la transparencia), con borde.
QPixmap thumbnailPixmap(const QImage& image, QSize box, const QPalette& pal)
{
    const QSize size = image.size().scaled(box, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
    QPixmap pm(size + QSize(2, 2));
    pm.fill(pal.color(QPalette::Mid));
    QPainter p(&pm);
    const QRect inner(QPoint(1, 1), size);
    // Con los grises del lienzo (Configuración › Lienzo): antes era blanco y se veía claro aunque el
    // lienzo fuera oscuro.
    p.setBrushOrigin(inner.topLeft());
    p.fillRect(inner, QBrush(Raster::checkerboard(6)));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(inner, image);
    return pm;
}

} // namespace

TaskDialog::TaskDialog(const QString& title, const QIcon& icon, const QImage& thumbnail, const QString& text,
                       QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    if (!icon.isNull())
        setWindowIcon(icon);

    auto* layout = new QVBoxLayout(this);
    m_layout = layout;
    layout->setSizeConstraint(QLayout::SetFixedSize);
    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    if (!thumbnail.isNull()) {
        auto* thumb = new QLabel(this);
        thumb->setPixmap(thumbnailPixmap(thumbnail, QSize(120, 80), palette()));
        thumb->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        top->addWidget(thumb, 0, Qt::AlignTop);
    }
    auto* message = new QLabel(text, this);
    message->setWordWrap(true);
    message->setMinimumWidth(260);
    message->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    top->addWidget(message, 1);
    layout->addLayout(top);
    layout->addSpacing(6);

    m_choices = new QVBoxLayout;
    m_choices->setSpacing(2);
    layout->addLayout(m_choices);
}

int TaskDialog::addChoice(const QIcon& icon, const QString& title, const QString& description, bool isDefault)
{
    const int index = m_count++;
    auto* button = new QCommandLinkButton(title, description, this);
    button->setIcon(icon);
    button->setIconSize(QSize(16, 16));
    button->setMinimumWidth(440);
    button->setObjectName(QStringLiteral("choice%1").arg(index));
    if (isDefault) {
        button->setDefault(true);
        button->setFocus();
    }
    connect(button, &QAbstractButton::clicked, this, [this, index] {
        m_chosen = index;
        accept();
    });
    m_choices->addWidget(button);
    return index;
}

void TaskDialog::addContent(QWidget* widget)
{
    widget->setParent(this);
    m_layout->insertWidget(m_layout->indexOf(m_choices), widget);
    m_layout->insertSpacing(m_layout->indexOf(m_choices), 6);
}

int TaskDialog::choose()
{
    m_chosen = -1;
    exec();
    return m_chosen;
}

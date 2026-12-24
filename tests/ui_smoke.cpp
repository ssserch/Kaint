// Prueba de humo de la interfaz: arranca la ventana sin pantalla (plataforma offscreen), usa
// varias herramientas como lo haría el ratón, comprueba el resultado y guarda capturas para
// revisarlas a mano.

#include "app/AndroidHome.h"
#include "app/SmallScreen.h"
#include "app/widgets/BrushAdvanced.h"
#include "app/Animations.h"
#include "app/AppState.h"
#include "app/Canvas.h"
#include "app/DiscordPresence.h"
#include "app/GifExport.h"
#include "app/IconPacks.h"
#include "app/Icons.h"
#include "app/MainWindow.h"
#include "app/Layer3D.h"
#include "app/Recovery.h"
#include "app/Ruler.h"
#include "app/Shortcuts.h"
#include "app/SystemCursors.h"
#include "app/Theme.h"
#include "app/ToolOptionsBar.h"
#include "app/WindowFrame.h"
#include "app/Customization.h"
#include "app/MobilePanels.h"
#include "app/Workspace.h"
#include "app/collab/CollabController.h"
#include "app/collab/CollabDialogs.h"
#include "app/dialogs/AboutDialog.h"
#include "app/dialogs/ContrastEditor.h"
#include "app/dialogs/EffectDialog.h"
#include "app/dialogs/PluginCatalogDialog.h"
#include "app/CustomLanguages.h"
#include "app/dialogs/ImageDialogs.h"
#include "app/dialogs/SaveAllDialog.h"
#include "app/dialogs/SaveConfigDialog.h"
#include "app/dialogs/SettingsDialog.h"
#include "app/GifClassicEditor.h"
#include "app/GifEditor.h"
#include "core/Motion.h"
#include "core/Commands.h"
#include "app/dialogs/TaskDialog.h"
#include "app/dialogs/WelcomeDialog.h"
#include "app/panels/ColorsPanel.h"
#include "app/panels/LayersPanel.h"
#include "app/panels/ToolsPanel.h"
#include "app/tools/Handles.h"
#include "app/tools/ToolManager.h"
#include "app/tools/TransformBox.h"
#include "app/tools/ViewTools.h"
#include "app/widgets/ColorWidgets.h"
#include "app/widgets/EncodedPreview.h"
#include "app/widgets/FontChooser.h"
#include "app/widgets/WaveLabel.h"
#include "core/CustomShapes.h"
#include "core/Document.h"
#include "core/ImageIO.h"
#include "app/tools/TextTool.h"
#include "core/Ora.h"
#include "core/Raster.h"
#include "core/Palette.h"
#include "core/effects/Effect.h"
#include "core/Zip.h"
#include "core/plugins/PdnBridge.h"
#include "core/plugins/PluginManager.h"

#include <QTranslator>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsBlurEffect>
#include <QGraphicsOpacityEffect>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineF>
#include <QFontComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QPointingDevice>
#include <QPrinter>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QTabWidget>
#include <QScrollArea>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QSplitter>
#include <QSettings>
#include <QSlider>
#include <QStatusBar>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QBuffer>
#include <QLayout>
#include <QPainter>
#include <QToolButton>
#include <QTreeWidget>
#include <QtEndian>
#include <QUndoStack>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <cmath>
#include <cstdio>

static int g_failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

static void settle()
{
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();
}

// Deja pasar ms milisegundos atendiendo los eventos (animaciones, temporizadores).
static void waitMs(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 5);
}

static void drag(Canvas* c, const QList<QPointF>& pts, Qt::MouseButton button = Qt::LeftButton,
                 Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    QWidget* vp = c->viewport();
    auto send = [&](QEvent::Type type, const QPointF& img, Qt::MouseButton b, Qt::MouseButtons bs) {
        const QPointF v = c->imageToView(img);
        QMouseEvent e(type, v, vp->mapToGlobal(v), b, bs, mods);
        QApplication::sendEvent(vp, &e);
    };
    send(QEvent::MouseButtonPress, pts.first(), button, button);
    QElapsedTimer t;
    t.start();
    for (const QPointF& p : pts)
        send(QEvent::MouseMove, p, Qt::NoButton, button);
    if (pts.size() > 1)
        while (t.elapsed() < 70)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
    send(QEvent::MouseButtonRelease, pts.last(), button, Qt::NoButton);
    settle();
}

static void typeText(Canvas* c, const QString& text)
{
    for (const QChar ch : text) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
        QApplication::sendEvent(c, &press);
    }
    settle();
}

static QAction* findAction(QWidget* w, const QString& text)
{
    for (QAction* a : w->findChildren<QAction*>()) {
        // El menú «⋮» del editor de GIF en pantallas estrechas repite Lienzo… y Clásico.
        if (a->parent() && a->parent()->parent() && a->parent()->parent()->objectName() == QLatin1String("gifHeadMore"))
            continue;
        if (a->text().remove(QLatin1Char('&')) == text)
            return a;
    }
    return nullptr;
}

// Lee una trama del IPC de Discord: [código][longitud][JSON].
static bool readFrame(QLocalSocket* s, int* opcode, QJsonObject* payload, int timeoutMs = 2000)
{
    QElapsedTimer t;
    t.start();
    while (s->bytesAvailable() < 8 && t.elapsed() < timeoutMs)
        QApplication::processEvents(QEventLoop::AllEvents, 10), s->waitForReadyRead(10);
    if (s->bytesAvailable() < 8)
        return false;
    const QByteArray head = s->read(8);
    *opcode = int(qFromLittleEndian<quint32>(head.constData()));
    const qint64 length = qFromLittleEndian<quint32>(head.constData() + 4);
    while (s->bytesAvailable() < length && t.elapsed() < timeoutMs)
        QApplication::processEvents(QEventLoop::AllEvents, 10), s->waitForReadyRead(10);
    *payload = QJsonDocument::fromJson(s->read(length)).object();
    return true;
}

// Rich Presence: saludo, READY y SET_ACTIVITY contra un "Discord" falso.
static void testDiscordPresence()
{
    PresenceInfo info;
    info.hasDocument = true;
    info.fileName = QStringLiteral("foto.png");
    info.fileType = QStringLiteral("PNG");
    info.size = QSize(1920, 1080);
    info.layerIndex = 2;
    info.layerCount = 3;
    info.layerName = QStringLiteral("Sombras");
    info.tool = QStringLiteral("Pincel");
    PresenceOptions options;
    QJsonObject a = DiscordPresence::buildActivity(info, options, 1000);
    CHECK(a.value(QStringLiteral("details")).toString().contains(QStringLiteral("foto.png")));
    const QString state = a.value(QStringLiteral("state")).toString();
    CHECK(state.contains(QStringLiteral("Sombras")) && state.contains(QStringLiteral("2 de 3")));
    CHECK(state.contains(QStringLiteral("PNG")) && state.contains(QStringLiteral("1920 × 1080")));
    CHECK(a.value(QStringLiteral("timestamps")).toObject().value(QStringLiteral("start")).toInteger() == 1000);
    CHECK(a.value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_text")).toString().contains(QLatin1String("Pincel")));
    CHECK(!a.value(QStringLiteral("assets")).toObject().contains(QStringLiteral("small_text")));
    {
        // En el editor de GIF: lo dice, con los fotogramas, y sin capa ni herramienta.
        PresenceInfo gif = info;
        gif.gifEditor = true;
        gif.frames = 12;
        const QJsonObject g = DiscordPresence::buildActivity(gif, options, 1000);
        CHECK(g.value(QStringLiteral("details")).toString().contains(QStringLiteral("GIF")));
        CHECK(g.value(QStringLiteral("state")).toString().contains(QStringLiteral("12")) && !g.value(QStringLiteral("state")).toString().contains(QStringLiteral("Sombras")));
        CHECK(!g.value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_text")).toString().contains(QLatin1String("Pincel")));
    }
    options.showFile = options.showLayer = options.showFileInfo = options.showTool = options.showElapsed = false;
    a = DiscordPresence::buildActivity(info, options, 1000);
    CHECK(!QJsonDocument(a).toJson().contains("foto") && !a.contains(QStringLiteral("state")));
    CHECK(!a.contains(QStringLiteral("timestamps")));
    CHECK(!DiscordPresence::isValidClientId(QStringLiteral("sin-configurar")));
    CHECK(DiscordPresence::isValidClientId(QStringLiteral("123456789012345678")));

    // El modo colaborativo: la sesión, el grupo («2 de 8») y, con P2P, el secreto para unirse.
    {
        PresenceInfo c = info;
        c.collab = true;
        c.collabHost = true;
        c.collabP2P = true;
        c.collabPeople = 3;
        c.collabName = QStringLiteral("Sesión de prueba");
        c.collabCode = QStringLiteral("ABCD-EFGH-JKLM-NPQR");
        PresenceOptions o;
        QJsonObject ca = DiscordPresence::buildActivity(c, o, 1000);
        CHECK(ca.value(QStringLiteral("details")).toString().contains(QStringLiteral("Sesión de prueba")));
        CHECK(ca.value(QStringLiteral("state")).toString().contains(QStringLiteral("foto.png")));
        const QJsonObject party = ca.value(QStringLiteral("party")).toObject();
        CHECK(party.value(QStringLiteral("size")).toArray() == (QJsonArray{3, 8}));
        CHECK(!party.value(QStringLiteral("id")).toString().contains(QStringLiteral("ABCD")));
        CHECK(ca.value(QStringLiteral("secrets")).toObject().value(QStringLiteral("join")).toString()
              == QLatin1String("kaint-p2p:ABCD-EFGH-JKLM-NPQR"));
        CHECK(DiscordPresence::codeFromSecret(QStringLiteral("kaint-p2p:ABCD-EFGH-JKLM-NPQR")) == QLatin1String("ABCD-EFGH-JKLM-NPQR"));
        CHECK(DiscordPresence::codeFromSecret(QStringLiteral("otro:ABCD")).isEmpty());
        CHECK(DiscordPresence::codeFromSecret(QStringLiteral("kaint-p2p:a b;c")).isEmpty());
        // Sin invitaciones, o en la red local: el grupo, pero sin secreto.
        o.invites = false;
        CHECK(!DiscordPresence::buildActivity(c, o, 1000).contains(QStringLiteral("secrets")));
        o.invites = true;
        c.collabP2P = false;
        c.collabCode.clear();
        ca = DiscordPresence::buildActivity(c, o, 1000);
        CHECK(ca.contains(QStringLiteral("party")) && !ca.contains(QStringLiteral("secrets")));
        // Sin mostrar la sesión: como siempre.
        o.showCollab = false;
        ca = DiscordPresence::buildActivity(c, o, 1000);
        CHECK(!ca.contains(QStringLiteral("party")) && ca.value(QStringLiteral("details")).toString().contains(QStringLiteral("foto.png")));
        // Esperando a entrar: sin grupo.
        o.showCollab = true;
        c.collabHost = false;
        c.collabWaiting = true;
        c.collabPeople = 0;
        ca = DiscordPresence::buildActivity(c, o, 1000);
        CHECK(!ca.contains(QStringLiteral("party")) && ca.value(QStringLiteral("details")).toString().contains(QStringLiteral("Esperando")));
        // Sin el nombre de la sesión.
        c.collabWaiting = false;
        c.collabPeople = 2;
        o.showCollabName = false;
        CHECK(!QJsonDocument(DiscordPresence::buildActivity(c, o, 1000)).toJson().contains("prueba"));
    }

    QTemporaryDir dir;
    // Un Discord falso, aparte del de verdad (que puede estar abierto en discord-ipc-0).
#ifdef Q_OS_WIN
    const QString ipc = QStringLiteral("kaint-test-discord-ipc-%1").arg(QCoreApplication::applicationPid());
#else
    const QString ipc = dir.filePath(QStringLiteral("discord-ipc-0"));
#endif
    qputenv("KAINT_DISCORD_IPC", QFile::encodeName(ipc));
    QLocalServer server;
    CHECK(server.listen(ipc));
    DiscordPresence presence;
    presence.setIntervals(50, 200);
    PresenceOptions on;
    on.clientId = QStringLiteral("123456789012345678");
    // Sin registrar el protocolo discord-<ID> en este equipo.
    on.registerLaunch = false;
    presence.update(info);
    presence.setOptions(on);
    CHECK(server.waitForNewConnection(2000));
    QLocalSocket* client = server.nextPendingConnection();
    CHECK(client);
    if (client) {
        int op = -1;
        QJsonObject msg;
        CHECK(readFrame(client, &op, &msg) && op == 0);
        CHECK(msg.value(QStringLiteral("client_id")).toString() == on.clientId);
        CHECK(presence.status() == DiscordPresence::Status::Connecting);
        client->write(DiscordPresence::frame(1, QJsonObject{{QStringLiteral("cmd"), QStringLiteral("DISPATCH")},
                                                           {QStringLiteral("evt"), QStringLiteral("READY")}}));
        client->flush();
        // Primero se suscribe a las invitaciones (unirse y «Pedir unirse»).
        QStringList subscribed;
        for (int i = 0; i < 2; ++i) {
            CHECK(readFrame(client, &op, &msg) && op == 1);
            CHECK(msg.value(QStringLiteral("cmd")).toString() == QLatin1String("SUBSCRIBE"));
            subscribed << msg.value(QStringLiteral("evt")).toString();
        }
        CHECK(subscribed.contains(QStringLiteral("ACTIVITY_JOIN")) && subscribed.contains(QStringLiteral("ACTIVITY_JOIN_REQUEST")));
        CHECK(readFrame(client, &op, &msg) && op == 1);
        CHECK(presence.status() == DiscordPresence::Status::Connected);
        CHECK(msg.value(QStringLiteral("cmd")).toString() == QLatin1String("SET_ACTIVITY"));
        const QJsonObject activity = msg.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject();
        CHECK(activity.value(QStringLiteral("details")).toString().contains(QStringLiteral("foto.png")));
        info.layerIndex = 1;
        info.layerName = QStringLiteral("Fondo");
        presence.update(info);
        CHECK(readFrame(client, &op, &msg) && op == 1);
        CHECK(msg.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject()
                  .value(QStringLiteral("state")).toString().contains(QStringLiteral("Fondo")));
        client->write(DiscordPresence::frame(3, QJsonObject{{QStringLiteral("n"), 7}}));
        client->flush();
        CHECK(readFrame(client, &op, &msg) && op == 4 && msg.value(QStringLiteral("n")).toInt() == 7);
        // Una invitación aceptada: el código de la sesión.
        QString invited;
        QObject::connect(&presence, &DiscordPresence::joinInvite, [&invited](const QString& code) { invited = code; });
        client->write(DiscordPresence::frame(
            1, QJsonObject{{QStringLiteral("cmd"), QStringLiteral("DISPATCH")},
                           {QStringLiteral("evt"), QStringLiteral("ACTIVITY_JOIN")},
                           {QStringLiteral("data"), QJsonObject{{QStringLiteral("secret"), QStringLiteral("kaint-p2p:ABCD-EFGH-JKLM-NPQR")}}}}));
        client->flush();
        for (int i = 0; i < 100 && invited.isEmpty(); ++i)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
        CHECK(invited == QLatin1String("ABCD-EFGH-JKLM-NPQR"));
        // «Pedir unirse»: con «Preguntar» se avisa; al aceptar se responde a Discord.
        QString requestUser, requestName;
        QObject::connect(&presence, &DiscordPresence::joinRequest, [&](const QString& id, const QString& name) {
            requestUser = id;
            requestName = name;
        });
        const QJsonObject user{{QStringLiteral("id"), QStringLiteral("987654321098765432")},
                               {QStringLiteral("username"), QStringLiteral("amiga")},
                               {QStringLiteral("global_name"), QStringLiteral("Amiga")},
                               {QStringLiteral("discriminator"), QStringLiteral("0")}};
        client->write(DiscordPresence::frame(1, QJsonObject{{QStringLiteral("cmd"), QStringLiteral("DISPATCH")},
                                                           {QStringLiteral("evt"), QStringLiteral("ACTIVITY_JOIN_REQUEST")},
                                                           {QStringLiteral("data"), QJsonObject{{QStringLiteral("user"), user}}}}));
        client->flush();
        for (int i = 0; i < 100 && requestUser.isEmpty(); ++i)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
        CHECK(requestUser == QLatin1String("987654321098765432") && requestName == QLatin1String("Amiga"));
        presence.replyJoinRequest(requestUser, true);
        CHECK(readFrame(client, &op, &msg) && op == 1);
        CHECK(msg.value(QStringLiteral("cmd")).toString() == QLatin1String("SEND_ACTIVITY_JOIN_INVITE"));
        CHECK(msg.value(QStringLiteral("args")).toObject().value(QStringLiteral("user_id")).toString() == requestUser);
        // Con «Rechazar siempre» se responde sola.
        on.joinRequests = PresenceOptions::JoinRequests::Decline;
        presence.setOptions(on);
        client->write(DiscordPresence::frame(1, QJsonObject{{QStringLiteral("cmd"), QStringLiteral("DISPATCH")},
                                                           {QStringLiteral("evt"), QStringLiteral("ACTIVITY_JOIN_REQUEST")},
                                                           {QStringLiteral("data"), QJsonObject{{QStringLiteral("user"), user}}}}));
        client->flush();
        bool closed = false;
        for (int i = 0; i < 4 && !closed; ++i) {
            if (!readFrame(client, &op, &msg))
                break;
            closed = msg.value(QStringLiteral("cmd")).toString() == QLatin1String("CLOSE_ACTIVITY_REQUEST");
        }
        CHECK(closed);
        // Un error de una orden de las invitaciones no corta la conexión.
        client->write(DiscordPresence::frame(1, QJsonObject{{QStringLiteral("cmd"), QStringLiteral("SUBSCRIBE")},
                                                           {QStringLiteral("evt"), QStringLiteral("ERROR")},
                                                           {QStringLiteral("data"), QJsonObject{{QStringLiteral("message"), QStringLiteral("x")}}}}));
        client->flush();
        for (int i = 0; i < 20; ++i)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
        CHECK(presence.status() == DiscordPresence::Status::Connected);
        on.enabled = false;
        presence.setOptions(on);
        CHECK(presence.status() == DiscordPresence::Status::Disabled);
    }
    qunsetenv("KAINT_DISCORD_IPC");
}

// Cuadro de transformación de las herramientas Mover: el punto central se puede mover, el giro
// (botón derecho) es alrededor de él y se restablece.
static void testTransformBox()
{
    auto near = [](QPointF a, QPointF b) { return QLineF(a, b).length() < 1e-6; };
    TransformBox box;
    box.set(QRectF(0, 0, 100, 50), QTransform());
    CHECK(near(box.pivot(), QPointF(50, 25)) && !box.pivotMoved());
    const QTransform view = QTransform::fromScale(2, 2);
    CHECK(box.hit(QPointF(100, 50), view, false, nullptr) == TransformBox::Mode::Pivot);
    CHECK(box.hit(QPointF(100, 50), view, true, nullptr) == TransformBox::Mode::Rotate);
    int handle = -1;
    CHECK(box.hit(QPointF(200, 100), view, false, &handle) == TransformBox::Mode::Scale && handle >= 0);
    bool inside = true;
    CHECK(box.hit(QPointF(600, 600), view, false, nullptr, &inside) == TransformBox::Mode::Translate && !inside);
    CHECK(box.hit(QPointF(220, 50), view, false, nullptr) == TransformBox::Mode::Rotate);
    CHECK(box.hit(QPointF(100, -25), view, false, nullptr) == TransformBox::Mode::Rotate);
    CHECK(box.hit(QPointF(150, 60), view, false, nullptr) == TransformBox::Mode::Translate);
    // Junto al borde (por dentro o por fuera) se estira con la mano hacia ese lado; el icono de
    // mover, abajo a la derecha, mueve.
    handle = -1;
    CHECK(box.hit(QPointF(70, 3), view, false, &handle) == TransformBox::Mode::Scale && handle == 1);
    CHECK(box.hit(QPointF(204, 30), view, false, &handle) == TransformBox::Mode::Scale && handle == 3);
    CHECK(box.hit(QPointF(130, 97), view, false, &handle) == TransformBox::Mode::Scale && handle == 5);
    CHECK(box.hit(QPointF(-3, 70), view, false, &handle) == TransformBox::Mode::Scale && handle == 7);
    CHECK(box.hit(QPointF(205, -4), view, false, &handle) == TransformBox::Mode::Scale && handle == 2);
    CHECK(box.hit(Handles::moveIconPos(QRectF(0, 0, 200, 100)), view, false, nullptr) == TransformBox::Mode::Translate);

    // Píxel a píxel: sin giro, las esquinas caen en píxeles enteros; girado 90°, también; con
    // otros giros no se toca (si se redondeara el desplazamiento, temblaría al girar).
    const QTransform loose = QTransform::fromScale(1.37, 0.81) * QTransform::fromTranslate(10.4, 7.3);
    const QTransform snapped = TransformBox::snappedToPixels(loose, QRectF(0, 0, 100, 50));
    for (const QPointF corner : {QPointF(0, 0), QPointF(100, 50)}) {
        const QPointF p = snapped.map(corner);
        CHECK(near(p, QPointF(std::round(p.x()), std::round(p.y()))));
    }
    QTransform turned;
    turned.translate(5.6, 3.2).rotate(30);
    const QTransform turnedSnap = TransformBox::snappedToPixels(turned, QRectF(0, 0, 100, 50));
    CHECK(turnedSnap == turned);
    QTransform quarter;
    quarter.translate(5.6, 3.2).rotate(90);
    const QRectF quarterRect = TransformBox::snappedToPixels(quarter, QRectF(0, 0, 100, 50)).mapRect(QRectF(0, 0, 100, 50));
    CHECK(near(quarterRect.topLeft(), QPointF(std::round(quarterRect.left()), std::round(quarterRect.top()))));

    box.begin(TransformBox::Mode::Pivot, -1, QPointF(50, 25));
    box.update(QPointF(70, 30), Qt::NoModifier);
    box.end();
    CHECK(near(box.pivot(), QPointF(70, 30)) && box.pivotMoved());

    // 90° alrededor del punto movido: el punto no se desplaza.
    box.begin(TransformBox::Mode::Rotate, -1, QPointF(120, 30));
    box.update(QPointF(70, 80), Qt::NoModifier);
    box.end();
    CHECK(std::abs(box.rotationDegrees() - 90) < 1e-6);
    CHECK(near(box.pivot(), QPointF(70, 30)));
    CHECK(near(box.transform().map(QPointF(0, 0)), QPointF(100, -40)));
    box.begin(TransformBox::Mode::Rotate, -1, QPointF(70, 80));
    box.update(QPointF(70 - 50 * std::sin(0.3), 30 + 50 * std::cos(0.3)), Qt::ShiftModifier);
    box.end();
    CHECK(std::abs(box.rotationDegrees() - 105) < 1e-6);

    box.resetPivot();
    CHECK(!box.pivotMoved());
    CHECK(near(box.pivot(), box.transform().map(QPointF(50, 25))));
    box.begin(TransformBox::Mode::Pivot, -1, box.pivot());
    box.update(box.transform().map(QPointF(10, 10)), Qt::NoModifier);
    box.end();
    box.set(QRectF(0, 0, 100, 50), box.transform());
    CHECK(box.pivotMoved());
    box.set(QRectF(0, 0, 40, 40), QTransform());
    CHECK(!box.pivotMoved() && near(box.pivot(), QPointF(20, 20)));
}

// Temas: claro y oscuro de Paint.NET, el personalizado (colores propios, JSON, imagen de fondo),
// la detección del modo oscuro de Plasma y que entrar o salir del tema KDE pide reiniciar. El
// fondo del lienzo siempre es opaco (un color translúcido dejaba rastros).
// Bocadillos: un solo contorno. Trazados con un pincel grueso, la nube no tiene nada dentro y la
// cola se abre al cuerpo (antes se veían los círculos de la nube y la línea de la base de la cola).
static void testCallouts(const QString& outDir)
{
    QImage all(800, 600, QImage::Format_ARGB32_Premultiplied);
    all.fill(Qt::white);
    const struct { ShapeType type; QRectF rect; } shapes[] = {
        {ShapeType::RectCallout, {40, 30, 240, 200}},
        {ShapeType::RoundedRectCallout, {450, 30, 260, 210}},
        {ShapeType::EllipseCallout, {40, 300, 270, 250}},
        {ShapeType::CloudCallout, {430, 300, 320, 250}},
    };
    QPainter p(&all);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Qt::black, 8, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    for (const auto& s : shapes)
        p.drawPath(shapePath(s.type, s.rect));
    p.end();
    auto white = [&](const QRectF& r, qreal fx, qreal fy) {
        return QColor(all.pixel(QPointF(r.left() + fx * r.width(), r.top() + fy * r.height()).toPoint())).lightness() > 240;
    };
    // Dentro de la nube, en varios sitios.
    for (const auto& [fx, fy] : {std::pair{0.5, 0.4}, {0.3, 0.3}, {0.7, 0.3}, {0.35, 0.55}, {0.65, 0.55}, {0.5, 0.15}})
        CHECK(white(shapes[3].rect, fx, fy));
    // La base de la cola, abierta: en medio, a la altura del borde de abajo del cuerpo.
    CHECK(white(shapes[1].rect, 0.35, 0.75));
    CHECK(white(shapes[2].rect, 0.36, 0.785));
    CHECK(white(shapes[0].rect, 0.35, 0.75));
    // Y la punta de la cola, trazada.
    for (const auto& s : shapes)
        if (s.type != ShapeType::CloudCallout)
            CHECK(!white(s.rect, 0.2, 0.985));
    if (!outDir.isEmpty())
        all.save(QDir(outDir).filePath(QStringLiteral("bocadillos.png")));
}

static void testTheme()
{
    CHECK(!Theme::needsRestart(Theme::Scheme::Dark) && !Theme::needsRestart(Theme::Scheme::Custom));
    CHECK(Theme::needsRestart(Theme::Scheme::Kde));
    Theme::apply(Theme::Scheme::Light);
    CHECK(Theme::current() == Theme::Scheme::Light && !Theme::isDark());
    CHECK(QApplication::palette().color(QPalette::Window) == Theme::preset(false).window);
    CHECK(qApp->styleSheet().contains(QStringLiteral("QMenuBar")));
    // Azul: el claro con las barras en degradado azulado.
    Theme::apply(Theme::Scheme::Blue);
    CHECK(Theme::current() == Theme::Scheme::Blue && !Theme::isDark() && Theme::active().blue);
    CHECK(qApp->styleSheet().contains(QStringLiteral("qlineargradient")) && qApp->styleSheet().contains(QStringLiteral("CornerButtons")));
    Theme::apply(Theme::Scheme::Dark);
    CHECK(Theme::isDark() && Theme::workspaceColor() == Theme::preset(true).workspace && !Theme::active().blue);
    // Cursores de Paint.NET en pixel art (los de data/cursors).
    for (const char* name : {"cross", "rectselect", "pencil", "colorpicker", "hand-open", "hand-closed"})
        CHECK(!Icons::pixelCursor(QLatin1String(name)).pixmap().isNull());
    // De fábrica, la barra superior automática (como Paint.NET): negra con el tema oscuro y blanca
    // con el claro y el Azul; las cabeceras de las ventanas flotantes la llevan. «La del tema»: sin color.
    CHECK(AppSettings().titleBarMode == 0);
    Theme::setAutomaticTitleBar(true);
    Theme::apply(Theme::Scheme::Dark);
    CHECK(Theme::titleBarColor() == QColor(0, 0, 0) && Theme::active().panelTitle == QColor(0, 0, 0));
    Theme::apply(Theme::Scheme::Light);
    CHECK(Theme::titleBarColor() == QColor(Qt::white) && Theme::active().panelTitleText == QColor(Qt::black));
    Theme::apply(Theme::Scheme::Blue);
    CHECK(Theme::titleBarColor() == QColor(Qt::white));
    Theme::setAutomaticTitleBar(false);
    Theme::apply(Theme::Scheme::Dark);
    CHECK(!Theme::titleBarColor().isValid() && Theme::active().panelTitle == Theme::preset(true).panelTitle);
    Theme::setAutomaticTitleBar(true);
    Theme::apply(Theme::Scheme::Dark);
    // Con él (morado de Windows), las cabeceras de las ventanas flotantes lo llevan, como en Paint.NET.
    const QColor purple(0x74, 0x4d, 0xa9);
    const Theme::Spec accented = Theme::withTitleBarColor(Theme::preset(true), purple);
    CHECK(accented.panelTitle == purple && accented.panelTitleEnd == purple);
    CHECK(accented.panelTitleText == QColor(Qt::white) && accented.panel == Theme::preset(true).panel);
    CHECK(Theme::withTitleBarColor(Theme::preset(false), QColor(0xff, 0xd8, 0x6a)).panelTitleText == QColor(Qt::black));
    CHECK(Theme::withTitleBarColor(Theme::preset(false), QColor()) == Theme::preset(false));

    Theme::Spec custom;
    custom.dark = true;
    custom.accent = QColor(200, 30, 120);
    custom.iconSize = 24;
    custom.radius = 6;
    custom.buttonStyle = Theme::ButtonStyle::Rounded;
    CHECK(Theme::fromJson(Theme::toJson(custom)) == custom);
    Theme::setCustom(custom);
    Theme::apply(Theme::Scheme::Custom);
    CHECK(QApplication::palette().color(QPalette::Highlight) == custom.accent);
    CHECK(QApplication::palette().color(QPalette::Window) == Theme::preset(true).window);
    CHECK(Theme::active().iconSize == 24);

    QTemporaryDir dir;
    QImage tile(4, 4, QImage::Format_ARGB32);
    tile.fill(QColor(250, 0, 0));
    tile.save(dir.filePath(QStringLiteral("fondo.png")));
    custom.workspaceImage = dir.filePath(QStringLiteral("fondo.png"));
    custom.imageMode = Theme::ImageMode::Stretch;
    Theme::setCustom(custom);
    {
        Canvas canvas;
        canvas.resize(120, 90);
        CHECK(canvas.viewport()->grab().toImage().pixelColor(5, 5) == QColor(250, 0, 0));
    }

    // Fondo con tinte (blanco al 100 %) y exportación con la imagen dentro: al importar, la imagen
    // queda copiada en la carpeta de Kaint y el resto de opciones se conserva.
    custom.imageTint = Qt::white;
    custom.imageTintStrength = 100;
    custom.imageScale = 150;
    custom.imageAnchor = 2;
    custom.imageBlur = 3;
    custom.imageGrayscale = true;
    custom.classic = true;
    custom.panelTitleEnd = QColor(10, 130, 210);
    Theme::setCustom(custom);
    {
        Canvas canvas;
        canvas.resize(120, 90);
        CHECK(canvas.viewport()->grab().toImage().pixelColor(5, 5) == QColor(Qt::white));
    }
    {
        Theme::Spec back = Theme::fromJson(Theme::toJson(custom, true));
        CHECK(back.workspaceImage != custom.workspaceImage && QFile::exists(back.workspaceImage));
        CHECK(QImage(back.workspaceImage).pixelColor(0, 0) == QColor(250, 0, 0));
        back.workspaceImage = custom.workspaceImage;
        CHECK(back == custom);
        QFile::remove(Theme::fromJson(Theme::toJson(custom, true)).workspaceImage);
    }

    // Personalizado con el estilo de Windows 7 (claro u oscuro) o de XP: se guarda en el JSON y los
    // colores sin cambiar son los de su tema (también el degradado de las cabeceras).
    {
        Theme::Spec seven;
        seven.win7 = true;
        CHECK(Theme::fromJson(Theme::toJson(seven)).win7);
        Theme::setCustom(seven);
        Theme::apply(Theme::Scheme::Custom);
        CHECK(Theme::active().win7 && QApplication::palette().color(QPalette::Window) == Theme::windows7().window);
        CHECK(Theme::active().panelTitleEnd == Theme::windows7().panelTitleEnd && !Theme::titleBarColor().isValid());
        seven.dark = true;
        seven.accent = QColor(255, 0, 0);
        Theme::setCustom(seven);
        CHECK(Theme::active().win7 && Theme::isDark() && Theme::workspaceColor() == Theme::windows7Dark().workspace);
        CHECK(QApplication::palette().color(QPalette::Highlight) == QColor(255, 0, 0));
        Theme::Spec xp;
        xp.xp = true;
        CHECK(Theme::fromJson(Theme::toJson(xp)).xp && !Theme::fromJson(Theme::toJson(xp)).win7);
        Theme::setCustom(xp);
        CHECK(Theme::active().xp && QApplication::palette().color(QPalette::Window) == QColor(0xec, 0xe9, 0xd8));
        // Los vídeos y los GIF animados son fondos animados; un PNG, no.
        CHECK(Theme::isAnimatedBackground(QStringLiteral("fondo.mp4")) && Theme::isAnimatedBackground(QStringLiteral("x.WEBM")));
        CHECK(!Theme::isAnimatedBackground(dir.filePath(QStringLiteral("fondo.png"))));
        Theme::setCustom(custom);
    }

    // Exportar e importar el personalizado: con fondo, un .zip con theme.json y el fondo; sin él, el
    // .json (y el color del cristal de Windows 7 va con los demás).
    {
        QTemporaryDir out;
        Theme::Spec theme;
        theme.win7 = true;
        theme.dark = true;
        theme.glass = QColor(10, 200, 30);
        theme.workspaceImage = dir.filePath(QStringLiteral("fondo.png"));
        theme.imageMode = Theme::ImageMode::Fill;
        CHECK(Theme::themeHasBackground(theme));
        const QString zipPath = out.filePath(QStringLiteral("tema.zip"));
        CHECK(Theme::exportTheme(theme, zipPath, nullptr));
        QFile zipFile(zipPath);
        CHECK(zipFile.open(QIODevice::ReadOnly) && zipFile.read(2) == "PK");
        zipFile.close();
        Theme::Spec back;
        CHECK(Theme::importTheme(zipPath, &back, nullptr));
        CHECK(back.win7 && back.dark && back.glass == theme.glass && back.imageMode == Theme::ImageMode::Fill);
        CHECK(back.workspaceImage != theme.workspaceImage && QImage(back.workspaceImage).pixelColor(0, 0) == QColor(250, 0, 0));
        QFile::remove(back.workspaceImage);
        theme.workspaceImage.clear();
        CHECK(!Theme::themeHasBackground(theme));
        const QString jsonPath = out.filePath(QStringLiteral("tema.json"));
        CHECK(Theme::exportTheme(theme, jsonPath, nullptr) && Theme::importTheme(jsonPath, &back, nullptr) && back == theme);
        CHECK(!Theme::importTheme(dir.filePath(QStringLiteral("fondo.png")), &back, nullptr));
    }

    // Windows 98: gris con relieve, cabeceras en degradado y escritorio verde azulado.
    Theme::apply(Theme::Scheme::Windows98);
    CHECK(Theme::active().classic && QApplication::palette().color(QPalette::Window) == QColor(0xc0, 0xc0, 0xc0));
    CHECK(Theme::workspaceColor() == QColor(0x00, 0x80, 0x80) && Theme::active().panelTitleEnd != Theme::active().panelTitle);
    CHECK(qApp->styleSheet().contains(QStringLiteral("border-width: 2px")));
    CHECK(!Theme::needsRestart(Theme::Scheme::Windows98));
    // Windows 98 ALT: el clásico de Windows 2000 y XP (gris #d4d0c8 y lienzo sobre gris).
    Theme::apply(Theme::Scheme::Windows98Alt);
    CHECK(Theme::active().classic && QApplication::palette().color(QPalette::Window) == QColor(0xd4, 0xd0, 0xc8));
    CHECK(Theme::workspaceColor() == QColor(0x80, 0x80, 0x80) && Theme::active().panelTitle == QColor(0x0a, 0x24, 0x6a));
    // Windows XP: Luna, con su hoja de estilo y los botones de XP en la barra de título.
    Theme::apply(Theme::Scheme::WindowsXP);
    CHECK(Theme::active().xp && !Theme::active().classic && !Theme::needsRestart(Theme::Scheme::WindowsXP));
    CHECK(QApplication::palette().color(QPalette::Window) == QColor(0xec, 0xe9, 0xd8));
    CHECK(qApp->styleSheet().contains(QStringLiteral("#003c74")));
    CHECK(WindowFrame::lunaTitle() && WindowFrame::classicTitle());
    Theme::apply(Theme::Scheme::Light);
    CHECK(!Theme::active().xp && !WindowFrame::classicTitle());

    // "Seguir al sistema" con Plasma: kdeglobals dice si el esquema es oscuro.
    QTemporaryDir config;
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    const QByteArray oldDesktop = qgetenv("XDG_CURRENT_DESKTOP");
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_CURRENT_DESKTOP", "KDE");
    auto writeKde = [&config](const char* window, const char* name) {
        QFile f(config.filePath(QStringLiteral("kdeglobals")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QByteArray("[Colors:Window]\nBackgroundNormal=") + window + "\n\n[General]\nColorScheme=" + name + "\n");
    };
    writeKde("32,35,38", "BreezeDark");
    Theme::notifier()->systemSettingChanged();
    CHECK(Theme::systemPrefersDark());
    Theme::apply(Theme::Scheme::System);
    CHECK(Theme::isDark());
    writeKde("239,240,241", "BreezeLight");
    Theme::notifier()->systemSettingChanged();
    CHECK(!Theme::systemPrefersDark() && !Theme::isDark());
    {
        // Solo el nombre del esquema (sección [General], que QSettings lee sin grupo).
        QFile f(config.filePath(QStringLiteral("kdeglobals")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write("[General]\nColorScheme=BreezeDark\n");
    }
    Theme::notifier()->systemSettingChanged();
    CHECK(Theme::systemPrefersDark());

    for (const auto& [name, value] : {std::pair{"XDG_CONFIG_HOME", oldConfig}, std::pair{"XDG_CURRENT_DESKTOP", oldDesktop}}) {
        if (value.isEmpty())
            qunsetenv(name);
        else
            qputenv(name, value);
    }
    Theme::apply(Theme::Scheme::Light);

    // Iconos de Breeze incluidos en Kaint (los que se usan en Windows o sin Breeze en el sistema).
    {
        const QString previous = QIcon::themeName();
        for (const QString& name : {QStringLiteral("kaint-breeze"), QStringLiteral("kaint-breeze-dark")}) {
            CHECK(QFile::exists(QStringLiteral(":/kaint/icon-themes/%1/index.theme").arg(name)));
            QIcon::setThemeName(name);
            CHECK(QIcon::hasThemeIcon(QStringLiteral("layer-new")) && QIcon::hasThemeIcon(QStringLiteral("media-skip-forward")));
            CHECK(!QIcon::fromTheme(QStringLiteral("edit-delete")).pixmap(16, 16).isNull());
        }
        QIcon::setThemeName(previous);
        CHECK(!Icons::breezeTheme(true).isEmpty());
    }

    Canvas canvas;
    canvas.resize(120, 90);
    canvas.setAppearance(false, QColor(10, 20, 30, 0), 255);
    const QColor corner = canvas.viewport()->grab().toImage().pixelColor(3, 3);
    CHECK(corner.alpha() == 255 && corner.red() == 10 && corner.green() == 20 && corner.blue() == 30);
}

// Alto contraste (1.3.1): solo con Claro, Oscuro y Seguir al sistema; sus colores en la paleta; y la
// ventana del personalizado (pulsar un rectángulo, elegir en la cuadrícula de colores).
static void testHighContrast(const QString& outDir)
{
    auto click = [](QWidget* w, const QPoint& at) {
        for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, QPointF(at), QPointF(w->mapToGlobal(at)), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(w, &e);
        }
        settle();
    };
    // El primer píxel de un color (de arriba abajo, en la columna x o en toda la imagen).
    auto find = [](const QImage& image, QRgb rgb, int column = -1) {
        for (int y = 0; y < image.height(); ++y)
            for (int x = column < 0 ? 0 : column; x < (column < 0 ? image.width() : column + 1); ++x)
                if ((image.pixel(x, y) & 0xffffff) == (rgb & 0xffffff))
                    return QPoint(x + 4, y + 4);
        return QPoint(-1, -1);
    };

    Theme::setHighContrast(1, Theme::contrastColors(Theme::kContrastCustom));
    Theme::apply(Theme::Scheme::Light);
    QPalette p = QApplication::palette();
    CHECK(Theme::active().highContrast && p.color(QPalette::Window) == QColor(0x20, 0x20, 0x20));
    CHECK(p.color(QPalette::HighlightedText) == QColor(0x26, 0x3b, 0x50) && p.color(QPalette::Link) == QColor(0x75, 0xe9, 0xfc));
    CHECK(p.color(QPalette::Disabled, QPalette::Text) == QColor(0xa6, 0xa6, 0xa6));
    CHECK(qApp->styleSheet().contains(QStringLiteral("QToolBar QLabel")));
    Theme::apply(Theme::Scheme::Windows7);
    CHECK(!Theme::active().highContrast);
    Theme::Contrast own = Theme::contrastColors(Theme::kContrastCustom);
    own[Theme::ContrastText] = QColor(0xff, 0x00, 0x00);
    CHECK(Theme::setHighContrast(Theme::kContrastCustom, own));
    CHECK(!Theme::setHighContrast(Theme::kContrastCustom, own));
    Theme::apply(Theme::Scheme::Dark);
    CHECK(QApplication::palette().color(QPalette::WindowText) == QColor(0xff, 0x00, 0x00));
    CHECK(Theme::contrastFromList({QColor(0x12, 0x34, 0x56)})[Theme::ContrastText] == QColor(0x12, 0x34, 0x56));
    CHECK(Theme::contrastFromList({})[Theme::ContrastLink] == QColor(0xff, 0xff, 0x00));

    // El editor parte de Negro en alto contraste (texto blanco): se pulsa el rectángulo del texto y en
    // la cuadrícula, el amarillo.
    ContrastEditor editor(Theme::contrastColors(Theme::kContrastCustom));
    editor.show();
    settle();
    QWidget* panel = editor.layout()->itemAt(0)->widget();
    const QPoint textRect = find(panel->grab().toImage(), 0xffffff, 60);
    CHECK(textRect.y() > 0);
    click(panel, textRect);
    // (Se borra sola al cerrarse.)
    QPointer<QWidget> popup;
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->isVisible() && w->windowType() == Qt::Popup)
            popup = w;
    CHECK(popup);
    if (popup) {
        const QImage swatches = popup->grab().toImage();
        if (!outDir.isEmpty())
            swatches.save(outDir + QStringLiteral("/contrast-swatches.png"));
        const QPoint yellow = find(swatches, 0xffff00);
        CHECK(yellow.x() > 0);
        click(popup, yellow);
        CHECK(!popup || !popup->isVisible());
    }
    CHECK(editor.colors()[Theme::ContrastText] == QColor(0xff, 0xff, 0x00));
    if (!outDir.isEmpty())
        editor.grab().save(outDir + QStringLiteral("/contrast-editor.png"));
    editor.close();

    Theme::setHighContrast(0, Theme::contrastColors(Theme::kContrastCustom));
    Theme::apply(Theme::Scheme::Light);
    CHECK(!Theme::active().highContrast);
}

int main(int argc, char** argv)
{
    // (Con los dos lados QByteArray: con MSVC, «"offscreen" : QByteArray» es ambiguo.)
    qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? QByteArray("offscreen") : qgetenv("QT_QPA_PLATFORM"));
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("KaintSmokeTest"));
    QApplication::setApplicationName(QStringLiteral("KaintSmokeTest"));
    QSettings().clear();
    // KAINT_SMOKE_WATCHDOG: cada minuto, el diálogo modal que esté abierto (para ver dónde se queda
    // la prueba si se cuelga).
    if (qEnvironmentVariableIsSet("KAINT_SMOKE_WATCHDOG")) {
        auto* watchdog = new QTimer(&app);
        QObject::connect(watchdog, &QTimer::timeout, [] {
            if (QWidget* modal = QApplication::activeModalWidget()) {
                QStringList texts;
                for (const QLabel* label : modal->findChildren<QLabel*>())
                    if (!label->text().isEmpty())
                        texts << label->text();
                std::fprintf(stderr, "[watchdog] %s «%s»: %s\n", modal->metaObject()->className(), qPrintable(modal->windowTitle()),
                             qPrintable(texts.join(QStringLiteral(" | ")).left(400)));
            }
        });
        watchdog->start(60000);
    }
    // De fábrica: el estilo y los cursores de Paint.NET, sin los botones de ir al principio y al
    // final del historial. La prueba recorre el estilo de Kaint (el de Paint.NET se elige más
    // adelante).
    CHECK(AppSettings().uiStyle == 1 && AppSettings().cursorStyle == 1 && !AppSettings().historyJumpButtons);
    QSettings().setValue(QStringLiteral("settings/colorScheme"), int(Theme::Scheme::Light));
    QSettings().setValue(QStringLiteral("settings/uiStyle"), 0);
    QSettings().setValue(QStringLiteral("settings/cursorStyle"), 0);
    QSettings().setValue(QStringLiteral("settings/historyJumpButtons"), true);
    Icons::setupTheme();
    QTemporaryDir shapesDir;
    {
        QFile f(shapesDir.filePath(QStringLiteral("casa.xaml")));
        if (f.open(QIODevice::WriteOnly))
            f.write("<ps:SimpleGeometryShape xmlns:ps=\"clr-namespace:PaintDotNet.Shapes;assembly=PaintDotNet.Framework\" "
                    "DisplayName=\"Casa de prueba\" Geometry=\"F1 M 0,40 L 50,0 L 100,40 L 100,100 L 0,100 Z\" />");
    }
    CustomShapes::setSearchPathsForTesting({shapesDir.path()});
    const QString outDir = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();

    MainWindow w;
    w.resize(1500, 950);
    w.show();
    w.newDefaultDocument();
    settle();
    // En modo ventana se puede estrechar como antes (la 1.3.0 subió el ancho mínimo y la ventana se
    // salía de la pantalla): si no, lo que más ancho pide.
    {
        const int minWidth = w.minimumSizeHint().width();
        if (minWidth > 900) {
            std::fprintf(stderr, "Ancho mínimo de la ventana: %d\n", minWidth);
            for (QWidget* child : w.findChildren<QWidget*>())
                if (child->isVisible() && child->minimumSizeHint().width() > 300)
                    std::fprintf(stderr, "  %s (%s) <%s> [%s]: %d\n", child->metaObject()->className(),
                                 qPrintable(child->objectName()),
                                 child->parentWidget() ? child->parentWidget()->metaObject()->className() : "",
                                 qobject_cast<QLabel*>(child) ? qPrintable(qobject_cast<QLabel*>(child)->text()) : "",
                                 child->minimumSizeHint().width());
        }
        CHECK(minWidth <= 900);
    }

    auto* canvas = w.findChild<Canvas*>();
    auto* tools = w.findChild<ToolManager*>();
    CHECK(canvas && tools && canvas->document());
    if (!canvas || !tools || !canvas->document())
        return 1;
    Document* doc = canvas->document();
    AppState* state = AppState::instance();
    // Pincel 3D (1.3.1): con el complemento, en una capa 3D el Pincel no sale en gris, lleva «3D» al lado
    // del icono y al elegirlo se dibuja en 3D; sin la capa 3D, vuelve a ser el de siempre.
    if (auto* layer3d = w.findChild<Layer3D*>()) {
        auto* toolsPanel = w.findChild<ToolsPanel*>();
        bool panelWanted = false;
        const auto spy = QObject::connect(layer3d, &Layer3D::brushPanelWanted, [&panelWanted](bool on) { panelWanted = on; });
        const ToolId previousTool = tools->current() ? tools->current()->id() : ToolId::Paintbrush;
        tools->select(ToolId::RectSelect);
        layer3d->setBrushAvailable(true);
        const int before = doc->undoStack()->index();
        layer3d->addEmptyLayer(doc);
        settle();
        CHECK(layer3d->active());
        // (Con otra herramienta, ni la ventana del Pincel 3D.)
        CHECK(!panelWanted);
        CHECK(!tools->isBlocked(tools->tool(ToolId::Paintbrush)) && tools->isBlocked(tools->tool(ToolId::Eraser)));
        QLabel* badge = toolsPanel ? toolsPanel->findChild<QLabel*>(QStringLiteral("ToolBadge")) : nullptr;
        CHECK(badge && badge->isVisibleTo(toolsPanel) && badge->text() == QStringLiteral("3D"));
        if (toolsPanel && !outDir.isEmpty())
            toolsPanel->grab().save(outDir + QStringLiteral("/tools-3d.png"));
        tools->select(ToolId::Paintbrush);
        settle();
        CHECK(tools->current() && tools->current()->id() == ToolId::Paintbrush && layer3d->brushAction()->isChecked());
        CHECK(panelWanted);
        tools->select(ToolId::RectSelect);
        settle();
        CHECK(!panelWanted);
        doc->undoStack()->setIndex(before);
        settle();
        CHECK(!layer3d->active() && !tools->isBlocked(tools->tool(ToolId::Eraser)));
        CHECK(!badge || !badge->isVisibleTo(toolsPanel));
        layer3d->setBrushAvailable(false);
        QObject::disconnect(spy);
        tools->select(previousTool);
        settle();
    } else {
        CHECK(false);
    }
    // Pantallas táctiles: dos dedos que se separan al doble acercan al doble, sin pintar nada (el
    // primer dedo espera un momento por si llega el segundo); con uno solo se pinta.
    {
        QWidget* vp = canvas->viewport();
        QPointingDevice touch(QStringLiteral("Prueba táctil"), 4242, QInputDevice::DeviceType::TouchScreen,
                              QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position, 10, 0);
        auto send = [&](QEvent::Type type, const QList<std::pair<QPointF, QEventPoint::State>>& fingers) {
            QList<QEventPoint> points;
            int id = 1;
            for (const auto& [p, st] : fingers)
                points << QEventPoint(id++, st, p, vp->mapToGlobal(p));
            QTouchEvent ev(type, &touch, Qt::NoModifier, points);
            QApplication::sendEvent(vp, &ev);
        };
        canvas->setZoom(1.0);
        settle();
        const QPointF c = QRectF(vp->rect()).center();
        const int steps = doc->undoStack()->count();
        send(QEvent::TouchBegin, {{c - QPointF(40, 0), QEventPoint::Pressed}});
        send(QEvent::TouchUpdate, {{c - QPointF(40, 0), QEventPoint::Stationary}, {c + QPointF(40, 0), QEventPoint::Pressed}});
        send(QEvent::TouchUpdate, {{c - QPointF(80, 0), QEventPoint::Updated}, {c + QPointF(80, 0), QEventPoint::Updated}});
        send(QEvent::TouchEnd, {{c - QPointF(80, 0), QEventPoint::Released}, {c + QPointF(80, 0), QEventPoint::Released}});
        settle();
        CHECK(std::abs(canvas->zoom() - 2.0) < 0.01 && canvas->viewRotation() == 0);
        CHECK(doc->undoStack()->count() == steps);
        if (std::abs(canvas->zoom() - 2.0) >= 0.01)
            std::fprintf(stderr, "  zum táctil: %.3f\n", canvas->zoom());
        auto wait = [](int ms) {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < ms)
                QApplication::processEvents(QEventLoop::AllEvents, 5);
        };
        // Inercia: al soltar dos dedos que se movían deprisa, la imagen sigue moviéndose un poco.
        {
            QScrollBar* bar = canvas->horizontalScrollBar();
            const int startH = bar->value(), startV = canvas->verticalScrollBar()->value();
            send(QEvent::TouchBegin, {{c - QPointF(40, 0), QEventPoint::Pressed}});
            send(QEvent::TouchUpdate, {{c - QPointF(40, 0), QEventPoint::Stationary}, {c + QPointF(40, 0), QEventPoint::Pressed}});
            for (int i = 1; i <= 4; ++i) {
                wait(10);
                const QPointF d(-12.0 * i, 0);
                send(QEvent::TouchUpdate, {{c - QPointF(40, 0) + d, QEventPoint::Updated}, {c + QPointF(40, 0) + d, QEventPoint::Updated}});
            }
            const QPointF d(-48, 0);
            send(QEvent::TouchEnd, {{c - QPointF(40, 0) + d, QEventPoint::Released}, {c + QPointF(40, 0) + d, QEventPoint::Released}});
            const int released = bar->value();
            wait(150);
            CHECK(bar->value() > released);
            if (bar->value() <= released)
                std::fprintf(stderr, "  inercia: %d -> %d (máximo %d)\n", released, bar->value(), bar->maximum());
            // Tocar la para (el toque puede dejar un punto: se deshace).
            const int tapIndex = doc->undoStack()->index();
            send(QEvent::TouchBegin, {{c, QEventPoint::Pressed}});
            send(QEvent::TouchEnd, {{c, QEventPoint::Released}});
            const int stopped = bar->value();
            wait(60);
            CHECK(bar->value() == stopped);
            if (doc->undoStack()->index() > tapIndex)
                doc->undoStack()->setIndex(tapIndex);
            // La vista vuelve a donde estaba (las pruebas de después miran las reglas).
            bar->setValue(startH);
            canvas->verticalScrollBar()->setValue(startV);
        }
        // Sin "Girar la imagen con dos dedos", girarlos no gira la imagen.
        canvas->setTouchRotate(false);
        send(QEvent::TouchBegin, {{c - QPointF(60, 0), QEventPoint::Pressed}});
        send(QEvent::TouchUpdate, {{c - QPointF(60, 0), QEventPoint::Stationary}, {c + QPointF(60, 0), QEventPoint::Pressed}});
        send(QEvent::TouchUpdate, {{c - QPointF(42, 42), QEventPoint::Updated}, {c + QPointF(42, 42), QEventPoint::Updated}});
        send(QEvent::TouchEnd, {{c - QPointF(42, 42), QEventPoint::Released}, {c + QPointF(42, 42), QEventPoint::Released}});
        settle();
        CHECK(canvas->viewRotation() == 0);
        canvas->setTouchRotate(true);
        canvas->setZoom(1.0);
        settle();
        // Un dedo pinta: tras la espera, el trazo sigue al dedo y queda un paso que deshacer.
        state->setPrimary(QColor(20, 30, 220));
        tools->select(ToolId::Paintbrush);
        const int before = doc->undoStack()->index();
        send(QEvent::TouchBegin, {{c, QEventPoint::Pressed}});
        wait(140);
        for (int i = 1; i <= 5; ++i)
            send(QEvent::TouchUpdate, {{c + QPointF(8.0 * i, 4.0 * i), QEventPoint::Updated}});
        send(QEvent::TouchEnd, {{c + QPointF(40, 20), QEventPoint::Released}});
        settle();
        CHECK(doc->undoStack()->index() == before + 1);
        if (doc->undoStack()->index() == before + 1)
            doc->undoStack()->undo();
        settle();
    }
    // Sin haber usado ningún efecto, Efectos no muestra "Repetir".
    if (QAction* repeat = findAction(&w, QStringLiteral("Repetir el último efecto")))
        CHECK(!repeat->isVisible());
    else
        CHECK(false);

    // Pincel rojo
    state->setPrimary(QColor(220, 30, 40));
    state->updateTools([](ToolSettings& s) { s.brushSize = 24; s.hardness = 80; });
    tools->select(ToolId::Paintbrush);
    QList<QPointF> stroke;
    for (int i = 0; i <= 40; ++i)
        stroke << QPointF(80 + i * 8, 120 + 60 * std::sin(i / 6.0));
    drag(canvas, stroke);
    CHECK(QColor(doc->layer(0)->image.pixel(80, 120)).red() > 200);

    // Formas: elipse con contorno y relleno sobre una capa nueva
    QAction* addLayer = findAction(&w, QStringLiteral("Agregar nueva capa"));
    CHECK(addLayer);
    if (addLayer)
        addLayer->trigger();
    CHECK(doc->layerCount() == 2);
    state->setPrimary(QColor(30, 60, 200));
    state->setSecondary(QColor(250, 200, 40));
    state->updateTools([](ToolSettings& s) {
        s.brushSize = 6;
        s.shape = ShapeType::Star5;
        s.shapeStyle = ShapeStyle::OutlineFill;
    });
    tools->select(ToolId::Shapes);
    {
        // Como en Paint.NET: el paso aparece al dibujar la forma y "Finalizar forma" al terminar.
        const int steps = doc->undoStack()->count();
        drag(canvas, {QPointF(450, 250), QPointF(520, 330), QPointF(640, 470)});
        CHECK(tools->current()->isBusy());
        CHECK(doc->undoStack()->count() == steps + 1 && doc->undoStack()->text(steps) == QStringLiteral("Estrella de 5 puntas"));
        tools->current()->finish();
        CHECK(!tools->current()->isBusy());
        CHECK(doc->undoStack()->count() == steps + 2 && doc->undoStack()->text(steps + 1) == QStringLiteral("Finalizar forma"));
    }
    CHECK(doc->layer(1)->image.pixel(545, 380) != 0);

    // Degradado radial en otra capa con opacidad
    if (addLayer)
        addLayer->trigger();
    state->updateTools([](ToolSettings& s) { s.gradient = GradientType::Radial; });
    tools->select(ToolId::Gradient);
    state->setPrimary(QColor(255, 255, 255, 0));
    state->setSecondary(QColor(40, 170, 90, 160));
    drag(canvas, {QPointF(200, 420), QPointF(260, 480), QPointF(330, 560)});
    tools->current()->finish();

    // Texto con acentos
    state->setPrimary(Qt::black);
    state->updateTools([](ToolSettings& s) { s.fontSize = 40; s.bold = true; });
    tools->select(ToolId::Text);
    drag(canvas, {QPointF(90, 300)});
    CHECK(tools->current()->wantsKeyboard());
    typeText(canvas, QStringLiteral("¡Hola, Kaint! ñ á ü"));
    tools->current()->finish();
    CHECK(!tools->current()->wantsKeyboard());

    // Selección rectangular (hormigas) y mover píxeles
    tools->select(ToolId::RectSelect);
    drag(canvas, {QPointF(60, 60), QPointF(300, 200), QPointF(420, 230)});
    CHECK(!doc->selection().isEmpty());
    // Como paint.rs: el píxel bajo el puntero al soltar también entra.
    CHECK(doc->selection().bounds() == QRect(60, 60, 361, 171));

    const int before = doc->undoStack()->count();
    doc->setActiveIndex(0);
    tools->select(ToolId::MoveSelected);
    // Como en Paint.NET, cada arrastre es un paso del historial.
    drag(canvas, {QPointF(200, 150), QPointF(210, 160), QPointF(230, 190)});
    drag(canvas, {QPointF(230, 190), QPointF(240, 200)});
    CHECK(doc->undoStack()->count() == before + 2);
    doc->undoStack()->undo();
    CHECK(doc->undoStack()->count() == before + 2 && doc->undoStack()->index() == before + 1);
    doc->undoStack()->redo();

    // Efecto con vista previa en segundo plano
    const Effect* dents = Effects::find(QStringLiteral("dents"));
    CHECK(dents);
    if (dents) {
        EffectDialog dlg(*dents, Effects::defaults(*dents), doc->activeLayer()->image, doc->rect(), &w);
        dlg.show();
        settle();
        {
            EffectPreview preview(doc, doc->activeLayerPtr(), *dents, EffectContext());
            preview.request(dlg.values());
            QElapsedTimer t;
            t.start();
            while (!doc->hasPreview() && t.elapsed() < 5000)
                QApplication::processEvents(QEventLoop::AllEvents, 20);
            CHECK(doc->hasPreview());
            CHECK(!preview.finalResult(dlg.values(), &w).isNull());
            if (!outDir.isEmpty())
                dlg.grab().save(QDir(outDir).filePath(QStringLiteral("efecto.png")));
        }
        CHECK(!doc->hasPreview());
        dlg.close();
    }

    // Ctrl+Z / Ctrl+Y en el diálogo de un efecto: deshacen y rehacen sus cambios, también con el
    // foco en una caja numérica (un arrastre seguido es un solo paso).
    if (const Effect* blur = Effects::find(QStringLiteral("gaussianblur"))) {
        EffectDialog dlg(*blur, Effects::defaults(*blur), doc->activeLayer()->image, doc->rect(), &w);
        dlg.show();
        settle();
        QDoubleSpinBox* radius = nullptr;
        for (QDoubleSpinBox* box : dlg.findChildren<QDoubleSpinBox*>())
            if (std::abs(box->value() - 2.0) < 1e-9 && box->maximum() == 200)
                radius = box;
        CHECK(radius);
        if (radius) {
            radius->setValue(10);
            radius->setValue(12);
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < 800)
                QApplication::processEvents(QEventLoop::AllEvents, 20);
            radius->setValue(30);
            radius->setFocus();
            auto key = [](QWidget* target, int k, Qt::KeyboardModifiers mods) {
                QKeyEvent over(QEvent::ShortcutOverride, k, mods);
                QApplication::sendEvent(target, &over);
                QKeyEvent press(QEvent::KeyPress, k, mods);
                QApplication::sendEvent(target, &press);
                settle();
            };
            key(radius, Qt::Key_Z, Qt::ControlModifier);
            CHECK(std::abs(dlg.values().value(QStringLiteral("radius")).toDouble() - 12) < 1e-9 && std::abs(radius->value() - 12) < 1e-9);
            key(radius, Qt::Key_Z, Qt::ControlModifier);
            CHECK(std::abs(dlg.values().value(QStringLiteral("radius")).toDouble() - 2) < 1e-9);
            key(radius, Qt::Key_Y, Qt::ControlModifier);
            CHECK(std::abs(dlg.values().value(QStringLiteral("radius")).toDouble() - 12) < 1e-9);
        }
        dlg.close();
    }

    tools->select(ToolId::Paintbrush);
    settle();
    if (!outDir.isEmpty()) {
        QDir().mkpath(outDir);
        w.grab().save(QDir(outDir).filePath(QStringLiteral("ventana.png")));
    }

    // Varita mágica + bote de pintura dentro de la selección
    doc->setActiveIndex(1);
    tools->select(ToolId::MagicWand);
    drag(canvas, {QPointF(700, 120)});
    CHECK(!doc->selection().isEmpty() && !doc->selection().isPathBased());
    state->setPrimary(QColor(200, 0, 200));
    tools->select(ToolId::PaintBucket);
    drag(canvas, {QPointF(700, 120)});
    CHECK(QColor(doc->layer(1)->image.pixel(700, 120)) == QColor(200, 0, 200));
    tools->current()->finish();
    QAction* deselectAct = findAction(&w, QStringLiteral("Anular la selección"));
    if (deselectAct)
        deselectAct->trigger();
    CHECK(doc->selection().isEmpty());

    // Goma
    tools->select(ToolId::Eraser);
    drag(canvas, {QPointF(690, 110), QPointF(720, 140)});
    CHECK(qAlpha(doc->layer(1)->image.pixel(705, 125)) == 0);

    // Un clic fuera de la imagen con el degradado y luego con la goma y Ctrl (el bloqueo de la
    // versión web): la goma no deja paso y se sigue pudiendo cambiar de herramienta.
    {
        tools->select(ToolId::Gradient);
        drag(canvas, {QPointF(-30, -30)});
        tools->select(ToolId::Eraser);
        const int steps = doc->undoStack()->count();
        drag(canvas, {QPointF(-40, -40)}, Qt::LeftButton, Qt::ControlModifier);
        CHECK(doc->undoStack()->count() == steps && !tools->current()->isBusy());
        tools->select(ToolId::Pencil);
        CHECK(tools->current()->id() == ToolId::Pencil);
        tools->select(ToolId::Eraser);
    }

    // Copiar y pegar (portapapeles dentro del proceso)
    tools->select(ToolId::RectSelect);
    drag(canvas, {QPointF(450, 250), QPointF(650, 480)});
    findAction(&w, QStringLiteral("Copiar"))->trigger();
    findAction(&w, QStringLiteral("Pegar"))->trigger();
    settle();
    CHECK(tools->current()->id() == ToolId::MoveSelected);
    drag(canvas, {QPointF(500, 300), QPointF(300, 300)});

    // Efecto sin diálogo y con diálogo (se acepta solo)
    auto acceptDialog = [] {
        QTimer::singleShot(400, [] {
            if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                d->accept();
                return;
            }
            for (QWidget* w : QApplication::topLevelWidgets())
                if (auto* d = qobject_cast<QDialog*>(w); d && d->isVisible() && d->property("kaintPreviewDialog").toBool())
                    d->accept();
        });
    };
    findAction(&w, QStringLiteral("Invertir colores"))->trigger();
    acceptDialog();
    findAction(&w, QStringLiteral("Desenfoque gaussiano..."))->trigger();
    settle();
    CHECK(!doc->hasPreview());
    CHECK(doc->undoStack()->text(doc->undoStack()->index() - 1) == QStringLiteral("Desenfoque gaussiano"));

    // Operaciones de imagen
    findAction(&w, QStringLiteral("Girar 90° en sentido horario"))->trigger();
    CHECK(doc->size() == QSize(600, 800));
    findAction(&w, QStringLiteral("Voltear horizontalmente"))->trigger();
    findAction(&w, QStringLiteral("Combinar capa con la inferior"))->trigger();
    CHECK(doc->layerCount() == 2);
    if (auto* layers = w.findChild<LayersPanel*>()) {
        emit layers->soloRequested(0);
        CHECK(doc->layer(0)->props.visible && !doc->layer(1)->props.visible);
        emit layers->soloRequested(0);
        CHECK(doc->layer(0)->props.visible && doc->layer(1)->props.visible);
    }
    findAction(&w, QStringLiteral("Acoplar"))->trigger();
    CHECK(doc->layerCount() == 1);

    // Línea/Curva editable, como en Paint.NET: "Línea/Curva", un "Editar línea/curva" por cada
    // cambio y "Finalizar línea/curva"; al deshacer el final se sigue editando.
    {
        tools->select(ToolId::Line);
        state->updateTools([](ToolSettings& s) { s.brushSize = 5; s.curveType = CurveType::Spline; s.dash = Qt::SolidLine; });
        QUndoStack* stack = doc->undoStack();
        const int steps = stack->count();
        drag(canvas, {QPointF(100, 650), QPointF(300, 650), QPointF(500, 650)});
        CHECK(tools->current()->isBusy() && stack->count() == steps + 1 && stack->text(steps) == QStringLiteral("Línea/Curva"));
        drag(canvas, {QPointF(233, 650), QPointF(233, 560)});
        CHECK(qAlpha(doc->activeLayer()->image.pixel(233, 560)) > 0);
        CHECK(stack->count() == steps + 2 && stack->text(steps + 1) == QStringLiteral("Editar línea/curva"));
        state->updateTools([](ToolSettings& s) { s.brushSize = 9; });
        tools->current()->finish();
        CHECK(stack->count() == steps + 4 && stack->text(steps + 3) == QStringLiteral("Finalizar línea/curva"));
        tools->select(ToolId::Paintbrush);
        findAction(&w, QStringLiteral("Deshacer"))->trigger();
        settle();
        CHECK(tools->current()->id() == ToolId::Line && tools->current()->isBusy());
        CHECK(state->tools().brushSize == 9);
        findAction(&w, QStringLiteral("Deshacer"))->trigger();
        settle();
        CHECK(tools->current()->isBusy() && state->tools().brushSize == 5);
        drag(canvas, {QPointF(366, 650), QPointF(366, 740)});
        CHECK(stack->count() == steps + 3 && stack->text(steps + 2) == QStringLiteral("Editar línea/curva"));
        CHECK(qAlpha(doc->activeLayer()->image.pixel(233, 560)) > 0);
        tools->current()->finish();
        CHECK(!tools->current()->isBusy());
    }

    // Formas: A cambia de forma mientras se edita.
    {
        tools->select(ToolId::Shapes);
        state->updateTools([](ToolSettings& s) { s.shape = ShapeType::Rectangle; });
        drag(canvas, {QPointF(80, 80), QPointF(150, 150)});
        QKeyEvent a(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
        QApplication::sendEvent(canvas, &a);
        CHECK(state->tools().shape == ShapeType::RoundedRect);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(canvas, &enter);
        CHECK(!tools->current()->isBusy());
    }

    // Formas: un clic dentro de la forma la deja seleccionada; uno lejos de ella la termina (antes
    // la movía y seguía seleccionada).
    {
        tools->select(ToolId::Shapes);
        state->updateTools([](ToolSettings& s) { s.shape = ShapeType::Ellipse; });
        const int steps = doc->undoStack()->count();
        drag(canvas, {QPointF(80, 80), QPointF(150, 150)});
        CHECK(tools->current()->isBusy());
        drag(canvas, {QPointF(115, 115)});
        CHECK(tools->current()->isBusy());
        drag(canvas, {QPointF(500, 420)});
        CHECK(!tools->current()->isBusy());
        CHECK(doc->undoStack()->count() == steps + 2 && doc->undoStack()->text(steps + 1) == QStringLiteral("Finalizar forma"));
    }

    // Formas personalizadas: aparecen tras las integradas (A llega a ellas) y se dibujan
    // estiradas al rectángulo, con su nombre en el historial.
    {
        tools->select(ToolId::Shapes);
        state->updateTools([](ToolSettings& s) { s.shape = ShapeType::Heart; });
        QKeyEvent a(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
        QApplication::sendEvent(canvas, &a);
        CHECK(state->tools().shape == ShapeType::Custom);
        CHECK(state->tools().customShape == QFileInfo(shapesDir.filePath(QStringLiteral("casa.xaml"))).absoluteFilePath());
        state->updateTools([](ToolSettings& s) { s.shapeStyle = ShapeStyle::Fill; });
        const QPointF c = QRectF(doc->rect()).center();
        drag(canvas, {c - QPointF(50, 50), c, c + QPointF(50, 50)});
        tools->current()->finish();
        CHECK(doc->undoStack()->text(doc->undoStack()->index() - 2) == QStringLiteral("Casa de prueba"));
        const QImage& img = doc->activeLayer()->image;
        const QPoint body = (c + QPointF(0, 35)).toPoint(), corner = (c + QPointF(-47, -47)).toPoint();
        CHECK(img.pixel(body) != img.pixel(corner));
        state->updateTools([](ToolSettings& s) {
            s.shape = ShapeType::Rectangle;
            s.shapeStyle = ShapeStyle::Outline;
        });
    }

    // Texto: el cursor se mueve con las flechas y se puede insertar en medio.
    {
        tools->select(ToolId::Text);
        state->updateTools([](ToolSettings& s) { s.textAlign = TextAlign::Center; });
        drag(canvas, {QPointF(300, 120)});
        typeText(canvas, QStringLiteral("ac"));
        QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
        QApplication::sendEvent(canvas, &left);
        typeText(canvas, QStringLiteral("b"));
        QKeyEvent home(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
        QApplication::sendEvent(canvas, &home);
        QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
        QApplication::sendEvent(canvas, &del);
        CHECK(tools->current()->isBusy());
        const int steps = doc->undoStack()->count();
        CHECK(doc->undoStack()->text(steps - 1) == QStringLiteral("Texto"));
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(canvas, &esc);
        CHECK(!tools->current()->isBusy() && doc->undoStack()->count() == steps + 1);
        CHECK(doc->undoStack()->text(steps) == QStringLiteral("Finalizar texto"));

        // Al volver al paso del texto se sigue editando, con sus colores y opciones.
        const QColor textColor = state->primary();
        state->setPrimary(QColor(0, 150, 255));
        state->updateTools([](ToolSettings& s) { s.textAlign = TextAlign::Left; });
        const QImage written = doc->activeLayer()->image;
        findAction(&w, QStringLiteral("Deshacer"))->trigger();
        CHECK(tools->current()->isBusy() && state->primary() == textColor);
        CHECK(state->tools().textAlign == TextAlign::Center && doc->activeLayer()->image == written);
        typeText(canvas, QStringLiteral("d"));
        CHECK(doc->undoStack()->count() == steps + 1 && doc->undoStack()->text(steps) == QStringLiteral("Editar texto"));
        QApplication::sendEvent(canvas, &esc);
        CHECK(!tools->current()->isBusy() && doc->undoStack()->count() == steps + 2);
        CHECK(doc->undoStack()->text(steps + 1) == QStringLiteral("Finalizar texto"));
        CHECK(doc->activeLayer()->image != written);
        state->updateTools([](ToolSettings& s) { s.textAlign = TextAlign::Left; });

        // Como en GIMP, el texto sigue siendo texto en el .ora: al abrirlo se puede volver a editar
        // (y al guardarlo otra vez queda igual).
        TextTool::storeTexts(doc);
        const QString texts = doc->activeLayer()->editableTexts;
        CHECK(texts.contains(QStringLiteral("\"text\":\"")) && texts.contains(QStringLiteral("\"under\":\"")));
        QTemporaryDir oraDir;
        const QString oraPath = oraDir.filePath(QStringLiteral("texto.ora"));
        CHECK(Ora::save(doc, oraPath, nullptr));
        std::unique_ptr<Document> reopened(Ora::load(oraPath, nullptr));
        CHECK(reopened && reopened->activeLayer()->editableTexts == texts);
        if (reopened) {
            TextTool::adoptTexts(reopened.get());
            CHECK(reopened->activeLayer()->editableTexts.isEmpty() && TextTool::hasEditableText(reopened.get()));
            TextTool::storeTexts(reopened.get());
            CHECK(reopened->activeLayer()->editableTexts == texts);
        }

        // Cambiarlo como imagen no avisa: el paso lo dice en el historial y, al deshacerlo, vuelve a
        // ser texto.
        CHECK(TextTool::hasEditableText(doc));
        tools->select(ToolId::Paintbrush);
        drag(canvas, {QPointF(270, 105), QPointF(300, 120), QPointF(330, 135)});
        tools->current()->finish();
        QUndoStack* undo = doc->undoStack();
        bool marked = false;
        for (int i = 0; i < undo->index(); ++i)
            marked = marked || undo->text(i).contains(QStringLiteral("texto convertido en imagen"));
        CHECK(marked && !TextTool::hasEditableText(doc));
        const int painted = undo->index();
        while (undo->index() > 0 && !TextTool::hasEditableText(doc))
            findAction(&w, QStringLiteral("Deshacer"))->trigger();
        CHECK(TextTool::hasEditableText(doc));
        while (undo->index() < painted)
            findAction(&w, QStringLiteral("Rehacer"))->trigger();
        CHECK(!TextTool::hasEditableText(doc));
    }

    // Pasos en vivo, como en Paint.NET: el cubo y el texto aparecen en el historial al empezar;
    // cambiar de herramienta termina el cubo ("Finalizar…") y deshacer mientras se edita quita el texto.
    {
        QUndoStack* stack = doc->undoStack();
        tools->select(ToolId::PaintBucket);
        state->setPrimary(QColor(10, 200, 120));
        int steps = stack->count();
        drag(canvas, {QPointF(30, 560)});
        CHECK(tools->current()->isBusy() && stack->count() == steps + 1);
        CHECK(stack->text(steps).startsWith(QStringLiteral("Cubo de pintura")));
        tools->select(ToolId::Text);
        CHECK(stack->count() == steps + 2 && stack->index() == steps + 2);
        CHECK(stack->text(steps + 1).startsWith(QStringLiteral("Finalizar cubo de pintura")));
        steps = stack->count();
        drag(canvas, {QPointF(40, 40)});
        CHECK(stack->count() == steps);
        typeText(canvas, QStringLiteral("xy"));
        CHECK(stack->count() == steps + 1 && tools->current()->isBusy());
        const QImage withText = doc->activeLayer()->image;
        findAction(&w, QStringLiteral("Deshacer"))->trigger();
        CHECK(!tools->current()->isBusy() && stack->index() == steps && stack->count() == steps + 1);
        CHECK(doc->activeLayer()->image != withText);
        findAction(&w, QStringLiteral("Rehacer"))->trigger();
        CHECK(doc->activeLayer()->image == withText);
        steps = stack->count();
        drag(canvas, {QPointF(40, 200)});
        typeText(canvas, QStringLiteral("z"));
        CHECK(stack->count() == steps + 1);
        QKeyEvent back(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
        QApplication::sendEvent(canvas, &back);
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(canvas, &esc);
        CHECK(!tools->current()->isBusy() && stack->count() == steps && stack->index() == steps);
    }

    // Copiar la selección (contorno JSON) y pegarla de nuevo.
    {
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(20, 20), QPointF(120, 90)});
        const QRect bounds = doc->selection().bounds();
        findAction(&w, QStringLiteral("Copiar selección"))->trigger();
        if (deselectAct)
            deselectAct->trigger();
        CHECK(doc->selection().isEmpty());
        findAction(&w, QStringLiteral("Reemplazar"))->trigger();
        CHECK(doc->selection().bounds() == bounds);
        if (deselectAct)
            deselectAct->trigger();
    }

    // Resto de herramientas
    tools->select(ToolId::LassoSelect);
    drag(canvas, {QPointF(100, 100), QPointF(300, 120), QPointF(250, 300), QPointF(120, 260)});
    CHECK(!doc->selection().isEmpty());
    tools->select(ToolId::EllipseSelect);
    drag(canvas, {QPointF(50, 400), QPointF(250, 600)}, Qt::LeftButton, Qt::ControlModifier);
    CHECK(doc->selection().bounds().bottom() >= 590);
    if (deselectAct)
        deselectAct->trigger();
    state->updateTools([](ToolSettings& s) { s.brushSize = 9; s.dash = Qt::DashLine; });
    tools->select(ToolId::Line);
    drag(canvas, {QPointF(40, 700), QPointF(560, 760)}, Qt::LeftButton, Qt::ShiftModifier);
    tools->select(ToolId::CloneStamp);
    drag(canvas, {QPointF(300, 400)}, Qt::LeftButton, Qt::ControlModifier);
    drag(canvas, {QPointF(100, 100), QPointF(160, 140)});
    tools->select(ToolId::Recolor);
    drag(canvas, {QPointF(300, 300), QPointF(400, 380)});
    tools->select(ToolId::ColorPicker);
    drag(canvas, {QPointF(10, 10)});
    CHECK(state->primary() == QColor(doc->flattened().pixel(10, 10)));
    tools->select(ToolId::Zoom);
    drag(canvas, {QPointF(300, 400)});
    CHECK(canvas->zoom() > 1.0);
    canvas->setZoom(1.0);

    // Suprimir borra los píxeles y anula la selección en un solo paso.
    {
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(40, 40), QPointF(100, 90), QPointF(140, 120)});
        CHECK(!doc->selection().isEmpty());
        const int steps = doc->undoStack()->count();
        const Selection sel = doc->selection();
        findAction(&w, QStringLiteral("Borrar la selección"))->trigger();
        CHECK(doc->selection().isEmpty());
        CHECK(qAlpha(doc->activeLayer()->image.pixel(70, 70)) == 0);
        CHECK(doc->undoStack()->count() == steps + 1);
        doc->undoStack()->undo();
        CHECK(doc->selection() == sel && qAlpha(doc->activeLayer()->image.pixel(70, 70)) == 255);
        doc->undoStack()->redo();
        CHECK(doc->selection().isEmpty());
    }

    // Zoom hacia el cursor: el punto bajo el puntero no se mueve, ni en las esquinas.
    {
        canvas->setZoom(1.0);
        settle();
        const QSizeF ds = doc->size();
        for (const QPointF img : {QPointF(3, 3), QPointF(ds.width() - 3, ds.height() - 3), QPointF(ds.width() / 2, 2)}) {
            canvas->setZoom(1.0);
            const QPointF v = canvas->imageToView(img);
            canvas->setZoom(8.0, v);
            CHECK(QLineF(canvas->viewToImage(v), img).length() < 0.5);
            const qreal before = canvas->zoom();
            QWheelEvent wheel(v, canvas->viewport()->mapToGlobal(v), QPoint(), QPoint(0, 120), Qt::NoButton,
                              Qt::ControlModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(canvas->viewport(), &wheel);
            CHECK(std::abs(canvas->zoom() / before - 1.12) < 0.01);
            CHECK(QLineF(canvas->viewToImage(v), img).length() < 0.5);
            QWheelEvent back(v, canvas->viewport()->mapToGlobal(v), QPoint(), QPoint(0, -360), Qt::NoButton,
                             Qt::ControlModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(canvas->viewport(), &back);
            CHECK(QLineF(canvas->viewToImage(v), img).length() < 0.5);
        }
        canvas->setZoom(1.0);
        settle();
    }

    // Sin selección, un clic con Mover selección o con Mover píxeles selecciona todo el lienzo
    // (como Paint.NET), ya al pulsar.
    {
        CHECK(doc->selection().isEmpty());
        tools->select(ToolId::MoveSelection);
        int steps = doc->undoStack()->count();
        drag(canvas, {QPointF(300, 300)});
        CHECK(doc->selection().bounds() == doc->rect());
        CHECK(doc->undoStack()->count() == steps + 1);
        doc->undoStack()->undo();
        CHECK(doc->selection().isEmpty());
        steps = doc->undoStack()->index();
        tools->select(ToolId::MoveSelected);
        const QPoint at = canvas->imageToView(QPointF(300, 300)).toPoint();
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), QPointF(canvas->viewport()->mapToGlobal(at)),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas->viewport(), &press);
        CHECK(doc->selection().bounds() == doc->rect());
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), QPointF(canvas->viewport()->mapToGlobal(at)),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(canvas->viewport(), &release);
        CHECK(doc->selection().bounds() == doc->rect());
        CHECK(doc->undoStack()->count() == steps + 1);
        doc->undoStack()->undo();
        CHECK(doc->selection().isEmpty());
    }

    // Al terminar una selección no se cambia de herramienta (como Paint.NET), salvo que se
    // elija en "Después de seleccionar" (y nunca con Ctrl/Alt o un clic).
    {
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(50, 50), QPointF(120, 110), QPointF(160, 150)});
        CHECK(tools->current()->id() == ToolId::RectSelect);
        CHECK(!doc->selection().isEmpty());
        drag(canvas, {QPointF(50, 50), QPointF(120, 80), QPointF(170, 100)}, Qt::LeftButton, Qt::ShiftModifier);
        const QRect square = doc->selection().bounds();
        CHECK(square.width() == square.height() && square.width() > 20);
        CHECK(tools->current()->id() == ToolId::RectSelect);
        drag(canvas, {QPointF(50, 50), QPointF(2000, 1500), QPointF(4000, 3000)});
        CHECK(!doc->selection().isEmpty() && doc->rect().contains(doc->selection().bounds()));
        AppState::instance()->updateTools([](ToolSettings& s) { s.afterSelect = AfterSelect::MoveSelection; });
        drag(canvas, {QPointF(60, 60), QPointF(130, 120), QPointF(170, 160)});
        CHECK(tools->current()->id() == ToolId::MoveSelection);
        tools->select(ToolId::EllipseSelect);
        drag(canvas, {QPointF(300, 50), QPointF(350, 110), QPointF(380, 150)}, Qt::LeftButton, Qt::ControlModifier);
        CHECK(tools->current()->id() == ToolId::EllipseSelect);
        drag(canvas, {QPointF(500, 500)});
        CHECK(doc->selection().isEmpty());
        CHECK(tools->current()->id() == ToolId::EllipseSelect);
        AppState::instance()->updateTools([](ToolSettings& s) { s.afterSelect = AfterSelect::MovePixels; });
        tools->select(ToolId::LassoSelect);
        drag(canvas, {QPointF(100, 100), QPointF(300, 120), QPointF(250, 300), QPointF(120, 260)});
        CHECK(tools->current()->id() == ToolId::MoveSelected);
        AppState::instance()->updateTools([](ToolSettings& s) { s.afterSelect = AfterSelect::DoNotSwitch; });
        if (deselectAct)
            deselectAct->trigger();
    }

    // Todos los ajustes y efectos desde el menú, aceptando su diálogo.
    for (const Effect* e : Effects::all()) {
        if (e->hidden())
            continue;
        const QString text = e->name() + (e->params().isEmpty() ? QString() : QStringLiteral("..."));
        QAction* a = findAction(&w, text);
        CHECK(a);
        if (!a)
            continue;
        const int index = doc->undoStack()->index();
        if (!e->params().isEmpty())
            acceptDialog();
        a->trigger();
        settle();
        CHECK(!doc->hasPreview());
        if (doc->undoStack()->index() != index + 1)
            std::fprintf(stderr, "  (sin cambios: %s)\n", qPrintable(e->id()));
        if (e->id() == QLatin1String("invertalpha")) {
            doc->undoStack()->undo();
            settle();
        }
    }

    // Deshacer y rehacer todo el historial debe reproducir exactamente cada estado.
    settle();
    const QImage finalImage = doc->flattened();
    const int steps = doc->undoStack()->count();
    doc->undoStack()->setIndex(0);
    settle();
    CHECK(doc->layerCount() == 1 && doc->size() == QSize(800, 600));
    QImage white(800, 600, QImage::Format_ARGB32);
    white.fill(Qt::white);
    CHECK(doc->flattened() == white);
    doc->undoStack()->setIndex(steps);
    settle();
    CHECK(doc->flattened() == finalImage);
    CHECK(canvas->composite() == finalImage.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    if (!outDir.isEmpty())
        w.grab().save(QDir(outDir).filePath(QStringLiteral("final.png")));

    // Barra de opciones en el orden de Paint.NET 5.
    {
        CHECK(ToolOptionsBar::order(ToolId::RectSelect).first() == QLatin1String("selMode"));
        CHECK(ToolOptionsBar::order(ToolId::ColorPicker).last() == QLatin1String("selQuality"));
        CHECK(ToolOptionsBar::order(ToolId::Paintbrush).indexOf(QStringLiteral("fill"))
              < ToolOptionsBar::order(ToolId::Paintbrush).indexOf(QStringLiteral("smoothing")));
        auto* bar = w.findChild<ToolOptionsBar*>();
        CHECK(bar);
        if (bar) {
            tools->select(ToolId::ColorPicker);
            settle();
            QString lastTip;
            for (QAction* a : bar->actions())
                if (a->isVisible() && !a->isSeparator())
                    if (QWidget* wid = bar->widgetForAction(a))
                        lastTip = wid->toolTip();
            CHECK(lastTip.startsWith(QStringLiteral("Calidad de selección")));
            tools->select(ToolId::RectSelect);
            settle();
        }
    }

    // Paneles redimensionables por cualquier borde; la rejilla de herramientas se reorganiza
    // en columnas según el ancho.
    {
        FloatingPanel* toolsPanel = nullptr;
        FloatingPanel* historyPanel = nullptr;
        for (FloatingPanel* p : w.findChildren<FloatingPanel*>()) {
            if (p->id() == QLatin1String("tools"))
                toolsPanel = p;
            if (p->id() == QLatin1String("history"))
                historyPanel = p;
        }
        auto* grid = w.findChild<ToolsPanel*>();
        CHECK(toolsPanel && historyPanel && grid);
        if (toolsPanel && historyPanel && grid) {
            CHECK(grid->columns() == 2);
            auto edgeDrag = [](QWidget* panel, QPoint from, QPoint to) {
                auto send = [&](QEvent::Type type, QPoint p, Qt::MouseButton b, Qt::MouseButtons bs) {
                    QMouseEvent e(type, QPointF(p), QPointF(panel->mapToGlobal(p)), b, bs, Qt::NoModifier);
                    QApplication::sendEvent(panel, &e);
                };
                send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
                send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
                send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
                settle();
            };
            const int h2 = toolsPanel->height();
            QPoint right(toolsPanel->width() - 2, toolsPanel->height() / 2);
            edgeDrag(toolsPanel, right, right - QPoint(40, 0));
            CHECK(grid->columns() == 1);
            CHECK(toolsPanel->height() > h2);
            // Con una columna en una ventana baja, Herramientas no se sale del área: pasa a más
            // columnas.
            if (auto* ws = w.findChild<Workspace*>()) {
                w.resize(1500, 480);
                settle();
                const QRect area = ws->panelArea();
                CHECK(toolsPanel->y() >= area.top() && toolsPanel->geometry().bottom() <= area.bottom());
                CHECK(grid->columns() >= 2);
                w.resize(1500, 950);
                settle();
            }
            right = QPoint(toolsPanel->width() - 2, toolsPanel->height() / 2);
            edgeDrag(toolsPanel, right, right + QPoint(120, 0));
            CHECK(grid->columns() >= 3);
            const QSize before = historyPanel->size();
            edgeDrag(historyPanel, QPoint(1, historyPanel->height() / 2), QPoint(-60, historyPanel->height() / 2));
            CHECK(historyPanel->width() == before.width() + 61);
            edgeDrag(historyPanel, QPoint(historyPanel->width() / 2, historyPanel->height() - 2),
                     QPoint(historyPanel->width() / 2, historyPanel->height() + 48));
            CHECK(historyPanel->height() == before.height() + 50);
            if (!outDir.isEmpty())
                w.grab().save(QDir(outDir).filePath(QStringLiteral("paneles.png")));
            if (QAction* reset = findAction(&w, QStringLiteral("Restablecer la posición de las ventanas")))
                reset->trigger();
            CHECK(grid->columns() == 2);
        }
    }

    // Configuración: la sección Discord va justo debajo de Complementos.
    {
        SettingsDialog dlg(AppSettings::load(), w.findChild<ToolManager*>(), &w);
        auto* list = dlg.findChild<QListWidget*>();
        CHECK(list);
        if (list) {
            int plugins = -1, discord = -1;
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->text() == QLatin1String("Complementos"))
                    plugins = i;
                if (list->item(i)->text() == QLatin1String("Discord"))
                    discord = i;
            }
            CHECK(plugins >= 0 && discord == plugins + 1);
        }
        CHECK(AppSettings().discordEnabled);
        // Idiomas personalizados: el archivo va y vuelve igual, lo que traduce sale traducido y lo
        // que no, en inglés.
        {
            CustomLanguages::Language lang;
            lang.id = QStringLiteral("prueba");
            lang.name = QStringLiteral("Prueba");
            lang.author = QStringLiteral("Alguien");
            lang.authorUrl = QStringLiteral("https://example.com");
            lang.strings.insert(QStringLiteral("Cerrar"), QStringLiteral("Fermer"));
            const auto back = CustomLanguages::parse(CustomLanguages::serialize(lang));
            CHECK(back && back->name == lang.name && back->authorUrl == lang.authorUrl
                  && back->strings.value(QStringLiteral("Cerrar")).toString() == QLatin1String("Fermer"));
            CHECK(!CustomLanguages::parse("{\"strings\":{}}"));
            CHECK(CustomLanguages::sources().size() > 1000);
            QTranslator english;
            CHECK(english.load(QStringLiteral(":/i18n/kaint_en.qm")));
            CustomTranslator custom(lang, &english);
            CHECK(custom.translate("AboutDialog", "Cerrar") == QLatin1String("Fermer"));
            CHECK(custom.translate("AboutDialog", "Traducido al español por SSSerch") == english.translate("AboutDialog", "Traducido al español por SSSerch"));
        }
        // El catálogo de Explorar complementos que trae Kaint: las secciones PhotoCraft y Paint.NET,
        // todos con su autor, y los integrados (BoltBait) con sus efectos.
        {
            QFile bundled(QStringLiteral(":/kaint/plugins/catalog.json"));
            CHECK(bundled.open(QIODevice::ReadOnly));
            const auto entries = PluginCatalogDialog::parseKaintCatalog(bundled.readAll());
            int photocraft = 0, paintnet = 0, builtin = 0;
            bool looks = false, render = false;
            for (const auto& e : entries) {
                CHECK(!e.author.isEmpty());
                photocraft += e.section == PluginCatalogDialog::Section::PhotoCraft;
                paintnet += e.section == PluginCatalogDialog::Section::PaintNet;
                builtin += !e.builtin.isEmpty();
                // Los efectos de paint.js hechos para Kaint, en la sección Kaint; el porte de PhotoCraft,
                // en la de PhotoCraft y con su crédito (autores, licencia y web).
                looks |= e.id == QLatin1String("kaint.looks") && e.section == PluginCatalogDialog::Section::Kaint;
                render |= e.id == QLatin1String("kaint.photocraft.render") && e.section == PluginCatalogDialog::Section::PhotoCraft
                          && e.author.contains(QLatin1String("PhotoCraft")) && !e.license.isEmpty() && !e.website.isEmpty();
            }
            CHECK(photocraft >= 10 && paintnet >= 90 && builtin >= 7 && looks && render);
        }
        // Complementos: el botón «Explorar complementos…» se ve por defecto y se esconde con su
        // casilla (en Interfaz de usuario).
        {
            CHECK(AppSettings().browsePlugins);
            QPushButton* catalog = nullptr;
            for (QPushButton* b : dlg.findChildren<QPushButton*>())
                if (b->text().startsWith(QLatin1String("Explorar complementos")))
                    catalog = b;
            QCheckBox* show = nullptr;
            for (QCheckBox* c : dlg.findChildren<QCheckBox*>())
                if (c->text().contains(QLatin1String("Explorar complementos")))
                    show = c;
            CHECK(catalog && show);
            if (catalog && show) {
                const bool was = show->isChecked();
                show->setChecked(false);
                CHECK(catalog->isHidden());
                show->setChecked(true);
                CHECK(!catalog->isHidden() && dlg.settings().browsePlugins);
                if (!outDir.isEmpty()) {
                    // Alta, para que se vea entera (con el botón, abajo).
                    dlg.showPage(SettingsDialog::Page::Interface);
                    dlg.resize(860, 760);
                    dlg.show();
                    settle();
                    dlg.grab().save(QDir(outDir).filePath(QStringLiteral("interfaz-kainthtml.png")));
                    dlg.showPage(SettingsDialog::Page::Plugins);
                    dlg.show();
                    settle();
                    dlg.grab().save(QDir(outDir).filePath(QStringLiteral("complementos-kainthtml.png")));
                }
                show->setChecked(was);
            }
        }
        if (!outDir.isEmpty()) {
            dlg.showPage(SettingsDialog::Page::Discord);
            dlg.resize(820, 560);
            dlg.show();
            settle();
            dlg.grab().save(QDir(outDir).filePath(QStringLiteral("discord.png")));
            dlg.showPage(SettingsDialog::Page::Plugins);
            settle();
            dlg.grab().save(QDir(outDir).filePath(QStringLiteral("complementos.png")));
        }
    }
    // Complementos: marcar y desmarcar uno (y uno de sus efectos) varias veces seguidas en
    // Configuración. Antes, la lista se vaciaba dentro de la señal de la casilla y Qt seguía usando
    // el elemento borrado (a veces Kaint se cerraba).
    {
        QTemporaryDir folder;
        QFile cube(folder.filePath(QStringLiteral("Prueba.cube")));
        if (cube.open(QIODevice::WriteOnly))
            cube.write("TITLE \"Prueba\"\nLUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n");
        cube.close();
        PluginManager* pm = PluginManager::instance();
        pm->setPathsForTesting({folder.path()}, folder.filePath(QStringLiteral("cache.json")));
        pm->scan();
        settle();
        const QString id = QFileInfo(cube.fileName()).absoluteFilePath();
        auto plugin = [&] {
            for (const PluginInfo& p : pm->plugins())
                if (p.id == id)
                    return p;
            return PluginInfo();
        };
        CHECK(plugin().loaded && !plugin().effects.isEmpty());
        SettingsDialog dlg(AppSettings::load(), w.findChild<ToolManager*>(), &w);
        dlg.showPage(SettingsDialog::Page::Plugins);
        QTreeWidget* tree = nullptr;
        for (QTreeWidget* t : dlg.findChildren<QTreeWidget*>())
            if (t->headerItem()->text(0) == QLatin1String("Complemento"))
                tree = t;
        CHECK(tree);
        auto item = [&]() -> QTreeWidgetItem* {
            for (int i = 0; tree && i < tree->topLevelItemCount(); ++i)
                if (tree->topLevelItem(i)->data(0, Qt::UserRole).toString() == id)
                    return tree->topLevelItem(i);
            return nullptr;
        };
        for (int round = 0; round < 6 && item(); ++round) {
            QTreeWidgetItem* it = item();
            it->setCheckState(0, it->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
            // El efecto, con el complemento activado (dos veces: queda como estaba).
            if (it->checkState(0) == Qt::Checked && it->childCount() > 0)
                it->child(0)->setCheckState(0, it->child(0)->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
            settle();
        }
        CHECK(item() && plugin().enabled && plugin().loaded);
        CHECK(item() && item()->checkState(0) == Qt::Checked);
        pm->setPathsForTesting({}, QString());
        pm->scan();
        settle();
    }
    testDiscordPresence();
    testTransformBox();
    testCallouts(outDir);
    testTheme();
    testHighContrast(outDir);

    // Acerca de: el logo se aclara (desenfoque animado), la firma enlaza a la web del autor y su
    // ola se mueve.
    {
        AboutDialog about(&w);
        about.show();
        settle();
        auto* blur = about.findChild<QGraphicsBlurEffect*>();
        const qreal startBlur = blur ? blur->blurRadius() : 0;
        CHECK(blur && startBlur > 0);
        CHECK(AboutDialog::credits().contains(QStringLiteral("https://www.qt.io/")));
        auto* wave = about.findChild<WaveLabel*>();
        CHECK(wave && wave->url() == QUrl(QStringLiteral("https://ssserch.com")) && wave->isVisible());
        if (wave) {
            const qreal before = wave->phase();
            QElapsedTimer clock;
            clock.start();
            while (clock.elapsed() < 200)
                QApplication::processEvents(QEventLoop::AllEvents, 20);
            CHECK(wave->phase() != before);
        }
        blur = about.findChild<QGraphicsBlurEffect*>();
        CHECK(!blur || blur->blurRadius() < startBlur);
        if (!outDir.isEmpty())
            about.grab().save(QDir(outDir).filePath(QStringLiteral("acerca.png")));
    }

    // Iconos de la interfaz (los PNG de paint.js): existen todos los de la tabla, los
    // desactivados son grises, los ajustes y efectos tienen el suyo y la mano tiene su versión
    // agarrando.
    {
        CHECK(Icons::missingNamedIcons().isEmpty());
        const QIcon layerNew = Icons::theme({"layer-new"});
        const QImage normal = layerNew.pixmap(QSize(16, 16)).toImage().convertToFormat(QImage::Format_ARGB32);
        const QImage disabled =
            layerNew.pixmap(QSize(16, 16), QIcon::Disabled).toImage().convertToFormat(QImage::Format_ARGB32);
        bool colored = false, gray = !disabled.isNull();
        for (int y = 0; y < normal.height(); ++y)
            for (int x = 0; x < normal.width(); ++x) {
                const QRgb n = normal.pixel(x, y), d = disabled.pixel(x, y);
                colored = colored || (qAlpha(n) > 200 && (qRed(n) != qGreen(n) || qGreen(n) != qBlue(n)));
                gray = gray && (qAlpha(d) == 0 || (qRed(d) == qGreen(d) && qGreen(d) == qBlue(d)));
            }
        CHECK(colored && gray);
        int builtIn = 0, withIcon = 0;
        for (const Effect* e : Effects::all()) {
            // Los de complementos y las funciones de PhotoCraft y BoltBait (con iconos del tema).
            if (!e->pluginName().isEmpty() || !e->origin().isEmpty())
                continue;
            ++builtIn;
            if (Icons::effectIcon(e->id(), {}).startsWith(QLatin1String("effect-")))
                ++withIcon;
        }
        CHECK(builtIn > 40 && withIcon >= builtIn - 1);
    }

    // Las vistas previas con el brillo del tablero de la transparencia del lienzo (1.3.1): la
    // miniatura de «Cambios no guardados» era blanca aunque el lienzo fuera oscuro.
    {
        const int before = Raster::checkerBrightness();
        Raster::setCheckerBrightness(60);
        QImage clear(64, 64, QImage::Format_ARGB32);
        clear.fill(Qt::transparent);
        TaskDialog dlg(QStringLiteral("t"), QIcon(), clear, QStringLiteral("t"));
        QPixmap shown;
        for (QLabel* label : dlg.findChildren<QLabel*>())
            if (!label->pixmap().isNull())
                shown = label->pixmap();
        const QImage thumb = shown.toImage();
        const QRgb light = Raster::checkerLight().rgb(), dark = Raster::checkerDark().rgb();
        const QRgb a = thumb.isNull() ? 0 : thumb.pixel(3, 3), b = thumb.isNull() ? 0 : thumb.pixel(9, 3);
        CHECK(!thumb.isNull() && qRed(light) == 60 && (a | 0xff000000) != 0xffffffff
              && ((a == light && b == dark) || (a == dark && b == light)));
        const QImage small = Raster::thumbnail(clear, QSize(32, 32));
        CHECK(small.pixel(1, 1) == light || small.pixel(1, 1) == dark);
        Raster::setCheckerBrightness(before);
        CHECK(!Icons::pdn(QStringLiteral("pan-grab")).isNull());
        CHECK(!Icons::handCursor(true).pixmap().isNull() && !Icons::handCursor(false).pixmap().isNull());
        const QIcon pressure = Icons::png(QStringLiteral("tool_config_strip_brush_enable_pressure_sensitivity_false"),
                                          QStringLiteral("tool_config_strip_brush_enable_pressure_sensitivity_true"));
        CHECK(pressure.pixmap(QSize(16, 16), QIcon::Normal, QIcon::Off).toImage()
              != pressure.pixmap(QSize(16, 16), QIcon::Normal, QIcon::On).toImage());
        // La ventana Herramientas lleva los iconos dibujados de Kaint; los cursores de la lupa y el
        // cuentagotas siguen siendo los PNG de paint.js.
        for (const QString& name : {QStringLiteral("rectangleselect"), QStringLiteral("zoom"), QStringLiteral("text"),
                                    QStringLiteral("shapes"), QStringLiteral("colorpicker")}) {
            const QImage drawn = Icons::tool(name, QIcon()).pixmap(QSize(24, 24)).toImage();
            CHECK(!drawn.isNull() && Icons::named(name).isNull());
        }
        if (auto* toolsPanel = w.findChild<ToolsPanel*>()) {
            const QList<QToolButton*> buttons = toolsPanel->findChildren<QToolButton*>();
            CHECK(!buttons.isEmpty()
                  && buttons.first()->icon().pixmap(QSize(22, 22)).toImage()
                         == Icons::tool(QStringLiteral("rectangleselect"), QIcon()).pixmap(QSize(22, 22)).toImage());
        }
        // La barra principal lleva los mismos PNG que los menús, salvo de Cortar a Anular la
        // selección, con iconos como los de Paint.NET 4: botones propios que hacen lo mismo que
        // las acciones del menú y se activan y desactivan con ellas.
        if (auto* mainBar = w.findChild<QToolBar*>(QStringLiteral("MainToolBar"))) {
            auto named = [](const QList<QAction*>& list, const QString& text) -> QAction* {
                for (QAction* a : list)
                    if (a->text().remove(QLatin1Char('&')) == text)
                        return a;
                return nullptr;
            };
            // Guardar: una acción propia de la barra (el modo móvil la esconde) con el mismo icono que
            // la del menú, que sigue a la del menú.
            QAction* save = findAction(&w, QStringLiteral("Guardar"));
            QAction* saveBar = named(mainBar->actions(), QStringLiteral("Guardar"));
            CHECK(save && saveBar && !mainBar->actions().contains(save)
                  && saveBar->icon().pixmap(QSize(16, 16)).toImage() == save->icon().pixmap(QSize(16, 16)).toImage()
                  && saveBar->isEnabled() == save->isEnabled());
            const QList<QAction*> menuActions = w.findChildren<QAction*>(Qt::FindDirectChildrenOnly);
            for (const QString& text : {QStringLiteral("Cortar"), QStringLiteral("Copiar"), QStringLiteral("Pegar"),
                                        QStringLiteral("Recortar según la selección"), QStringLiteral("Anular la selección")}) {
                QAction* menu = named(menuActions, text);
                QAction* bar = named(mainBar->actions(), text);
                CHECK(menu && bar && bar != menu && !mainBar->actions().contains(menu));
                if (!menu || !bar)
                    continue;
                CHECK(bar->isEnabled() == menu->isEnabled());
                CHECK(bar->icon().pixmap(QSize(16, 16)).toImage() != menu->icon().pixmap(QSize(16, 16)).toImage());
                const bool enabled = menu->isEnabled();
                menu->setEnabled(!enabled);
                CHECK(bar->isEnabled() == !enabled);
                menu->setEnabled(enabled);
            }
        }
    }

    // Paquetes de iconos de paint.js: un ZIP con asset-pack.json (dentro de una carpeta) cambia
    // el icono de un menú y el de una herramienta dibujada; los que no trae siguen siendo los de
    // Kaint. Se descartan las rutas que salen de la carpeta del paquete.
    {
        auto solid = [](const QColor& c) {
            QImage img(32, 32, QImage::Format_ARGB32);
            img.fill(c);
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            img.save(&buffer, "PNG");
            return bytes;
        };
        ZipWriter zip;
        zip.add(QStringLiteral("mi-paquete/asset-pack.json"),
                QByteArrayLiteral("{\"formatVersion\": 1, \"id\": \"test.pack\", \"name\": \"Paquete de prueba\", "
                                  "\"author\": \"Prueba\", \"version\": \"1.0.0\"}"));
        zip.add(QStringLiteral("mi-paquete/icons/menu_file_open_icon.png"), solid(QColor(255, 0, 0)));
        zip.add(QStringLiteral("mi-paquete/icons/text_tool_icon.png"), solid(QColor(0, 0, 255)));
        zip.add(QStringLiteral("mi-paquete/icons/../../fuera.png"), solid(Qt::green));
        QTemporaryDir packDir;
        const QString packFile = packDir.filePath(QStringLiteral("pack.zip"));
        {
            QFile f(packFile);
            CHECK(f.open(QIODevice::WriteOnly) && f.write(zip.finish()) > 0);
        }
        const QImage openBefore = Icons::named(QStringLiteral("document-open")).pixmap(QSize(16, 16)).toImage();
        const QImage saveBefore = Icons::named(QStringLiteral("document-save")).pixmap(QSize(16, 16)).toImage();
        const QIcon textIcon = Icons::tool(QStringLiteral("text"), QIcon());
        const QImage textBefore = textIcon.pixmap(QSize(16, 16)).toImage();
        QString error;
        const QString id = IconPacks::install(packFile, &error);
        CHECK(id == QStringLiteral("test.pack"));
        CHECK(!QFile::exists(IconPacks::root() + QStringLiteral("/fuera.png")));
        bool listed = false;
        for (const IconPacks::Pack& p : IconPacks::installed())
            listed = listed || (p.id == id && p.name == QStringLiteral("Paquete de prueba") && p.images == 2);
        CHECK(listed);
        IconPacks::activate(id);
        settle();
        CHECK(IconPacks::activeId() == id);
        const QImage openAfter = Icons::named(QStringLiteral("document-open")).pixmap(QSize(16, 16)).toImage();
        CHECK(openAfter != openBefore && openAfter.pixelColor(8, 8) == QColor(255, 0, 0));
        CHECK(Icons::named(QStringLiteral("document-save")).pixmap(QSize(16, 16)).toImage() == saveBefore);
        // El icono ya creado (el de la ventana Herramientas) cambia al volver a dibujarse.
        CHECK(textIcon.pixmap(QSize(16, 16)).toImage().pixelColor(8, 8) == QColor(0, 0, 255));
        IconPacks::activate(IconPacks::defaultId());
        CHECK(Icons::named(QStringLiteral("document-open")).pixmap(QSize(16, 16)).toImage() == openBefore);
        CHECK(textIcon.pixmap(QSize(16, 16)).toImage() == textBefore);
        CHECK(IconPacks::remove(id));
        CHECK(IconPacks::installed().size() == 1);
        // Un ZIP sin asset-pack.json no es un paquete.
        ZipWriter bad;
        bad.add(QStringLiteral("icons/menu_file_open_icon.png"), solid(Qt::red));
        {
            QFile f(packFile);
            CHECK(f.open(QIODevice::WriteOnly) && f.write(bad.finish()) > 0);
        }
        CHECK(IconPacks::install(packFile, &error).isEmpty() && !error.isEmpty());
    }

    // Cursores con el icono actual de cada herramienta (punto activo en la punta), la flecha de
    // girar que cambia con el ángulo, las paletas de muestra y la estrella de cambios sin guardar.
    {
        const QCursor pencil = Icons::toolCursor(QStringLiteral("pencil"));
        CHECK(pencil.shape() == Qt::BitmapCursor && !pencil.pixmap().isNull());
        CHECK(pencil.hotSpot().x() < pencil.pixmap().width() / 3 && pencil.hotSpot().y() > pencil.pixmap().height() * 2 / 3);
        const QCursor move = Icons::toolCursor(QStringLiteral("moveselectedpixels"));
        CHECK(move.hotSpot().x() * 6 < move.pixmap().width() && move.hotSpot().y() * 6 < move.pixmap().height());
        tools->select(ToolId::Paintbrush);
        settle();
        CHECK(canvas->viewport()->cursor().shape() == Qt::BitmapCursor);
        CHECK(Icons::rotateCursor(0).pixmap().toImage() != Icons::rotateCursor(M_PI / 2).pixmap().toImage());
        // Selección, degradado y línea: la flecha (punto activo en la punta) con el icono en
        // miniatura; el texto, la I; las formas, la forma elegida. Con la flecha de Kaint (la del
        // sistema se prueba más abajo con un tema de cursores de prueba).
        Icons::setSystemPointer(false);
        for (ToolId id : {ToolId::RectSelect, ToolId::LassoSelect, ToolId::EllipseSelect, ToolId::Gradient, ToolId::Line}) {
            tools->select(id);
            const QCursor c = tools->current()->cursor();
            CHECK(c.shape() == Qt::BitmapCursor && c.hotSpot() == QPoint(0, 0) && !c.pixmap().isNull());
        }
        CHECK(Icons::miniToolCursor(QStringLiteral("gradient")).pixmap().toImage()
              != Icons::miniToolCursor(QStringLiteral("linecurve")).pixmap().toImage());
        tools->select(ToolId::Text);
        const QCursor ibeam = tools->current()->cursor();
        CHECK(ibeam.shape() == Qt::BitmapCursor && ibeam.hotSpot().x() > 0 && ibeam.hotSpot().y() > ibeam.hotSpot().x());
        tools->select(ToolId::Shapes);
        const ShapeType oldShape = state->tools().shape;
        state->updateTools([](ToolSettings& s) { s.shape = ShapeType::Rectangle; });
        const QImage rectCursor = tools->current()->cursor().pixmap().toImage();
        state->updateTools([](ToolSettings& s) { s.shape = ShapeType::Heart; });
        CHECK(tools->current()->cursor().pixmap().toImage() != rectCursor);
        CHECK(canvas->viewport()->cursor().pixmap().toImage() == tools->current()->cursor().pixmap().toImage());
        state->updateTools([oldShape](ToolSettings& s) { s.shape = oldShape; });
        tools->select(ToolId::Paintbrush);
        CHECK(Palette::rainbowColors().size() == Palette::kColorCount && Palette::smallColors().size() == Palette::kColorCount);
        CHECK(Palette::smallColors().value(40) == QColor(Qt::white) && Palette::rainbowColors().value(0) != Palette::rainbowColors().value(1));
        QImage star(32, 32, QImage::Format_ARGB32_Premultiplied);
        star.fill(Qt::transparent);
        {
            QPainter p(&star);
            Icons::paintUnsavedStar(p, QRectF(0, 0, 32, 32));
        }
        CHECK(star.pixelColor(16, 3).red() > 200 && star.pixelColor(16, 3).blue() < 80 && star.pixelColor(16, 16) == QColor(Qt::white));
        Icons::setSystemPointer(true);
    }

    // Atajos de teclado editables: cambiar uno lo quita de la acción que lo usaba; restablecer
    // vuelve a los de fábrica, también al abrir Kaint otra vez (QSettings).
    {
        QAction* save = findAction(&w, QStringLiteral("Guardar"));
        QAction* open = findAction(&w, QStringLiteral("Abrir..."));
        CHECK(save && open);
        if (save && open) {
            QString saveId, openId;
            for (const Shortcuts::Entry& e : Shortcuts::entries()) {
                if (e.action == save)
                    saveId = e.id;
                if (e.action == open)
                    openId = e.id;
            }
            CHECK(!saveId.isEmpty() && !openId.isEmpty());
            const QKeySequence openKey = open->shortcut();
            CHECK(Shortcuts::assign(saveId, openKey) == open);
            CHECK(save->shortcut() == openKey && open->shortcut().isEmpty());
            CHECK(QSettings().contains(QStringLiteral("shortcuts/") + saveId));
            CHECK(!Shortcuts::isDefault(saveId) && !Shortcuts::isDefault(openId));
            Shortcuts::resetAll();
            CHECK(open->shortcut() == openKey && save->shortcut() == QKeySequence(QKeySequence::Save));
            CHECK(!QSettings().contains(QStringLiteral("shortcuts/") + saveId));
        }
    }

    // Reglas: según el tema (oscuras como las de paint.js con un tema oscuro, del color de la barra
    // con uno claro), y las ventanas flotantes no las tapan.
    {
        QAction* rulers = findAction(&w, QStringLiteral("Reglas"));
        CHECK(rulers);
        auto* workspace = w.findChild<Workspace*>();
        if (rulers && workspace) {
            rulers->setChecked(true);
            settle();
            for (FloatingPanel* p : workspace->panels())
                CHECK(!p->isVisible() || (p->x() >= Ruler::kThickness && p->y() >= Ruler::kThickness));
            const auto rulerWidgets = canvas->findChildren<Ruler*>();
            CHECK(!rulerWidgets.isEmpty());
            if (!rulerWidgets.isEmpty())
                CHECK((rulerWidgets.first()->grab().toImage().pixelColor(2, 2).lightness() < 60) == Theme::active().dark);
            FloatingPanel* toolsWindow = nullptr;
            for (FloatingPanel* p : workspace->panels())
                if (p->id() == QStringLiteral("tools"))
                    toolsWindow = p;
            const QPoint withRulers = toolsWindow ? toolsWindow->pos() : QPoint();
            rulers->setChecked(false);
            settle();
            CHECK(toolsWindow && toolsWindow->pos() == withRulers - QPoint(Ruler::kThickness, Ruler::kThickness));
        }
    }

    // Ventanas Herramientas y Capas (Personalización; todo desactivado de fábrica): maximizarlas a
    // todo el alto del área de trabajo, los colores debajo de las herramientas y ordenarlas.
    {
        auto* workspace = w.findChild<Workspace*>();
        FloatingPanel* tools = nullptr;
        FloatingPanel* layers = nullptr;
        for (FloatingPanel* p : workspace ? workspace->panels() : QList<FloatingPanel*>()) {
            if (p->id() == QLatin1String("tools"))
                tools = p;
            if (p->id() == QLatin1String("layers"))
                layers = p;
        }
        Customization* custom = Customization::instance();
        CHECK(tools && layers && !tools->isMaximizable() && !layers->isMaximizable() && !custom->toolsColors()
              && !custom->toolsUnlocked());
        if (tools && layers) {
            tools->show();
            layers->show();
            settle();
            const QSize toolsBefore = tools->size(), layersBefore = layers->size();
            custom->setToolsMaximize(true);
            custom->setLayersMaximize(true);
            CHECK(tools->isMaximizable() && layers->isMaximizable());
            tools->setMaximized(true);
            layers->setMaximized(true);
            settle();
            const int fullHeight = workspace->panelArea().height() - 16;
            CHECK(tools->isMaximized() && tools->height() == fullHeight && layers->height() == fullHeight);
            CHECK(tools->width() >= toolsBefore.width() && layers->width() == layersBefore.width());
            tools->setMaximized(false);
            layers->setMaximized(false);
            settle();
            CHECK(tools->size() == toolsBefore && layers->size() == layersBefore);
            custom->setToolsColors(true);
            settle();
            auto* swatches = tools->findChild<ColorSwatches*>();
            CHECK(swatches && swatches->isVisible() && tools->height() > toolsBefore.height());
            custom->setToolsColors(false);
            custom->setToolsMaximize(false);
            custom->setLayersMaximize(false);
            settle();
            CHECK(!tools->isMaximizable() && tools->size() == toolsBefore);
        }
        // Soltar una herramienta delante de otra: las que se ven cambian de sitio entre ellas.
        if (auto* manager = w.findChild<ToolManager*>()) {
            QList<int> defaults;
            for (Tool* t : manager->tools())
                defaults << int(t->id());
            const QList<int> visible = defaults.mid(0, 4);
            custom->moveTool(defaults, visible, visible.value(2), visible.value(0));
            CHECK(custom->toolOrder(defaults).mid(0, 4)
                  == QList<int>({visible.value(2), visible.value(0), visible.value(1), visible.value(3)}));
            custom->resetTools();
        }
    }

    // Modo móvil (desactivado de fábrica) con las ventanas ocultas en las esquinas: salen por su
    // lado, se esconden juntas y, al salir del modo, vuelven a donde estaban.
    if (auto* mobile = w.findChild<MobilePanels*>()) {
        auto* workspace = w.findChild<Workspace*>();
        FloatingPanel* tools = nullptr;
        FloatingPanel* layers = nullptr;
        for (FloatingPanel* p : workspace ? workspace->panels() : QList<FloatingPanel*>()) {
            if (p->id() == QLatin1String("tools"))
                tools = p;
            if (p->id() == QLatin1String("layers"))
                layers = p;
        }
        CHECK(!mobile->isActive() && tools && layers);
        if (tools && layers) {
            tools->show();
            settle();
            const QRect toolsBefore = tools->geometry();
            const bool layersShown = layers->isVisible();
            mobile->setActive(true);
            settle();
            CHECK(tools->isDocked() && !tools->isVisible() && !layers->isVisible());
            const QRect area = workspace->panelArea();
            mobile->setOpen(tools, true);
            mobile->setOpen(layers, true);
            settle();
            // Salen deslizándose desde su borde.
            CHECK(tools->isVisible() && (!Animations::enabled() || tools->x() < area.left()));
            waitMs(320);
            CHECK(tools->isVisible() && tools->x() == area.left());
            CHECK(layers->isVisible() && layers->geometry().right() == area.right());
            mobile->collapseAll();
            settle();
            waitMs(320);
            CHECK(!tools->isVisible() && !layers->isVisible());
            mobile->setActive(false);
            settle();
            CHECK(!tools->isDocked() && tools->isVisible() && tools->geometry() == toolsBefore
                  && layers->isVisible() == layersShown);
        }
    }

    // Kaint.APK en C++: las recientes guardan una copia con sus capas y su miniatura (solo si cambió),
    // y la pantalla de inicio tapa el editor; Atrás vuelve a ella.
    {
        QTemporaryDir data;
        const QByteArray oldData = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
        Document* current = canvas->document();
        AndroidRecents::remember(current);
        const QList<AndroidRecents::Entry> recents = AndroidRecents::list();
        CHECK(recents.size() == 1 && QFileInfo::exists(recents.value(0).file) && QFileInfo::exists(recents.value(0).thumb));
        AndroidRecents::remember(current);
        CHECK(AndroidRecents::list().size() == 1 && AndroidRecents::list().value(0).time == recents.value(0).time);
        w.showAndroidHome(false);
        waitMs(700);
        auto* home = w.findChild<AndroidHome*>();
        CHECK(home && home->isVisible() && home->geometry() == w.rect());
        if (home) {
            if (!outDir.isEmpty())
                home->grab().save(outDir + QStringLiteral("/android-home.png"));
            QAbstractButton* openButton = nullptr;
            for (QAbstractButton* b : home->findChildren<QAbstractButton*>())
                if (b->text() == QStringLiteral("Abrir"))
                    openButton = b;
            CHECK(openButton);
            if (openButton) {
                openButton->click();
                settle();
                CHECK(home->findChild<QAbstractButton*>(QStringLiteral("HomeImport")));
                if (!outDir.isEmpty()) {
                    waitMs(700);
                    home->grab().save(outDir + QStringLiteral("/android-home-open.png"));
                }
            }
            home->leave();
            waitMs(500);
            CHECK(!home->isVisible());
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Back, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Back, Qt::NoModifier);
            QApplication::sendEvent(canvas, &press);
            QApplication::sendEvent(canvas, &release);
            settle();
            CHECK(home->isVisible());
            waitMs(1100);
            // Mantener pulsada una reciente (aquí, su menú contextual): aparecen las papeleras.
            QAbstractButton* tile = nullptr;
            for (QAbstractButton* b : home->findChildren<QAbstractButton*>())
                if (b->objectName() == QLatin1String("HomeRecent") && b->text() == recents.value(0).name && b->isVisible())
                    tile = b;
            CHECK(tile);
            if (tile) {
                QContextMenuEvent menu(QContextMenuEvent::Mouse, tile->rect().center(), tile->mapToGlobal(tile->rect().center()));
                QApplication::sendEvent(tile, &menu);
                waitMs(450);
                const QList<QAbstractButton*> bins = home->findChildren<QAbstractButton*>(QStringLiteral("HomeRemove"));
                CHECK(!bins.isEmpty() && bins.first()->isVisible());
                if (!outDir.isEmpty())
                    home->grab().save(outDir + QStringLiteral("/android-home-remove.png"));
            }
            home->leave();
            waitMs(500);
            // El engranaje del modo móvil: «Volver al menú».
            QAction* back = w.findChild<QAction*>(QStringLiteral("backToMenu"));
            CHECK(back && back->isVisible());
            if (back) {
                back->trigger();
                settle();
                CHECK(home->isVisible());
                home->leave();
                waitMs(500);
            }
        }
        // El aviso de la beta (Kaint.App): con «No mostrar otra vez» no vuelve a salir.
        {
            QSettings().remove(QStringLiteral("android/betaNoticeHidden"));
            QPointer<QWidget> notice = AndroidHome::showBetaNotice(&w);
            CHECK(notice && notice->isVisible() && notice->geometry() == w.rect());
            waitMs(400);
            if (notice) {
                if (!outDir.isEmpty())
                    w.grab().save(outDir + QStringLiteral("/beta-notice.png"));
                auto* noAgain = notice->findChild<QCheckBox*>(QStringLiteral("BetaNoAgain"));
                auto* ok = notice->findChild<QPushButton*>(QStringLiteral("BetaOk"));
                CHECK(noAgain && ok);
                if (noAgain && ok) {
                    noAgain->setChecked(true);
                    ok->click();
                    waitMs(400);
                }
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            CHECK(!notice && QSettings().value(QStringLiteral("android/betaNoticeHidden")).toBool());
            CHECK(!AndroidHome::showBetaNotice(&w));
            QSettings().remove(QStringLiteral("android/betaNoticeHidden"));
        }
        // «Avanzado…» del pincel con la ventana: se queda abierta (y cabe en la pantalla) hasta otro clic.
        {
            AdvancedBrushButton advanced;
            advanced.setPopupStyle(0);
            advanced.show();
            advanced.click();
            settle();
            QWidget* popup = advanced.popupWindow();
            const QRect area = advanced.screen()->availableGeometry();
            CHECK(popup && popup->isVisible() && popup->height() <= area.height() && advanced.isChecked());
            advanced.click();
            settle();
            CHECK(popup && !popup->isVisible() && !advanced.isChecked());
        }
        // Una ventana más grande que la pantalla se encoge hasta caber y lo de dentro se desplaza (los
        // botones, fuera).
        {
            SmallScreen::install();
            QDialog big(&w);
            auto* layout = new QVBoxLayout(&big);
            auto* huge = new QWidget(&big);
            huge->setMinimumSize(2400, 2400);
            layout->addWidget(huge);
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok, &big);
            layout->addWidget(buttons);
            big.show();
            settle();
            waitMs(50);
            const QRect area = big.screen()->availableGeometry();
            CHECK(big.width() <= area.width() && big.height() <= area.height());
            auto* scroll = big.findChild<QScrollArea*>();
            CHECK(scroll && huge->parentWidget() && scroll->isAncestorOf(huge) && !scroll->isAncestorOf(buttons) && buttons->isVisible());
            big.close();
        }
        AndroidRecents::forget(recents.value(0).key);
        CHECK(AndroidRecents::list().isEmpty());
        if (oldData.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", oldData);
    }

    // Ventanas al estilo de Windows 10 (como paint.js) y con el borde que se elija: el contenido
    // se aparta del borde.
    {
        auto* workspace = w.findChild<Workspace*>();
        FloatingPanel* history = nullptr;
        for (FloatingPanel* p : workspace ? workspace->panels() : QList<FloatingPanel*>())
            if (p->id() == QStringLiteral("history"))
                history = p;
        CHECK(history);
        if (workspace && history) {
            CHECK(FloatingPanel::chromeStyle() == FloatingPanel::Style::Windows10);
            const int compactTop = [&] {
                workspace->setPanelChrome(FloatingPanel::Style::Compact, 1);
                return history->layout()->contentsMargins().top();
            }();
            workspace->setPanelChrome(FloatingPanel::Style::Windows10, 1);
            CHECK(history->layout()->contentsMargins().top() > compactTop);
            workspace->setPanelChrome(FloatingPanel::Style::Windows10, 9);
            CHECK(history->layout()->contentsMargins().left() + history->frameWidth() >= 9);
            workspace->setPanelChrome(FloatingPanel::Style::Windows10, 1);
            CHECK(history->layout()->contentsMargins().left() + history->frameWidth() == FloatingPanel::kBorder);
        }
    }

    // Zum: el recuadro que se arrastra va de borde a borde de píxel, como la selección
    // rectangular, y se acerca a ese rectángulo.
    {
        tools->select(ToolId::Zoom);
        canvas->setZoom(4.0);
        settle();
        auto send = [&](QEvent::Type type, const QPointF& img, Qt::MouseButton b, Qt::MouseButtons bs) {
            const QPointF v = canvas->imageToView(img);
            QMouseEvent e(type, v, canvas->viewport()->mapToGlobal(v), b, bs, Qt::NoModifier);
            QApplication::sendEvent(canvas->viewport(), &e);
        };
        send(QEvent::MouseButtonPress, QPointF(40.3, 30.2), Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, QPointF(50.2, 38.4), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseMove, QPointF(60.4, 45.6), Qt::NoButton, Qt::LeftButton);
        settle();
        auto* zoomTool = qobject_cast<ZoomTool*>(tools->current());
        CHECK(zoomTool && zoomTool->dragRect() == QRect(40, 30, 20, 16));
        if (!outDir.isEmpty())
            canvas->viewport()->grab().save(QDir(outDir).filePath(QStringLiteral("zum.png")));
        send(QEvent::MouseButtonRelease, QPointF(60.4, 45.6), Qt::LeftButton, Qt::NoButton);
        settle();
        const QPointF center = canvas->viewToImage(QPointF(canvas->viewport()->width() / 2.0, canvas->viewport()->height() / 2.0));
        CHECK(canvas->zoom() > 4.0 && QLineF(center, QPointF(50, 38)).length() < 1.0);
        // Justo el rectángulo, sin margen: ocupa toda la vista a lo ancho o a lo alto.
        const QPointF topLeft = canvas->imageToView(QPointF(40, 30));
        const QPointF bottomRight = canvas->imageToView(QPointF(60, 46));
        const QSize viewSize = canvas->viewport()->size();
        CHECK(std::abs((bottomRight.x() - topLeft.x()) - viewSize.width()) < 1.5
              || std::abs((bottomRight.y() - topLeft.y()) - viewSize.height()) < 1.5);
        CHECK(topLeft.x() > -1.5 && topLeft.y() > -1.5 && bottomRight.x() < viewSize.width() + 1.5
              && bottomRight.y() < viewSize.height() + 1.5);
        CHECK(zoomTool && zoomTool->dragRect().isEmpty());
        canvas->zoomToWindow();
        tools->select(ToolId::RectSelect);
        settle();
    }

    // Animaciones (Configuración > Animaciones), como las de paint.js: las capas que cambian de
    // sitio se deslizan, las ventanas flotantes y los menús aparecen con un fundido y, sin
    // animaciones, todo cambia al momento.
    {
        auto wait = [](int ms) {
            QElapsedTimer clock;
            clock.start();
            while (clock.elapsed() < ms)
                QApplication::processEvents(QEventLoop::AllEvents, 10);
        };
        auto animating = [](QObject* o) {
            for (QVariantAnimation* a : o->findChildren<QVariantAnimation*>())
                if (a->state() == QAbstractAnimation::Running)
                    return true;
            return false;
        };
        Animations::install();
        CHECK(Animations::enabled());
        auto* layersPanel = w.findChild<LayersPanel*>();
        FloatingPanel* history = nullptr;
        for (FloatingPanel* p : w.findChildren<FloatingPanel*>())
            if (p->id() == QLatin1String("history"))
                history = p;
        CHECK(layersPanel && history);
        if (layersPanel && history) {
            findAction(&w, QStringLiteral("Agregar nueva capa"))->trigger();
            settle();
            findAction(&w, QStringLiteral("Bajar capa"))->trigger();
            CHECK(animating(layersPanel));
            wait(Animations::kListMove + 120);
            CHECK(!animating(layersPanel));

            history->hide();
            history->showAnimated();
            auto* fade = qobject_cast<QGraphicsOpacityEffect*>(history->graphicsEffect());
            CHECK(fade && fade->opacity() < 0.5);
            wait(Animations::kPanelFade + 120);
            fade = qobject_cast<QGraphicsOpacityEffect*>(history->graphicsEffect());
            CHECK(!fade || fade->opacity() > 0.5);

            QMenu menu;
            menu.addAction(QStringLiteral("Uno"));
            menu.popup(w.mapToGlobal(QPoint(40, 40)));
            settle();
            CHECK(menu.graphicsEffect() && menu.graphicsEffect()->property("kaintFade").toBool());
            wait(Animations::kPopupFade + 120);
            CHECK(!menu.graphicsEffect());
            menu.close();

            Animations::setEnabled(false);
            findAction(&w, QStringLiteral("Subir capa"))->trigger();
            CHECK(!animating(layersPanel));
            history->hide();
            history->showAnimated();
            fade = qobject_cast<QGraphicsOpacityEffect*>(history->graphicsEffect());
            CHECK(!fade || fade->opacity() > 0.5);
            Animations::setEnabled(true);
            findAction(&w, QStringLiteral("Eliminar la capa"))->trigger();
            settle();
        }
    }

    // La animación de apertura de los diálogos con el marco de Kaint sale donde queda el diálogo:
    // QDialog se centra en su showEvent, después del filtro de la animación, que antes tomaba la
    // posición anterior (se veía un momento en otro sitio y luego el diálogo en el centro).
    {
        WindowFrame::setEnabled(true);
        Animations::setWindowAnimation(true, 250);
        QDialog dialog(&w);
        dialog.setWindowTitle(QStringLiteral("Prueba de apertura"));
        dialog.resize(320, 200);
        CHECK(WindowFrame::isDecorated(&dialog));
        dialog.show();
        QWidget* overlay = nullptr;
        QElapsedTimer clock;
        clock.start();
        while (!overlay && clock.elapsed() < 1000) {
            QApplication::processEvents(QEventLoop::AllEvents, 10);
            for (QWidget* top : QApplication::topLevelWidgets())
                if (top->property("kaintOpenOverlay").toBool() && top->isVisible())
                    overlay = top;
        }
        CHECK(overlay != nullptr);
        if (overlay)
            CHECK(overlay->geometry() == dialog.geometry());
        dialog.close();
        Animations::setWindowAnimation(false, 250);
        WindowFrame::setEnabled(false);
    }

    // La ventana de la sesión abierta desde Configuración (al hospedar o con su botón): Configuración,
    // que es modal, se cierra y la ventana de la sesión queda sobre la principal sin bloquearla, como
    // al abrirla desde los participantes de la barra de estado.
    if (auto* collab = w.findChild<CollabController*>()) {
        QAction* settingsAction = findAction(&w, QStringLiteral("Configuración..."));
        CHECK(settingsAction != nullptr);
        bool settingsSeen = false;
        QTimer::singleShot(300, &w, [collab, &settingsSeen] {
            settingsSeen = qobject_cast<SettingsDialog*>(QApplication::activeModalWidget()) != nullptr;
            collab->showSessionWindow();
        });
        // Por si no se cerrara: que la prueba no se quede esperando.
        QTimer::singleShot(4000, &w, [] {
            if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                modal->reject();
        });
        if (settingsAction)
            settingsAction->trigger();
        settle();
        CHECK(settingsSeen);
        CHECK(QApplication::activeModalWidget() == nullptr);
        Collab::SessionDialog* session = nullptr;
        for (QWidget* top : QApplication::topLevelWidgets())
            if (auto* d = qobject_cast<Collab::SessionDialog*>(top); d && d->isVisible())
                session = d;
        CHECK(session != nullptr);
        if (session) {
            CHECK(!session->isModal() && session->windowModality() == Qt::NonModal);
            CHECK(session->parentWidget() == &w);
            session->close();
            settle();
        }
    }

    // Impresión: la imagen se dibuja centrada en la página (aquí, en un PDF).
    {
        QTemporaryDir dir;
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(dir.filePath(QStringLiteral("hoja.pdf")));
        MainWindow::renderPrint(&printer, doc->flattened(), doc->dpi(), false);
        CHECK(QFileInfo(dir.filePath(QStringLiteral("hoja.pdf"))).size() > 1000);
        printer.setOutputFileName(dir.filePath(QStringLiteral("real.pdf")));
        MainWindow::renderPrint(&printer, doc->flattened(), doc->dpi(), true);
        CHECK(QFileInfo(dir.filePath(QStringLiteral("real.pdf"))).size() > 1000);
        // "Configurar página" ya no está en Archivo (el diálogo de Windows se cerraba de golpe).
        CHECK(!findAction(&w, QStringLiteral("Configurar página...")));
        CHECK(findAction(&w, QStringLiteral("Animación...")));
    }
    {
        ImageIO::SaveOptions o;
        SaveConfigDialog ico(doc->flattened(), QStringLiteral("icono.ico"), o, &w);
        CHECK(ico.options().icoSizes == o.icoSizes);
        o.loops = 2;
        o.frameDelay = 250;
        const QList<Gif::Frame> frames{Gif::Frame{doc->flattened(), 0}, Gif::Frame{doc->flattened(), 40}};
        SaveConfigDialog gif(doc->flattened(), QStringLiteral("anim.gif"), o, &w, frames);
        const ImageIO::SaveOptions back = gif.options();
        CHECK(back.animation && back.loops == 2 && back.frameDelay == 250);
        CHECK(!back.gifStack && !back.gifGlobalPalette && back.gifEffects == Gif::Effects());

        // GIF con varias imágenes abiertas: los fotogramas pueden ser las capas o las imágenes. Con
        // una sola capa y las capas elegidas no hay animación posible (y no se recuerda "sin
        // animación" para la próxima vez).
        const QList<SaveConfigDialog::ImageSource> sources{{QStringLiteral("a"), doc->flattened(), 0},
                                                            {QStringLiteral("b"), doc->flattened(), 70}};
        SaveConfigDialog fromImages(doc->flattened(), QStringLiteral("anim.gif"), ImageIO::SaveOptions(), &w,
                                    {Gif::Frame{doc->flattened(), 0}}, sources);
        bool frameSource = false;
        for (const QComboBox* c : fromImages.findChildren<QComboBox*>())
            frameSource = frameSource || (c->count() == 2 && c->itemData(1).toInt() == 1);
        CHECK(frameSource);
        CHECK(fromImages.animationFrames().isEmpty() && fromImages.options().animation);

        // Vista previa del GIF: el botón la reproduce con sus duraciones.
        QImage dot(60, 40, kLayerFormat);
        dot.fill(kTransparent);
        QList<Gif::Frame> moving;
        for (int i = 0; i < 3; ++i) {
            QImage f = dot.copy();
            f.setPixel(10 + 20 * i, 20, qRgba(255, 0, 0, 255));
            moving << Gif::Frame{f, 40};
        }
        SaveConfigDialog player(moving.first().image, QStringLiteral("anim.gif"), ImageIO::SaveOptions(), &w, moving);
        player.show();
        auto frameText = [&player] {
            for (QLabel* l : player.findChildren<QLabel*>())
                if (l->text().startsWith(QStringLiteral("Fotograma")))
                    return l->text();
            return QString();
        };
        QElapsedTimer t;
        t.start();
        while (frameText().isEmpty() && t.elapsed() < 5000)
            QApplication::processEvents(QEventLoop::AllEvents, 20);
        CHECK(frameText() == QStringLiteral("Fotograma 1 de 3"));
        auto* play = player.findChild<QToolButton*>();
        CHECK(play && play->isEnabled());
        if (play)
            play->click();
        t.restart();
        while (frameText() == QStringLiteral("Fotograma 1 de 3") && t.elapsed() < 2000)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
        CHECK(frameText() != QStringLiteral("Fotograma 1 de 3"));
        if (!outDir.isEmpty())
            player.grab().save(QDir(outDir).filePath(QStringLiteral("gif-reproducir.png")));

        // Configuración avanzada: omitir el segundo fotograma y copiar el primero.
        QPushButton* advanced = nullptr;
        for (QPushButton* b : player.findChildren<QPushButton*>())
            if (b->text().startsWith(QStringLiteral("Configuración avanzada")))
                advanced = b;
        CHECK(advanced && advanced->isEnabled());
        QTimer::singleShot(300, [&outDir] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            CHECK(dlg);
            if (!dlg)
                return;
            QList<QPushButton*> skips, copies;
            for (QPushButton* b : dlg->findChildren<QPushButton*>()) {
                if (b->text() == QStringLiteral("Omitir"))
                    skips << b;
                else if (b->text() == QStringLiteral("Copiar"))
                    copies << b;
            }
            CHECK(skips.size() == 3 && copies.size() == 3);
            // También aquí, la vista previa con su botón de reproducir.
            auto* livePreview = dlg->findChild<EncodedPreview*>();
            CHECK(livePreview && livePreview->findChild<QToolButton*>());
            if (skips.size() == 3)
                skips[1]->click();
            settle();
            for (QPushButton* b : dlg->findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Copiar")) {
                    b->click();
                    break;
                }
            settle();
            if (!outDir.isEmpty())
                dlg->grab().save(QDir(outDir).filePath(QStringLiteral("gif-avanzada.png")));
            dlg->accept();
        });
        if (advanced)
            advanced->click();
        settle();
        CHECK(player.animationFrames().size() == 3);
        player.close();

        // "Mostrar capas ocultas": sus fotogramas entran en el GIF. Con el ojo cerrado en la
        // configuración avanzada, ese fotograma no va; tras editar con las ocultas a la vista ya
        // no se pueden quitar hasta volver a abrir el diálogo.
        QList<Gif::Frame> layered = moving;
        layered[1].hidden = true;
        SaveConfigDialog hidden(layered.first().image, QStringLiteral("anim.gif"), ImageIO::SaveOptions(), &w, layered);
        QPushButton* showHidden = nullptr;
        for (QPushButton* b : hidden.findChildren<QPushButton*>())
            if (b->text() == QStringLiteral("Mostrar capas ocultas"))
                showHidden = b;
        CHECK(showHidden && showHidden->isEnabled() && hidden.animationFrames().size() == 2);
        if (showHidden) {
            showHidden->click();
            CHECK(showHidden->text() == QStringLiteral("Ocultar las capas ocultas") && hidden.animationFrames().size() == 3
                  && hidden.options().gifHiddenLayers);
            showHidden->click();
            CHECK(hidden.animationFrames().size() == 2);
            showHidden->click();
        }
        QPushButton* hiddenAdvanced = nullptr;
        for (QPushButton* b : hidden.findChildren<QPushButton*>())
            if (b->text().startsWith(QStringLiteral("Configuración avanzada")))
                hiddenAdvanced = b;
        QTimer::singleShot(300, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            CHECK(dlg);
            if (!dlg)
                return;
            const QList<QToolButton*> eyes = dlg->findChildren<QToolButton*>(QStringLiteral("frameEye"));
            CHECK(eyes.size() == 3);
            if (!eyes.isEmpty())
                eyes.first()->click();
            settle();
            dlg->accept();
        });
        if (hiddenAdvanced)
            hiddenAdvanced->click();
        settle();
        CHECK(hidden.animationFrames().size() == 2);
        CHECK(showHidden && !showHidden->isEnabled());
        // "Predeterminado" lo reinicia todo, como cerrar y volver a abrir (sin cerrar la ventana).
        QPushButton* restart = nullptr;
        for (QPushButton* b : hidden.findChildren<QPushButton*>()) {
            CHECK(b->text() != QStringLiteral("Reiniciar"));
            if (b->text() == QStringLiteral("Predeterminado"))
                restart = b;
        }
        CHECK(restart);
        if (restart)
            restart->click();
        CHECK(showHidden && showHidden->isEnabled() && showHidden->text() == QStringLiteral("Mostrar capas ocultas"));
        CHECK(hidden.animationFrames().size() == 2 && !hidden.options().gifHiddenLayers);
        // En las cajas numéricas solo va el número (la unidad, al lado).
        for (QSpinBox* box : hidden.findChildren<QSpinBox*>())
            CHECK(box->suffix().isEmpty() && box->prefix().isEmpty() && box->specialValueText().isEmpty());
    }

    // El color propio del fondo del lienzo va por tema: el que había antes (uno solo) pasa al
    // claro o al oscuro según su brillo, y el tema claro ya no se queda con un fondo oscuro.
    {
        QSettings s;
        // Como en una configuración de antes de separarlos (otros bloques ya guardaron los nuevos).
        s.remove(QStringLiteral("settings/canvasBorderDark"));
        s.remove(QStringLiteral("settings/canvasBorderLight"));
        s.setValue(QStringLiteral("settings/canvasBorder"), QColor(0x2c, 0x2c, 0x2c));
        AppSettings migrated = AppSettings::load();
        CHECK(migrated.canvasBorderDark == QColor(0x2c, 0x2c, 0x2c) && !migrated.canvasBorderLight.isValid());
        migrated.save();
        CHECK(!s.contains(QStringLiteral("settings/canvasBorder")));
        const AppSettings back = AppSettings::load();
        CHECK(back.canvasBorderDark == QColor(0x2c, 0x2c, 0x2c) && !back.canvasBorderLight.isValid());
        s.remove(QStringLiteral("settings/canvasBorderDark"));
        s.remove(QStringLiteral("settings/canvasBorderLight"));
    }

    // La posición del icono y el nombre en la barra de título va por tema: Aero Lite, en el centro; los
    // demás, a la izquierda, o la única que se guardaba hasta la 1.3.1 si era otra.
    {
        QSettings s;
        const QVariant alignment = s.value(QStringLiteral("settings/titleAlignment"));
        const QVariant positions = s.value(QStringLiteral("settings/titlePositions"));
        s.remove(QStringLiteral("settings/titleAlignment"));
        s.remove(QStringLiteral("settings/titlePositions"));
        AppSettings a = AppSettings::load();
        const AppSettings before = a;
        a.colorScheme = int(Theme::Scheme::Windows8);
        a.win8AeroLite = false;
        CHECK(a.titlePosition() == 0);
        a.win8AeroLite = true;
        CHECK(a.titlePosition() == 1);
        // (Aero Lite marcado no cuenta con un tema que no es de Windows 8.)
        a.colorScheme = int(Theme::Scheme::Light);
        CHECK(a.titlePosition() == 0);
        a.setTitlePosition(2);
        a.colorScheme = int(Theme::Scheme::Windows8);
        CHECK(a.titlePosition() == 1);
        a.setTitlePosition(0);
        a.save();
        AppSettings back = AppSettings::load();
        CHECK(back.titlePosition() == 0);
        back.win8AeroLite = false;
        back.titleAlignment = 1;
        CHECK(back.titlePosition() == 1);
        back.colorScheme = int(Theme::Scheme::Light);
        CHECK(back.titlePosition() == 2);
        before.save();
        for (const auto& [key, value] : {std::pair{QStringLiteral("settings/titleAlignment"), alignment},
                                         std::pair{QStringLiteral("settings/titlePositions"), positions}}) {
            if (value.isValid())
                s.setValue(key, value);
            else
                s.remove(key);
        }
    }

    // La ventana de guardar: de fábrica, la del sistema. Lo que se guardaba hasta la 1.3.1 sin haberlo
    // elegido pasa a ella una sola vez (quien usaba la de Kaint la conserva) y lo elegido después se
    // respeta. Y qué hace el título centrado cuando llegan las miniaturas.
    {
        QSettings s;
        const AppSettings before = AppSettings::load();
        const auto old = [&](bool system, bool own) {
            s.setValue(QStringLiteral("settings/systemFileDialogs"), system);
            s.setValue(QStringLiteral("settings/ownSaveDialog"), own);
            s.remove(QStringLiteral("settings/saveDialog132"));
            return AppSettings::load();
        };
        CHECK(AppSettings().systemFileDialogs && !AppSettings().ownSaveDialog && AppSettings().titleOverlap == 0);
        AppSettings a = old(false, false);
        CHECK(a.systemFileDialogs && !a.ownSaveDialog);
        a = old(false, true);
        CHECK(a.systemFileDialogs && a.ownSaveDialog);
        a.systemFileDialogs = false;
        a.ownSaveDialog = false;
        a.titleOverlap = 2;
        a.save();
        a = AppSettings::load();
        CHECK(!a.systemFileDialogs && !a.ownSaveDialog && a.titleOverlap == 2);
        s.setValue(QStringLiteral("settings/titleOverlap"), 9);
        CHECK(AppSettings::load().titleOverlap == 2);
        before.save();
    }

    // Los botones del historial: al principio, solo hacia delante; al final, solo hacia atrás.
    if (auto* start = w.findChild<QToolButton*>(QStringLiteral("HistoryToStart"))) {
        auto* end = w.findChild<QToolButton*>(QStringLiteral("HistoryToEnd"));
        CHECK(end != nullptr);
        Document* d = canvas->document();
        QUndoStack* stack = d->undoStack();
        const int index = stack->index();
        for (const QString& name : {QStringLiteral("uno"), QStringLiteral("dos")})
            stack->push(new InsertLayerCommand(d, d->layerCount(), std::make_shared<Layer>(name, d->size()), name));
        settle();
        CHECK(start->isEnabled() && !end->isEnabled());
        stack->undo();
        settle();
        CHECK(start->isEnabled() && end->isEnabled());
        start->click();
        settle();
        CHECK(stack->index() == 0 && !start->isEnabled() && end->isEnabled());
        end->click();
        settle();
        CHECK(stack->index() == stack->count() && start->isEnabled() && !end->isEnabled());
        stack->setIndex(index);
        settle();
    } else {
        CHECK(!"los botones del historial");
    }

    // La barra de título de Kaint ahora es una casilla (por defecto en Linux sí y en Windows no):
    // los botones -1 de antes («Los del escritorio») pasan a la casilla desactivada con los botones
    // de su recreación de Windows, y lo elegido se guarda tal cual.
    {
        QSettings s;
        const QVariant buttons = s.value(QStringLiteral("settings/titleButtons"));
        const QVariant custom = s.value(QStringLiteral("settings/customWindowFrame"));
        const QVariant version = s.value(QStringLiteral("settings/windowsVersion"));
        s.remove(QStringLiteral("settings/customWindowFrame"));
        s.remove(QStringLiteral("settings/titleButtons"));
#ifdef Q_OS_WIN
        CHECK(!AppSettings::load().customFrame);
#else
        CHECK(AppSettings::load().customFrame);
#endif
        s.setValue(QStringLiteral("settings/titleButtons"), -1);
        s.setValue(QStringLiteral("settings/windowsVersion"), 11);
        AppSettings old = AppSettings::load();
        // (Los de antes pasan a los automáticos: con Windows 11, los de Windows 11.)
        CHECK(!old.customFrame && old.titleButtons == 6);
        // Los «Windows 10» de antes hacían de automáticos: pasan a serlo una vez; después, se
        // respetan (con el tema Windows 7 se pueden elegir los de Windows 10).
        s.setValue(QStringLiteral("settings/titleButtons"), 0);
        s.remove(QStringLiteral("settings/titleButtonsAuto"));
        CHECK(AppSettings::load().titleButtons == 6);
        s.setValue(QStringLiteral("settings/titleButtonsAuto"), true);
        CHECK(AppSettings::load().titleButtons == 0);
        s.setValue(QStringLiteral("settings/titleButtons"), -1);
        old.customFrame = true;
        old.titleButtons = 2;
        old.save();
        const AppSettings back = AppSettings::load();
        CHECK(back.customFrame && back.titleButtons == 2 && s.value(QStringLiteral("settings/customWindowFrame")).toBool());
        for (const auto& [key, value] : {std::pair{QStringLiteral("settings/titleButtons"), buttons},
                                         std::pair{QStringLiteral("settings/customWindowFrame"), custom},
                                         std::pair{QStringLiteral("settings/windowsVersion"), version}}) {
            if (value.isValid())
                s.setValue(key, value);
            else
                s.remove(key);
        }
    }

    // Reconstruir el menú Efectos y luego deshabilitar la ventana no debe tocar acciones ya
    // borradas.
    {
        emit PluginManager::instance()->changed();
        settle();
        emit PluginManager::instance()->changed();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        w.setEnabled(false);
        w.setEnabled(true);
        CHECK(findAction(&w, QStringLiteral("Desenfoque gaussiano...")));
    }

    // Diálogos de decisión de Paint.NET 5: pegar una imagen mayor que el lienzo ("Ampliar
    // lienzo") y cerrar con cambios ("Cancelar" no cierra).
    {
        auto choose = [&outDir](const QString& shot, int choice) {
            QTimer::singleShot(300, [=] {
                auto* d = qobject_cast<TaskDialog*>(QApplication::activeModalWidget());
                CHECK(d);
                if (!d)
                    return;
                if (!outDir.isEmpty())
                    d->grab().save(QDir(outDir).filePath(shot));
                if (auto* b = d->findChild<QAbstractButton*>(QStringLiteral("choice%1").arg(choice)))
                    b->click();
            });
        };
        const QSize before = doc->size();
        QImage big(before.width() + 200, before.height() + 100, QImage::Format_ARGB32);
        big.fill(QColor(30, 160, 90));
        QApplication::clipboard()->setImage(big);
        choose(QStringLiteral("pegar.png"), 0);
        findAction(&w, QStringLiteral("Pegar"))->trigger();
        settle();
        CHECK(doc->size() == big.size());
        CHECK(tools->current()->id() == ToolId::MoveSelected);
        tools->select(ToolId::RectSelect);
        settle();
        CHECK(doc->isModified());
        choose(QStringLiteral("cambios.png"), 2);
        CHECK(!w.close());
        CHECK(w.isVisible());
    }

    // Pegar una imagen de otro programa con transparencia alrededor: se pega con la forma de lo que
    // tiene píxeles y mezclada con lo de debajo (lo transparente ya no deja un hueco), con
    // cualquier valor de «reemplazar píxeles»; al arrastrar con Mover píxeles solo queda el icono de
    // mover; Cortar necesita una selección; el portapapeles lleva también un PNG.
    {
        auto* strip = w.findChild<QTabBar*>(QStringLiteral("ImageStrip"));
        const int first = strip ? strip->currentIndex() : -1;
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        QImage glass(120, 120, QImage::Format_ARGB32);
        glass.fill(Qt::transparent);
        for (int y = 0; y < 120; ++y)
            for (int x = 60; x < 120; ++x)
                glass.setPixelColor(x, y, QColor(200, 30, 30));
        const ToolPreferences prefs = state->preferences();
        CHECK(prefs.replacePixels && prefs.hideBoxWhileDragging && state->tools().moveInterpolation == Resample::Interpolation::Bicubic);
        for (bool replace : {true, false}) {
            ToolPreferences p = prefs;
            p.replacePixels = replace;
            state->setPreferences(p);
            d->activeLayer()->image.fill(Qt::black);
            d->notifyPixelsChanged(d->activeLayer(), d->rect());
            QApplication::clipboard()->setImage(glass);
            findAction(&w, QStringLiteral("Pegar"))->trigger();
            settle();
            // La selección es la mitad roja (la de la izquierda, transparente, no).
            const QPoint at = d->selection().bounds().topLeft();
            const QImage& layer = d->activeLayer()->image;
            CHECK(d->selection().bounds().size() == QSize(60, 120));
            CHECK(QColor::fromRgba(layer.pixel(at + QPoint(30, 60))) == QColor(200, 30, 30));
            CHECK(layer.pixel(at + QPoint(-20, 60)) == qRgb(0, 0, 0));
            // Moverlo: lo rojo en el sitio nuevo, lo de debajo intacto alrededor y en el de antes.
            drag(canvas, {QPointF(at + QPoint(30, 30)), QPointF(at + QPoint(230, 30))});
            const QImage& after = d->activeLayer()->image;
            CHECK(QColor::fromRgba(after.pixel(at + QPoint(230, 60))) == QColor(200, 30, 30));
            CHECK(after.pixel(at + QPoint(180, 60)) == qRgb(0, 0, 0));
            CHECK(after.pixel(at + QPoint(30, 60)) == qRgb(0, 0, 0));
            tools->select(ToolId::RectSelect);
            findAction(&w, QStringLiteral("Anular la selección"))->trigger();
            settle();
        }
        state->setPreferences(prefs);

        // Arrastrar con Mover píxeles oculta el contorno y los tiradores hasta soltar.
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(100, 100), QPointF(160, 150), QPointF(200, 180)});
        tools->select(ToolId::MoveSelected);
        auto send = [canvas](QEvent::Type type, const QPointF& img, Qt::MouseButtons buttons) {
            const QPointF v = canvas->imageToView(img);
            QMouseEvent e(type, v, canvas->viewport()->mapToGlobal(v), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          buttons, Qt::NoModifier);
            QApplication::sendEvent(canvas->viewport(), &e);
        };
        CHECK(!tools->current()->hidesSelectionOutline());
        send(QEvent::MouseButtonPress, QPointF(125, 120), Qt::LeftButton);
        send(QEvent::MouseMove, QPointF(170, 150), Qt::LeftButton);
        CHECK(tools->current()->hidesSelectionOutline());
        if (!outDir.isEmpty())
            w.grab().save(QDir(outDir).filePath(QStringLiteral("mover-arrastrando.png")));
        send(QEvent::MouseButtonRelease, QPointF(170, 150), Qt::NoButton);
        settle();
        CHECK(!tools->current()->hidesSelectionOutline());
        ToolPreferences show = prefs;
        show.hideBoxWhileDragging = false;
        state->setPreferences(show);
        send(QEvent::MouseButtonPress, QPointF(185, 155), Qt::LeftButton);
        send(QEvent::MouseMove, QPointF(190, 155), Qt::LeftButton);
        CHECK(!tools->current()->hidesSelectionOutline());
        send(QEvent::MouseButtonRelease, QPointF(165, 150), Qt::NoButton);
        settle();
        state->setPreferences(prefs);

        // Cortar solo con algo seleccionado; al copiar, también va un PNG con la transparencia.
        tools->select(ToolId::RectSelect);
        QAction* cutAct = findAction(&w, QStringLiteral("Cortar"));
        CHECK(cutAct && cutAct->isEnabled());
        findAction(&w, QStringLiteral("Copiar"))->trigger();
        const QMimeData* copied = QApplication::clipboard()->mimeData();
        // (hasImage() solo en Windows y macOS: en Linux va solo el PNG, que lee imageFromMimeData.)
        CHECK(copied && copied->hasFormat(QStringLiteral("image/png")) && !ImageIO::imageFromMimeData(copied).isNull());
        if (copied)
            CHECK(QImage::fromData(copied->data(QStringLiteral("image/png")), "PNG").hasAlphaChannel());
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        settle();
        CHECK(cutAct && !cutAct->isEnabled());

        // Cerrar varias imágenes sin guardar: una sola pregunta con sus miniaturas, y "No guardar"
        // las descarta todas a la vez.
        w.newDefaultDocument();
        settle();
        tools->select(ToolId::Pencil);
        drag(canvas, {QPointF(20, 20), QPointF(80, 60)});
        CHECK(d->isModified() && canvas->document()->isModified());
        const int before = strip ? strip->count() : 0;
        // El punto de "sin guardar" va en la esquina de la pestaña (no en la miniatura).
        CHECK(strip && strip->tabData(strip->currentIndex()).toBool());
        int thumbnails = -1;
        QTimer::singleShot(300, [&thumbnails, &outDir] {
            auto* ask = qobject_cast<TaskDialog*>(QApplication::activeModalWidget());
            CHECK(ask);
            if (!ask)
                return;
            if (auto* list = ask->findChild<QListWidget*>())
                thumbnails = list->count();
            if (!outDir.isEmpty())
                ask->grab().save(QDir(outDir).filePath(QStringLiteral("cambios-varias.png")));
            if (auto* b = ask->findChild<QAbstractButton*>(QStringLiteral("choice1")))
                b->click();
        });
        if (strip)
            strip->setCurrentIndex(first);
        settle();
        findAction(&w, QStringLiteral("Cerrar todas menos esta"))->trigger();
        settle();
        CHECK(thumbnails == 2);
        CHECK(strip && strip->count() == before - 2 && canvas->document() == doc);
    }

    // El campo hexadecimal de Colores no vuelve a poner su texto al perder el foco si no se
    // escribió en él (antes, tras copiar el código, un clic en el lienzo devolvía el color viejo).
    {
        auto* colors = w.findChild<ColorsPanel*>();
        QLineEdit* hex = nullptr;
        const QString code = state->primary().name().mid(1).toUpper();
        for (QLineEdit* e : colors ? colors->findChildren<QLineEdit*>() : QList<QLineEdit*>())
            if (e->text() == code)
                hex = e;
        CHECK(hex);
        if (hex) {
            const QColor keep = state->primary();
            hex->setFocus();
            settle();
            state->setPrimary(QColor(10, 200, 30));
            CHECK(hex->text() == QStringLiteral("0AC81E"));
            canvas->setFocus();
            settle();
            CHECK(state->primary() == QColor(10, 200, 30));
            state->setPrimary(keep);
        }
    }

    // Deslizadores como en Paint.NET: un clic en la barra lejos del tirador avanza un paso (una
    // décima parte) hacia el puntero y varios clics llegan hasta él; manteniendo pulsado sigue a
    // pasos hasta llegar; cerca del tirador va directo al puntero; arrastrando, lo sigue. Mientras
    // se pulsa cambia de color.
    {
        QSlider slider(Qt::Horizontal);
        slider.setRange(0, 100);
        slider.setValue(50);
        slider.resize(220, 24);
        slider.show();
        settle();
        auto send = [&slider](QEvent::Type type, int x, Qt::MouseButtons buttons) {
            const QPointF pos(x, slider.height() / 2);
            QMouseEvent e(type, pos, slider.mapToGlobal(pos), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons,
                          Qt::NoModifier);
            QApplication::sendEvent(&slider, &e);
        };
        auto click = [&send](int x) {
            send(QEvent::MouseButtonPress, x, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, x, Qt::NoButton);
        };
        auto wait = [](int ms) {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < ms)
                QApplication::processEvents(QEventLoop::AllEvents, 10);
        };
        send(QEvent::MouseButtonPress, 205, Qt::LeftButton);
        CHECK(slider.property("kaintPressed").toBool() && slider.value() == 60);
        send(QEvent::MouseButtonRelease, 205, Qt::NoButton);
        CHECK(!slider.property("kaintPressed").toBool());
        wait(700);
        CHECK(slider.value() == 60);
        for (int i = 0; i < 6; ++i)
            click(205);
        const int end = slider.value();
        CHECK(end > 90);
        click(205);
        CHECK(slider.value() == end);
        // Manteniendo pulsado, a pasos hasta el puntero.
        slider.setValue(0);
        send(QEvent::MouseButtonPress, 205, Qt::LeftButton);
        CHECK(slider.value() == 10);
        wait(1300);
        CHECK(slider.value() == end);
        send(QEvent::MouseButtonRelease, 205, Qt::NoButton);
        // Cerca del tirador, directo al puntero.
        slider.setValue(50);
        click(125);
        CHECK(slider.value() > 50 && slider.value() < 60);
        // Pulsado y moviendo, sigue al puntero.
        slider.setValue(50);
        send(QEvent::MouseButtonPress, 30, Qt::LeftButton);
        send(QEvent::MouseMove, 35, Qt::LeftButton);
        CHECK(slider.isSliderDown() && slider.value() < 20);
        send(QEvent::MouseMove, 110, Qt::LeftButton);
        CHECK(std::abs(slider.value() - 50) <= 3);
        send(QEvent::MouseButtonRelease, 110, Qt::NoButton);
        CHECK(!slider.isSliderDown() && !slider.property("kaintPressed").toBool() && std::abs(slider.value() - 50) <= 3);
    }

    // Las listas de tamaños (pincel, letra) se ven enteras.
    for (QComboBox* c : w.findChildren<QComboBox*>())
        if (c->isEditable() && c->findText(QStringLiteral("288")) >= 0)
            CHECK(c->maxVisibleItems() >= c->count());


    // Colores: solo cambia de tamaño manteniendo la proporción, y "Más"/"Menos" conservan la
    // escala (antes, al ampliarla, "Más" la volvía pequeña).
    {
        auto* colors = w.findChild<ColorsPanel*>();
        auto* panel = colors ? qobject_cast<FloatingPanel*>(colors->parentWidget()) : nullptr;
        CHECK(colors && panel);
        if (colors && panel) {
            const QSize base = colors->sizeHint();
            const QSize wide = colors->fitSize(QSize(base.width() * 3 / 2, base.height()), Qt::Horizontal);
            CHECK(std::abs(double(wide.height()) / wide.width() - double(base.height()) / base.width()) < 0.02);
            panel->resize(colors->sizeForScale(1.4) + (panel->size() - colors->size()));
            settle();
            const QSize compact = panel->size();
            CHECK(std::abs(colors->scale() - 1.4) < 0.05);
            auto* more = colors->findChild<QPushButton*>();
            CHECK(more && more->isCheckable());
            if (more) {
                more->click();
                settle();
                CHECK(colors->isExpanded() && std::abs(colors->scale() - 1.4) < 0.05);
                CHECK(panel->width() > compact.width());
                more->click();
                settle();
                CHECK(!colors->isExpanded() && std::abs(panel->width() - compact.width()) <= 2
                      && std::abs(panel->height() - compact.height()) <= 2);
            }
            panel->resize(colors->sizeForScale(1.0) + (panel->size() - colors->size()));
            settle();
            // Aplicar un ajuste visual (el tipo de cursor, por ejemplo) vuelve a poner el marco de las
            // ventanas y el tema: Colores no puede crecer cada vez (ampliada o no).
            auto* workspace = w.findChild<Workspace*>();
            // Más pequeña que la de fábrica (como la deja quien la encoge).
            panel->resize(colors->sizeForScale(0.876) + (panel->size() - colors->size()));
            settle();
            for (bool expanded : {false, true}) {
                if (more && more->isChecked() != expanded) {
                    more->click();
                    settle();
                }
                const QSize before = panel->size();
                for (int i = 0; i < 4 && workspace; ++i) {
                    workspace->setPanelChrome(FloatingPanel::chromeStyle(), FloatingPanel::chromeBorder());
                    Theme::apply(Theme::current());
                    settle();
                }
                if (panel->size() != before)
                    std::fprintf(stderr, "  Colores pasó de %dx%d a %dx%d\n", before.width(), before.height(), panel->width(),
                                 panel->height());
                CHECK(panel->size() == before);
            }
            // Lo mismo por el camino de verdad: Configuración, cambiar los cursores (dos veces).
            if (QAction* settingsAction = findAction(&w, QStringLiteral("Configuración..."))) {
                const QSize before = panel->size();
                for (int round = 0; round < 2; ++round) {
                    QTimer::singleShot(0, &w, [] {
                        for (QWidget* top : QApplication::topLevelWidgets()) {
                            auto* dlg = qobject_cast<SettingsDialog*>(top);
                            if (!dlg)
                                continue;
                            for (QComboBox* c : dlg->findChildren<QComboBox*>())
                                if (c->count() == 2 && c->itemText(0) == QLatin1String("Kaint") && c->itemData(1).toInt() == 1
                                    && c->itemData(0, Qt::ToolTipRole).toString().contains(QStringLiteral("puntero"))) {
                                    const int next = 1 - c->currentIndex();
                                    c->setCurrentIndex(next);
                                    QMetaObject::invokeMethod(c, "activated", Q_ARG(int, next));
                                }
                            QTimer::singleShot(50, dlg, &QDialog::accept);
                        }
                    });
                    settingsAction->trigger();
                    settle();
                }
                if (panel->size() != before)
                    std::fprintf(stderr, "  Colores (Configuración) pasó de %dx%d a %dx%d\n", before.width(), before.height(),
                                 panel->width(), panel->height());
                CHECK(panel->size() == before);
            }
            if (more && more->isChecked()) {
                more->click();
                settle();
            }
        }
        // Herramientas: dos columnas por defecto y Formas ocupa lo que queda de la última fila. (Las
        // variantes agrupadas con otra, como el lazo magnético o el pincel corrector, están en el panel
        // pero ocultas: se eligen desde la de su grupo.)
        auto* toolsGrid = w.findChild<ToolsPanel*>();
        CHECK(toolsGrid && toolsGrid->columns() == 2);
        if (toolsGrid) {
            QList<QToolButton*> buttons;
            for (QToolButton* b : toolsGrid->findChildren<QToolButton*>())
                if (b->isVisible())
                    buttons << b;
            CHECK(buttons.size() == 19 && buttons.last()->width() > buttons.first()->width() * 3 / 2);
        }
    }

    // Iconos teñidos con los colores activos (activado por defecto): el cubo cambia con el color
    // principal y el degradado también con el secundario.
    {
        Tool* bucket = tools->tool(ToolId::PaintBucket);
        Tool* gradientTool = tools->tool(ToolId::Gradient);
        state->setPrimary(QColor(220, 20, 20));
        const QImage red = bucket->icon().pixmap(40, 40).toImage();
        state->setPrimary(QColor(20, 180, 40));
        CHECK(bucket->icon().pixmap(40, 40).toImage() != red);
        const QImage before = gradientTool->icon().pixmap(40, 40).toImage();
        state->setSecondary(QColor(250, 220, 0));
        CHECK(gradientTool->icon().pixmap(40, 40).toImage() != before);
    }

    // Cubo de pintura: el icono de mover arrastra el punto de origen (el relleno lo sigue) y cada
    // arrastre es un paso "Editar cubo de pintura".
    {
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        state->setPrimary(Qt::black);
        state->updateTools([](ToolSettings& s) { s.brushSize = 8; s.antialias = false; s.dash = Qt::SolidLine; });
        tools->select(ToolId::Line);
        drag(canvas, {QPointF(400, -10), QPointF(400, 300), QPointF(400, 700)});
        tools->current()->finish();
        state->setPrimary(QColor(220, 0, 0));
        tools->select(ToolId::PaintBucket);
        drag(canvas, {QPointF(100, 100)});
        const int steps = d->undoStack()->count();
        CHECK(QColor(d->activeLayer()->image.pixel(100, 300)) == QColor(220, 0, 0));
        const QPointF handle = canvas->viewToImage(Handles::moveIconPos(QRectF(canvas->imageToView(QPointF(100.5, 100.5)), QSizeF())));
        drag(canvas, {handle, handle + QPointF(300, 0), handle + QPointF(600, 0)});
        CHECK(tools->current()->isBusy() && d->undoStack()->count() == steps + 1);
        CHECK(d->undoStack()->text(steps) == QStringLiteral("Editar cubo de pintura"));
        CHECK(QColor(d->activeLayer()->image.pixel(100, 300)) == QColor(Qt::white));
        CHECK(QColor(d->activeLayer()->image.pixel(700, 300)) == QColor(220, 0, 0));
        tools->current()->finish();
        CHECK(d->undoStack()->count() == steps + 2);

        // Al volver a un relleno en el historial se retoma: el punto de origen vuelve, sus colores
        // pasan a ser los actuales y cambiar el color lo vuelve a rellenar.
        state->setPrimary(QColor(0, 160, 0));
        drag(canvas, {QPointF(100, 100)});
        CHECK(QColor(d->activeLayer()->image.pixel(100, 300)) == QColor(0, 160, 0));
        QAction* undoAct = findAction(&w, QStringLiteral("Deshacer"));
        undoAct->trigger();
        CHECK(!tools->current()->isBusy());
        undoAct->trigger();
        CHECK(tools->current()->isBusy() && state->primary() == QColor(220, 0, 0));
        CHECK(QColor(d->activeLayer()->image.pixel(700, 300)) == QColor(220, 0, 0));
        state->setPrimary(QColor(250, 200, 0));
        CHECK(QColor(d->activeLayer()->image.pixel(700, 300)) == QColor(250, 200, 0));
        const int resumed = d->undoStack()->index();
        tools->current()->finish();
        CHECK(d->undoStack()->count() == resumed + 2);
        CHECK(d->undoStack()->text(resumed) == QStringLiteral("Editar cubo de pintura"));

        // Con una selección, un clic fuera de ella no rellena nada (como en Paint.NET).
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(500, 100), QPointF(600, 150), QPointF(700, 200)});
        CHECK(!d->selection().isEmpty());
        tools->select(ToolId::PaintBucket);
        state->setPrimary(QColor(0, 0, 200));
        const int before = d->undoStack()->count();
        const QImage untouched = d->activeLayer()->image;
        drag(canvas, {QPointF(100, 400)});
        CHECK(!tools->current()->isBusy() && d->undoStack()->count() == before && d->activeLayer()->image == untouched);
        drag(canvas, {QPointF(600, 150)});
        CHECK(QColor(d->activeLayer()->image.pixel(600, 150)) == QColor(0, 0, 200));
        CHECK(QColor(d->activeLayer()->image.pixel(700, 400)) == QColor(250, 200, 0));
        tools->current()->finish();
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        state->updateTools([](ToolSettings& s) { s.antialias = true; });
    }

    // Versión 1.0: degradado editable desde el historial, pegado donde se copió, Supr a mitad de
    // arrastre, lista de capas que no salta, fuentes, menús Efectos y Ayuda, información de la
    // selección, copias de recuperación y aviso de reinicio al pasar al tema KDE.
    {
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        QAction* undoAction = findAction(&w, QStringLiteral("Deshacer"));
        QAction* redoAction = findAction(&w, QStringLiteral("Rehacer"));
        CHECK(undoAction && redoAction);
        auto mouse = [canvas](QEvent::Type type, QPointF img, Qt::MouseButton b, Qt::MouseButtons bs) {
            const QPointF v = canvas->imageToView(img);
            QMouseEvent e(type, v, canvas->viewport()->mapToGlobal(v), b, bs, Qt::NoModifier);
            QApplication::sendEvent(canvas->viewport(), &e);
        };

        // Degradado: "Degradado" y "Finalizar degradado"; al deshacer el final se sigue editando,
        // y cada arrastre de un extremo es un paso más.
        tools->select(ToolId::Gradient);
        const int base = d->undoStack()->count();
        drag(canvas, {QPointF(100, 100), QPointF(200, 150), QPointF(300, 200)});
        CHECK(tools->current()->isBusy() && d->undoStack()->count() == base + 1);
        tools->current()->finish();
        CHECK(!tools->current()->isBusy() && d->undoStack()->count() == base + 2);
        tools->select(ToolId::Paintbrush);
        undoAction->trigger();
        settle();
        CHECK(tools->current()->id() == ToolId::Gradient && tools->current()->isBusy());
        const QRgb stepOne = d->activeLayer()->image.pixel(250, 180);
        drag(canvas, {QPointF(300, 200), QPointF(380, 260), QPointF(450, 300)});
        CHECK(d->undoStack()->count() == base + 2);
        CHECK(d->undoStack()->text(d->undoStack()->count() - 1) == QStringLiteral("Mover degradado"));
        CHECK(d->activeLayer()->image.pixel(250, 180) != stepOne);
        undoAction->trigger();
        settle();
        CHECK(tools->current()->isBusy() && d->activeLayer()->image.pixel(250, 180) == stepOne);
        undoAction->trigger();
        settle();
        CHECK(!tools->current()->isBusy());
        redoAction->trigger();
        settle();
        CHECK(tools->current()->isBusy());
        tools->current()->finish();

        // Pegar donde se copió si ese sitio se ve; si no, en lo visible más cercano.
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(120, 140), QPointF(150, 170), QPointF(170, 190)});
        CHECK(d->selection().bounds() == QRect(120, 140, 51, 51));
        findAction(&w, QStringLiteral("Copiar"))->trigger();
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        findAction(&w, QStringLiteral("Pegar"))->trigger();
        settle();
        CHECK(d->selection().bounds().topLeft() == QPoint(120, 140));
        tools->select(ToolId::RectSelect);
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        canvas->setZoom(8);
        settle();
        const QRect visible = canvas->visibleImageRect();
        CHECK(!visible.contains(QRect(120, 140, 51, 51)));
        findAction(&w, QStringLiteral("Pegar"))->trigger();
        settle();
        CHECK(visible.contains(d->selection().bounds()));
        tools->select(ToolId::RectSelect);
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        canvas->setZoom(1);
        settle();

        // Supr a mitad de arrastre con Mover píxeles: lo borrado no vuelve a aparecer al seguir.
        drag(canvas, {QPointF(300, 300), QPointF(330, 320), QPointF(360, 340)});
        CHECK(d->selection().bounds() == QRect(300, 300, 61, 41));
        tools->select(ToolId::MoveSelected);
        mouse(QEvent::MouseButtonPress, QPointF(320, 320), Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, QPointF(400, 380), Qt::NoButton, Qt::LeftButton);
        findAction(&w, QStringLiteral("Borrar la selección"))->trigger();
        mouse(QEvent::MouseMove, QPointF(420, 400), Qt::NoButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, QPointF(420, 400), Qt::LeftButton, Qt::NoButton);
        settle();
        CHECK(qAlpha(d->activeLayer()->image.pixel(410, 380)) == 0);
        CHECK(qAlpha(d->activeLayer()->image.pixel(310, 310)) == 0);
        CHECK(qAlpha(d->activeLayer()->image.pixel(450, 410)) == 255);

        // Mover selección: píxel a píxel por defecto, con su propia opción en la barra.
        CHECK(!state->tools().moveSelectionAntialias);
        CHECK(tools->tool(ToolId::MoveSelection)->options() & Tool::OptMoveSelectionQuality);

        // Marcar la casilla de otra capa no hace saltar la lista a la capa activa.
        for (int i = 0; i < 10; ++i)
            findAction(&w, QStringLiteral("Agregar nueva capa"))->trigger();
        settle();
        auto* layers = w.findChild<LayersPanel*>();
        auto* list = layers ? layers->findChild<QListWidget*>() : nullptr;
        CHECK(list);
        if (list) {
            list->verticalScrollBar()->setValue(list->verticalScrollBar()->maximum());
            const int scroll = list->verticalScrollBar()->value();
            CHECK(scroll > 0);
            emit layers->visibilityToggled(0);
            settle();
            CHECK(list->verticalScrollBar()->value() == scroll);
            emit layers->visibilityToggled(0);
            settle();
        }

        // Fuentes: el selector tiene ancho fijo y los tamaños son exactamente los de Paint.NET.
        auto* font = w.findChild<FontChooser*>();
        CHECK(font && font->sizePolicy().horizontalPolicy() == QSizePolicy::Fixed);
        if (font) {
            // (Su ancho es el de 24 caracteres de la letra de la interfaz: con la de cada sistema.)
            const int width = font->sizeHint().width();
            CHECK(width >= font->fontMetrics().averageCharWidth() * 20);
            font->setCurrentIndex(font->count() - 1);
            CHECK(font->sizeHint().width() == width);
        }
        bool sizesFound = false;
        for (QComboBox* c : w.findChildren<QComboBox*>()) {
            if (c->findText(QStringLiteral("216")) < 0 || c->findText(QStringLiteral("288")) < 0)
                continue;
            QStringList items;
            for (int i = 0; i < c->count(); ++i)
                items << c->itemText(i);
            sizesFound = items.join(QLatin1Char(' ')) == QStringLiteral("8 9 10 11 12 14 16 18 20 22 24 26 28 36 48 72 84 96 108 144 192 216 288");
        }
        CHECK(sizesFound);

        // Efectos: "Repetir" arriba del todo, solo después de usar un efecto; "Complementos..."
        // solo con algún complemento activado. Ayuda con los enlaces de Kaint y los de paint.js.
        QAction* pluginsAction = findAction(&w, QStringLiteral("Complementos..."));
        bool anyPlugin = false;
        for (const Effect* e : Effects::all())
            anyPlugin = anyPlugin || !e->pluginName().isEmpty();
        CHECK(pluginsAction && pluginsAction->isVisible() == anyPlugin);
        findAction(&w, QStringLiteral("Invertir colores"))->trigger();
        settle();
        QAction* repeat = findAction(&w, QStringLiteral("Repetir «Invertir colores»"));
        CHECK(repeat && repeat->isEnabled() && repeat->isVisible());
        QAction* effectsMenu = findAction(&w, QStringLiteral("Efectos"));
        CHECK(effectsMenu && effectsMenu->menu() && effectsMenu->menu()->actions().value(0) == repeat);
        QStringList help;
        // (El menú es hijo del botón: se abre con el clic, sin la flecha de desplegar.)
        for (QToolButton* b : w.findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Ayuda"))
                if (auto* menu = b->findChild<QMenu*>(QString(), Qt::FindDirectChildrenOnly))
                    for (QAction* a : menu->actions())
                        help << a->text().remove(QLatin1Char('&'));
        CHECK(help.contains(QStringLiteral("Sitio web de Kaint")) && help.contains(QStringLiteral("Donar"))
              && help.contains(QStringLiteral("Enviar comentarios o informe de errores...")) && help.contains(QStringLiteral("Acerca de")));
        CHECK(help.value(0) == QStringLiteral("Documentación") && help.contains(QStringLiteral("Foro"))
              && help.contains(QStringLiteral("Tutoriales")));

        // Con una selección y una herramienta de selección: posición, tamaño y área.
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(100, 100), QPointF(130, 120), QPointF(150, 140)});
        settle();
        bool infoShown = false;
        for (QLabel* l : w.statusBar()->findChildren<QLabel*>())
            if (l->text().contains(QStringLiteral("51 px × 41 px")) && l->text().contains(QStringLiteral("Área")))
                infoShown = true;
        CHECK(infoShown);
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();

        // Copias de recuperación: se guardan las imágenes con cambios; si Kaint no se cerró bien
        // (carpeta de un proceso que ya no existe), se ofrecen y se pueden abrir.
        QTemporaryDir recoveryDir;
        Recovery::setRootForTesting(recoveryDir.path());
        CHECK(d->isModified());
        w.autosave();
        Recovery::wait();
        const QString mine = recoveryDir.filePath(QString::number(QCoreApplication::applicationPid()));
        CHECK(!QDir(mine).entryList({QStringLiteral("*.ora")}, QDir::Files).isEmpty());
        CHECK(Recovery::orphaned().isEmpty());
        // Una sesión cuyo proceso ya no existe: sus copias sin bloqueo vivo.
        const QString crashed = recoveryDir.filePath(QStringLiteral("999999999"));
        QDir().mkpath(crashed);
        for (const QFileInfo& f : QDir(mine).entryInfoList({QStringLiteral("*.ora"), QStringLiteral("*.json")}, QDir::Files))
            QFile::copy(f.absoluteFilePath(), crashed + QLatin1Char('/') + f.fileName());
        const QList<Recovery::Entry> entries = Recovery::orphaned();
        bool restoredLayers = false;
        for (const Recovery::Entry& e : entries) {
            QString error;
            std::unique_ptr<Document> restored(Ora::load(e.file, &error));
            if (restored && restored->layerCount() == d->layerCount())
                restoredLayers = true;
        }
        CHECK(restoredLayers);
        Recovery::discard(entries);
        CHECK(Recovery::orphaned().isEmpty() && !QDir(crashed).exists());
        Recovery::clear();
        CHECK(!QDir(mine).exists());
        Recovery::setRootForTesting(QString());

        // Pasar al tema KDE pide reiniciar: "Cancelar" deja el tema como estaba y "Reiniciar
        // ahora" cierra la configuración con el tema pedido.
        for (int choice : {1, 0}) {
            SettingsDialog settings(AppSettings::load(), tools, &w);
            QComboBox* scheme = nullptr;
            for (QComboBox* c : settings.findChildren<QComboBox*>())
                if (c->findText(QStringLiteral("Personalizado")) >= 0 && c->findText(QStringLiteral("Windows 98")) >= 0)
                    scheme = c;
            CHECK(scheme);
            if (!scheme)
                break;
            const int before = scheme->currentIndex();
            QTimer::singleShot(300, [choice] {
                if (auto* ask = qobject_cast<TaskDialog*>(QApplication::activeModalWidget()))
                    if (auto* b = ask->findChild<QAbstractButton*>(QStringLiteral("choice%1").arg(choice)))
                        b->click();
            });
            emit scheme->activated(scheme->findData(int(Theme::Scheme::Kde)));
            settle();
            if (choice == 1)
                CHECK(!settings.restartRequested() && scheme->currentIndex() == before);
            else
                CHECK(settings.restartRequested() && settings.settings().colorScheme == int(Theme::Scheme::Kde)
                      && settings.result() == QDialog::Accepted);
        }

        // Cambiar el idioma también pide reiniciar, con las mismas dos respuestas.
        for (int choice : {1, 0}) {
            SettingsDialog settings(AppSettings::load(), tools, &w);
            QComboBox* language = nullptr;
            for (QComboBox* c : settings.findChildren<QComboBox*>())
                if (c->findData(QStringLiteral("es")) >= 0 && c->findData(QStringLiteral("en")) >= 0)
                    language = c;
            CHECK(language);
            if (!language)
                break;
            const QString before = language->currentData().toString();
            const int other = language->findData(before == QLatin1String("es") ? QStringLiteral("en") : QStringLiteral("es"));
            QTimer::singleShot(300, [choice] {
                if (auto* ask = qobject_cast<TaskDialog*>(QApplication::activeModalWidget()))
                    if (auto* b = ask->findChild<QAbstractButton*>(QStringLiteral("choice%1").arg(choice)))
                        b->click();
            });
            language->setCurrentIndex(other);
            emit language->activated(other);
            settle();
            if (choice == 1)
                CHECK(!settings.restartRequested() && language->currentData().toString() == before);
            else
                CHECK(settings.restartRequested() && settings.settings().language != before);
        }

        // La flecha de la lista de imágenes va justo después de la última miniatura.
        auto* strip = w.findChild<QTabBar*>(QStringLiteral("ImageStrip"));
        auto* listButton = w.findChild<QToolButton*>(QStringLiteral("ImageListButton"));
        CHECK(strip && listButton && strip->count() > 0);
        if (strip && listButton && strip->count() > 0) {
            CHECK(strip->minimumSizeHint().width() <= strip->sizeHint().width());
            const int lastTab = strip->mapTo(w.window(), strip->tabRect(strip->count() - 1).topRight()).x();
            const int arrow = listButton->mapTo(w.window(), QPoint(0, 0)).x();
            CHECK(arrow - lastTab >= 0 && arrow - lastTab <= 12);
            CHECK(listButton->height() >= strip->height() - 8);

            // La flecha despliega la lista de imágenes con miniaturas; al elegir una se cierra.
            listButton->click();
            settle();
            auto* popup = qobject_cast<QFrame*>(QApplication::activePopupWidget());
            auto* imageList = popup ? popup->findChild<QListWidget*>(QStringLiteral("ImageList")) : nullptr;
            CHECK(imageList && imageList->count() == strip->count());
            if (imageList && imageList->count() > 1) {
                CHECK(imageList->currentRow() == strip->currentIndex());
                CHECK(imageList->iconSize() == strip->iconSize() && strip->iconSize().width() >= 64);
                if (!outDir.isEmpty())
                    w.grab().save(QDir(outDir).filePath(QStringLiteral("lista-imagenes.png")));
                const int target = strip->currentIndex() == 0 ? 1 : 0;
                emit imageList->itemClicked(imageList->item(target));
                settle();
                CHECK(!QApplication::activePopupWidget() && strip->currentIndex() == target);
            } else if (popup) {
                popup->close();
            }

            // La X va encima de la esquina de la miniatura (como en Paint.NET) y cierra la imagen;
            // arrastrar una miniatura sobre otra las reordena.
            w.newDefaultDocument();
            settle();
            auto mouse = [strip](QEvent::Type type, QPoint at, Qt::MouseButtons buttons) {
                QMouseEvent e(type, QPointF(at), QPointF(strip->mapToGlobal(at)),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
                QApplication::sendEvent(strip, &e);
            };
            const int tabs = strip->count();
            const int last = strip->currentIndex();
            const QRect tab = strip->tabRect(last);
            const QPoint xPos(tab.right() - 12, tab.top() + 12);
            mouse(QEvent::MouseMove, xPos, Qt::NoButton);
            mouse(QEvent::MouseButtonPress, xPos, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, xPos, Qt::NoButton);
            settle();
            CHECK(strip->count() == tabs - 1);
            if (strip->count() >= 2) {
                strip->setCurrentIndex(0);
                settle();
                Document* first = canvas->document();
                const QPoint from = strip->tabRect(0).center(), to = strip->tabRect(1).center();
                mouse(QEvent::MouseButtonPress, from, Qt::LeftButton);
                mouse(QEvent::MouseMove, from + QPoint(10, 0), Qt::LeftButton);
                mouse(QEvent::MouseMove, to, Qt::LeftButton);
                mouse(QEvent::MouseButtonRelease, to, Qt::NoButton);
                settle();
                CHECK(strip->currentIndex() == 1 && canvas->document() == first);
            }

            // Con muchas imágenes, las flechas de los bordes (solo hacia donde quedan imágenes): la
            // izquierda vuelve atrás una imagen y la derecha avanza; al final del todo no tapa la X de
            // la última imagen, que se puede cerrar.
            auto wait = [](int ms) {
                QElapsedTimer t;
                t.start();
                while (t.elapsed() < ms)
                    QApplication::processEvents(QEventLoop::AllEvents, 5);
            };
            for (int k = 0; k < 30; ++k)
                w.newDefaultDocument();
            settle();
            const int many = strip->count();
            strip->setCurrentIndex(many - 1);
            wait(50);
            CHECK(strip->tabRect(0).left() < 0);
            CHECK(strip->tabRect(many - 1).right() <= strip->width() - 1);
            // Los botones de desplazamiento de QTabBar no se ven ni reciben el ratón (las flechas las
            // dibuja la tira): con algunos temas salían encima de la flecha derecha.
            for (QToolButton* b : strip->findChildren<QToolButton*>(Qt::FindDirectChildrenOnly))
                CHECK(b->testAttribute(Qt::WA_TransparentForMouseEvents));
            CHECK(strip->childAt(QPoint(strip->width() - 4, strip->height() / 2)) == nullptr);
            const QPoint leftArrow(4, strip->height() / 2), rightArrow(strip->width() - 4, strip->height() / 2);
            const int before = strip->tabRect(0).left();
            mouse(QEvent::MouseButtonPress, leftArrow, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, leftArrow, Qt::NoButton);
            wait(400);
            const int afterLeft = strip->tabRect(0).left();
            CHECK(afterLeft > before);
            // (Una imagen: queda entera junto a la flecha.)
            CHECK(afterLeft - before <= strip->tabRect(0).width() + 20);
            for (int k = 0; k < 10 && strip->tabRect(many - 1).right() > strip->width() - 1; ++k) {
                mouse(QEvent::MouseButtonPress, rightArrow, Qt::LeftButton);
                mouse(QEvent::MouseButtonRelease, rightArrow, Qt::NoButton);
                wait(400);
            }
            CHECK(strip->tabRect(many - 1).right() <= strip->width() - 1);
            const QRect lastRect = strip->tabRect(many - 1);
            const QPoint lastX(lastRect.right() - 12, lastRect.top() + 12);
            mouse(QEvent::MouseMove, lastX, Qt::NoButton);
            wait(300);
            mouse(QEvent::MouseButtonPress, lastX, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, lastX, Qt::NoButton);
            settle();
            CHECK(strip->count() == many - 1);
            // Las que se abrieron para la prueba se cierran (sin cambios: no preguntan).
            while (strip->count() > tabs - 1)
                findAction(&w, QStringLiteral("Cerrar"))->trigger();
            settle();
        }
    }

    // Guardar todos: secuencias (cada grupo hola1, hola2… se numera aparte; * es su nombre sin el
    // número), la carpeta elegida vale también para las que ya tenían archivo.
    {
        CHECK(SaveAllDialog::sequenceBase(QStringLiteral("hola12")) == QStringLiteral("hola"));
        int n = 0;
        CHECK(SaveAllDialog::sequenceBase(QStringLiteral("foto (3)"), &n) == QStringLiteral("foto") && n == 3);
        CHECK(SaveAllDialog::sequenceBase(QStringLiteral("fondo"), &n) == QStringLiteral("fondo") && n == -1);
        CHECK(SaveAllDialog::composeName(QStringLiteral("puerta_*"), 2, 1, QStringLiteral("%1"), nullptr, nullptr,
                                         QStringLiteral("hola"))
              == QStringLiteral("puerta_hola2"));
        QTemporaryDir where;
        QList<SaveAllDialog::Entry> entries;
        for (const char* name : {"hola1", "hola2", "hola3", "adios4", "adios5"}) {
            SaveAllDialog::Entry e;
            e.name = QString::fromLatin1(name);
            e.suffix = QStringLiteral("png");
            e.filePath = QStringLiteral("/tmp/otra/") + e.name + QStringLiteral(".png");
            e.image = QImage(8, 8, QImage::Format_ARGB32);
            e.image.fill(Qt::red);
            entries << e;
        }
        SaveAllDialog dlg(entries, {QStringLiteral("png"), QStringLiteral("jpg")}, {QStringLiteral("PNG"), QStringLiteral("JPEG")},
                          where.path());
        QLineEdit* pattern = nullptr;
        for (QLineEdit* e : dlg.findChildren<QLineEdit*>())
            if (e->placeholderText().contains(QLatin1Char('#')))
                pattern = e;
        QCheckBox *bySequence = nullptr, *keep = nullptr, *ownFolder = nullptr, *first = nullptr;
        for (QCheckBox* c : dlg.findChildren<QCheckBox*>()) {
            if (c->text().contains(QStringLiteral("secuencia")))
                bySequence = c;
            else if (c->text().contains(QStringLiteral("Conservar")))
                keep = c;
            else if (c->text().contains(QStringLiteral("misma carpeta")))
                ownFolder = c;
            else if (c->text().contains(QStringLiteral("primera")))
                first = c;
        }
        CHECK(pattern && bySequence && keep && ownFolder && first);
        if (pattern && bySequence && keep && ownFolder && first) {
            first->setChecked(true);
            bySequence->setChecked(true);
            pattern->setText(QStringLiteral("puerta_*"));
            QStringList names;
            for (const SaveAllDialog::Result& r : dlg.results())
                names << QFileInfo(r.path).completeBaseName();
            CHECK(names == QStringList({QStringLiteral("puerta_hola1"), QStringLiteral("puerta_hola2"), QStringLiteral("puerta_hola3"),
                                        QStringLiteral("puerta_adios1"), QStringLiteral("puerta_adios2")}));
            keep->setChecked(true);
            names.clear();
            for (const SaveAllDialog::Result& r : dlg.results())
                names << QFileInfo(r.path).completeBaseName();
            CHECK(names.value(3) == QStringLiteral("puerta_adios4") && names.value(4) == QStringLiteral("puerta_adios5"));
            // Sin «en su misma carpeta», todas a la carpeta elegida (también las que tenían archivo).
            ownFolder->setChecked(false);
            for (const SaveAllDialog::Result& r : dlg.results())
                CHECK(QFileInfo(r.path).absolutePath() == QDir(where.path()).absolutePath());
        }
    }

    // Zum a ventana, como en Paint.NET: vuelve a como se abrió la imagen (al 100 % si cabe) y
    // centrada, aunque antes se ampliara o se moviera la cámara; así, sin barras de desplazamiento.
    // Otro clic, sin tocar nada, vuelve a la vista de antes.
    {
        w.newDefaultDocument();
        settle();
        QAction* fit = findAction(&w, QStringLiteral("Zum a ventana"));
        CHECK(fit && canvas->atWindowZoom() && canvas->zoom() == 1.0);
        CHECK(canvas->horizontalScrollBar()->maximum() == 0 && canvas->verticalScrollBar()->maximum() == 0);
        canvas->zoomIn();
        canvas->zoomIn();
        settle();
        const qreal zoomed = canvas->zoom();
        CHECK(zoomed > 1.0 && !canvas->atWindowZoom() && canvas->horizontalScrollBar()->maximum() > 0);
        if (fit) {
            fit->trigger();
            settle();
            CHECK(canvas->zoom() == 1.0 && canvas->atWindowZoom());
            CHECK(canvas->horizontalScrollBar()->maximum() == 0);
            // Moverse por la imagen y volver a pulsarlo: otra vez centrada al 100 %.
            canvas->scrollByView(QPointF(120, 80));
            settle();
            CHECK(!canvas->atWindowZoom());
            fit->trigger();
            settle();
            CHECK(canvas->zoom() == 1.0 && canvas->atWindowZoom());
            // Sin tocar nada, otro clic vuelve al zum de antes... y otro, a la ventana.
            canvas->zoomIn();
            fit->trigger();
            settle();
            CHECK(canvas->atWindowZoom());
            fit->trigger();
            settle();
            CHECK(canvas->zoom() > 1.0);
            fit->trigger();
            settle();
            CHECK(canvas->atWindowZoom());
        }
        findAction(&w, QStringLiteral("Cerrar"))->trigger();
        settle();
    }

    // Historial y capas: deshacer selecciona la capa que cambió ese paso; con Mover píxeles, las
    // capas vinculadas (Ctrl+clic en Capas) se mueven a la vez en un solo paso y luego se vuelve a
    // la capa del principio.
    {
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        findAction(&w, QStringLiteral("Agregar nueva capa"))->trigger();
        settle();
        CHECK(d->layerCount() == 2 && d->activeIndex() == 1);
        state->setPrimary(QColor(200, 0, 0));
        tools->select(ToolId::Paintbrush);
        drag(canvas, {QPointF(100, 100), QPointF(160, 100)});
        d->setActiveIndex(0);
        findAction(&w, QStringLiteral("Deshacer"))->trigger();
        settle();
        CHECK(d->activeIndex() == 1);
        findAction(&w, QStringLiteral("Rehacer"))->trigger();
        settle();

        // Algo en las dos capas, mismo sitio.
        d->setActiveIndex(0);
        state->setPrimary(QColor(0, 0, 200));
        drag(canvas, {QPointF(100, 140), QPointF(160, 140)});
        d->setActiveIndex(1);
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(80, 80), QPointF(120, 120), QPointF(180, 160)});
        tools->select(ToolId::MoveSelected);
        auto* layersPanel = w.findChild<LayersPanel*>();
        auto* list = layersPanel ? layersPanel->findChild<QListWidget*>() : nullptr;
        CHECK(list);
        if (list) {
            // Ctrl+clic en la fila del fondo (la de abajo).
            const QPoint at = list->visualItemRect(list->item(1)).center();
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), Qt::LeftButton,
                              Qt::LeftButton, Qt::ControlModifier);
            QApplication::sendEvent(list->viewport(), &press);
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)),
                                Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
            QApplication::sendEvent(list->viewport(), &release);
        }
        CHECK(d->linkedLayers().size() == 1 && d->activeIndex() == 1);
        const int steps = d->undoStack()->count();
        drag(canvas, {QPointF(110, 100), QPointF(130, 130), QPointF(150, 160)});
        // (Las capas vinculadas siguen vinculadas después de moverlas, para corregir la posición.)
        CHECK(d->undoStack()->count() == steps + 1 && d->activeIndex() == 1 && d->linkedLayers().size() == 1);
        CHECK(QColor(d->layer(1)->image.pixel(140, 160)) == QColor(200, 0, 0));
        CHECK(QColor(d->layer(0)->image.pixel(140, 200)) == QColor(0, 0, 200));
        findAction(&w, QStringLiteral("Deshacer"))->trigger();
        settle();
        CHECK(QColor(d->layer(0)->image.pixel(140, 140)) == QColor(0, 0, 200) && qAlpha(d->layer(1)->image.pixel(140, 160)) == 0);

        // Con la opción de Configuración, arrastrar una capa en la lista muestra la línea de dónde
        // quedará (por defecto, la fila sigue al ratón).
        if (list) {
            w.findChild<LayersPanel*>()->setDropLineMode(true);
            const QPoint from = list->visualItemRect(list->item(0)).center();
            const QPoint to = list->visualItemRect(list->item(1)).center();
            auto send = [list](QEvent::Type type, QPoint at, Qt::MouseButtons buttons) {
                QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
                QApplication::sendEvent(list->viewport(), &e);
            };
            send(QEvent::MouseButtonPress, from, Qt::LeftButton);
            send(QEvent::MouseMove, from + QPoint(0, 12), Qt::LeftButton);
            send(QEvent::MouseMove, to, Qt::LeftButton);
            bool lineShown = false;
            for (QWidget* child : list->viewport()->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
                lineShown = lineShown || (child->isVisible() && child->height() <= 4 && child->width() > 50);
            CHECK(lineShown);
            send(QEvent::MouseButtonRelease, to, Qt::NoButton);
            w.findChild<LayersPanel*>()->setDropLineMode(false);
        }
    }

    // Estirar con Mover píxeles una línea de 1 px subiendo y bajando sin soltar no deja restos
    // de los pasos intermedios (con bilineal y bicúbica se pinta un poco fuera del recuadro).
    for (auto interp : {Resample::Interpolation::Bilinear, Resample::Interpolation::Bicubic}) {
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        state->updateTools([interp](ToolSettings& t) { t.moveInterpolation = interp; });
        state->setPrimary(QColor(0, 40, 255));
        tools->select(ToolId::Pencil);
        drag(canvas, {QPointF(100.5, 100.5), QPointF(200.5, 100.5), QPointF(300.5, 100.5)});
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(100, 100), QPointF(200, 100.6), QPointF(301, 101)});
        tools->select(ToolId::MoveSelected);
        QList<QPointF> path{QPointF(301, 100.5)};
        for (int i = 1; i <= 40; ++i)
            path << QPointF(301 + i * 5, 100.5 + 60 * std::sin(i / 4.0));
        drag(canvas, path);
        QList<int> rows;
        const QImage& im = d->layer(0)->image;
        for (int y = 0; y < 300; ++y) {
            bool blue = false;
            for (int x = 90; x < 600 && !blue; ++x)
                blue = qBlue(im.pixel(x, y)) > qRed(im.pixel(x, y)) + 30;
            if (blue)
                rows << y;
        }
        CHECK(!rows.isEmpty() && rows.last() - rows.first() + 1 == rows.size());
        state->updateTools([](ToolSettings& t) { t.moveInterpolation = Resample::Interpolation::NearestNeighbor; });
    }

    // Tamaño de letra y demás listas de tamaños: se comportan como un botón; solo con doble clic
    // se puede escribir, y un clic fuera las vuelve a dejar como botón.
    {
        tools->select(ToolId::Text);
        settle();
        QComboBox* fontSize = nullptr;
        for (QComboBox* c : w.findChildren<QComboBox*>())
            if (c->isEditable() && c->findText(QStringLiteral("288")) >= 0)
                fontSize = c;
        CHECK(fontSize && fontSize->lineEdit()->isReadOnly());
        if (fontSize) {
            QLineEdit* edit = fontSize->lineEdit();
            const QPoint at = edit->rect().center();
            QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(at), QPointF(edit->mapToGlobal(at)), Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(edit, &dbl);
            CHECK(!edit->isReadOnly());
            QWidget* outside = w.statusBar();
            const QPoint out = outside->rect().center();
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(out), QPointF(outside->mapToGlobal(out)), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(outside, &press);
            CHECK(edit->isReadOnly());
        }
        tools->select(ToolId::Paintbrush);
        settle();
        int sizeLists = 0;
        for (QComboBox* c : w.findChild<ToolOptionsBar*>()->findChildren<QComboBox*>())
            if (c->isEditable() && c->isVisible() && !qobject_cast<QFontComboBox*>(c)) {
                ++sizeLists;
                CHECK(c->lineEdit()->isReadOnly());
            }
        CHECK(sizeLists > 0);
    }

    // Mover píxeles: cambiar el muestreo se ve al momento en lo que se está moviendo.
    {
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        state->setPrimary(Qt::black);
        tools->select(ToolId::Pencil);
        for (int x = 100; x < 140; x += 3)
            drag(canvas, {QPointF(x + 0.5, 100.5), QPointF(x + 0.5, 139.5)});
        tools->select(ToolId::RectSelect);
        drag(canvas, {QPointF(100, 100), QPointF(120, 120), QPointF(140, 140)});
        tools->select(ToolId::MoveSelected);
        drag(canvas, {QPointF(140, 140), QPointF(170, 160), QPointF(197, 171)});
        const QImage nearest = d->layer(0)->image;
        state->updateTools([](ToolSettings& t) { t.moveInterpolation = Resample::Interpolation::Bilinear; });
        CHECK(d->layer(0)->image != nearest);
        state->updateTools([](ToolSettings& t) { t.moveInterpolation = Resample::Interpolation::NearestNeighbor; });
        CHECK(d->layer(0)->image == nearest);
        tools->current()->finish();
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
    }

    // Varita mágica: píxel a píxel por defecto; con calidad antidentado, contorno suave como el
    // lazo. El cubo tiene la opción de acumular (activada).
    {
        w.newDefaultDocument();
        settle();
        Document* d = canvas->document();
        state->setPrimary(Qt::black);
        state->updateTools([](ToolSettings& t) { t.brushSize = 30; t.shape = ShapeType::Ellipse; t.shapeStyle = ShapeStyle::Fill; });
        tools->select(ToolId::Shapes);
        drag(canvas, {QPointF(100, 100), QPointF(150, 140), QPointF(200, 180)});
        tools->current()->finish();
        tools->select(ToolId::MagicWand);
        drag(canvas, {QPointF(150, 140)});
        tools->current()->finish();
        CHECK(!d->selection().isEmpty() && !d->selection().isPathBased());
        state->updateTools([](ToolSettings& t) { t.selectionAntialias = true; });
        drag(canvas, {QPointF(150, 140)});
        tools->current()->finish();
        CHECK(!d->selection().isEmpty() && d->selection().isPathBased());
        state->updateTools([](ToolSettings& t) { t.selectionAntialias = false; });
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        // Alt sobre el fondo, con una selección alrededor de un trazo: queda ese trazo y no sale ningún
        // contorno en el otro (1.3.1: el de la zona restada, mientras duraba la sesión).
        {
            QImage& px = d->activeLayer()->image;
            px.fill(Qt::transparent);
            QPainter painter(&px);
            painter.fillRect(QRect(320, 250, 6, 80), Qt::black);
            painter.fillRect(QRect(440, 250, 6, 80), Qt::black);
            painter.end();
            d->notifyPixelsChanged(d->activeLayer(), d->rect());
            settle();
            const QRect other(canvas->imageToView(QPointF(425, 235)).toPoint(), canvas->imageToView(QPointF(461, 345)).toPoint());
            auto look = [&] { return canvas->viewport()->grab(other).toImage(); };
            const QImage clean = look();
            tools->select(ToolId::RectSelect);
            drag(canvas, {QPointF(300, 235), QPointF(330, 300), QPointF(345, 345)});
            tools->select(ToolId::MagicWand);
            drag(canvas, {QPointF(250, 200)}, Qt::LeftButton, Qt::AltModifier);
            CHECK(d->selection().bounds() == QRect(320, 250, 6, 80));
            CHECK(look() == clean);
            tools->current()->finish();
            CHECK(d->selection().bounds() == QRect(320, 250, 6, 80));
            // Con Ctrl sí se añade el otro.
            drag(canvas, {QPointF(443, 290)}, Qt::LeftButton, Qt::ControlModifier);
            CHECK(d->selection().bounds() == QRect(320, 250, 126, 80));
            CHECK(look() != clean);
            tools->current()->finish();
            findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        }
        CHECK(state->tools().fillAccumulate);
        CHECK(tools->tool(ToolId::PaintBucket)->options() & Tool::OptFillAccumulate);
        CHECK(ToolOptionsBar::order(ToolId::PaintBucket).contains(QStringLiteral("accumulate")));
    }

    // Imagen nueva: las unidades van fuera de los campos (como en Paint.NET) y la unidad de la
    // impresión va a la par de la de la resolución.
    {
        NewImageDialog dlg(QSize(300, 200), 96, &w);
        for (QSpinBox* sb : dlg.findChildren<QSpinBox*>())
            CHECK(sb->suffix().isEmpty());
        for (QDoubleSpinBox* sb : dlg.findChildren<QDoubleSpinBox*>())
            CHECK(sb->suffix().isEmpty());
        QComboBox* resolution = nullptr;
        QComboBox* print = nullptr;
        for (QComboBox* c : dlg.findChildren<QComboBox*>()) {
            if (c->findText(QStringLiteral("píxeles/cm")) >= 0)
                resolution = c;
            if (c->findText(QStringLiteral("centímetros")) >= 0)
                print = c;
        }
        CHECK(resolution && print);
        if (resolution && print) {
            CHECK(resolution->currentIndex() == print->currentIndex());
            const int other = 1 - print->currentIndex();
            print->setCurrentIndex(other);
            emit print->activated(other);
            CHECK(resolution->currentIndex() == other);
            CHECK(dlg.imageSize() == QSize(300, 200) && std::abs(dlg.dpi() - 96) < 0.01);
            print->setCurrentIndex(1);
            emit print->activated(1);
        }
    }

    // Cada inicio empieza como Paint.NET: negro y blanco y las opciones predeterminadas
    // (Configuración > Herramientas). Las opciones guardadas por versiones anteriores (lo último
    // usado, sin versión) se descartan; las predeterminadas que se eligen se conservan.
    {
        state->setPrimary(QColor(10, 200, 30));
        state->setSecondary(QColor(200, 10, 30));
        state->save();
        QSettings settings;
        settings.setValue(QStringLiteral("colors/primary"), QColor(1, 2, 3));
        settings.remove(QStringLiteral("tools"));
        settings.setValue(QStringLiteral("tools/tolerance"), 64);
        settings.sync();
        state->load();
        CHECK(state->primary() == QColor(Qt::black) && state->secondary() == QColor(Qt::white));
        CHECK(state->tools().tolerance == 50 && !QSettings().contains(QStringLiteral("colors/primary")));
        ToolSettings defaults;
        defaults.tolerance = 70;
        defaults.hardness = 40;
        state->setToolDefaults(defaults);
        state->updateTools([](ToolSettings& t) { t.tolerance = 12; });
        state->save();
        state->load();
        CHECK(state->tools().tolerance == 70 && state->tools().hardness == 40);
        state->setToolDefaults(ToolSettings());
        state->load();
    }

    // Ranuras de color como en Paint.NET: el secundario inactivo solo lleva un marco negro fino;
    // el principal inactivo conserva un marco blanco más fino.
    if (auto* swatches = w.findChild<ColorSwatches*>()) {
        state->setPrimary(Qt::red);
        state->setSecondary(Qt::blue);
        settle();
        auto band = [swatches](bool secondary, int inset = 2) {
            const QImage img = swatches->grab().toImage();
            const QRectF r = secondary ? swatches->secondaryRect() : swatches->primaryRect();
            return QColor(img.pixel(int(secondary ? r.right() - inset : r.left() + inset), int(r.center().y())));
        };
        CHECK(band(false) == QColor(Qt::white) && band(true) == QColor(Qt::blue));
        // El cambio se anima en las dos a la vez (con las animaciones activadas).
        auto waitSwitch = [] {
            QElapsedTimer clock;
            clock.start();
            while (clock.elapsed() < Animations::kIndicator + 100)
                QApplication::processEvents(QEventLoop::AllEvents, 10);
        };
        swatches->setEditingSecondary(true);
        bool switching = false;
        for (QVariantAnimation* a : swatches->findChildren<QVariantAnimation*>())
            switching = switching || a->state() == QAbstractAnimation::Running;
        CHECK(switching);
        waitSwitch();
        CHECK(band(false, 1) == QColor(Qt::white) && band(false, 3) == QColor(Qt::red) && band(true) == QColor(Qt::white));
        swatches->setEditingSecondary(false);
        waitSwitch();
        CHECK(band(false) == QColor(Qt::white) && band(true) == QColor(Qt::blue));
        state->resetColors();
    }

    // Contorno de una selección rectangular: el interior azul y las hormigas en los mismos
    // píxeles, sin quedarse un píxel de más a la derecha ni abajo.
    {
        Document* d = canvas->document();
        QPainter(&d->activeLayer()->image).fillRect(d->rect(), QColor(200, 60, 40));
        d->notifyPixelsChanged(d->activeLayer(), d->rect());
        canvas->setZoom(1);
        tools->select(ToolId::RectSelect);
        settle();
        drag(canvas, {QPointF(10, 10), QPointF(30, 25), QPointF(60, 40)});
        const QImage view = canvas->viewport()->grab().toImage();
        const QRectF v = canvas->imageToView(QRectF(10, 10, 50, 30));
        const int right = int(std::lround(v.right())), bottom = int(std::lround(v.bottom())), midY = int(v.center().y());
        const int midX = int(v.center().x());
        // El interior, lavanda de Paint.NET sobre el rojo; el contorno, sus hormigas blancas sobre la
        // línea negra.
        auto ant = [&](int x, int y) {
            const QColor c(view.pixel(x, y));
            return c == QColor(Qt::black) || c == QColor(Qt::white);
        };
        auto tinted = [&](int x, int y) {
            const QColor c(view.pixel(x, y));
            return !ant(x, y) && c.blue() > 50 && c.red() < 195 && c.red() > 150;
        };
        auto layerColor = [&](int x, int y) { return QColor(view.pixel(x, y)) == QColor(200, 60, 40); };
        CHECK(tinted(right - 1, midY) && layerColor(right + 1, midY));
        CHECK(tinted(midX, bottom - 1) && layerColor(midX, bottom + 1));
        CHECK(!layerColor(right, midY) && ant(right, midY));
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        settle();
    }

    // Seleccionando, la rueda desplaza la vista y la selección sigue al puntero sobre la imagen.
    {
        canvas->setZoom(4);
        canvas->scrollByView(canvas->imageToView(QPointF(40, 40)) - QRectF(canvas->viewport()->rect()).center());
        tools->select(ToolId::RectSelect);
        settle();
        QWidget* vp = canvas->viewport();
        auto mouse = [&](QEvent::Type type, const QPointF& img, Qt::MouseButton b, Qt::MouseButtons bs) {
            const QPointF p = canvas->imageToView(img);
            QMouseEvent e(type, p, vp->mapToGlobal(p), b, bs, Qt::NoModifier);
            QApplication::sendEvent(vp, &e);
        };
        mouse(QEvent::MouseButtonPress, QPointF(30, 30), Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, QPointF(40, 40), Qt::NoButton, Qt::LeftButton);
        const QPointF at = canvas->imageToView(QPointF(40, 40));
        const int before = canvas->document()->selection().bounds().height();
        QWheelEvent wheel(at, vp->mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::LeftButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(vp, &wheel);
        settle();
        const int after = canvas->document()->selection().bounds().height();
        QMouseEvent release(QEvent::MouseButtonRelease, at, vp->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(vp, &release);
        settle();
        CHECK(after > before);
        findAction(&w, QStringLiteral("Anular la selección"))->trigger();
        canvas->zoomToWindow();
        settle();
    }

    // Al mover píxeles con zum, repintar solo lo que cambia deja el fondo de alrededor igual que
    // al repintarlo todo (antes se corría un píxel).
    {
        Document* d = canvas->document();
        QImage& bg = d->activeLayer()->image;
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 120; ++x)
                bg.setPixel(x, y, ((x / 3 + y / 2) % 2) ? qRgba(20, 20, 160, 255) : qRgba(240, 200, 30, 255));
        d->notifyPixelsChanged(d->activeLayer(), QRect(0, 0, 120, 120));
        canvas->setZoom(2.33);
        canvas->scrollByView(canvas->imageToView(QPointF(60, 60)) - QRectF(canvas->viewport()->rect()).center());
        settle();
        const QImage before = canvas->viewport()->grab().toImage();
        const QRect dirty = canvas->imageToView(QRectF(40, 40, 30, 30)).toAlignedRect();
        QPixmap partial = QPixmap::fromImage(before);
        canvas->viewport()->render(&partial, dirty.topLeft(), QRegion(dirty), QWidget::DrawChildren);
        CHECK(partial.toImage() == canvas->viewport()->grab().toImage());
        canvas->zoomToWindow();
        settle();
    }

    // Capas: al arrastrar una, la fila sigue al ratón, las demás le dejan sitio y queda donde se
    // suelta.
    if (auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>()) {
        Document* d = canvas->document();
        while (d->layerCount() < 3)
            findAction(&w, QStringLiteral("Agregar nueva capa"))->trigger();
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < Animations::kListMove + 60)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
        const int n = d->layerCount();
        QList<const Layer*> before;
        for (int i = 0; i < n; ++i)
            before << d->layer(i);
        QWidget* vp = list->viewport();
        const QRect r0 = list->visualRect(list->model()->index(0, 0)), r2 = list->visualRect(list->model()->index(2, 0));
        auto send = [vp](QEvent::Type type, QPoint p, Qt::MouseButton b, Qt::MouseButtons bs) {
            QMouseEvent e(type, QPointF(p), vp->mapToGlobal(QPointF(p)), b, bs, Qt::NoModifier);
            QApplication::sendEvent(vp, &e);
        };
        send(QEvent::MouseButtonPress, r0.center(), Qt::LeftButton, Qt::LeftButton);
        for (int y = r0.center().y(); y <= r2.center().y(); y += 4)
            send(QEvent::MouseMove, QPoint(r0.center().x(), y), Qt::NoButton, Qt::LeftButton);
        CHECK(list->findChild<QLabel*>() != nullptr);
        send(QEvent::MouseButtonRelease, QPoint(r0.center().x(), r2.center().y()), Qt::LeftButton, Qt::NoButton);
        settle();
        // La de arriba del todo pasa a la tercera fila; las dos de debajo suben una.
        CHECK(d->layer(n - 3) == before[n - 1] && d->layer(n - 1) == before[n - 2] && d->layer(n - 2) == before[n - 3]);
        CHECK(list->findChild<QLabel*>() == nullptr);
        d->undoStack()->undo();
        settle();
    }

    // Tamaño de letra: con el campo enfocado tras un clic, los botones − y + también cambian el
    // número que se ve.
    {
        tools->select(ToolId::Text);
        settle();
        QComboBox* size = nullptr;
        for (QComboBox* c : w.findChildren<QComboBox*>())
            if (c->findText(QStringLiteral("288")) >= 0 && c->isVisible())
                size = c;
        CHECK(size);
        if (size) {
            QToolButton* plus = nullptr;
            for (QToolButton* b : size->parentWidget()->findChildren<QToolButton*>())
                if (b->toolTip() == QLatin1String("Aumentar"))
                    plus = b;
            CHECK(plus);
            size->lineEdit()->setFocus();
            settle();
            const QString before = size->currentText();
            if (plus)
                plus->click();
            settle();
            CHECK(size->currentText() != before && size->currentText() == QString::number(state->tools().fontSize));
        }
    }

    // Fuente escrita a mano: un clic fuera la aplica (antes volvía a la de antes). La lista lleva
    // barra de desplazamiento.
    if (auto* font = w.findChild<FontChooser*>()) {
        CHECK(font->style()->styleHint(QStyle::SH_ComboBox_Popup, nullptr, font) == 0);
        const QString target = font->itemText(font->count() > 1 ? 1 : 0);
        if (font->currentText() == target && font->count() > 2)
            font->setCurrentIndex(2);
        QLineEdit* edit = font->lineEdit();
        QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(5, 5), edit->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton,
                        Qt::NoModifier);
        QApplication::sendEvent(edit, &dbl);
        CHECK(font->isEditingName());
        edit->setText(target);
        QWidget* vp = canvas->viewport();
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), vp->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(vp, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(5, 5), vp->mapToGlobal(QPointF(5, 5)), Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(vp, &release);
        settle();
        CHECK(!font->isEditingName() && font->currentText() == target && state->tools().fontFamily == font->currentFont().family());
        tools->select(ToolId::RectSelect);
        settle();
    }

    // Desde la 1.3.2, los diálogos de archivos del sistema por defecto (los de Kaint y Qt, en Configuración).
    CHECK(!QApplication::testAttribute(Qt::AA_DontUseNativeDialogs));
    CHECK(!Icons::system({"edit-undo"}).isNull());

    // Cursores con miniatura: la flecha del tema de cursores del sistema (XCursor) con la
    // miniatura al lado, o la de Kaint si no hay tema. Este puntero está animado: dos fotogramas,
    // de 50 y 70 ms.
    {
        QTemporaryDir icons;
        QDir().mkpath(icons.filePath(QStringLiteral("Prueba/cursors")));
        QByteArray file("Xcur");
        auto u32 = [&file](quint32 v) { file.append(reinterpret_cast<const char*>(&v), 4); };
        const quint32 side = 24, chunk = 36 + side * side * 4;
        u32(16); u32(0x10000); u32(2);
        u32(0xfffd0002); u32(side); u32(16 + 24);
        u32(0xfffd0002); u32(side); u32(16 + 24 + chunk);
        for (const quint32 delay : {50u, 70u}) {
            u32(36); u32(0xfffd0002); u32(side); u32(1); u32(side); u32(side); u32(5); u32(4); u32(delay);
            for (quint32 y = 0; y < side; ++y)
                for (quint32 x = 0; x < side; ++x)
                    u32(x >= 5 && y >= 4 && x - 5 <= (y - 4) / 2 && y < 20 ? 0xff1e78dcu : 0u);
        }
        QFile out(icons.filePath(QStringLiteral("Prueba/cursors/left_ptr")));
        CHECK(out.open(QIODevice::WriteOnly) && out.write(file) == file.size());
        out.close();
        const QByteArray oldPath = qgetenv("XCURSOR_PATH"), oldTheme = qgetenv("XCURSOR_THEME");
        qputenv("XCURSOR_PATH", QFile::encodeName(icons.path()));
        qputenv("XCURSOR_THEME", "Prueba");
        const QList<SystemCursors::Image> sys = SystemCursors::load(SystemCursors::Shape::Arrow, Icons::cursorSize());
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
        CHECK(sys.size() == 2 && !sys.first().image.isNull() && sys.first().hotSpot == QPoint(5, 4) * Icons::cursorSize() / int(side));
        CHECK(sys.size() == 2 && sys.at(0).delay == 50 && sys.at(1).delay == 70);
        auto mini = [](QPainter& p, const QRectF& r) { p.fillRect(r, Qt::green); };
        const QCursor withSystem = Icons::miniCursor(QStringLiteral("prueba-sistema"), mini);
        CHECK(withSystem.hotSpot() == QPoint(5, 4) * Icons::cursorSize() / int(side));
        const QImage img = withSystem.pixmap().toImage();
        bool blue = false, green = false;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                const QColor c(img.pixel(x, y));
                blue = blue || (c.blue() > 200 && c.red() < 60 && qAlpha(img.pixel(x, y)) > 200);
                green = green || (c.green() > 200 && c.red() < 60 && qAlpha(img.pixel(x, y)) > 200);
            }
        CHECK(blue && green);
        // Sus fotogramas, para que el lienzo los vaya cambiando (el primero, el mismo cursor).
        const QList<Icons::CursorFrame> frames = Icons::cursorFrames(withSystem);
        CHECK(frames.size() == 2 && frames.at(0).delay == 50 && frames.at(1).delay == 70);
        CHECK(!frames.isEmpty() && frames.first().cursor.pixmap().cacheKey() == withSystem.pixmap().cacheKey());
        Icons::setSystemPointer(false);
        const QCursor drawn = Icons::miniCursor(QStringLiteral("prueba-sistema"), mini);
        CHECK(drawn.hotSpot() == QPoint(0, 0) && Icons::cursorFrames(drawn).isEmpty());
        Icons::setSystemPointer(true);
#else
        CHECK(sys.isEmpty());
#endif
        qputenv("XCURSOR_PATH", oldPath);
        qputenv("XCURSOR_THEME", oldTheme);
    }

    // Estilo de la interfaz como Paint.NET: ventanas sin borde, sin ir al principio ni al final en
    // Historial, Colores sin selector de ranura ni brillo y «Más >>» junto a la rueda; al volver,
    // todo como antes.
    {
        auto* colors = w.findChild<ColorsPanel*>();
        auto* moreButton = colors ? colors->findChild<QPushButton*>(QStringLiteral("ColorsMoreButton")) : nullptr;
        auto* target = colors ? colors->findChild<QComboBox*>() : nullptr;
        QToolButton* first = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>())
            if (b->toolTip() == QLatin1String("Volver al principio"))
                first = b;
        CHECK(moreButton && target && first);
        // En la vista compacta.
        if (moreButton && moreButton->isChecked())
            moreButton->click();
        const Theme::Scheme scheme = Theme::current();
        Theme::setLook(Theme::Look::PaintNet);
        Theme::apply(scheme);
        settle();
        CHECK(Theme::paintNetLook() && Theme::active().radius == 0 && Theme::active().paintNet);
        CHECK(qApp->styleSheet().contains(QStringLiteral("ColorsMoreButton")));
        if (moreButton && target && first) {
            // Ir al principio y al final del historial se muestran según la configuración (de fábrica,
            // también con el aspecto de Paint.NET).
            CHECK(moreButton->text() == QStringLiteral("Más >>") && !target->isVisibleTo(colors) && !first->isHidden());
        }
        CHECK(QApplication::style()->styleHint(QStyle::SH_UnderlineShortcut) == 0);
        Theme::setLook(Theme::Look::Kaint);
        Theme::apply(scheme);
        settle();
        CHECK(!Theme::paintNetLook() && !qApp->styleSheet().contains(QStringLiteral("ColorsMoreButton")));
        if (moreButton && target && first)
            CHECK(moreButton->text() == QStringLiteral("Más »") && target->isVisibleTo(colors) && !first->isHidden());
    }

    // Letras de acceso: como en Windows, sin subrayar salvo con Alt (o siempre, en Configuración).
    {
        QStyle* style = QApplication::style();
        CHECK(style->styleHint(QStyle::SH_UnderlineShortcut) == 0);
        QKeyEvent altDown(QEvent::KeyPress, Qt::Key_Alt, Qt::AltModifier);
        QApplication::sendEvent(&w, &altDown);
        CHECK(style->styleHint(QStyle::SH_UnderlineShortcut) == 1);
        QKeyEvent altUp(QEvent::KeyRelease, Qt::Key_Alt, Qt::NoModifier);
        QApplication::sendEvent(&w, &altUp);
        CHECK(style->styleHint(QStyle::SH_UnderlineShortcut) == 0);
        Theme::setUnderlineShortcuts(true);
        CHECK(style->styleHint(QStyle::SH_UnderlineShortcut) == 1);
        Theme::setUnderlineShortcuts(false);
    }

    // Bienvenida del primer inicio: el logo, la versión, el autor con el botón de donar, y el
    // tema, el estilo, el idioma y Rich Presence; el tema y el estilo se ven al momento.
    {
        AppSettings start;
        start.language = QStringLiteral("es");
        start.uiStyle = 0;
        start.cursorStyle = 0;
        WelcomeDialog welcome(start);
        welcome.show();
        settle();
        const QList<QComboBox*> combos = welcome.findChildren<QComboBox*>();
        // Tema, estilo, cursores, idioma y (fuera de Windows) el sistema de complementos de Paint.NET.
        CHECK(combos.size() == (PdnBridge::runtimeSelectable() ? 5 : 4) && welcome.findChild<QCheckBox*>()
              && welcome.findChild<WaveLabel*>());
        bool donate = false;
        for (QToolButton* b : welcome.findChildren<QToolButton*>())
            donate = donate || b->text().contains(QStringLiteral("Donar"));
        CHECK(donate);
        AppSettings previewed;
        bool previewSent = false;
        QObject::connect(&welcome, &WelcomeDialog::previewRequested, &welcome, [&](const AppSettings& s) {
            previewed = s;
            previewSent = true;
        });
        for (QComboBox* c : combos)
            if (c->findData(1) >= 0 && c->count() == 2) {
                c->setCurrentIndex(1);
                emit c->activated(1);
            }
        CHECK(previewSent && previewed.uiStyle == 1 && welcome.settings().uiStyle == 1 && previewed.cursorStyle == 1);
        welcome.close();
    }

    // Breeze (su ToolsAreaManager) pide QMainWindow::menuBar() al pulir la ventana: los menús y
    // la barra principal no se deben perder.
    {
        struct BreezeLike : QObject {
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Polish)
                    if (auto* window = qobject_cast<QMainWindow*>(watched))
                        window->menuBar();
                return false;
            }
        } breeze;
        qApp->installEventFilter(&breeze);
        MainWindow second;
        second.show();
        settle();
        qApp->removeEventFilter(&breeze);
        CHECK(second.menuWidget() && second.menuWidget()->objectName() == QLatin1String("TopRow"));
        auto* mainBar = second.findChild<QToolBar*>(QStringLiteral("MainToolBar"));
        CHECK(mainBar && mainBar->isVisible() && mainBar->height() > 0);
    }

    // Archivo > Editor de GIF > Estudio: otra vista de la imagen (cada capa, un fotograma con su
    // duración en el nombre); cada cambio es un paso del historial y se vuelve con la misma opción.
    {
        QAction* gifAction = findAction(&w, QStringLiteral("Estudio"));
        auto* gif = w.findChild<GifEditor*>();
        CHECK(gifAction && gif);
        if (gifAction && gif) {
            Document* current = canvas->document();
            const int layersBefore = current->layerCount();
            const int stepsBefore = current->undoStack()->index();
            gifAction->trigger();
            settle();
            CHECK(gif->isVisible() && gifAction->isChecked() && gif->document() == current);
            // En el teléfono (compacto): cabe en 412 px y la biblioteca sale en la hoja de abajo.
            {
                gif->setCompact(true);
                settle();
                CHECK(gif->isCompact() && gif->minimumSizeHint().width() <= 412);
                QToolButton* media = nullptr;
                for (QToolButton* b : gif->findChildren<QToolButton*>())
                    if (b->toolTip() == QStringLiteral("Medios e historial"))
                        media = b;
                auto* tabs = gif->findChild<QTabWidget*>();
                CHECK(media && media->isVisible() && tabs && !tabs->isVisible());
                if (media && tabs) {
                    media->click();
                    waitMs(300);
                    CHECK(tabs->isVisible() && tabs->parentWidget() && tabs->parentWidget()->objectName() == QStringLiteral("GifSheet"));
                }
                gif->setCompact(false);
                settle();
                CHECK(!gif->isCompact() && tabs && tabs->isVisible() && qobject_cast<QSplitter*>(tabs->parentWidget()));
            }
            CHECK(gif->frameCount() == layersBefore);
            gif->setFrameDelay(0, 250);
            CHECK(gif->frameDelay(0) == 250 && current->layer(0)->props.name.contains(QStringLiteral("(250ms)")));
            gif->duplicateFrame(0);
            CHECK(gif->frameCount() == layersBefore + 1 && gif->frameDelay(1) == 250);
            gif->moveFrame(0, gif->frameCount() - 1);
            CHECK(gif->frameDelay(gif->frameCount() - 1) == 250);
            CHECK(gif->totalTime() >= 500 && gif->frameStart(1) == gif->frameEnd(0));
            gif->seek(gif->frameStart(1));
            CHECK(gif->selectedFrame() == 1);
            // Pistas: una nueva, vacía, y un fotograma movido a ella empieza en 0 y se ve encima.
            {
                const int before = gif->trackCount();
                gif->addTrack();
                CHECK(gif->trackCount() == before + 1 && gif->activeTrack() == before);
                CHECK(gif->framesOfTrack(before).isEmpty());
                // Un fotograma llevado a la pista nueva más adelante: empieza ahí (con espacio delante).
                gif->placeFrame(gif->frameCount() - 1, before, 300);
                const QList<int> moved = gif->framesOfTrack(before);
                CHECK(moved.size() == 1 && gif->frameStart(moved.first()) == 300);
                current->undoStack()->undo();
            }
            // El punto clave global pone todos los valores en el cabezal (y quitarlo, los quita).
            gif->selectFrame(0);
            gif->toggleGlobalKey();
            CHECK(gif->hasKeyAtPlayhead() && gif->motion(0).tracks[Motion::Opacity].animated());
            gif->toggleGlobalKey();
            CHECK(!gif->hasKeyAtPlayhead() && gif->motion(0).isEmpty());
            current->undoStack()->undo();
            current->undoStack()->undo();
            CHECK(current->undoStack()->index() == stepsBefore + 3);
            if (current->undoStack()->index() != stepsBefore + 3)
                std::printf("pasos: %d -> %d (índice %d)\n", stepsBefore, int(current->undoStack()->count()), int(current->undoStack()->index()));
            current->undoStack()->undo();
            current->undoStack()->undo();
            current->undoStack()->undo();
            CHECK(current->layerCount() == layersBefore && !current->layer(0)->props.name.contains(QStringLiteral("ms)")));

            // Ctrl+C / Ctrl+V copian y pegan fotogramas (no un pegado flotante en la capa oculta
            // que quedaba al volver), Mayús+clic elige varios y las letras de las herramientas
            // están desactivadas mientras tanto.
            {
                auto key = [](QWidget* target, int k, Qt::KeyboardModifiers mods) {
                    QKeyEvent over(QEvent::ShortcutOverride, k, mods);
                    QApplication::sendEvent(target, &over);
                    QKeyEvent press(QEvent::KeyPress, k, mods);
                    QApplication::sendEvent(target, &press);
                    settle();
                };
                const int steps = current->undoStack()->index();
                gif->selectFrame(0);
                key(gif, Qt::Key_C, Qt::ControlModifier);
                const QMimeData* clip = QApplication::clipboard()->mimeData();
                CHECK(clip && clip->hasFormat(QString::fromLatin1(GifEditor::clipboardMimeType())));
                key(gif, Qt::Key_V, Qt::ControlModifier);
                CHECK(gif->frameCount() == layersBefore + 1 && gif->selectedFrame() == 1);
                // Edición > Pegar (el menú) también pega fotogramas.
                if (QAction* pasteAction = findAction(&w, QStringLiteral("Pegar")))
                    pasteAction->trigger();
                CHECK(gif->frameCount() == layersBefore + 2);
                gif->selectFrame(0);
                gif->selectFrameRange(2);
                CHECK(gif->selectedFrames() == (QList<int>{0, 1, 2}));
                key(gif, Qt::Key_D, Qt::ControlModifier);
                CHECK(gif->frameCount() == layersBefore + 5);
                key(gif, Qt::Key_Delete, Qt::NoModifier);
                CHECK(gif->frameCount() == layersBefore + 2);
                bool toolKeyEnabled = false;
                for (QAction* a : w.actions())
                    if (a->shortcut() == QKeySequence(Qt::Key_M) || a->shortcut() == QKeySequence(Qt::Key_E))
                        toolKeyEnabled = toolKeyEnabled || a->isEnabled();
                CHECK(!toolKeyEnabled);
                if (QAction* selectAll = findAction(&w, QStringLiteral("Seleccionar todo")))
                    CHECK(!selectAll->isEnabled());
                while (current->undoStack()->index() > steps)
                    current->undoStack()->undo();
                CHECK(current->layerCount() == layersBefore && current->selection().isEmpty());
            }

            // Puntos clave (como en Filmora): dos rombos de posición, el de la derecha arrastrado
            // más allá del final alarga el fotograma, y «Convertir en fotogramas» lo parte.
            {
                const int steps = current->undoStack()->index();
                gif->selectFrame(0);
                const int delay = gif->frameDelay(0);
                Motion::Clip clip;
                clip.tracks[Motion::PosX].setKey(0, 0);
                clip.tracks[Motion::PosX].setKey(delay / 2 / 10 * 10, 30);
                clip.stepMs = 20;
                gif->setMotion(0, clip, QStringLiteral("prueba"));
                CHECK(gif->motion(0) == clip && current->undoStack()->index() == steps + 1);
                CHECK(gif->motion(0).keyTimes().size() == 2);
                gif->selectKeyTime(clip.keyTimes().last());
                CHECK(gif->localTime() == clip.keyTimes().last());
                gif->moveKeyTime(clip.keyTimes().last(), delay + 200);
                CHECK(gif->frameDelay(0) >= delay + 200 && gif->motion(0).lastKeyTime() == delay + 200);
                const int framesBefore = gif->frameCount();
                gif->bakeMotion(0);
                CHECK(gif->frameCount() > framesBefore + 5 && !gif->motion(0).animated());
                while (current->undoStack()->index() > steps)
                    current->undoStack()->undo();
                CHECK(current->layerCount() == layersBefore && !current->layer(0)->props.motion);
            }
            gifAction->trigger();
            settle();
            CHECK(!gif->isVisible() && !gifAction->isChecked() && canvas->isVisible());
            bool toolKeyEnabled = false;
            for (QAction* a : w.actions())
                if (a->shortcut() == QKeySequence(Qt::Key_M))
                    toolKeyEnabled = toolKeyEnabled || a->isEnabled();
            CHECK(toolKeyEnabled);

            // Un espacio vacío delante de un fotograma (en la línea de tiempo se elige con un clic y
            // su «x» lo quita): quitarlo lo pone a 0 y el fotograma empieza donde acaba el anterior.
            gifAction->trigger();
            settle();
            const int gapSteps = current->undoStack()->index();
            gif->duplicateFrame(0);
            gif->setFrameTimings({{1, {300, gif->frameDelay(1)}}}, false);
            CHECK(gif->frameGap(1) == 300 && gif->frameStart(1) == gif->frameEnd(0) + 300);
            gif->setFrameTimings({{1, {0, gif->frameDelay(1)}}}, false);
            CHECK(gif->frameGap(1) == 0 && gif->frameStart(1) == gif->frameEnd(0));
            // Nombre y altura propios de una pista.
            gif->setTrackName(0, QStringLiteral("Fondo"));
            gif->setTrackHeight(0, 120);
            CHECK(gif->trackName(0) == QLatin1String("Fondo") && gif->trackHeight(0) == 120);
            gif->setTrackName(0, QString());
            gif->setTrackHeight(-1, 80);
            while (current->undoStack()->index() > gapSteps)
                current->undoStack()->undo();
            gifAction->trigger();
            settle();
        }
    }

    // Archivo > Editor de GIF > Clásico: los fotogramas en tarjetas, a pantalla completa; Estudio
    // pasa del uno al otro y la misma opción vuelve al editor de imágenes.
    {
        QAction* classicAction = findAction(&w, QStringLiteral("Clásico"));
        QAction* studioAction = findAction(&w, QStringLiteral("Estudio"));
        auto* classic = w.findChild<GifClassicEditor*>();
        auto* studio = w.findChild<GifEditor*>();
        CHECK(classicAction && studioAction && classic && studio);
        if (classicAction && studioAction && classic && studio) {
            classicAction->trigger();
            settle();
            CHECK(classic->isVisible() && classicAction->isChecked() && classic->document() == canvas->document());
            CHECK(!studio->isVisible() && !studioAction->isChecked());
            studioAction->trigger();
            settle();
            CHECK(studio->isVisible() && !classic->isVisible() && studioAction->isChecked() && !classicAction->isChecked());
            studioAction->trigger();
            settle();
            CHECK(!studio->isVisible() && !classic->isVisible() && canvas->isVisible());
        }
    }

    // Vista girada (Alt + rueda, Ver > Girar la vista): el centro se queda, un punto a la derecha del
    // centro en pantalla es, en la vista sin girar, uno encima (90°), y se pinta sin fallar.
    {
        canvas->setViewRotation(90);
        CHECK(std::abs(canvas->viewRotation() - 90) < 1e-9);
        // La barra de estado dice cuántos grados (y sin girar, no se ve).
        auto* rotation = w.findChild<QToolButton*>(QStringLiteral("RotationButton"));
        CHECK(rotation && rotation->isVisible() && rotation->text() == QStringLiteral("90°"));
        const QPointF c = QRectF(canvas->viewport()->rect()).center();
        const QPointF right = canvas->toLogical(c + QPointF(50, 0));
        CHECK(std::abs(right.x() - c.x()) < 0.01 && std::abs(right.y() - (c.y() - 50)) < 0.01);
        canvas->viewport()->repaint();
        QWheelEvent wheel(c, canvas->viewport()->mapToGlobal(c), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::AltModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas->viewport(), &wheel);
        CHECK(std::abs(canvas->viewRotation() - 75) < 1e-9);
        canvas->setViewRotation(0);
        CHECK(rotation && !rotation->isVisible());
        CHECK(canvas->toLogical(QPointF(10, 20)) == QPointF(10, 20));
    }

    // El programa personalizado: el icono y el nombre propios, y de vuelta a los de Kaint.
    {
        QTemporaryDir dir;
        QImage square(32, 32, QImage::Format_ARGB32);
        square.fill(QColor(10, 200, 30));
        const QString file = dir.filePath(QStringLiteral("icono.png"));
        CHECK(square.save(file));
        Icons::setProgram(file, QStringLiteral("  Mi Paint  "));
        CHECK(Icons::programTitle() == QStringLiteral("Mi Paint"));
        CHECK(Icons::app().pixmap(32).toImage().pixelColor(16, 16) == QColor(10, 200, 30));
        Icons::setProgram(QString(), QString());
        CHECK(Icons::programTitle() == QStringLiteral("Kaint") && Icons::app().pixmap(32).toImage() == Icons::kaint().pixmap(32).toImage());
    }

    // Exportar la animación como vídeo (con FFmpeg, si está): MP4 y WebM con la duración de los
    // fotogramas y las repeticiones.
    if (!GifExport::ffmpegPath().isEmpty()) {
        QTemporaryDir dir;
        QList<Gif::Frame> frames;
        for (int i = 0; i < 4; ++i) {
            Gif::Frame f;
            f.image = QImage(31, 17, QImage::Format_ARGB32);
            f.image.fill(QColor::fromHsv(i * 80, 200, 220, i == 0 ? 0 : 255));
            f.delayMs = 100;
            frames << f;
        }
        GifExport::VideoOptions options;
        options.repeat = 2;
        options.scale = 2;
        QString error;
        for (GifExport::Format format : {GifExport::Format::Mp4, GifExport::Format::WebM}) {
            // (Un FFmpeg sin códec para WebM, como el de Gentoo sin libvpx, lo dice en vez de fallar.)
            if (!GifExport::canEncode(format)) {
                QString why;
                CHECK(!GifExport::encode(frames, format, dir.filePath(QStringLiteral("no.webm")), 0, 90, options, nullptr, &why)
                      && !why.isEmpty());
                continue;
            }
            const QString path = dir.filePath(QStringLiteral("salida.") + GifExport::extension(format));
            const bool ok = GifExport::encode(frames, format, path, 0, 90, options, nullptr, &error);
            if (!ok)
                std::printf("Exportar %s: %s\n", qPrintable(GifExport::extension(format)), qPrintable(error));
            CHECK(ok && QFileInfo(path).size() > 200);
        }
        const QString webp = dir.filePath(QStringLiteral("salida.webp"));
        CHECK(GifExport::encode(frames, GifExport::Format::WebP, webp, 0, 90, options, nullptr, &error) && QFileInfo(webp).size() > 100);
    } else {
        std::printf("Se omite exportar vídeo: no está FFmpeg\n");
    }

    std::printf("Historial: %d pasos · capas: %d\n", int(doc->undoStack()->count()), doc->layerCount());
    if (g_failures == 0)
        std::printf("La prueba de humo de la interfaz pasó.\n");
    std::fflush(stdout);
    return g_failures == 0 ? 0 : 1;
}

#include "app/GraphicsInfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QSettings>
#include <QSysInfo>
#include <QWidget>

#ifdef KAINT_HAVE_GPU_CANVAS
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#endif

#ifdef Q_OS_WIN
#include <windows.h>
#include <dxgi1_6.h>
#endif

#include <algorithm>
#include <cstring>

namespace Graphics {

namespace {

bool g_startupHardware = false;
Device g_startupDevice = Device::SystemDefault;
bool g_preview = false;
bool g_startupAdvancedColor = false;
bool g_canvasActive = false;
QString g_canvasError;
QString g_canvasFormat;
Probe g_probe;

bool rawFlag(int argc, char** argv, const char* name)
{
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], name) == 0 || std::strncmp(argv[i], name, std::strlen(name)) == 0)
            return true;
    return false;
}

#ifdef Q_OS_WIN
template <typename T>
void release(T*& p)
{
    if (p) {
        p->Release();
        p = nullptr;
    }
}

using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);

IDXGIFactory1* createFactory()
{
    static HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
    if (!dxgi)
        return nullptr;
    auto create = reinterpret_cast<CreateFactory>(reinterpret_cast<void*>(GetProcAddress(dxgi, "CreateDXGIFactory1")));
    IDXGIFactory1* factory = nullptr;
    if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
        return nullptr;
    return factory;
}

QString adapterDescription(IDXGIAdapter1* adapter)
{
    DXGI_ADAPTER_DESC1 desc{};
    if (!adapter || FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
        return {};
    return QString::fromWCharArray(desc.Description).trimmed();
}
#endif

} // namespace

void prepare(int argc, char** argv)
{
    // Las capturas de muestra, sin pantalla (offscreen): con el procesador. Con QT_QPA_PLATFORM=windows
    // (o xcb...), la captura sale de una ventana de verdad y el lienzo puede usar la GPU.
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    g_preview = rawFlag(argc, argv, "--screenpreview")
                && (platform.isEmpty() || platform.startsWith("offscreen") || platform.startsWith("minimal"));
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, QStringLiteral("Kaint"), QStringLiteral("Kaint"));
#if defined(KAINT_ANDROID)
    // kaint.app: de fábrica, con el procesador (OpenGL ES en los teléfonos aún no se ha probado bastante).
    constexpr bool kDefaultHardware = false;
#else
    // Escritorio (1.3.2): de fábrica, con el procesador, como en la 1.2.1. Con OpenGL, el controlador
    // de la GPU se queda con mucha memoria al abrir Kaint (en Windows, de 34 MB a 185 MB en el
    // administrador de tareas; en Linux con Mesa carga además LLVM y sus búferes, y Kaint pasaba de
    // unos 135 MB a 210 MB o mucho más) y Qt compone toda la ventana con OpenGL, que en las GPU AMD va
    // a tirones. Quien venía de la 1.3.1 (activada sin elegirla) la recibe desactivada una vez; se
    // puede volver a activar en Configuración › Gráficos.
    constexpr bool kDefaultHardware = false;
    if (!g_preview && !s.contains(QStringLiteral("settings/defaults132"))) {
        s.setValue(QStringLiteral("settings/hardwareAcceleration"), false);
        s.setValue(QStringLiteral("settings/defaults132"), true);
    }
#endif
    g_startupHardware = !g_preview && s.value(QStringLiteral("settings/hardwareAcceleration"), kDefaultHardware).toBool();
    g_startupDevice = Device(std::clamp(s.value(QStringLiteral("settings/renderDevice"), 0).toInt(), 0, 3));
    g_startupAdvancedColor = s.value(QStringLiteral("settings/advancedColor"), false).toBool();
    // El lienzo puede pasar a otra ventana (pestañas sueltas, pantalla completa): con los contextos
    // compartidos, las texturas no se pierden por el camino.
    if (g_startupHardware && g_startupDevice != Device::Cpu)
        QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS) && !defined(KAINT_ANDROID)
    // Equipos con dos GPU (Mesa): la dedicada o la integrada, si no se eligió ya fuera de Kaint.
    if (g_startupHardware && qEnvironmentVariableIsEmpty("DRI_PRIME")) {
        if (g_startupDevice == Device::Performance)
            qputenv("DRI_PRIME", "1");
        else if (g_startupDevice == Device::PowerSaving)
            qputenv("DRI_PRIME", "0");
    }
#endif
#if !defined(KAINT_ANDROID)
    // Qt Multimedia (la intro, los fondos de vídeo): su FFmpeg prueba VA-API, Vulkan, CUDA... para
    // decodificar con la GPU, y eso carga el controlador (Mesa + LLVM en Linux) aunque el lienzo vaya
    // por el procesador; se queda cargado hasta cerrar Kaint. Con la aceleración desactivada, los
    // vídeos se decodifican con el procesador. Quien fije estas variables fuera de Kaint manda.
    if (!g_startupHardware) {
        for (const char* var : {"QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "QT_FFMPEG_ENCODING_HW_DEVICE_TYPES"}) {
            if (!qEnvironmentVariableIsSet(var))
                qputenv(var, "none");
        }
    }
#endif
}

bool startupHardware()
{
    return g_startupHardware;
}

Device startupDevice()
{
    return g_startupDevice;
}

const Probe& probe()
{
    if (g_probe.tried)
        return g_probe;
    g_probe.tried = true;
#ifdef KAINT_HAVE_GPU_CANVAS
    const QString platform = QGuiApplication::platformName();
    if (platform == QLatin1String("offscreen") || platform == QLatin1String("minimal") || g_preview) {
        g_probe.error = QCoreApplication::translate("Graphics", "Sin pantalla real (captura de muestra).");
        return g_probe;
    }
    QOpenGLContext context;
    if (!context.create()) {
        g_probe.error = QCoreApplication::translate("Graphics", "No se pudo crear un contexto de OpenGL.");
        return g_probe;
    }
    QOffscreenSurface surface;
    surface.setFormat(context.format());
    surface.create();
    if (!surface.isValid() || !context.makeCurrent(&surface)) {
        g_probe.error = QCoreApplication::translate("Graphics", "No se pudo activar OpenGL.");
        return g_probe;
    }
    QOpenGLFunctions* f = context.functions();
    g_probe.renderer = QString::fromLatin1(reinterpret_cast<const char*>(f->glGetString(GL_RENDERER))).trimmed();
    g_probe.version = QString::fromLatin1(reinterpret_cast<const char*>(f->glGetString(GL_VERSION))).trimmed();
    const QSurfaceFormat format = context.format();
    context.doneCurrent();
    // OpenGL 2.0 o OpenGL ES 2.0 como mínimo (sombreadores); el «GDI Generic» de Windows (1.1), no.
    if (format.majorVersion() < 2) {
        g_probe.error = QCoreApplication::translate("Graphics", "OpenGL %1 es demasiado antiguo (hace falta 2.0).").arg(g_probe.version);
        return g_probe;
    }
    // OpenGL hecho por el procesador (llvmpipe, el de Microsoft...): así el lienzo iría más lento
    // que dibujándolo Kaint directamente.
    const QString renderer = g_probe.renderer.toLower();
    for (const char* software : {"llvmpipe", "softpipe", "software rasterizer", "swiftshader", "gdi generic", "basic render"}) {
        if (renderer.contains(QLatin1String(software))) {
            g_probe.error = QCoreApplication::translate("Graphics", "OpenGL funciona por software (%1), sin la GPU.").arg(g_probe.renderer);
            return g_probe;
        }
    }
    g_probe.ok = true;
#else
    g_probe.error = QCoreApplication::translate("Graphics", "Kaint se compiló sin OpenGL.");
#endif
    return g_probe;
}

bool useGpu()
{
    if (!g_startupHardware || g_startupDevice == Device::Cpu)
        return false;
    return probe().ok;
}

void setCanvasActive(bool on, const QString& error)
{
    g_canvasActive = on;
    if (!error.isEmpty())
        g_canvasError = error;
}

bool canvasActive()
{
    return g_canvasActive;
}

QString canvasError()
{
    return g_canvasError;
}

QString adapterName(Device device)
{
#ifdef Q_OS_WIN
    static QString cache[3];
    static bool filled[3] = {false, false, false};
    const int i = std::clamp(int(device), 0, 2);
    if (filled[i])
        return cache[i];
    filled[i] = true;
    IDXGIFactory1* factory = createFactory();
    if (!factory)
        return {};
    IDXGIFactory6* factory6 = nullptr;
    IDXGIAdapter1* adapter = nullptr;
    if (SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&factory6)))) {
        const DXGI_GPU_PREFERENCE preference = device == Device::Performance   ? DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE
                                               : device == Device::PowerSaving ? DXGI_GPU_PREFERENCE_MINIMUM_POWER
                                                                               : DXGI_GPU_PREFERENCE_UNSPECIFIED;
        for (UINT n = 0; cache[i].isEmpty(); ++n) {
            if (FAILED(factory6->EnumAdapterByGpuPreference(n, preference, __uuidof(IDXGIAdapter1), reinterpret_cast<void**>(&adapter))))
                break;
            cache[i] = adapterDescription(adapter);
            release(adapter);
        }
        release(factory6);
    } else {
        for (UINT n = 0; cache[i].isEmpty() && SUCCEEDED(factory->EnumAdapters1(n, &adapter)); ++n) {
            cache[i] = adapterDescription(adapter);
            release(adapter);
        }
    }
    release(factory);
    return cache[i];
#else
    Q_UNUSED(device);
    return {};
#endif
}

QString cpuName()
{
    static QString name;
    static bool done = false;
    if (done)
        return name;
    done = true;
#if defined(Q_OS_WIN)
    QSettings cpu(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"), QSettings::NativeFormat);
    name = cpu.value(QStringLiteral("ProcessorNameString")).toString().simplified();
#elif defined(Q_OS_LINUX)
    QFile info(QStringLiteral("/proc/cpuinfo"));
    if (info.open(QIODevice::ReadOnly | QIODevice::Text))
        while (!info.atEnd() && name.isEmpty()) {
            const QString line = QString::fromUtf8(info.readLine());
            if (line.startsWith(QLatin1String("model name")) || line.startsWith(QLatin1String("Hardware")))
                name = line.section(QLatin1Char(':'), 1).simplified();
        }
#endif
    if (name.isEmpty())
        name = QSysInfo::currentCpuArchitecture();
    return name;
}

void applyDevicePreference(Device device)
{
#ifdef Q_OS_WIN
    // La misma lista que Configuración › Pantalla › Gráficos de Windows: «GpuPreference=N;» con la ruta
    // del programa (0 lo decide Windows, 1 ahorro de energía, 2 alto rendimiento). Sin preferencia
    // propia, el valor se quita. (QSettings no sirve: las barras de la ruta las toma por subclaves.)
    const std::wstring exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", 0, nullptr, 0,
                        KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &key, nullptr)
        != ERROR_SUCCESS)
        return;
    if (device == Device::Performance || device == Device::PowerSaving) {
        const std::wstring value = device == Device::Performance ? L"GpuPreference=2;" : L"GpuPreference=1;";
        RegSetValueExW(key, exe.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                       DWORD((value.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, exe.c_str());
    }
    RegCloseKey(key);
#else
    Q_UNUSED(device);
#endif
}

DisplayColor displayColor(const QWidget* window)
{
    DisplayColor result;
#ifdef Q_OS_WIN
    if (!window)
        return result;
    const QWidget* top = window->window();
    HMONITOR monitor = MonitorFromWindow(reinterpret_cast<HWND>(top->winId()), MONITOR_DEFAULTTONEAREST);
    IDXGIFactory1* factory = createFactory();
    if (!factory)
        return result;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; !result.known && SUCCEEDED(factory->EnumAdapters1(a, &adapter)); ++a) {
        IDXGIOutput* output = nullptr;
        for (UINT o = 0; !result.known && SUCCEEDED(adapter->EnumOutputs(o, &output)); ++o) {
            IDXGIOutput6* output6 = nullptr;
            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&output6)))) {
                DXGI_OUTPUT_DESC1 desc{};
                if (SUCCEEDED(output6->GetDesc1(&desc)) && desc.Monitor == monitor) {
                    result.known = true;
                    result.bitsPerColor = int(desc.BitsPerColor);
                    result.hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                    // Color avanzado: HDR o la gama amplia con más de 8 bits por canal.
                    result.advancedColor = result.hdr || desc.BitsPerColor > 8;
                }
                release(output6);
            }
            release(output);
        }
        release(adapter);
    }
    release(factory);
#else
    Q_UNUSED(window);
#endif
    return result;
}

bool startupAdvancedColor()
{
    return g_startupAdvancedColor;
}

bool anyAdvancedColorDisplay()
{
#ifdef Q_OS_WIN
    IDXGIFactory1* factory = createFactory();
    if (!factory)
        return false;
    bool found = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; !found && SUCCEEDED(factory->EnumAdapters1(a, &adapter)); ++a) {
        IDXGIOutput* output = nullptr;
        for (UINT o = 0; !found && SUCCEEDED(adapter->EnumOutputs(o, &output)); ++o) {
            IDXGIOutput6* output6 = nullptr;
            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&output6)))) {
                DXGI_OUTPUT_DESC1 desc{};
                if (SUCCEEDED(output6->GetDesc1(&desc)))
                    found = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 || desc.BitsPerColor > 8;
                release(output6);
            }
            release(output);
        }
        release(adapter);
    }
    release(factory);
    return found;
#else
    return false;
#endif
}

bool highBitDepth()
{
    static const bool on = g_startupAdvancedColor && useGpu() && anyAdvancedColorDisplay();
    return on;
}

QString presentFormat()
{
    if (g_canvasActive && !g_canvasFormat.isEmpty())
        return g_canvasFormat;
    // Sin la GPU, Qt presenta la ventana con una imagen de 8 bits por canal en sRGB (en Windows, la
    // de GDI en BGRA).
#ifdef Q_OS_WIN
    return QStringLiteral("BGRA UINT8 sRGB");
#else
    return QStringLiteral("ARGB UINT8 sRGB");
#endif
}

void setCanvasFormat(const QString& format)
{
    g_canvasFormat = format;
}

} // namespace Graphics

cmake_minimum_required(VERSION 3.21)

# Versión y repositorio (version.json)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.json" KAINT_VERSION_JSON)
string(JSON KAINT_VERSION GET "${KAINT_VERSION_JSON}" version)
string(JSON KAINT_REPOSITORY GET "${KAINT_VERSION_JSON}" repository)
string(REGEX REPLACE "^https?://github.com/" "" KAINT_GITHUB "${KAINT_REPOSITORY}")
string(REGEX REPLACE "/$" "" KAINT_GITHUB "${KAINT_GITHUB}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS version.json)

# ID de la aplicación (archivo .desktop, icono, metainfo y Flathub)
set(KAINT_APP_ID "io.github.ssserch.Kaint")

# Rich Presence de Discord (discord.json)
set(KAINT_DISCORD_CLIENT_ID "")
set(KAINT_DISCORD_LARGE_IMAGE "kaint")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/discord.json")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/discord.json" KAINT_DISCORD_JSON)
    string(JSON KAINT_DISCORD_CLIENT_ID ERROR_VARIABLE discord_error GET "${KAINT_DISCORD_JSON}" client_id)
    string(JSON KAINT_DISCORD_LARGE_IMAGE ERROR_VARIABLE discord_error GET "${KAINT_DISCORD_JSON}" large_image)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS discord.json)
endif()
if(NOT KAINT_DISCORD_CLIENT_ID MATCHES "^[0-9]+$")
    message(STATUS "Kaint: Rich Presence de Discord sin configurar (pon el ID de la aplicación en discord.json)")
    set(KAINT_DISCORD_CLIENT_ID "")
endif()

project(Kaint VERSION ${KAINT_VERSION} LANGUAGES CXX C
        DESCRIPTION "Editor de imágenes al estilo Paint.NET para KDE Plasma")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Tipo de compilación" FORCE)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets PrintSupport Network LinguistTools)
# Las rutas de Android de las propiedades del ejecutable son cadenas JSON válidas (sin el aviso de
# Qt al compilar Kaint.APK en C++).
if(COMMAND qt_policy)
    qt_policy(SET QTP0002 NEW)
endif()
find_package(Threads REQUIRED)

# zlib (del sistema o descargada)
find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
    message(STATUS "Kaint: no hay zlib en el sistema; se descarga zlib 1.3.1")
    include(FetchContent)
    FetchContent_Declare(zlib
        URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
        URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SKIP_INSTALL_ALL ON)
    FetchContent_MakeAvailable(zlib)
    set_target_properties(zlib PROPERTIES EXCLUDE_FROM_ALL ON)
    target_include_directories(zlibstatic INTERFACE "${zlib_SOURCE_DIR}" "${zlib_BINARY_DIR}")
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
endif()

# Colaboración P2P por Internet (WebRTC): libdatachannel del sistema o descargada (con sus
# dependencias: plog, usrsctp y libjuice). Para el cifrado usa OpenSSL si lo hay y, si no (Windows
# con MinGW), descarga Mbed TLS. Con KAINT_DATACHANNEL_SOURCE se usa una copia local (sin red).
option(KAINT_P2P "Colaboración P2P por Internet (WebRTC, con libdatachannel)" ON)
option(KAINT_P2P_MBEDTLS "Compilar libdatachannel con Mbed TLS aunque haya OpenSSL" OFF)
set(KAINT_DATACHANNEL_SOURCE "" CACHE PATH "Código de libdatachannel (con deps/) para no descargarlo")
set(KAINT_DATACHANNEL "")
if(KAINT_P2P)
    find_package(LibDataChannel CONFIG QUIET)
    if(TARGET LibDataChannel::LibDataChannel AND NOT KAINT_DATACHANNEL_SOURCE)
        set(KAINT_DATACHANNEL LibDataChannel::LibDataChannel)
        message(STATUS "Kaint: libdatachannel del sistema")
    else()
        include(FetchContent)
        if(KAINT_DATACHANNEL_SOURCE)
            set(_kaint_dc "${KAINT_DATACHANNEL_SOURCE}")
        else()
            set(_kaint_dc "${CMAKE_BINARY_DIR}/_deps/kaint-libdatachannel-src")
        endif()
        # Las descargas de GitHub no traen los submódulos: se ponen uno a uno en deps/.
        function(kaint_fetch_archive name url dir)
            if(NOT EXISTS "${dir}/CMakeLists.txt")
                message(STATUS "Kaint: se descarga ${name}")
                FetchContent_Populate(kaint_${name} URL "${url}" SOURCE_DIR "${dir}"
                    SUBBUILD_DIR "${CMAKE_BINARY_DIR}/_deps/kaint-${name}-subbuild"
                    BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/kaint-${name}-unused" QUIET)
            endif()
        endfunction()
        kaint_fetch_archive(libdatachannel
            https://github.com/paullouisageneau/libdatachannel/archive/refs/tags/v0.24.6.tar.gz "${_kaint_dc}")
        kaint_fetch_archive(plog
            https://github.com/SergiusTheBest/plog/archive/94899e0b926ac1b0f4750bfbd495167b4a6ae9ef.tar.gz "${_kaint_dc}/deps/plog")
        kaint_fetch_archive(usrsctp
            https://github.com/paullouisageneau/usrsctp/archive/fec583d54493f879d2ae44a743423bf8a04371ab.tar.gz "${_kaint_dc}/deps/usrsctp")
        kaint_fetch_archive(libjuice
            https://github.com/paullouisageneau/libjuice/archive/b89c792e3612faf2f12cf35bcc56857313a06be3.tar.gz "${_kaint_dc}/deps/libjuice")
        find_package(OpenSSL QUIET)
        # (En Android, siempre con Mbed TLS: el NDK no trae OpenSSL.)
        if(NOT OPENSSL_FOUND OR KAINT_P2P_MBEDTLS OR ANDROID)
            message(STATUS "Kaint: libdatachannel con Mbed TLS 3.6.4 (descargado)")
            set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
            set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
            set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
            set(GEN_FILES OFF CACHE BOOL "" FORCE)
            set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
            set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
            set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
            # (Con todo en la llamada, como kaint_fetch_archive: FetchContent_Populate con solo el nombre
            # está obsoleto desde CMake 3.30 y avisaba al configurar.)
            if(NOT TARGET mbedtls)
                FetchContent_Populate(kaint_mbedtls
                    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.4/mbedtls-3.6.4.tar.bz2
                    URL_HASH SHA256=ec35b18a6c593cf98c3e30db8b98ff93e8940a8c4e690e66b41dfc011d678110
                    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
                    SOURCE_DIR "${CMAKE_BINARY_DIR}/_deps/kaint_mbedtls-src"
                    BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/kaint_mbedtls-build"
                    SUBBUILD_DIR "${CMAKE_BINARY_DIR}/_deps/kaint_mbedtls-subbuild"
                    QUIET)
                add_subdirectory("${CMAKE_BINARY_DIR}/_deps/kaint_mbedtls-src" "${CMAKE_BINARY_DIR}/_deps/kaint_mbedtls-build"
                                 EXCLUDE_FROM_ALL)
                # libdatachannel usa DTLS-SRTP de Mbed TLS (no viene activado por defecto).
                foreach(_kaint_mbed mbedtls mbedx509 mbedcrypto)
                    target_compile_definitions(${_kaint_mbed} PUBLIC MBEDTLS_SSL_DTLS_SRTP)
                endforeach()
            endif()
            add_library(MbedTLS::MbedTLS INTERFACE IMPORTED)
            set_target_properties(MbedTLS::MbedTLS PROPERTIES INTERFACE_LINK_LIBRARIES "mbedtls;mbedx509;mbedcrypto")
            set(USE_MBEDTLS ON)
        endif()
        set(NO_MEDIA ON)
        set(NO_WEBSOCKET ON)
        set(NO_EXAMPLES ON)
        set(NO_TESTS ON)
        set(BUILD_SHARED_LIBS OFF)
        set(sctp_werror OFF CACHE BOOL "" FORCE)
        add_subdirectory("${_kaint_dc}" "${CMAKE_BINARY_DIR}/_deps/kaint-libdatachannel-build" EXCLUDE_FROM_ALL)
        unset(BUILD_SHARED_LIBS)
        set(KAINT_DATACHANNEL datachannel-static)
    endif()
endif()

# Windows y MSVC
if(WIN32)
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
endif()
if(MSVC)
    add_compile_options(/utf-8 /Zc:__cplusplus /permissive-)
endif()

qt_standard_project_setup()
include(GNUInstallDirs)

# ---------------------------------------------------------------------------
# Motor de JavaScript de los complementos de paint.js (.paintjs): QuickJS-ng, sin quickjs-libc
# (los complementos no tienen acceso a archivos, procesos ni red). Se optimiza también en Debug:
# es un intérprete y sin optimizar los efectos irían muy lentos.
# ---------------------------------------------------------------------------
add_library(kaintquickjs STATIC third_party/quickjs-ng/quickjs-amalgam.c)
target_include_directories(kaintquickjs PUBLIC third_party/quickjs-ng)
set_target_properties(kaintquickjs PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    # QuickJS-ng usa <stdatomic.h>: MSVC solo lo admite con /experimental:c11atomics (si no, «C
    # atomic support is not enabled»).
    target_compile_options(kaintquickjs PRIVATE /W0 /experimental:c11atomics $<$<CONFIG:Debug>:/O2>)
else()
    target_compile_options(kaintquickjs PRIVATE -w $<$<CONFIG:Debug>:-O2>)
endif()
target_link_libraries(kaintquickjs PRIVATE Threads::Threads)
if(UNIX)
    target_link_libraries(kaintquickjs PRIVATE m)
endif()

# ---------------------------------------------------------------------------
# Núcleo (solo QtGui)
# ---------------------------------------------------------------------------
add_library(kaintcore STATIC
    src/core/BlendMode.cpp
    src/core/Commands.cpp
    src/core/CustomShapes.cpp
    src/core/Document.cpp
    src/core/ExtraFormats.cpp
    src/core/FillPattern.cpp
    src/core/FloodFill.cpp
    src/core/Gif.cpp
    src/core/Motion.cpp
    src/core/Apng.cpp
    src/core/Audio.cpp
    src/core/QuickShape.cpp
    src/core/ModernFormats.cpp
    src/core/FfmpegImage.cpp
    src/core/ImageIO.cpp
    src/core/LayerEdit.cpp
    src/core/Ora.cpp
    src/core/PngWriter.cpp
    src/core/Palette.cpp
    src/core/Parallel.cpp
    src/core/Pdn.cpp
    src/core/Psd.cpp
    src/core/Raster.cpp
    src/core/Resample.cpp
    src/core/Selection.cpp
    src/core/Stroke.cpp
    src/core/WicCodec.cpp
    src/core/Zalgo.cpp
    src/core/Zip.cpp
    src/core/Archive.cpp
    src/core/MoreFormats.cpp
    src/core/GimpFormats.cpp
    src/core/Scene3D.cpp
    src/core/effects/Effect.cpp
    src/core/effects/Adjustments.cpp
    src/core/effects/Blurs.cpp
    src/core/effects/ColorEffects.cpp
    src/core/effects/Distort.cpp
    src/core/effects/LayerEffects.cpp
    src/core/effects/NoiseEffects.cpp
    src/core/effects/Photo.cpp
    src/core/effects/Render.cpp
    src/core/effects/RenderBlend.cpp
    src/core/effects/Stylize.cpp
    src/core/effects/Pdn52Effects.cpp
    src/core/effects/ExtraEffects.cpp
    src/core/effects/GalleryEffects.cpp
    src/core/effects/BoltBaitEffects.cpp
    src/core/retouch/Common.cpp
    src/core/retouch/Inpaint.cpp
    src/core/retouch/NonLocal.cpp
    src/core/retouch/Heal.cpp
    src/core/retouch/Magnetic.cpp
    src/core/retouch/Segment.cpp
    src/core/effects/Artistic.cpp
    src/core/plugins/PdnBridge.cpp
    src/core/plugins/PluginEffects.cpp
    src/core/plugins/CraftPlugins.cpp
    src/core/plugins/PluginManager.cpp
    src/core/plugins/PaintJs.cpp
    src/core/plugins/TiledPaletteQuant.cpp
    src/core/plugins/CatalogEffects.cpp
    src/core/plugins/PaintJsCanvas.cpp
    src/core/plugins/Wasm.cpp
)
target_include_directories(kaintcore PUBLIC src)
target_link_libraries(kaintcore PUBLIC Qt6::Gui ZLIB::ZLIB Threads::Threads PRIVATE kaintquickjs)
# Abrir PDF (cada página en una capa): con Qt PDF (viene con Qt WebEngine) o, si no está, con Poppler
# (poppler-qt6). KAINT_PDF_BACKEND elige uno (Gentoo: poppler, sin compilar Qt WebEngine).
option(KAINT_PDF "Abrir PDF con Qt PDF o Poppler (si están)" ON)
set(KAINT_PDF_BACKEND "auto" CACHE STRING "Con qué se abren los PDF: auto, qtpdf o poppler")
set_property(CACHE KAINT_PDF_BACKEND PROPERTY STRINGS auto qtpdf poppler)
if(KAINT_PDF AND NOT KAINT_PDF_BACKEND STREQUAL "poppler")
    find_package(Qt6 QUIET COMPONENTS Pdf)
endif()
if(KAINT_PDF AND NOT Qt6Pdf_FOUND AND NOT KAINT_PDF_BACKEND STREQUAL "qtpdf")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(KAINT_POPPLER QUIET IMPORTED_TARGET poppler-qt6)
    endif()
endif()
if(KAINT_PDF AND Qt6Pdf_FOUND)
    target_link_libraries(kaintcore PRIVATE Qt6::Pdf)
    target_compile_definitions(kaintcore PUBLIC KAINT_HAVE_QTPDF)
    message(STATUS "Kaint: con Qt PDF (abrir PDF)")
elseif(KAINT_PDF AND KAINT_POPPLER_FOUND)
    target_link_libraries(kaintcore PRIVATE PkgConfig::KAINT_POPPLER)
    target_compile_definitions(kaintcore PUBLIC KAINT_HAVE_POPPLER)
    message(STATUS "Kaint: con Poppler ${KAINT_POPPLER_VERSION} (abrir PDF)")
else()
    message(STATUS "Kaint: sin Qt PDF ni Poppler; los PDF solo se guardan")
endif()

# Códecs propios de los formatos modernos (opcionales): con ellos, WebP, AVIF, JPEG XL y HEIC se abren
# (y los tres primeros se guardan) sin depender de qt6-imageformats ni kimageformats.
option(KAINT_MODERN_CODECS "Usar libwebp, libavif, libjxl y libheif si están" ON)
if(KAINT_MODERN_CODECS)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        set(_kaint_codecs "")
        foreach(codec IN ITEMS "WEBP;libwebp" "WEBPMUX;libwebpmux" "AVIF;libavif" "JXL;libjxl" "HEIF;libheif")
            list(GET codec 0 name)
            list(GET codec 1 module)
            pkg_check_modules(KAINT_${name} QUIET IMPORTED_TARGET ${module})
            if(KAINT_${name}_FOUND)
                target_link_libraries(kaintcore PRIVATE PkgConfig::KAINT_${name})
                target_compile_definitions(kaintcore PRIVATE KAINT_HAVE_${name})
                list(APPEND _kaint_codecs ${module})
            endif()
        endforeach()
        message(STATUS "Kaint: códecs propios: ${_kaint_codecs}")
    endif()
endif()
# Windows: JPEG XR, HEIC, AVIF y JPEG XL con los códecs del sistema (Windows Imaging Component).
if(WIN32)
    target_link_libraries(kaintcore PRIVATE windowscodecs ole32 oleaut32 shlwapi)
endif()

# ---------------------------------------------------------------------------
# Aplicación (interfaz Qt Widgets)
# ---------------------------------------------------------------------------
add_library(kaintui STATIC
    src/app/Animations.cpp
    src/app/AppState.cpp
    src/app/Canvas.cpp
    src/app/Customization.cpp
    src/app/DiscordPresence.cpp
    src/app/GraphicsInfo.cpp
    src/app/IconPacks.cpp
    src/app/Shortcuts.cpp
    src/app/SystemCursors.cpp
    src/app/UserFonts.cpp
    src/app/VideoFrames.cpp
    src/app/GifClassicEditor.cpp
    src/app/GifEditor.cpp
    src/app/GifMotion.cpp
    src/app/GifExport.cpp
    src/app/widgets/BrushAdvanced.cpp
    src/app/Icons.cpp
    src/app/Intro.cpp
    src/app/MainWindow.cpp
    src/app/MobilePanels.cpp
    src/app/MobileTopBar.cpp
    src/app/AndroidHome.cpp
    src/app/SmallScreen.cpp
    src/app/PdnIcons.cpp
    src/app/PngIcons.cpp
    src/app/Recovery.cpp
    src/app/Ruler.cpp
    src/app/Theme.cpp
    src/app/ToolOptionsBar.cpp
    src/app/WindowFrame.cpp
    src/app/Workspace.cpp
    src/app/widgets/BarSlider.cpp
    src/app/widgets/ChoiceButton.cpp
    src/app/widgets/ColorWidgets.cpp
    src/app/widgets/CurvesEditor.cpp
    src/app/widgets/EffectControls.cpp
    src/app/widgets/EncodedPreview.cpp
    src/app/widgets/FlowLayout.cpp
    src/app/widgets/FontChooser.cpp
    src/app/widgets/SliderBehavior.cpp
    src/app/widgets/WaveLabel.cpp
    src/app/panels/ColorsPanel.cpp
    src/app/panels/HistoryPanel.cpp
    src/app/panels/LayersPanel.cpp
    src/app/panels/ToolsPanel.cpp
    src/app/dialogs/AboutDialog.cpp
    src/app/dialogs/DialogExec.cpp
    src/app/dialogs/EffectDialog.cpp
    src/app/dialogs/GifFramesDialog.cpp
    src/app/dialogs/IconPackEditor.cpp
    src/app/dialogs/ImageDialogs.cpp
    src/app/dialogs/ReduceColorsDialog.cpp
    src/app/MediaControls.cpp
    src/app/Layer3D.cpp
    src/app/Updater.cpp
    src/app/widgets/QuickSearch.cpp
    src/app/dialogs/PluginCatalogDialog.cpp
    src/app/dialogs/FeatureSettingsDialog.cpp
    src/app/dialogs/LanguageEditorDialog.cpp
    src/app/CustomLanguages.cpp
    src/app/dialogs/SaveAllDialog.cpp
    src/app/dialogs/FileSaveDialog.cpp
    src/app/collab/WebSocket.cpp
    src/app/collab/CollabProtocol.cpp
    src/app/collab/CollabServer.cpp
    src/app/collab/CollabSession.cpp
    src/app/collab/Discovery.cpp
    src/app/collab/CollabController.cpp
    src/app/collab/CollabDialogs.cpp
    src/app/collab/P2P.cpp
    src/app/dialogs/SaveConfigDialog.cpp
    src/app/dialogs/ContrastEditor.cpp
    src/app/dialogs/SettingsDialog.cpp
    src/app/dialogs/TaskDialog.cpp
    src/app/dialogs/ThemeDialog.cpp
    src/app/dialogs/ThemeGalleryDialog.cpp
    src/app/dialogs/WelcomeDialog.cpp
    src/app/tools/Handles.cpp
    src/app/tools/Tool.cpp
    src/app/tools/TransformBox.cpp
    src/app/tools/ToolManager.cpp
    src/app/tools/SelectionTools.cpp
    src/app/tools/MoveTools.cpp
    src/app/tools/ViewTools.cpp
    src/app/tools/PaintTools.cpp
    src/app/tools/RetouchTools.cpp
    src/app/tools/EditableSteps.cpp
    src/app/tools/FillTools.cpp
    src/app/tools/ShapeTools.cpp
    src/app/tools/TextTool.cpp
)
target_link_libraries(kaintui PUBLIC kaintcore Qt6::Widgets Qt6::PrintSupport Qt6::Network)
# Fondos de vídeo del lienzo (y abrir vídeo sin FFmpeg): Media Foundation en Windows; Qt Multimedia
# (opcional) en los demás. La intro y el audio del editor de GIF van con Qt Multimedia en todos.
if(WIN32)
    # (mfplat y mfreadwrite se cargan al usarlos: las ediciones N de Windows no los traen.)
    target_link_libraries(kaintui PRIVATE mfuuid ole32 uuid)
endif()
find_package(Qt6 QUIET COMPONENTS Multimedia)
if(Qt6Multimedia_FOUND)
    target_link_libraries(kaintui PRIVATE Qt6::Multimedia)
    target_compile_definitions(kaintui PRIVATE KAINT_HAVE_QTMULTIMEDIA)
    message(STATUS "Kaint: con Qt Multimedia (intro y audio del editor de GIF)")
elseif(WIN32)
    message(STATUS "Kaint: sin Qt Multimedia; no hay intro ni se oye el audio del editor de GIF")
else()
    message(STATUS "Kaint: sin Qt Multimedia; ni intro, ni audio en el editor de GIF, ni fondos de vídeo")
endif()
# Lienzo con la GPU (Configuración › Gráficos): Qt OpenGL. Sin él, el lienzo se dibuja siempre con el
# procesador y la opción sale desactivada.
find_package(Qt6 QUIET COMPONENTS OpenGL OpenGLWidgets)
if(Qt6OpenGL_FOUND AND Qt6OpenGLWidgets_FOUND)
    target_sources(kaintui PRIVATE src/app/GpuCanvas.cpp)
    target_link_libraries(kaintui PRIVATE Qt6::OpenGL Qt6::OpenGLWidgets)
    target_compile_definitions(kaintui PRIVATE KAINT_HAVE_GPU_CANVAS)
    message(STATUS "Kaint: con aceleración por hardware del lienzo (Qt OpenGL)")
else()
    message(STATUS "Kaint: sin Qt OpenGL; el lienzo se dibuja con el procesador")
endif()
if(KAINT_DATACHANNEL)
    target_link_libraries(kaintui PRIVATE ${KAINT_DATACHANNEL})
    target_compile_definitions(kaintui PUBLIC KAINT_HAVE_P2P)
endif()
# Modo oscuro del sistema (portal de freedesktop)
find_package(Qt6 QUIET COMPONENTS DBus)
if(TARGET Qt6::DBus)
    target_link_libraries(kaintui PUBLIC Qt6::DBus)
    target_compile_definitions(kaintui PRIVATE KAINT_HAVE_DBUS)
endif()
# Sombra de la barra de título simulada (Linux, estilo Paint.NET): la pide a KWin, como Breeze
# (opcional; sin KWindowSystem, las ventanas quedan sin sombra).
if(NOT WIN32 AND NOT APPLE)
    find_package(KF6WindowSystem QUIET)
    if(TARGET KF6::WindowSystem)
        target_link_libraries(kaintui PRIVATE KF6::WindowSystem)
        target_compile_definitions(kaintui PRIVATE KAINT_HAVE_KWINDOWSHADOW)
    endif()
endif()
target_compile_definitions(kaintui PUBLIC KAINT_VERSION="${PROJECT_VERSION}" KAINT_APP_ID="${KAINT_APP_ID}"
                           KAINT_REPOSITORY="${KAINT_REPOSITORY}" KAINT_GITHUB="${KAINT_GITHUB}"
                           KAINT_DISCORD_CLIENT_ID="${KAINT_DISCORD_CLIENT_ID}"
                           KAINT_DISCORD_LARGE_IMAGE="${KAINT_DISCORD_LARGE_IMAGE}")
# Dónde queda OpenD2D al instalar (lib/kaint/opend2d, o lib/<arquitectura>/kaint/opend2d en Debian).
target_compile_definitions(kaintcore PUBLIC KAINT_INSTALL_LIBDIR="${CMAKE_INSTALL_LIBDIR}")
# Búsqueda de versiones nuevas en GitHub (sin ella, Kaint lo deja en manos de Flathub o del
# gestor de paquetes y no usa la red)
option(KAINT_UPDATE_CHECK "Buscar versiones nuevas de Kaint en GitHub" ON)
if(KAINT_UPDATE_CHECK)
    target_compile_definitions(kaintui PUBLIC KAINT_UPDATE_CHECK)
endif()

# ---------------------------------------------------------------------------
# Iconos (img/ o, si no hay, data/)
# ---------------------------------------------------------------------------
set(KAINT_ICON_RESOURCES)
set(KAINT_ICON_PNG_SIZES)
foreach(size 16 22 24 32 48 64 128 256 512)
    set(png "${CMAKE_CURRENT_SOURCE_DIR}/img/kaint-${size}.png")
    if(EXISTS "${png}")
        list(APPEND KAINT_ICON_PNG_SIZES ${size})
        list(APPEND KAINT_ICON_RESOURCES "${png}")
        set_source_files_properties("${png}" PROPERTIES QT_RESOURCE_ALIAS "icons/kaint-${size}.png")
    endif()
endforeach()
set(KAINT_ICON_SVG "${CMAKE_CURRENT_SOURCE_DIR}/img/kaint.svg")
if(NOT EXISTS "${KAINT_ICON_SVG}")
    if(KAINT_ICON_PNG_SIZES)
        set(KAINT_ICON_SVG "")
    else()
        message(STATUS "Kaint: img/ no tiene iconos; se usa el icono de emergencia data/kaint.svg")
        set(KAINT_ICON_SVG "${CMAKE_CURRENT_SOURCE_DIR}/data/kaint.svg")
    endif()
endif()
if(KAINT_ICON_SVG)
    set_source_files_properties("${KAINT_ICON_SVG}" PROPERTIES QT_RESOURCE_ALIAS "icons/kaint.svg")
    list(APPEND KAINT_ICON_RESOURCES "${KAINT_ICON_SVG}")
endif()
file(GLOB KAINT_TOOL_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/img/tools/*.svg"
     "${CMAKE_CURRENT_SOURCE_DIR}/img/tools/*.png")
foreach(icon ${KAINT_TOOL_ICONS})
    get_filename_component(name "${icon}" NAME)
    set_source_files_properties("${icon}" PROPERTIES QT_RESOURCE_ALIAS "tools/${name}")
    list(APPEND KAINT_ICON_RESOURCES "${icon}")
endforeach()
list(LENGTH KAINT_TOOL_ICONS KAINT_TOOL_ICON_COUNT)
message(STATUS "Kaint: iconos de la aplicación en PNG: ${KAINT_ICON_PNG_SIZES}; iconos de herramientas: ${KAINT_TOOL_ICON_COUNT}")
qt_add_resources(kaintui kaint_icons PREFIX "/kaint" FILES ${KAINT_ICON_RESOURCES})

# Iconos de Breeze incluidos (data/icons)
file(GLOB_RECURSE KAINT_THEME_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/icons/kaint-breeze*/*")
qt_add_resources(kaintui kaint_icon_themes PREFIX "/kaint/icon-themes" BASE data/icons FILES ${KAINT_THEME_ICONS})

# Iconos de la interfaz en PNG (data/ui-icons)
file(GLOB KAINT_UI_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/ui-icons/*.png")
qt_add_resources(kaintui kaint_ui_icons PREFIX "/kaint/ui-icons" BASE data/ui-icons FILES ${KAINT_UI_ICONS})
# Cursores en pixel art del estilo Paint.NET (data/cursors/generate.py los dibuja).
file(GLOB KAINT_CURSORS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/cursors/*.png")
qt_add_resources(kaintui kaint_cursors PREFIX "/kaint/cursors" BASE data/cursors FILES ${KAINT_CURSORS})
# La copia del catálogo de Explorar complementos (por si no se puede descargar el del repositorio).
qt_add_resources(kaintui kaint_plugin_catalog PREFIX "/kaint" FILES plugins/catalog.json)
# La intro (la primera vez que se abre Kaint, o siempre si se pide).
qt_add_resources(kaintui kaint_intro PREFIX "/kaint" FILES video/intro.webm)
# Los textos que se pueden traducir con un idioma personalizado (su original y el inglés).
qt_add_resources(kaintui kaint_translation_sources PREFIX "/i18n" BASE translations FILES translations/kaint_en.ts)


qt_add_executable(kaint src/app/main.cpp)
target_link_libraries(kaint PRIVATE kaintui)
# Kaint.APK en C++ (beta; ./build.sh --apk --cpp): la aplicación de escritorio para Android, con
# Qt para Android. El mismo identificador que Kaint.APK de JavaScript: se instala encima.
if(ANDROID)
    set(KAINT_ANDROID_VERSION_CODE "" CACHE STRING "versionCode de Android (por defecto, el de la versión)")
    set(_kaint_code "${KAINT_ANDROID_VERSION_CODE}")
    if(NOT _kaint_code)
        math(EXPR _kaint_code "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")
    endif()
    set(_kaint_pkg "${CMAKE_BINARY_DIR}/android-package")
    foreach(_kaint_pair "mdpi:64" "xhdpi:128" "xxxhdpi:256")
        string(REPLACE ":" ";" _kaint_pair "${_kaint_pair}")
        list(GET _kaint_pair 0 _kaint_density)
        list(GET _kaint_pair 1 _kaint_size)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/img/kaint-${_kaint_size}.png")
            configure_file("${CMAKE_CURRENT_SOURCE_DIR}/img/kaint-${_kaint_size}.png"
                           "${_kaint_pkg}/res/mipmap-${_kaint_density}/ic_launcher.png" COPYONLY)
        endif()
    endforeach()
    # La plantilla de Gradle de Qt 6.10 compila el Java con la versión 8, que el JDK 21 da por obsoleta
    # (avisos al compilar): la misma plantilla, con Java 17 (la de Qt 6.12 ya lo trae).
    set(_kaint_gradle "${QT6_INSTALL_PREFIX}/src/android/templates/build.gradle")
    if(EXISTS "${_kaint_gradle}")
        file(READ "${_kaint_gradle}" _kaint_gradle_text)
        string(REPLACE "JavaVersion.VERSION_1_8" "JavaVersion.VERSION_17" _kaint_gradle_text "${_kaint_gradle_text}")
        file(WRITE "${_kaint_pkg}/build.gradle" "${_kaint_gradle_text}")
    endif()
    set_target_properties(kaint PROPERTIES
        QT_ANDROID_PACKAGE_NAME "io.github.ssserch.kaint"
        QT_ANDROID_APP_NAME "Kaint"
        QT_ANDROID_APP_ICON "@mipmap/ic_launcher"
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE "${_kaint_code}"
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_PACKAGE_SOURCE_DIR "${_kaint_pkg}")
    target_compile_definitions(kaintui PUBLIC KAINT_ANDROID)
    # La colaboración P2P se anuncia en trackers wss://: QSslSocket necesita OpenSSL, que Qt para
    # Android no trae. Las bibliotecas compiladas para Android de KDAB (las que recomienda Qt), de una
    # versión fija y comprobadas con su suma.
    if(KAINT_DATACHANNEL)
        set(_kaint_ossl_commit b71f1470962019bd89534a2919f5925f93bc5779)
        set(_kaint_ossl_dir "${CMAKE_BINARY_DIR}/android-openssl")
        set(_kaint_ossl_libs)
        foreach(_kaint_ossl "libssl_3.so:01d2bd0baac626efd3309f35f99c4b826dd9b885a7e4d14d5b12b3603d3a407f"
                            "libcrypto_3.so:1e6c12ae0c2dadfe9d178d7f80f0ab248a1877a234066098bf5594e5205e5740")
            string(REPLACE ":" ";" _kaint_ossl "${_kaint_ossl}")
            list(GET _kaint_ossl 0 _kaint_ossl_name)
            list(GET _kaint_ossl 1 _kaint_ossl_hash)
            if(NOT EXISTS "${_kaint_ossl_dir}/${_kaint_ossl_name}")
                message(STATUS "Kaint: se descarga ${_kaint_ossl_name} para Android (KDAB android_openssl)")
                file(DOWNLOAD "https://raw.githubusercontent.com/KDAB/android_openssl/${_kaint_ossl_commit}/ssl_3/arm64-v8a/${_kaint_ossl_name}"
                     "${_kaint_ossl_dir}/${_kaint_ossl_name}" EXPECTED_HASH SHA256=${_kaint_ossl_hash} TLS_VERIFY ON)
            endif()
            list(APPEND _kaint_ossl_libs "${_kaint_ossl_dir}/${_kaint_ossl_name}")
        endforeach()
        set_property(TARGET kaint APPEND PROPERTY QT_ANDROID_EXTRA_LIBS ${_kaint_ossl_libs})
    endif()
endif()
# Ejecutable de Windows
if(WIN32)
    set_target_properties(kaint PROPERTIES WIN32_EXECUTABLE ON)
    configure_file(data/kaint.rc.in kaint.rc @ONLY)
    target_sources(kaint PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/kaint.rc")
    find_package(Qt6 REQUIRED COMPONENTS Svg)
    target_link_libraries(kaint PRIVATE Qt6::Svg)
    target_link_libraries(kaintui PRIVATE dwmapi)
endif()

# Cabeceras (para lupdate)
file(GLOB_RECURSE KAINT_CORE_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.h")
file(GLOB_RECURSE KAINT_UI_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.h")
target_sources(kaintcore PRIVATE ${KAINT_CORE_HEADERS})
target_sources(kaintui PRIVATE ${KAINT_UI_HEADERS})

# Traducciones (cmake --build build -t update_translations)
file(GLOB KAINT_TS_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/translations/*.ts")
qt_add_translations(TARGETS kaintui SOURCE_TARGETS kaintcore kaintui kaint TS_FILES ${KAINT_TS_FILES}
                    RESOURCE_PREFIX "/i18n" LUPDATE_OPTIONS -no-obsolete -locations none)

# ---------------------------------------------------------------------------
# Complementos de Paint.NET (opcional): mcs y mono en Linux, csc en Windows
# ---------------------------------------------------------------------------
option(KAINT_PDN_BRIDGE "Compilar la capa de compatibilidad con Paint.NET" ON)
if(WIN32)
    find_program(KAINT_MCS csc PATHS "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319"
                 "$ENV{WINDIR}/Microsoft.NET/Framework/v4.0.30319" NO_DEFAULT_PATH)
    set(PDN_RUN)
    set(PDN_STRICT -warn:4)
else()
    find_program(KAINT_MCS mcs)
    find_program(KAINT_MONO mono)
    set(PDN_RUN ${KAINT_MONO})
    set(PDN_STRICT -warn:4 -warnaserror+)
endif()

# Argumentos del compilador de C# en un .rsp con rutas nativas (csc no entiende "C:/...")
function(pdn_rsp var name output)
    cmake_parse_arguments(ARG "" "" "FLAGS;REFS;SOURCES" ${ARGN})
    set(text "")
    foreach(flag ${ARG_FLAGS})
        string(APPEND text "${flag}\n")
    endforeach()
    foreach(path ${ARG_REFS})
        cmake_path(NATIVE_PATH path native)
        string(APPEND text "\"-r:${native}\"\n")
    endforeach()
    cmake_path(NATIVE_PATH output native)
    string(APPEND text "\"-out:${native}\"\n")
    foreach(path ${ARG_SOURCES})
        cmake_path(NATIVE_PATH path native)
        string(APPEND text "\"${native}\"\n")
    endforeach()
    set(rsp "${PDN_OUT}/${name}.rsp")
    file(CONFIGURE OUTPUT "${rsp}" CONTENT "${text}" @ONLY)
    cmake_path(NATIVE_PATH rsp native)
    set(${var} "@${native}" PARENT_SCOPE)
endfunction()

if(KAINT_PDN_BRIDGE AND KAINT_MCS AND (WIN32 OR KAINT_MONO))
    set(PDN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnbridge")
    set(PDN_OUT "${CMAKE_BINARY_DIR}/pdnbridge")
    file(MAKE_DIRECTORY "${PDN_OUT}")
    set(PDN_REFS)
    set(PDN_OUTPUTS)
    foreach(part Base Core Data Effects)
        file(GLOB_RECURSE PDN_${part}_SOURCES CONFIGURE_DEPENDS "${PDN_DIR}/${part}/*.cs")
        set(dll "${PDN_OUT}/PaintDotNet.${part}.dll")
        pdn_rsp(rsp PaintDotNet.${part} "${dll}"
                FLAGS -target:library -unsafe -optimize -warn:0 -r:System.Drawing.dll -r:System.Windows.Forms.dll
                REFS ${PDN_REFS} SOURCES ${PDN_${part}_SOURCES})
        add_custom_command(OUTPUT "${dll}"
            COMMAND ${KAINT_MCS} -nologo ${rsp}
            DEPENDS ${PDN_${part}_SOURCES} ${PDN_OUTPUTS}
            COMMENT "Compilando PaintDotNet.${part}.dll" VERBATIM)
        list(APPEND PDN_REFS "${dll}")
        list(APPEND PDN_OUTPUTS "${dll}")
    endforeach()
    set(PDN_FACADE_GEN "${PDN_OUT}/GenerateRuntimeFacade.exe")
    set(PDN_FACADE_CS "${PDN_OUT}/KaintRuntimeFacade.cs")
    set(PDN_FACADE "${PDN_OUT}/Kaint.Runtime.dll")
    pdn_rsp(gen_rsp GenerateRuntimeFacade "${PDN_FACADE_GEN}" FLAGS -target:exe -warn:0 -r:System.Core.dll
            SOURCES "${PDN_DIR}/Compat/GenerateRuntimeFacade.cs")
    pdn_rsp(facade_rsp Kaint.Runtime "${PDN_FACADE}"
            FLAGS -target:library -warn:0 -r:System.dll -r:System.Core.dll -r:System.Configuration.dll
            SOURCES "${PDN_FACADE_CS}")
    cmake_path(NATIVE_PATH PDN_FACADE_CS facade_cs)
    add_custom_command(OUTPUT "${PDN_FACADE}"
        COMMAND ${KAINT_MCS} -nologo ${gen_rsp}
        COMMAND ${PDN_RUN} ${PDN_FACADE_GEN} ${facade_cs}
        COMMAND ${KAINT_MCS} -nologo ${facade_rsp}
        DEPENDS "${PDN_DIR}/Compat/GenerateRuntimeFacade.cs"
        COMMENT "Generando Kaint.Runtime.dll" VERBATIM)
    list(APPEND PDN_OUTPUTS "${PDN_FACADE}")
    file(GLOB PDN_HOST_SOURCES CONFIGURE_DEPENDS "${PDN_DIR}/Host/*.cs")
    set(PDN_HOST "${PDN_OUT}/kaint-pdn-host.exe")
    pdn_rsp(rsp kaint-pdn-host "${PDN_HOST}"
            FLAGS -target:exe -unsafe -optimize ${PDN_STRICT} -r:System.Drawing.dll -r:System.Windows.Forms.dll
                  -r:System.Core.dll
            REFS ${PDN_REFS} SOURCES ${PDN_HOST_SOURCES})
    add_custom_command(OUTPUT "${PDN_HOST}"
        COMMAND ${KAINT_MCS} -nologo ${rsp}
        DEPENDS ${PDN_HOST_SOURCES} ${PDN_OUTPUTS}
        COMMENT "Compilando kaint-pdn-host.exe" VERBATIM)
    set(PDN_HOST_CONFIG "${PDN_OUT}/kaint-pdn-host.exe.config")
    configure_file("${PDN_DIR}/Host/kaint-pdn-host.exe.config" "${PDN_HOST_CONFIG}" COPYONLY)
    add_custom_target(pdnbridge ALL DEPENDS ${PDN_OUTPUTS} "${PDN_HOST}")
    install(FILES ${PDN_OUTPUTS} "${PDN_HOST}" "${PDN_HOST_CONFIG}" "${PDN_DIR}/License-PaintDotNet-3.36.txt"
            DESTINATION ${CMAKE_INSTALL_DATADIR}/kaint/pdnbridge)
    message(STATUS "Kaint: capa de compatibilidad con Paint.NET activada (${KAINT_MCS})")
else()
    message(STATUS "Kaint: sin compilador de C#; no se compila la capa de compatibilidad con Paint.NET")
endif()

# Sistema de complementos .NET (kaint-pdn5-host, PdnBridge.dll): el .NET moderno con los ensamblados
# de Paint.NET 5 de paint.rs (third_party/pdn5). Carga los complementos de Paint.NET 3.x, 4.x y 5.x
# (también los de GPU, con OpenD2D); mono y Wine quedan de respaldo. Necesita el SDK de .NET 10 al
# compilar (la primera vez descarga sus paquetes de nuget.org) y el runtime de .NET 10 (o posterior)
# al usarlo. En Windows (1.3.1) se publica con su propio .NET, como paint.rs: los complementos de
# Paint.NET 5 funcionan sin instalar nada, con el Direct2D, DirectWrite y GDI+ de Windows; el de
# .NET Framework (kaint-pdn-host.exe) queda de respaldo.
# Los pasos largos (el sistema de complementos .NET y OpenD2D) escriben en la terminal mientras
# compilan (USES_TERMINAL). Mientras tanto Ninja no escribe nada de los demás pasos, aunque sigan
# compilando: el actualizador de Kaint (1.3.2) lo desactiva para que su registro no parezca parado.
option(KAINT_CONSOLE_STEPS "Los pasos largos (.NET, OpenD2D) escriben en la terminal mientras compilan" ON)
if(KAINT_CONSOLE_STEPS)
    set(KAINT_USES_TERMINAL USES_TERMINAL)
else()
    set(KAINT_USES_TERMINAL)
endif()
option(KAINT_PDN5_HOST "Compilar el sistema de complementos .NET (Paint.NET 5)" ON)
find_program(KAINT_DOTNET dotnet)
set(KAINT_DOTNET_SDK FALSE)
if(KAINT_DOTNET)
    # dotnet sin SDK (solo el runtime) no compila nada.
    execute_process(COMMAND ${KAINT_DOTNET} --list-sdks OUTPUT_VARIABLE KAINT_DOTNET_SDKS ERROR_QUIET
                    RESULT_VARIABLE KAINT_DOTNET_SDKS_RESULT)
    if(KAINT_DOTNET_SDKS_RESULT EQUAL 0 AND KAINT_DOTNET_SDKS MATCHES "[0-9]+\\.[0-9]+")
        set(KAINT_DOTNET_SDK TRUE)
    endif()
endif()
if(KAINT_PDN5_HOST AND KAINT_DOTNET_SDK AND WIN32)
    set(PDN5_OUT "${CMAKE_BINARY_DIR}/pdnhost5")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
        set(PDN5_RID win-arm64)
    else()
        set(PDN5_RID win-x64)
    endif()
    file(GLOB_RECURSE PDN5_SOURCES CONFIGURE_DEPENDS
         "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/*.cs" "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/*.csproj"
         "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pdn5/*.cs" "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pdn5/*.csproj")
    list(FILTER PDN5_SOURCES EXCLUDE REGEX "/(obj|bin)/")
    # Lo mismo que publish.sh (que es para sh), con su .NET (--self-contained) y sin recortar: los
    # complementos se cargan al usarlos y pueden llamar a cualquier parte de .NET.
    set(PDN5_ENV DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1 DOTNET_NOLOGO=1 DOTNET_CLI_TELEMETRY_OPTOUT=1
        MSBUILDDISABLENODEREUSE=1 DOTNET_CLI_DO_NOT_USE_MSBUILD_SERVER=1 MSBUILDTERMINALLOGGER=off)
    set(PDN5_FLAGS -c Release -m:1 -nodeReuse:false -p:UseSharedCompilation=false -v:q -clp:ErrorsOnly)
    add_custom_command(OUTPUT "${PDN5_OUT}/PdnBridge.dll"
        COMMAND ${CMAKE_COMMAND} -E env ${PDN5_ENV}
                ${KAINT_DOTNET} publish "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/KaintPdnHost.csproj" ${PDN5_FLAGS}
                -o "${PDN5_OUT}" -r ${PDN5_RID} --self-contained true -p:PublishTrimmed=false
        COMMAND ${CMAKE_COMMAND} -E env ${PDN5_ENV}
                ${KAINT_DOTNET} build "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pdn5/assemblies/Win32Registry/Win32Registry.csproj"
                ${PDN5_FLAGS} -o "${PDN5_OUT}/plugin-shims"
        COMMAND ${CMAKE_COMMAND} -E touch "${PDN5_OUT}/PdnBridge.dll"
        DEPENDS ${PDN5_SOURCES}
        COMMENT "Compilando el sistema de complementos .NET (kaint-pdn5-host, ${PDN5_RID})" VERBATIM ${KAINT_USES_TERMINAL})
    add_custom_target(pdnhost5 ALL DEPENDS "${PDN5_OUT}/PdnBridge.dll")
    install(DIRECTORY "${PDN5_OUT}/" DESTINATION ${CMAKE_INSTALL_DATADIR}/kaint/pdnhost5 PATTERN "*.pdb" EXCLUDE)
    install(FILES third_party/pdn5/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/kaint/pdnhost5 RENAME LICENSE-paint.rs.txt)
    message(STATUS "Kaint: sistema de complementos .NET activado (${KAINT_DOTNET}, ${PDN5_RID}, con su .NET)")
elseif(KAINT_PDN5_HOST AND KAINT_DOTNET_SDK AND NOT WIN32)
    set(PDN5_OUT "${CMAKE_BINARY_DIR}/pdnhost5")
    file(GLOB_RECURSE PDN5_SOURCES CONFIGURE_DEPENDS
         "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/*.cs" "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/*.csproj"
         "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pdn5/*.cs" "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pdn5/*.csproj"
         "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pdn5/*.c")
    list(FILTER PDN5_SOURCES EXCLUDE REGEX "/(obj|bin)/")
    add_custom_command(OUTPUT "${PDN5_OUT}/PdnBridge.dll"
        COMMAND ${CMAKE_COMMAND} -E env "DOTNET=${KAINT_DOTNET}" sh "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/publish.sh" "${PDN5_OUT}"
        COMMAND ${CMAKE_COMMAND} -E touch "${PDN5_OUT}/PdnBridge.dll"
        DEPENDS ${PDN5_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/src/pdnhost5/publish.sh"
        COMMENT "Compilando el sistema de complementos .NET (kaint-pdn5-host)" VERBATIM ${KAINT_USES_TERMINAL})
    add_custom_target(pdnhost5 ALL DEPENDS "${PDN5_OUT}/PdnBridge.dll")
    install(DIRECTORY "${PDN5_OUT}/" DESTINATION ${CMAKE_INSTALL_DATADIR}/kaint/pdnhost5 USE_SOURCE_PERMISSIONS
            PATTERN "*.pdb" EXCLUDE)
    install(FILES third_party/pdn5/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/kaint/pdnhost5 RENAME LICENSE-paint.rs.txt)
    message(STATUS "Kaint: sistema de complementos .NET activado (${KAINT_DOTNET})")
else()
    message(STATUS "Kaint: sin el SDK de .NET; no se compila el sistema de complementos .NET")
endif()

# OpenD2D (https://github.com/daijro/opend2d): Direct2D, DirectWrite y WIC de código abierto para
# los complementos de Paint.NET en Linux, macOS y FreeBSD (el sistema de complementos «OpenD2D»,
# el predeterminado). Se compila con cargo en cada compilación: por defecto, lo último de su
# repositorio oficial (se descarga la primera vez y se actualiza las siguientes; sin red, se usa lo
# descargado). KAINT_OPEND2D_REF elige una versión publicada (una etiqueta, como v0.1.0-beta.1) y
# KAINT_OPEND2D_SOURCE una carpeta con su código (por ejemplo, 2dlocal/). build.sh pregunta cuál.
# Sin cargo ni git, Kaint se compila igual (los complementos usan mono sin OpenD2D, o Wine).
if(NOT WIN32)
    set(KAINT_OPEND2D AUTO CACHE STRING "Compilar OpenD2D para los complementos de Paint.NET: AUTO, ON u OFF")
    set_property(CACHE KAINT_OPEND2D PROPERTY STRINGS AUTO ON OFF)
    set(KAINT_OPEND2D_REF "latest" CACHE STRING "Versión de OpenD2D: latest (lo último), main o una etiqueta")
    set(KAINT_OPEND2D_SOURCE "" CACHE PATH "Carpeta con el código de OpenD2D (vacía: se descarga del repositorio oficial)")
    set(KAINT_OPEND2D_REPO "https://github.com/daijro/opend2d.git" CACHE STRING "Repositorio oficial de OpenD2D")
    find_program(KAINT_CARGO cargo HINTS "$ENV{HOME}/.cargo/bin")
    find_program(KAINT_GIT git)
    set(_kaint_opend2d OFF)
    if(KAINT_OPEND2D STREQUAL "ON")
        if(NOT KAINT_CARGO)
            message(FATAL_ERROR "Kaint: KAINT_OPEND2D=ON necesita cargo (Rust) para compilar OpenD2D")
        endif()
        set(_kaint_opend2d ON)
    elseif(KAINT_OPEND2D STREQUAL "AUTO" AND KAINT_CARGO AND (KAINT_GIT OR KAINT_OPEND2D_SOURCE))
        set(_kaint_opend2d ON)
    endif()
    if(_kaint_opend2d)
        set(OPEND2D_OUT "${CMAKE_BINARY_DIR}/opend2d")
        if(KAINT_OPEND2D_SOURCE)
            set(_kaint_opend2d_what "${KAINT_OPEND2D_SOURCE}")
        else()
            set(_kaint_opend2d_what "${KAINT_OPEND2D_REF}")
        endif()
        add_custom_target(opend2d ALL
            COMMAND ${CMAKE_COMMAND} "-DCARGO=${KAINT_CARGO}" "-DGIT=${KAINT_GIT}" "-DREPO=${KAINT_OPEND2D_REPO}"
                    "-DREF=${KAINT_OPEND2D_REF}" "-DSOURCE=${KAINT_OPEND2D_SOURCE}" "-DWORK=${CMAKE_BINARY_DIR}/opend2d-build"
                    "-DOUT=${OPEND2D_OUT}" "-DREQUIRED=${KAINT_OPEND2D}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildOpenD2D.cmake"
            COMMENT "OpenD2D (${_kaint_opend2d_what})" VERBATIM ${KAINT_USES_TERMINAL})
        install(DIRECTORY "${OPEND2D_OUT}/" DESTINATION ${CMAKE_INSTALL_LIBDIR}/kaint/opend2d OPTIONAL
                USE_SOURCE_PERMISSIONS)
        message(STATUS "Kaint: OpenD2D para los complementos de Paint.NET (${_kaint_opend2d_what}, con ${KAINT_CARGO})")
    else()
        message(STATUS "Kaint: sin OpenD2D (hace falta cargo); los complementos de Paint.NET usan mono sin él, o Wine")
    endif()
endif()

install(FILES src/core/plugins/KaintPlugin.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/kaint)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(KAINT_WARNINGS -Wall -Wextra)
elseif(MSVC)
    set(KAINT_WARNINGS /W3)
endif()
target_compile_options(kaintcore PRIVATE ${KAINT_WARNINGS})
target_compile_options(kaintui PRIVATE ${KAINT_WARNINGS})
target_compile_options(kaint PRIVATE ${KAINT_WARNINGS})

# ---------------------------------------------------------------------------
# Pruebas del núcleo (sin interfaz)
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    # Complementos de prueba
    add_library(kaint_example_plugin MODULE examples/plugin/ejemplo.c)
    target_include_directories(kaint_example_plugin PRIVATE src/core/plugins)
    set_target_properties(kaint_example_plugin PROPERTIES PREFIX "" OUTPUT_NAME "kaint-ejemplo"
                          LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test-plugins" C_VISIBILITY_PRESET hidden
                          AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_compile_options(kaint_example_plugin PRIVATE ${KAINT_WARNINGS})

    add_executable(kaint_core_tests tests/core_tests.cpp)
    target_link_libraries(kaint_core_tests PRIVATE kaintcore)
    target_compile_definitions(kaint_core_tests PRIVATE
        KAINT_TEST_PLUGIN="$<TARGET_FILE:kaint_example_plugin>"
        KAINT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        KAINT_APP_ID="${KAINT_APP_ID}" KAINT_VERSION="${PROJECT_VERSION}")
    add_dependencies(kaint_core_tests kaint_example_plugin)
    if(TARGET pdnbridge)
        set(PDN_TEST_PLUGIN "${CMAKE_BINARY_DIR}/test-plugins/KaintTestEffect.dll")
        pdn_rsp(rsp KaintTestEffect "${PDN_TEST_PLUGIN}" FLAGS -target:library ${PDN_STRICT} -r:System.Drawing.dll
                REFS ${PDN_REFS} SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/pdnplugin/KaintTestEffect.cs")
        add_custom_command(OUTPUT "${PDN_TEST_PLUGIN}"
            COMMAND ${KAINT_MCS} -nologo ${rsp}
            DEPENDS tests/pdnplugin/KaintTestEffect.cs ${PDN_OUTPUTS}
            COMMENT "Compilando KaintTestEffect.dll" VERBATIM)
        # Otro que solo funciona en Windows o Wine (llama a kernel32.dll): el respaldo de Wine.
        set(PDN_WINE_TEST_PLUGIN "${CMAKE_BINARY_DIR}/test-plugins/KaintWineTest.dll")
        pdn_rsp(rsp_wine KaintWineTest "${PDN_WINE_TEST_PLUGIN}" FLAGS -target:library ${PDN_STRICT} -r:System.Drawing.dll
                -r:System.Windows.Forms.dll
                REFS ${PDN_REFS} SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/pdnplugin/KaintWineTest.cs")
        add_custom_command(OUTPUT "${PDN_WINE_TEST_PLUGIN}"
            COMMAND ${KAINT_MCS} -nologo ${rsp_wine}
            DEPENDS tests/pdnplugin/KaintWineTest.cs ${PDN_OUTPUTS}
            COMMENT "Compilando KaintWineTest.dll" VERBATIM)
        add_custom_target(kaint_test_pdn_plugin DEPENDS "${PDN_TEST_PLUGIN}" "${PDN_WINE_TEST_PLUGIN}")
        add_dependencies(kaint_core_tests pdnbridge kaint_test_pdn_plugin)
        target_compile_definitions(kaint_core_tests PRIVATE KAINT_TEST_PDN_PLUGIN="${PDN_TEST_PLUGIN}"
                                   KAINT_TEST_WINE_PLUGIN="${PDN_WINE_TEST_PLUGIN}")
    endif()
    # Formato de archivo de prueba para el sistema .NET (FileType clásico de Paint.NET)
    if(TARGET pdnhost5)
        set(PDN5_TEST_FILETYPE "${CMAKE_BINARY_DIR}/test-plugins/KaintTestFileType.dll")
        add_custom_command(OUTPUT "${PDN5_TEST_FILETYPE}"
            # (msbuild y no build: «dotnet build» siempre imprime su resumen de avisos y errores.)
            COMMAND ${KAINT_DOTNET} msbuild "${CMAKE_CURRENT_SOURCE_DIR}/tests/pdnfiletype/KaintTestFileType.csproj" -restore
                    -nologo -p:Configuration=Release -m:1 -nodeReuse:false -v:q -clp:ErrorsOnly "-p:PdnHostDir=${PDN5_OUT}"
                    "-p:BaseIntermediateOutputPath=${CMAKE_BINARY_DIR}/pdnfiletype-obj/" "-p:OutDir=${CMAKE_BINARY_DIR}/test-plugins/"
            DEPENDS tests/pdnfiletype/KaintTestFileType.cs tests/pdnfiletype/KaintTestFileType.csproj "${PDN5_OUT}/PdnBridge.dll"
            COMMENT "Compilando KaintTestFileType.dll" VERBATIM)
        add_custom_target(kaint_test_pdn_filetype DEPENDS "${PDN5_TEST_FILETYPE}")
        add_dependencies(kaint_core_tests pdnhost5 kaint_test_pdn_filetype)
        target_compile_definitions(kaint_core_tests PRIVATE KAINT_TEST_PDN_FILETYPE="${PDN5_TEST_FILETYPE}")
    endif()
    add_test(NAME core COMMAND kaint_core_tests)

    # Prueba de la interfaz (sin pantalla)
    add_executable(kaint_ui_smoke tests/ui_smoke.cpp)
    target_link_libraries(kaint_ui_smoke PRIVATE kaintui)
    add_test(NAME ui_smoke COMMAND kaint_ui_smoke)
    set_tests_properties(ui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Ficha de la aplicación y archivo .desktop (si están las herramientas de freedesktop)
    find_program(KAINT_APPSTREAMCLI appstreamcli)
    if(KAINT_APPSTREAMCLI)
        add_test(NAME metainfo COMMAND ${KAINT_APPSTREAMCLI} validate --no-net
                 "${CMAKE_CURRENT_SOURCE_DIR}/data/${KAINT_APP_ID}.metainfo.xml")
    endif()
    find_program(KAINT_DESKTOP_FILE_VALIDATE desktop-file-validate)
    if(KAINT_DESKTOP_FILE_VALIDATE AND UNIX AND NOT APPLE)
        add_test(NAME desktop_file COMMAND ${KAINT_DESKTOP_FILE_VALIDATE} "${CMAKE_CURRENT_BINARY_DIR}/${KAINT_APP_ID}.desktop")
    endif()
endif()

# ---------------------------------------------------------------------------
# Instalación
# ---------------------------------------------------------------------------
install(TARGETS kaint RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})
# Kaint para la web: el modo colaborativo la sirve a los navegadores de la red local para que se
# unan a una sesión (Configuración > Colaboración > Permitir unirse desde el navegador).
option(KAINT_INSTALL_WEB "Instalar Kaint para la web para los invitados del modo colaborativo" ON)
if(KAINT_INSTALL_WEB)
    install(DIRECTORY KaintHTML/ DESTINATION ${CMAKE_INSTALL_DATADIR}/kaint/KaintHTML
            PATTERN "tests" EXCLUDE PATTERN "package.json" EXCLUDE)
endif()
install(FILES third_party/quickjs-ng/LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR} RENAME QuickJS-ng-LICENSE.txt)
install(FILES data/licenses/PhotoCraft-LICENSE.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})
if(WIN32)
    qt_generate_deploy_app_script(TARGET kaint OUTPUT_SCRIPT KAINT_DEPLOY_SCRIPT NO_UNSUPPORTED_PLATFORM_ERROR)
    install(SCRIPT "${KAINT_DEPLOY_SCRIPT}")
    # Desinstalador (Uninstall.exe, en la carpeta de la instalación): lo abre "Aplicaciones
    # instaladas" al desinstalar Kaint instalado con build.bat. Sin Qt ni las DLL de MinGW (está
    # enlazado de forma estática), porque borra la carpeta bin donde están.
    configure_file(packaging/windows/uninstall.rc.in uninstall.rc @ONLY)
    add_executable(kaint_uninstall WIN32 packaging/windows/uninstall.cpp "${CMAKE_CURRENT_BINARY_DIR}/uninstall.rc")
    set_target_properties(kaint_uninstall PROPERTIES OUTPUT_NAME Uninstall AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_compile_definitions(kaint_uninstall PRIVATE UNICODE _UNICODE)
    target_link_libraries(kaint_uninstall PRIVATE shell32 ole32 advapi32 uuid)
    if(MINGW)
        target_link_options(kaint_uninstall PRIVATE -municode -static -s)
    endif()
    install(TARGETS kaint_uninstall RUNTIME DESTINATION .)
endif()
if(UNIX AND NOT APPLE) 
    configure_file(data/${KAINT_APP_ID}.desktop.in ${KAINT_APP_ID}.desktop @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${KAINT_APP_ID}.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    # Ficha de la aplicación para Flathub, Discover y GNOME Software
    install(FILES data/${KAINT_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    if(KAINT_ICON_SVG)
        install(FILES "${KAINT_ICON_SVG}"
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
                RENAME ${KAINT_APP_ID}.svg)
    endif()
    foreach(size ${KAINT_ICON_PNG_SIZES})
        install(FILES img/kaint-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME ${KAINT_APP_ID}.png)
    endforeach()
endif()

# ---------------------------------------------------------------------------
# Paquete .deb (./build.sh --deb)
# ---------------------------------------------------------------------------
set(CPACK_PACKAGE_NAME "kaint")
set(CPACK_PACKAGE_VENDOR "SSSerch")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Paint.NET-style image editor for Linux")
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
    "Kaint is a recreation of Paint.NET for Linux, built with C++ and Qt 6.\n\
Layers with blend modes, selections, editable tools, adjustments and\n\
effects with live preview, Paint.NET plugins and OpenRaster projects.")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "SSSerch")
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "${KAINT_REPOSITORY}")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-svg-plugins")
# (ffmpeg: el audio del editor de GIF, salvo WAV, y exportar vídeo.)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS
    "breeze-icon-theme, qt6-wayland, qt6-image-formats-plugins, kimageformat6-plugins, qt6-translations-l10n, ffmpeg")
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "mono-runtime, libmono-system-windows-forms4.0-cil, libgdiplus")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
include(CPack)

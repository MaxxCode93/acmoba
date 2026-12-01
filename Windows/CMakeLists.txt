cmake_minimum_required(VERSION 3.22)
project(FluxCopyDesktop VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC OFF)

option(FLUXCOPY_STATIC_MSVC_RUNTIME "Use static MSVC CRT (/MT) when linking static Qt" ON)
option(FLUXCOPY_BUILD_TESTS "Build standalone C++20 core unit tests" OFF)

if(MSVC AND FLUXCOPY_STATIC_MSVC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(FLUXCOPY_BUILD_TESTS)
    add_executable(fluxcopy_core_tests
        tests/core_tests.cpp
        src/core/crypto/XxHash64.cpp
        src/core/protocol/Flx1Protocol.cpp
        src/core/transfer/AdaptiveScheduler.cpp
    )
    target_include_directories(fluxcopy_core_tests PRIVATE src)
    if(MSVC)
        target_compile_options(fluxcopy_core_tests PRIVATE /utf-8 /W4 /EHsc)
    else()
        target_compile_options(fluxcopy_core_tests PRIVATE -Wall -Wextra)
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Sql Svg)

set(FLUXCOPY_CORE_SOURCES
    src/core/crypto/XxHash64.h
    src/core/crypto/XxHash64.cpp
    src/core/protocol/Flx1Protocol.h
    src/core/protocol/Flx1Protocol.cpp
    src/core/protocol/Flx1Client.h
    src/core/protocol/Flx1Client.cpp
    src/core/transfer/TransferModels.h
    src/core/transfer/AdaptiveScheduler.h
    src/core/transfer/AdaptiveScheduler.cpp
    src/core/transfer/TransferQueueDb.h
    src/core/transfer/TransferQueueDb.cpp
    src/core/transfer/SessionPool.h
    src/core/transfer/SessionPool.cpp
    src/core/transfer/TransferEngine.h
    src/core/transfer/TransferEngine.cpp
    src/core/device/DeviceModels.h
    src/core/device/AdbBridge.h
    src/core/device/AdbBridge.cpp
    src/core/device/MdnsDiscovery.h
    src/core/device/MdnsDiscovery.cpp
    src/core/device/DeviceManager.h
    src/core/device/DeviceManager.cpp
    src/core/sync/SyncManager.h
    src/core/sync/SyncManager.cpp
    src/core/win/WindowsIntegration.h
    src/core/win/WindowsIntegration.cpp
    src/core/win/ClipboardBridge.h
    src/core/win/ClipboardBridge.cpp
)

set(FLUXCOPY_APP_SOURCES
    src/app/AppConfig.h
    src/app/AppConfig.cpp
    src/app/SingleInstanceIpc.h
    src/app/SingleInstanceIpc.cpp
    src/app/FluxCopyApp.h
    src/app/FluxCopyApp.cpp
)

set(FLUXCOPY_UI_SOURCES
    src/ui/theme/ThemeTokens.h
    src/ui/theme/ThemeManager.h
    src/ui/theme/ThemeManager.cpp
    src/ui/theme/SvgIcons.h
    src/ui/theme/SvgIcons.cpp
    src/ui/widgets/FramelessWindow.h
    src/ui/widgets/FramelessWindow.cpp
    src/ui/widgets/CustomControls.h
    src/ui/widgets/CustomControls.cpp
    src/ui/widgets/FileIconProvider.h
    src/ui/widgets/FileIconProvider.cpp
    src/ui/surfaces/TrayFlyoutWindow.h
    src/ui/surfaces/TrayFlyoutWindow.cpp
    src/ui/surfaces/ExplorerFileModel.h
    src/ui/surfaces/ExplorerFileModel.cpp
    src/ui/surfaces/TurboQueuePanel.h
    src/ui/surfaces/TurboQueuePanel.cpp
    src/ui/surfaces/ExplorerWindow.h
    src/ui/surfaces/ExplorerWindow.cpp
    src/ui/surfaces/CompactTransferWindow.h
    src/ui/surfaces/CompactTransferWindow.cpp
    src/ui/surfaces/OnboardingWizard.h
    src/ui/surfaces/OnboardingWizard.cpp
    src/ui/surfaces/SettingsWindow.h
    src/ui/surfaces/SettingsWindow.cpp
)

set(FLUXCOPY_RESOURCES
    resources/resources.qrc
)
if(WIN32)
    list(APPEND FLUXCOPY_RESOURCES resources/fluxcopy.rc)
    if(MSVC)
        list(APPEND FLUXCOPY_RESOURCES resources/fluxcopy.manifest)
    endif()
endif()

qt_add_executable(FluxCopy
    WIN32
    src/main.cpp
    ${FLUXCOPY_CORE_SOURCES}
    ${FLUXCOPY_APP_SOURCES}
    ${FLUXCOPY_UI_SOURCES}
    ${FLUXCOPY_RESOURCES}
)

target_include_directories(FluxCopy PRIVATE src)

target_link_libraries(FluxCopy PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Sql
    Qt6::Svg
)

if(WIN32)
    target_link_libraries(FluxCopy PRIVATE
        dwmapi
        ws2_32
        shell32
        advapi32
        ole32
        user32
        gdi32
    )
    target_compile_definitions(FluxCopy PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
endif()

if(MSVC)
    target_compile_definitions(FluxCopy PRIVATE FLUXCOPY_CMAKE_MSVC_MANIFEST)
    target_compile_options(FluxCopy PRIVATE /utf-8 /W4 /EHsc /permissive-)
elseif(MINGW)
    target_compile_options(FluxCopy PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
    target_link_options(FluxCopy PRIVATE -static-libgcc -static-libstdc++)
endif()

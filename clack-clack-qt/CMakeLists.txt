cmake_minimum_required(VERSION 3.21)

project(clack-clack-qt
    VERSION 0.1.0
    DESCRIPTION "Clack Clack 键鼠同步桌宠（Qt 6 / C++ 实现）"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

# 前端资产与垫片脚本都从磁盘目录读取，便于调试；打包阶段再评估改用 Qt 资源。
set(CLACK_FRONTEND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/frontend"
    CACHE PATH "前端资产目录（index.html 与 assets/ 所在位置）")
set(CLACK_SHIM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/shim"
    CACHE PATH "垫片脚本目录（qwebchannel.js 与 clack-shim.js）")

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Widgets WebEngineWidgets WebChannel)
find_package(OpenSSL REQUIRED)
set(CLACK_PLATFORM_SOURCES "")
if(WIN32)
    list(APPEND CLACK_PLATFORM_SOURCES
        src/input/windowsinputsource.cpp
        src/input/windowsinputsource.h)
else()
    find_package(X11 REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(XI REQUIRED IMPORTED_TARGET xi)
    pkg_check_modules(XEXT REQUIRED IMPORTED_TARGET xext)
    pkg_check_modules(APPINDICATOR REQUIRED IMPORTED_TARGET ayatana-appindicator3-0.1 gtk+-3.0)
    list(APPEND CLACK_PLATFORM_SOURCES
        src/input/x11inputsource.cpp
        src/input/x11inputsource.h
        src/window/x11windowops.cpp
        src/window/x11windowops.h)
endif()

add_executable(clack-clack-qt
    src/main.cpp
    src/app/appindicator.cpp
    src/app/appindicator.h
    src/app/autostart.cpp
    src/app/autostart.h
    src/app/singleinstance.cpp
    src/app/singleinstance.h
    src/app/tray.cpp
    src/app/tray.h
    src/assetserver/assetrequesthandler.cpp
    src/assetserver/assetrequesthandler.h
    src/contract/bridge.cpp
    src/contract/bridge.h
    src/contract/petinputframe.cpp
    src/contract/petinputframe.h
    src/input/inputsource.h
    src/settings/settingsstore.cpp
    src/settings/settingsstore.h
    src/updater/assetupdater.cpp
    src/updater/assetupdater.h
    src/updater/ed25519.h
    src/updater/updater.cpp
    src/updater/updater.h
    src/shim/shiminjector.cpp
    src/shim/shiminjector.h
    src/window/petpage.cpp
    src/window/petpage.h
    src/window/settingswindow.cpp
    src/window/settingswindow.h
    src/window/petwindow.cpp
    src/window/petwindow.h
    src/window/windowplugin.cpp
    src/window/windowplugin.h
    ${CLACK_PLATFORM_SOURCES}
)

target_include_directories(clack-clack-qt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_compile_definitions(clack-clack-qt PRIVATE
    CLACK_FRONTEND_DIR="${CLACK_FRONTEND_DIR}"
    CLACK_SHIM_DIR="${CLACK_SHIM_DIR}"
    CLACK_ICON_PATH="${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/icon_64x64.png"
)

target_link_libraries(clack-clack-qt PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Widgets
    Qt6::WebEngineWidgets
    Qt6::WebChannel
    OpenSSL::Crypto
)

if(WIN32)
    target_link_libraries(clack-clack-qt PRIVATE user32)
else()
    target_link_libraries(clack-clack-qt PRIVATE
        X11::X11
        PkgConfig::XI
        PkgConfig::XEXT
        PkgConfig::APPINDICATOR)
endif()

include(GNUInstallDirs)

set(CLACK_INSTALL_DATADIR "${CMAKE_INSTALL_DATADIR}/clack-clack-qt")

install(TARGETS clack-clack-qt RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY frontend/ DESTINATION "${CLACK_INSTALL_DATADIR}/frontend")
install(FILES src/shim/qwebchannel.js src/shim/clack-shim.js
        DESTINATION "${CLACK_INSTALL_DATADIR}/shim")
install(FILES packaging/clack-clack-qt.desktop
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")

foreach(size 32 64 128 256 512 1024)
    install(FILES "resources/icons/icon_${size}x${size}.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps"
            RENAME clack-clack.png)
endforeach()

set(CPACK_PACKAGE_NAME "clack-clack-qt")
set(CPACK_PACKAGE_VERSION "0.2.41")
set(CPACK_PACKAGE_VENDOR "wangda")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Clack Clack 键鼠同步桌宠（Qt 6 实现）")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "wangda <wangda@uniontech.com>")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "libqt6core6, libqt6gui6, libqt6widgets6, libqt6network6, libqt6webenginewidgets6, libqt6webchannel6, libssl3, libx11-6, libxext6, libxi6, libgtk-3-0, libayatana-appindicator3-1")
include(CPack)

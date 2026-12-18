# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

set(CMAKE_AUTOMOC ON)

find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui DBus WaylandClient)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
find_package(TreelandProtocols 0.8 REQUIRED)

add_executable(dde-treeland-display
    main.cpp
    treelanddisplaybridge.cpp
    treelanddisplaybridge.h
)

# Bind the Treeland output protocols directly so the daemon works with the
# Treeland compositor, which does not expose the KWayland output D-Bus
# interfaces used by the old startdde/dde-wloutput-daemon stack.
qt_generate_wayland_protocol_client_sources(dde-treeland-display
    PRIVATE_CODE
    FILES
        ${TREELAND_PROTOCOLS_DATA_DIR}/treeland-output-manager-unstable-v2.xml
        ${TREELAND_PROTOCOLS_DATA_DIR}/treeland-output-uuid-unstable-v1.xml
)
target_sources(dde-treeland-display PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/wayland-treeland-output-manager-unstable-v2-protocol.c
    ${CMAKE_CURRENT_BINARY_DIR}/wayland-treeland-output-uuid-unstable-v1-protocol.c
)

target_link_libraries(dde-treeland-display PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::DBus
    Qt${QT_VERSION_MAJOR}::WaylandClient
    PkgConfig::WaylandClient
)

install(TARGETS dde-treeland-display DESTINATION ${CMAKE_INSTALL_BINDIR})

cmake_minimum_required(VERSION 3.25)
project(hello VERSION 3.0.0 LANGUAGES C CXX)

# Seule source de la version : le fichier VERSION (relu par packaging/bundle.sh et install.sh).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" HELLO_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)

option(HELLO_BUILD_TESTS "Compiler les tests Qt Test" ON)
set(HELLO_LAYER_SHELL "AUTO" CACHE STRING "Fenêtre layer-shell via LayerShellQt (AUTO, ON, OFF)")
set_property(CACHE HELLO_LAYER_SHELL PROPERTY STRINGS AUTO ON OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core DBus Gui Qml Quick Svg Network Widgets)
qt_standard_project_setup(REQUIRES 6.5)

set(HELLO_HAVE_LAYER_SHELL OFF)
if(NOT HELLO_LAYER_SHELL STREQUAL "OFF")
  if(HELLO_LAYER_SHELL STREQUAL "ON")
    find_package(LayerShellQt REQUIRED)
  else()
    find_package(LayerShellQt QUIET)
  endif()
  if(LayerShellQt_FOUND)
    set(HELLO_HAVE_LAYER_SHELL ON)
  endif()
endif()
message(STATUS "Hello : layer-shell ${HELLO_HAVE_LAYER_SHELL}")

# Flou KWin et jeton d'activation XDG (xdg-activation-v1) via KWindowSystem, facultatif.
set(HELLO_KWINDOWSYSTEM "AUTO" CACHE STRING "Flou KWin et jeton d'activation via KF6WindowSystem (AUTO, ON, OFF)")
set_property(CACHE HELLO_KWINDOWSYSTEM PROPERTY STRINGS AUTO ON OFF)
set(HELLO_HAVE_KWINDOWSYSTEM OFF)
if(NOT HELLO_KWINDOWSYSTEM STREQUAL "OFF")
  if(HELLO_KWINDOWSYSTEM STREQUAL "ON")
    find_package(KF6WindowSystem REQUIRED)
  else()
    find_package(KF6WindowSystem QUIET)
  endif()
  if(KF6WindowSystem_FOUND)
    set(HELLO_HAVE_KWINDOWSYSTEM ON)
  endif()
endif()
message(STATUS "Hello : KWindowSystem ${HELLO_HAVE_KWINDOWSYSTEM}")

find_package(PkgConfig QUIET)
find_program(WAYLAND_SCANNER wayland-scanner)
set(HELLO_HAVE_WAYLAND_DATA_CONTROL OFF)
set(HELLO_WAYLAND_PROTO_SRCS)
if(PkgConfig_FOUND AND WAYLAND_SCANNER)
  pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
  if(WAYLAND_CLIENT_FOUND)
    set(HELLO_HAVE_WAYLAND_DATA_CONTROL ON)
    set(HELLO_PROTO_DIR "${CMAKE_CURRENT_BINARY_DIR}/protocols")
    file(MAKE_DIRECTORY "${HELLO_PROTO_DIR}")

    # Préfère les XML système (/usr/share/wayland-protocols, wlr-protocols, Qt6), repli sur protocols/.
    set(EXT_DATA_CONTROL_XML "/usr/share/wayland-protocols/staging/ext-data-control/ext-data-control-v1.xml")
    if(NOT EXISTS "${EXT_DATA_CONTROL_XML}")
      set(EXT_DATA_CONTROL_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/ext-data-control-v1.xml")
    endif()

    set(WLR_DATA_CONTROL_XML "/usr/share/wlr-protocols/unstable/wlr-data-control-unstable-v1.xml")
    if(NOT EXISTS "${WLR_DATA_CONTROL_XML}")
      set(WLR_DATA_CONTROL_XML "/usr/share/qt6/wayland/protocols/wlr-data-control/wlr-data-control-unstable-v1.xml")
    endif()
    if(NOT EXISTS "${WLR_DATA_CONTROL_XML}")
      set(WLR_DATA_CONTROL_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-data-control-unstable-v1.xml")
    endif()

    foreach(proto_spec
      "ext-data-control-v1|${EXT_DATA_CONTROL_XML}"
      "wlr-data-control-unstable-v1|${WLR_DATA_CONTROL_XML}")
      string(REPLACE "|" ";" parts "${proto_spec}")
      list(GET parts 0 proto_name)
      list(GET parts 1 proto_xml)
      set(proto_h "${HELLO_PROTO_DIR}/${proto_name}-client-protocol.h")
      set(proto_c "${HELLO_PROTO_DIR}/${proto_name}-client-protocol.c")
      add_custom_command(
        OUTPUT "${proto_h}"
        COMMAND "${WAYLAND_SCANNER}" client-header "${proto_xml}" "${proto_h}"
        DEPENDS "${proto_xml}"
        VERBATIM
      )
      add_custom_command(
        OUTPUT "${proto_c}"
        COMMAND "${WAYLAND_SCANNER}" private-code "${proto_xml}" "${proto_c}"
        DEPENDS "${proto_xml}" "${proto_h}"
        VERBATIM
      )
      list(APPEND HELLO_WAYLAND_PROTO_SRCS "${proto_h}" "${proto_c}")
    endforeach()
  endif()
endif()
message(STATUS "Hello : wayland data-control ${HELLO_HAVE_WAYLAND_DATA_CONTROL}")

add_compile_options(-Wall -Wextra -Wshadow)

# Bibliothèque : toute la logique, partagée par l'exécutable et les tests.
add_library(hello_lib STATIC
  src/core/paths.cpp
  src/core/json_store.cpp
  src/core/settings.cpp
  src/core/item.cpp
  src/core/item_model.cpp
  src/core/registries.cpp
  src/core/launcher_model.cpp
  src/core/application_context.cpp
  src/core/icon_provider.cpp
  src/core/kind_icons.cpp
  src/search/fuzzy.cpp
  src/search/usage.cpp
  src/search/launch_env.cpp
  src/search/app_index.cpp
  src/search/apps_source.cpp
  src/search/commands_source.cpp
  src/search/register_search.cpp
  src/features/grid/apps_mode.cpp
  src/features/uninstall/planner.cpp
  src/features/uninstall/executor.cpp
  src/features/uninstall/uninstall_mode.cpp
  src/style/style_service.cpp
  src/style/motion.cpp
  src/style/desktop_motion.cpp
  src/text/markdown.cpp
  src/text/latex_parser.cpp
  src/text/latex_layout.cpp
  src/text/markdown_view.cpp
  src/features/shell/shell_utils.cpp
  src/features/shell/terminal_buffer.cpp
  src/features/shell/shell_run.cpp
  src/features/shell/shell_history.cpp
  src/features/shell/output_host.cpp
  src/features/shell/shell_source.cpp
  src/features/shell/register_shell.cpp
  src/features/files/paths_utils.cpp
  src/features/files/folder_jump.cpp
  src/features/files/files_service.cpp
  src/features/files/file_url_source.cpp
  src/features/process/process_service.cpp
  src/features/process/ports_service.cpp
  src/features/process/network_info.cpp
  src/features/custom/custom_commands_source.cpp
  src/features/panel/plasma_panel.cpp
  src/features/stats/stats_host.cpp
  src/features/focus/focus_command.cpp
  src/features/clipboard/clipboard_store.cpp
  src/features/clipboard/data_control.cpp
  src/features/clipboard/clipboard_mode.cpp
  src/features/emoji/emoji_index.cpp
  src/features/emoji/emoji_mode.cpp
  src/features/colors/colors.cpp
  src/features/colors/color_mode.cpp
  src/system/autostart.cpp
  src/system/desktop.cpp
  src/system/hotkey.cpp
  src/system/notifications.cpp
  src/system/register_system.cpp
  src/system/single_instance.cpp
  src/system/tray.cpp
  src/system/updater.cpp
  src/system/window_controller.cpp
  src/agent/event_parser.cpp
  src/agent/confirm.cpp
  src/agent/context.cpp
  src/agent/engines.cpp
  src/agent/chat_store.cpp
  src/agent/agent_run.cpp
  src/agent/agent_desktop.cpp
  src/agent/agent_mode.cpp
  src/agent/chats_mode.cpp
  src/settings-ui/settings_host.cpp
  src/settings-ui/register_settings.cpp
  src/register.cpp
  ${HELLO_WAYLAND_PROTO_SRCS}
)
target_include_directories(hello_lib PUBLIC src)
if(HELLO_HAVE_WAYLAND_DATA_CONTROL)
  target_include_directories(hello_lib PRIVATE "${HELLO_PROTO_DIR}")
  target_link_libraries(hello_lib PRIVATE PkgConfig::WAYLAND_CLIENT)
  target_compile_definitions(hello_lib PUBLIC HELLO_HAVE_WAYLAND_DATA_CONTROL)
endif()
target_compile_definitions(hello_lib PUBLIC
  HELLO_VERSION="${HELLO_VERSION}"
  APP_ID="io.github.matthieuleconte1.Hello"
)
target_link_libraries(hello_lib PUBLIC Qt6::Core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Svg Qt6::Network
  Qt6::Widgets)
if(HELLO_HAVE_LAYER_SHELL)
  # Détection de zwlr_layer_shell_v1 dans le registre Wayland (window_controller.cpp).
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
  target_link_libraries(hello_lib PUBLIC LayerShellQt::Interface PkgConfig::WAYLAND_CLIENT)
  target_compile_definitions(hello_lib PUBLIC HELLO_HAVE_LAYER_SHELL)
endif()
if(HELLO_HAVE_KWINDOWSYSTEM)
  target_link_libraries(hello_lib PUBLIC KF6::WindowSystem)
  target_compile_definitions(hello_lib PUBLIC HELLO_HAVE_KWINDOWSYSTEM)
endif()

file(GLOB HELLO_ICONS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS data/icons/*.svg)
qt_add_resources(hello_lib "hello_icons" PREFIX "/" FILES ${HELLO_ICONS})
qt_add_resources(hello_lib "hello_fonts" PREFIX "/" FILES data/fonts/Newsreader.ttf data/fonts/Onest.ttf data/fonts/OFL.txt
    data/icons/LICENSE-phosphor)

file(GLOB HELLO_EMOJI_DATA RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS data/emoji/*.json)
qt_add_resources(hello_lib "hello_emoji" PREFIX "/" FILES ${HELLO_EMOJI_DATA})

qt_add_executable(hello src/main.cpp)
target_link_libraries(hello PRIVATE hello_lib)

add_subdirectory(src/qml)
target_link_libraries(hello PRIVATE hello_qmlplugin)

if(HELLO_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/cpp)
endif()

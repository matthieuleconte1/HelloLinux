cmake_minimum_required(VERSION 3.25)
project(hello VERSION 3.0.0 LANGUAGES CXX)

set(HELLO_VERSION "3.0.0-beta.1")
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)

option(HELLO_BUILD_TESTS "Compiler les tests Qt Test" ON)
set(HELLO_LAYER_SHELL "AUTO" CACHE STRING "Fenêtre layer-shell via LayerShellQt (AUTO, ON, OFF)")
set_property(CACHE HELLO_LAYER_SHELL PROPERTY STRINGS AUTO ON OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core DBus Gui Qml Quick Svg)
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

# Flou du bureau derrière la carte (KWin) : facultatif.
find_package(KF6WindowSystem QUIET)
message(STATUS "Hello : flou KWin ${KF6WindowSystem_FOUND}")

add_compile_options(-Wall -Wextra)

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
  src/text/markdown.cpp
  src/text/latex_parser.cpp
  src/text/latex_layout.cpp
  src/text/markdown_view.cpp
  src/features/shell/desktop_actions.cpp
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
  src/register.cpp
)
target_include_directories(hello_lib PUBLIC src)
target_compile_definitions(hello_lib PUBLIC
  HELLO_VERSION="${HELLO_VERSION}"
  APP_ID="io.github.matthieuleconte1.Hello"
)
target_link_libraries(hello_lib PUBLIC Qt6::Core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Svg)
if(HELLO_HAVE_LAYER_SHELL)
  target_link_libraries(hello_lib PUBLIC LayerShellQt::Interface)
  target_compile_definitions(hello_lib PUBLIC HELLO_HAVE_LAYER_SHELL)
endif()
if(KF6WindowSystem_FOUND)
  target_link_libraries(hello_lib PUBLIC KF6::WindowSystem)
  target_compile_definitions(hello_lib PUBLIC HELLO_HAVE_KWINDOWSYSTEM)
endif()

file(GLOB HELLO_ICONS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS data/icons/*.svg)
qt_add_resources(hello_lib "hello_icons" PREFIX "/" FILES ${HELLO_ICONS})
qt_add_resources(hello_lib "hello_fonts" PREFIX "/" FILES data/fonts/Newsreader.ttf data/fonts/Onest.ttf data/fonts/OFL.txt
    data/icons/LICENSE-phosphor)

qt_add_executable(hello src/main.cpp)
target_link_libraries(hello PRIVATE hello_lib)

add_subdirectory(src/qml)
target_link_libraries(hello PRIVATE hello_qmlplugin)

if(HELLO_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/cpp)
endif()

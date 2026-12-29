cmake_minimum_required(VERSION 3.28)
project(hord VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -Wpedantic)

list(APPEND CMAKE_PREFIX_PATH ${CMAKE_SOURCE_DIR}/.deps/libghostty)
find_package(ghostty-vt 1.1 REQUIRED CONFIG)
find_package(PNG REQUIRED)

add_library(hord-core STATIC src/core/terminal.cpp src/core/protocol.cpp src/core/png.cpp)
target_include_directories(hord-core PUBLIC src)
target_link_libraries(hord-core PUBLIC ghostty-vt::ghostty-vt-static PRIVATE PNG::PNG)

add_executable(hord-host src/host/main.cpp src/host/imagefiles.cpp)
target_link_libraries(hord-host PRIVATE hord-core)
target_compile_definitions(hord-host PRIVATE HORD_VERSION="${PROJECT_VERSION}")
if(UNIX AND NOT APPLE)
  target_link_libraries(hord-host PRIVATE util)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Network Quick Test)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_library(hord-app STATIC)
if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 20)
  target_sources(hord-app PRIVATE src/app/machold.mm src/app/macmenus.mm src/app/macsecret.mm src/app/macsurround.mm)
  set_source_files_properties(src/app/machold.mm src/app/macmenus.mm src/app/macsecret.mm src/app/macsurround.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-Wno-unused-parameter")
  target_link_libraries(hord-app PRIVATE "-framework AppKit")
  set(menus src/app/qml/MacMenus.qml)
else()
  set(menus src/app/qml/WindowMenus.qml)
endif()
qt_add_qml_module(hord-app
  URI Hord
  OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Hord
  SOURCES
    src/app/alttap.cpp src/app/alttap.h
    src/app/glyphs.cpp src/app/glyphs.h
    src/app/hold.cpp src/app/hold.h
    src/app/hosts.cpp src/app/hosts.h
    src/app/keymap.cpp src/app/keymap.h
    src/app/keys.cpp src/app/keys.h
    src/app/localmodel.cpp src/app/localmodel.h
    src/app/logos.cpp src/app/logos.h
    src/app/macros.cpp src/app/macros.h
    src/app/panes.cpp src/app/panes.h
    src/app/parts.cpp src/app/parts.h
    src/app/preferences.cpp src/app/preferences.h
    src/app/redact.cpp src/app/redact.h
    src/app/secret.cpp src/app/secret.h
    src/app/session.cpp src/app/session.h
    src/app/settings.cpp src/app/settings.h
    src/app/shell.cpp src/app/shell.h
    src/app/surround.cpp src/app/surround.h
    src/app/switcher.cpp src/app/switcher.h
    src/app/terminalview.cpp src/app/terminalview.h
    src/app/cursortrail.cpp src/app/cursortrail.h
    src/app/cursorpreview.cpp src/app/cursorpreview.h
    src/app/theme.cpp src/app/theme.h
    src/app/window.cpp src/app/window.h
    src/app/workspace.cpp src/app/workspace.h
  QML_FILES
    src/app/qml/AboutWindow.qml
    src/app/qml/Choice.qml
    src/app/qml/CursorSample.qml
    src/app/qml/Divider.qml
    src/app/qml/EmptyProject.qml
    src/app/qml/Field.qml
    src/app/qml/FindBar.qml
    src/app/qml/GuideWindow.qml
    src/app/qml/HoldMessage.qml
    src/app/qml/Icon.qml
    src/app/qml/Main.qml
    src/app/qml/MenuEntry.qml
    src/app/qml/MenuSheet.qml
    ${menus}
    src/app/qml/ProjectList.qml
    src/app/qml/PushButton.qml
    src/app/qml/SearchBox.qml
    src/app/qml/SettingsPreview.qml
    src/app/qml/SettingsWindow.qml
    src/app/qml/ShortcutList.qml
    src/app/qml/StatusBar.qml
    src/app/qml/TerminalPane.qml
    src/app/qml/menus.js
)
qt_add_resources(hord-app icon PREFIX / BASE packaging FILES packaging/icon.png)
qt_add_resources(hord-app shaders PREFIX / BASE src/app FILES src/app/shaders/quads.vert.qsb src/app/shaders/quads.frag.qsb)
qt_add_resources(hord-app shell PREFIX /shell BASE src/shell FILES src/shell/hord.bash src/shell/zshenv src/shell/hord.fish)
qt_add_resources(hord-app guide PREFIX / BASE docs FILES docs/guide.md)
qt_add_resources(hord-app themes PREFIX / BASE src/app/themes FILES src/app/themes/themes.json)
qt_add_resources(hord-app redaction PREFIX / BASE src/app FILES src/app/redaction.json)
file(GLOB logos CONFIGURE_DEPENDS src/app/logos/*.svg)
qt_add_resources(hord-app logos PREFIX /logos BASE src/app/logos FILES ${logos})
qt_add_resources(hord-app keymaps PREFIX /keymaps BASE src/app/keymaps
  FILES src/app/keymaps/standard.json src/app/keymaps/vim.json src/app/keymaps/emacs.json src/app/keymaps/tmux.json)
target_include_directories(hord-app PUBLIC src src/app)
target_compile_definitions(hord-app PUBLIC HORD_VERSION="${PROJECT_VERSION}")
target_link_libraries(hord-app PUBLIC hord-core Qt6::Quick Qt6::Network)

qt_add_executable(hord src/app/main.cpp)
target_link_libraries(hord PRIVATE hord-app hord-appplugin)
add_dependencies(hord hord-host)
if(APPLE)
  set(icon ${CMAKE_SOURCE_DIR}/packaging/Hord.icns)
  target_sources(hord PRIVATE ${icon})
  set_source_files_properties(${icon} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(hord PROPERTIES
    MACOSX_BUNDLE TRUE
    OUTPUT_NAME Hord
    MACOSX_BUNDLE_BUNDLE_NAME Hord
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.donquinleone.hord
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_ICON_FILE Hord.icns)
  add_custom_command(TARGET hord POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:hord-host> $<TARGET_FILE_DIR:hord>)
endif()

option(HORD_DEV "Build Hord Dev, which follows changes to the source" OFF)
if(HORD_DEV)
  add_subdirectory(dev)
endif()

enable_testing()
add_executable(terminal-test tests/terminal_test.cpp)
target_link_libraries(terminal-test PRIVATE hord-core)
add_test(NAME terminal COMMAND terminal-test)

add_executable(images-test tests/images_test.cpp src/host/imagefiles.cpp)
target_include_directories(images-test PRIVATE src)
add_test(NAME images COMMAND images-test)

add_executable(redact-test tests/redact_test.cpp src/app/redact.cpp src/app/redact.h)
target_include_directories(redact-test PRIVATE src)
target_link_libraries(redact-test PRIVATE Qt6::Network)
qt_add_resources(redact-test redaction PREFIX / BASE src/app FILES src/app/redaction.json)
add_test(NAME redact COMMAND redact-test)

add_executable(host-test tests/host_test.cpp)
target_link_libraries(host-test PRIVATE hord-core)
add_test(NAME host COMMAND host-test $<TARGET_FILE:hord-host>)

qt_add_executable(window-test tests/window_test.cpp)
target_link_libraries(window-test PRIVATE hord-app hord-appplugin Qt6::Test)
add_dependencies(window-test hord-host)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tests/window_test.cpp)
file(STRINGS tests/window_test.cpp cases REGEX "^  void [A-Za-z]+\\(\\) {$")
list(TRANSFORM cases REPLACE "^  void ([A-Za-z]+).*" "\\1")
list(REMOVE_ITEM cases initTestCase init cleanup cleanupTestCase)
foreach(case ${cases})
  add_test(NAME ${case} COMMAND window-test ${case})
  set_tests_properties(${case} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endforeach()

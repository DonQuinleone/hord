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
if(UNIX AND NOT APPLE)
  target_link_libraries(hord-host PRIVATE util)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Network Quick Test)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_library(hord-app STATIC)
qt_add_qml_module(hord-app
  URI Hord
  OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Hord
  SOURCES
    src/app/hosts.cpp src/app/hosts.h
    src/app/keymap.cpp src/app/keymap.h
    src/app/keys.cpp src/app/keys.h
    src/app/session.cpp src/app/session.h
    src/app/settings.cpp src/app/settings.h
    src/app/switcher.cpp src/app/switcher.h
    src/app/terminalview.cpp src/app/terminalview.h
    src/app/workspace.cpp src/app/workspace.h
  QML_FILES
    src/app/qml/Icon.qml
    src/app/qml/Main.qml
    src/app/qml/ProjectList.qml
    src/app/qml/SearchBox.qml
    src/app/qml/StatusBar.qml
)
qt_add_resources(hord-app keymaps PREFIX /keymaps BASE src/app/keymaps
  FILES src/app/keymaps/standard.json src/app/keymaps/vim.json src/app/keymaps/emacs.json src/app/keymaps/tmux.json)
target_include_directories(hord-app PUBLIC src src/app)
target_link_libraries(hord-app PUBLIC hord-core Qt6::Quick Qt6::Network)

qt_add_executable(hord src/app/main.cpp)
target_link_libraries(hord PRIVATE hord-app hord-appplugin)
add_dependencies(hord hord-host)

enable_testing()
add_executable(terminal-test tests/terminal_test.cpp)
target_link_libraries(terminal-test PRIVATE hord-core)
add_test(NAME terminal COMMAND terminal-test)

add_executable(images-test tests/images_test.cpp src/host/imagefiles.cpp)
target_include_directories(images-test PRIVATE src)
add_test(NAME images COMMAND images-test)

add_executable(host-test tests/host_test.cpp)
target_link_libraries(host-test PRIVATE hord-core)
add_test(NAME host COMMAND host-test $<TARGET_FILE:hord-host>)

qt_add_executable(window-test tests/window_test.cpp)
target_link_libraries(window-test PRIVATE hord-app hord-appplugin Qt6::Test)
add_dependencies(window-test hord-host)
foreach(case jumpsAndCopies hasVimKeys choosesFromTheCommandList opensHostsAndTools organisesProjects
    keepsTerminalsRunning endsKeptTerminalsNobodyOpened asksBeforeAPasteThatRuns drawsImages drawsTheDesign restartsEndedTerminals keepsBrokenSettings keymapsAreValid readsHosts)
  add_test(NAME ${case} COMMAND window-test ${case})
  set_tests_properties(${case} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endforeach()

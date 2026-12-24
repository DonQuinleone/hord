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

add_executable(hord-host src/host/main.cpp)
target_link_libraries(hord-host PRIVATE hord-core)
if(UNIX AND NOT APPLE)
  target_link_libraries(hord-host PRIVATE util)
endif()

enable_testing()
add_executable(terminal-test tests/terminal_test.cpp)
target_link_libraries(terminal-test PRIVATE hord-core)
add_test(NAME terminal COMMAND terminal-test)

add_executable(host-test tests/host_test.cpp)
target_link_libraries(host-test PRIVATE hord-core)
add_test(NAME host COMMAND host-test $<TARGET_FILE:hord-host>)

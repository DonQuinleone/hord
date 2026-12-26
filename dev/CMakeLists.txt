qt_add_executable(hord-dev main.cpp development.cpp development.h)
target_compile_definitions(hord-dev PRIVATE
  HORD_SOURCE="${CMAKE_SOURCE_DIR}" HORD_BUILD="${CMAKE_BINARY_DIR}" HORD_CMAKE="${CMAKE_COMMAND}")
target_link_libraries(hord-dev PRIVATE hord-app hord-appplugin)
add_dependencies(hord-dev hord-host)
if(APPLE)
  set(icon ${CMAKE_CURRENT_SOURCE_DIR}/HordDev.icns)
  target_sources(hord-dev PRIVATE ${icon})
  set_source_files_properties(${icon} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(hord-dev PROPERTIES
    MACOSX_BUNDLE TRUE
    OUTPUT_NAME "Hord Dev"
    MACOSX_BUNDLE_BUNDLE_NAME "Hord Dev"
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.donquinleone.hord.dev
    MACOSX_BUNDLE_ICON_FILE HordDev.icns)
endif()
# A new file each time: macOS ends a running program whose file is written over.
set(host "$<TARGET_FILE_DIR:hord-dev>/hord-host")
add_custom_command(TARGET hord-dev POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -f ${host}
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:hord-host> ${host})

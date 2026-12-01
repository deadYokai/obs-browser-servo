target_compile_options(obs-browser PRIVATE $<IF:$<CONFIG:DEBUG>,/MTd,/MT>)

target_link_libraries(obs-browser PRIVATE Ws2_32)
target_sources(obs-browser PRIVATE deps/ip-string-windows.cpp)

configure_file(cmake/windows/obs-module.rc.in obs-browser.rc)
target_sources(obs-browser PRIVATE obs-browser.rc)

set(OBS_EXECUTABLE_DESTINATION "${OBS_PLUGIN_DESTINATION}")

add_custom_command(
  TARGET obs-browser
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${SERVO_INSTALL_PREFIX}/bin/servo_capi.dll" "$<TARGET_FILE_DIR:obs-browser>"
  COMMENT "Copying Servo C API DLL next to obs-browser")

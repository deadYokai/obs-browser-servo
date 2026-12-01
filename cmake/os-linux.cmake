target_sources(obs-browser PRIVATE deps/ip-string-posix.cpp)

add_custom_command(
  TARGET obs-browser
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${SERVO_INSTALL_PREFIX}/lib" "$<TARGET_FILE_DIR:obs-browser>"
  COMMENT "Copying Servo C API shared library next to obs-browser")

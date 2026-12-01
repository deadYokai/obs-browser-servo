set_target_properties(obs-browser PROPERTIES BUILD_RPATH "$ORIGIN/" INSTALL_RPATH "$ORIGIN/")

target_sources(obs-browser PRIVATE deps/ip-string-posix.cpp)

add_custom_command(
  TARGET obs-browser
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${SERVO_EMBED_ARTIFACT_DIR}/libobs_servo_embed.so" "$<TARGET_FILE_DIR:obs-browser>"
  COMMENT "Copying obs-servo-embed shared library next to obs-browser")

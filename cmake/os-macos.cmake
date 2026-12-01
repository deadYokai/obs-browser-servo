find_package(Qt6 REQUIRED Widgets)

target_link_libraries(obs-browser PRIVATE Qt::Widgets "$<LINK_LIBRARY:FRAMEWORK,CoreFoundation.framework>"
                                           "$<LINK_LIBRARY:FRAMEWORK,AppKit.framework>")

target_sources(obs-browser PRIVATE deps/ip-string-posix.cpp)

set_target_properties(
  obs-browser
  PROPERTIES AUTOMOC ON
             AUTOUIC ON
             AUTORCC ON
             BUILD_RPATH "@loader_path/"
             INSTALL_RPATH "@loader_path/")

add_custom_command(
  TARGET obs-browser
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${SERVO_EMBED_ARTIFACT_DIR}/libobs_servo_embed.dylib" "$<TARGET_FILE_DIR:obs-browser>"
  COMMENT "Copying obs-servo-embed dylib next to obs-browser")

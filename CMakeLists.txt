cmake_minimum_required(VERSION 3.28...3.30)

option(
    ENABLE_BROWSER
    "Enable browser source plugin (requires the Servo web engine)"
    OFF
)

if(NOT ENABLE_BROWSER)
    target_disable(obs-browser)
    target_disable_feature(
      obs-browser "Browser sources are not enabled by default (set SERVO_ROOT_DIR and ENABLE_BROWSER)"
    )

    return()
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(Servo REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)

add_library(obs-browser MODULE)
add_library(OBS::browser ALIAS obs-browser)

option(ENABLE_BROWSER_PANELS "Enable Qt web browser panel support" OFF)
mark_as_advanced(ENABLE_BROWSER_PANELS)

target_sources(
    obs-browser
    PRIVATE # cmake-format: sortable
        browser-client.cpp
        browser-client.hpp
        browser-version.h
        deps/base64/base64.cpp
        deps/base64/base64.hpp
        deps/ip-string.hpp
        deps/signal-restore.cpp
        deps/signal-restore.hpp
        deps/wide-string.cpp
        deps/wide-string.hpp
        obs-browser-source.cpp
        obs-browser-source.hpp
        servo-browser-plugin.cpp
        servo-thread.hpp
        servo-thread.cpp
)

target_include_directories(
    obs-browser
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/deps"
)

target_compile_features(obs-browser PRIVATE cxx_std_20)
target_link_libraries(
    obs-browser
    PRIVATE
        OBS::libobs
        OBS::frontend-api
        OBS::websocket-api
        nlohmann_json::nlohmann_json
        Servo::embed
)

add_dependencies(obs-browser servo_embed_build)

if(OS_WINDOWS)
    include(cmake/os-windows.cmake)
elseif(OS_MACOS)
    include(cmake/os-macos.cmake)
elseif(OS_LINUX)
    include(cmake/os-linux.cmake)
endif()

if(ENABLE_BROWSER_PANELS)
    include(cmake/feature-panels.cmake)
endif()

set_target_properties_obs(obs-browser PROPERTIES FOLDER plugins/obs-browser PREFIX "")

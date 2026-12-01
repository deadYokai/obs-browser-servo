include(FindPackageHandleStandardArgs)

set(_servo_crate_name "obs_servo_embed")
set(_servo_submodule_dir "${CMAKE_CURRENT_SOURCE_DIR}/servo")
set(_servo_embed_crate_dir "${CMAKE_CURRENT_SOURCE_DIR}/servo-embed")

set(SERVO_ROOT_DIR
    "${_servo_submodule_dir}"
    CACHE PATH
    "Path to a Servo source checkout (defaults to the bundled git submodule)"
)
set(SERVO_TARGET_TRIPLE
    ""
    CACHE STRING
    "Explicit Rust target triple to build obs-servo-embed for (default: host triple, i.e. no --target passed)"
)

if(NOT EXISTS "${_servo_embed_crate_dir}/Cargo.toml")
    message(
        FATAL_ERROR
        "obs-servo-embed not found at '${_servo_embed_crate_dir}'. "
        "Expected servo-embed/Cargo.toml, servo-embed/lib.rs and "
        "servo-embed/include/obs_servo_embed.h alongside this plugin's CMakeLists.txt."
    )
endif()

if(NOT EXISTS "${SERVO_ROOT_DIR}/components/servo/Cargo.toml")
    if(SERVO_ROOT_DIR STREQUAL "${_servo_submodule_dir}")
        message(
            FATAL_ERROR
            "Servo not found at '${SERVO_ROOT_DIR}' (the bundled git submodule).\n"
            "Initialize it with (from the obs-browser source directory):\n"
            "  git submodule update --init -- servo\n"
            "or point at a different checkout with -DSERVO_ROOT_DIR=..."
        )
    else()
        message(
            FATAL_ERROR
            "SERVO_ROOT_DIR ('${SERVO_ROOT_DIR}') does not look like a Servo checkout "
            "(missing components/servo/Cargo.toml)."
        )
    endif()
endif()

find_program(CARGO_EXECUTABLE cargo)
if(NOT CARGO_EXECUTABLE)
    message(
        FATAL_ERROR
        "cargo was not found on PATH; it is required to build the Servo embedding."
    )
endif()

set(_servo_cargo_env "")

if(OS_LINUX)
    find_program(_servo_llvm_config llvm-config)
    if(_servo_llvm_config)
        execute_process(
            COMMAND "${_servo_llvm_config}" --libdir
            OUTPUT_VARIABLE _servo_libclang_dir
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
    endif()
    find_library(
        SERVO_LIBCLANG_LIBRARY
        NAMES clang libclang.so.1
        PATHS "${_servo_libclang_dir}"
    )
    if(NOT SERVO_LIBCLANG_LIBRARY)
        message(
            FATAL_ERROR
            "libclang was not found; several of Servo's dependencies need it (via bindgen) to build.\n"
            "Install it with: sudo apt install -y clang libclang-dev"
        )
    endif()
    get_filename_component(
        _servo_libclang_dir
        "${SERVO_LIBCLANG_LIBRARY}"
        DIRECTORY
    )
    list(APPEND _servo_cargo_env "LIBCLANG_PATH=${_servo_libclang_dir}")

    find_path(SERVO_EGL_INCLUDE_DIR NAMES EGL/egl.h)
    if(NOT SERVO_EGL_INCLUDE_DIR)
        message(
            FATAL_ERROR
            "EGL headers were not found.\n"
            "Install them with: sudo apt install -y libegl1-mesa-dev libegl-dev"
        )
    endif()
endif()

set(_servo_cargo_target_dir "${SERVO_ROOT_DIR}/target")

if(OS_WINDOWS)
    set(_servo_mach_cmd "${SERVO_ROOT_DIR}/mach.bat")
    if(NOT EXISTS "${_servo_mach_cmd}")
        message(
            FATAL_ERROR
            "Could not find '${_servo_mach_cmd}' under SERVO_ROOT_DIR."
        )
    endif()

    add_custom_target(
        servo_mach_fetch
        COMMAND
            "${CMAKE_COMMAND}" -E env
            "CARGO_TARGET_DIR=${_servo_cargo_target_dir}" "${_servo_mach_cmd}"
            fetch
        WORKING_DIRECTORY "${SERVO_ROOT_DIR}"
        COMMENT
            "Running './mach fetch' to download Servo's vendored Windows build dependencies (moztools)"
        USES_TERMINAL
        VERBATIM
    )

    list(
        APPEND _servo_cargo_env
        "CC=clang-cl.exe"
        "CXX=clang-cl.exe"
        "MOZTOOLS_PATH=${_servo_cargo_target_dir}/dependencies/moztools/4.0"
    )
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_servo_cargo_profile "dev")
    set(_servo_profile_dir "debug")
else()
    set(_servo_cargo_profile "release")
    set(_servo_profile_dir "release")
endif()

set(_servo_cargo_args
    build
    -p
    obs-servo-embed
    --profile
    "${_servo_cargo_profile}"
)
if(SERVO_TARGET_TRIPLE)
    list(APPEND _servo_cargo_args --target "${SERVO_TARGET_TRIPLE}")
    set(_servo_artifact_dir
        "${_servo_cargo_target_dir}/${SERVO_TARGET_TRIPLE}/${_servo_profile_dir}"
    )
else()
    set(_servo_artifact_dir "${_servo_cargo_target_dir}/${_servo_profile_dir}")
endif()

set(_servo_toolchain_channel "")
if(EXISTS "${SERVO_ROOT_DIR}/rust-toolchain.toml")
    file(
        STRINGS "${SERVO_ROOT_DIR}/rust-toolchain.toml"
        _servo_toolchain_channel_line
        REGEX "^[ \t]*channel[ \t]*="
    )
    if(_servo_toolchain_channel_line)
        list(GET _servo_toolchain_channel_line 0 _servo_toolchain_channel_line)
        string(
            REGEX REPLACE ".*channel[ \t]*=[ \t]*\"([^\"]+)\".*"
            "\\1"
            _servo_toolchain_channel
            "${_servo_toolchain_channel_line}"
        )
    endif()
endif()

find_program(RUSTUP_EXECUTABLE rustup)

if(_servo_toolchain_channel AND RUSTUP_EXECUTABLE)
    set(_servo_cargo_invocation
        "${RUSTUP_EXECUTABLE}"
        run
        "${_servo_toolchain_channel}"
        "${CARGO_EXECUTABLE}"
    )
else()
    if(_servo_toolchain_channel AND NOT RUSTUP_EXECUTABLE)
        message(
            WARNING
            "Servo pins Rust ${_servo_toolchain_channel} via rust-toolchain.toml, but 'rustup' wasn't found on "
            "PATH to enforce it - falling back to whatever 'cargo' resolves to as-is. If the build fails with "
            "rustc-version-mismatch errors (error[E0514]), install rustup and run:\n"
            "  rustup toolchain install ${_servo_toolchain_channel}"
        )
    endif()
    set(_servo_cargo_invocation "${CARGO_EXECUTABLE}")
endif()

add_custom_target(
    servo_embed_build
    ALL
    COMMAND
        "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${_servo_cargo_target_dir}"
        ${_servo_cargo_env} ${_servo_cargo_invocation} ${_servo_cargo_args}
    WORKING_DIRECTORY "${_servo_embed_crate_dir}"
    COMMENT
        "Building obs-servo-embed via 'cargo build' (this can take a long time on first run)"
    USES_TERMINAL
    VERBATIM
)

if(TARGET servo_mach_fetch)
    add_dependencies(servo_embed_build servo_mach_fetch)
endif()

set(SERVO_EMBED_INCLUDE_DIR "${_servo_embed_crate_dir}/include")
set(SERVO_EMBED_ARTIFACT_DIR "${_servo_artifact_dir}")

if(NOT TARGET Servo::embed)
    add_library(Servo::embed SHARED IMPORTED GLOBAL)
    set_target_properties(
        Servo::embed
        PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${SERVO_EMBED_INCLUDE_DIR}"
    )

    if(OS_WINDOWS)
        set_target_properties(
            Servo::embed
            PROPERTIES
                IMPORTED_IMPLIB
                    "${_servo_artifact_dir}/${_servo_crate_name}.dll.lib"
                IMPORTED_LOCATION
                    "${_servo_artifact_dir}/${_servo_crate_name}.dll"
        )
    elseif(OS_MACOS)
        set_target_properties(
            Servo::embed
            PROPERTIES
                IMPORTED_LOCATION
                    "${_servo_artifact_dir}/lib${_servo_crate_name}.dylib"
        )
    else()
        set_target_properties(
            Servo::embed
            PROPERTIES
                IMPORTED_LOCATION
                    "${_servo_artifact_dir}/lib${_servo_crate_name}.so"
        )
    endif()

    add_dependencies(Servo::embed servo_embed_build)
endif()

find_package_handle_standard_args(Servo REQUIRED_VARS SERVO_EMBED_INCLUDE_DIR)

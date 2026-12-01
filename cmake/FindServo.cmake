#[=======================================================================[.rst:
FindServo
---------

Locates (and, if necessary, builds) the Servo C API and exposes it as the
imported target ``Servo::capi``.

obs-browser embeds the `Servo <https://servo.org>`_ web engine through its
C API (``<servo>/ffi/capi``, crate name ``servo-capi``) instead of CEF.

Building servo-capi itself is plain ``cargo`` + ``cargo-c`` - it is NOT
driven through Servo's ``./mach`` build system, which mostly orchestrates
building the *browser* (servoshell) across all its supported platforms.
The exact invocation below is copied from Servo's own tests
(``tests/capi/build.rs``) and from what its CI runs to build/test the C API
(``.github/workflows/{linux-common,macos,windows}.yml``, the ``capi`` job)
- not reverse-engineered - so it should track upstream's actual supported
path rather than drift from it.

``./mach`` is still involved in one place: on Windows, Servo vendors some
MSVC build dependencies (``moztools``) that ``./mach fetch`` downloads.
Servo's own CI runs that step before building servo-capi on Windows (and
apparently does not need to on Linux/macOS), so this module does too.

This module can either:

1. Build it from the bundled ``servo`` git submodule (the default - see
   ``.gitmodules``)::

     git submodule update --init -- servo
     cmake ...

2. Build it from some other Servo source checkout::

     cmake -DSERVO_ROOT_DIR=/path/to/servo ...

3. Consume an already-built ``cargo cinstall`` prefix (e.g. a CI artifact),
   skipping the build step entirely::

     cmake -DSERVO_CAPI_PREFIX=/path/to/install/prefix ...

Either way, the result is the imported target ``Servo::capi``.

Result variables
^^^^^^^^^^^^^^^^^

``Servo_FOUND``
  True if the Servo C API was located (and, if needed, a build was staged).
``SERVO_INSTALL_PREFIX``
  Prefix under which the Servo C API's headers/library live.

Cache variables
^^^^^^^^^^^^^^^

``SERVO_ROOT_DIR``
  Path to a Servo source checkout, used to build servo-capi from source.
  Defaults to the bundled ``servo`` git submodule.
``SERVO_CAPI_PREFIX``
  Path to a pre-built ``cargo cinstall`` prefix. Takes priority over
  ``SERVO_ROOT_DIR`` when set.
``SERVO_TARGET_TRIPLE``
  Explicit Rust target triple to build for. Defaults to whatever the host
  ``cargo``/``rustc`` resolve to on their own (i.e. no ``--target`` passed)
  - set this for cross-compiling.

#]=======================================================================]

include(FindPackageHandleStandardArgs)

set(_servo_capi_crate_name "servo_capi")
set(_servo_submodule_dir "${CMAKE_CURRENT_SOURCE_DIR}/servo")

set(SERVO_ROOT_DIR
    "${_servo_submodule_dir}"
    CACHE PATH "Path to a Servo source checkout, used to build servo-capi from source (defaults to the bundled git submodule)")
set(SERVO_CAPI_PREFIX
    ""
    CACHE PATH "Path to a pre-built 'cargo cinstall' prefix for servo-capi (skips building it, takes priority over SERVO_ROOT_DIR)")
set(SERVO_TARGET_TRIPLE
    ""
    CACHE STRING "Explicit Rust target triple to build servo-capi for (default: host triple, i.e. no --target passed)")

if(SERVO_CAPI_PREFIX)
  set(_servo_install_prefix "${SERVO_CAPI_PREFIX}")
  set(_servo_needs_build FALSE)
else()
  if(NOT EXISTS "${SERVO_ROOT_DIR}/ffi/capi/Cargo.toml")
    if(SERVO_ROOT_DIR STREQUAL "${_servo_submodule_dir}")
      # Default path, not overridden - almost certainly an uninitialized
      # submodule rather than a user-error, so give a more specific nudge.
      message(
        FATAL_ERROR
          "Servo not found at '${SERVO_ROOT_DIR}' (the bundled git submodule).\n"
          "Initialize it with (from the obs-browser source directory):\n"
          "  git submodule update --init -- servo\n"
          "or point at a different checkout/prefix with -DSERVO_ROOT_DIR=... "
          "or -DSERVO_CAPI_PREFIX=...")
    else()
      message(FATAL_ERROR "SERVO_ROOT_DIR ('${SERVO_ROOT_DIR}') does not look like a Servo checkout "
                           "(missing ffi/capi/Cargo.toml).")
    endif()
  endif()

  find_program(CARGO_EXECUTABLE cargo)
  if(NOT CARGO_EXECUTABLE)
    message(FATAL_ERROR "cargo was not found on PATH; it is required to build the Servo C API.")
  endif()

  find_program(CARGO_CINSTALL_EXECUTABLE cargo-cinstall)
  if(NOT CARGO_CINSTALL_EXECUTABLE)
    message(
      FATAL_ERROR
        "cargo-c is required to build the Servo C API, but 'cargo-cinstall' was not found on PATH.\n"
        "Install it with: cargo install cargo-c --version 0.10.23\n"
        "(0.10.23 is the version Servo's own CI pins; see .github/workflows/*.yml's 'capi' job.)")
  endif()

  # ---------------------------------------------------------------------
  # Platform-specific environment setup. These mirror the 'capi' job of
  # Servo's own linux-common.yml / macos.yml / windows.yml CI workflows -
  # see this file's header comment. None of this is specific to obs-browser;
  # it's what's needed for `cargo cinstall -p servo-capi` to succeed at all.
  # ---------------------------------------------------------------------
  set(_servo_cargo_env "")

  if(OS_LINUX)
    # CI: "Install LLVM and Clang" + "Set LIBCLANG_PATH env" + "Install EGL
    # library and headers" (libegl1-mesa-dev libegl-dev). We don't apt-get
    # install anything ourselves (that needs sudo and this module shouldn't
    # assume it's welcome to use it) - just detect and point at what's
    # there, or fail with the same install line CI uses.
    find_program(_servo_llvm_config llvm-config)
    if(_servo_llvm_config)
      execute_process(COMMAND "${_servo_llvm_config}" --libdir OUTPUT_VARIABLE _servo_libclang_dir
                                                                OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    find_library(SERVO_LIBCLANG_LIBRARY NAMES clang libclang.so.1 PATHS "${_servo_libclang_dir}")
    if(NOT SERVO_LIBCLANG_LIBRARY)
      message(
        FATAL_ERROR
          "libclang was not found; several of Servo's dependencies need it (via bindgen) to build.\n"
          "Install it with: sudo apt install -y clang libclang-dev")
    endif()
    get_filename_component(_servo_libclang_dir "${SERVO_LIBCLANG_LIBRARY}" DIRECTORY)
    list(APPEND _servo_cargo_env "LIBCLANG_PATH=${_servo_libclang_dir}")

    find_path(SERVO_EGL_INCLUDE_DIR NAMES EGL/egl.h)
    if(NOT SERVO_EGL_INCLUDE_DIR)
      message(FATAL_ERROR "EGL headers were not found.\n" "Install them with: sudo apt install -y libegl1-mesa-dev libegl-dev")
    endif()
  endif()

  if(OS_WINDOWS)
    # CI: "Passive bootstrap" (./mach fetch) before building, plus CC/CXX
    # pinned to clang-cl and MOZTOOLS_PATH pointing at what that fetch
    # downloaded. This is the one place an actual `./mach` invocation is
    # needed - it's what downloads Servo's vendored MSVC build
    # dependencies (moztools).
    if(OS_WINDOWS)
      set(_servo_mach_cmd "${SERVO_ROOT_DIR}/mach.bat")
    endif()
    if(NOT EXISTS "${_servo_mach_cmd}")
      message(FATAL_ERROR "Could not find '${_servo_mach_cmd}' under SERVO_ROOT_DIR.")
    endif()

    # Keep this in sync with CARGO_TARGET_DIR below - mach downloads
    # dependencies under '<target dir>/dependencies'.
    set(_servo_cargo_target_dir "${SERVO_ROOT_DIR}/target")

    add_custom_target(
      servo_mach_fetch
      COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${_servo_cargo_target_dir}" "${_servo_mach_cmd}" fetch
      WORKING_DIRECTORY "${SERVO_ROOT_DIR}"
      COMMENT "Running './mach fetch' to download Servo's vendored Windows build dependencies (moztools)"
      USES_TERMINAL VERBATIM)

    list(APPEND _servo_cargo_env "CC=clang-cl.exe" "CXX=clang-cl.exe"
         "MOZTOOLS_PATH=${_servo_cargo_target_dir}/dependencies/moztools/4.0")
  endif()

  set(_servo_install_prefix "${CMAKE_BINARY_DIR}/servo-capi-install")
  set(_servo_needs_build TRUE)
endif()

set(SERVO_INSTALL_PREFIX
    "${_servo_install_prefix}"
    CACHE PATH "Install prefix used for the Servo C API" FORCE)

# cargo-c only creates these on first build; pre-create them so the
# IMPORTED target below always has a directory to point its
# INTERFACE_INCLUDE_DIRECTORIES at (CMake errors on IMPORTED targets if the
# directory doesn't exist at configure time).
file(MAKE_DIRECTORY "${SERVO_INSTALL_PREFIX}/include")
file(MAKE_DIRECTORY "${SERVO_INSTALL_PREFIX}/lib")

if(_servo_needs_build)
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_servo_cargo_profile "dev") # cargo cinstall rejects the profile name "debug"
  else()
    set(_servo_cargo_profile "release")
  endif()

  # Mirrors tests/capi/build.rs's own `cargo cinstall` invocation exactly
  # (down to --destdir/--prefix/--meson-paths), since that's Servo's own
  # tested, working recipe for building this crate standalone.
  set(_servo_cargo_args
      cinstall
      -p
      servo-capi
      --profile
      "${_servo_cargo_profile}"
      --library-type
      cdylib
      --destdir
      "${SERVO_INSTALL_PREFIX}"
      --prefix
      /
      --meson-paths)
  if(SERVO_TARGET_TRIPLE)
    list(APPEND _servo_cargo_args --target "${SERVO_TARGET_TRIPLE}")
  endif()

  # Servo pins an exact Rust toolchain via rust-toolchain.toml. That's
  # normally honored automatically by rustup based on the working
  # directory - but only as long as nothing overrides it (an ambient
  # RUSTUP_TOOLCHAIN env var, a non-rustup system `cargo` earlier on PATH,
  # etc.), and when it's silently *not* honored, `cargo-c`'s build
  # dependencies (e.g. cbindgen's) can end up compiled by two different
  # rustc versions in the same target dir, which cargo detects too late
  # (error[E0514] "found crate compiled by an incompatible version of
  # rustc"). Rather than rely on ambient resolution, read the pinned
  # channel ourselves and force it with `rustup run`.
  set(_servo_toolchain_channel "")
  if(EXISTS "${SERVO_ROOT_DIR}/rust-toolchain.toml")
    file(STRINGS "${SERVO_ROOT_DIR}/rust-toolchain.toml" _servo_toolchain_channel_line REGEX "^[ \t]*channel[ \t]*=")
    if(_servo_toolchain_channel_line)
      list(GET _servo_toolchain_channel_line 0 _servo_toolchain_channel_line)
      string(REGEX REPLACE ".*channel[ \t]*=[ \t]*\"([^\"]+)\".*" "\\1" _servo_toolchain_channel
                            "${_servo_toolchain_channel_line}")
    endif()
  endif()

  find_program(RUSTUP_EXECUTABLE rustup)

  if(_servo_toolchain_channel AND RUSTUP_EXECUTABLE)
    set(_servo_cargo_invocation "${RUSTUP_EXECUTABLE}" run "${_servo_toolchain_channel}" "${CARGO_CINSTALL_EXECUTABLE}")
  else()
    if(_servo_toolchain_channel AND NOT RUSTUP_EXECUTABLE)
      message(
        WARNING
          "Servo pins Rust ${_servo_toolchain_channel} via rust-toolchain.toml, but 'rustup' wasn't found on "
          "PATH to enforce it - falling back to whatever 'cargo-cinstall' resolves to as-is. If the build fails "
          "with rustc-version-mismatch errors (error[E0514]), install rustup and run:\n"
          "  rustup toolchain install ${_servo_toolchain_channel}")
    endif()
    set(_servo_cargo_invocation "${CARGO_CINSTALL_EXECUTABLE}")
  endif()

  # NOTE: this always re-invokes cargo; cargo's own incremental build
  # tracking makes unchanged re-runs cheap, but the very first build
  # compiles all of Servo and its dependencies and can take a long time.
  # CARGO_TARGET_DIR is pinned explicitly too, defensively: an ambient
  # override of it is the other common way to end up with crates from
  # unrelated toolchains/projects mixed into the same target directory.
  # (On Windows this must match servo_mach_fetch's CARGO_TARGET_DIR above,
  # since that's where it downloads MOZTOOLS_PATH's contents to.)
  add_custom_target(
    servo_capi_build
    ALL
    COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${SERVO_ROOT_DIR}/target" ${_servo_cargo_env}
            ${_servo_cargo_invocation} ${_servo_cargo_args}
    WORKING_DIRECTORY "${SERVO_ROOT_DIR}"
    COMMENT "Building Servo C API via 'cargo cinstall' (this can take a long time on first run)"
    USES_TERMINAL VERBATIM)

  if(TARGET servo_mach_fetch)
    add_dependencies(servo_capi_build servo_mach_fetch)
  endif()
else()
  # Nothing to build - the prefix is already populated.
  add_custom_target(servo_capi_build)
endif()

# cbindgen's generated header has a couple of known issues (see the script
# itself) - patch them every time the header is (re)generated, whether it
# came from a fresh build above or an already-built SERVO_CAPI_PREFIX.
add_custom_command(
  TARGET servo_capi_build
  POST_BUILD
  COMMAND "${CMAKE_COMMAND}" "-DHEADER=${SERVO_INSTALL_PREFIX}/include/servo/servo_capi.h" -P
          "${CMAKE_CURRENT_LIST_DIR}/PatchServoHeader.cmake"
  COMMENT "Patching generated servo_capi.h")

if(NOT TARGET Servo::capi)
  add_library(Servo::capi SHARED IMPORTED GLOBAL)
  set_target_properties(Servo::capi PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${SERVO_INSTALL_PREFIX}/include")

  # cargo-c follows each platform's normal shared-library conventions. We
  # name the artifacts directly instead of going through pkg-config,
  # because pkg_check_modules() wants the .pc file to already exist at
  # configure time, which isn't true on a clean build.
  if(OS_WINDOWS)
    # NOTE: --meson-paths (passed above) makes the import library
    # 'servo_capi.lib' rather than cargo-c's usual 'servo_capi.dll.lib' -
    # see the comment next to it in tests/capi/build.rs.
    set_target_properties(
      Servo::capi
      PROPERTIES IMPORTED_IMPLIB "${SERVO_INSTALL_PREFIX}/lib/${_servo_capi_crate_name}.lib"
                 IMPORTED_LOCATION "${SERVO_INSTALL_PREFIX}/bin/${_servo_capi_crate_name}.dll")
  elseif(OS_MACOS)
    set_target_properties(Servo::capi PROPERTIES IMPORTED_LOCATION
                                                  "${SERVO_INSTALL_PREFIX}/lib/lib${_servo_capi_crate_name}.dylib")
  else()
    set_target_properties(Servo::capi PROPERTIES IMPORTED_LOCATION
                                                  "${SERVO_INSTALL_PREFIX}/lib/lib${_servo_capi_crate_name}.so")
  endif()

  add_dependencies(Servo::capi servo_capi_build)
endif()

find_package_handle_standard_args(Servo REQUIRED_VARS SERVO_INSTALL_PREFIX)

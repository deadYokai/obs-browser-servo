# Patches known issues in the cbindgen-generated servo_capi.h. Invoked as a
# POST_BUILD step on the servo_capi_build target in FindServo.cmake, so it
# re-applies every time the header is regenerated.
#
# Usage: cmake -DHEADER=/path/to/servo_capi.h -P PatchServoHeader.cmake

file(READ "${HEADER}" content)

# --- Fix 1: makes `bool` etc. usable from C++ TUs, not just C23 ----------
string(REPLACE "#if __STDC_VERSION__ >= 202311L"
               "#if defined(__cplusplus) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L)" content
               "${content}")

# --- Fix 2: duplicate conflicting enum typedefs ---------------------------
# cbindgen.toml force-exports DiagnosticsLoggingOption/LoadStatus/
# ScreenshotCaptureError via `[export] include` because they're only
# reachable transitively otherwise. For types handled this way, this
# version of cbindgen seems to emit them twice: once as the real
# `enum ServoFoo { ... };` definition (discovered via normal signature
# parsing) and once as a redundant `typedef int32_t ServoFoo;` (the
# fallback it uses for an unresolved/force-exported reference) - which then
# conflicts with the enum's own tag name. The enum definition alone is
# sufficient (its tag name is directly usable as a type, in both C and
# C++), so just drop the stray extra typedef line for each.
#
# If cbindgen.toml's [export] include list grows, add the new name(s) here
# too if the same conflicting-declaration error shows up for them.
set(_servo_duplicate_enum_typedefs ServoDiagnosticsLoggingOption ServoLoadStatus ServoScreenshotCaptureError)

foreach(_name IN LISTS _servo_duplicate_enum_typedefs)
  string(FIND "${content}" "enum ${_name}" _enum_pos)
  string(FIND "${content}" "typedef int32_t ${_name};" _typedef_pos)
  if(_enum_pos GREATER -1 AND _typedef_pos GREATER -1)
    string(REPLACE "typedef int32_t ${_name};\n" "" content "${content}")
  endif()
endforeach()

file(WRITE "${HEADER}" "${content}")

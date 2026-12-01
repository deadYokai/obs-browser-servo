# obs-browser-servo

> Proof of concept, that not only CEF can be as embedded  
> but also [Servo](https://servo.org)

obs-browser introduces a cross-platform Browser Source. A Browser Source allows the user to integrate web-based overlays into their scenes, with access to modern web APIs.

Additionally, obs-browser enables Service Integration (linking third party services) and Browser Docks (webpages loaded into the interface itself) on all supported platforms, including Wayland (Linux).

## Building

OBS Browser cannot be built standalone. It is built as part of OBS Studio.

Servo is vendored as a git submodule at `servo/`. Initialize it once, then
build with `ENABLE_BROWSER` on:

```sh
git submodule update --init -- servo
cmake -S . -B build \
  -DENABLE_BROWSER=ON \
  ...<the rest of your normal obs-studio CMake invocation>...
```

This additionally requires `cargo` and [`cargo-c`](https://github.com/lu-zero/cargo-c)
(`cargo install cargo-c`) on `PATH`, since the Servo C API is built from
source via `cargo cinstall` as part of the CMake configure/build. To build
against a different Servo checkout, pass `-DSERVO_ROOT_DIR=/path/to/it`
instead of initializing the submodule. 

## Status of Servo

Servo's C API is intentionally minimal today. It covers creating a webview
and loading/painting it, but it does **not** yet expose everything
obs-browser depends on:

| Capability                                   | obs-browser use                          | `servo-capi` today |
| --------------------------------------------- | ----------------------------------------- | ------------------- |
| Synchronous per-frame pixel/texture readback   | OSR paint -> OBS texture                  | Only `servo_webview_paint` (into its own surface) + an async `take_screenshot` |
| Mouse/keyboard/scroll injection                | `browser-client.cpp`, keyboard helpers    | Not exposed (https://github.com/servo/servo/pull/49334) |
| JS <-> native bridge (`window.obsstudio`)      | `browser-app.cpp`, scheme handler         | Not exposed (https://github.com/servo/servo/pull/44469, https://github.com/servo/servo/pull/40513, https://github.com/servo/servo/issues/35665) |
| Custom scheme handler (`http://absolute/...`) | `browser-scheme.cpp`                      | Not exposed (possibly https://github.com/servo/servo/pull/49332) |
| DevTools / dockable panel                      | `panel/*`                                  | No equivalent concept yet |
| GPU shared-texture interop (D3D11/GL)          | `browser-client.cpp` OSR                  | Only a software rendering context is exposed |

Servo's multi-process subprocess model also doesn't exist the way CEF's
does (Servo is single-process/multi-threaded), which is a *simplification*:
the whole `obs-browser-page` helper executable and its supporting CEF `App`
plumbing go away entirely rather than needing a Servo equivalent.

**Wayland is another simplification.** CEF's Browser
Dock panel needed to embed a native X11 window into its Qt dock widget,
which doesn't work under Wayland - hence the old README's "except for
Wayland" caveat. `servo-capi` has no concept of a native windowed view at
all: its only rendering context (`servo_rendering_context_create_software`,
in `ffi/capi/rendering_context.rs`) is a headless CPU pixel buffer, which
gets blitted into whatever the embedder wants - an OBS texture for Browser
Source, or a `QImage`/`QWidget` for Browser Docks. Neither path touches
X11 or Wayland APIs, so there's nothing windowing-system-specific to port

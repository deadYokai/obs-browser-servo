//! obs-servo-embed: obs-browser's own embedding of Servo.
//!
//! Unlike `ffi/capi`, this crate is NOT a general-purpose C API for Servo -
//! it's a small, hand-written FFI surface tailored to exactly what
//! obs-browser needs, built directly against Servo's real embedding API
//! (the same one `ports/servoshell` uses: `ServoBuilder`, `WebView`,
//! `WebView::notify_input_event`, etc.).
//!
//! Two things motivate this over going through `ffi/capi`:
//!
//! 1. `ffi/capi` doesn't expose input injection or JS evaluation yet (see
//!    PORTING.md); the real `servo` crate already does.
//! 2. Because this header is hand-written instead of cbindgen-generated,
//!    the whole class of bugs we hit with `ffi/capi`'s header (missing
//!    `extern "C"`, duplicate conflicting enum typedefs, C23-only syntax)
//!    simply can't happen here - we control both sides of the boundary.
//!

use std::ffi::CStr;
use std::os::raw::{c_char, c_void};
use std::rc::Rc;

use dpi::PhysicalSize;
use servo::{
    EventLoopWaker, RenderingContext, ServoBuilder, SoftwareRenderingContext, WebView,
    WebViewBuilder,
};
use url::Url;
use webrender_api::units::{DeviceIntRect, DeviceIntSize};

/// An opaque handle to a `Servo` instance, owned by the caller.
pub struct ObsServo(servo::Servo);

/// An opaque handle to a single `WebView` (and its off-screen rendering
/// context), owned by the caller.
pub struct ObsServoWebView(WebView);

/// A C function pointer used as a Servo event-loop waker, paired with an
/// opaque `user_data` pointer the caller can use to recover its own
/// context (e.g. a pointer back to the owning OBS source) when the
/// callback fires.
///
/// # Safety (for callers providing this)
///
/// `wake` may be called from a different thread than the one that created
/// the `Servo` instance (see `servo::EventLoopWaker::wake`'s own
/// documentation) - `user_data` must be safe to dereference from
/// whatever thread that ends up being.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct ObsServoWaker {
    pub wake: Option<extern "C" fn(user_data: *mut c_void)>,
    pub user_data: *mut c_void,
}

// SAFETY: `ObsServoWaker` is just a function pointer plus an opaque
// pointer; it does no dereferencing itself; the actual safety obligation
// (that `user_data` is safe to touch from whatever thread `wake` runs on)
// is documented above and is the caller's responsibility, same as it
// would be for any other cross-thread callback crossing the C ABI.
unsafe impl Send for ObsServoWaker {}
unsafe impl Sync for ObsServoWaker {}

impl EventLoopWaker for ObsServoWaker {
    fn clone_box(&self) -> Box<dyn EventLoopWaker> {
        Box::new(*self)
    }

    fn wake(&self) {
        if let Some(wake) = self.wake {
            wake(self.user_data);
        }
    }
}

/// Creates a new `Servo` instance.
///
/// `waker` describes how Servo should ask the embedder (obs-browser) to
/// pump its event loop (see `obs_servo_spin_event_loop`). Passing a waker
/// with `wake` set to `NULL` is valid - Servo just won't be able to ask to
/// be pumped proactively, which is only appropriate for short-lived smoke
/// tests, not real browsing.
///
/// Returns `NULL` on failure. On success, the returned pointer must
/// eventually be passed to `obs_servo_destroy` exactly once, from the same
/// thread that called this function.
#[unsafe(no_mangle)]
pub extern "C" fn obs_servo_create(waker: ObsServoWaker) -> *mut ObsServo {
    let servo = ServoBuilder::default()
        .event_loop_waker(Box::new(waker))
        .build();

    Box::into_raw(Box::new(ObsServo(servo)))
}

/// Destroys a `Servo` instance previously returned by `obs_servo_create`.
/// Destroy every `ObsServoWebView` created from it first - this does not
/// do so automatically.
///
/// # Safety
///
/// - `servo` must have been returned by `obs_servo_create` and must not
///   already have been passed to this function.
/// - Must be called from the same thread that created `servo`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_destroy(servo: *mut ObsServo) {
    assert!(!servo.is_null(), "servo pointer must not be null");

    // SAFETY: caller upholds the preconditions documented above.
    unsafe {
        drop(Box::from_raw(servo));
    }
}

/// Spins the Servo event loop once. Call this periodically (and whenever
/// the waker fires) to let Servo process messages and perform rendering
/// updates.
///
/// # Safety
///
/// - `servo` must be a valid, non-destroyed pointer from `obs_servo_create`.
/// - Must be called from the same thread that created `servo`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_spin_event_loop(servo: *mut ObsServo) {
    assert!(!servo.is_null(), "servo pointer must not be null");

    // SAFETY: caller upholds the preconditions documented above.
    let servo = unsafe { &*servo };
    servo.0.spin_event_loop();
}

/// Initializes Servo's internal logging. Optional; call at most once per
/// `Servo` instance, any time after creation.
///
/// # Safety
///
/// - `servo` must be a valid, non-destroyed pointer from `obs_servo_create`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_setup_logging(servo: *mut ObsServo) {
    assert!(!servo.is_null(), "servo pointer must not be null");

    // SAFETY: caller upholds the preconditions documented above.
    let servo = unsafe { &*servo };
    servo.0.setup_logging();
}

/// Creates a new off-screen `WebView` under `servo`, sized `width` x
/// `height` physical pixels (clamped to a 1x1 minimum by Servo itself),
/// painting into its own `SoftwareRenderingContext` - no window or
/// display-server connection of any kind is created or required, on any
/// platform.
///
/// `url`, if non-NULL, must be a NUL-terminated UTF-8 string naming the
/// page to load. If it's NULL, or isn't valid UTF-8, or fails to parse as
/// a URL, the `WebView` is still created but nothing is loaded into it
/// (Servo's own default - the caller can decide whether that's
/// "about:blank" or an error from its own side).
///
/// Returns `NULL` on failure (most likely: `width`/`height` both zero, or
/// the platform's GL/software-rendering setup failing). On success, the
/// returned pointer must eventually be passed to
/// `obs_servo_webview_destroy` exactly once, from the same thread that
/// called this function, and before the owning `servo` is destroyed.
///
/// # Safety
///
/// - `servo` must be a valid, non-destroyed pointer from `obs_servo_create`.
/// - `url`, if non-NULL, must point to a valid NUL-terminated C string.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_create(
    servo: *mut ObsServo,
    width: u32,
    height: u32,
    url: *const c_char,
) -> *mut ObsServoWebView {
    assert!(!servo.is_null(), "servo pointer must not be null");

    // SAFETY: caller upholds the preconditions documented above.
    let servo = unsafe { &*servo };

    let Ok(rendering_context) = SoftwareRenderingContext::new(PhysicalSize::new(width, height))
    else {
        return std::ptr::null_mut();
    };
    let rendering_context: Rc<dyn RenderingContext> = Rc::new(rendering_context);

    let mut builder = WebViewBuilder::new(&servo.0, rendering_context);
    if !url.is_null() {
        // SAFETY: caller guarantees `url` is a valid NUL-terminated C
        // string when non-NULL, per this function's own safety docs.
        if let Ok(url_str) = unsafe { CStr::from_ptr(url) }.to_str() {
            if let Ok(parsed) = Url::parse(url_str) {
                builder = builder.url(parsed);
            }
        }
    }

    let webview = builder.build();
    Box::into_raw(Box::new(ObsServoWebView(webview)))
}

/// Destroys a `WebView` previously returned by `obs_servo_webview_create`.
///
/// # Safety
///
/// - `webview` must have been returned by `obs_servo_webview_create` and
///   must not already have been passed to this function.
/// - Must be called from the same thread that created it, before the
///   owning `Servo` is destroyed.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_destroy(webview: *mut ObsServoWebView) {
    assert!(!webview.is_null(), "webview pointer must not be null");

    // SAFETY: caller upholds the preconditions documented above.
    unsafe {
        drop(Box::from_raw(webview));
    }
}

/// Requests that `webview`'s rendering context be resized to `width` x
/// `height` physical pixels (clamped to a 1x1 minimum by Servo itself).
///
/// # Safety
///
/// - `webview` must be a valid, non-destroyed pointer from
///   `obs_servo_webview_create`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_resize(
    webview: *mut ObsServoWebView,
    width: u32,
    height: u32,
) {
    assert!(!webview.is_null(), "webview pointer must not be null");

    // SAFETY: caller upholds the preconditions documented above.
    let webview = unsafe { &*webview };
    webview.0.resize(PhysicalSize::new(width, height));
}

/// Paints `webview`'s current contents and copies the result into
/// `out_buffer` as tightly-packed RGBA8 (4 bytes/pixel, row-major, no
/// padding between rows) - the same layout OBS's `gs_texture_set_image`
/// expects for a `GS_RGBA` texture.
///
/// `out_buffer_len` must equal `webview`'s current width * height * 4
/// (i.e. matching whatever size was last passed to
/// `obs_servo_webview_create`/`_resize`) or this fails without writing
/// anything - it never writes a partial frame or more than
/// `out_buffer_len` bytes.
///
/// Returns `true` and fills `out_buffer` on success. Returns `false`
/// without touching `out_buffer` if nothing has been rendered yet, if the
/// size doesn't match, or on any other failure to read the frame.
///
/// As documented at the top of this file, this unconditionally repaints
/// on every call rather than only when a new frame is actually ready -
/// fine to call once per OBS render tick for now.
///
/// # Safety
///
/// - `webview` must be a valid, non-destroyed pointer from
///   `obs_servo_webview_create`.
/// - `out_buffer` must be valid for writes of `out_buffer_len` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_paint_to_buffer(
    webview: *mut ObsServoWebView,
    out_buffer: *mut u8,
    out_buffer_len: usize,
) -> bool {
    assert!(!webview.is_null(), "webview pointer must not be null");
    if out_buffer.is_null() {
        return false;
    }

    // SAFETY: caller upholds the preconditions documented above.
    let webview = unsafe { &*webview };

    webview.0.paint();

    let rendering_context = webview.0.rendering_context();
    let size = rendering_context.size();
    let rect = DeviceIntRect::from_size(DeviceIntSize::new(size.width as i32, size.height as i32));

    let Some(image) = rendering_context.read_to_image(rect) else {
        return false;
    };

    let raw = image.as_raw();
    if raw.len() != out_buffer_len {
        return false;
    }

    // SAFETY: `out_buffer` is valid for writes of `out_buffer_len` bytes
    // per this function's safety docs, and we just checked `raw.len() ==
    // out_buffer_len`.
    unsafe {
        std::ptr::copy_nonoverlapping(raw.as_ptr(), out_buffer, raw.len());
    }

    true
}

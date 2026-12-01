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
//! Phase 1 scope (this file): just enough to prove the crate builds and
//! links against obs-browser, by standing up and tearing down a `Servo`
//! instance. WebView creation, painting, and input injection are phase 2/3
//! (see PORTING.md) and intentionally not here yet.

use std::os::raw::c_void;

use servo::EventLoopWaker;
use servo::ServoBuilder;

/// An opaque handle to a `Servo` instance, owned by the caller.
pub struct ObsServo(servo::Servo);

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

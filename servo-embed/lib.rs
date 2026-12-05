use dpi::PhysicalSize;
use keyboard_types::{Code, Key, KeyState, Location, Modifiers as KbModifiers};
use servo::protocol_handler::{
    DoneChannel, FetchContext, HttpStatus, NetworkError, ProtocolHandler, ProtocolRegistry,
    Request, ResourceFetchTiming, Response, ResponseBody,
};
use servo::user_contents::UserStyleSheet;
use servo::{
    Cursor, EventLoopWaker, InputEvent, JSValue, JavaScriptEvaluationError, KeyboardEvent,
    LoadStatus, Modifiers, MouseButton, MouseButtonAction, MouseButtonEvent, MouseMoveEvent,
    RenderingContext, ServoBuilder, SoftwareRenderingContext, UserContentManager, WebView,
    WebViewBuilder, WebViewDelegate, WheelDelta, WheelEvent, WheelMode,
};
use std::cell::RefCell;
use std::collections::HashMap;
use std::ffi::CStr;
use std::os::raw::{c_char, c_void};
use std::path::{Path, PathBuf};
use std::rc::Rc;
use std::str::FromStr;
use url::Url;
use webrender_api::units::{DeviceIntPoint, DeviceIntRect, DeviceIntSize, DevicePoint};

pub struct ObsServo(servo::Servo);

pub struct ObsServoWebView {
    webview: WebView,
    content_manager: Rc<UserContentManager>,
    active_stylesheet: RefCell<Option<Rc<UserStyleSheet>>>,
}

fn resolve_absolute_path(url_path: &str) -> Option<PathBuf> {
    let decoded = percent_encoding::percent_decode_str(url_path)
        .decode_utf8()
        .ok()?;

    let file_path = decoded.strip_prefix('/').unwrap_or(&decoded);

    let first_segment = file_path.split('/').next().unwrap_or("");
    if first_segment.parse::<std::net::IpAddr>().is_ok() {
        return None;
    }

    Some(PathBuf::from(format!("/{file_path}")))
}

fn read_absolute_file(path: &Path) -> Option<(Vec<u8>, String)> {
    let bytes = std::fs::read(path).ok()?;
    let mut mime = mime_guess::from_path(path).first_or_octet_stream();
    if path.extension().and_then(|e| e.to_str()) == Some("woff2") {
        mime = "font/woff".parse().unwrap();
    }
    Some((bytes, mime.to_string()))
}

#[derive(Default)]
struct AbsProtocolHandler;

impl ProtocolHandler for AbsProtocolHandler {
    fn load(
        &self,
        request: &mut Request,
        _done_chan: &mut DoneChannel,
        _context: &FetchContext,
    ) -> std::pin::Pin<Box<dyn std::future::Future<Output = Response> + Send>> {
        let url = request.current_url();
        debug_assert_eq!(url.scheme(), "abs");

        let response = (|| {
            let path = resolve_absolute_path(url.path())?;
            let (bytes, mime) = read_absolute_file(&path)?;
            let mut response =
                Response::new(url.clone(), ResourceFetchTiming::new(request.timing_type()));
            *response.body.lock() = ResponseBody::Done(bytes);
            if let Ok(value) = http::HeaderValue::from_str(&mime) {
                response.headers.insert(http::header::CONTENT_TYPE, value);
            }
            response.status = HttpStatus::default();
            Some(response)
        })()
        .unwrap_or_else(|| {
            Response::network_error(NetworkError::ResourceLoadError(
                "obs: file not found".into(),
            ))
        });

        Box::pin(std::future::ready(response))
    }

    fn is_fetchable(&self) -> bool {
        true
    }
    fn is_secure(&self) -> bool {
        true
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ObsServoWaker {
    pub wake: Option<extern "C" fn(user_data: *mut c_void)>,
    pub user_data: *mut c_void,
}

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

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ObsServoWebViewCallbacks {
    pub new_frame_ready: Option<extern "C" fn(user_data: *mut c_void)>,
    pub load_status_changed: Option<extern "C" fn(user_data: *mut c_void, status: i32)>,
    pub cursor_changed: Option<extern "C" fn(user_data: *mut c_void, cursor: u8)>,
    pub title_changed: Option<extern "C" fn(user_data: *mut c_void, title_utf8: *const c_char)>,
    pub url_changed: Option<extern "C" fn(user_data: *mut c_void, url_utf8: *const c_char)>,
    pub console_message:
        Option<extern "C" fn(user_data: *mut c_void, level: u8, message_utf8: *const c_char)>,
    pub crashed: Option<extern "C" fn(user_data: *mut c_void, reason_utf8: *const c_char)>,
    pub user_data: *mut c_void,
}

unsafe impl Send for ObsServoWebViewCallbacks {}
unsafe impl Sync for ObsServoWebViewCallbacks {}

struct ObsWebViewDelegate(ObsServoWebViewCallbacks);

fn with_cstr<R>(s: &str, f: impl FnOnce(*const c_char) -> R) -> R {
    let c = std::ffi::CString::new(s).unwrap_or_default();
    f(c.as_ptr())
}

impl WebViewDelegate for ObsWebViewDelegate {
    fn notify_new_frame_ready(&self, _webview: WebView) {
        if let Some(cb) = self.0.new_frame_ready {
            cb(self.0.user_data);
        }
    }

    fn notify_load_status_changed(&self, _webview: WebView, status: LoadStatus) {
        if let Some(cb) = self.0.load_status_changed {
            cb(self.0.user_data, status as i32);
        }
    }

    fn notify_cursor_changed(&self, _webview: WebView, cursor: Cursor) {
        if let Some(cb) = self.0.cursor_changed {
            cb(self.0.user_data, cursor as u8);
        }
    }

    fn notify_page_title_changed(&self, _webview: WebView, title: Option<String>) {
        if let Some(cb) = self.0.title_changed {
            match title {
                Some(t) => with_cstr(&t, |p| cb(self.0.user_data, p)),
                None => cb(self.0.user_data, std::ptr::null()),
            }
        }
    }

    fn notify_url_changed(&self, _webview: WebView, url: url::Url) {
        if let Some(cb) = self.0.url_changed {
            with_cstr(url.as_str(), |p| cb(self.0.user_data, p));
        }
    }

    fn show_console_message(
        &self,
        _webview: WebView,
        level: servo::ConsoleLogLevel,
        message: String,
    ) {
        if let Some(cb) = self.0.console_message {
            with_cstr(&message, |p| cb(self.0.user_data, level as u8, p));
        }
    }

    fn notify_crashed(&self, _webview: WebView, reason: String, _backtrace: Option<String>) {
        if let Some(cb) = self.0.crashed {
            with_cstr(&reason, |p| cb(self.0.user_data, p));
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn obs_servo_create(waker: ObsServoWaker) -> *mut ObsServo {
    let mut protocol_registry = ProtocolRegistry::with_internal_protocols();
    protocol_registry
        .register("abs", AbsProtocolHandler::default())
        .expect("scheme 'abs' is not forbidden and not registered twice");

    let servo = ServoBuilder::default()
        .event_loop_waker(Box::new(waker))
        .protocol_registry(protocol_registry)
        .build();

    Box::into_raw(Box::new(ObsServo(servo)))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_destroy(servo: *mut ObsServo) {
    assert!(!servo.is_null(), "servo pointer must not be null");

    unsafe {
        drop(Box::from_raw(servo));
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_spin_event_loop(servo: *mut ObsServo) {
    assert!(!servo.is_null(), "servo pointer must not be null");

    let servo = unsafe { &*servo };
    servo.0.spin_event_loop();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_setup_logging(servo: *mut ObsServo) {
    assert!(!servo.is_null(), "servo pointer must not be null");

    let servo = unsafe { &*servo };
    servo.0.setup_logging();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_create(
    servo: *mut ObsServo,
    width: u32,
    height: u32,
    url: *const c_char,
    callbacks: ObsServoWebViewCallbacks,
) -> *mut ObsServoWebView {
    assert!(!servo.is_null(), "servo pointer must not be null");
    let servo = unsafe { &*servo };

    let Ok(rendering_context) = SoftwareRenderingContext::new(PhysicalSize::new(width, height))
    else {
        return std::ptr::null_mut();
    };
    let rendering_context: Rc<dyn RenderingContext> = Rc::new(rendering_context);
    let content_manager = Rc::new(UserContentManager::new(&servo.0));

    let mut builder = WebViewBuilder::new(&servo.0, rendering_context)
        .delegate(Rc::new(ObsWebViewDelegate(callbacks)))
        .user_content_manager(content_manager.clone());

    if !url.is_null() {
        if let Ok(Ok(parsed)) = unsafe { CStr::from_ptr(url) }.to_str().map(Url::parse) {
            builder = builder.url(parsed);
        }
    }

    Box::into_raw(Box::new(ObsServoWebView {
        webview: builder.build(),
        content_manager,
        active_stylesheet: RefCell::new(None),
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_set_css(view: *mut ObsServoWebView, css: *const c_char) {
    assert!(!view.is_null());
    let view = unsafe { &*view };

    if let Some(old) = view.active_stylesheet.borrow_mut().take() {
        view.content_manager.remove_stylesheet(old);
    }

    if css.is_null() {
        return;
    }
    let Ok(css_str) = unsafe { CStr::from_ptr(css) }.to_str() else {
        return;
    };
    if css_str.is_empty() {
        return;
    }

    let sheet_url = Url::parse("obs-browser://user.css").expect("static URL");
    let sheet = Rc::new(UserStyleSheet::new(css_str.to_owned(), sheet_url));
    view.content_manager.add_stylesheet(sheet.clone());
    *view.active_stylesheet.borrow_mut() = Some(sheet);
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_load(view: *mut ObsServoWebView, url: *const c_char) {
    assert!(!view.is_null() && !url.is_null());
    let view = unsafe { &*view };
    if let Ok(Ok(parsed)) = unsafe { CStr::from_ptr(url) }.to_str().map(Url::parse) {
        view.webview.load(parsed);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_reload(view: *mut ObsServoWebView) {
    assert!(!view.is_null());
    unsafe { &*view }.webview.reload();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_reload_no_cache(
    servo: *mut ObsServo,
    view: *mut ObsServoWebView,
) {
    assert!(!servo.is_null() && !view.is_null());
    let servo = unsafe { &*servo };
    servo.0.network_manager().clear_cache();
    unsafe { &*view }.webview.reload();
}

type JsEvalCallback = extern "C" fn(user_data: *mut c_void, ok: bool, result_utf8: *const c_char);

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_eval_js(
    view: *mut ObsServoWebView,
    script: *const c_char,
    callback: Option<JsEvalCallback>,
    user_data: *mut c_void,
) {
    assert!(!view.is_null() && !script.is_null());
    let view = unsafe { &*view };
    let Ok(script) = unsafe { CStr::from_ptr(script) }.to_str() else {
        return;
    };

    struct SendPtr(*mut c_void);
    unsafe impl Send for SendPtr {}
    let user_data = SendPtr(user_data);

    view.webview.evaluate_javascript(
        script,
        move |result: Result<JSValue, JavaScriptEvaluationError>| {
            let Some(cb) = callback else { return };
            match result {
                Ok(value) => with_cstr(&format!("{value:?}"), |p| cb(user_data.0, true, p)),
                Err(err) => with_cstr(&format!("{err:?}"), |p| cb(user_data.0, false, p)),
            }
        },
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_set_focused(view: *mut ObsServoWebView, focused: bool) {
    assert!(!view.is_null());
    unsafe { &*view }.webview.set_focused(focused);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_show(view: *mut ObsServoWebView, visible: bool) {
    assert!(!view.is_null());
    let v = unsafe { &*view };
    if visible {
        v.webview.show()
    } else {
        v.webview.hide()
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_mouse_move(view: *mut ObsServoWebView, x: f32, y: f32) {
    assert!(!view.is_null());
    let view = unsafe { &*view };
    let point = DevicePoint::new(x, y).into();
    view.webview
        .notify_input_event(InputEvent::MouseMove(MouseMoveEvent::new(point)));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_mouse_button(
    view: *mut ObsServoWebView,
    x: f32,
    y: f32,
    button: i32,
    is_down: bool,
) {
    assert!(!view.is_null());
    let view = unsafe { &*view };
    let point = DevicePoint::new(x, y).into();
    let action = if is_down {
        MouseButtonAction::Down
    } else {
        MouseButtonAction::Up
    };
    view.webview
        .notify_input_event(InputEvent::MouseButton(MouseButtonEvent::new(
            action,
            MouseButton::from(button),
            point,
        )));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_wheel(
    view: *mut ObsServoWebView,
    x: f32,
    y: f32,
    delta_x: f64,
    delta_y: f64,
) {
    assert!(!view.is_null());
    let view = unsafe { &*view };
    let point = DevicePoint::new(x, y).into();
    view.webview
        .notify_input_event(InputEvent::Wheel(WheelEvent::new(
            WheelDelta {
                x: delta_x,
                y: delta_y,
                z: 0.0,
                mode: WheelMode::DeltaPixel,
            },
            point,
            Modifiers::empty(),
        )));
}

#[repr(i32)]
pub enum ObsServoNamedKey {
    None = 0,
    Enter = 1,
    Backspace = 2,
    Tab = 3,
    Escape = 4,
    Delete = 5,
    ArrowLeft = 6,
    ArrowRight = 7,
    ArrowUp = 8,
    ArrowDown = 9,
    Home = 10,
    End = 11,
    PageUp = 12,
    PageDown = 13,
    Shift = 14,
    Control = 15,
    Alt = 16,
    Meta = 17,
    CapsLock = 18,
}

fn named_key_from_code(code: i32) -> Option<keyboard_types::NamedKey> {
    use keyboard_types::NamedKey::*;
    Some(match code {
        1 => Enter,
        2 => Backspace,
        3 => Tab,
        4 => Escape,
        5 => Delete,
        6 => ArrowLeft,
        7 => ArrowRight,
        8 => ArrowUp,
        9 => ArrowDown,
        10 => Home,
        11 => End,
        12 => PageUp,
        13 => PageDown,
        14 => Shift,
        15 => Control,
        16 => Alt,
        17 => Meta,
        18 => CapsLock,
        _ => return None,
    })
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_destroy(webview: *mut ObsServoWebView) {
    assert!(!webview.is_null(), "webview pointer must not be null");

    unsafe {
        drop(Box::from_raw(webview));
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_key(
    view: *mut ObsServoWebView,
    is_down: bool,
    key_utf8: *const c_char,
    code_utf8: *const c_char,
    modifiers: u32,
    repeat: bool,
) {
    assert!(!view.is_null() && !key_utf8.is_null());
    let view = unsafe { &*view };

    let Ok(key_str) = unsafe { CStr::from_ptr(key_utf8) }.to_str() else {
        return;
    };
    let Ok(key) = Key::from_str(key_str) else {
        return;
    };

    let code = if code_utf8.is_null() {
        Code::Unidentified
    } else {
        match unsafe { CStr::from_ptr(code_utf8) }.to_str() {
            Ok(s) => Code::from_str(s).unwrap_or(Code::Unidentified),
            Err(_) => Code::Unidentified,
        }
    };

    let mut mods = KbModifiers::empty();
    if modifiers & 0x1 != 0 {
        mods |= KbModifiers::SHIFT;
    }
    if modifiers & 0x2 != 0 {
        mods |= KbModifiers::CONTROL;
    }
    if modifiers & 0x4 != 0 {
        mods |= KbModifiers::ALT;
    }
    if modifiers & 0x8 != 0 {
        mods |= KbModifiers::META;
    }

    let state = if is_down {
        KeyState::Down
    } else {
        KeyState::Up
    };

    view.webview
        .notify_input_event(InputEvent::Keyboard(KeyboardEvent::new_without_event(
            state,
            key,
            code,
            Location::Standard,
            mods,
            repeat,
            false, // is_composing
        )));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn obs_servo_webview_resize(
    webview: *mut ObsServoWebView,
    width: u32,
    height: u32,
) {
    assert!(!webview.is_null(), "webview pointer must not be null");
    let webview = unsafe { &*webview };
    webview.webview.resize(PhysicalSize::new(width, height));
}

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
    let webview = unsafe { &*webview };

    webview.webview.paint();

    let rendering_context = webview.webview.rendering_context();
    let size = rendering_context.size();
    let rect = DeviceIntRect::from_size(DeviceIntSize::new(size.width as i32, size.height as i32));

    let Some(image) = rendering_context.read_to_image(rect) else {
        return false;
    };

    let raw = image.as_raw();
    if raw.len() != out_buffer_len {
        return false;
    }

    unsafe {
        std::ptr::copy_nonoverlapping(raw.as_ptr(), out_buffer, raw.len());
    }
    true
}

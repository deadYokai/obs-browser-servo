#include "browser-client.hpp"
#include "servo-thread.hpp"

#include <util/base.h>

bool obs_browser_servo_ready()
{
    return ServoThread::Instance().IsReady();
}

void obs_browser_destroy_servo()
{
    ServoThread::Instance().Shutdown();
}

BrowserClient::BrowserClient(uint32_t width, uint32_t height, const std::string& url)
    : width_(width)
    , height_(height)
{
    ObsServoWebViewCallbacks callbacks = {};
    callbacks.new_frame_ready = &BrowserClient::OnNewFrameReady;
    callbacks.load_status_changed = &BrowserClient::OnLoadStatusChanged;
    callbacks.cursor_changed = &BrowserClient::OnCursorChanged;
    callbacks.title_changed = &BrowserClient::OnTitleChanged;
    callbacks.url_changed = &BrowserClient::OnUrlChanged;
    callbacks.console_message = &BrowserClient::OnConsoleMessage;
    callbacks.crashed = &BrowserClient::OnCrashed;
    callbacks.user_data = this;

    const std::string url_copy = url;
    webview_ = ServoThread::Instance().PostSync([=]() -> ObsServoWebView* {
        ObsServo* servo = ServoThreadAccess::RawServo();
        if (!servo)
            return nullptr;
        return obs_servo_webview_create(servo,
                                        width,
                                        height,
                                        url_copy.empty() ? nullptr : url_copy.c_str(),
                                        callbacks);
    });

    if (!webview_)
    {
        blog(LOG_ERROR, "[obs-browser] obs_servo_webview_create() failed (%ux%u)", width, height);
        return;
    }

    pixel_buffer_.resize(static_cast<size_t>(width) * height * 4);
}

BrowserClient::~BrowserClient()
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostSync([view]() { obs_servo_webview_destroy(view); });
}

void BrowserClient::Resize(uint32_t width, uint32_t height)
{
    if (!webview_ || (width == width_ && height == height_))
        return;

    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostSync(
        [view, width, height]() { obs_servo_webview_resize(view, width, height); });
    width_ = width;
    height_ = height;
    pixel_buffer_.assign(static_cast<size_t>(width) * height * 4, 0);
}

bool BrowserClient::Tick()
{
    if (!webview_)
        return false;

    ObsServoWebView* view = webview_;
    uint8_t* buf = pixel_buffer_.data();
    size_t len = pixel_buffer_.size();
    return ServoThread::Instance().PostSync(
        [view, buf, len]() { return obs_servo_webview_paint_to_buffer(view, buf, len); });
}

void BrowserClient::SetCss(const std::string& css)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync(
        [view, css]() { obs_servo_webview_set_css(view, css.empty() ? nullptr : css.c_str()); });
}

void BrowserClient::LoadUrl(const std::string& url)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync([view, url]() { obs_servo_webview_load(view, url.c_str()); });
}

void BrowserClient::Reload()
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync([view]() { obs_servo_webview_reload(view); });
}

void BrowserClient::ReloadNoCache()
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync([view]() {
        ObsServo* servo = ServoThreadAccess::RawServo();
        if (servo)
            obs_servo_webview_reload_no_cache(servo, view);
    });
}

void BrowserClient::ExecuteJavaScript(const std::string& script)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync(
        [view, script]() { obs_servo_webview_eval_js(view, script.c_str(), nullptr, nullptr); });
}

void BrowserClient::SetFocused(bool focused)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync(
        [view, focused]() { obs_servo_webview_set_focused(view, focused); });
}

void BrowserClient::SetVisible(bool visible)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync([view, visible]() { obs_servo_webview_show(view, visible); });
}

void BrowserClient::SendMouseMove(float x, float y)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync([view, x, y]() { obs_servo_webview_mouse_move(view, x, y); });
}

void BrowserClient::SendMouseButton(float x, float y, int32_t button, bool is_down)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync([view, x, y, button, is_down]() {
        obs_servo_webview_mouse_button(view, x, y, button, is_down);
    });
}

void BrowserClient::SendWheel(float x, float y, double dx, double dy)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    ServoThread::Instance().PostAsync(
        [view, x, y, dx, dy]() { obs_servo_webview_wheel(view, x, y, dx, dy); });
}

void BrowserClient::SendKey(bool is_down,
                            const char* key_utf8,
                            const char* code_utf8,
                            uint32_t modifiers,
                            bool repeat)
{
    if (!webview_)
        return;
    ObsServoWebView* view = webview_;
    const std::string key = key_utf8 ? key_utf8 : "";
    const bool has_code = code_utf8 != nullptr;
    const std::string code = has_code ? code_utf8 : "";
    ServoThread::Instance().PostAsync([view, is_down, key, code, has_code, modifiers, repeat]() {
        obs_servo_webview_key(view,
                              is_down,
                              key.c_str(),
                              has_code ? code.c_str() : nullptr,
                              modifiers,
                              repeat);
    });
}

void BrowserClient::OnNewFrameReady(void* user_data)
{
    static_cast<BrowserClient*>(user_data)->frame_dirty_ = true;
}

void BrowserClient::OnLoadStatusChanged(void* user_data, int32_t status)
{
    auto* self = static_cast<BrowserClient*>(user_data);
    if (self->on_load_status_)
        self->on_load_status_(status);
}

void BrowserClient::OnCursorChanged(void* user_data, uint8_t cursor)
{
    UNUSED_PARAMETER(user_data);
    UNUSED_PARAMETER(cursor);
}

void BrowserClient::OnTitleChanged(void* user_data, const char* title_utf8)
{
    auto* self = static_cast<BrowserClient*>(user_data);
    if (self->on_title_changed_)
        self->on_title_changed_(title_utf8 ? title_utf8 : "");
}

void BrowserClient::OnUrlChanged(void* user_data, const char* url_utf8)
{
    auto* self = static_cast<BrowserClient*>(user_data);
    if (self->on_url_changed_)
        self->on_url_changed_(url_utf8 ? url_utf8 : "");
}

void BrowserClient::OnConsoleMessage(void* user_data, uint8_t level, const char* message_utf8)
{
    UNUSED_PARAMETER(user_data);
    blog(level >= 4 ? LOG_WARNING : LOG_DEBUG,
         "[obs-browser][console] %s",
         message_utf8 ? message_utf8 : "");
}

void BrowserClient::OnCrashed(void* user_data, const char* reason_utf8)
{
    UNUSED_PARAMETER(user_data);
    blog(LOG_ERROR, "[obs-browser] webview crashed: %s", reason_utf8 ? reason_utf8 : "(no reason)");
}

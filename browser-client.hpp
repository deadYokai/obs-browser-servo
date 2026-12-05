#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <obs-servo-embed.hpp>

bool obs_browser_servo_ready();
void obs_browser_destroy_servo();

class BrowserClient
{
public:
    using TitleChangedCb = std::function<void(const std::string&)>;
    using UrlChangedCb = std::function<void(const std::string&)>;
    using LoadStatusCb = std::function<void(int32_t)>;

    BrowserClient(uint32_t width, uint32_t height, const std::string& url);
    ~BrowserClient();

    BrowserClient(const BrowserClient&) = delete;
    BrowserClient& operator=(const BrowserClient&) = delete;

    bool IsValid() const
    {
        return webview_ != nullptr;
    }

    void Resize(uint32_t width, uint32_t height);
    bool Tick();

    uint32_t Width() const
    {
        return width_;
    }

    uint32_t Height() const
    {
        return height_;
    }

    const uint8_t* PixelBuffer() const
    {
        return pixel_buffer_.data();
    }

    size_t PixelBufferSize() const
    {
        return pixel_buffer_.size();
    }

    void SetCss(const std::string& css);
    void LoadUrl(const std::string& url);
    void Reload();
    void ReloadNoCache();
    void ExecuteJavaScript(const std::string& script);

    void SetFocused(bool focused);
    void SetVisible(bool visible);
    void SendMouseMove(float x, float y);
    void SendMouseButton(float x, float y, int32_t button, bool is_down);
    void SendWheel(float x, float y, double dx, double dy);
    void SendKey(bool is_down,
                 const char* key_utf8,
                 const char* code_utf8,
                 uint32_t modifiers,
                 bool repeat);

    void SetTitleChangedCallback(TitleChangedCb cb)
    {
        on_title_changed_ = std::move(cb);
    }

    void SetUrlChangedCallback(UrlChangedCb cb)
    {
        on_url_changed_ = std::move(cb);
    }

    void SetLoadStatusCallback(LoadStatusCb cb)
    {
        on_load_status_ = std::move(cb);
    }

private:
    static void OnNewFrameReady(void* user_data);
    static void OnLoadStatusChanged(void* user_data, int32_t status);
    static void OnCursorChanged(void* user_data, uint8_t cursor);
    static void OnTitleChanged(void* user_data, const char* title_utf8);
    static void OnUrlChanged(void* user_data, const char* url_utf8);
    static void OnConsoleMessage(void* user_data, uint8_t level, const char* message_utf8);
    static void OnCrashed(void* user_data, const char* reason_utf8);

    ObsServoWebView* webview_ = nullptr;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    std::vector<uint8_t> pixel_buffer_;
    bool frame_dirty_ = true;

    TitleChangedCb on_title_changed_;
    UrlChangedCb on_url_changed_;
    LoadStatusCb on_load_status_;
};

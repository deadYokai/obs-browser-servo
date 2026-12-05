#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ObsServo ObsServo;
typedef struct ObsServoWebView ObsServoWebView;

typedef struct ObsServoWaker
{
    void (*wake)(void* user_data);
    void* user_data;
} ObsServoWaker;

ObsServo* obs_servo_create(ObsServoWaker waker);
void obs_servo_destroy(ObsServo* servo);
void obs_servo_spin_event_loop(ObsServo* servo);
void obs_servo_setup_logging(ObsServo* servo);

typedef struct ObsServoWebViewCallbacks
{
    void (*new_frame_ready)(void* user_data);
    void (*load_status_changed)(void* user_data, int32_t status);
    void (*cursor_changed)(void* user_data, uint8_t cursor);
    void (*title_changed)(void* user_data, const char* title_utf8);
    void (*url_changed)(void* user_data, const char* url_utf8);
    void (*console_message)(void* user_data, uint8_t level, const char* message_utf8);
    void (*crashed)(void* user_data, const char* reason_utf8);
    void* user_data;
} ObsServoWebViewCallbacks;

ObsServoWebView* obs_servo_webview_create(ObsServo* servo,
                                          uint32_t width,
                                          uint32_t height,
                                          const char* url,
                                          ObsServoWebViewCallbacks callbacks);

void obs_servo_webview_destroy(ObsServoWebView* webview);
void obs_servo_webview_resize(ObsServoWebView* webview, uint32_t width, uint32_t height);

bool obs_servo_webview_paint_to_buffer(ObsServoWebView* webview,
                                       uint8_t* out_buffer,
                                       size_t out_buffer_len);

void obs_servo_webview_set_css(ObsServoWebView* webview, const char* css_or_null);
void obs_servo_webview_load(ObsServoWebView* webview, const char* url);
void obs_servo_webview_reload(ObsServoWebView* webview);
void obs_servo_webview_reload_no_cache(ObsServo* servo, ObsServoWebView* webview);

typedef void (*ObsServoJsEvalCallback)(void* user_data, bool ok, const char* result_utf8);

void obs_servo_webview_eval_js(ObsServoWebView* webview,
                               const char* script,
                               ObsServoJsEvalCallback callback, /* nullable */
                               void* user_data);

void obs_servo_webview_set_focused(ObsServoWebView* webview, bool focused);
void obs_servo_webview_show(ObsServoWebView* webview, bool visible);

void obs_servo_webview_mouse_move(ObsServoWebView* webview, float x, float y);

void obs_servo_webview_mouse_button(ObsServoWebView* webview,
                                    float x,
                                    float y,
                                    int32_t button,
                                    bool is_down);

void obs_servo_webview_wheel(ObsServoWebView* webview,
                             float x,
                             float y,
                             double delta_x,
                             double delta_y);

void obs_servo_webview_key(ObsServoWebView* webview,
                           bool is_down,
                           const char* key_utf8,
                           const char* code_utf8,
                           uint32_t modifiers,
                           bool repeat);

#ifdef __cplusplus
} /* extern "C" */
#endif

/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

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

ObsServoWebView*
obs_servo_webview_create(ObsServo* servo, uint32_t width, uint32_t height, const char* url);

void obs_servo_webview_destroy(ObsServoWebView* webview);
void obs_servo_webview_resize(ObsServoWebView* webview, uint32_t width, uint32_t height);

bool obs_servo_webview_paint_to_buffer(ObsServoWebView* webview,
                                       uint8_t* out_buffer,
                                       size_t out_buffer_len);

#ifdef __cplusplus
} /* extern "C" */
#endif

#include "browser-client.hpp"

#include <util/base.h>

namespace {

ObsServo *g_servo = nullptr;
bool g_servo_create_attempted = false;

void servo_wake_callback(void *user_data)
{
	UNUSED_PARAMETER(user_data);
}

} // namespace

ObsServo *obs_browser_get_servo()
{
	if (!g_servo_create_attempted) {
		g_servo_create_attempted = true;

		ObsServoWaker waker = {};
		waker.wake = servo_wake_callback;
		waker.user_data = nullptr;

		g_servo = obs_servo_create(waker);
		if (!g_servo) {
			blog(LOG_ERROR, "[obs-browser] obs_servo_create() failed");
		} else {
			obs_servo_setup_logging(g_servo);
			blog(LOG_INFO, "[obs-browser] shared Servo instance created");
		}
	}

	return g_servo;
}

void obs_browser_destroy_servo()
{
	if (g_servo) {
		obs_servo_destroy(g_servo);
		g_servo = nullptr;
	}
	g_servo_create_attempted = false;
}

BrowserClient::BrowserClient(uint32_t width, uint32_t height, const std::string &url) : width_(width), height_(height)
{
	ObsServo *servo = obs_browser_get_servo();
	if (!servo)
		return;

	webview_ = obs_servo_webview_create(servo, width, height, url.empty() ? nullptr : url.c_str());
	if (!webview_) {
		blog(LOG_ERROR, "[obs-browser] obs_servo_webview_create() failed (%ux%u)", width, height);
		return;
	}

	pixel_buffer_.resize(static_cast<size_t>(width) * height * 4);
}

BrowserClient::~BrowserClient()
{
	if (webview_)
		obs_servo_webview_destroy(webview_);
}

void BrowserClient::Resize(uint32_t width, uint32_t height)
{
	if (!webview_ || (width == width_ && height == height_))
		return;

	obs_servo_webview_resize(webview_, width, height);
	width_ = width;
	height_ = height;
	pixel_buffer_.assign(static_cast<size_t>(width) * height * 4, 0);
}

bool BrowserClient::Tick()
{
	if (!webview_)
		return false;

	ObsServo *servo = obs_browser_get_servo();
	if (servo)
		obs_servo_spin_event_loop(servo);

	return obs_servo_webview_paint_to_buffer(webview_, pixel_buffer_.data(), pixel_buffer_.size());
}

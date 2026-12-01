#include <obs-module.h>
#include <util/base.h>

#include <obs-servo-embed.hpp>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-browser", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Browser source plugin (Servo port scaffolding - source registration not yet implemented)";
}

static void obs_servo_wake_callback(void *user_data)
{
	UNUSED_PARAMETER(user_data);
}

bool obs_module_load(void)
{
	blog(LOG_INFO, "[obs-browser] Servo port scaffolding loaded - no browser source registered yet");

	ObsServoWaker waker = {};
	waker.wake = obs_servo_wake_callback;
	waker.user_data = nullptr;

	ObsServo *servo = obs_servo_create(waker);
	if (!servo) {
		blog(LOG_ERROR, "[obs-browser] obs_servo_create() failed");
		return false;
	}

	blog(LOG_INFO, "[obs-browser] Servo instance created and linked successfully");

	obs_servo_destroy(servo);

	return true;
}

void obs_module_unload(void) {}

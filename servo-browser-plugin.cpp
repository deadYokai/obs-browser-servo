#include <obs-module.h>
#include <util/base.h>

#include "browser-client.hpp"
#include "obs-browser-source.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-browser", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Browser source plugin (Servo port, phase 2 - experimental, see PORTING.md)";
}

bool obs_module_load(void)
{
	blog(LOG_INFO, "[obs-browser] registering Servo-backed browser source (phase 2, experimental)");
	register_servo_browser_source();
	return true;
}

void obs_module_unload(void)
{
	obs_browser_destroy_servo();
}

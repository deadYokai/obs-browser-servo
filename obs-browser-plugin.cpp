/******************************************************************************
 Copyright (C) 2014 by John R. Bradley <jrb@turrettech.com>
 Copyright (C) 2023 by Lain Bailey <lain@obsproject.com>

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 2 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
 ******************************************************************************/

/*
 * NOTE(servo-port): this is a *temporary* module entry point used while
 * obs-browser is being ported from CEF to Servo.
 * It intentionally does almost nothing yet: it proves
 * that obs-servo-embed (our own first-party Rust crate wrapping Servo's
 * real embedding API - see servo/ffi/obs-embed/lib.rs) links and
 * initializes/tears down correctly, and nothing more. It does NOT register
 * a browser source - that happens once obs-browser-source.cpp and
 * browser-client.cpp have been rewritten against obs-servo-embed in a
 * later phase.
 */

#include <obs-module.h>
#include <util/base.h>

#include <obs_servo_embed.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-browser", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Browser source plugin (Servo port scaffolding - source registration not yet implemented)";
}

static void obs_servo_wake_callback(void *user_data)
{
	UNUSED_PARAMETER(user_data);
	/* Nothing to wake yet: this smoke test never spins an event loop on
	 * a separate thread. A real implementation would post to whatever
	 * thread/queue drives obs_servo_spin_event_loop(). */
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

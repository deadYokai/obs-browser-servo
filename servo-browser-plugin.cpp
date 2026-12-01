#include <obs-module.h>
#include <util/base.h>

#include <servo/servo_capi.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-browser", "en-US")

MODULE_EXPORT const char* obs_module_description(void)
{
    return "Browser source plugin (Servo port scaffolding - source registration not yet "
           "implemented)";
}

extern "C" static void servo_wake_callback_noop(void)
{
    /* Nothing to wake yet: this smoke test never spins an event loop. */
}

bool obs_module_load(void)
{
    blog(LOG_INFO,
         "[obs-browser] Servo port scaffolding loaded - no browser source registered yet");

    ServoBuilder* builder = servo_builder_create();
    if (!builder)
    {
        blog(LOG_ERROR, "[obs-browser] servo_builder_create() failed");
        return false;
    }

    ServoEventLoopWaker waker;
    waker.wake_callback = servo_wake_callback_noop;
    servo_builder_set_event_loop_waker(builder, waker);

    Servo* servo = servo_builder_build(builder);
    if (!servo)
    {
        blog(LOG_ERROR, "[obs-browser] servo_builder_build() failed");
        return false;
    }

    blog(LOG_INFO, "[obs-browser] Servo instance created and linked successfully");

    servo_free(servo);

    return true;
}

void obs_module_unload(void) {}

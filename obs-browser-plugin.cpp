#include <obs-module.h>
#include <util/base.h>

#include <obs_servo_embed.h>

#include <condition_variable>
#include <mutex>
#include <thread>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-browser", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
    return "Browser source plugin (Servo port)";
}

namespace {

struct ServoRuntime {
    std::mutex mutex;
    std::condition_variable condition;

    std::thread thread;

    bool stopping = false;
    bool wake_requested = false;

    ObsServo *servo = nullptr;
};

ServoRuntime runtime;

static void obs_servo_wake_callback(void *user_data)
{
    auto *state = static_cast<ServoRuntime *>(user_data);

    if (!state)
        return;

    {
        std::lock_guard lock(state->mutex);
        state->wake_requested = true;
    }

    state->condition.notify_one();
}

static void servo_worker()
{
    ObsServoWaker waker = {};
    waker.wake = obs_servo_wake_callback;
    waker.user_data = &runtime;

    // Create Servo on its owner thread.
    ObsServo *servo = obs_servo_create(waker);

    if (!servo) {
        blog(LOG_ERROR, "[obs-browser] obs_servo_create() failed");
        return;
    }

    {
        std::lock_guard lock(runtime.mutex);
        runtime.servo = servo;
    }

    blog(LOG_INFO, "[obs-browser] Servo instance created");

    // Worker loop.
    //
    // Replace this wait with the Servo embedding event-loop/pump
    // function when its API is available.
    while (true) {
        std::unique_lock lock(runtime.mutex);

        runtime.condition.wait(lock, [] {
            return runtime.stopping || runtime.wake_requested;
        });

        if (runtime.stopping)
            break;

        runtime.wake_requested = false;

        lock.unlock();
    }

    // Destroy Servo on the same thread that created it.
    obs_servo_destroy(servo);

    {
        std::lock_guard lock(runtime.mutex);
        runtime.servo = nullptr;
    }

    blog(LOG_INFO, "[obs-browser] Servo instance destroyed");
}

} // namespace

bool obs_module_load(void)
{
    blog(LOG_INFO, "[obs-browser] Loading Servo browser plugin");

    {
        std::lock_guard lock(runtime.mutex);
        runtime.stopping = false;
        runtime.wake_requested = false;
    }

    runtime.thread = std::thread(servo_worker);

    return true;
}

void obs_module_unload(void)
{
    blog(LOG_INFO, "[obs-browser] Shutting down Servo browser plugin");

    {
        std::lock_guard lock(runtime.mutex);
        runtime.stopping = true;
    }

    runtime.condition.notify_one();

    if (runtime.thread.joinable())
        runtime.thread.join();

    blog(LOG_INFO, "[obs-browser] Servo browser plugin unloaded");
}

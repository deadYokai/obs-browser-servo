#include "servo-thread.hpp"

#include <util/base.h>

ServoThread& ServoThread::Instance()
{
    static ServoThread instance;
    return instance;
}

ServoThread::ServoThread()
{
    thread_ = std::thread([this]() { Run(); });
}

ServoThread::~ServoThread()
{
    Shutdown();
}

void ServoThread::Enqueue(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.push_back(std::move(task));
    }
    cv_.notify_one();
}

void ServoThread::PostAsync(std::function<void()> fn)
{
    Enqueue(std::move(fn));
}

void ServoThread::Shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_)
            return;
        running_ = false;
    }
    cv_.notify_one();
    if (thread_.joinable())
        thread_.join();
}

void ServoThread::Run()
{
    ObsServoWaker waker = {};
    waker.wake = [](void*) {};
    waker.user_data = nullptr;

    servo_ = obs_servo_create(waker);
    if (!servo_)
    {
        blog(LOG_ERROR, "[obs-browser] obs_servo_create() failed on the dedicated servo thread");
        return;
    }
    obs_servo_setup_logging(servo_);
    ready_.store(true, std::memory_order_release);
    blog(LOG_INFO, "[obs-browser] shared Servo instance created on its own dedicated thread");

    for (;;)
    {
        std::deque<std::function<void()>> pending;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(16), [this]() {
                return !queue_.empty() || !running_;
            });
            if (!running_ && queue_.empty())
                break;
            pending.swap(queue_);
        }

        for (auto& task : pending)
            task();

        obs_servo_spin_event_loop(servo_);
    }

    obs_servo_destroy(servo_);
    servo_ = nullptr;
    ready_.store(false, std::memory_order_release);
}

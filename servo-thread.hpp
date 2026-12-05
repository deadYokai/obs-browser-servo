#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>

#include <obs-servo-embed.hpp>

class ServoThread
{
public:
    static ServoThread& Instance();

    template <typename F>
    auto PostSync(F&& fn) -> decltype(fn())
    {
        using R = decltype(fn());
        std::packaged_task<R()> task(std::forward<F>(fn));
        std::future<R> future = task.get_future();
        Enqueue([&task]() { task(); });
        return future.get();
    }

    void PostAsync(std::function<void()> fn);

    bool IsReady() const
    {
        return ready_.load(std::memory_order_acquire);
    }

    void Shutdown();

private:
    ServoThread();
    ~ServoThread();

    void Enqueue(std::function<void()> task);
    void Run();

    ObsServo* servo_ = nullptr;
    friend struct ServoThreadAccess;

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> queue_;
    bool running_ = true;
    std::atomic<bool> ready_{false};
};

struct ServoThreadAccess
{
    static ObsServo* RawServo()
    {
        return ServoThread::Instance().servo_;
    }
};

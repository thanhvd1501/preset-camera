#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <utility>
#include <vector>

namespace presetcam {
class ThreadPool {
public:
    using Task = std::function<void()>;

    explicit ThreadPool(std::size_t count) {
        if (count == 0) count = 1;
        workers_.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            workers_.emplace_back([this] { run(); });
        }
    }

    // The owner destroys the pool after all producers have stopped submitting.
    ~ThreadPool() {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        ready_.notify_all();
        for (auto& worker : workers_) worker.join();
    }

    bool submit(Task task) {
        if (!task) return false;
        {
            std::lock_guard lock(mutex_);
            tasks_.push(std::move(task));
        }
        ready_.notify_one();
        return true;
    }

private:
    void run() {
        for (;;) {
            Task task;
            {
                std::unique_lock lock(mutex_);
                ready_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
                if (tasks_.empty()) return;
                task = std::move(tasks_.front());
                tasks_.pop();
            }
            task();
        }
    }

    std::mutex mutex_;
    std::condition_variable ready_;
    std::queue<Task> tasks_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
};
}  // namespace presetcam

#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// A few threads that do one job together, over and over.
class Workers {
    std::mutex m_lock;
    std::condition_variable m_signal;
    std::function<void(size_t)> m_job;
    size_t m_round = 0, m_busy = 0;
    bool m_quit = false;
    std::chrono::steady_clock::time_point m_started;
    double m_seconds = 0.0;
    std::vector<std::thread> m_threads;

public:
    explicit Workers(size_t count) {
        for (size_t i = 0; i < count; i++) {
            m_threads.emplace_back([this, i] {
                size_t round = 0;
                std::unique_lock guard(m_lock);
                while (true) {
                    m_signal.wait(guard, [&] { return m_quit || m_round != round; });
                    if (m_quit) return;
                    round = m_round;

                    guard.unlock();
                    m_job(i);
                    guard.lock();

                    if (--m_busy == 0) {
                        m_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_started).count();
                        m_signal.notify_all();
                    }
                }
            });
        }
    }

    ~Workers() {
        wait();
        {
            std::lock_guard guard(m_lock);
            m_quit = true;
        }
        m_signal.notify_all();
        for (auto& thread : m_threads) thread.join();
    }

    Workers(Workers const&) = delete;

    // Each thread calls `job` once, with its number. wait() has to follow.
    void start(std::function<void(size_t)> job) {
        {
            std::lock_guard guard(m_lock);
            m_job = std::move(job);
            m_busy = m_threads.size();
            m_round++;
            m_started = std::chrono::steady_clock::now();
        }
        m_signal.notify_all();
    }

    void wait() {
        std::unique_lock guard(m_lock);
        m_signal.wait(guard, [this] { return m_busy == 0; });
    }

    // How long the last job took.
    double seconds() const { return m_seconds; }
};

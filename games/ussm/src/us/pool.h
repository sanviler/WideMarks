#pragma once
// Rows of a picture shared among the cores by threads made once and kept (the pictures of REMASTERED MODE are
// drawn several times a frame: making and joining 8 threads each time cost ~1 ms per call on Windows).
#include <algorithm>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace us {

class RowPool {
public:
    static RowPool& instance() { static RowPool p; return p; }
    // f(ya, yb) on [0, n), split in as many parts as threads (the caller does the first part)
    void run(int n, const std::function<void(int, int)>& f) {
        const int t = int(workers_.size()) + 1;
        if (t == 1 || n < 64) { f(0, n); return; }
        std::lock_guard<std::mutex> one(call_);           // one picture at a time
        const int step = (n + t - 1) / t;
        {
            std::lock_guard<std::mutex> lk(m_);
            job_ = &f; n_ = n; step_ = step; left_ = int(workers_.size()); ++gen_;
        }
        cv_.notify_all();
        f(0, std::min(n, step));
        std::unique_lock<std::mutex> lk(m_);
        done_.wait(lk, [&] { return left_ == 0; });
        job_ = nullptr;
    }
    ~RowPool() {
        { std::lock_guard<std::mutex> lk(m_); stop_ = true; ++gen_; }
        cv_.notify_all();
        for (auto& w : workers_) w.join();
    }
private:
    RowPool() {
        const int t = std::clamp(int(std::thread::hardware_concurrency()), 1, 16);
        for (int i = 1; i < t; ++i) workers_.emplace_back([this, i] { loop(i); });
    }
    void loop(int i) {
        unsigned seen = 0;
        for (;;) {
            const std::function<void(int, int)>* f; int a, b;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [&] { return stop_ || gen_ != seen; });
                if (stop_) return;
                seen = gen_; f = job_; a = i * step_; b = std::min(n_, a + step_);
            }
            if (f && a < b) (*f)(a, b);
            { std::lock_guard<std::mutex> lk(m_); if (--left_ == 0) done_.notify_one(); }
        }
    }
    std::vector<std::thread> workers_;
    std::mutex m_, call_;
    std::condition_variable cv_, done_;
    const std::function<void(int, int)>* job_ = nullptr;
    int n_ = 0, step_ = 0, left_ = 0;
    unsigned gen_ = 0;
    bool stop_ = false;
};

} // namespace us

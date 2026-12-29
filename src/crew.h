// The same work on many rows, shared out between all threads.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

struct Crew {
  std::vector<std::thread> threads;
  std::mutex lock;
  std::condition_variable go, done;
  const std::function<void(int)>* work = nullptr;
  std::atomic<int> next{0};
  int count = 0, turn = 0, busy = 0;
  bool stop = false;

  explicit Crew(int size) {
    for (int i = 1; i < size; i++) threads.emplace_back([this] {
      int seen = 0;
      for (;;) {
        std::unique_lock<std::mutex> l(lock);
        go.wait(l, [&] { return stop || turn != seen; });
        if (stop) return;
        seen = turn;
        auto w = work; int n = count;
        l.unlock();
        for (int i; (i = next++) < n;) (*w)(i);
        l.lock();
        if (--busy == 0) done.notify_one();
      }
    });
  }
  ~Crew() {
    { std::lock_guard<std::mutex> l(lock); stop = true; }
    go.notify_all();
    for (auto& t : threads) t.join();
  }

  // calls w(0), w(1), ... w(n - 1), each once and in any order, and comes back when all are done
  void each(int n, const std::function<void(int)>& w) {
    { std::lock_guard<std::mutex> l(lock); work = &w; count = n; next = 0; busy = (int)threads.size(); turn++; }
    go.notify_all();
    for (int i; (i = next++) < n;) w(i);
    std::unique_lock<std::mutex> l(lock);
    done.wait(l, [&] { return busy == 0; });
  }
};

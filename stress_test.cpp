// stress_test.cpp
// g++ -std=c++17 -O2 -pthread stress_test.cpp -o stress_test

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Config {
    int n_philosophers = 5;
    double think_min_ms = 50, think_max_ms = 200;
    double eat_min_ms = 50, eat_max_ms = 150;
    double second_fork_timeout_ms = 50;
    double backoff_min_ms = 10, backoff_max_ms = 50;
    double sim_duration_sec = 3.0;
};
struct Fork { int id; std::timed_mutex mutex; explicit Fork(int i):id(i){} };
struct Stats { std::atomic<uint64_t> meals{0}, fails{0}; };

void philosopher(int id, Fork& L, Fork& R, const Config& cfg,
                 Stats& st, const std::atomic<bool>& stop)
{
    std::mt19937_64 rng(
        (uint64_t)id * 0x9E3779B97F4A7C15ULL
        + (uint64_t)Clock::now().time_since_epoch().count());
    std::uniform_real_distribution<double>
        td(cfg.think_min_ms, cfg.think_max_ms),
        ed(cfg.eat_min_ms,   cfg.eat_max_ms),
        bd(cfg.backoff_min_ms, cfg.backoff_max_ms);

    auto slp = [&](double ms) {
        auto end = Clock::now() + std::chrono::microseconds((int64_t)(ms*1000));
        while (!stop.load(std::memory_order_relaxed) && Clock::now() < end)
            std::this_thread::sleep_for(2ms);
    };

    while (!stop.load(std::memory_order_relaxed)) {
        slp(td(rng));
        if (stop.load(std::memory_order_relaxed)) break;
        bool ok = false;
        while (!stop.load(std::memory_order_relaxed)) {
            L.mutex.lock();
            auto to = std::chrono::microseconds((int64_t)(cfg.second_fork_timeout_ms*1000));
            if (R.mutex.try_lock_for(to)) { ok = true; break; }
            L.mutex.unlock();
            st.fails++;
            slp(bd(rng));
        }
        if (!ok) break;
        slp(ed(rng));
        st.meals++;
        R.mutex.unlock();
        L.mutex.unlock();
    }
}

bool run_test(const std::string& name, const Config& cfg) {
    int n = cfg.n_philosophers;
    std::vector<std::unique_ptr<Fork>> forks;
    for (int i = 0; i < n; ++i) forks.emplace_back(std::make_unique<Fork>(i));
    std::vector<Stats> stats(n);
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < n; ++i) {
        Fork& L = *forks[i]; Fork& R = *forks[(i+1)%n];
        threads.emplace_back(philosopher, i, std::ref(L), std::ref(R),
                             std::cref(cfg), std::ref(stats[i]), std::cref(stop));
    }
    std::this_thread::sleep_for(
        std::chrono::microseconds((int64_t)(cfg.sim_duration_sec*1e6)));
    stop.store(true);
    for (auto& t : threads) t.join();

    uint64_t total=0, mn=UINT64_MAX, mx=0, starved=0;
    for (auto& s : stats) {
        uint64_t m = s.meals.load();
        total+=m; if(m==0) starved++;
        if(m<mn) mn=m; if(m>mx) mx=m;
    }
    bool passed = (starved==0 && total>0);
    std::cout << (passed?"[PASS]":"[FAIL]") << " " << name
              << " | obidiv=" << total
              << " min/max=" << mn << "/" << mx;
    if (mn>0) std::cout << " nerivn="
              << std::fixed << std::setprecision(2) << (double)mx/mn;
    std::cout << "\n";
    return passed;
}

int main() {
    int ok = 0, total = 0;
    auto T = [&](auto name, auto cfg){ total++; if(run_test(name,cfg)) ok++; };

    { Config c; c.n_philosophers=2;   c.sim_duration_sec=3; T("N=2  minimal",c); }
    { Config c; c.n_philosophers=5;   c.sim_duration_sec=3; T("N=5  Dijkstra",c); }
    { Config c; c.n_philosophers=20;  c.sim_duration_sec=3; T("N=20 scale",c); }
    { Config c; c.n_philosophers=100; c.sim_duration_sec=3; T("N=100 extreme",c); }
    { Config c; c.n_philosophers=10;
      c.think_min_ms=1; c.think_max_ms=5;
      c.eat_min_ms=50;  c.eat_max_ms=100;
      c.second_fork_timeout_ms=20;
      c.backoff_min_ms=5; c.backoff_max_ms=20;
      c.sim_duration_sec=3; T("N=10 high contention",c); }
    { Config c; c.n_philosophers=8;
      c.think_min_ms=0.1; c.think_max_ms=1;
      c.eat_min_ms=0.1;   c.eat_max_ms=1;
      c.second_fork_timeout_ms=2;
      c.backoff_min_ms=0.5; c.backoff_max_ms=5;
      c.sim_duration_sec=3; T("N=8  fast ops",c); }

    std::cout << "\nPidsumok: " << ok << "/" << total << " testiv proyshlo\n";
    return (ok==total) ? 0 : 1;
}

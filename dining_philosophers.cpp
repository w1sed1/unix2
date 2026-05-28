// dining_philosophers.cpp
// g++ -std=c++17 -O2 -pthread dining_philosophers.cpp -o philosophers

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Config {
    int    n_philosophers         = 5;
    double think_min_ms           = 50.0;
    double think_max_ms           = 200.0;
    double eat_min_ms             = 50.0;
    double eat_max_ms             = 150.0;
    double second_fork_timeout_ms = 50.0;
    double backoff_min_ms         = 10.0;
    double backoff_max_ms         = 50.0;
    double sim_duration_sec       = 5.0;
};

struct Fork {
    int              id;
    std::timed_mutex mutex;
    explicit Fork(int i) : id(i) {}
};

struct PhilosopherStats {
    std::atomic<uint64_t> meals{0};
    std::atomic<uint64_t> failed_attempts{0};
    std::atomic<uint64_t> total_wait_us{0};
    std::atomic<uint64_t> max_wait_us{0};
};

void philosopher(int id, Fork& left, Fork& right,
                 const Config& cfg, PhilosopherStats& stats,
                 const std::atomic<bool>& stop_flag)
{
    std::mt19937_64 rng(
        static_cast<uint64_t>(id) * 0x9E3779B97F4A7C15ULL
        + static_cast<uint64_t>(Clock::now().time_since_epoch().count()));

    std::uniform_real_distribution<double> think_dist(cfg.think_min_ms, cfg.think_max_ms);
    std::uniform_real_distribution<double> eat_dist  (cfg.eat_min_ms,   cfg.eat_max_ms);
    std::uniform_real_distribution<double> back_dist (cfg.backoff_min_ms, cfg.backoff_max_ms);

    auto sleep_ms = [&](double ms) {
        auto end = Clock::now()
                 + std::chrono::microseconds(static_cast<int64_t>(ms * 1000));
        while (!stop_flag.load(std::memory_order_relaxed) && Clock::now() < end)
            std::this_thread::sleep_for(5ms);
    };

    while (!stop_flag.load(std::memory_order_relaxed)) {
        // 1) Думаємо
        sleep_ms(think_dist(rng));
        if (stop_flag.load(std::memory_order_relaxed)) break;

        auto wait_start = Clock::now();
        bool got_both   = false;

        // 2) Намагаємось взяти обидві виделки
        while (!stop_flag.load(std::memory_order_relaxed)) {
            // Беремо ліву (блокуючий захват)
            left.mutex.lock();

            // Пробуємо праву з timeout
            auto timeout = std::chrono::microseconds(
                static_cast<int64_t>(cfg.second_fork_timeout_ms * 1000));
            bool got_right = right.mutex.try_lock_for(timeout);

            if (got_right) { got_both = true; break; }

            // Не вдалось — відпускаємо ліву і чекаємо backoff
            left.mutex.unlock();
            stats.failed_attempts.fetch_add(1, std::memory_order_relaxed);
            sleep_ms(back_dist(rng));
        }
        if (!got_both) break;

        // Фіксуємо час очікування
        auto dt = std::chrono::duration_cast<std::chrono::microseconds>(
                      Clock::now() - wait_start).count();
        stats.total_wait_us.fetch_add((uint64_t)dt, std::memory_order_relaxed);
        uint64_t cur = stats.max_wait_us.load(std::memory_order_relaxed);
        while ((uint64_t)dt > cur &&
               !stats.max_wait_us.compare_exchange_weak(cur, (uint64_t)dt,
                   std::memory_order_relaxed)) {}

        // 3) Їмо
        sleep_ms(eat_dist(rng));
        stats.meals.fetch_add(1, std::memory_order_relaxed);

        // 4) Кладемо виделки
        right.mutex.unlock();
        left.mutex.unlock();
    }
}

std::vector<PhilosopherStats> run_simulation(const Config& cfg)
{
    int n = cfg.n_philosophers;
    std::vector<std::unique_ptr<Fork>> forks;
    forks.reserve(n);
    for (int i = 0; i < n; ++i) forks.emplace_back(std::make_unique<Fork>(i));

    std::vector<PhilosopherStats> stats(n);
    std::atomic<bool>             stop_flag{false};
    std::vector<std::thread>      threads;
    threads.reserve(n);

    std::cout << "\n=== Старт: " << n << " філософів, "
              << cfg.sim_duration_sec << " с ===\n\n";

    for (int i = 0; i < n; ++i) {
        Fork& L = *forks[i];
        Fork& R = *forks[(i + 1) % n];
        threads.emplace_back(philosopher, i,
            std::ref(L), std::ref(R),
            std::cref(cfg), std::ref(stats[i]), std::cref(stop_flag));
    }

    std::this_thread::sleep_for(
        std::chrono::microseconds(static_cast<int64_t>(cfg.sim_duration_sec * 1e6)));
    stop_flag.store(true);
    for (auto& t : threads) t.join();
    return stats;
}

void print_report(const std::vector<PhilosopherStats>& stats)
{
    std::cout << " Filosof | Obidiv | Nevdach | Sum.ochik(ms) | Max.ochik(ms)\n";
    std::cout << std::string(60, '-') << "\n";

    uint64_t total = 0, mn = UINT64_MAX, mx = 0;
    for (size_t i = 0; i < stats.size(); ++i) {
        uint64_t m = stats[i].meals.load();
        uint64_t f = stats[i].failed_attempts.load();
        double   w = stats[i].total_wait_us.load() / 1000.0;
        double   mw= stats[i].max_wait_us.load()   / 1000.0;
        std::cout << std::setw(8) << i
                  << std::setw(8) << m
                  << std::setw(9) << f
                  << std::setw(15) << std::fixed << std::setprecision(2) << w
                  << std::setw(15) << std::fixed << std::setprecision(2) << mw
                  << "\n";
        total += m;
        if (m < mn) mn = m;
        if (m > mx) mx = m;
    }
    std::cout << std::string(60, '-') << "\n";
    std::cout << "Vsogo obidiv: " << total << "\n";
    std::cout << "Min/Max: " << mn << " / " << mx << "\n";
    if (mn > 0) {
        std::cout << "Nerivnomirnist: "
                  << std::fixed << std::setprecision(2)
                  << (double)mx / mn << "\n";
        std::cout << "[OK] Zhoден filosof ne goloduvav.\n";
    } else {
        std::cout << "[FAIL] Buv filosof yakyi nichogo ne z'yiv!\n";
    }
}

int main(int argc, char** argv)
{
    Config cfg;
    if (argc >= 2) cfg.n_philosophers   = std::stoi(argv[1]);
    if (argc >= 3) cfg.sim_duration_sec = std::stod(argv[2]);
    if (cfg.n_philosophers < 2) {
        std::cerr << "Potribno minimum 2 filosofy.\n";
        return 1;
    }
    auto stats = run_simulation(cfg);
    print_report(stats);
    return 0;
}

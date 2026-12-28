#pragma once
#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

// 0..n-1 işlerini bütün çekirdeklere dağıtır, hepsi bitince döner. İşler birbirinden bağımsız olmalı ve sonucu
// kendi sırasına yazmalı: böylece çıktı iş parçacığı sayısından bağımsız, tek çekirdekle aynı olur.
// İş içindeki hata (ör. bellek yetmemesi) çağıran iş parçacığına taşınır.
template <typename F>
void parallelFor(int n, F &&fn) {
    const int threads = std::min(n, static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 64u)));
    if (threads <= 1) {
        for (int k = 0; k < n; ++k) fn(k);
        return;
    }
    std::atomic<int> next{0};
    std::atomic<bool> failed{false};
    std::exception_ptr error;
    std::mutex lock;
    auto work = [&] {
        try {
            for (int k = next++; k < n && !failed; k = next++) fn(k);
        } catch (...) {
            std::lock_guard<std::mutex> g(lock);
            if (!error) error = std::current_exception();
            failed = true;
        }
    };
    std::vector<std::thread> pool;
    pool.reserve(static_cast<size_t>(threads) - 1);
    for (int t = 1; t < threads; ++t) {
        try {
            pool.emplace_back(work);
        } catch (const std::system_error &) {
            break;  // yeni iş parçacığı açılamadı: eldekilerle devam
        }
    }
    work();
    for (std::thread &t : pool) t.join();
    if (error) std::rethrow_exception(error);
}

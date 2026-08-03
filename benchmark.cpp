#include "lru_cache.h"
#include <iostream>
#include <thread>
#include <vector>
#include <chrono>
#include <atomic>
#include <random>

using namespace std::chrono;

const int NUM_THREADS = 8;
const int NUM_OPS = 1000000;
const int CACHE_SIZE = 1000;

template<typename Cache>
void benchmark(const std::string& name, double read_ratio) {
    Cache cache(CACHE_SIZE);
    std::vector<std::thread> threads;
    std::atomic<long long> total_latency_ns(0);
    
    auto start_time = high_resolution_clock::now();

    for (int i = 0; i < NUM_THREADS; ++i) {
        threads.emplace_back([&, i]() {
            std::mt19937 gen(i);
            std::uniform_int_distribution<> key_dist(1, CACHE_SIZE * 2);
            std::uniform_real_distribution<> op_dist(0.0, 1.0);
            
            long long local_latency = 0;

            for (int j = 0; j < NUM_OPS; ++j) {
                int key = key_dist(gen);
                bool is_read = op_dist(gen) < read_ratio;
                
                auto op_start = high_resolution_clock::now();
                if (is_read) {
                    cache.get(key);
                } else {
                    cache.put(key, j);
                }
                auto op_end = high_resolution_clock::now();
                local_latency += duration_cast<nanoseconds>(op_end - op_start).count();
            }
            total_latency_ns += local_latency;
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    auto end_time = high_resolution_clock::now();
    auto total_time_ms = duration_cast<milliseconds>(end_time - start_time).count();
    
    long long total_ops = NUM_THREADS * NUM_OPS;
    double throughput = (total_ops / (total_time_ms / 1000.0));
    double avg_latency = static_cast<double>(total_latency_ns.load()) / total_ops;

    std::cout << "[" << name << "] Read Ratio: " << (read_ratio * 100) << "%\n";
    std::cout << "  Throughput: " << throughput << " ops/sec\n";
    std::cout << "  Avg Latency: " << avg_latency << " ns/op\n\n";
}

int main() {
    std::cout << "Starting Benchmarks...\n";
    std::cout << "Threads: " << NUM_THREADS << ", Total Ops: " << (NUM_THREADS * NUM_OPS) << "\n\n";

    benchmark<LRUCache<int, int, std::mutex, false>>("std::mutex, Raw new", 0.9);
    benchmark<LRUCache<int, int, std::mutex, true>>("std::mutex, Pool", 0.9);
    benchmark<LRUCache<int, int, std::shared_mutex, false>>("std::shared_mutex, Raw new", 0.9);
    benchmark<LRUCache<int, int, std::shared_mutex, true>>("std::shared_mutex, Pool", 0.9);

    benchmark<LRUCache<int, int, std::mutex, true>>("std::mutex, Pool", 0.5);
    benchmark<LRUCache<int, int, std::shared_mutex, true>>("std::shared_mutex, Pool", 0.5);

    return 0;
}

#include "buffer/buffer_pool_manager.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

struct BenchmarkConfig {
    std::size_t buffer_size = 4;
    int num_pages = 16;
    int num_accesses = 1000;
    std::string workload = "sequential";
    int run = 0;

    double hot_fraction = 0.20;
    double hot_probability = 0.80;
    std::uint32_t seed = 42;

    std::filesystem::path output = "benchmarks/results/buffer_pool_results.csv";
};

BenchmarkConfig ParseArguments(int argc, char* argv[]) {
    BenchmarkConfig config;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];

        if (arg == "--buffer-size") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --buffer-size");
            }

            config.buffer_size =
                static_cast<std::size_t>(std::stoull(argv[++i]));
        }
        else if (arg == "--num-pages") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --num-pages");
            }

            config.num_pages = std::stoi(argv[++i]);
        }
        else if (arg == "--num-accesses") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --num-accesses");
            }

            config.num_accesses = std::stoi(argv[++i]);
        }
        else if (arg == "--workload") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --workload");
            }

            config.workload = argv[++i];
        }
        else if (arg == "--run") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --run");
            }

            config.run = std::stoi(argv[++i]);
        }
        else if (arg == "--output") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --output");
            }

            config.output = argv[++i];
        } else if (arg == "--hot-fraction") {
          if (i + 1 >= argc) {
            throw std::runtime_error("Missing value for --hot-fraction");
          }

          config.hot_fraction = std::stod(argv[++i]);
        } else if (arg == "--hot-probability") {
          if (i + 1 >= argc) {
            throw std::runtime_error("Missing value for --hot-probability");
          }

          config.hot_probability = std::stod(argv[++i]);
        } else if (arg == "--seed") {
          if (i + 1 >= argc) {
            throw std::runtime_error("Missing value for --seed");
          }

          config.seed = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        } else {
          throw std::runtime_error("Unknown argument: " + std::string(arg));
        }
    }

    return config;
}

void ValidateConfig(const BenchmarkConfig& config) {
    if (config.buffer_size == 0) {
        throw std::invalid_argument(
            "Buffer size must be greater than zero"
        );
    }

    if (config.num_pages <= 0) {
        throw std::invalid_argument(
            "Number of pages must be greater than zero"
        );
    }

    if (config.num_accesses <= 0) {
        throw std::invalid_argument(
            "Number of accesses must be greater than zero"
        );
    }

    if (config.run < 0) {
        throw std::invalid_argument(
            "Run number cannot be negative"
        );
    }

    if (config.workload != "sequential" &&
        config.workload != "hot-cold" &&
        config.workload != "random") {
        throw std::invalid_argument(
            "Unsupported workload: " + config.workload
        );
    }

    if (config.output.empty()) {
        throw std::invalid_argument(
            "Output path cannot be empty"
        );
    }

    if (config.workload == "hot-cold") {
        if (config.num_pages < 2) {
            throw std::invalid_argument(
                "Hot/cold workload requires at least two pages"
            );
        }

        if (!(config.hot_fraction > 0.0 &&
              config.hot_fraction < 1.0)) {
            throw std::invalid_argument(
                "Hot fraction must be between 0 and 1 (exclusive)"
            );
        }

        if (!(config.hot_probability >= 0.0 &&
              config.hot_probability <= 1.0)) {
            throw std::invalid_argument(
                "Hot probability must be between 0 and 1 (inclusive)"
            );
        }
    }
}

std::vector<int> SetupPages(std::size_t buffer_size, int num_pages, const std::filesystem::path& db_path) {
    std::vector<int> page_ids;
    page_ids.reserve(num_pages);

    {
        BufferPoolManager setup_bpm (
            buffer_size,
            db_path
        );

        for (int i = 0; i < num_pages; ++i) {
          int page_id = -1;

          Page *page = setup_bpm.NewPage(page_id);

          if (page == nullptr) {
            throw std::runtime_error("Failed to allocate benchmark page");
          }

          page_ids.push_back(page_id);

          setup_bpm.UnpinPage(page_id, false);
        }

        setup_bpm.FlushAllPages();
    }

    return page_ids;
}

BufferPoolStats RunSequentialWorkload(
    BufferPoolManager& bpm,
    const std::vector<int>& page_ids,
    int num_accesses,
    long long& elapsed_us
) {
    bpm.ResetStats();

    const auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < num_accesses; ++i) {
        const int page_id =
            page_ids[
                static_cast<std::size_t>(i)
                % page_ids.size()
            ];

        Page* page = bpm.FetchPage(page_id);

        if (page == nullptr) {
            throw std::runtime_error("Failed to fetch benchmark page");
        }

        bpm.UnpinPage(page_id, false);
    }

    const auto end = std::chrono::steady_clock::now();

    elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();

    return bpm.GetStats();
}

BufferPoolStats RunHotColdWorkload(
    BufferPoolManager& bpm,
    const std::vector<int>& page_ids,
    int num_accesses,
    double hot_fraction,
    double hot_probability,
    std::uint32_t seed,
    long long& elapsed_us
) {
    if (page_ids.empty()) {
        throw std::runtime_error("Hot/cold workload requires at least one page");
    }

    const std::size_t hot_count = 
        std::max<std::size_t>(1, static_cast<std::size_t>(page_ids.size() * hot_fraction));

    if (hot_count >= page_ids.size()) {
        throw std::runtime_error("Hot set must be smaller than total working set");
    }
    
    std::mt19937 rng(seed);

    std::bernoulli_distribution choose_hot(hot_probability);

    std::uniform_int_distribution<std::size_t> hot_dist(0, hot_count - 1);

    std::uniform_int_distribution<std::size_t> cold_dist(hot_count, page_ids.size() -1);

    bpm.ResetStats();

    const auto start = std::chrono::steady_clock::now();

    for (int i{}; i < num_accesses; ++i) {
        std::size_t index;

        if (choose_hot(rng)) {
            index = hot_dist(rng);
        }
        else {
            index = cold_dist(rng);
        }

        const int page_id = page_ids[index];

        Page* page = bpm.FetchPage(page_id);

        if (page == nullptr) {
            throw std::runtime_error("Failed to fetch page during hot/cold workload");
        }

        bpm.UnpinPage(page_id, false);
    }

    const auto end = std::chrono::steady_clock::now();

    elapsed_us = std::chrono::duration_cast<std::chrono::microseconds
        >(end - start).count();
    
    return bpm.GetStats();
}

BufferPoolStats RunRandomWorkload(
    BufferPoolManager& bpm,
    const std::vector<int>& page_ids,
    int num_accesses,
    std::uint32_t seed,
    long long& elapsed_us
) {
    if (page_ids.empty()) {
        throw std::runtime_error("Random workload requires at least one page");
    }

    std::mt19937 rng(seed);
    std::uniform_int_distribution<std::size_t> dist(0, page_ids.size() - 1);

    bpm.ResetStats();

    const auto start = std::chrono::steady_clock::now();

    for (int i{}; i < num_accesses; ++i) {
        const std::size_t index = dist(rng);  // uniform pick from [0, N)

        const int page_id = page_ids[index];

        Page* page = bpm.FetchPage(page_id);

        if (page == nullptr) {
            throw std::runtime_error("Failed to fetch page during random workload");
        }

        bpm.UnpinPage(page_id, false);
    }

    const auto end = std::chrono::steady_clock::now();

    elapsed_us = std::chrono::duration_cast<std::chrono::microseconds
        >(end - start).count();
    
    return bpm.GetStats();

}

void PrintResults(
    const BenchmarkConfig& config,
    const BufferPoolStats& stats,
    std::string_view policy,
    long long elapsed_us
) {
    const double hit_rate =
        stats.fetch_requests == 0
            ? 0.0
            : static_cast<double>(stats.hits)
                / stats.fetch_requests;

    std::cout
        << "policy: " << policy << '\n'
        << "workload: " << config.workload << '\n'
        << "buffer_size: " << config.buffer_size << '\n'
        << "num_pages: " << config.num_pages << '\n'
        << "num_accesses: " << config.num_accesses << '\n'
        << "run: " << config.run << '\n';

    if (config.workload != "sequential") {
        std::cout
            << "seed: " << config.seed << '\n';
    }

    if (config.workload == "hot-cold") {
        std::cout
            << "hot_fraction: " << config.hot_fraction << '\n'
            << "hot_probability: " << config.hot_probability << '\n';
    }

    std::cout
        << "hits: " << stats.hits << '\n'
        << "misses: " << stats.misses << '\n'
        << "evictions: " << stats.evictions << '\n'
        << "disk_reads: " << stats.disk_reads << '\n'
        << "disk_writes: " << stats.disk_writes << '\n'
        << "dirty_evictions: " << stats.dirty_evictions << '\n'
        << "hit_rate: " << hit_rate << '\n'
        << "elapsed_us: " << elapsed_us << '\n';
}

void WriteResultCSV(
    const BenchmarkConfig& config,
    const BufferPoolStats& stats,
    std::string_view policy,
    long long elapsed_us
) {
    const bool file_exists =
        std::filesystem::exists(config.output);

    std::ofstream out(
        config.output,
        std::ios::app
    );

    if (!out) {
        throw std::runtime_error(
            "Failed to open benchmark CSV"
        );
    }

    if (!file_exists) {
        out
            << "policy,workload,buffer_size,num_pages,"
               "num_accesses,run,seed,hot_fraction,"
               "hot_probability,hits,misses,evictions,"
               "disk_reads,disk_writes,dirty_evictions,"
               "hit_rate,elapsed_us\n";
    }

    const double hit_rate =
        stats.fetch_requests == 0
            ? 0.0
            : static_cast<double>(stats.hits)
                / stats.fetch_requests;

    out
        << policy << ','
        << config.workload << ','
        << config.buffer_size << ','
        << config.num_pages << ','
        << config.num_accesses << ','
        << config.run << ','
        << config.seed << ','
        << config.hot_fraction << ','
        << config.hot_probability << ','
        << stats.hits << ','
        << stats.misses << ','
        << stats.evictions << ','
        << stats.disk_reads << ','
        << stats.disk_writes << ','
        << stats.dirty_evictions << ','
        << hit_rate << ','
        << elapsed_us << '\n';

    if (!out) {
        throw std::runtime_error(
            "Failed to write benchmark CSV"
        );
    }
}

int main(int argc, char* argv[]) {    
    try {
        const BenchmarkConfig config = ParseArguments(argc, argv);

        ValidateConfig(config);

        const std::filesystem::path db_path = "buffer_pool_benchmark.db";

        std::filesystem::remove(db_path);

        const auto page_ids =
            SetupPages(
                config.buffer_size,
                config.num_pages,
                db_path
            );

        BufferPoolManager bpm(
            config.buffer_size,
            db_path
        );

        long long elapsed_us = 0;

        BufferPoolStats stats;

        if (config.workload == "sequential") {
            stats = RunSequentialWorkload(
                    bpm,
                    page_ids,
                    config.num_accesses,
                    elapsed_us
                );
        }
        else if (config.workload == "hot-cold") {
            stats = RunHotColdWorkload(
                    bpm,
                    page_ids,
                    config.num_accesses,
                    config.hot_fraction,
                    config.hot_probability,
                    config.seed,
                    elapsed_us
            );
        }
        else if (config.workload == "random") {
            stats = RunRandomWorkload(
                    bpm,
                    page_ids,
                    config.num_accesses,
                    config.seed,
                    elapsed_us
            );
        }
        else {
            throw std::runtime_error("Unsupported workload: " + config.workload);
        }

        WriteResultCSV(config, stats, "clock", elapsed_us);

        std::filesystem::remove(db_path);
    }
    catch (const std::exception& e) {
        std::cerr
            << "Benchmark error: "
            << e.what()
            << '\n';

        return 1;
    }

    return 0;
}
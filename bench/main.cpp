// Usage: orderbook_bench [trials]
//
// Replays one pre-generated workload against a fresh book in every trial. Throughput and latency are
// measured in separate trials, because reading the clock around every operation slows the run down.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "orderbook/order_book.hpp"
#include "workload.hpp"

namespace {

using namespace ob;
using namespace ob::bench;
using Clock = std::chrono::steady_clock;

std::uint32_t nanoseconds(Clock::duration duration) {
    return static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count());
}

void apply(OrderBook& book, const Operation& operation, std::vector<Trade>& trades) {
    switch (operation.type) {
        case OperationType::Limit:
            book.add_limit(operation.id, operation.side, operation.price, operation.quantity,
                           trades);
            break;
        case OperationType::Market:
            book.add_market(operation.id, operation.side, operation.quantity, trades);
            break;
        case OperationType::Cancel:
            book.cancel(operation.id);
            break;
    }
}

// What the workload did to the book. It must not change when the engine is optimised, and printing
// it also stops the compiler from discarding the work.
struct Outcome {
    std::uint64_t trades = 0;
    std::uint64_t traded_quantity = 0;
    std::size_t resting_orders = 0;
    std::size_t price_levels = 0;

    friend bool operator==(const Outcome&, const Outcome&) = default;

    void add(const std::vector<Trade>& new_trades) {
        trades += new_trades.size();
        for (const Trade& trade : new_trades) {
            traded_quantity += trade.quantity;
        }
    }

    void finish(const OrderBook& book) {
        resting_orders = book.order_count();
        price_levels =
            book.depth(Side::Buy, SIZE_MAX).size() + book.depth(Side::Sell, SIZE_MAX).size();
    }
};

void set_up(OrderBook& book, const Workload& workload, std::vector<Trade>& trades) {
    trades.reserve(1024);
    for (const Operation& operation : workload.setup) {
        apply(book, operation, trades);
    }
    trades.clear();
}

struct ThroughputResult {
    double operations_per_second = 0;
    Outcome outcome;
};

ThroughputResult throughput_trial(const Workload& workload) {
    OrderBook book;
    std::vector<Trade> trades;
    set_up(book, workload, trades);

    Outcome outcome;
    const Clock::time_point start = Clock::now();
    for (const Operation& operation : workload.measured) {
        trades.clear();
        apply(book, operation, trades);
        outcome.add(trades);
    }
    const std::chrono::duration<double> elapsed = Clock::now() - start;

    outcome.finish(book);
    return {static_cast<double>(workload.measured.size()) / elapsed.count(), outcome};
}

struct LatencySamples {
    std::vector<std::uint32_t> limit;
    std::vector<std::uint32_t> market;
    std::vector<std::uint32_t> cancel;
};

void latency_trial(const Workload& workload, LatencySamples& samples) {
    OrderBook book;
    std::vector<Trade> trades;
    set_up(book, workload, trades);

    for (const Operation& operation : workload.measured) {
        trades.clear();
        const Clock::time_point start = Clock::now();
        apply(book, operation, trades);
        const Clock::time_point end = Clock::now();

        std::vector<std::uint32_t>& destination =
            operation.type == OperationType::Limit    ? samples.limit
            : operation.type == OperationType::Market ? samples.market
                                                      : samples.cancel;
        destination.push_back(nanoseconds(end - start));
    }
}

// The value that p percent of the samples do not exceed. `sorted` must be sorted and not empty.
std::uint32_t percentile(const std::vector<std::uint32_t>& sorted, double p) {
    const auto rank = static_cast<std::size_t>(p / 100.0 * static_cast<double>(sorted.size()));
    return sorted[std::min(rank, sorted.size() - 1)];
}

void print_latency(const char* name, std::vector<std::uint32_t>& samples) {
    if (samples.empty()) {
        return;
    }
    std::sort(samples.begin(), samples.end());
    std::cout << "  " << std::left << std::setw(8) << name << std::right;
    for (const double p : {50.0, 99.0, 99.9}) {
        std::cout << std::setw(9) << percentile(samples, p);
    }
    std::cout << std::setw(12) << samples.size() << '\n';
}

// The cost of the measurement itself: two clock reads with nothing in between.
std::uint32_t median_clock_overhead() {
    std::vector<std::uint32_t> samples(1'000'000);
    for (std::uint32_t& sample : samples) {
        const Clock::time_point start = Clock::now();
        const Clock::time_point end = Clock::now();
        sample = nanoseconds(end - start);
    }
    std::sort(samples.begin(), samples.end());
    return percentile(samples, 50.0);
}

std::string cpu_name() {
    std::ifstream info("/proc/cpuinfo");  // Linux only
    for (std::string line; std::getline(info, line);) {
        if (line.starts_with("model name")) {
            return line.substr(line.find(':') + 2);
        }
    }
    return "unknown";
}

std::string compiler_name() {
#if defined(__clang__)
    return "Clang " __clang_version__;
#elif defined(__GNUC__)
    return "GCC " __VERSION__;
#else
    return "unknown";
#endif
}

}  // namespace

int main(int argc, char** argv) {
    const int trials = argc > 1 ? std::atoi(argv[1]) : 10;
    if (trials < 1) {
        std::cerr << "usage: orderbook_bench [trials]\n";
        return EXIT_FAILURE;
    }

    const WorkloadConfig config;
    const Workload workload = make_workload(config);

    std::cout << "CPU:       " << cpu_name() << '\n'
              << "Compiler:  " << compiler_name() << '\n'
              << "Build:     " << OB_BUILD_TYPE << " (" << OB_BUILD_FLAGS << ")\n"
              << "Workload:  " << config.operations << " operations: " << config.limit_percent
              << "% limit, " << config.market_percent << "% market, "
              << 100 - config.limit_percent - config.market_percent << "% cancel; seed "
              << config.seed << "; " << config.initial_orders << " orders resting at the start\n";
    if (std::string(OB_BUILD_TYPE) != "Release") {
        std::cout << "WARNING: not a Release build, so these numbers mean nothing\n";
    }

    const Outcome outcome = throughput_trial(workload).outcome;  // warm-up, speed not reported
    std::cout << "Outcome:   " << outcome.trades << " trades, quantity " << outcome.traded_quantity
              << "; " << outcome.resting_orders << " orders on " << outcome.price_levels
              << " price levels at the end\n\n";

    std::vector<double> throughputs;
    for (int i = 0; i < trials; ++i) {
        const ThroughputResult result = throughput_trial(workload);
        if (result.outcome != outcome) {
            std::cerr << "error: two trials of the same workload ended differently\n";
            return EXIT_FAILURE;
        }
        throughputs.push_back(result.operations_per_second / 1e6);
    }
    std::sort(throughputs.begin(), throughputs.end());
    std::cout << std::fixed << std::setprecision(2) << "Throughput, million operations per second ("
              << trials << " trials)\n  median " << throughputs[throughputs.size() / 2] << ", min "
              << throughputs.front() << ", max " << throughputs.back() << "\n\n";

    LatencySamples samples;
    for (int i = 0; i < trials; ++i) {
        latency_trial(workload, samples);
    }
    std::vector<std::uint32_t> all;
    for (const auto* part : {&samples.limit, &samples.market, &samples.cancel}) {
        all.insert(all.end(), part->begin(), part->end());
    }
    std::cout << "Latency, nanoseconds (includes about " << median_clock_overhead()
              << " ns of clock overhead)\n"
              << "                p50      p99    p99.9     samples\n";
    print_latency("all", all);
    print_latency("limit", samples.limit);
    print_latency("market", samples.market);
    print_latency("cancel", samples.cancel);
}

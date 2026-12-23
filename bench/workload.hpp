#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "orderbook/types.hpp"

namespace ob::bench {

enum class OperationType : std::uint8_t { Limit, Market, Cancel };

struct Operation {
    OperationType type = OperationType::Limit;
    Side side = Side::Buy;       // unused by cancels
    Quantity quantity = 0;       // unused by cancels
    OrderId id = 0;
    Price price = 0;             // used by limit orders only
};

struct WorkloadConfig {
    std::uint64_t seed = 42;
    std::size_t initial_orders = 50'000;  // resting before the measured part starts
    std::size_t operations = 2'000'000;   // measured

    // The rest are cancels. With this mix, orders arrive about as fast as they are cancelled or
    // filled, so the book stays near its initial size instead of draining or growing.
    unsigned limit_percent = 53;
    unsigned market_percent = 5;
};

struct Workload {
    std::vector<Operation> setup;
    std::vector<Operation> measured;
};

// Generates the whole operation sequence up front, so that random number generation is never timed.
// The same config always gives the same sequence.
Workload make_workload(const WorkloadConfig& config);

}  // namespace ob::bench

#pragma once

#include "compute.hpp"
#include <future>
#include <stdexcept>
#include <stop_token>
#include <utility>

namespace archcompute {
class DagCancelledV3 : public std::runtime_error {
public:
    DagCancelledV3() : std::runtime_error("ArchCompute DAG job cancelled") {}
};

class DagJobV3 {
    std::stop_source cancellation_;
    friend class Engine;

    DagJobV3(std::future<Result> result, std::stop_source cancellation)
        : cancellation_(std::move(cancellation)), completion(std::move(result)) {}

public:
    std::future<Result> completion;

    // Queued tiles may be skipped. Already executing provider calls finish
    // before cancellation is delivered to the future.
    bool cancel() noexcept { return cancellation_.request_stop(); }
};

bool dag_available_v3() noexcept; // LibEvt adapter was built
}

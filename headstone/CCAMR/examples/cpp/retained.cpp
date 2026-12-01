#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <iostream>
#include <variant>

int main() {
    // Keep each handle alive for as long as its Lua objects are in use.
    const auto settings = ccamr::run_retained(R"lua(
        return {name = "inventory", batch_size = 6}
    )lua");
    const auto name = settings.get_field("name");
    const auto batch = settings.get_field("batch_size");

    // This closure's local survives after the original chunk returns.
    const auto add_batch = ccamr::run_retained(R"lua(
        local total = 0
        return function(batch)
            total = total + batch
            return total
        end
    )lua");

    // Passing the scalar batch size between the two independent VMs is safe.
    const auto first = add_batch.call({batch});
    const auto second = add_batch.call({ccamr::Value(std::int64_t{36})});
    std::cout << *name.as_string() << ": "
              << std::get<std::int64_t>(first.storage()) << " → "
              << std::get<std::int64_t>(second.storage()) << '\n';
}

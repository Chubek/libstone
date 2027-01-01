#ifndef TILLY_AOT_HPP
#define TILLY_AOT_HPP

#include "tilly/TillyFrontend.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace tilly_aot {

enum class Op { literal, parameter, add, subtract, multiply };

struct Instruction {
    Op op;
    std::int64_t immediate = 0;
    std::size_t lhs = 0;
    std::size_t rhs = 0;
};

struct Function {
    std::size_t parameter_count = 0;
    std::vector<Instruction> instructions;
    std::size_t result = 0;
};

Function lower(const tilly_forms_t *forms, std::string_view procedure);
std::vector<unsigned char> emit_object(const Function &function);

} // namespace tilly_aot

#endif

#include "../limestone/traceml.h"
#include "../limestone/c_api_internal.hpp"
#include "cesk_theta.hpp"

#include <array>
#include <limits>

namespace cesk = limestone::traceml::cesk_theta;

struct limestone_traceml_tape_v1 {
  cesk::Program instructions;
};

struct limestone_traceml_tape_result_v1 {
  std::vector<cesk::Cell> stack;
  cesk::Cell output;
  size_t steps;
};

namespace {
using limestone::Error;
using limestone::c_api_internal::boundary;
using limestone::c_api_internal::checked;
using Tape = limestone_traceml_tape_v1;
using Instruction = limestone_traceml_tape_instruction_v1;
using Outcome = limestone_traceml_tape_result_v1;
using Options = limestone_traceml_tape_options_v1;

constexpr std::array<uint8_t, 4> magic{0x54, 0x4d, 0x4c, 0x54}; // TMLT
constexpr size_t header_size = 12, instruction_size = 17;
constexpr size_t max_count = LIMESTONE_TRACEML_TAPE_MAX_INSTRUCTIONS_V1;
constexpr size_t stack_limit = LIMESTONE_TRACEML_TAPE_STACK_LIMIT_V1;
constexpr size_t default_step_limit = 100000;

constexpr bool same_opcode_ids() {
  using enum cesk::Opcode;
  constexpr auto opcodes = std::array{
    Constant, Load, Store, Lambda, Apply1, Apply2, Apply3, Return, Test, Branch, Jump,
    Add, Sub, Mul, Div, Neg, Eq, Ne, Lt, Le, Gt, Ge, Print, Stop
  };
  static_assert(opcodes.size() == LIMESTONE_TRACEML_TAPE_STOP + 1);
  for (size_t i = 0; i < opcodes.size(); ++i)
    if (static_cast<size_t>(opcodes[i]) != i) return false;
  return true;
}
static_assert(same_opcode_ids(), "CESK opcode IDs no longer match tape ABI v1");

void validate_count(size_t count) {
  if (count == 0) throw Error{Error::Code::InvalidArgument, "empty CESK-Theta tape"};
  if (count > max_count) throw Error{Error::Code::ResourceLimit, "CESK-Theta tape instruction limit"};
}

template<class ReadInstruction>
cesk::Program read_tape(size_t count, ReadInstruction read) {
  cesk::Program tape;
  tape.reserve(count);
  for (size_t pc = 0; pc < count; ++pc) {
    const Instruction ins = read(pc);
    if (ins.opcode > LIMESTONE_TRACEML_TAPE_STOP)
      throw Error{Error::Code::Unsupported, "unsupported tape ABI v1 opcode at pc " + std::to_string(pc)};
    tape.push_back({static_cast<cesk::Opcode>(ins.opcode), ins.operand, ins.alternative});
  }
  checked(cesk::verify(tape));
  return tape;
}

cesk::Program read_instructions(const Instruction* instructions, size_t count) {
  validate_count(count);
  if (!instructions) throw Error{Error::Code::InvalidArgument, "null CESK-Theta instruction array"};
  return read_tape(count, [&](size_t pc) { return instructions[pc]; });
}

uint64_t read_le(const uint8_t* bytes, size_t width) noexcept {
  uint64_t value = 0;
  for (size_t i = 0; i < width; ++i)
    value |= static_cast<uint64_t>(bytes[i]) << (8 * i);
  return value;
}

int64_t read_cell(const uint8_t* bytes) noexcept {
  const auto value = read_le(bytes, 8);
  if (value <= static_cast<uint64_t>(INT64_MAX)) return static_cast<int64_t>(value);
  return -1 - static_cast<int64_t>(UINT64_MAX - value);
}

void write_le(uint8_t* bytes, size_t width, uint64_t value) noexcept {
  for (size_t i = 0; i < width; ++i)
    bytes[i] = static_cast<uint8_t>(value >> (8 * i));
}

size_t wire_size(size_t count) noexcept {
  static_assert(max_count <= (std::numeric_limits<size_t>::max() - header_size) / instruction_size);
  return header_size + instruction_size * count;
}
}

extern "C" limestone_status limestone_traceml_tape_verify_v1(
    const Instruction* instructions, size_t count, limestone_error* error) {
  return boundary(error, [&] {
    read_instructions(instructions, count);
    return LIMESTONE_OK;
  });
}

extern "C" Tape* limestone_traceml_tape_create_v1(
    const Instruction* instructions, size_t count, limestone_error* error) {
  return boundary(error, [&] { return new Tape{read_instructions(instructions, count)}; });
}

extern "C" Tape* limestone_traceml_tape_deserialize_v1(
    const uint8_t* bytes, size_t size, limestone_error* error) {
  return boundary(error, [&] {
    if (!bytes) throw Error{Error::Code::InvalidArgument, "null CESK-Theta tape bytes"};
    if (size > wire_size(max_count)) throw Error{Error::Code::ResourceLimit, "CESK-Theta tape byte limit"};
    if (size < header_size || !std::equal(magic.begin(), magic.end(), bytes))
      throw Error{Error::Code::Parse, "invalid CESK-Theta tape header"};
    if (read_le(bytes + 4, 4) != LIMESTONE_TRACEML_TAPE_ABI_V1)
      throw Error{Error::Code::Unsupported, "unsupported CESK-Theta tape format version"};
    const auto count = static_cast<size_t>(read_le(bytes + 8, 4));
    validate_count(count);
    if (size != wire_size(count)) throw Error{Error::Code::Parse, "incorrect CESK-Theta tape byte length"};
    return new Tape{read_tape(count, [&](size_t pc) {
      const auto* ins = bytes + header_size + pc * instruction_size;
      return Instruction{ins[0], read_cell(ins + 1), read_cell(ins + 9)};
    })};
  });
}

extern "C" void limestone_traceml_tape_destroy_v1(Tape* tape) { delete tape; }

extern "C" size_t limestone_traceml_tape_serialized_size_v1(const Tape* tape) {
  return tape ? wire_size(tape->instructions.size()) : 0;
}

extern "C" limestone_status limestone_traceml_tape_serialize_v1(
    const Tape* tape, uint8_t* bytes, size_t capacity, limestone_error* error) {
  return boundary(error, [&] {
    if (!tape || !bytes) throw Error{Error::Code::InvalidArgument, "null CESK-Theta tape or output buffer"};
    if (capacity < wire_size(tape->instructions.size()))
      throw Error{Error::Code::ResourceLimit, "CESK-Theta output buffer too small"};
    std::copy(magic.begin(), magic.end(), bytes);
    write_le(bytes + 4, 4, LIMESTONE_TRACEML_TAPE_ABI_V1);
    write_le(bytes + 8, 4, tape->instructions.size());
    auto* cursor = bytes + header_size;
    for (const auto& ins : tape->instructions) {
      cursor[0] = static_cast<uint8_t>(ins.opcode);
      write_le(cursor + 1, 8, static_cast<uint64_t>(ins.operand));
      write_le(cursor + 9, 8, static_cast<uint64_t>(ins.alternative));
      cursor += instruction_size;
    }
    return LIMESTONE_OK;
  });
}

extern "C" void limestone_traceml_tape_options_default_v1(Options* output) {
  if (output) *output = {default_step_limit, nullptr, nullptr};
}

extern "C" Outcome* limestone_traceml_tape_run_v1(
    const Tape* tape, const int64_t* stack, size_t count, const Options* config, limestone_error* error) {
  return boundary(error, [&] {
    if (!tape || (count && !stack)) throw Error{Error::Code::InvalidArgument, "null CESK-Theta tape or stack"};
    if (count > stack_limit) throw Error{Error::Code::ResourceLimit, "CESK-Theta initial stack limit"};
    cesk::ExecutionOptions options;
    options.hot_threshold = 0;
    options.step_limit = default_step_limit;
    options.limits.stack = stack_limit;
    options.limits.store = 256;
    options.limits.environment = 64;
    options.limits.closures = 64;
    options.limits.continuations = 128;
    if (config) {
      options.step_limit = config->step_limit;
      if (config->cancelled)
        options.cancelled = [callback = config->cancelled, userdata = config->userdata] {
          return callback(userdata) != 0;
        };
    }
    const auto input = count ? std::span<const int64_t>(stack, count) : std::span<const int64_t>{};
    auto result = checked(cesk::execute(tape->instructions, input, options));
    return new Outcome{std::move(result.state.stack), result.state.output, result.steps};
  });
}

extern "C" size_t limestone_traceml_tape_result_steps_v1(const Outcome* result) {
  return result ? result->steps : 0;
}

extern "C" int64_t limestone_traceml_tape_result_output_v1(const Outcome* result) {
  return result ? result->output : 0;
}

extern "C" const int64_t* limestone_traceml_tape_result_stack_v1(const Outcome* result, size_t* count) {
  if (count) *count = result ? result->stack.size() : 0;
  return result && !result->stack.empty() ? result->stack.data() : nullptr;
}

extern "C" void limestone_traceml_tape_result_destroy_v1(Outcome* result) { delete result; }

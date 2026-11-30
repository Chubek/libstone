#include "c99.hpp"
#include "../../tests/test.hpp"

#include <array>
#include <bit>
#include <fstream>
#include <random>

namespace trace = limestone::traceml;

namespace {

constexpr uint64_t seed = 0xb98c2f4d592a10e3;
constexpr std::string_view source =
    "17\n"
    "(lambda x\n"
    "  (if (lt x 0)\n"
    "      (neg x)\n"
    "      ((lambda ignored (add x 1)) (neg -9223372036854775808))))";

std::string literal(int64_t value) {
  if (value == INT64_MIN) return "INT64_MIN";
  if (value < 0) return "-INT64_C(" + std::to_string(-value) + ")";
  return "INT64_C(" + std::to_string(value) + ")";
}

void run_properties(int argc, char** argv) {
  CHECK(argc == 1 || argc == 3);
  const auto program = take(trace::compile(source));
  const auto runtime = take(trace::lower_runtime(program));
  std::ofstream cases;
  if (argc == 3) {
    std::ofstream fixture(argv[1]);
    fixture << take(trace::emit_c99(program, "w6_fixture"));
    fixture.close();
    CHECK(fixture);
    cases.open(argv[2]);
    CHECK(cases);
    cases << "/* Seed 0xb98c2f4d592a10e3; oracle: MetaKrivine. */\n";
  }

  constexpr std::array<int64_t, 8> edges{
      INT64_MIN, INT64_MIN + 1, -2, -1, 0, 1, INT64_MAX - 1, INT64_MAX};
  std::mt19937_64 random(seed);
  for (size_t index = 0; index < edges.size() + 256; ++index) {
    const auto input = index < edges.size() ? edges[index] : std::bit_cast<int64_t>(uint64_t{random()});
    try {
      auto result = trace::run_runtime(runtime, std::array{trace::RuntimeValue::integer(input)});
      const auto closed = take(trace::compile("17\n(" + std::string(source.substr(3)) +
                                              " " + std::to_string(input) + ")"));
      auto direct = trace::evaluate(closed);
      if (input == INT64_MIN || input == INT64_MAX) {
        using limestone::Error;
        fails(result, Error::Code::InvalidArgument);
        fails(direct, Error::Code::InvalidArgument);
        const bool negative = input == INT64_MIN;
        const auto offset = source.find(negative ? "(neg x)" : "(add x 1)") + 1;
        const int line = negative ? 4 : 5;
        const auto column = offset - source.rfind('\n', offset);
        const auto message = "TraceML " + std::to_string(line) + ":" +
                             std::to_string(column) + ": integer overflow";
        if (result.error().message != message)
          throw std::runtime_error("expected " + message + ", got " + result.error().message);
        if (argc == 3)
          cases << "  {" << literal(input) << ", TRACEML_OVERFLOW, 0, " << offset
                << ", " << line << ", " << column << "},\n";
      } else {
        const auto expected = input < 0 ? -input : input + 1;
        const auto actual = take(std::move(result)).value.integer();
        CHECK(actual == expected);
        CHECK(take(std::move(direct)) == expected);
        if (argc == 3)
          cases << "  {" << literal(input) << ", TRACEML_OK, " << literal(*actual)
                << ", 0, 0, 0},\n";
      }
    } catch (const std::exception& error) {
      throw std::runtime_error("seed 0xb98c2f4d592a10e3, case " + std::to_string(index) +
                               ", input " + std::to_string(input) + ": " + error.what());
    }
  }
  if (argc == 3) {
    cases.close();
    CHECK(cases);
  }
}

} // namespace

int main(int argc, char** argv) {
  return test_main([&] { run_properties(argc, argv); });
}

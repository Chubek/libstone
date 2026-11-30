// CCAMR value and numeric semantics tests (task: Value and numeric semantics).
// Plain asserts, no framework: failures print and the process exits non-zero.
#include <ccamr/number.hpp>
#include <ccamr/value.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

int g_failures = 0;

void check(bool condition, const char* text, int line) {
    if (!condition) {
        std::printf("FAILED line %d: %s\n", line, text);
        ++g_failures;
    }
}
#define CHECK(cond) check((cond), #cond, __LINE__)

bool same(const std::string& a, const char* b) { return a == b; }

std::string text(const ccamr::Value& v) {
    std::string out;
    if (!ccamr::value_tostring(v, out)) out = "<object>";
    return out;
}

std::string numstr(std::int64_t v) { return ccamr::num2str(v); }
std::string numstr(double v) { return ccamr::num2str(v); }
std::string numstr(int v) { return ccamr::num2str(static_cast<std::int64_t>(v)); }

constexpr std::int64_t kMax = INT64_MAX;
constexpr std::int64_t kMin = INT64_MIN;

void test_integer_edges() {
    using namespace ccamr;
    // Wrapping two's-complement integer arithmetic.
    CHECK(wrap_neg(kMin) == kMin);
    CHECK(wrap_neg(0) == 0);
    CHECK(wrap_neg(7) == -7);
    CHECK(wrap_add(kMax, 1) == kMin);
    CHECK(wrap_sub(kMin, 1) == kMax);
    CHECK(wrap_mul(kMin, -1) == kMin);
    CHECK(wrap_mul(kMax, 2) == -2);
    CHECK(wrap_add(2, 3) == 5);
    CHECK(wrap_sub(2, 3) == -1);
    CHECK(wrap_mul(-3, 7) == -21);
    // Exact text of the extremes (no printf, INT64_MIN safe).
    CHECK(same(numstr(kMax), "9223372036854775807"));
    CHECK(same(numstr(kMin), "-9223372036854775808"));
    CHECK(same(numstr(0), "0"));
    CHECK(same(numstr(std::int64_t(-42)), "-42"));
    CHECK(same(numstr(wrap_add(kMax, 1)), "-9223372036854775808"));
}

void test_integer_float_boundary() {
    using namespace ccamr;
    // 2^63 as a float, and 2^53 + 1 (not representable as a double).
    const double two63 = std::ldexp(1.0, 63);
    CHECK(same(numstr(two63), "9.2233720368548e+18"));
    CHECK(compare_int_float(kMax, two63) == -1);   // kMax < 2^63
    CHECK(compare_int_float(kMin, -two63) == 0);   // -2^63 == kMin exactly
    const double round53 = 9007199254740992.0;     // 2^53
    const std::int64_t odd = 9007199254740993;     // 2^53 + 1, not a double
    CHECK(static_cast<double>(odd) == round53);    // int->double rounds
    CHECK(compare_int_float(odd, round53) == 1);   // ... but comparison does not
    CHECK(!raw_equal(Value(odd), Value(round53)));
    CHECK(raw_equal(Value(std::int64_t(9007199254740992)), Value(round53)));
    CHECK(compare_int_float(odd, 9007199254740994.0) == -1);
    CHECK(compare_int_float(0, -0.0) == 0);
    CHECK(compare_int_float(kMax, 9.2233720368547758e18) == -1);
    CHECK(compare_int_float(kMin, -9.2233720368547758e18) == 0);
    // NaN is unordered with every integer and never equal.
    CHECK(compare_int_float(0, std::nan("")) == 2);
    CHECK(!raw_equal(Value(0), Value(std::nan(""))));
    // Integer/float equality is subtype-exact and symmetric.
    CHECK(raw_equal(Value(3), Value(3.0)));
    CHECK(raw_equal(Value(3.0), Value(3)));
    CHECK(!raw_equal(Value(3), Value(3.5)));
    CHECK(raw_equal(Value(Value()), Value(Value())));
    CHECK(!raw_equal(Value(Value()), Value(false)));
    CHECK(!raw_equal(Value(std::int64_t(0)), Value(false)));
    CHECK(!raw_equal(Value(std::string("3")), Value(3)));
    CHECK(!raw_equal(Value(std::nan("")), Value(std::nan(""))));
    // -0.0 is a float zero that equals integer zero, and keeps its sign in text.
    const double neg_zero = -0.0;
    CHECK(std::signbit(neg_zero));
    CHECK(raw_equal(Value(neg_zero), Value(0)));
    CHECK(same(numstr(neg_zero), "-0.0"));
    CHECK(same(numstr(0.0), "0.0"));
    CHECK(!std::signbit(wrap_neg(0.0) + 0.0 + 0.0));
}

void test_float_formatting() {
    using namespace ccamr;
    CHECK(same(numstr(1.0 / 3.0), "0.33333333333333"));   // %.14g
    CHECK(same(numstr(0.1), "0.1"));
    CHECK(same(numstr(2.0), "2.0"));                      // ".0" rule
    CHECK(same(numstr(-3.0), "-3.0"));
    CHECK(same(numstr(1e15), "1e+15"));
    CHECK(same(numstr(1e-5), "1e-05"));
    CHECK(same(numstr(std::numeric_limits<double>::infinity()), "inf"));
    CHECK(same(numstr(-std::numeric_limits<double>::infinity()), "-inf"));
    CHECK(numstr(std::nan("")).find("nan") != std::string::npos);
    CHECK(same(numstr(4.9406564584124654e-324), "4.9406564584125e-324"));
    CHECK(numstr(std::nan("")) == numstr(std::nan("")));  // both spell nan
    // Hex float text is C "%a" compatible (Lua's string.format("%a")).
    CHECK(same(num2str_hex(1.0), "0x1p+0"));
    CHECK(same(num2str_hex(6.5), "0x1.ap+2"));
    CHECK(same(num2str_hex(0.5), "0x1p-1"));
    CHECK(same(num2str_hex(0.0), "0x0p+0"));
    CHECK(same(num2str_hex(-0.0), "-0x0p+0"));
    CHECK(same(num2str_hex(-6.5), "-0x1.ap+2"));
    CHECK(same(num2str_hex(std::numeric_limits<double>::infinity()), "inf"));
    // Hex float round trips through the parser.
    const double samples[] = {0.1, 1.0 / 3.0, 6.5, 1e300, 5e-324, 2.2250738585072014e-308,
                              -1234.5678, 1e-17};
    for (const double v : samples) {
        const ccamr::Number n = str2num(num2str_hex(v));
        CHECK(n.is_float());
        CHECK(n.real == v);
    }
}

void test_floor_div_mod() {
    using namespace ccamr;
    std::int64_t q = 0;
    // Lua sign matrix: // floors towards -inf, % takes the divisor's sign.
    CHECK(wrap_idiv(7, 2, q) && q == 3);
    CHECK(wrap_idiv(-7, 2, q) && q == -4);
    CHECK(wrap_idiv(7, -2, q) && q == -4);
    CHECK(wrap_idiv(-7, -2, q) && q == 3);
    CHECK(wrap_imod(7, 2, q) && q == 1);
    CHECK(wrap_imod(-7, 2, q) && q == 1);
    CHECK(wrap_imod(7, -2, q) && q == -1);
    CHECK(wrap_imod(-7, -2, q) && q == -1);
    CHECK(wrap_imod(6, 3, q) && q == 0);
    CHECK(wrap_idiv(kMin, -1, q) && q == kMin);   // wraps, no trap
    CHECK(wrap_imod(kMin, -1, q) && q == 0);
    CHECK(!wrap_idiv(1, 0, q));                    // divisor zero is an error
    CHECK(!wrap_imod(1, 0, q));
    // Value-level arithmetic picks integer ops when both operands are integers.
    CHECK(text(value_idiv(Value(-7), Value(2))) == "-4");
    CHECK(text(value_mod(Value(-7), Value(2))) == "1");
    CHECK(text(value_mod(Value(7), Value(-2))) == "-1");
    CHECK(value_idiv(Value(7), Value(2)).is_integer());
    // Mixed int/float uses float floor semantics.
    CHECK(same(text(value_idiv(Value(7), Value(2.0))), "3.0"));
    CHECK(same(text(value_idiv(Value(-7.0), Value(2))), "-4.0"));
    CHECK(same(text(value_mod(Value(7.0), Value(-2))), "-1.0"));
    CHECK(same(text(value_mod(Value(-7.0), Value(2))), "1.0"));
    CHECK(std::isinf(*value_idiv(Value(1), Value(0.0)).as_float()));
    CHECK(std::isnan(*value_mod(Value(1), Value(0.0)).as_float()));
    // Division by zero for the integer path throws, float does not.
    bool threw = false;
    try { (void)value_idiv(Value(1), Value(0)); } catch (const Error&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { (void)value_mod(Value(1), Value(0)); } catch (const Error&) { threw = true; }
    CHECK(threw);
    CHECK(std::isinf(*value_div(Value(1), Value(0.0)).as_float()));
}

void test_shifts_and_bitwise() {
    using namespace ccamr;
    // Logical shifts; counts outside [-63, 63] yield 0; negatives reverse.
    CHECK(wrap_shiftl(1, 62) == 0x4000000000000000LL);
    CHECK(wrap_shiftl(1, 63) == kMin);
    CHECK(wrap_shiftl(1, 64) == 0);
    CHECK(wrap_shiftl(1, 65) == 0);
    CHECK(wrap_shiftr(1, 64) == 0);
    CHECK(wrap_shiftl(1, -1) == 0);
    CHECK(wrap_shiftr(1, -1) == 2);
    CHECK(wrap_shiftl(-1, 1) == -2);
    CHECK(wrap_shiftr(-1, 1) == kMax);            // logical, not arithmetic
    CHECK(wrap_shiftr(kMin, 63) == 1);
    CHECK(wrap_shiftr(wrap_shiftl(1, 63), 63) == 1);
    CHECK(wrap_shiftr(1, -63) == kMin);           // becomes a left shift
    CHECK(wrap_shiftr(1, -64) == 0);
    CHECK(wrap_shiftl(1, 0) == 1);
    CHECK(wrap_band(3, 5) == 1);
    CHECK(wrap_bor(3, 5) == 7);
    CHECK(wrap_bxor(3, 5) == 6);
    CHECK(wrap_bnot(0) == -1);
    CHECK(wrap_bnot(-1) == 0);
    // Floats need an exact integer representation for bitwise operations.
    CHECK(text(arith(ArithOp::shl, Value(1.0), Value(2))) == "4");
    CHECK(text(arith(ArithOp::band, Value(-1.0), Value(0xFF))) == "255");
    bool threw = false;
    try { (void)arith(ArithOp::band, Value(1.5), Value(1)); } catch (const Error&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { (void)arith(ArithOp::band, Value(std::string("3")), Value(1)); } catch (const Error&) {
        threw = true;  // Lua 5.4 does not coerce strings for bitwise ops
    }
    CHECK(threw);
    threw = false;
    try { (void)arith(ArithOp::bnot, Value(2.5)); } catch (const Error&) { threw = true; }
    CHECK(threw);
}

void test_string_coercion() {
    using namespace ccamr;
    // Arithmetic coerces numeral strings, keeping the integer/float subtype.
    Value sum = value_add(Value(std::string("10")), Value(1));
    CHECK(sum.is_integer() && *sum.as_integer() == 11);
    Value hex = value_add(Value(std::string("0x10")), Value(0));
    CHECK(hex.is_integer() && *hex.as_integer() == 16);
    Value exp = value_mul(Value(std::string("1e1")), Value(1));
    CHECK(exp.is_float() && *exp.as_float() == 10.0);
    Value neg = arith(ArithOp::unm, Value(std::string("2.5")));
    CHECK(neg.is_float() && *neg.as_float() == -2.5);
    // Failures are explicit, never silent.
    bool threw = false;
    try { (void)value_add(Value(std::string("x")), Value(1)); } catch (const Error&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { (void)value_add(Value(std::string(" ") ), Value(1)); } catch (const Error&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { (void)value_add(Value(), Value(1)); } catch (const Error&) { threw = true; }
    CHECK(threw);
    // tointeger/tonumber accept strings only through Lua's numeral grammar.
    std::int64_t iv = 0;
    double dv = 0.0;
    CHECK(tointeger(Value(std::string("0x10")), iv) && iv == 16);
    CHECK(tointeger(Value(std::string("1e1")), iv) && iv == 10);  // 10.0 is integral
    CHECK(tointeger(Value(10.0), iv) && iv == 10);
    CHECK(!tointeger(Value(10.5), iv));
    CHECK(!tointeger(Value(1e300), iv));
    CHECK(!tointeger(Value(std::string("junk")), iv));
    CHECK(tonumber(Value(std::string("1e1")), dv) && dv == 10.0);
    CHECK(tonumber(Value(3), dv) && dv == 3.0);
    CHECK(!tonumber(Value(true), dv));
    CHECK(!tonumber(Value(), dv));
    // Value type naming and truthiness.
    CHECK(std::strcmp(Value().type(), "nil") == 0);
    CHECK(std::strcmp(Value(true).type(), "boolean") == 0);
    CHECK(std::strcmp(Value(1).type(), "number") == 0);
    CHECK(std::strcmp(Value(1.5).type(), "number") == 0);
    CHECK(std::strcmp(Value(std::string("s")).type(), "string") == 0);
    CHECK(std::strcmp(math_type(Value(1)), "integer") == 0);
    CHECK(std::strcmp(math_type(Value(1.0)), "float") == 0);
    CHECK(math_type(Value(std::string("1"))) == nullptr);
    CHECK(!Value().truthy() && !Value(false).truthy());
    CHECK(Value(0).truthy() && Value(std::string("")).truthy() && Value(true).truthy());
    CHECK(is_nil(Value()) && !is_nil(Value(0)));
    // Concatenation uses Lua's number formatting.
    CHECK(text(value_concat(Value(10), Value(std::string("")))) == "10");
    CHECK(text(value_concat(Value(1.5), Value(std::string("")))) == "1.5");
    CHECK(text(value_concat(Value(1.0), Value(std::string("x")))) == "1.0x");
    CHECK(text(value_concat(Value(std::string("a")), Value(2.5))) == "a2.5");
    threw = false;
    try { (void)value_concat(Value(), Value(1)); } catch (const Error&) { threw = true; }
    CHECK(threw);
}

void test_literal_parsing() {
    using namespace ccamr;
    // Integers stay integers; decimal overflow becomes a float; hex wraps.
    CHECK(str2num("0").is_integer());
    CHECK(str2num("9223372036854775807").integer == kMax);
    CHECK(str2num("-9223372036854775808").integer == kMin);
    CHECK(str2num("9223372036854775808").is_float());
    CHECK(str2num("9223372036854775808").real == 9223372036854775808.0);
    CHECK(str2num("0xFFFFFFFFFFFFFFFF").integer == -1);
    CHECK(str2num("0x10000000000000000").integer == 0);
    CHECK(str2num("-0xFFFFFFFFFFFFFFFF").integer == 1);
    CHECK(str2num("0x7fffffffffffffff").integer == kMax);
    CHECK(str2num("0x8000000000000000").integer == kMin);
    CHECK(str2num("0xffffffffffffffff").integer == -1);
    CHECK(str2num("1e400").real == std::numeric_limits<double>::infinity());
    CHECK(str2num("0x1p4").real == 16.0);
    CHECK(str2num("123").integer == 123);
    CHECK(str2num(" 12 ").integer == 12);
    CHECK(str2num("\t-7\n").integer == -7);
    CHECK(str2num("+7").integer == 7);
    CHECK(str2num("  -0  ").integer == 0);
    // Floats.
    CHECK(str2num("1e2").real == 100.0);
    CHECK(str2num(".5").real == 0.5);
    CHECK(str2num("5.").real == 5.0);
    CHECK(str2num("1.e2").real == 100.0);
    CHECK(str2num("0x.8p1").real == 1.0);
    CHECK(str2num("0x1P-2").real == 0.25);
    CHECK(str2num("0x1.8").real == 1.5);
    CHECK(str2num("1e999").real == std::numeric_limits<double>::infinity());
    CHECK(str2num("-1e999").real == -std::numeric_limits<double>::infinity());
    CHECK(str2num("1e-999").real == 0.0 && std::signbit(str2num("1e-999").real) == false);
    CHECK(str2num("0x1p1024").real == std::numeric_limits<double>::infinity());
    CHECK(str2num("0x1p-1074").real == 4.9406564584124654e-324);
    // Malformed numerals are rejected, never silently truncated.
    const char* bad[] = {"", " ", "1e", "1e+", "0x", "0xg", "1 2", "inf", "nan",
                        "--1", "+-1", "1..2", "0x1p", "0x1p+", ".", "-", "1x",
                        "0x1.2.3", "1.2.3", "0b101"};
    for (const char* s : bad) CHECK(str2num(s).is_none());
    // Integer-only parsing should not accept floats.
    std::int64_t iv = 0;
    CHECK(!str2int("1e2", iv));
    CHECK(!str2int("1.0", iv));
    CHECK(str2int("0x10", iv) && iv == 16);
    // tonumber(s, base) integer digits, wrapping like Lua.
    CHECK(str2int_base("10", 2, iv) && iv == 2);
    CHECK(str2int_base("ff", 16, iv) && iv == 255);
    CHECK(str2int_base("zz", 36, iv) && iv == 1295);
    CHECK(str2int_base("-ff", 16, iv) && iv == -255);
    CHECK(!str2int_base("8", 8, iv));
    CHECK(!str2int_base("2", 2, iv));
    CHECK(!str2int_base("1e1", 10, iv));
    CHECK(!str2int_base("0x10", 10, iv));
    CHECK(!str2int_base("1", 1, iv));
    CHECK(!str2int_base("1", 37, iv));
    CHECK(!str2int_base(" 1 x", 10, iv));
    CHECK(str2int_base(" 1 ", 10, iv) && iv == 1);
}

void test_ordering() {
    using namespace ccamr;
    CHECK(value_less(Value(1), Value(2)));
    CHECK(!value_less(Value(2), Value(1)));
    CHECK(!value_less(Value(std::nan("")), Value(1)));
    CHECK(!value_less(Value(1), Value(std::nan(""))));
    CHECK(!value_less_equal(Value(std::nan("")), Value(1)));
    CHECK(value_less_equal(Value(3), Value(3.0)));
    CHECK(value_less(Value(9007199254740993LL), Value(9007199254740994.0)));
    CHECK(!value_less(Value(9007199254740993LL), Value(9007199254740992.0)));
    CHECK(value_less(Value(std::string("abc")), Value(std::string("abd"))));
    CHECK(value_less_equal(Value(std::string("a")), Value(std::string("a"))));
    bool threw = false;
    try { (void)value_less(Value(1), Value(std::string("2"))); } catch (const Error&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { (void)value_less(Value(), Value()); } catch (const Error&) { threw = true; }
    CHECK(threw);
    // Integer exponentiation is always a float, like Lua's `^`.
    CHECK(value_pow(Value(2), Value(2)).is_float());
    CHECK(same(text(value_pow(Value(2), Value(2))), "4.0"));
    CHECK(same(text(value_pow(Value(2), Value(-1))), "0.5"));
    CHECK(same(text(value_pow(Value(2), Value(63))), "9.2233720368548e+18"));
    // Float division always produces a float, even for exact integers.
    CHECK(value_div(Value(4), Value(2)).is_float());
    CHECK(same(text(value_div(Value(4), Value(2))), "2.0"));
    CHECK(same(text(arith(ArithOp::unm, Value(kMin))), "-9223372036854775808"));
    CHECK(same(text(value_add(Value(kMax), Value(1))), "-9223372036854775808"));
    CHECK(same(text(value_mul(Value(kMax), Value(2))), "-2"));
}

}  // namespace

int main() {
    test_integer_edges();
    test_integer_float_boundary();
    test_float_formatting();
    test_floor_div_mod();
    test_shifts_and_bitwise();
    test_string_coercion();
    test_literal_parsing();
    test_ordering();
    if (g_failures != 0) {
        std::printf("%d value test(s) failed\n", g_failures);
        return 1;
    }
    std::printf("value tests passed\n");
    return 0;
}

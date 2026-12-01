// Standard-library tests: Lua 5.4 reference values produced by lua5.4.9 for the
// same expressions, plus seam-backed table tests, pack/unpack round trips and
// explicit error/unsupported checks.
#include "ccamr/stdlib.hpp"

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ccamr {
/// The object model does not exist yet; the test supplies the minimal table
/// kind the `__ccamr.table.*` seam needs, so table algorithms are exercised
/// without duplicating production layout in the library.
struct Object {
    std::vector<std::pair<Value, Value>> entries;
};
}  // namespace ccamr

using namespace ccamr;

static int failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static std::string text(const Value& v) {
    std::string s;
    if (value_tostring(v, s)) return s;
    return std::string("<") + v.type() + ">";
}

static Value call1(State& st, const char* name, std::vector<Value> args) {
    auto r = stdlib::call(st, name, std::span<const Value>(args.data(), args.size()));
    CHECK(!r.empty());
    return r.empty() ? Value() : r[0];
}

static void call_void(State& st, const char* name, std::vector<Value> args) {
    stdlib::call(st, name, std::span<const Value>(args.data(), args.size()));
}

static std::string call_text(State& st, const char* name, std::vector<Value> args) {
    return text(call1(st, name, std::move(args)));
}

static std::string call_join(State& st, const char* name, std::vector<Value> args,
                             const char* sep = ",") {
    auto r = stdlib::call(st, name, std::span<const Value>(args.data(), args.size()));
    std::string out;
    for (std::size_t i = 0; i < r.size(); ++i) {
        if (i) out += sep;
        out += text(r[i]);
    }
    return out;
}

template <class F>
static std::string error_text(F&& f) {
    try {
        f();
    } catch (const Error& e) {
        return e.what();
    }
    return "<no error>";
}

// --- reference table seam --------------------------------------------------
static std::vector<std::unique_ptr<Object>>& tables() {
    static std::vector<std::unique_ptr<Object>> pool;
    return pool;
}
static std::string prefix;  // captured print sink output

static Object* table_of(const Value& v) {
    Object* o = v.as_object();
    if (o == nullptr) throw Error({}, "seam: not a table");
    return o;
}
static Value tnew(State&, std::span<const Value>, Span) {
    tables().push_back(std::unique_ptr<Object>(new Object()));
    return Value(tables().back().get());
}
static Value tget(State&, std::span<const Value> args, Span) {
    Object* t = table_of(args[0]);
    for (const auto& e : t->entries)
        if (raw_equal(e.first, args[1])) return e.second;
    return Value();
}
static Value tset(State&, std::span<const Value> args, Span) {
    Object* t = table_of(args[0]);
    for (auto& e : t->entries) {
        if (raw_equal(e.first, args[1])) {
            if (args[2].is_nil()) {
                e = t->entries.back();
                t->entries.pop_back();
            } else {
                e.second = args[2];
            }
            return args[2];
        }
    }
    if (!args[2].is_nil()) t->entries.emplace_back(args[1], args[2]);
    return args[2];
}
static Value tlen(State&, std::span<const Value> args, Span) {
    Object* t = table_of(args[0]);
    std::int64_t n = 0;
    for (;;) {
        bool found = false;
        for (const auto& e : t->entries)
            if (e.first.is_integer() && *e.first.as_integer() == n + 1) found = true;
        if (!found) break;
        ++n;
    }
    return Value(n);
}
static Value tnext(State&, std::span<const Value> args, Span) {
    Object* t = table_of(args[0]);
    const bool start = args[1].is_nil();
    bool take_next = start;
    for (const auto& e : t->entries) {
        if (take_next) return e.first;
        if (raw_equal(e.first, args[1])) take_next = true;
    }
    return Value();
}
static Value write_sink(State&, std::span<const Value> args, Span) {
    const std::string* s = args[0].as_string();
    if (s != nullptr) prefix += *s;
    return Value();
}

static void open_seams(State& st) {
    st.register_function("__ccamr.table.new", &tnew);
    st.register_function("__ccamr.table.get", &tget);
    st.register_function("__ccamr.table.set", &tset);
    st.register_function("__ccamr.table.len", &tlen);
    st.register_function("__ccamr.table.next", &tnext);
    st.register_function("__ccamr.host.write", &write_sink);
}

static Value make_table(State& st) {
    const NativeFn* fn = st.find_function("__ccamr.table.new");
    if (fn == nullptr) throw Error({}, "missing table seam");
    return (*fn)(st, std::span<const Value>(), {});
}

int main() {
    State st;
    // One entry per registered library name (base, math, string, utf8 and
    // table); the exact count catches accidental additions and removals.
    CHECK(stdlib::register_library(st) == 70);
    open_seams(st);
    const Span where{};

    // --- registry and compatibility shim ---------------------------------
    CHECK(st.find_function("math.abs") != nullptr);
    CHECK(st.find_function("string.gsub") != nullptr);
    CHECK(text(st.find_value("math.pi") != nullptr ? *st.find_value("math.pi") : Value()) ==
          "3.1415926535898");
    CHECK(text(st.find_value("math.maxinteger") ? *st.find_value("math.maxinteger") : Value()) ==
          "9223372036854775807");
    CHECK(std::string(text(stdlib::invoke("type", {Value(1.5)}))) == "number");
    CHECK(text(stdlib::invoke("math.abs", {Value(-3)})) == "3");
    // NativeFn adapter returns the first result; call() keeps the list.
    const NativeFn* find = st.find_function("string.find");
    const std::vector<Value> find_args{Value("hello world"), Value("(o)(r?l?)")};
    const Value first = (*find)(st, std::span<const Value>(find_args.data(), find_args.size()), where);
    CHECK(text(first) == "5");

    // --- base -------------------------------------------------------------
    CHECK(error_text([&] { call1(st, "type", {}); }) == "bad argument #1 to 'type' (value expected)");
    CHECK(call_text(st, "tostring", {Value(1.0)}) == "1.0");
    CHECK(call_text(st, "tostring", {Value(true)}) == "true");
    CHECK(call_text(st, "tonumber", {Value("0x10")}) == "16");
    CHECK(call_text(st, "tonumber", {Value("  1e2  ")}) == "100.0");
    CHECK(call_text(st, "tonumber", {Value("ff"), Value(16)}) == "255");
    CHECK(call_text(st, "tonumber", {Value("z"), Value(10)}) == "nil");
    CHECK(error_text([&] { call1(st, "tonumber", {Value("12"), Value(37)}); }) ==
          "bad argument #2 to 'tonumber' (base out of range)");
    CHECK(call_join(st, "assert", {Value(1), Value(2), Value(3)}) == "1,2,3");
    CHECK(error_text([&] { call1(st, "assert", {Value(false)}); }) == "assertion failed!");
    CHECK(error_text([&] { call1(st, "assert", {Value(), Value("boom")}); }) == "boom");
    CHECK(call_text(st, "select", {Value("#"), Value(1), Value(2)}) == "2");
    CHECK(call_join(st, "select", {Value(-2), Value(1), Value(2), Value(3)}) == "2,3");
    CHECK(call_join(st, "select", {Value(2), Value(1), Value(2), Value(3)}) == "2,3");
    CHECK(error_text([&] { call1(st, "select", {Value(0), Value(1)}); }) ==
          "bad argument #1 to 'select' (index out of range)");
    CHECK(call_text(st, "rawequal", {Value(1), Value(1.0)}) == "true");
    CHECK(call_text(st, "rawequal", {Value("a"), Value("a")}) == "true");
    CHECK(call_text(st, "rawlen", {Value("abcd")}) == "4");
    CHECK(error_text([&] { call1(st, "error", {Value("custom")}); }) == "custom");
    prefix.clear();
    {
        const std::vector<Value> pargs{Value("a"), Value(1), Value()};
        CHECK(stdlib::call(st, "print", std::span<const Value>(pargs.data(), pargs.size())).empty());
        CHECK(prefix == "a\t1\tnil\n");
    }
    CHECK(error_text([&] { call1(st, "pairs", {Value()}); }).find("closure") !=
          std::string::npos);
    CHECK(error_text([&] { call1(st, "load", {Value("return 1")}); }).find("chunk compiler") !=
          std::string::npos);

    // --- math -------------------------------------------------------------
    CHECK(call_text(st, "math.abs", {Value(-3)}) == "3");
    CHECK(call_text(st, "math.abs", {Value(std::numeric_limits<std::int64_t>::min())}) ==
          "-9223372036854775808");
    CHECK(call_text(st, "math.floor", {Value(-3.5)}) == "-4");
    CHECK(call_text(st, "math.ceil", {Value(-3.5)}) == "-3");
    CHECK(call_text(st, "math.floor", {Value(7)}) == "7");
    CHECK(call_text(st, "math.fmod", {Value(7), Value(3)}) == "1");
    CHECK(call_text(st, "math.fmod", {Value(-7), Value(3)}) == "-1");
    CHECK(call_text(st, "math.fmod", {Value(7.5), Value(2)}) == "1.5");
    CHECK(call_text(st, "math.modf", {Value(-3)}) == "-3");
    CHECK(call_join(st, "math.modf", {Value(3.7)}) == "3,0.7");
    CHECK(call_join(st, "math.modf", {Value(-3)}) == "-3,0.0");
    CHECK(call_text(st, "math.max", {Value(1), Value(2.5), Value(2)}) == "2.5");
    CHECK(call_text(st, "math.min", {Value(1), Value(2.5), Value(2)}) == "1");
    CHECK(call_text(st, "math.type", {Value(1)}) == "integer");
    CHECK(call_text(st, "math.type", {Value(1.0)}) == "float");
    CHECK(call_text(st, "math.tointeger", {Value(3.0)}) == "3");
    CHECK(call_text(st, "math.tointeger", {Value(3.5)}) == "nil");
    CHECK(call_text(st, "math.ult", {Value(1), Value(-1)}) == "true");
    CHECK(call_text(st, "math.ult", {Value(-1), Value(1)}) == "false");
    CHECK(call_text(st, "math.log", {Value(8), Value(2)}) == "3.0");
    CHECK(call_text(st, "math.log", {Value(1000), Value(10)}) == "3.0");
    CHECK(text(st.find_value("math.huge") ? *st.find_value("math.huge") : Value()) == "inf");
    CHECK(text(st.find_value("math.mininteger") ? *st.find_value("math.mininteger") : Value()) ==
          "-9223372036854775808");
    CHECK(error_text([&] { call1(st, "math.abs", {Value("x")}); }) ==
          "bad argument #1 to 'abs' (number expected, got string)");
    CHECK(error_text([&] { call1(st, "math.fmod", {Value(1), Value(0)}); }) ==
          "bad argument #2 to 'fmod' (zero)");

    // random determinism matches lua5.4.9's xoshiro256** exactly
    call1(st, "math.randomseed", {Value(42)});
    CHECK(call_text(st, "string.format", {Value("%.17g"), call1(st, "math.random", {})}) ==
          "0.93081217803956817");
    CHECK(call_text(st, "string.format", {Value("%.17g"), call1(st, "math.random", {})}) ==
          "0.45178389935924312");
    CHECK(call_text(st, "string.format", {Value("%.17g"), call1(st, "math.random", {})}) ==
          "0.54688311243421495");
    CHECK(call_text(st, "string.format", {Value("%.17g"), call1(st, "math.random", {})}) ==
          "0.79358935263827257");
    CHECK(call_text(st, "math.random", {Value(100)}) == "54");
    CHECK(call_text(st, "math.random", {Value(100)}) == "64");
    CHECK(call_text(st, "math.random", {Value(100)}) == "7");
    CHECK(call_text(st, "math.random", {Value(5), Value(10)}) == "6");
    CHECK(call_text(st, "math.random", {Value(0)}) == "5064682594356155544");
    call1(st, "math.randomseed", {Value(1), Value(2)});
    CHECK(call_text(st, "string.format", {Value("%.17g"), call1(st, "math.random", {})}) ==
          "0.44949358084855551");
    CHECK(error_text([&] { call1(st, "math.random", {Value(5), Value(1)}); }) ==
          "bad argument #2 to 'random' (interval is empty)");

    // --- string.format ----------------------------------------------------
    CHECK(call_text(st, "string.format", {Value("%5.2f|%-6s|%+d|%#x|%#o|%c|%d"), Value(3.14159),
                                         Value("ab"), Value(5), Value(255), Value(8), Value(65),
                                         Value(-0)}) ==
          " 3.14|ab    |+5|0xff|010|A|0");
    CHECK(call_text(st, "string.format", {Value("%e %E %g %G"), Value(1234.5), Value(1234.5),
                                          Value(0.0001), Value(1e20)}) ==
          "1.234500e+03 1.234500E+03 0.0001 1E+20");
    CHECK(call_text(st, "string.format", {Value("%a"), Value(1.0)}) == "0x1p+0");
    CHECK(call_text(st, "string.format", {Value("%A"), Value(255.5)}) == "0X1.FFP+7");
    CHECK(call_text(st, "string.format", {Value("%.3a"), Value(1.0 / 3.0)}) == "0x1.555p-2");
    CHECK(call_text(st, "string.format", {Value("%q"), Value(0.1)}) == "0x1.999999999999ap-4");
    CHECK(call_text(st, "string.format", {Value("%q"), Value(-0.0)}) == "-0x0p+0");
    CHECK(call_text(st, "string.format", {Value("%q"), Value(1.0 / 0.0)}) == "1e9999");
    CHECK(call_text(st, "string.format", {Value("%q"), Value(std::numeric_limits<std::int64_t>::min())}) ==
          "0x8000000000000000");
    CHECK(call_text(st, "string.format", {Value("%q"), Value(std::string("a\0b\1c\"d\\e\nf\rg", 13))}) ==
          std::string("\"a\\0b\\1c\\\"d\\\\e\\\nf\\13g\""));
    CHECK(call_text(st, "string.format", {Value("%s %s %s %s"), Value(12), Value(), Value(true),
                                          Value("x")}) == "12 nil true x");
    CHECK(call_text(st, "string.format", {Value("%%|%08.3f|%-8x|% 5d"), Value(3.14159),
                                          Value(255), Value(42)}) == "%|0003.142|ff      |   42");
    CHECK(error_text([&] { call1(st, "string.format", {Value("%y"), Value(1)}); }) ==
          "invalid conversion '%y' to 'format'");
    CHECK(error_text([&] { call1(st, "string.format", {Value("%100d"), Value(1)}); }) ==
          "invalid conversion specification: '%100d'");
    CHECK(error_text([&] { call1(st, "string.format", {Value("%d")}); }) ==
          "bad argument #2 to 'format' (no value)");
    CHECK(error_text([&] { call1(st, "string.format", {Value("%5q"), Value("x")}); }) ==
          "specifier '%q' cannot have modifiers");

    // --- patterns ---------------------------------------------------------
    CHECK(call_join(st, "string.find", {Value("hello world"), Value("(o)(r?l?)")}) == "5,5,o,");
    CHECK(call_join(st, "string.find", {Value("hello world"), Value("o"), Value(6)}) == "8,8");
    CHECK(call_join(st, "string.match", {Value("key=value"), Value("(%w+)=(%w+)")}) == "key,value");
    CHECK(call_text(st, "string.match", {Value("  trim  "), Value("^%s*(.-)%s*$")}) == "trim");
    CHECK(call_text(st, "string.match", {Value("(abc)"), Value("%b()")}) == "(abc)");
    CHECK(call_join(st, "string.find", {Value("THE (quick) fox"), Value("%f[%a]%a+")}) == "1,3");
    CHECK(call_join(st, "string.gsub", {Value("hello world"), Value("o"), Value("0")}) ==
          "hell0 w0rld,2");
    CHECK(call_join(st, "string.gsub", {Value("abc"), Value("(a)(b)"), Value("%2%1")}) == "bac,1");
    CHECK(call_join(st, "string.gsub", {Value("hello"), Value("l*"), Value("-")}) == "-h-e-o-,4");
    CHECK(call_join(st, "string.gsub", {Value("abc"), Value(""), Value(".")}) == ".a.b.c.,4");
    CHECK(call_join(st, "string.find", {Value("abc"), Value("b"), Value(1), Value(true)}) == "2,2");
    CHECK(call_join(st, "string.match", {Value("abc"), Value("()b()")}) == "2,3");
    CHECK(call_join(st, "string.find", {Value("a.b"), Value("."), Value(1), Value(true)}) == "2,2");
    CHECK(call_join(st, "string.gsub", {Value("abc"), Value("((a)(b))"), Value("%3%2%1")}) ==
          "baabc,1");
    // table replacement
    {
        Value map = make_table(st);
        call1(st, "rawset", {map, Value("o"), Value("0")});
        CHECK(call_join(st, "string.gsub", {Value("foo"), Value("o"), map}) == "f00,2");
    }
    CHECK(error_text([&] { call1(st, "string.find", {Value("a"), Value("%b(")}); }).find(
              "malformed pattern") != std::string::npos);
    CHECK(error_text([&] { call1(st, "string.find", {Value("a"), Value("(.")}); }).find(
              "unfinished capture") != std::string::npos);
    CHECK(error_text([&] { call1(st, "string.gsub", {Value("a"), Value("(."), Value("%1")}); }).find(
              "unfinished capture") != std::string::npos);
    CHECK(error_text([&] { call1(st, "string.gsub", {Value("a"), Value("(."), make_table(st)}); }).find(
              "unfinished capture") != std::string::npos);
    CHECK(call_join(st, "string.gsub", {Value("a"), Value("(."), Value("%0!")}) == "a!,1");
    CHECK(error_text([&] { call1(st, "string.gsub", {Value("a"), Value("a"), Value("%2")}); }).find(
              "invalid capture index") != std::string::npos);
    CHECK(call_text(st, "string.rep", {Value("ab"), Value(2), Value("-")}) == "ab-ab");
    CHECK(call_text(st, "string.sub", {Value("hello"), Value(2), Value(-2)}) == "ell");
    CHECK(call_join(st, "string.byte", {Value("AZ"), Value(1), Value(2)}) == "65,90");
    CHECK(call_text(st, "string.char", {Value(72), Value(105)}) == "Hi");
    CHECK(call_text(st, "string.reverse", {Value("abc")}) == "cba");
    CHECK(call_text(st, "string.upper", {Value("aB")}) == "AB");
    CHECK(call_text(st, "string.len", {Value("héllo")}) == "6");

    // --- pack/unpack ------------------------------------------------------
    CHECK(call_text(st, "string.packsize", {Value("!8i4i8")}) == "16");
    CHECK(call_text(st, "string.packsize", {Value("!4i1i2i4")}) == "8");
    CHECK(call_text(st, "string.packsize", {Value("!8c3i8")}) == "16");
    CHECK(call_text(st, "string.packsize", {Value("!2i8")}) == "8");
    CHECK(call_text(st, "string.packsize", {Value("!9i4")}) == "4");
    CHECK(call_text(st, "string.packsize", {Value("bhi4jTdl")}) == "39");
    CHECK(call_text(st, "string.packsize", {Value("!8i8b")}) == "9");
    CHECK(error_text([&] { call1(st, "string.packsize", {Value("s")}); }) ==
          "bad argument #1 to 'packsize' (variable-length format)");
    CHECK(error_text([&] { call1(st, "string.packsize", {Value("!3i4")}); }) ==
          "format asks for alignment not power of 2");
    CHECK(error_text([&] { call1(st, "string.packsize", {Value("i17")}); }) ==
          "integral size (17) out of limits [1,16]");
    CHECK(call_text(st, "string.packsize", {Value("!xXi16")}) == "8");
    CHECK(error_text([&] {
              std::string fmt;
              for (int i = 0; i < 8; ++i) fmt += "c268435456";
              call1(st, "string.packsize", {Value(fmt)});
          }).find("too large") != std::string::npos);
    CHECK(error_text([&] {
              call1(st, "string.packsize", {Value("c1" + std::string(40, '0'))});
          }).find("invalid format") != std::string::npos);
    CHECK(call_join(st, "string.unpack", {Value("c1"), Value("ab"), Value(0)}) == "a,2");
    CHECK(call_text(st, "string.pack", {Value("<i4"), Value(-2)}) == std::string("\xfe\xff\xff\xff", 4));
    CHECK(call_text(st, "string.pack", {Value(">i4"), Value(-2)}) == std::string("\xff\xff\xff\xfe", 4));
    CHECK(call_text(st, "string.pack", {Value("s1s1"), Value("hi"), Value("X")}) ==
          std::string("\x02hi\x01X", 5));
    CHECK(call_text(st, "string.pack", {Value("z"), Value("ab")}) == std::string("ab\0", 3));
    CHECK(call_text(st, "string.pack", {Value("f"), Value(1.5)}) == std::string("\0\0\xc0?", 4));
    CHECK(error_text([&] { call1(st, "string.pack", {Value("b"), Value(128)}); }) ==
          "bad argument #2 to 'pack' (integer overflow)");
    CHECK(error_text([&] { call1(st, "string.pack", {Value("B"), Value(-1)}); }) ==
          "bad argument #2 to 'pack' (unsigned overflow)");
    CHECK(error_text([&] { call1(st, "string.pack", {Value("z"), Value(std::string("a\0b", 3))}); }) ==
          "bad argument #2 to 'pack' (string contains zeros)");
    CHECK(error_text([&] { call1(st, "string.pack", {Value("c2"), Value("abc")}); }) ==
          "bad argument #2 to 'pack' (string longer than given size)");
    CHECK(error_text([&] { call1(st, "string.pack", {Value("s1"), Value(std::string(256, 'a'))}); }) ==
          "bad argument #2 to 'pack' (string length does not fit in given size)");
    CHECK(call_join(st, "string.unpack", {Value("i4i4"), call1(st, "string.pack",
                                                              {Value("!8i4i4"), Value(7), Value(9)})}) ==
          "7,9,9");
    CHECK(call_join(st, "string.unpack", {Value("s1s1"), Value(std::string("\x02hi\x01X", 5))}) ==
          "hi,X,6");
    CHECK(call_join(st, "string.unpack", {Value("z"), Value(std::string("abc\0def", 7))}, "|") ==
          "abc|5");
    CHECK(call_join(st, "string.unpack", {Value("c3"), Value("abcdef")}, "|") == "abc|4");
    CHECK(call_join(st, "string.unpack", {Value("i16"), Value(std::string(16, '\xff'))}, "|") ==
          "-1|17");
    CHECK(error_text([&] { call1(st, "string.unpack", {Value("i4"), Value("abc")}); }) ==
          "bad argument #2 to 'unpack' (data string too short)");
    // round trips at every alignment and both endiannesses
    for (const char* order : {"<", ">", "="}) {
        for (int align = 1; align <= 8; align *= 2) {
            const std::string fmt = std::string("!") + std::to_string(align) + order +
                                    "i1i2i4i8jfdz";
            const std::vector<Value> values{Value(-1), Value(-300), Value(-70000),
                                            Value(std::int64_t(-5000000000LL)), Value(123456789),
                                            Value(1.25), Value(2.5), Value("str")};
            const Value packed = call1(st, "string.pack", [&] {
                std::vector<Value> a{Value(fmt)};
                a.insert(a.end(), values.begin(), values.end());
                return a;
            }());
            CHECK(packed.is_string());
            const std::int64_t size = std::stoll(call_text(st, "string.packsize", [&] {
                std::string f = fmt;
                f.erase(f.find('z'), 1);  // packsize rejects variable-length 'z'
                return std::vector<Value>{Value(f)};
            }()));
            CHECK(size > 0);
            std::vector<Value> uargs{Value(fmt), packed};
            auto results = stdlib::call(st, "string.unpack",
                                        std::span<const Value>(uargs.data(), uargs.size()));
            CHECK(results.size() == values.size() + 1);
            for (std::size_t i = 0; i < values.size() && i + 1 < results.size(); ++i) {
                if (values[i].is_number() && values[i].is_float())
                    CHECK(raw_equal(results[i], values[i]));
                else
                    CHECK(raw_equal(results[i], values[i]));
            }
        }
    }

    // --- utf8 -------------------------------------------------------------
    CHECK(call_text(st, "utf8.len", {Value("héllo")}) == "5");
    CHECK(call_join(st, "utf8.codepoint", {Value("héllo"), Value(1), Value(-1)}) ==
          "104,233,108,108,111");
    CHECK(call_text(st, "utf8.offset", {Value("héllo"), Value(3)}) == "4");
    CHECK(call_text(st, "utf8.offset", {Value("héllo"), Value(-1)}) == "6");
    CHECK(call_text(st, "utf8.char", {Value(72), Value(233), Value(0x20AC)}) == "Hé€");
    CHECK(call_join(st, "utf8.len", {Value("\xff")}) == "nil,1");
    CHECK(call_join(st, "utf8.len", {Value("\xff"), Value(1), Value(-1), Value(true)}) == "nil,1");
    CHECK(call_join(st, "utf8.codepoint", {Value("\xf4\x90\x80\x80"), Value(1), Value(-1),
                                           Value(true)}) == "1114112");
    CHECK(error_text([&] { call1(st, "utf8.codepoint", {Value("\xff")}); }) == "invalid UTF-8 code");
    CHECK(std::string(text(st.find_value("utf8.charpattern")
                               ? *st.find_value("utf8.charpattern")
                               : Value())) ==
          std::string("[\0-\x7F\xC2-\xFD][\x80-\xBF]*", 14));

    // --- table ------------------------------------------------------------
    {
        Value t = make_table(st);
        for (int i = 1; i <= 3; ++i) call1(st, "rawset", {t, Value(i), Value(i * 10)});
        CHECK(call_text(st, "rawlen", {t}) == "3");
        CHECK(call_text(st, "table.concat", {t, Value("-")}) == "10-20-30");
        call_void(st, "table.insert", {t, Value(2), Value(15)});
        CHECK(call_text(st, "table.concat", {t, Value(",")}) == "10,15,20,30");
        CHECK(call_text(st, "table.remove", {t, Value(2)}) == "15");
        CHECK(call_text(st, "table.concat", {t, Value(",")}) == "10,20,30");
        CHECK(call_text(st, "rawlen", {t}) == "3");
        CHECK(call_join(st, "table.unpack", {t}) == "10,20,30");
        CHECK(call_text(st, "rawget", {t, Value(2)}) == "20");
        CHECK(call_text(st, "rawequal", {t, t}) == "true");
        CHECK(call_join(st, "next", {t, Value(1)}) == "2,20");
        CHECK(text(call1(st, "next", {t, Value(3)})) == "nil");
        // move with overlap and cross-table
        Value src = make_table(st);
        for (int i = 1; i <= 5; ++i) call1(st, "rawset", {src, Value(i), Value(i)});
        call1(st, "table.move", {src, Value(1), Value(3), Value(2)});
        CHECK(call_text(st, "table.concat", {src, Value(",")}) == "1,1,2,3,5");
        Value dst = make_table(st);
        call1(st, "table.move", {src, Value(1), Value(2), Value(1), dst});
        CHECK(call_text(st, "table.concat", {dst, Value(",")}) == "1,1");
        // pack records n, including nils
        Value packed = call1(st, "table.pack", {Value(1), Value(), Value(3)});
        CHECK(call_text(st, "rawget", {packed, Value("n")}) == "3");
        CHECK(call_join(st, "table.unpack", {packed, Value(1), Value(3)}) == "1,nil,3");
        // sort (no comparator) and comparator refusal
        Value unsorted = make_table(st);
        for (int i = 0; i < 4; ++i)
            call1(st, "rawset", {unsorted, Value(i + 1), Value(4 - i)});
        call_void(st, "table.sort", {unsorted});
        CHECK(call_text(st, "table.concat", {unsorted, Value(",")}) == "1,2,3,4");
        CHECK(error_text([&] { call_void(st, "table.sort", {unsorted, Value(42)}); }) ==
              "bad argument #2 to 'table.sort' (function expected, got number)");
        CHECK(error_text([&] { call1(st, "table.concat", {Value(1)}); }) ==
              "bad argument #1 to 'table.concat' (table expected, got number)");
        CHECK(error_text([&] { call_void(st, "table.insert", {unsorted, Value(0), Value(1)}); }) ==
              "bad argument #2 to 'insert' (position out of bounds)");
    }
    // absent table seam is an explicit unsupported error, not a fake table
    {
        State bare;
        CHECK(call_text(bare, "rawlen", {Value("x")}) == "1");
        const std::vector<Value> args{Value()};
        std::string message;
        try {
            stdlib::call(bare, "table.pack", std::span<const Value>(args.data(), args.size()));
        } catch (const StateError& e) {
            message = e.what();
            CHECK(e.kind() == ErrorKind::unsupported);
        }
        CHECK(message.find("__ccamr.table") != std::string::npos);
    }
    // unsupported closures
    CHECK(error_text([&] { call1(st, "string.gmatch", {Value("a"), Value("a")}); }).find(
              "closure") != std::string::npos);
    CHECK(error_text([&] { call1(st, "utf8.codes", {Value("a")}); }).find("closure") !=
          std::string::npos);
    CHECK(error_text([&] { call1(st, "collectgarbage", {Value("collect")}); }).find(
              "collector") != std::string::npos);
    CHECK(call_text(st, "collectgarbage", {Value("count")}) != "<no error>");

    if (failures != 0) {
        std::fprintf(stderr, "stdlib tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("stdlib tests passed\n");
    return 0;
}

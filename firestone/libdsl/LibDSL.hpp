/**
 * @file LibDSL.hpp
 * @brief Header-only DSL construction toolkit for modern C++ (C++20)
 *
 * ============================================================
 *  OVERVIEW
 * ============================================================
 *
 * LibDSL.hpp provides a set of composable "feature mixins" that you
 * attach to a CRTP base class to build Domain-Specific Languages entirely
 * in headers, with zero runtime overhead where possible.
 *
 * Core idea:
 *
 *   struct MyDSL : dsl::DSL<MyDSL, Feature1, Feature2, ...> { ... };
 *
 * Available features:
 *   - dsl::Pipeline       — operator| chaining (pipe stages)
 *   - dsl::Operators      — composable predicates (&, |, !)
 *   - dsl::PatternMatch   — compile-time pattern matching
 * (match/when/otherwise)
 *   - dsl::AST            — value-type AST nodes (leaf/node/dump)
 *   - dsl::Rewrite        — AST rewrite rules
 *   - dsl::ExprTemplates  — lazy expression trees with fused eval
 *   - dsl::CustomLiterals — static constexpr literal suffix registration
 *   - dsl::EnumReflection — magic_enum-compatible enum reflection and
 * utilities
 *   - SExpressions / EqualitySaturation — S-expression rules and e-graphs
 *   - Serialization / AbstractIO — user-defined codec and byte-I/O protocols
 *   - Visitors — AST-schema-derived visitor dispatch
 *   - StaticRegularExpressions — compile-time byte regexes and binary streams
 *   - Preprocessing — macros, includes, conditionals, optional Lua hooks
 *   - ContextFreeGrammar — explicit CFG productions and Earley parsing
 *   - Graphs / Terms — directed multigraphs, DOT, first-order terms and
 * unification
 *   - TermRewriting / GraphReduction — bounded tree and shared-term reduction
 * See manual/ch30-language-facilities.md for the C++ and D APIs.
 *
 * ============================================================
 *  QUICK START
 * ============================================================
 *
 * Step 1 — Pick your features:
 *
 *   struct MathDSL : dsl::DSL<MathDSL, dsl::Pipeline, dsl::Operators> {};
 * Step 2 — Use it:
 *
 *   MathDSL m;
 *   auto result = m.eval(5.0);
 *
 * Step 3 — Expose to users via a thin wrapper header (mydsl.hpp):
 *
 *   #include "LibDSL.hpp"
 *   struct MathDSL : dsl::DSL<MathDSL, dsl::Pipeline, dsl::Operators> { ... };
 *
 * Users only include mydsl.hpp — they never see LibDSL.hpp directly.
 *
 * ============================================================
 *  FEATURE REFERENCE
 * ============================================================
 *
 * --- Pipeline ---
 *
 *   Adds operator| so values can flow through a chain of transformations.
 *
 *   Usage:
 *     auto result = value | dsl::pipe(f1) | dsl::pipe(f2);
 *     // equivalent to: f2(f1(value))
 *
 *   Example:
 *     struct Proc : dsl::DSL<Proc, dsl::Pipeline> {};
 *     Proc p;
 *     auto r = p.wrap(10)
 *             | dsl::pipe([](int x){ return x * 2; })
 *             | dsl::pipe([](int x){ return x + 1; });
 *     // r == 21
 *
 * --- Operators ---
 *
 *   Adds &, |, ! for composing predicates/validators.
 *
 *   Usage:
 *     auto combined = pred_a & pred_b;   // both must pass
 *     auto either   = pred_a | pred_b;   // at least one must pass
 *     auto negated  = !pred_a;
 *
 *   Example:
 *     auto is_positive = dsl::predicate([](int x){ return x > 0; });
 *     auto is_even     = dsl::predicate([](int x){ return x % 2 == 0; });
 *     auto rule = is_positive & is_even;
 *     rule(4);   // true
 *     rule(-2);  // false
 *
 * --- PatternMatch ---
 *
 *   Compile-time dispatch table built from when<>/otherwise clauses.
 *
 *   Usage:
 *     auto table = dsl::match(
 *         dsl::when<Key1>(handler1),
 *         dsl::when<Key2>(handler2),
 *         dsl::otherwise(fallback)
 *     );
 *     auto result = table(key, args...);
 *
 *   For string patterns (CTRE-style, limited):
 *     auto table = dsl::match(
 *         dsl::when<dsl::pattern<"[0-9]+">>(handler),
 *         dsl::otherwise(fallback)
 *     );
 *
 *   Example:
 *     enum class Color { Red, Green, Blue };
 *     auto name = dsl::match(
 *         dsl::when<Color::Red>  ([](auto){ return "red";   }),
 *         dsl::when<Color::Green>([](auto){ return "green"; }),
 *         dsl::otherwise         ([](auto){ return "other"; })
 *     );
 *     name(Color::Red, 0);  // "red"
 *
 * --- AST ---
 *
 *   Value-type AST nodes. Leaves hold data; inner nodes hold children.
 *
 *   Usage:
 *     auto leaf_node  = dsl::leaf<"name">(value);
 *     auto inner_node = dsl::node<"op">(child1, child2);
 *     std::cout << node.dump();   // S-expression string
 *
 *   Example:
 *     auto expr = dsl::node<"add">(
 *         dsl::leaf<"num">(1),
 *         dsl::leaf<"num">(2)
 *     );
 *     expr.dump();  // "(add (num 1) (num 2))"
 *
 * --- Rewrite ---
 *
 *   Apply transformation rules to an AST until a fixpoint is reached.
 *
 *   Usage:
 *     auto rules = dsl::rewrite_set(
 *         dsl::rule<"name">(predicate, transformer)
 *     );
 *     auto new_tree = rules.apply(tree);
 *
 *   Example:
 *     auto rules = dsl::rewrite_set(
 *         dsl::rule<"double-neg">(
 *             [](auto& t){ return t.tag() == "not" && t.child(0).tag() ==
 * "not"; },
 *             [](auto& t){ return t.child(0).child(0); }  // remove double
 * negation
 *         )
 *     );
 *
 * --- ExprTemplates ---
 *
 *   Lazy expression trees. Operators build a tree; .eval() fuses it.
 *
 *   Usage:
 *     auto expr = a + b * c;   // no computation yet
 *     auto val  = expr.eval(); // single fused pass
 *
 *   Example:
 *     struct Vec : dsl::DSL<Vec, dsl::ExprTemplates> {
 *         std::vector<float> data;
 *     };
 *     Vec a{{1,2,3}}, b{{4,5,6}}, c{{7,8,9}};
 *     auto expr = a + b * c;
 *     auto result = expr.eval();  // {1+4*7, 2+5*8, 3+6*9} = {29, 42, 57}
 *
 * --- CustomLiterals ---
 *
 *   Register constexpr literal suffixes via a static table.
 *
 *   Usage:
 *     static constexpr auto literals = dsl::literal_set(
 *         dsl::lit<"_km">([](long double v){ return v * 1000.0L; }),
 *         dsl::lit<"_m"> ([](long double v){ return v; })
 *     );
 *     auto d = MyDSL::parse_literal("3.5_km");  // 3500.0
 *
 *   For native C++ UDL syntax (3.5_km), define operator"" in an
 *   inline namespace in your own header — see examples below.
 *
 * --- Memoization ---
 *
 *   Caches expensive pure-function results by hashable key.
 *
 *   Usage:
 *     auto f = dsl::memoize<int, int>([](int x){ return x * x; });
 *
 *   Example:
 *     auto fib = dsl::memoize<int, long long>([](int n){ return n < 2 ? n :
 * 1LL; }); auto v = fib(20);
 *
 * --- Lazy ---
 *
 *   Defers one computation until first get()/force() and caches it.
 *
 *   Usage:
 *     dsl::Lazy<int> v([]{ return 42; });
 *
 *   Example:
 *     dsl::Lazy<std::string> cfg([]{ return std::string("ready"); });
 *     auto s = cfg.get();
 *
 * --- Monadic ---
 *
 *   Optional-aware map/flat_map/filter/or_else for Maybe and std::optional.
 *
 *   Usage:
 *     auto out = dsl::Maybe<int>(5).map([](int x){ return x + 1;
 * }).or_else(0);
 *
 *   Example:
 *     std::optional<int> v = 3;
 *     auto out = dsl::map(v, [](int x){ return x * 2; });
 *
 * --- Result ---
 *
 *   Explicit success/error flow modeled as Result<T,E>.
 *
 *   Usage:
 *     auto r = dsl::Result<int,std::string>::from_ok(7);
 *
 *   Example:
 *     auto r = dsl::Result<int,std::string>::from_ok(4).map([](int x){ return
 * x+1; });
 *
 * --- CombinatorParser ---
 *
 *   Functional parser core + combinators (`|`, `&`, `*`, optional()).
 *
 *   Usage:
 *     auto p = dsl::parser([](dsl::ParsecInput&
 * in)->dsl::ExpectedResult<char>{...});
 *
 *   Example:
 *     auto seq = p1 & p2;
 *
 * --- TaskPipeline ---
 *
 *   Composes tasks with `|` and executes with shared TaskState.
 *
 *   Usage:
 *     auto chain = t1 | t2; dsl::run(state, chain);
 *
 *   Example:
 *     dsl::TaskState st; dsl::run(st, chain);
 *
 * --- EnumReflection ---
 *
 *   Static enum reflection, casts, flags, constexpr dispatch, fusion,
 *   enum-indexed containers, stream operators, and optional formatters.
 *   All magic_enum v0.9.8 public APIs are included in this single header.
 *
 *   Usage:
 *     enum class Color { Red = -10, Green = 0, Blue = 10 };
 *     static_assert(dsl::enum_name(Color::Red) == "Red");
 *     constexpr auto color = dsl::enum_cast<Color>("blue",
 * dsl::case_insensitive); constexpr auto values = dsl::enum_values<Color>();
 *
 *   The dsl::enum_reflection namespace aliases magic_enum. Customize ranges
 *   and names through dsl::customize (an alias of magic_enum::customize).
 *   The default search range is [-128, 127]; enum_name<Value>() is unbounded.
 *   See manual/ch29-enum-reflection.md for the complete API and configuration.
 *
 * ============================================================
 *  FULL EXAMPLES
 * ============================================================
 *
 * Example A — UnitsDSL (CustomLiterals):
 *
 *   struct UnitsDSL : dsl::DSL<UnitsDSL, dsl::CustomLiterals> {
 *       static constexpr auto literals = dsl::literal_set(
 *           dsl::lit<"_km">([](long double v){ return v * 1000.0L; }),
 *           dsl::lit<"_m"> ([](long double v){ return v; }),
 *           dsl::lit<"_cm">([](long double v){ return v / 100.0L; })
 *       );
 *   };
 *   inline namespace unit_literals {
 *       constexpr long double operator""_km(long double v){ return v *
 * 1000.0L; } constexpr long double operator""_m (long double v){ return v; }
 *   }
 *   // Usage:
 *   using namespace unit_literals;
 *   auto d = 3.5_km;  // 3500.0
 *
 * Example B — StateMachineDSL (Pipeline + PatternMatch):
 *
 *   struct SM : dsl::DSL<SM, dsl::Pipeline, dsl::PatternMatch> {
 *       enum class S { Idle, Running, Done };
 *       static constexpr auto transitions = dsl::match(
 *           dsl::when<S::Idle>   ([](auto e){ return
 * e=="start"?S::Running:S::Idle; }), dsl::when<S::Running>([](auto e){ return
 * e=="stop" ?S::Done   :S::Running; }), dsl::otherwise       ([](auto  ){
 * return S::Done; })
 *       );
 *       S state = S::Idle;
 *       void send(std::string_view e){ state = transitions(state, e); }
 *   };
 *   // Usage:
 *   SM sm;
 *   sm.send("start");  // state == Running
 *   sm.send("stop");   // state == Done
 *
 * Example C — VecDSL (ExprTemplates):
 *
 *   struct VecDSL : dsl::DSL<VecDSL, dsl::ExprTemplates> {
 *       std::vector<float> data;
 *   };
 *   // Usage:
 *   VecDSL a{{1,2,3}}, b{{4,5,6}};
 *   auto expr   = a + b;          // lazy
 *   auto result = expr.eval();    // {5, 7, 9}
 *
 * Example D — QueryDSL (AST + Rewrite):
 *
 *   struct QueryDSL : dsl::DSL<QueryDSL, dsl::AST, dsl::Rewrite> {
 *       auto select(auto... cols) { return
 * dsl::node<"select">(dsl::leaf<"col">(cols)...); } auto from  (auto table)  {
 * return dsl::leaf<"from">(table); }
 *   };
 *   // Usage:
 *   QueryDSL q;
 *   auto tree = q.select("name","age") | q.from("users");
 *   std::cout << tree.dump();
 *   // "(select (col name) (col age) (from users))"
 *
 * Example E — Memoization:
 *   auto sq = dsl::memoize<int,int>([](int x){ return x*x; });
 *   auto v = sq(12);
 *
 * Example F — Lazy + Monadic:
 *   dsl::Lazy<dsl::Maybe<int>> lazy([]{ return dsl::Maybe<int>(8); });
 *   auto out = lazy.get().map([](int x){ return x+1; }).or_else(0);
 *
 * Example G — Result:
 *   auto r = dsl::Result<int,std::string>::from_ok(9).map([](int x){ return
 * x*2; });
 *
 * Example H — Parser + TaskPipeline:
 *   dsl::ParsecInput in{"abc",0};
 *   auto p = dsl::parser([](dsl::ParsecInput& i)->dsl::ExpectedResult<char>{
 * return i.consume(); }); dsl::Task t{"noop", [](dsl::TaskState&){ return
 * dsl::Result<std::string,std::string>::from_ok("ok"); }};
 *
 * ============================================================
 *  DESIGN NOTES
 * ============================================================
 *
 * 1. CRTP avoids virtual dispatch — all polymorphism is compile-time.
 * 2. Features are orthogonal: adding Pipeline does not affect PatternMatch.
 * 3. NTTPs (non-type template parameters) are used for string tags and
 *    pattern strings, enabling constexpr matching with zero overhead.
 * 4. AST nodes are value types (copyable, movable) — no heap allocation
 *    for small trees (uses std::variant + std::vector internally).
 * 5. ExprTemplates use recursive template structs; .eval() is the only
 *    point where actual computation happens.
 * 6. CustomLiterals::parse_literal does a linear scan of the literal_set
 *    at runtime; for native UDL syntax prefer operator"" in your header.
 *
 * ============================================================
 *  REQUIREMENTS
 * ============================================================
 *
 *   - C++20 or later (uses concepts, NTTPs, constexpr lambdas)
 *   - No external dependencies
 *   - Header-only: just #include "LibDSL.hpp"
 * ============================================================
 */

#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#if defined(LIBDSL_ENABLE_LUA)
#include <lua.hpp>
#endif

// BEGIN LIBDSL EMBEDDED MAGIC_ENUM
// Generated by scripts/update-magic-enum.py; do not edit this block.
// Source: https://github.com/Neargye/magic_enum/tree/v0.9.8
// Public-header SHA256:
// 8e39051ab6167a80897f9b67c24da77f29f108209b11f5ec47ab8d74964611d6 Upstream
// include guards and MIT notices are retained. Embedded upstream header:
// magic_enum_all.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_ALL_HPP
#define NEARGYE_MAGIC_ENUM_ALL_HPP

// Embedded upstream header: magic_enum.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_HPP
#define NEARGYE_MAGIC_ENUM_HPP

#define MAGIC_ENUM_VERSION_MAJOR 0
#define MAGIC_ENUM_VERSION_MINOR 9
#define MAGIC_ENUM_VERSION_PATCH 8

#ifndef MAGIC_ENUM_USE_STD_MODULE
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <type_traits>
#include <utility>
#endif

#if defined(MAGIC_ENUM_CONFIG_FILE)
#include MAGIC_ENUM_CONFIG_FILE
#endif

#ifndef MAGIC_ENUM_USE_STD_MODULE
#if !defined(MAGIC_ENUM_USING_ALIAS_OPTIONAL)
#include <optional>
#endif
#if !defined(MAGIC_ENUM_USING_ALIAS_STRING)
#include <string>
#endif
#if !defined(MAGIC_ENUM_USING_ALIAS_STRING_VIEW)
#include <string_view>
#endif
#endif

#if defined(MAGIC_ENUM_NO_ASSERT)
#define MAGIC_ENUM_ASSERT(...) static_cast<void> (0)
#elif !defined(MAGIC_ENUM_ASSERT)
#include <cassert>
#define MAGIC_ENUM_ASSERT(...) assert ((__VA_ARGS__))
#endif

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wenum-constexpr-conversion"
#pragma clang diagnostic ignored                                              \
    "-Wuseless-cast" // suppresses 'static_cast<char_type>('\0')' for char_type
                     // = char (common on Linux).
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored                                                \
    "-Wmaybe-uninitialized" // May be used uninitialized 'return {};'.
#pragma GCC diagnostic ignored                                                \
    "-Wuseless-cast" // suppresses 'static_cast<char_type>('\0')' for char_type
                     // = char (common on Linux).
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(                                                              \
    disable : 26495) // Variable 'static_str<N>::chars_' is uninitialized.
#pragma warning(                                                              \
    disable : 28020) // Arithmetic overflow: Using operator '-' on a 4 byte
                     // value and then casting the result to a 8 byte value.
#pragma warning(disable                                                       \
                : 26451) // The expression '0<=_Param_(1)&&_Param_(1)<=1-1' is
                         // not true at this call.
#pragma warning(disable                                                       \
                : 4514) // Unreferenced inline function has been removed.
#endif

// Checks magic_enum compiler compatibility.
#if defined(__clang__) && __clang_major__ >= 5                                \
    || defined(__GNUC__) && __GNUC__ >= 9                                     \
    || defined(_MSC_VER) && _MSC_VER >= 1910 || defined(__RESHARPER__)
#undef MAGIC_ENUM_SUPPORTED
#define MAGIC_ENUM_SUPPORTED 1
#endif

// Checks magic_enum compiler aliases compatibility.
#if defined(__clang__) && __clang_major__ >= 5                                \
    || defined(__GNUC__) && __GNUC__ >= 9                                     \
    || defined(_MSC_VER) && _MSC_VER >= 1920
#undef MAGIC_ENUM_SUPPORTED_ALIASES
#define MAGIC_ENUM_SUPPORTED_ALIASES 1
#endif

// Specify the calling convention for compilers that need it in order to get
// reliable mangled names under different compiler flags. In particular, MSVC
// allows changing the default calling convention on x86.
#if defined(__clang__) || defined(__GNUC__)
#define MAGIC_ENUM_CALLING_CONVENTION
#elif defined(_MSC_VER)
#define MAGIC_ENUM_CALLING_CONVENTION __cdecl
#endif

// Enum value must be greater or equals than MAGIC_ENUM_RANGE_MIN. By default
// MAGIC_ENUM_RANGE_MIN = -128. If need another min range for all enum types by
// default, redefine the macro MAGIC_ENUM_RANGE_MIN.
#if !defined(MAGIC_ENUM_RANGE_MIN)
#define MAGIC_ENUM_RANGE_MIN -128
#endif

// Enum value must be less or equals than MAGIC_ENUM_RANGE_MAX. By default
// MAGIC_ENUM_RANGE_MAX = 127. If need another max range for all enum types by
// default, redefine the macro MAGIC_ENUM_RANGE_MAX.
#if !defined(MAGIC_ENUM_RANGE_MAX)
#define MAGIC_ENUM_RANGE_MAX 127
#endif

// Improve ReSharper C++ intellisense performance with builtins, avoiding
// unnecessary template instantiations.
#if defined(__RESHARPER__)
#undef MAGIC_ENUM_GET_ENUM_NAME_BUILTIN
#undef MAGIC_ENUM_GET_TYPE_NAME_BUILTIN
#if __RESHARPER__ >= 20230100
#define MAGIC_ENUM_GET_ENUM_NAME_BUILTIN(V) __rscpp_enumerator_name (V)
#define MAGIC_ENUM_GET_TYPE_NAME_BUILTIN(T) __rscpp_type_name<T> ()
#else
#define MAGIC_ENUM_GET_ENUM_NAME_BUILTIN(V) nullptr
#define MAGIC_ENUM_GET_TYPE_NAME_BUILTIN(T) nullptr
#endif
#endif

namespace magic_enum
{

// If need another optional type, define the macro
// MAGIC_ENUM_USING_ALIAS_OPTIONAL.
#if defined(MAGIC_ENUM_USING_ALIAS_OPTIONAL)
MAGIC_ENUM_USING_ALIAS_OPTIONAL
#else
using std::optional;
#endif

// If need another string_view type, define the macro
// MAGIC_ENUM_USING_ALIAS_STRING_VIEW.
#if defined(MAGIC_ENUM_USING_ALIAS_STRING_VIEW)
MAGIC_ENUM_USING_ALIAS_STRING_VIEW
#else
using std::string_view;
#endif

// If need another string type, define the macro MAGIC_ENUM_USING_ALIAS_STRING.
#if defined(MAGIC_ENUM_USING_ALIAS_STRING)
MAGIC_ENUM_USING_ALIAS_STRING
#else
using std::string;
#endif

using char_type = string_view::value_type;
static_assert (std::is_same_v<string_view::value_type, string::value_type>,
               "magic_enum::customize requires same string_view::value_type "
               "and string::value_type");
static_assert (
    []
      {
        if constexpr (std::is_same_v<char_type, wchar_t>)
          {
            constexpr const char c[] = "abcdefghijklmnopqrstuvwxyz_"
                                       "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789|";
            constexpr const wchar_t wc[]
                = L"abcdefghijklmnopqrstuvwxyz_"
                  L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789|";
            static_assert (std::size (c) == std::size (wc),
                           "magic_enum::customize identifier characters are "
                           "multichars in wchar_t.");

            for (std::size_t i = 0; i < std::size (c); ++i)
              {
                if (c[i] != wc[i])
                  {
                    return false;
                  }
              }
          }
        return true;
      }(),
    "magic_enum::customize wchar_t is not compatible with ASCII.");

namespace customize
{
template <typename E, typename = void> struct enum_range;
}

namespace detail
{
template <typename E, typename = void>
constexpr inline std::size_t prefix_length_or_zero = 0;

template <typename E>
constexpr inline auto prefix_length_or_zero<
    E, std::void_t<decltype (customize::enum_range<E>::prefix_length)>>
    = std::size_t{ customize::enum_range<E>::prefix_length };
}

namespace customize
{

template <bool IsFlags = false, int Min = MAGIC_ENUM_RANGE_MIN,
          int Max = MAGIC_ENUM_RANGE_MAX, std::size_t PrefixLength = 0>
struct adl_info_holder
{
  constexpr static int max = Max;
  constexpr static int min = Min;
  constexpr static bool is_flags = IsFlags;
  constexpr static std::size_t prefix_length = PrefixLength;

  template <int min, int max>
  constexpr static adl_info_holder<IsFlags, min, max, PrefixLength>
  minmax ()
  {
    return {};
  }

  template <bool is_flag>
  constexpr static adl_info_holder<is_flag, Min, Max, PrefixLength>
  flag ()
  {
    return {};
  }

  template <std::size_t prefix_len>
  constexpr static adl_info_holder<IsFlags, Min, Max, prefix_len>
  prefix ()
  {
    return {};
  }
};

constexpr adl_info_holder<>
adl_info ()
{
  return {};
}

// Enum value must be in range [MAGIC_ENUM_RANGE_MIN, MAGIC_ENUM_RANGE_MAX]. By
// default MAGIC_ENUM_RANGE_MIN = -128, MAGIC_ENUM_RANGE_MAX = 127. If need
// another range for all enum types by default, redefine the macro
// MAGIC_ENUM_RANGE_MIN and MAGIC_ENUM_RANGE_MAX. If need another range for
// specific enum type, add specialization enum_range for necessary enum type.
template <typename E, typename> struct enum_range
{
  static constexpr int min = MAGIC_ENUM_RANGE_MIN;
  static constexpr int max = MAGIC_ENUM_RANGE_MAX;
};

template <typename E>
struct enum_range<E, decltype (void (magic_enum_define_range_adl (E{})))>
    : decltype (magic_enum_define_range_adl (E{})){};

static_assert (
    MAGIC_ENUM_RANGE_MAX > MAGIC_ENUM_RANGE_MIN,
    "MAGIC_ENUM_RANGE_MAX must be greater than MAGIC_ENUM_RANGE_MIN.");

namespace detail
{

enum class customize_tag
{
  default_tag,
  invalid_tag,
  custom_tag
};

} // namespace magic_enum::customize::detail

class customize_t : public std::pair<detail::customize_tag, string_view>
{
public:
  constexpr customize_t (string_view srt)
      : std::pair<detail::customize_tag, string_view>{
          detail::customize_tag::custom_tag, srt
        }
  {
  }
  constexpr customize_t (const char_type *srt)
      : customize_t{ string_view{ srt } }
  {
  }
  constexpr customize_t (detail::customize_tag tag)
      : std::pair<detail::customize_tag, string_view>{ tag, string_view{} }
  {
    MAGIC_ENUM_ASSERT (tag != detail::customize_tag::custom_tag);
  }
};

// Default customize.
inline constexpr auto default_tag
    = customize_t{ detail::customize_tag::default_tag };
// Invalid customize.
inline constexpr auto invalid_tag
    = customize_t{ detail::customize_tag::invalid_tag };

// If need custom names for enum, add specialization enum_name for necessary
// enum type.
template <typename E>
constexpr customize_t
enum_name (E) noexcept
{
  return default_tag;
}

// If need custom type name for enum, add specialization enum_type_name for
// necessary enum type.
template <typename E>
constexpr customize_t
enum_type_name () noexcept
{
  return default_tag;
}

} // namespace magic_enum::customize

namespace detail
{

template <typename T>
struct supported
#if defined(MAGIC_ENUM_SUPPORTED) || defined(MAGIC_ENUM_NO_CHECK_SUPPORT)
    : std::true_type
{
};
#else
    : std::false_type
{
};
#endif

template <auto V, typename E = std::decay_t<decltype (V)>,
          std::enable_if_t<std::is_enum_v<E>, int> = 0>
using enum_constant = std::integral_constant<E, V>;

template <typename... T> inline constexpr bool always_false_v = false;

template <typename T, typename = void> struct has_is_flags : std::false_type
{
};

template <typename T>
struct has_is_flags<T,
                    std::void_t<decltype (customize::enum_range<T>::is_flags)>>
    : std::bool_constant<std::is_same_v<
          bool, std::decay_t<decltype (customize::enum_range<T>::is_flags)>>>
{
};

template <typename T, typename = void>
struct range_min : std::integral_constant<int, MAGIC_ENUM_RANGE_MIN>
{
};

template <typename T>
struct range_min<T, std::void_t<decltype (customize::enum_range<T>::min)>>
    : std::integral_constant<decltype (customize::enum_range<T>::min),
                             customize::enum_range<T>::min>
{
};

template <typename T, typename = void>
struct range_max : std::integral_constant<int, MAGIC_ENUM_RANGE_MAX>
{
};

template <typename T>
struct range_max<T, std::void_t<decltype (customize::enum_range<T>::max)>>
    : std::integral_constant<decltype (customize::enum_range<T>::max),
                             customize::enum_range<T>::max>
{
};

struct str_view
{
  const char *str_ = nullptr;
  std::size_t size_ = 0;
};

template <std::uint16_t N> class static_str
{
public:
  constexpr explicit static_str (str_view str) noexcept
      : static_str{ str.str_, std::make_integer_sequence<std::uint16_t, N>{} }
  {
    MAGIC_ENUM_ASSERT (str.size_ == N);
  }

  constexpr explicit static_str (const char *const str) noexcept
      : static_str{ str, std::make_integer_sequence<std::uint16_t, N>{} }
  {
  }

  constexpr explicit static_str (string_view str) noexcept
      : static_str{ str.data (),
                    std::make_integer_sequence<std::uint16_t, N>{} }
  {
    MAGIC_ENUM_ASSERT (str.size () == N);
  }

  constexpr const char_type *
  data () const noexcept
  {
    return chars_;
  }

  constexpr std::uint16_t
  size () const noexcept
  {
    return N;
  }

  constexpr string_view
  str () const noexcept
  {
    return string_view (data (), size ());
  }

private:
  template <std::uint16_t... I>
  constexpr static_str (const char *str,
                        std::integer_sequence<std::uint16_t, I...>) noexcept
      : chars_{ static_cast<char_type> (str[I])...,
                static_cast<char_type> ('\0') }
  {
  }

  template <std::uint16_t... I>
  constexpr static_str (string_view str,
                        std::integer_sequence<std::uint16_t, I...>) noexcept
      : chars_{ str[I]..., static_cast<char_type> ('\0') }
  {
  }

  char_type chars_[static_cast<std::size_t> (N) + 1];
};

template <> class static_str<0>
{
public:
  constexpr static_str () noexcept = default;

  constexpr static_str (str_view) noexcept {}

  constexpr static_str (string_view) noexcept {}

  constexpr const char_type *
  data () const noexcept
  {
    return chars_;
  }

  constexpr std::uint16_t
  size () const noexcept
  {
    return 0;
  }

  constexpr string_view
  str () const noexcept
  {
    return string_view (data (), size ());
  }

private:
  static constexpr char_type chars_[1] = {};
};

template <typename Op = std::equal_to<>> class case_insensitive
{
  static constexpr char_type
  to_lower (char_type c) noexcept
  {
    return (c >= static_cast<char_type> ('A')
            && c <= static_cast<char_type> ('Z'))
               ? static_cast<char_type> (c
                                         + (static_cast<char_type> ('a')
                                            - static_cast<char_type> ('A')))
               : c;
  }

public:
  template <typename L, typename R>
  constexpr auto
  operator() (L lhs, R rhs) const noexcept
      -> std::enable_if_t<std::is_same_v<std::decay_t<L>, char_type>
                              && std::is_same_v<std::decay_t<R>, char_type>,
                          bool>
  {
    return Op{}(to_lower (lhs), to_lower (rhs));
  }
};

constexpr std::size_t
find (string_view str, char_type c) noexcept
{
#if defined(__clang__) && __clang_major__ < 9 && defined(__GLIBCXX__)         \
    || defined(_MSC_VER) && _MSC_VER < 1920 && !defined(__clang__)
  // https://stackoverflow.com/questions/56484834/constexpr-stdstring-viewfind-last-of-doesnt-work-on-clang-8-with-libstdc
  // https://developercommunity.visualstudio.com/content/problem/360432/vs20178-regression-c-failed-in-test.html
  constexpr bool workaround = true;
#else
  constexpr bool workaround = false;
#endif

  if constexpr (workaround)
    {
      for (std::size_t i = 0; i < str.size (); ++i)
        {
          if (str[i] == c)
            {
              return i;
            }
        }

      return string_view::npos;
    }
  else
    {
      return str.find (c);
    }
}

template <typename BinaryPredicate>
inline constexpr bool is_default_predicate_v
    = std::is_same_v<std::decay_t<BinaryPredicate>,
                     std::equal_to<string_view::value_type>>
      || std::is_same_v<std::decay_t<BinaryPredicate>, std::equal_to<>>;

template <typename BinaryPredicate>
inline constexpr bool is_nothrow_invocable_v
    = is_default_predicate_v<BinaryPredicate>
      || std::is_nothrow_invocable_r_v<bool, BinaryPredicate, char_type,
                                       char_type>;

template <typename BinaryPredicate>
constexpr bool
cmp_equal (string_view lhs, string_view rhs,
           [[maybe_unused]] BinaryPredicate
               &&p) noexcept (is_nothrow_invocable_v<BinaryPredicate>)
{
#if defined(_MSC_VER) && _MSC_VER < 1920 && !defined(__clang__)
  // https://developercommunity.visualstudio.com/content/problem/360432/vs20178-regression-c-failed-in-test.html
  // https://developercommunity.visualstudio.com/content/problem/232218/c-constexpr-string-view.html
  constexpr bool workaround = true;
#else
  constexpr bool workaround = false;
#endif

  if constexpr (!is_default_predicate_v<BinaryPredicate> || workaround)
    {
      if (lhs.size () != rhs.size ())
        {
          return false;
        }

      const auto size = lhs.size ();
      for (std::size_t i = 0; i < size; ++i)
        {
          if (!p (lhs[i], rhs[i]))
            {
              return false;
            }
        }

      return true;
    }
  else
    {
      return lhs == rhs;
    }
}

template <typename L, typename R>
constexpr bool
cmp_less (L lhs, R rhs) noexcept
{
  static_assert (std::is_integral_v<L> && std::is_integral_v<R>,
                 "magic_enum::detail::cmp_less requires integral type.");

  if constexpr (std::is_signed_v<L> == std::is_signed_v<R>)
    {
      // If same signedness (both signed or both unsigned).
      return lhs < rhs;
    }
  else if constexpr (std::is_same_v<L, bool>)
    { // bool special case
      return static_cast<R> (lhs) < rhs;
    }
  else if constexpr (std::is_same_v<R, bool>)
    { // bool special case
      return lhs < static_cast<L> (rhs);
    }
  else if constexpr (std::is_signed_v<R>)
    {
      // If 'right' is negative, then result is 'false', otherwise cast &
      // compare.
      return rhs > 0 && lhs < static_cast<std::make_unsigned_t<R>> (rhs);
    }
  else
    {
      // If 'left' is negative, then result is 'true', otherwise cast &
      // compare.
      return lhs < 0 || static_cast<std::make_unsigned_t<L>> (lhs) < rhs;
    }
}

template <typename I>
constexpr I
log2 (I value) noexcept
{
  static_assert (std::is_integral_v<I>,
                 "magic_enum::detail::log2 requires integral type.");

  if constexpr (std::is_same_v<I, bool>)
    { // bool special case
      return MAGIC_ENUM_ASSERT (false), value;
    }
  else
    {
      auto ret = I{ 0 };
      for (; value > I{ 1 }; value >>= I{ 1 }, ++ret)
        {
        }

      return ret;
    }
}

#if defined(__cpp_lib_array_constexpr) && __cpp_lib_array_constexpr >= 201603L
#define MAGIC_ENUM_ARRAY_CONSTEXPR 1
#else
template <typename T, std::size_t N, std::size_t... I>
constexpr std::array<std::remove_cv_t<T>, N>
to_array (T (&a)[N], std::index_sequence<I...>) noexcept
{
  return { { a[I]... } };
}
#endif

template <typename T>
inline constexpr bool is_enum_v
    = std::is_enum_v<T> && std::is_same_v<T, std::decay_t<T>>;

template <typename E>
constexpr auto MAGIC_ENUM_CALLING_CONVENTION
n () noexcept
{
  static_assert (is_enum_v<E>, "magic_enum::detail::n requires enum type.");

  if constexpr (supported<E>::value)
    {
#if defined(MAGIC_ENUM_GET_TYPE_NAME_BUILTIN)
      constexpr auto name_ptr = MAGIC_ENUM_GET_TYPE_NAME_BUILTIN (E);
      constexpr auto name
          = name_ptr ? str_view{ name_ptr,
                                 std::char_traits<char>::length (name_ptr) }
                     : str_view{};
#elif defined(__clang__)
      str_view name;
      if constexpr (sizeof (__PRETTY_FUNCTION__) == sizeof (__FUNCTION__))
        {
          static_assert (
              always_false_v<E>,
              "magic_enum::detail::n requires __PRETTY_FUNCTION__.");
          return str_view{};
        }
      else
        {
          name.size_ = sizeof (__PRETTY_FUNCTION__) - 36;
          name.str_ = __PRETTY_FUNCTION__ + 34;
        }
#elif defined(__GNUC__)
      auto name
          = str_view{ __PRETTY_FUNCTION__, sizeof (__PRETTY_FUNCTION__) - 1 };
      if constexpr (sizeof (__PRETTY_FUNCTION__) == sizeof (__FUNCTION__))
        {
          static_assert (
              always_false_v<E>,
              "magic_enum::detail::n requires __PRETTY_FUNCTION__.");
          return str_view{};
        }
      else if (name.str_[name.size_ - 1] == ']')
        {
          name.size_ -= 50;
          name.str_ += 49;
        }
      else
        {
          name.size_ -= 40;
          name.str_ += 37;
        }
#elif defined(_MSC_VER)
      // CLI/C++ workaround (see
      // https://github.com/Neargye/magic_enum/issues/284).
      str_view name;
      name.str_ = __FUNCSIG__;
      name.str_ += 40;
      name.size_ += sizeof (__FUNCSIG__) - 57;
#else
      auto name = str_view{};
#endif
      std::size_t p = 0;
      for (std::size_t i = name.size_; i > 0; --i)
        {
          if (name.str_[i] == ':')
            {
              p = i + 1;
              break;
            }
        }
      if (p > 0)
        {
          name.size_ -= p;
          name.str_ += p;
        }
      return name;
    }
  else
    {
      return str_view{}; // Unsupported compiler or Invalid customize.
    }
}

template <typename E>
constexpr auto
type_name () noexcept
{
  [[maybe_unused]] constexpr auto custom = customize::enum_type_name<E> ();
  static_assert (
      std::is_same_v<std::decay_t<decltype (custom)>, customize::customize_t>,
      "magic_enum::customize requires customize_t type.");
  if constexpr (custom.first == customize::detail::customize_tag::custom_tag)
    {
      constexpr auto name = custom.second;
      static_assert (!name.empty (),
                     "magic_enum::customize requires not empty string.");
      return static_str<name.size ()>{ name };
    }
  else if constexpr (custom.first
                     == customize::detail::customize_tag::invalid_tag)
    {
      return static_str<0>{};
    }
  else if constexpr (custom.first
                     == customize::detail::customize_tag::default_tag)
    {
      constexpr auto name = n<E> ();
      return static_str<name.size_>{ name };
    }
  else
    {
      static_assert (always_false_v<E>, "magic_enum::customize invalid.");
    }
}

template <typename E> inline constexpr auto type_name_v = type_name<E> ();

template <auto V>
constexpr auto MAGIC_ENUM_CALLING_CONVENTION
n () noexcept
{
  static_assert (is_enum_v<decltype (V)>,
                 "magic_enum::detail::n requires enum type.");

  if constexpr (supported<decltype (V)>::value)
    {
#if defined(MAGIC_ENUM_GET_ENUM_NAME_BUILTIN)
      constexpr auto name_ptr = MAGIC_ENUM_GET_ENUM_NAME_BUILTIN (V);
      auto name = name_ptr
                      ? str_view{ name_ptr,
                                  std::char_traits<char>::length (name_ptr) }
                      : str_view{};
#elif defined(__clang__)
      str_view name;
      if constexpr (sizeof (__PRETTY_FUNCTION__) == sizeof (__FUNCTION__))
        {
          static_assert (
              always_false_v<decltype (V)>,
              "magic_enum::detail::n requires __PRETTY_FUNCTION__.");
          return str_view{};
        }
      else
        {
          name.size_ = sizeof (__PRETTY_FUNCTION__) - 36;
          name.str_ = __PRETTY_FUNCTION__ + 34;
        }
      if (name.size_ > 22 && name.str_[0] == '(' && name.str_[1] == 'a'
          && name.str_[10] == ' ' && name.str_[22] == ':')
        {
          name.size_ -= 23;
          name.str_ += 23;
        }
      if (name.str_[0] == '(' || name.str_[0] == '-'
          || (name.str_[0] >= '0' && name.str_[0] <= '9'))
        {
          name = str_view{};
        }
#elif defined(__GNUC__)
      auto name
          = str_view{ __PRETTY_FUNCTION__, sizeof (__PRETTY_FUNCTION__) - 1 };
      if constexpr (sizeof (__PRETTY_FUNCTION__) == sizeof (__FUNCTION__))
        {
          static_assert (
              always_false_v<decltype (V)>,
              "magic_enum::detail::n requires __PRETTY_FUNCTION__.");
          return str_view{};
        }
      else if (name.str_[name.size_ - 1] == ']')
        {
          name.size_ -= 55;
          name.str_ += 54;
        }
      else
        {
          name.size_ -= 40;
          name.str_ += 37;
        }
      if (name.str_[0] == '(')
        {
          name = str_view{};
        }
#elif defined(_MSC_VER)
      str_view name;
      if ((__FUNCSIG__[5] == '_' && __FUNCSIG__[35] != '(')
          || (__FUNCSIG__[5] == 'c' && __FUNCSIG__[41] != '('))
        {
          // CLI/C++ workaround (see
          // https://github.com/Neargye/magic_enum/issues/284).
          name.str_ = __FUNCSIG__;
          name.str_ += 35;
          name.size_ = sizeof (__FUNCSIG__) - 52;
        }
#else
      auto name = str_view{};
#endif
      std::size_t p = 0;
      for (std::size_t i = name.size_; i > 0; --i)
        {
          if (name.str_[i] == ':')
            {
              p = i + 1;
              break;
            }
        }
      if (p > 0)
        {
          name.size_ -= p;
          name.str_ += p;
        }
      return name;
    }
  else
    {
      return str_view{}; // Unsupported compiler or Invalid customize.
    }
}

#if defined(_MSC_VER) && !defined(__clang__) && _MSC_VER < 1920
#define MAGIC_ENUM_VS_2017_WORKAROUND 1
#endif

#if defined(MAGIC_ENUM_VS_2017_WORKAROUND)
template <typename E, E V>
constexpr auto MAGIC_ENUM_CALLING_CONVENTION
n () noexcept
{
  static_assert (is_enum_v<E>, "magic_enum::detail::n requires enum type.");

#if defined(MAGIC_ENUM_GET_ENUM_NAME_BUILTIN)
  constexpr auto name_ptr = MAGIC_ENUM_GET_ENUM_NAME_BUILTIN (V);
  auto name = name_ptr ? str_view{ name_ptr,
                                   std::char_traits<char>::length (name_ptr) }
                       : str_view{};
#else
  // CLI/C++ workaround (see https://github.com/Neargye/magic_enum/issues/284).
  str_view name;
  name.str_ = __FUNCSIG__;
  name.size_ = sizeof (__FUNCSIG__) - 17;
  std::size_t p = 0;
  for (std::size_t i = name.size_; i > 0; --i)
    {
      if (name.str_[i] == ',' || name.str_[i] == ':')
        {
          p = i + 1;
          break;
        }
    }
  if (p > 0)
    {
      name.size_ -= p;
      name.str_ += p;
    }
  if (name.str_[0] == '(' || name.str_[0] == '-'
      || (name.str_[0] >= '0' && name.str_[0] <= '9'))
    {
      name = str_view{};
    }
  return name;
#endif
}
#endif

template <typename E, E V>
constexpr auto
enum_name () noexcept
{
  [[maybe_unused]] constexpr auto custom = customize::enum_name<E> (V);
  static_assert (
      std::is_same_v<std::decay_t<decltype (custom)>, customize::customize_t>,
      "magic_enum::customize requires customize_t type.");
  if constexpr (custom.first == customize::detail::customize_tag::custom_tag)
    {
      constexpr auto name = custom.second;
      static_assert (!name.empty (),
                     "magic_enum::customize requires not empty string.");
      return static_str<name.size ()>{ name };
    }
  else if constexpr (custom.first
                     == customize::detail::customize_tag::invalid_tag)
    {
      return static_str<0>{};
    }
  else if constexpr (custom.first
                     == customize::detail::customize_tag::default_tag)
    {
#if defined(MAGIC_ENUM_VS_2017_WORKAROUND)
      constexpr auto name = n<E, V> ();
#else
      constexpr auto name = n<V> ();
#endif
      return static_str<name.size_ - prefix_length_or_zero<E>>{
        name.str_ + prefix_length_or_zero<E>
      };
    }
  else
    {
      static_assert (always_false_v<E>, "magic_enum::customize invalid.");
    }
}

template <typename E, E V>
inline constexpr auto enum_name_v = enum_name<E, V> ();

// CWG1766: Values outside the range of the values of an enumeration
// https://reviews.llvm.org/D130058, https://reviews.llvm.org/D131307
#if defined(__clang__) && __clang_major__ >= 16
template <typename E, auto V, typename = void>
inline constexpr bool is_enum_constexpr_static_cast_valid = false;
template <typename E, auto V>
inline constexpr bool is_enum_constexpr_static_cast_valid<
    E, V, std::void_t<std::integral_constant<E, static_cast<E> (V)>>> = true;
#else
template <typename, auto>
inline constexpr bool is_enum_constexpr_static_cast_valid = true;
#endif

template <typename E, auto V>
constexpr bool
is_valid () noexcept
{
  if constexpr (is_enum_constexpr_static_cast_valid<E, V>)
    {
      constexpr E v = static_cast<E> (V);
      [[maybe_unused]] constexpr auto custom = customize::enum_name<E> (v);
      static_assert (std::is_same_v<std::decay_t<decltype (custom)>,
                                    customize::customize_t>,
                     "magic_enum::customize requires customize_t type.");
      if constexpr (custom.first
                    == customize::detail::customize_tag::custom_tag)
        {
          constexpr auto name = custom.second;
          static_assert (!name.empty (),
                         "magic_enum::customize requires not empty string.");
          return name.size () != 0;
        }
      else if constexpr (custom.first
                         == customize::detail::customize_tag::default_tag)
        {
#if defined(MAGIC_ENUM_VS_2017_WORKAROUND)
          return n<E, v> ().size_ != 0;
#else
          return n<v> ().size_ != 0;
#endif
        }
      else
        {
          return false;
        }
    }
  else
    {
      return false;
    }
}

enum class enum_subtype
{
  common,
  flags
};

template <typename E, int O, enum_subtype S,
          typename U = std::underlying_type_t<E>>
constexpr U
ualue (std::size_t i) noexcept
{
  if constexpr (std::is_same_v<U, bool>)
    { // bool special case
      static_assert (O == 0,
                     "magic_enum::detail::ualue requires valid offset.");

      return static_cast<U> (i);
    }
  else if constexpr (S == enum_subtype::flags)
    {
      return static_cast<U> (U{ 1 }
                             << static_cast<U> (static_cast<int> (i) + O));
    }
  else
    {
      return static_cast<U> (static_cast<int> (i) + O);
    }
}

template <typename E, int O, enum_subtype S,
          typename U = std::underlying_type_t<E>>
constexpr E
value (std::size_t i) noexcept
{
  return static_cast<E> (ualue<E, O, S> (i));
}

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
constexpr int
reflected_min () noexcept
{
  if constexpr (S == enum_subtype::flags)
    {
      return 0;
    }
  else
    {
      constexpr auto lhs = range_min<E>::value;
      constexpr auto rhs = (std::numeric_limits<U>::min) ();

      if constexpr (cmp_less (rhs, lhs))
        {
          return lhs;
        }
      else
        {
          return rhs;
        }
    }
}

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
constexpr int
reflected_max () noexcept
{
  if constexpr (S == enum_subtype::flags)
    {
      return std::numeric_limits<U>::digits - 1;
    }
  else
    {
      constexpr auto lhs = range_max<E>::value;
      constexpr auto rhs = (std::numeric_limits<U>::max) ();

      if constexpr (cmp_less (lhs, rhs))
        {
          return lhs;
        }
      else
        {
          return rhs;
        }
    }
}

#define MAGIC_ENUM_FOR_EACH_256(T)                                                                                                                                                                                                                                                                                                                                                                                                                                \
  T (0)                                                                                                                                                                                                                                                                                                                                                                                                                                                           \
  T (1)                                                                                                                                                                                                                                                                                                                                                                                                                                                           \
  T (2) T (3) T (4) T (5) T (6) T (7) T (8) T (9) T (10) T (11) T (12) T (13)                                                                                                                                                                                                                                                                                                                                                                                     \
      T (14) T (15) T (16) T (17) T (18) T (19) T (20) T (21) T (22) T (                                                                                                                                                                                                                                                                                                                                                                                          \
          23) T (24) T (25) T (26) T (27) T (28) T (29) T (30) T (31) T (32)                                                                                                                                                                                                                                                                                                                                                                                      \
          T (33) T (34) T (35) T (36) T (37) T (38) T (39) T (40) T (41) T (                                                                                                                                                                                                                                                                                                                                                                                      \
              42) T (43) T (44) T (45) T (46) T (47) T (48) T (49) T (50)                                                                                                                                                                                                                                                                                                                                                                                         \
              T (51) T (52) T (53) T (54) T (55) T (56) T (57) T (58) T (59)                                                                                                                                                                                                                                                                                                                                                                                      \
                  T (60) T (61) T (62) T (63) T (64) T (65) T (66) T (67)                                                                                                                                                                                                                                                                                                                                                                                         \
                      T (68) T (69) T (70) T (71) T (72) T (73) T (74) T (75)                                                                                                                                                                                                                                                                                                                                                                                     \
                          T (76) T (77) T (78) T (79) T (80) T (81) T (82)                                                                                                                                                                                                                                                                                                                                                                                        \
                              T (83) T (84) T (85) T (86) T (87) T (88)                                                                                                                                                                                                                                                                                                                                                                                           \
                                  T (89) T (90) T (91)                                                                                                                                                                                                                                                                                                                                                                                                            \
                                      T (92) T (93) T (94) T (95) T (96) T (97) T (98) T (99) T (100) T (101) T (102) T (103) T (104) T (105) T (106) T (107) T (108) T (109) T (110) T (111) T (112) T (113) T (114) T (115) T (116) T (117) T (118) T (119) T (120) T (121) T (122) T (123) T (124) T (125) T (126) T (127) T (128) T (129) T (130) T (131) T (132) T (133) T (134) T (135) T (136) T (137) T (138) T (139) T (140) T (141) T (142) T (143) T ( \
                                          144) T (145)                                                                                                                                                                                                                                                                                                                                                                                                            \
                                          T (                                                                                                                                                                                                                                                                                                                                                                                                                     \
                                              146) T (147)                                                                                                                                                                                                                                                                                                                                                                                                        \
                                              T (                                                                                                                                                                                                                                                                                                                                                                                                                 \
                                                  148) T (149)                                                                                                                                                                                                                                                                                                                                                                                                    \
                                                  T (                                                                                                                                                                                                                                                                                                                                                                                                             \
                                                      150) T (151)                                                                                                                                                                                                                                                                                                                                                                                                \
                                                      T (                                                                                                                                                                                                                                                                                                                                                                                                         \
                                                          152) T (153)                                                                                                                                                                                                                                                                                                                                                                                            \
                                                          T (                                                                                                                                                                                                                                                                                                                                                                                                     \
                                                              154) T (155)                                                                                                                                                                                                                                                                                                                                                                                        \
                                                              T (                                                                                                                                                                                                                                                                                                                                                                                                 \
                                                                  156) T (157)                                                                                                                                                                                                                                                                                                                                                                                    \
                                                                  T (                                                                                                                                                                                                                                                                                                                                                                                             \
                                                                      158) T (159)                                                                                                                                                                                                                                                                                                                                                                                \
                                                                      T (                                                                                                                                                                                                                                                                                                                                                                                         \
                                                                          160) T (161)                                                                                                                                                                                                                                                                                                                                                                            \
                                                                          T (                                                                                                                                                                                                                                                                                                                                                                                     \
                                                                              162) T (163)                                                                                                                                                                                                                                                                                                                                                                        \
                                                                              T (                                                                                                                                                                                                                                                                                                                                                                                 \
                                                                                  164) T (165)                                                                                                                                                                                                                                                                                                                                                                    \
                                                                                  T (                                                                                                                                                                                                                                                                                                                                                                             \
                                                                                      166) T (167)                                                                                                                                                                                                                                                                                                                                                                \
                                                                                      T (                                                                                                                                                                                                                                                                                                                                                                         \
                                                                                          168) T (169)                                                                                                                                                                                                                                                                                                                                                            \
                                                                                          T (                                                                                                                                                                                                                                                                                                                                                                     \
                                                                                              170) T (171)                                                                                                                                                                                                                                                                                                                                                        \
                                                                                              T (                                                                                                                                                                                                                                                                                                                                                                 \
                                                                                                  172) T (173)                                                                                                                                                                                                                                                                                                                                                    \
                                                                                                  T (                                                                                                                                                                                                                                                                                                                                                             \
                                                                                                      174) T (175)                                                                                                                                                                                                                                                                                                                                                \
                                                                                                      T (                                                                                                                                                                                                                                                                                                                                                         \
                                                                                                          176) T (177)                                                                                                                                                                                                                                                                                                                                            \
                                                                                                          T (                                                                                                                                                                                                                                                                                                                                                     \
                                                                                                              178) T (179)                                                                                                                                                                                                                                                                                                                                        \
                                                                                                              T (180)                                                                                                                                                                                                                                                                                                                                             \
                                                                                                                  T (                                                                                                                                                                                                                                                                                                                                             \
                                                                                                                      181) T (182) T (183) T (184) T (185) T (186) T (187) T (188) T (189) T (190) T (191) T (192) T (193) T (194) T (195) T (196) T (197) T (198) T (199) T (200) T (201) T (202) T (203) T (204) T (205) T (206) T (207) T (208) T (209) T (210) T (211)                                                                                        \
                                                                                                                      T (212) T (                                                                                                                                                                                                                                                                                                                                 \
                                                                                                                          213)                                                                                                                                                                                                                                                                                                                                    \
                                                                                                                          T (214)                                                                                                                                                                                                                                                                                                                                 \
                                                                                                                              T (215)                                                                                                                                                                                                                                                                                                                             \
                                                                                                                                  T (216) T (217) T (218) T (219) T (220) T (221) T (222) T (223) T (224) T (225) T (226) T (227) T (228) T (229) T (230) T (231) T (232) T (233) T (234) T (235) T (236) T (237) T (238) T (239) T (240) T (241) T (242) T (243) T (244) T (                                                                                     \
                                                                                                                                      245) T (246)                                                                                                                                                                                                                                                                                                                \
                                                                                                                                      T (247) T (248) T (                                                                                                                                                                                                                                                                                                         \
                                                                                                                                          249) T (250)                                                                                                                                                                                                                                                                                                            \
                                                                                                                                          T (                                                                                                                                                                                                                                                                                                                     \
                                                                                                                                              251) T (252)                                                                                                                                                                                                                                                                                                        \
                                                                                                                                              T (253)                                                                                                                                                                                                                                                                                                             \
                                                                                                                                                  T (254)                                                                                                                                                                                                                                                                                                         \
                                                                                                                                                      T (255)

template <typename E, enum_subtype S, std::size_t Size, int Min, std::size_t I>
constexpr void
valid_count (bool *valid, std::size_t &count) noexcept
{
#define MAGIC_ENUM_V(O)                                                       \
  if constexpr ((I + O) < Size)                                               \
    {                                                                         \
      if constexpr (is_valid<E, ualue<E, Min, S> (I + O)> ())                 \
        {                                                                     \
          valid[I + O] = true;                                                \
          ++count;                                                            \
        }                                                                     \
    }

  MAGIC_ENUM_FOR_EACH_256 (MAGIC_ENUM_V)

  if constexpr ((I + 256) < Size)
    {
      valid_count<E, S, Size, Min, I + 256> (valid, count);
    }
#undef MAGIC_ENUM_V
}

template <std::size_t N> struct valid_count_t
{
  std::size_t count = 0;
  bool valid[N] = {};
};

template <typename E, enum_subtype S, std::size_t Size, int Min>
constexpr auto
valid_count () noexcept
{
  valid_count_t<Size> vc;
  valid_count<E, S, Size, Min, 0> (vc.valid, vc.count);
  return vc;
}

template <typename E, enum_subtype S, std::size_t Size, int Min>
constexpr auto
values () noexcept
{
  constexpr auto vc = valid_count<E, S, Size, Min> ();

  if constexpr (vc.count > 0)
    {
#if defined(MAGIC_ENUM_ARRAY_CONSTEXPR)
      std::array<E, vc.count> values = {};
#else
      E values[vc.count] = {};
#endif
      for (std::size_t i = 0, v = 0; v < vc.count; ++i)
        {
          if (vc.valid[i])
            {
              values[v++] = value<E, Min, S> (i);
            }
        }
#if defined(MAGIC_ENUM_ARRAY_CONSTEXPR)
      return values;
#else
      return to_array (values, std::make_index_sequence<vc.count>{});
#endif
    }
  else
    {
      return std::array<E, 0>{};
    }
}

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
constexpr auto
values () noexcept
{
  constexpr auto min = reflected_min<E, S> ();
  constexpr auto max = reflected_max<E, S> ();
  constexpr auto range_size = max - min + 1;
  static_assert (range_size > 0,
                 "magic_enum::enum_range requires valid size.");

  return values<E, S, range_size, min> ();
}

template <typename E, typename U = std::underlying_type_t<E>>
constexpr enum_subtype
subtype (std::true_type) noexcept
{
  if constexpr (std::is_same_v<U, bool>)
    { // bool special case
      return enum_subtype::common;
    }
  else if constexpr (has_is_flags<E>::value)
    {
      return customize::enum_range<E>::is_flags ? enum_subtype::flags
                                                : enum_subtype::common;
    }
  else
    {
      return enum_subtype::common;
    }
}

template <typename T>
constexpr enum_subtype
subtype (std::false_type) noexcept
{
  // For non-enum type return default common subtype.
  return enum_subtype::common;
}

template <typename E, typename D = std::decay_t<E>>
inline constexpr auto subtype_v = subtype<D> (std::is_enum<D>{});

template <typename E, enum_subtype S>
inline constexpr auto values_v = values<E, S> ();

template <typename E, enum_subtype S, typename D = std::decay_t<E>>
using values_t = decltype ((values_v<D, S>));

template <typename E, enum_subtype S>
inline constexpr auto count_v = values_v<E, S>.size ();

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
inline constexpr auto min_v
    = (count_v<E, S> > 0) ? static_cast<U> (values_v<E, S>.front ()) : U{ 0 };

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
inline constexpr auto max_v
    = (count_v<E, S> > 0) ? static_cast<U> (values_v<E, S>.back ()) : U{ 0 };

template <typename E, enum_subtype S, std::size_t... I>
constexpr auto
names (std::index_sequence<I...>) noexcept
{
  constexpr auto names = std::array<string_view, sizeof...(I)>{
    { enum_name_v<E, values_v<E, S>[I]>.str ()... }
  };
  return names;
}

template <typename E, enum_subtype S>
inline constexpr auto names_v
    = names<E, S> (std::make_index_sequence<count_v<E, S>>{});

template <typename E, enum_subtype S, typename D = std::decay_t<E>>
using names_t = decltype ((names_v<D, S>));

template <typename E, enum_subtype S, std::size_t... I>
constexpr auto
entries (std::index_sequence<I...>) noexcept
{
  constexpr auto entries = std::array<std::pair<E, string_view>, sizeof...(I)>{
    { { values_v<E, S>[I], enum_name_v<E, values_v<E, S>[I]>.str () }... }
  };
  return entries;
}

template <typename E, enum_subtype S>
inline constexpr auto entries_v
    = entries<E, S> (std::make_index_sequence<count_v<E, S>>{});

template <typename E, enum_subtype S, typename D = std::decay_t<E>>
using entries_t = decltype ((entries_v<D, S>));

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
constexpr bool
is_sparse () noexcept
{
  if constexpr (count_v<E, S> == 0)
    {
      return false;
    }
  else if constexpr (std::is_same_v<U, bool>)
    { // bool special case
      return false;
    }
  else
    {
      constexpr auto max
          = (S == enum_subtype::flags) ? log2 (max_v<E, S>) : max_v<E, S>;
      constexpr auto min
          = (S == enum_subtype::flags) ? log2 (min_v<E, S>) : min_v<E, S>;
      constexpr auto range_size = max - min + 1;

      return range_size != count_v<E, S>;
    }
}

template <typename E, enum_subtype S = subtype_v<E>>
inline constexpr bool is_sparse_v = is_sparse<E, S> ();

template <typename E, enum_subtype S>
struct is_reflected
#if defined(MAGIC_ENUM_NO_CHECK_REFLECTED_ENUM)
    : std::true_type
{
};
#else
    : std::bool_constant<std::is_enum_v<E> && (count_v<E, S> != 0)>
{
};
#endif

template <typename E, enum_subtype S>
inline constexpr bool is_reflected_v = is_reflected<std::decay_t<E>, S>{};

template <bool, typename R> struct enable_if_enum
{
};

template <typename R> struct enable_if_enum<true, R>
{
  using type = R;
  static_assert (
      supported<R>::value,
      "magic_enum unsupported compiler "
      "(https://github.com/Neargye/magic_enum#compiler-compatibility).");
};

template <typename T, typename R, typename BinaryPredicate = std::equal_to<>,
          typename D = std::decay_t<T>>
using enable_if_t = typename enable_if_enum<
    std::is_enum_v<D>
        && std::is_invocable_r_v<bool, BinaryPredicate, char_type, char_type>,
    R>::type;

template <typename T,
          std::enable_if_t<std::is_enum_v<std::decay_t<T>>, int> = 0>
using enum_concept = T;

template <typename T, bool = std::is_enum_v<T>>
struct is_scoped_enum : std::false_type
{
};

template <typename T>
struct is_scoped_enum<T, true>
    : std::bool_constant<!std::is_convertible_v<T, std::underlying_type_t<T>>>
{
};

template <typename T, bool = std::is_enum_v<T>>
struct is_unscoped_enum : std::false_type
{
};

template <typename T>
struct is_unscoped_enum<T, true>
    : std::bool_constant<std::is_convertible_v<T, std::underlying_type_t<T>>>
{
};

template <typename T, bool = std::is_enum_v<std::decay_t<T>>>
struct underlying_type
{
};

template <typename T>
struct underlying_type<T, true> : std::underlying_type<std::decay_t<T>>
{
};

#if defined(MAGIC_ENUM_ENABLE_HASH) || defined(MAGIC_ENUM_ENABLE_HASH_SWITCH)

template <typename Value, typename = void> struct constexpr_hash_t;

template <typename Value>
struct constexpr_hash_t<Value, std::enable_if_t<is_enum_v<Value>>>
{
  constexpr auto
  operator() (Value value) const noexcept
  {
    using U = typename underlying_type<Value>::type;
    if constexpr (std::is_same_v<U, bool>)
      { // bool special case
        return static_cast<std::size_t> (value);
      }
    else
      {
        return static_cast<U> (value);
      }
  }
  using secondary_hash = constexpr_hash_t;
};

template <typename Value>
struct constexpr_hash_t<Value,
                        std::enable_if_t<std::is_same_v<Value, string_view>>>
{
  static constexpr std::uint32_t crc_table[256]{
    0x00000000L, 0x77073096L, 0xee0e612cL, 0x990951baL, 0x076dc419L,
    0x706af48fL, 0xe963a535L, 0x9e6495a3L, 0x0edb8832L, 0x79dcb8a4L,
    0xe0d5e91eL, 0x97d2d988L, 0x09b64c2bL, 0x7eb17cbdL, 0xe7b82d07L,
    0x90bf1d91L, 0x1db71064L, 0x6ab020f2L, 0xf3b97148L, 0x84be41deL,
    0x1adad47dL, 0x6ddde4ebL, 0xf4d4b551L, 0x83d385c7L, 0x136c9856L,
    0x646ba8c0L, 0xfd62f97aL, 0x8a65c9ecL, 0x14015c4fL, 0x63066cd9L,
    0xfa0f3d63L, 0x8d080df5L, 0x3b6e20c8L, 0x4c69105eL, 0xd56041e4L,
    0xa2677172L, 0x3c03e4d1L, 0x4b04d447L, 0xd20d85fdL, 0xa50ab56bL,
    0x35b5a8faL, 0x42b2986cL, 0xdbbbc9d6L, 0xacbcf940L, 0x32d86ce3L,
    0x45df5c75L, 0xdcd60dcfL, 0xabd13d59L, 0x26d930acL, 0x51de003aL,
    0xc8d75180L, 0xbfd06116L, 0x21b4f4b5L, 0x56b3c423L, 0xcfba9599L,
    0xb8bda50fL, 0x2802b89eL, 0x5f058808L, 0xc60cd9b2L, 0xb10be924L,
    0x2f6f7c87L, 0x58684c11L, 0xc1611dabL, 0xb6662d3dL, 0x76dc4190L,
    0x01db7106L, 0x98d220bcL, 0xefd5102aL, 0x71b18589L, 0x06b6b51fL,
    0x9fbfe4a5L, 0xe8b8d433L, 0x7807c9a2L, 0x0f00f934L, 0x9609a88eL,
    0xe10e9818L, 0x7f6a0dbbL, 0x086d3d2dL, 0x91646c97L, 0xe6635c01L,
    0x6b6b51f4L, 0x1c6c6162L, 0x856530d8L, 0xf262004eL, 0x6c0695edL,
    0x1b01a57bL, 0x8208f4c1L, 0xf50fc457L, 0x65b0d9c6L, 0x12b7e950L,
    0x8bbeb8eaL, 0xfcb9887cL, 0x62dd1ddfL, 0x15da2d49L, 0x8cd37cf3L,
    0xfbd44c65L, 0x4db26158L, 0x3ab551ceL, 0xa3bc0074L, 0xd4bb30e2L,
    0x4adfa541L, 0x3dd895d7L, 0xa4d1c46dL, 0xd3d6f4fbL, 0x4369e96aL,
    0x346ed9fcL, 0xad678846L, 0xda60b8d0L, 0x44042d73L, 0x33031de5L,
    0xaa0a4c5fL, 0xdd0d7cc9L, 0x5005713cL, 0x270241aaL, 0xbe0b1010L,
    0xc90c2086L, 0x5768b525L, 0x206f85b3L, 0xb966d409L, 0xce61e49fL,
    0x5edef90eL, 0x29d9c998L, 0xb0d09822L, 0xc7d7a8b4L, 0x59b33d17L,
    0x2eb40d81L, 0xb7bd5c3bL, 0xc0ba6cadL, 0xedb88320L, 0x9abfb3b6L,
    0x03b6e20cL, 0x74b1d29aL, 0xead54739L, 0x9dd277afL, 0x04db2615L,
    0x73dc1683L, 0xe3630b12L, 0x94643b84L, 0x0d6d6a3eL, 0x7a6a5aa8L,
    0xe40ecf0bL, 0x9309ff9dL, 0x0a00ae27L, 0x7d079eb1L, 0xf00f9344L,
    0x8708a3d2L, 0x1e01f268L, 0x6906c2feL, 0xf762575dL, 0x806567cbL,
    0x196c3671L, 0x6e6b06e7L, 0xfed41b76L, 0x89d32be0L, 0x10da7a5aL,
    0x67dd4accL, 0xf9b9df6fL, 0x8ebeeff9L, 0x17b7be43L, 0x60b08ed5L,
    0xd6d6a3e8L, 0xa1d1937eL, 0x38d8c2c4L, 0x4fdff252L, 0xd1bb67f1L,
    0xa6bc5767L, 0x3fb506ddL, 0x48b2364bL, 0xd80d2bdaL, 0xaf0a1b4cL,
    0x36034af6L, 0x41047a60L, 0xdf60efc3L, 0xa867df55L, 0x316e8eefL,
    0x4669be79L, 0xcb61b38cL, 0xbc66831aL, 0x256fd2a0L, 0x5268e236L,
    0xcc0c7795L, 0xbb0b4703L, 0x220216b9L, 0x5505262fL, 0xc5ba3bbeL,
    0xb2bd0b28L, 0x2bb45a92L, 0x5cb36a04L, 0xc2d7ffa7L, 0xb5d0cf31L,
    0x2cd99e8bL, 0x5bdeae1dL, 0x9b64c2b0L, 0xec63f226L, 0x756aa39cL,
    0x026d930aL, 0x9c0906a9L, 0xeb0e363fL, 0x72076785L, 0x05005713L,
    0x95bf4a82L, 0xe2b87a14L, 0x7bb12baeL, 0x0cb61b38L, 0x92d28e9bL,
    0xe5d5be0dL, 0x7cdcefb7L, 0x0bdbdf21L, 0x86d3d2d4L, 0xf1d4e242L,
    0x68ddb3f8L, 0x1fda836eL, 0x81be16cdL, 0xf6b9265bL, 0x6fb077e1L,
    0x18b74777L, 0x88085ae6L, 0xff0f6a70L, 0x66063bcaL, 0x11010b5cL,
    0x8f659effL, 0xf862ae69L, 0x616bffd3L, 0x166ccf45L, 0xa00ae278L,
    0xd70dd2eeL, 0x4e048354L, 0x3903b3c2L, 0xa7672661L, 0xd06016f7L,
    0x4969474dL, 0x3e6e77dbL, 0xaed16a4aL, 0xd9d65adcL, 0x40df0b66L,
    0x37d83bf0L, 0xa9bcae53L, 0xdebb9ec5L, 0x47b2cf7fL, 0x30b5ffe9L,
    0xbdbdf21cL, 0xcabac28aL, 0x53b39330L, 0x24b4a3a6L, 0xbad03605L,
    0xcdd70693L, 0x54de5729L, 0x23d967bfL, 0xb3667a2eL, 0xc4614ab8L,
    0x5d681b02L, 0x2a6f2b94L, 0xb40bbe37L, 0xc30c8ea1L, 0x5a05df1bL,
    0x2d02ef8dL
  };
  constexpr std::uint32_t
  operator() (string_view value) const noexcept
  {
    auto crc = static_cast<std::uint32_t> (0xffffffffL);
    for (const auto c : value)
      {
        crc = (crc >> 8)
              ^ crc_table[(crc ^ static_cast<std::uint32_t> (c)) & 0xff];
      }
    return crc ^ 0xffffffffL;
  }

  struct secondary_hash
  {
    constexpr std::uint32_t
    operator() (string_view value) const noexcept
    {
      auto acc = static_cast<std::uint64_t> (2166136261ULL);
      for (const auto c : value)
        {
          acc = ((acc ^ static_cast<std::uint64_t> (c))
                 * static_cast<std::uint64_t> (16777619ULL))
                & (std::numeric_limits<std::uint32_t>::max) ();
        }
      return static_cast<std::uint32_t> (acc);
    }
  };
};

template <typename Hash> inline constexpr Hash hash_v{};

template <auto *GlobValues, typename Hash>
constexpr auto
calculate_cases (std::size_t Page) noexcept
{
  constexpr std::array values = *GlobValues;
  constexpr std::size_t size = values.size ();

  using switch_t
      = std::invoke_result_t<Hash, typename decltype (values)::value_type>;
  static_assert (std::is_integral_v<switch_t>
                 && !std::is_same_v<switch_t, bool>);
  const std::size_t values_to
      = (std::min)(static_cast<std::size_t> (256), size - Page);

  std::array<switch_t, 256> result{};
  auto fill = result.begin ();
  {
    auto first = values.begin () + static_cast<std::ptrdiff_t> (Page);
    auto last
        = values.begin () + static_cast<std::ptrdiff_t> (Page + values_to);
    while (first != last)
      {
        *fill++ = hash_v<Hash> (*first++);
      }
  }

  // dead cases, try to avoid case collisions
  for (switch_t last_value = result[values_to - 1];
       fill != result.end ()
       && last_value != (std::numeric_limits<switch_t>::max) ();
       *fill++ = ++last_value)
    {
    }

  {
    auto it = result.begin ();
    auto last_value = (std::numeric_limits<switch_t>::min) ();
    for (; fill != result.end (); *fill++ = last_value++)
      {
        while (last_value == *it)
          {
            ++last_value, ++it;
          }
      }
  }

  return result;
}

template <typename R, typename F, typename... Args>
constexpr R
invoke_r (F &&f, Args &&...args) noexcept (
    std::is_nothrow_invocable_r_v<R, F, Args...>)
{
  if constexpr (std::is_void_v<R>)
    {
      std::forward<F> (f) (std::forward<Args> (args)...);
    }
  else
    {
      return static_cast<R> (
          std::forward<F> (f) (std::forward<Args> (args)...));
    }
}

enum class case_call_t
{
  index,
  value
};

template <typename T = void>
inline constexpr auto default_result_type_lambda
    = [] () noexcept (std::is_nothrow_default_constructible_v<T>)
  { return T{}; };

template <>
inline constexpr auto default_result_type_lambda<void> = [] () noexcept {};

template <auto *Arr, typename Hash>
constexpr bool
has_duplicate () noexcept
{
  using value_t = std::decay_t<decltype ((*Arr)[0])>;
  using hash_value_t = std::invoke_result_t<Hash, value_t>;
  std::array<hash_value_t, Arr->size ()> hashes{};
  std::size_t size = 0;
  for (auto elem : *Arr)
    {
      hashes[size] = hash_v<Hash> (elem);
      for (auto i = size++; i > 0; --i)
        {
          if (hashes[i] < hashes[i - 1])
            {
              auto tmp = hashes[i];
              hashes[i] = hashes[i - 1];
              hashes[i - 1] = tmp;
            }
          else if (hashes[i] == hashes[i - 1])
            {
              return false;
            }
          else
            {
              break;
            }
        }
    }
  return true;
}

#define MAGIC_ENUM_CASE(val)                                                  \
  case cases[val]:                                                            \
    if constexpr ((val) + Page < size)                                        \
      {                                                                       \
        if (!pred (values[val + Page], searched))                             \
          {                                                                   \
            break;                                                            \
          }                                                                   \
        if constexpr (CallValue == case_call_t::index)                        \
          {                                                                   \
            if constexpr (std::is_invocable_r_v<                              \
                              result_t, Lambda,                               \
                              std::integral_constant<std::size_t,             \
                                                     val + Page>>)            \
              {                                                               \
                return detail::invoke_r<result_t> (                           \
                    std::forward<Lambda> (lambda),                            \
                    std::integral_constant<std::size_t, val + Page>{});       \
              }                                                               \
            else if constexpr (std::is_invocable_v<                           \
                                   Lambda, std::integral_constant<            \
                                               std::size_t, val + Page>>)     \
              {                                                               \
                MAGIC_ENUM_ASSERT (false                                      \
                                   && "magic_enum::detail::constexpr_switch " \
                                      "wrong result type.");                  \
              }                                                               \
          }                                                                   \
        else if constexpr (CallValue == case_call_t::value)                   \
          {                                                                   \
            if constexpr (std::is_invocable_r_v<                              \
                              result_t, Lambda,                               \
                              enum_constant<values[val + Page]>>)             \
              {                                                               \
                return detail::invoke_r<result_t> (                           \
                    std::forward<Lambda> (lambda),                            \
                    enum_constant<values[val + Page]>{});                     \
              }                                                               \
            else if constexpr (std::is_invocable_r_v<                         \
                                   result_t, Lambda,                          \
                                   enum_constant<values[val + Page]>>)        \
              {                                                               \
                MAGIC_ENUM_ASSERT (false                                      \
                                   && "magic_enum::detail::constexpr_switch " \
                                      "wrong result type.");                  \
              }                                                               \
          }                                                                   \
        break;                                                                \
      }                                                                       \
    else                                                                      \
      [[fallthrough]];

template <auto *GlobValues, case_call_t CallValue, std::size_t Page = 0,
          typename Hash = constexpr_hash_t<
              typename std::decay_t<decltype (*GlobValues)>::value_type>,
          typename BinaryPredicate = std::equal_to<>, typename Lambda,
          typename ResultGetterType>
constexpr decltype (auto)
constexpr_switch (
    Lambda &&lambda,
    typename std::decay_t<decltype (*GlobValues)>::value_type searched,
    ResultGetterType &&def, BinaryPredicate &&pred = {})
{
  using result_t = std::invoke_result_t<ResultGetterType>;
  using hash_t = std::conditional_t<has_duplicate<GlobValues, Hash> (), Hash,
                                    typename Hash::secondary_hash>;
  static_assert (
      has_duplicate<GlobValues, hash_t> (),
      "magic_enum::detail::constexpr_switch duplicated hash found, please "
      "report it: https://github.com/Neargye/magic_enum/issues.");
  constexpr std::array values = *GlobValues;
  constexpr std::size_t size = values.size ();
  constexpr std::array cases = calculate_cases<GlobValues, hash_t> (Page);

  switch (hash_v<hash_t> (searched))
    {
      MAGIC_ENUM_FOR_EACH_256 (MAGIC_ENUM_CASE)
    default:
      if constexpr (size > 256 + Page)
        {
          return constexpr_switch<GlobValues, CallValue, Page + 256, Hash> (
              std::forward<Lambda> (lambda), searched,
              std::forward<ResultGetterType> (def));
        }
      break;
    }
  return def ();
}

#undef MAGIC_ENUM_CASE

#endif

} // namespace magic_enum::detail

// Checks is magic_enum supported compiler.
inline constexpr bool is_magic_enum_supported = detail::supported<void>::value;

template <typename T> using Enum = detail::enum_concept<T>;

// Returns true if T is an Unscoped enumeration type.
// Provides the member constant value which is equal to true, if T is an
// [Unscoped
// enumeration](https://en.cppreference.com/w/cpp/language/enum#Unscoped_enumeration)
// type. Otherwise, value is equal to false.
template <typename T> struct is_unscoped_enum : detail::is_unscoped_enum<T>
{
};

template <typename T>
inline constexpr bool is_unscoped_enum_v = is_unscoped_enum<T>::value;

// Returns true if T is a Scoped enumeration type.
// Provides the member constant value which is equal to true, if T is an
// [Scoped
// enumeration](https://en.cppreference.com/w/cpp/language/enum#Scoped_enumerations)
// type. Otherwise, value is equal to false.
template <typename T> struct is_scoped_enum : detail::is_scoped_enum<T>
{
};

template <typename T>
inline constexpr bool is_scoped_enum_v = is_scoped_enum<T>::value;

// If T is a complete enumeration type, provides a member typedef type that
// names the underlying type of T. Otherwise, if T is not an enumeration type,
// there is no member type. Otherwise (T is an incomplete enumeration type),
// the program is ill-formed.
template <typename T> struct underlying_type : detail::underlying_type<T>
{
};

template <typename T>
using underlying_type_t = typename underlying_type<T>::type;

template <auto V> using enum_constant = detail::enum_constant<V>;

// Returns type name of enum.
template <typename E>
[[nodiscard]] constexpr auto
enum_type_name () noexcept -> detail::enable_if_t<E, string_view>
{
  constexpr string_view name = detail::type_name_v<std::decay_t<E>>.str ();
  static_assert (!name.empty (),
                 "magic_enum::enum_type_name enum type does not have a name.");

  return name;
}

// Returns number of enum values.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_count () noexcept -> detail::enable_if_t<E, std::size_t>
{
  return detail::count_v<std::decay_t<E>, S>;
}

// Returns enum value at specified index.
// No bounds checking is performed: the behavior is undefined if index >=
// number of enum values.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_value (std::size_t index) noexcept
    -> detail::enable_if_t<E, std::decay_t<E>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  if constexpr (detail::is_sparse_v<D, S>)
    {
      return MAGIC_ENUM_ASSERT (index < detail::count_v<D, S>),
             detail::values_v<D, S>[index];
    }
  else
    {
      constexpr auto min = (S == detail::enum_subtype::flags)
                               ? detail::log2 (detail::min_v<D, S>)
                               : detail::min_v<D, S>;

      return MAGIC_ENUM_ASSERT (index < detail::count_v<D, S>),
             detail::value<D, min, S> (index);
    }
}

// Returns enum value at specified index.
template <typename E, std::size_t I,
          detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_value () noexcept -> detail::enable_if_t<E, std::decay_t<E>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");
  static_assert (I < detail::count_v<D, S>,
                 "magic_enum::enum_value out of range.");

  return enum_value<D, S> (I);
}

// Returns std::array with enum values, sorted by enum value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_values () noexcept -> detail::enable_if_t<E, detail::values_t<E, S>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  return detail::values_v<D, S>;
}

// Returns integer value from enum value.
template <typename E>
[[nodiscard]] constexpr auto
enum_integer (E value) noexcept -> underlying_type_t<E>
{
  return static_cast<underlying_type_t<E>> (value);
}

// Returns underlying value from enum value.
template <typename E>
[[nodiscard]] constexpr auto
enum_underlying (E value) noexcept -> underlying_type_t<E>
{
  return static_cast<underlying_type_t<E>> (value);
}

// Returns index in enum values from enum value.
// Returns optional with index.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_index (E value) noexcept -> detail::enable_if_t<E, optional<std::size_t>>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  if constexpr (detail::is_sparse_v<D, S>
                || (S == detail::enum_subtype::flags))
    {
#if defined(MAGIC_ENUM_ENABLE_HASH)
      return detail::constexpr_switch<&detail::values_v<D, S>,
                                      detail::case_call_t::index> (
          [] (std::size_t i) { return optional<std::size_t>{ i }; }, value,
          detail::default_result_type_lambda<optional<std::size_t>>);
#else
      for (std::size_t i = 0; i < detail::count_v<D, S>; ++i)
        {
          if (enum_value<D, S> (i) == value)
            {
              return i;
            }
        }
      return {}; // Invalid value or out of range.
#endif
    }
  else
    {
      const auto v = static_cast<U> (value);
      if (v >= detail::min_v<D, S> && v <= detail::max_v<D, S>)
        {
          return static_cast<std::size_t> (v - detail::min_v<D, S>);
        }
      return {}; // Invalid value or out of range.
    }
}

// Returns index in enum values from enum value.
// Returns optional with index.
template <detail::enum_subtype S, typename E>
[[nodiscard]] constexpr auto
enum_index (E value) noexcept -> detail::enable_if_t<E, optional<std::size_t>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  return enum_index<D, S> (value);
}

// Returns index in enum values from static storage enum variable.
template <auto V, detail::enum_subtype S
                  = detail::subtype_v<std::decay_t<decltype (V)>>>
[[nodiscard]] constexpr auto
enum_index () noexcept -> detail::enable_if_t<decltype (V), std::size_t>
{
  using D = std::decay_t<decltype (V)>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");
  constexpr auto index = enum_index<D, S> (V);
  static_assert (index,
                 "magic_enum::enum_index enum value does not have a index.");

  return *index;
}

// Returns name from static storage enum variable.
// This version is much lighter on the compile times and is not restricted to
// the enum_range limitation.
template <auto V>
[[nodiscard]] constexpr auto
enum_name () noexcept -> detail::enable_if_t<decltype (V), string_view>
{
  constexpr string_view name
      = detail::enum_name_v<std::decay_t<decltype (V)>, V>.str ();
  static_assert (!name.empty (),
                 "magic_enum::enum_name enum value does not have a name.");

  return name;
}

// Returns name from enum value.
// If enum value does not have name or value out of range, returns empty
// string.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_name (E value) noexcept -> detail::enable_if_t<E, string_view>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  if (const auto i = enum_index<D, S> (value))
    {
      return detail::names_v<D, S>[*i];
    }
  return detail::static_str<0>{}.str ();
}

// Returns name from enum value.
// If enum value does not have name or value out of range, returns empty
// string.
template <detail::enum_subtype S, typename E>
[[nodiscard]] constexpr auto
enum_name (E value) -> detail::enable_if_t<E, string_view>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  return enum_name<D, S> (value);
}

// Returns std::array with names, sorted by enum value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_names () noexcept -> detail::enable_if_t<E, detail::names_t<E, S>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  return detail::names_v<D, S>;
}

// Returns std::array with pairs (value, name), sorted by enum value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_entries () noexcept -> detail::enable_if_t<E, detail::entries_t<E, S>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  return detail::entries_v<D, S>;
}

// Allows you to write magic_enum::enum_cast<foo>("bar",
// magic_enum::case_insensitive);
inline constexpr auto case_insensitive = detail::case_insensitive<>{};

// Returns enum value from integer value.
// Returns optional with enum value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_cast (underlying_type_t<E> value) noexcept
    -> detail::enable_if_t<E, optional<std::decay_t<E>>>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  if constexpr (detail::is_sparse_v<D, S>
                || (S == detail::enum_subtype::flags))
    {
#if defined(MAGIC_ENUM_ENABLE_HASH)
      return detail::constexpr_switch<&detail::values_v<D, S>,
                                      detail::case_call_t::value> (
          [] (D v) { return optional<D>{ v }; }, static_cast<D> (value),
          detail::default_result_type_lambda<optional<D>>);
#else
      for (std::size_t i = 0; i < detail::count_v<D, S>; ++i)
        {
          if (value
              == static_cast<underlying_type_t<D>> (enum_value<D, S> (i)))
            {
              return static_cast<D> (value);
            }
        }
      return {}; // Invalid value or out of range.
#endif
    }
  else
    {
      if (value >= detail::min_v<D, S> && value <= detail::max_v<D, S>)
        {
          return static_cast<D> (value);
        }
      return {}; // Invalid value or out of range.
    }
}

// Returns enum value from name.
// Returns optional with enum value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>,
          typename BinaryPredicate = std::equal_to<>>
[[nodiscard]] constexpr auto
enum_cast (string_view value,
           [[maybe_unused]] BinaryPredicate p
           = {}) noexcept (detail::is_nothrow_invocable_v<BinaryPredicate>)
    -> detail::enable_if_t<E, optional<std::decay_t<E>>, BinaryPredicate>
{
  using D = std::decay_t<E>;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

#if defined(MAGIC_ENUM_ENABLE_HASH)
  if constexpr (detail::is_default_predicate_v<BinaryPredicate>)
    {
      return detail::constexpr_switch<&detail::names_v<D, S>,
                                      detail::case_call_t::index> (
          [] (std::size_t i)
            { return optional<D>{ detail::values_v<D, S>[i] }; }, value,
          detail::default_result_type_lambda<optional<D>>,
          [&p] (string_view lhs, string_view rhs)
            { return detail::cmp_equal (lhs, rhs, p); });
    }
#endif
  for (std::size_t i = 0; i < detail::count_v<D, S>; ++i)
    {
      if (detail::cmp_equal (value, detail::names_v<D, S>[i], p))
        {
          return enum_value<D, S> (i);
        }
    }
  return {}; // Invalid value or out of range.
}

// Returns true if enum contains value with such value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_contains (E value) noexcept -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;

  return static_cast<bool> (enum_cast<D, S> (static_cast<U> (value)));
}

// Returns true if enum contains value with such value.
template <detail::enum_subtype S, typename E>
[[nodiscard]] constexpr auto
enum_contains (E value) noexcept -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;

  return static_cast<bool> (enum_cast<D, S> (static_cast<U> (value)));
}

// Returns true if enum contains value with such integer value.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_contains (underlying_type_t<E> value) noexcept
    -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;

  return static_cast<bool> (enum_cast<D, S> (value));
}

// Returns true if enum contains enumerator with such name.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>,
          typename BinaryPredicate = std::equal_to<>>
[[nodiscard]] constexpr auto
enum_contains (string_view value,
               BinaryPredicate p
               = {}) noexcept (detail::is_nothrow_invocable_v<BinaryPredicate>)
    -> detail::enable_if_t<E, bool, BinaryPredicate>
{
  using D = std::decay_t<E>;

  return static_cast<bool> (enum_cast<D, S> (value, std::move (p)));
}

// Returns true if the enum integer value is in the range of values that can be
// reflected.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_reflected (underlying_type_t<E> value) noexcept
    -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;

  if constexpr (detail::is_reflected_v<D, S>)
    {
      constexpr auto min = detail::reflected_min<E, S> ();
      constexpr auto max = detail::reflected_max<E, S> ();
      return value >= min && value <= max;
    }
  else
    {
      return false;
    }
}

// Returns true if the enum value is in the range of values that can be
// reflected.
template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_reflected (E value) noexcept -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;

  return enum_reflected<D, S> (static_cast<underlying_type_t<D>> (value));
}

// Returns true if the enum value is in the range of values that can be
// reflected.
template <detail::enum_subtype S, typename E>
[[nodiscard]] constexpr auto
enum_reflected (E value) noexcept -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;

  return enum_reflected<D, S> (value);
}

template <bool AsFlags = true>
inline constexpr auto as_flags
    = AsFlags ? detail::enum_subtype::flags : detail::enum_subtype::common;

template <bool AsCommon = true>
inline constexpr auto as_common
    = AsCommon ? detail::enum_subtype::common : detail::enum_subtype::flags;

namespace bitwise_operators
{

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E
operator~(E rhs) noexcept
{
  return static_cast<E> (~static_cast<underlying_type_t<E>> (rhs));
}

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E
operator| (E lhs, E rhs) noexcept
{
  return static_cast<E> (static_cast<underlying_type_t<E>> (lhs)
                         | static_cast<underlying_type_t<E>> (rhs));
}

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E
operator& (E lhs, E rhs) noexcept
{
  return static_cast<E> (static_cast<underlying_type_t<E>> (lhs)
                         & static_cast<underlying_type_t<E>> (rhs));
}

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E
operator^ (E lhs, E rhs) noexcept
{
  return static_cast<E> (static_cast<underlying_type_t<E>> (lhs)
                         ^ static_cast<underlying_type_t<E>> (rhs));
}

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E &
operator|= (E &lhs, E rhs) noexcept
{
  return lhs = (lhs | rhs);
}

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E &
operator&= (E &lhs, E rhs) noexcept
{
  return lhs = (lhs & rhs);
}

template <typename E, detail::enable_if_t<E, int> = 0>
constexpr E &
operator^= (E &lhs, E rhs) noexcept
{
  return lhs = (lhs ^ rhs);
}

} // namespace magic_enum::bitwise_operators

} // namespace magic_enum

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

#undef MAGIC_ENUM_GET_ENUM_NAME_BUILTIN
#undef MAGIC_ENUM_GET_TYPE_NAME_BUILTIN
#undef MAGIC_ENUM_VS_2017_WORKAROUND
#undef MAGIC_ENUM_ARRAY_CONSTEXPR
#undef MAGIC_ENUM_FOR_EACH_256

#endif // NEARGYE_MAGIC_ENUM_HPP
// Embedded upstream header: magic_enum_containers.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
// Copyright (c) 2022 - 2023 Bela Schaum <schaumb@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_CONTAINERS_HPP
#define NEARGYE_MAGIC_ENUM_CONTAINERS_HPP

// magic_enum.hpp is already embedded above.

#if !defined(MAGIC_ENUM_NO_EXCEPTION)                                         \
    && (defined(__cpp_exceptions) || defined(__EXCEPTIONS)                    \
        || defined(_CPPUNWIND))
#ifndef MAGIC_ENUM_USE_STD_MODULE
#include <stdexcept>
#endif
#define MAGIC_ENUM_THROW(...) throw (__VA_ARGS__)
#else
#ifndef MAGIC_ENUM_USE_STD_MODULE
#include <cstdlib>
#endif
#define MAGIC_ENUM_THROW(...) std::abort ()
#endif

namespace magic_enum::containers
{

namespace detail
{

template <typename T, typename = void>
inline constexpr bool is_transparent_v{};

template <typename T>
inline constexpr bool
    is_transparent_v<T, std::void_t<typename T::is_transparent>>{ true };

template <typename Eq = std::equal_to<>, typename T1, typename T2>
constexpr bool
equal (T1 &&t1, T2 &&t2, Eq &&eq = {})
{
  auto first1 = t1.begin ();
  auto last1 = t1.end ();
  auto first2 = t2.begin ();
  auto last2 = t2.end ();

  for (; first1 != last1; ++first1, ++first2)
    {
      if (first2 == last2 || !eq (*first1, *first2))
        {
          return false;
        }
    }
  return first2 == last2;
}

template <typename Cmp = std::less<>, typename T1, typename T2>
constexpr bool
lexicographical_compare (T1 &&t1, T2 &&t2, Cmp &&cmp = {}) noexcept
{
  auto first1 = t1.begin ();
  auto last1 = t1.end ();
  auto first2 = t2.begin ();
  auto last2 = t2.end ();

  // copied from std::lexicographical_compare
  for (; (first1 != last1) && (first2 != last2); ++first1, (void)++first2)
    {
      if (cmp (*first1, *first2))
        {
          return true;
        }
      if (cmp (*first2, *first1))
        {
          return false;
        }
    }
  return (first1 == last1) && (first2 != last2);
}

template <typename T>
constexpr std::size_t
popcount (T x) noexcept
{
  std::size_t c = 0;
  while (x > 0)
    {
      c += x & 1;
      x >>= 1;
    }
  return c;
}

template <typename Cmp = std::less<>, typename ForwardIt, typename E>
constexpr ForwardIt
lower_bound (ForwardIt first, ForwardIt last, E &&e, Cmp &&comp = {})
{
  auto count = std::distance (first, last);
  for (auto it = first; count > 0;)
    {
      auto step = count / 2;
      std::advance (it, step);
      if (comp (*it, e))
        {
          first = ++it;
          count -= step + 1;
        }
      else
        {
          count = step;
        }
    }
  return first;
}

template <typename Cmp = std::less<>, typename BidirIt, typename E>
constexpr auto
equal_range (BidirIt begin, BidirIt end, E &&e, Cmp &&comp = {})
{
  const auto first = lower_bound (begin, end, e, comp);
  return std::pair{ first, lower_bound (std::make_reverse_iterator (end),
                                        std::make_reverse_iterator (first), e,
                                        [&comp] (auto &&lhs, auto &&rhs)
                                          { return comp (rhs, lhs); })
                               .base () };
}

template <typename E = void, typename Cmp = std::less<E>, typename = void>
class indexing
{
  [[nodiscard]] static constexpr auto
  get_indices () noexcept
  {
    // reverse result index mapping
    std::array<std::size_t, enum_count<E> ()> rev_res{};

    // std::iota
    for (std::size_t i = 0; i < enum_count<E> (); ++i)
      {
        rev_res[i] = i;
      }

    constexpr auto orig_values = enum_values<E> ();
    constexpr Cmp cmp{};

    // ~std::sort
    for (std::size_t i = 0; i < enum_count<E> (); ++i)
      {
        for (std::size_t j = i + 1; j < enum_count<E> (); ++j)
          {
            if (cmp (orig_values[rev_res[j]], orig_values[rev_res[i]]))
              {
                auto tmp = rev_res[i];
                rev_res[i] = rev_res[j];
                rev_res[j] = tmp;
              }
          }
      }

    std::array<E, enum_count<E> ()> sorted_values{};
    // reverse the sorted indices
    std::array<std::size_t, enum_count<E> ()> res{};
    for (std::size_t i = 0; i < enum_count<E> (); ++i)
      {
        res[rev_res[i]] = i;
        sorted_values[i] = orig_values[rev_res[i]];
      }

    return std::pair{ sorted_values, res };
  }

  static constexpr auto indices = get_indices ();

public:
  [[nodiscard]] static constexpr const E *
  begin () noexcept
  {
    return indices.first.data ();
  }

  [[nodiscard]] static constexpr const E *
  end () noexcept
  {
    return indices.first.data () + indices.first.size ();
  }

  [[nodiscard]] static constexpr const E *
  it (std::size_t i) noexcept
  {
    return indices.first.data () + i;
  }

  [[nodiscard]] static constexpr optional<std::size_t>
  at (E val) noexcept
  {
    if (auto i = enum_index (val))
      {
        return indices.second[*i];
      }
    return {};
  }
};

template <typename E, typename Cmp>
class indexing<E, Cmp,
               std::enable_if_t<std::is_enum_v<std::decay_t<E>>
                                && (std::is_same_v<Cmp, std::less<E>>
                                    || std::is_same_v<Cmp, std::less<>>)>>
{
  static constexpr auto &values = enum_values<E> ();

public:
  [[nodiscard]] static constexpr const E *
  begin () noexcept
  {
    return values.data ();
  }

  [[nodiscard]] static constexpr const E *
  end () noexcept
  {
    return values.data () + values.size ();
  }

  [[nodiscard]] static constexpr const E *
  it (std::size_t i) noexcept
  {
    return values.data () + i;
  }

  [[nodiscard]] static constexpr optional<std::size_t>
  at (E val) noexcept
  {
    return enum_index (val);
  }
};

template <typename Cmp> struct indexing<void, Cmp, void>
{
  using is_transparent = std::true_type;

  template <typename E>
  [[nodiscard]] static constexpr optional<std::size_t>
  at (E val) noexcept
  {
    return indexing<E, Cmp>::at (val);
  }
};

template <typename E = void, typename Cmp = std::less<>, typename = void>
struct name_sort_impl
{
  [[nodiscard]] constexpr bool
  operator() (E e1, E e2) const noexcept
  {
    return Cmp{}(enum_name (e1), enum_name (e2));
  }
};

template <typename Cmp> struct name_sort_impl<void, Cmp>
{
  using is_transparent = std::true_type;

  template <typename C = Cmp, typename = void> struct FullCmp : C
  {
  };

  template <typename C>
  struct FullCmp<
      C, std::enable_if_t<!std::is_invocable_v<C, string_view, string_view>
                          && std::is_invocable_v<C, char_type, char_type>>>
  {
    [[nodiscard]] constexpr bool
    operator() (string_view s1, string_view s2) const noexcept
    {
      return lexicographical_compare<C> (s1, s2);
    }
  };

  template <typename E1, typename E2>
  [[nodiscard]] constexpr std::enable_if_t<
      // at least one of need to be an enum type
      (std::is_enum_v<std::decay_t<E1>> || std::is_enum_v<std::decay_t<E2>>) &&
          // if both is enum, only accept if the same enum
          (!std::is_enum_v<std::decay_t<E1>>
           || !std::is_enum_v<std::decay_t<E2>> || std::is_same_v<E1, E2>)
          &&
          // is invocable with comparator
          (std::is_invocable_r_v<
              bool, FullCmp<>,
              std::conditional_t<std::is_enum_v<std::decay_t<E1>>, string_view,
                                 E1>,
              std::conditional_t<std::is_enum_v<std::decay_t<E2>>, string_view,
                                 E2>>),
      bool>
  operator() (E1 e1, E2 e2) const noexcept
  {
    using D1 = std::decay_t<E1>;
    using D2 = std::decay_t<E2>;
    constexpr FullCmp<> cmp{};

    if constexpr (std::is_enum_v<D1> && std::is_enum_v<D2>)
      {
        return cmp (enum_name (e1), enum_name (e2));
      }
    else if constexpr (std::is_enum_v<D1>)
      {
        return cmp (enum_name (e1), e2);
      }
    else /* if constexpr (std::is_enum_v<D2>) */
      {
        return cmp (e1, enum_name (e2));
      }
  }
};

struct raw_access_t
{
};

template <typename Parent, typename Iterator, typename Getter,
          typename Predicate>
struct FilteredIterator
{
  Parent parent;
  Iterator first;
  Iterator last;
  Iterator current;
  Getter getter;
  Predicate predicate;

  using iterator_category = std::bidirectional_iterator_tag;
  using value_type = std::remove_reference_t<
      std::invoke_result_t<Getter, Parent, Iterator>>;
  using difference_type = std::ptrdiff_t;
  using pointer = value_type *;
  using reference = value_type &;

  constexpr FilteredIterator () noexcept = default;
  constexpr FilteredIterator (const FilteredIterator &) = default;
  constexpr FilteredIterator &operator= (const FilteredIterator &) = default;
  constexpr FilteredIterator (FilteredIterator &&) noexcept = default;
  constexpr FilteredIterator &operator= (FilteredIterator &&) noexcept
      = default;

  template <typename OtherParent, typename OtherIterator,
            typename = std::enable_if_t<
                std::is_convertible_v<OtherParent, Parent>
                && std::is_convertible_v<OtherIterator, Iterator>> *>
  constexpr explicit FilteredIterator (
      const FilteredIterator<OtherParent, OtherIterator, Getter, Predicate>
          &other)
      : parent (other.parent), first (other.first), last (other.last),
        current (other.current), getter (other.getter),
        predicate (other.predicate)
  {
  }

  constexpr FilteredIterator (Parent p, Iterator begin, Iterator end,
                              Iterator curr, Getter get = {},
                              Predicate pred = {})
      : parent (p), first (std::move (begin)), last (std::move (end)),
        current (std::move (curr)), getter{ std::move (get) },
        predicate{ std::move (pred) }
  {
    if (current == first && !predicate (parent, current))
      {
        ++*this;
      }
  }

  [[nodiscard]] constexpr reference
  operator* () const
  {
    return getter (parent, current);
  }

  [[nodiscard]] constexpr pointer
  operator->() const
  {
    return std::addressof (**this);
  }

  constexpr FilteredIterator &
  operator++ ()
  {
    do
      {
        ++current;
      }
    while (current != last && !predicate (parent, current));
    return *this;
  }

  [[nodiscard]] constexpr FilteredIterator
  operator++ (int)
  {
    FilteredIterator cp = *this;
    ++*this;
    return cp;
  }

  constexpr FilteredIterator &
  operator-- ()
  {
    do
      {
        --current;
      }
    while (current != first && !predicate (parent, current));
    return *this;
  }

  [[nodiscard]] constexpr FilteredIterator
  operator-- (int)
  {
    FilteredIterator cp = *this;
    --*this;
    return cp;
  }

  [[nodiscard]] friend constexpr bool
  operator== (const FilteredIterator &lhs, const FilteredIterator &rhs)
  {
    return lhs.current == rhs.current;
  }

  [[nodiscard]] friend constexpr bool
  operator!= (const FilteredIterator &lhs, const FilteredIterator &rhs)
  {
    return lhs.current != rhs.current;
  }
};

} // namespace detail

template <typename E = void> using name_less = detail::name_sort_impl<E>;

template <typename E = void>
using name_greater = detail::name_sort_impl<E, std::greater<>>;

using name_less_case_insensitive = detail::name_sort_impl<
    void, magic_enum::detail::case_insensitive<std::less<>>>;

using name_greater_case_insensitive = detail::name_sort_impl<
    void, magic_enum::detail::case_insensitive<std::greater<>>>;

template <typename E = void> using default_indexing = detail::indexing<E>;

template <typename Cmp = std::less<>>
using comparator_indexing = detail::indexing<void, Cmp>;

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                                          ARRAY //
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename E, typename V, typename Index = default_indexing<E>>
struct array
{
  static_assert (std::is_enum_v<E>);
  static_assert (std::is_trivially_constructible_v<Index>);
  static_assert (enum_count<E> () > 0
                 && Index::at (enum_values<E> ().front ()));

  using index_type = Index;
  using container_type = std::array<V, enum_count<E> ()>;

  using value_type = typename container_type::value_type;
  using size_type = typename container_type::size_type;
  using difference_type = typename container_type::difference_type;
  using reference = typename container_type::reference;
  using const_reference = typename container_type::const_reference;
  using pointer = typename container_type::pointer;
  using const_pointer = typename container_type::const_pointer;
  using iterator = typename container_type::iterator;
  using const_iterator = typename container_type::const_iterator;
  using reverse_iterator = typename container_type::reverse_iterator;
  using const_reverse_iterator =
      typename container_type::const_reverse_iterator;

  constexpr reference
  at (E pos)
  {
    if (auto index = index_type::at (pos))
      {
        return a[*index];
      }
    MAGIC_ENUM_THROW (std::out_of_range (
        "magic_enum::containers::array::at Unrecognized position"));
  }

  constexpr const_reference
  at (E pos) const
  {
    if (auto index = index_type::at (pos))
      {
        return a[*index];
      }
    MAGIC_ENUM_THROW (std::out_of_range (
        "magic_enum::containers::array::at: Unrecognized position"));
  }

  [[nodiscard]] constexpr reference
  operator[] (E pos)
  {
    auto i = index_type::at (pos);
    return MAGIC_ENUM_ASSERT (i), a[*i];
  }

  [[nodiscard]] constexpr const_reference
  operator[] (E pos) const
  {
    auto i = index_type::at (pos);
    return MAGIC_ENUM_ASSERT (i), a[*i];
  }

  [[nodiscard]] constexpr reference
  front () noexcept
  {
    return a.front ();
  }

  [[nodiscard]] constexpr const_reference
  front () const noexcept
  {
    return a.front ();
  }

  [[nodiscard]] constexpr reference
  back () noexcept
  {
    return a.back ();
  }

  [[nodiscard]] constexpr const_reference
  back () const noexcept
  {
    return a.back ();
  }

  [[nodiscard]] constexpr pointer
  data () noexcept
  {
    return a.data ();
  }

  [[nodiscard]] constexpr const_pointer
  data () const noexcept
  {
    return a.data ();
  }

  [[nodiscard]] constexpr iterator
  begin () noexcept
  {
    return a.begin ();
  }

  [[nodiscard]] constexpr const_iterator
  begin () const noexcept
  {
    return a.begin ();
  }

  [[nodiscard]] constexpr const_iterator
  cbegin () const noexcept
  {
    return a.cbegin ();
  }

  [[nodiscard]] constexpr iterator
  end () noexcept
  {
    return a.end ();
  }

  [[nodiscard]] constexpr const_iterator
  end () const noexcept
  {
    return a.end ();
  }

  [[nodiscard]] constexpr const_iterator
  cend () const noexcept
  {
    return a.cend ();
  }

  [[nodiscard]] constexpr iterator
  rbegin () noexcept
  {
    return a.rbegin ();
  }

  [[nodiscard]] constexpr const_iterator
  rbegin () const noexcept
  {
    return a.rbegin ();
  }

  [[nodiscard]] constexpr const_iterator
  crbegin () const noexcept
  {
    return a.crbegin ();
  }

  [[nodiscard]] constexpr iterator
  rend () noexcept
  {
    return a.rend ();
  }

  [[nodiscard]] constexpr const_iterator
  rend () const noexcept
  {
    return a.rend ();
  }

  [[nodiscard]] constexpr const_iterator
  crend () const noexcept
  {
    return a.crend ();
  }

  [[nodiscard]] constexpr bool
  empty () const noexcept
  {
    return a.empty ();
  }

  [[nodiscard]] constexpr size_type
  size () const noexcept
  {
    return a.size ();
  }

  [[nodiscard]] constexpr size_type
  max_size () const noexcept
  {
    return a.max_size ();
  }

  constexpr void
  fill (const V &value)
  {
    for (auto &v : a)
      {
        v = value;
      }
  }

  constexpr void
  swap (array &other) noexcept (std::is_nothrow_swappable_v<V>)
  {
    for (std::size_t i = 0; i < a.size (); ++i)
      {
        auto v = std::move (other.a[i]);
        other.a[i] = std::move (a[i]);
        a[i] = std::move (v);
      }
  }

  [[nodiscard]] friend constexpr bool
  operator== (const array &a1, const array &a2)
  {
    return detail::equal (a1, a2);
  }

  [[nodiscard]] friend constexpr bool
  operator!= (const array &a1, const array &a2)
  {
    return !detail::equal (a1, a2);
  }

  [[nodiscard]] friend constexpr bool
  operator< (const array &a1, const array &a2)
  {
    return detail::lexicographical_compare (a1, a2);
  }

  [[nodiscard]] friend constexpr bool
  operator<= (const array &a1, const array &a2)
  {
    return !detail::lexicographical_compare (a2, a1);
  }

  [[nodiscard]] friend constexpr bool
  operator> (const array &a1, const array &a2)
  {
    return detail::lexicographical_compare (a2, a1);
  }

  [[nodiscard]] friend constexpr bool
  operator>= (const array &a1, const array &a2)
  {
    return !detail::lexicographical_compare (a1, a2);
  }

  container_type a;
};

namespace detail
{

template <typename E, typename T, std::size_t N, std::size_t... I>
constexpr array<E, std::remove_cv_t<T>>
to_array_impl (T (&a)[N], std::index_sequence<I...>)
{
  return { { a[I]... } };
}

template <typename E, typename T, std::size_t N, std::size_t... I>
constexpr array<E, std::remove_cv_t<T>>
to_array_impl (T (&&a)[N], std::index_sequence<I...>)
{
  return { { std::move (a[I])... } };
}

} // namespace detail

template <typename E, typename T, std::size_t N>
constexpr std::enable_if_t<(enum_count<E> () == N),
                           array<E, std::remove_cv_t<T>>>
to_array (T (&a)[N])
{
  return detail::to_array_impl<E> (a, std::make_index_sequence<N>{});
}

template <typename E, typename T, std::size_t N>
constexpr std::enable_if_t<(enum_count<E> () == N),
                           array<E, std::remove_cv_t<T>>>
to_array (T (&&a)[N])
{
  return detail::to_array_impl<E> (std::move (a),
                                   std::make_index_sequence<N>{});
}

template <typename E, typename... Ts>
constexpr std::enable_if_t<
    (enum_count<E> () == sizeof...(Ts)),
    array<E, std::remove_cv_t<std::common_type_t<Ts...>>>>
make_array (Ts &&...ts)
{
  return { { std::forward<Ts> (ts)... } };
}

inline constexpr detail::raw_access_t raw_access{};

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                                         BITSET //
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename E, typename Index = default_indexing<E>> class bitset
{
  // LibDSL: keep optional string facilities dependent on E.
  using string
      = std::conditional_t<std::is_enum_v<E>, magic_enum::string, void>;
  using string_view
      = std::conditional_t<std::is_enum_v<E>, magic_enum::string_view, void>;
  static_assert (std::is_enum_v<E>);
  static_assert (std::is_trivially_constructible_v<Index>);
  static_assert (enum_count<E> () > 0
                 && Index::at (enum_values<E> ().front ()));

  using base_type = std::conditional_t<
      enum_count<E> () <= 8, std::uint_least8_t,
      std::conditional_t<
          enum_count<E> () <= 16, std::uint_least16_t,
          std::conditional_t<enum_count<E> () <= 32, std::uint_least32_t,
                             std::uint_least64_t>>>;

  static constexpr std::size_t bits_per_base = sizeof (base_type) * 8;
  static constexpr std::size_t base_type_count
      = (enum_count<E> () > 0 ? (enum_count<E> () - 1) / bits_per_base + 1
                              : 0);
  static constexpr std::size_t not_interested
      = base_type_count * bits_per_base - enum_count<E> ();
  static constexpr base_type last_value_max
      = (base_type{ 1 } << (bits_per_base - not_interested)) - 1;

  template <typename parent_t = bitset *> class reference_impl
  {
    friend class bitset;

    parent_t parent;
    std::size_t num_index;
    base_type bit_index;

    constexpr reference_impl (parent_t p, std::size_t i) noexcept
        : reference_impl (p,
                          std::pair{ i / bits_per_base,
                                     base_type{ 1 } << (i % bits_per_base) })
    {
    }

    constexpr reference_impl (parent_t p,
                              std::pair<std::size_t, base_type> i) noexcept
        : parent (p), num_index (std::get<0> (i)), bit_index (std::get<1> (i))
    {
    }

  public:
    constexpr reference_impl &
    operator= (bool v) noexcept
    {
      if (v)
        {
          parent->a[num_index] |= bit_index;
        }
      else
        {
          parent->a[num_index] &= ~bit_index;
        }
      return *this;
    }

    constexpr reference_impl &
    operator= (const reference_impl &v) noexcept
    {
      if (this == &v)
        {
          return *this;
        }
      *this = static_cast<bool> (v);
      return *this;
    }

    [[nodiscard]] constexpr
    operator bool () const noexcept
    {
      return (parent->a[num_index] & bit_index) > 0;
    }

    [[nodiscard]] constexpr bool
    operator~() const noexcept
    {
      return !static_cast<bool> (*this);
    }

    constexpr reference_impl &
    flip () noexcept
    {
      *this = ~*this;
      return *this;
    }
  };

  template <typename T>
  [[nodiscard]] constexpr T
  to_ (detail::raw_access_t) const
  {
    T res{};
    T flag{ 1 };
    for (std::size_t i = 0; i < size (); ++i, flag <<= 1)
      {
        if (const_reference{ this, i })
          {
            if (i >= sizeof (T) * 8)
              {
                MAGIC_ENUM_THROW (std::overflow_error (
                    "magic_enum::containers::bitset::to: Cannot represent "
                    "enum in this type"));
              }
            res |= flag;
          }
      }
    return res;
  }

public:
  using index_type = Index;
  using container_type = std::array<base_type, base_type_count>;
  using reference = reference_impl<>;
  using const_reference = reference_impl<const bitset *>;

  constexpr explicit bitset (detail::raw_access_t = raw_access) noexcept
      : a{ {} }
  {
  }

  constexpr explicit bitset (detail::raw_access_t, unsigned long long val)
      : a{ {} }
  {
    unsigned long long bit{ 1 };
    for (std::size_t i = 0; i < (sizeof (val) * 8); ++i, bit <<= 1)
      {
        if ((val & bit) > 0)
          {
            if (i >= enum_count<E> ())
              {
                MAGIC_ENUM_THROW (std::out_of_range (
                    "magic_enum::containers::bitset::constructor: Upper bit "
                    "set in raw number"));
              }

            reference{ this, i } = true;
          }
      }
  }

  constexpr explicit bitset (detail::raw_access_t, string_view sv,
                             std::size_t pos = 0,
                             std::size_t n = string_view::npos,
                             char_type zero = static_cast<char_type> ('0'),
                             char_type one = static_cast<char_type> ('1'))
      : a{ {} }
  {
    std::size_t i = 0;
    for (auto c : sv.substr (pos, n))
      {
        if (c == one)
          {
            if (i >= enum_count<E> ())
              {
                MAGIC_ENUM_THROW (std::out_of_range (
                    "magic_enum::containers::bitset::constructor: Upper bit "
                    "set in raw string"));
              }
            reference{ this, i } = true;
          }
        else if (c != zero)
          {
            MAGIC_ENUM_THROW (std::invalid_argument (
                "magic_enum::containers::bitset::constructor: Unrecognized "
                "character in raw string"));
          }
        ++i;
      }
  }

  constexpr explicit bitset (detail::raw_access_t, const char_type *str,
                             std::size_t n = ~std::size_t{ 0 },
                             char_type zero = static_cast<char_type> ('0'),
                             char_type one = static_cast<char_type> ('1'))
      : bitset (
            string_view{
                str,
                (std::min)(std::char_traits<char_type>::length (str), n) },
            0, n, zero, one)
  {
  }

  constexpr bitset (std::initializer_list<E> starters) : a{ {} }
  {
    if constexpr (magic_enum::detail::subtype_v<E>
                  == magic_enum::detail::enum_subtype::flags)
      {
        for (auto &f : starters)
          {
            *this |= bitset (f);
          }
      }
    else
      {
        for (auto &f : starters)
          {
            set (f);
          }
      }
  }
  template <
      typename V,
      std::enable_if_t<std::is_same_v<V, E>
                           && magic_enum::detail::subtype_v<V>
                                  == magic_enum::detail::enum_subtype::flags,
                       int> = 0>
  constexpr explicit bitset (V starter) : a{ {} }
  {
    auto u = enum_underlying (starter);
    for (E v : enum_values<E> ())
      {
        if (auto ul = enum_underlying (v); (ul & u) != 0)
          {
            u &= ~ul;
            (*this)[v] = true;
          }
      }
    if (u != 0)
      {
        MAGIC_ENUM_THROW (std::invalid_argument (
            "magic_enum::containers::bitset::constructor: Unrecognized enum "
            "value in flag"));
      }
  }

  template <typename Cmp = std::equal_to<>>
  constexpr explicit bitset (string_view sv, Cmp &&cmp = {},
                             char_type sep = static_cast<char_type> ('|'))
  {
    for (std::size_t to = 0;
         (to = magic_enum::detail::find (sv, sep)) != string_view::npos;
         sv.remove_prefix (to + 1))
      {
        if (auto v = enum_cast<E> (sv.substr (0, to), cmp))
          {
            set (*v);
          }
        else
          {
            MAGIC_ENUM_THROW (std::invalid_argument (
                "magic_enum::containers::bitset::constructor: Unrecognized "
                "enum value in string"));
          }
      }
    if (!sv.empty ())
      {
        if (auto v = enum_cast<E> (sv, cmp))
          {
            set (*v);
          }
        else
          {
            MAGIC_ENUM_THROW (std::invalid_argument (
                "magic_enum::containers::bitset::constructor: Unrecognized "
                "enum value in string"));
          }
      }
  }

  [[nodiscard]] friend constexpr bool
  operator== (const bitset &lhs, const bitset &rhs) noexcept
  {
    return detail::equal (lhs.a, rhs.a);
  }

  [[nodiscard]] friend constexpr bool
  operator!= (const bitset &lhs, const bitset &rhs) noexcept
  {
    return !detail::equal (lhs.a, rhs.a);
  }

  [[nodiscard]] constexpr bool
  operator[] (E pos) const
  {
    auto i = index_type::at (pos);
    return MAGIC_ENUM_ASSERT (i),
           static_cast<bool> (const_reference (this, *i));
  }

  [[nodiscard]] constexpr reference
  operator[] (E pos)
  {
    auto i = index_type::at (pos);
    return MAGIC_ENUM_ASSERT (i), reference{ this, *i };
  }

  constexpr bool
  test (E pos) const
  {
    if (auto i = index_type::at (pos))
      {
        return static_cast<bool> (const_reference (this, *i));
      }
    MAGIC_ENUM_THROW (std::out_of_range (
        "magic_enum::containers::bitset::test: Unrecognized position"));
  }

  [[nodiscard]] constexpr bool
  all () const noexcept
  {
    if constexpr (base_type_count == 0)
      {
        return true;
      }

    for (std::size_t i = 0; i < base_type_count - (not_interested > 0); ++i)
      {
        auto check = ~a[i];
        if (check)
          {
            return false;
          }
      }

    if constexpr (not_interested > 0)
      {
        return a[base_type_count - 1] == last_value_max;
      }
  }

  [[nodiscard]] constexpr bool
  any () const noexcept
  {
    for (auto &v : a)
      {
        if (v > 0)
          {
            return true;
          }
      }
    return false;
  }

  [[nodiscard]] constexpr bool
  none () const noexcept
  {
    return !any ();
  }

  [[nodiscard]] constexpr std::size_t
  count () const noexcept
  {
    std::size_t c = 0;
    for (auto &v : a)
      {
        c += detail::popcount (v);
      }
    return c;
  }

  [[nodiscard]] constexpr std::size_t
  size () const noexcept
  {
    return enum_count<E> ();
  }

  [[nodiscard]] constexpr std::size_t
  max_size () const noexcept
  {
    return enum_count<E> ();
  }

  constexpr bitset &
  operator&= (const bitset &other) noexcept
  {
    for (std::size_t i = 0; i < base_type_count; ++i)
      {
        a[i] &= other.a[i];
      }
    return *this;
  }

  constexpr bitset &
  operator|= (const bitset &other) noexcept
  {
    for (std::size_t i = 0; i < base_type_count; ++i)
      {
        a[i] |= other.a[i];
      }
    return *this;
  }

  constexpr bitset &
  operator^= (const bitset &other) noexcept
  {
    for (std::size_t i = 0; i < base_type_count; ++i)
      {
        a[i] ^= other.a[i];
      }
    return *this;
  }

  [[nodiscard]] constexpr bitset
  operator~() const noexcept
  {
    bitset res;
    for (std::size_t i = 0; i < base_type_count - (not_interested > 0); ++i)
      {
        res.a[i] = ~a[i];
      }

    if constexpr (not_interested > 0)
      {
        res.a[base_type_count - 1] = ~a[base_type_count - 1] & last_value_max;
      }
    return res;
  }

  constexpr bitset &
  set () noexcept
  {
    for (std::size_t i = 0; i < base_type_count - (not_interested > 0); ++i)
      {
        a[i] = ~base_type{ 0 };
      }

    if constexpr (not_interested > 0)
      {
        a[base_type_count - 1] = last_value_max;
      }
    return *this;
  }

  constexpr bitset &
  set (E pos, bool value = true)
  {
    if (auto i = index_type::at (pos))
      {
        reference{ this, *i } = value;
        return *this;
      }
    MAGIC_ENUM_THROW (std::out_of_range (
        "magic_enum::containers::bitset::set: Unrecognized position"));
  }

  constexpr bitset &
  reset () noexcept
  {
    return *this = bitset{};
  }

  constexpr bitset &
  reset (E pos)
  {
    if (auto i = index_type::at (pos))
      {
        reference{ this, *i } = false;
        return *this;
      }
    MAGIC_ENUM_THROW (std::out_of_range (
        "magic_enum::containers::bitset::reset: Unrecognized position"));
  }

  constexpr bitset &
  flip () noexcept
  {
    return *this = ~*this;
  }

  [[nodiscard]] friend constexpr bitset
  operator& (const bitset &lhs, const bitset &rhs) noexcept
  {
    bitset cp = lhs;
    cp &= rhs;
    return cp;
  }

  [[nodiscard]] friend constexpr bitset
  operator| (const bitset &lhs, const bitset &rhs) noexcept
  {
    bitset cp = lhs;
    cp |= rhs;
    return cp;
  }

  [[nodiscard]] friend constexpr bitset
  operator^ (const bitset &lhs, const bitset &rhs) noexcept
  {
    bitset cp = lhs;
    cp ^= rhs;
    return cp;
  }

  template <typename V = E>
  [[nodiscard]] constexpr explicit
  operator std::enable_if_t<magic_enum::detail::subtype_v<V>
                                == magic_enum::detail::enum_subtype::flags,
                            E> () const
  {
    E res{};
    for (const auto &e : enum_values<E> ())
      {
        if (test (e))
          {
            res |= e;
          }
      }
    return res;
  }

  [[nodiscard]] string
  to_string (char_type sep = static_cast<char_type> ('|')) const
  {
    string name;

    for (const auto &e : enum_values<E> ())
      {
        if (test (e))
          {
            if (!name.empty ())
              {
                name.append (1, sep);
              }
            auto n = enum_name (e);
            name.append (n.data (), n.size ());
          }
      }
    return name;
  }

  [[nodiscard]] string
  to_string (detail::raw_access_t,
             char_type zero = static_cast<char_type> ('0'),
             char_type one = static_cast<char_type> ('1')) const
  {
    string name;
    name.reserve (size ());
    for (std::size_t i = 0; i < size (); ++i)
      {
        name.append (1, const_reference{ this, i } ? one : zero);
      }
    return name;
  }

  [[nodiscard]] constexpr unsigned long long
  to_ullong (detail::raw_access_t raw) const
  {
    return to_<unsigned long long> (raw);
  }

  [[nodiscard]] constexpr unsigned long long
  to_ulong (detail::raw_access_t raw) const
  {
    return to_<unsigned long> (raw);
  }

  friend std::ostream &
  operator<< (std::ostream &o, const bitset &bs)
  {
    return o << bs.to_string ();
  }

  friend std::istream &
  operator>> (std::istream &i, bitset &bs)
  {
    string s;
    if (i >> s; !s.empty ())
      {
        bs = bitset (string_view{ s });
      }
    return i;
  }

private:
  container_type a;
};

template <typename V, int = 0> explicit bitset (V starter) -> bitset<V>;

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//                                                           SET //
///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename E, typename Cmp = std::less<E>> class set
{
  using index_type = detail::indexing<E, Cmp>;
  struct Getter
  {
    constexpr const E &
    operator() (const set *, const E *p) const noexcept
    {
      return *p;
    }
  };
  struct Predicate
  {
    constexpr bool
    operator() (const set *h, const E *e) const noexcept
    {
      return h->a[*e];
    }
  };

public:
  using container_type = bitset<E, index_type>;
  using key_type = E;
  using value_type = E;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using key_compare = Cmp;
  using value_compare = Cmp;
  using reference = value_type &;
  using const_reference = const value_type &;
  using pointer = value_type *;
  using const_pointer = const value_type *;
  using iterator
      = detail::FilteredIterator<const set *, const E *, Getter, Predicate>;
  using const_iterator
      = detail::FilteredIterator<const set *, const E *, Getter, Predicate>;
  using reverse_iterator = std::reverse_iterator<iterator>;
  using const_reverse_iterator = std::reverse_iterator<const_iterator>;

  constexpr set () noexcept = default;

  template <typename InputIt> constexpr set (InputIt first, InputIt last)
  {
    while (first != last)
      {
        insert (*first++);
      }
  }

  constexpr set (std::initializer_list<E> ilist)
  {
    for (auto e : ilist)
      {
        insert (e);
      }
  }
  template <
      typename V,
      std::enable_if_t<std::is_same_v<V, E>
                           && magic_enum::detail::subtype_v<V>
                                  == magic_enum::detail::enum_subtype::flags,
                       int> = 0>
  constexpr explicit set (V starter)
  {
    auto u = enum_underlying (starter);
    for (E v : enum_values<E> ())
      {
        if ((enum_underlying (v) & u) != 0)
          {
            insert (v);
          }
      }
  }

  constexpr set (const set &) noexcept = default;
  constexpr set (set &&) noexcept = default;

  constexpr set &operator= (const set &) noexcept = default;
  constexpr set &operator= (set &&) noexcept = default;
  constexpr set &
  operator= (std::initializer_list<E> ilist)
  {
    for (auto e : ilist)
      {
        insert (e);
      }
  }

  constexpr const_iterator
  begin () const noexcept
  {
    return const_iterator{ this, index_type::begin (), index_type::end (),
                           index_type::begin () };
  }

  constexpr const_iterator
  end () const noexcept
  {
    return const_iterator{ this, index_type::begin (), index_type::end (),
                           index_type::end () };
  }

  constexpr const_iterator
  cbegin () const noexcept
  {
    return begin ();
  }

  constexpr const_iterator
  cend () const noexcept
  {
    return end ();
  }

  constexpr const_reverse_iterator
  rbegin () const noexcept
  {
    return { end () };
  }

  constexpr const_reverse_iterator
  rend () const noexcept
  {
    return { begin () };
  }

  constexpr const_reverse_iterator
  crbegin () const noexcept
  {
    return rbegin ();
  }

  constexpr const_reverse_iterator
  crend () const noexcept
  {
    return rend ();
  }

  [[nodiscard]] constexpr bool
  empty () const noexcept
  {
    return s == 0;
  }

  [[nodiscard]] constexpr size_type
  size () const noexcept
  {
    return s;
  }

  [[nodiscard]] constexpr size_type
  max_size () const noexcept
  {
    return a.max_size ();
  }

  constexpr void
  clear () noexcept
  {
    a.reset ();
    s = 0;
  }

  constexpr std::pair<iterator, bool>
  insert (const value_type &value) noexcept
  {
    if (auto i = index_type::at (value))
      {
        typename container_type::reference ref = a[value];
        bool r = !ref;
        if (r)
          {
            ref = true;
            ++s;
          }

        return { iterator{ this, index_type::begin (), index_type::end (),
                           index_type::it (*i) },
                 r };
      }
    return { end (), false };
  }

  constexpr std::pair<iterator, bool>
  insert (value_type &&value) noexcept
  {
    return insert (value);
  }

  constexpr iterator
  insert (const_iterator, const value_type &value) noexcept
  {
    return insert (value).first;
  }

  constexpr iterator
  insert (const_iterator hint, value_type &&value) noexcept
  {
    return insert (hint, value);
  }

  template <typename InputIt>
  constexpr void
  insert (InputIt first, InputIt last) noexcept
  {
    while (first != last)
      {
        insert (*first++);
      }
  }

  constexpr void
  insert (std::initializer_list<value_type> ilist) noexcept
  {
    for (auto v : ilist)
      {
        insert (v);
      }
  }

  template <typename... Args>
  constexpr std::pair<iterator, bool>
  emplace (Args &&...args) noexcept
  {
    return insert ({ std::forward<Args> (args)... });
  }

  template <typename... Args>
  constexpr iterator
  emplace_hint (const_iterator, Args &&...args) noexcept
  {
    return emplace (std::forward<Args> (args)...).first;
  }

  constexpr iterator
  erase (const_iterator pos) noexcept
  {
    erase (*pos++);
    return pos;
  }

  constexpr iterator
  erase (const_iterator first, const_iterator last) noexcept
  {
    while ((first = erase (first)) != last)
      {
      }
    return first;
  }

  constexpr size_type
  erase (const key_type &key) noexcept
  {
    typename container_type::reference ref = a[key];
    bool res = ref;
    if (res)
      {
        --s;
      }
    ref = false;
    return res;
  }

  template <typename K, typename KC = key_compare>
  constexpr std::enable_if_t<detail::is_transparent_v<KC>, size_type>
  erase (K &&x) noexcept
  {
    size_type c = 0;
    for (auto [first, last] = detail::equal_range (
             index_type::begin (), index_type::end (), x, key_compare{});
         first != last;)
      {
        c += erase (*first++);
      }
    return c;
  }

  void
  swap (set &other) noexcept
  {
    set cp = *this;
    *this = other;
    other = cp;
  }

  [[nodiscard]] constexpr size_type
  count (const key_type &key) const noexcept
  {
    return index_type::at (key) && a[key];
  }

  template <typename K, typename KC = key_compare>
  [[nodiscard]] constexpr std::enable_if_t<detail::is_transparent_v<KC>,
                                           size_type>
  count (const K &x) const
  {
    size_type c = 0;
    for (auto [first, last] = detail::equal_range (
             index_type::begin (), index_type::end (), x, key_compare{});
         first != last; ++first)
      {
        c += count (*first);
      }
    return c;
  }

  [[nodiscard]] constexpr const_iterator
  find (const key_type &key) const noexcept
  {
    if (auto i = index_type::at (key); i && a.test (key))
      {
        return const_iterator{ this, index_type::begin (), index_type::end (),
                               index_type::it (*i) };
      }
    return end ();
  }

  template <typename K, typename KC = key_compare>
  [[nodiscard]] constexpr std::enable_if_t<detail::is_transparent_v<KC>,
                                           const_iterator>
  find (const K &x) const
  {
    for (auto [first, last] = detail::equal_range (
             index_type::begin (), index_type::end (), x, key_compare{});
         first != last; ++first)
      {
        if (a.test (*first))
          {
            return find (*first);
          }
      }
    return end ();
  }

  [[nodiscard]] constexpr bool
  contains (const key_type &key) const noexcept
  {
    return count (key);
  }

  template <typename K, typename KC = key_compare>
  [[nodiscard]] constexpr std::enable_if_t<detail::is_transparent_v<KC>, bool>
  contains (const K &x) const noexcept
  {
    return count (x) > 0;
  }

  [[nodiscard]] constexpr std::pair<const_iterator, const_iterator>
  equal_range (const key_type &key) const noexcept
  {
    return { lower_bound (key), upper_bound (key) };
  }

  template <typename K, typename KC = key_compare>
  [[nodiscard]] constexpr std::enable_if_t<
      detail::is_transparent_v<KC>, std::pair<const_iterator, const_iterator>>
  equal_range (const K &x) const noexcept
  {
    return { lower_bound (x), upper_bound (x) };
  }

  [[nodiscard]] constexpr const_iterator
  lower_bound (const key_type &key) const noexcept
  {
    if (auto i = index_type::at (key))
      {
        auto it = const_iterator{ this, index_type::begin (),
                                  index_type::end (), index_type::it (*i) };
        return a.test (key) ? it : std::next (it);
      }
    return end ();
  }

  template <typename K, typename KC = key_compare>
  [[nodiscard]] constexpr std::enable_if_t<detail::is_transparent_v<KC>,
                                           const_iterator>
  lower_bound (const K &x) const noexcept
  {
    auto [first, last] = detail::equal_range (
        index_type::begin (), index_type::end (), x, key_compare{});
    return first != last ? lower_bound (*first) : end ();
  }

  [[nodiscard]] constexpr const_iterator
  upper_bound (const key_type &key) const noexcept
  {
    if (auto i = index_type::at (key))
      {
        return std::next (const_iterator{ this, index_type::begin (),
                                          index_type::end (),
                                          index_type::it (*i) });
      }
    return end ();
  }

  template <typename K, typename KC = key_compare>
  [[nodiscard]] constexpr std::enable_if_t<detail::is_transparent_v<KC>,
                                           const_iterator>
  upper_bound (const K &x) const noexcept
  {
    auto [first, last] = detail::equal_range (
        index_type::begin (), index_type::end (), x, key_compare{});
    return first != last ? upper_bound (*std::prev (last)) : end ();
  }

  [[nodiscard]] constexpr key_compare
  key_comp () const
  {
    return {};
  }

  [[nodiscard]] constexpr value_compare
  value_comp () const
  {
    return {};
  }

  [[nodiscard]] constexpr friend bool
  operator== (const set &lhs, const set &rhs) noexcept
  {
    return lhs.a == rhs.a;
  }

  [[nodiscard]] constexpr friend bool
  operator!= (const set &lhs, const set &rhs) noexcept
  {
    return lhs.a != rhs.a;
  }

  [[nodiscard]] constexpr friend bool
  operator< (const set &lhs, const set &rhs) noexcept
  {
    if (lhs.s < rhs.s)
      {
        return true;
      }
    if (rhs.s < lhs.s)
      {
        return false;
      }

    for (auto it = index_type::begin (); it != index_type::end (); ++it)
      {
        if (auto c = rhs.contains (*it); c != lhs.contains (*it))
          {
            return c;
          }
      }
    return false;
  }

  [[nodiscard]] constexpr friend bool
  operator<= (const set &lhs, const set &rhs) noexcept
  {
    return !(rhs < lhs);
  }

  [[nodiscard]] constexpr friend bool
  operator> (const set &lhs, const set &rhs) noexcept
  {
    return rhs < lhs;
  }

  [[nodiscard]] constexpr friend bool
  operator>= (const set &lhs, const set &rhs) noexcept
  {
    return !(lhs < rhs);
  }

  template <typename Pred>
  size_type
  erase_if (Pred pred)
  {
    auto old_size = size ();
    for (auto i = begin (), last = end (); i != last;)
      {
        if (pred (*i))
          {
            i = erase (i);
          }
        else
          {
            ++i;
          }
      }
    return old_size - size ();
  }

private:
  container_type a;
  std::size_t s = 0;
};

template <typename V, int = 0> explicit set (V starter) -> set<V>;

template <auto I, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    (std::is_integral_v<decltype (I)> && I < enum_count<E> ()), V &>
get (array<E, V, Index> &a) noexcept
{
  return a.a[I];
}

template <auto I, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    (std::is_integral_v<decltype (I)> && I < enum_count<E> ()), V &&>
get (array<E, V, Index> &&a) noexcept
{
  return std::move (a.a[I]);
}

template <auto I, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    (std::is_integral_v<decltype (I)> && I < enum_count<E> ()), const V &>
get (const array<E, V, Index> &a) noexcept
{
  return a.a[I];
}

template <auto I, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    (std::is_integral_v<decltype (I)> && I < enum_count<E> ()), const V &&>
get (const array<E, V, Index> &&a) noexcept
{
  return std::move (a.a[I]);
}

template <auto Enum, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    std::is_same_v<decltype (Enum), E> && enum_contains (Enum), V &>
get (array<E, V, Index> &a)
{
  return a[Enum];
}

template <auto Enum, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    std::is_same_v<decltype (Enum), E> && enum_contains (Enum), V &&>
get (array<E, V, Index> &&a)
{
  return std::move (a[Enum]);
}

template <auto Enum, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    std::is_same_v<decltype (Enum), E> && enum_contains (Enum), const V &>
get (const array<E, V, Index> &a)
{
  return a[Enum];
}

template <auto Enum, typename E, typename V, typename Index>
constexpr std::enable_if_t<
    std::is_same_v<decltype (Enum), E> && enum_contains (Enum), const V &&>
get (const array<E, V, Index> &&a)
{
  return std::move (a[Enum]);
}

} // namespace magic_enum::containers

#endif // NEARGYE_MAGIC_ENUM_CONTAINERS_HPP
// Embedded upstream header: magic_enum_flags.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_FLAGS_HPP
#define NEARGYE_MAGIC_ENUM_FLAGS_HPP

// magic_enum.hpp is already embedded above.

#if defined(__clang__)
#pragma clang diagnostic push
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored                                                \
    "-Wmaybe-uninitialized" // May be used uninitialized 'return {};'.
#elif defined(_MSC_VER)
#pragma warning(push)
#endif

namespace magic_enum
{

namespace detail
{

template <typename E, enum_subtype S, typename U = std::underlying_type_t<E>>
constexpr U
values_ors () noexcept
{
  static_assert (S == enum_subtype::flags,
                 "magic_enum::detail::values_ors requires valid subtype.");

  auto ors = U{ 0 };
  for (std::size_t i = 0; i < count_v<E, S>; ++i)
    {
      ors |= static_cast<U> (values_v<E, S>[i]);
    }

  return ors;
}

} // namespace magic_enum::detail

// Returns name from enum-flags value.
// If enum-flags value does not have name or value out of range, returns empty
// string.
template <typename E>
[[nodiscard]] auto
enum_flags_name (E value, char_type sep = static_cast<char_type> ('|'))
    -> detail::enable_if_t<E, string>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;
  constexpr auto S = detail::enum_subtype::flags;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  string name;
  auto check_value = U{ 0 };
  for (std::size_t i = 0; i < detail::count_v<D, S>; ++i)
    {
      if (const auto v = static_cast<U> (enum_value<D, S> (i));
          (static_cast<U> (value) & v) != 0)
        {
          if (const auto n = detail::names_v<D, S>[i]; !n.empty ())
            {
              check_value |= v;
              if (!name.empty ())
                {
                  name.append (1, sep);
                }
              name.append (n.data (), n.size ());
            }
          else
            {
              return {}; // Value out of range.
            }
        }
    }

  if (check_value != 0 && check_value == static_cast<U> (value))
    {
      return name;
    }
  return {}; // Invalid value or out of range.
}

// Returns enum-flags value from integer value.
// Returns optional with enum-flags value.
template <typename E>
[[nodiscard]] constexpr auto
enum_flags_cast (underlying_type_t<E> value) noexcept
    -> detail::enable_if_t<E, optional<std::decay_t<E>>>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;
  constexpr auto S = detail::enum_subtype::flags;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  if constexpr (detail::count_v<D, S> == 0)
    {
      static_cast<void> (value);
      return {}; // Empty enum.
    }
  else
    {
      if constexpr (detail::is_sparse_v<D, S>)
        {
          auto check_value = U{ 0 };
          for (std::size_t i = 0; i < detail::count_v<D, S>; ++i)
            {
              if (const auto v = static_cast<U> (enum_value<D, S> (i));
                  (value & v) != 0)
                {
                  check_value |= v;
                }
            }

          if (check_value != 0 && check_value == value)
            {
              return static_cast<D> (value);
            }
        }
      else
        {
          constexpr auto min = detail::min_v<D, S>;
          constexpr auto max = detail::values_ors<D, S> ();

          if (value >= min && value <= max)
            {
              return static_cast<D> (value);
            }
        }
      return {}; // Invalid value or out of range.
    }
}

// Returns enum-flags value from name.
// Returns optional with enum-flags value.
template <typename E, typename BinaryPredicate = std::equal_to<>>
[[nodiscard]] constexpr auto
enum_flags_cast (
    string_view value,
    [[maybe_unused]] char_type sep = static_cast<char_type> ('|'),
    [[maybe_unused]] BinaryPredicate p
    = {}) noexcept (detail::is_nothrow_invocable_v<BinaryPredicate>)
    -> detail::enable_if_t<E, optional<std::decay_t<E>>, BinaryPredicate>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;
  constexpr auto S = detail::enum_subtype::flags;
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

  if constexpr (detail::count_v<D, S> == 0)
    {
      static_cast<void> (value);
      return {}; // Empty enum.
    }
  else
    {
      auto result = U{ 0 };
      while (!value.empty ())
        {
          const auto d = detail::find (value, sep);
          const auto s
              = (d == string_view::npos) ? value : value.substr (0, d);
          auto f = U{ 0 };
          for (std::size_t i = 0; i < detail::count_v<D, S>; ++i)
            {
              if (detail::cmp_equal (s, detail::names_v<D, S>[i], p))
                {
                  f = static_cast<U> (enum_value<D, S> (i));
                  result |= f;
                  break;
                }
            }
          if (f == U{ 0 })
            {
              return {}; // Invalid value or out of range.
            }
          value.remove_prefix ((d == string_view::npos) ? value.size ()
                                                        : d + 1);
        }

      if (result != U{ 0 })
        {
          return static_cast<D> (result);
        }
      return {}; // Invalid value or out of range.
    }
}

// Returns true if enum-flags contains value with such value.
template <typename E>
[[nodiscard]] constexpr auto
enum_flags_contains (E value) noexcept -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;

  return static_cast<bool> (enum_flags_cast<D> (static_cast<U> (value)));
}

// Returns true if enum-flags contains value with such integer value.
template <typename E>
[[nodiscard]] constexpr auto
enum_flags_contains (underlying_type_t<E> value) noexcept
    -> detail::enable_if_t<E, bool>
{
  using D = std::decay_t<E>;

  return static_cast<bool> (enum_flags_cast<D> (value));
}

// Returns true if enum-flags contains enumerator with such name.
template <typename E, typename BinaryPredicate = std::equal_to<>>
[[nodiscard]] constexpr auto
enum_flags_contains (
    string_view value, char_type sep = static_cast<char_type> ('|'),
    BinaryPredicate p
    = {}) noexcept (detail::is_nothrow_invocable_v<BinaryPredicate>)
    -> detail::enable_if_t<E, bool, BinaryPredicate>
{
  using D = std::decay_t<E>;

  return static_cast<bool> (enum_flags_cast<D> (value, sep, std::move (p)));
}

// Returns true if `flags set` contains `flag`.
// Note: If `flag` equals 0, it returns false, as 0 is not a flag.
template <typename E>
constexpr auto
enum_flags_test (E flags, E flag) noexcept -> detail::enable_if_t<E, bool>
{
  using U = underlying_type_t<E>;

  return static_cast<U> (flag)
         && ((static_cast<U> (flags) & static_cast<U> (flag))
             == static_cast<U> (flag));
}

// Returns true if `lhs flags set` and `rhs flags set` have common flags.
// Note: If `lhs flags set` or `rhs flags set` equals 0, it returns false, as 0
// is not a flag, and therfore cannot have any matching flag.
template <typename E>
constexpr auto
enum_flags_test_any (E lhs, E rhs) noexcept -> detail::enable_if_t<E, bool>
{
  using U = underlying_type_t<E>;

  return (static_cast<U> (lhs) & static_cast<U> (rhs)) != 0;
}

} // namespace magic_enum

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

#endif // NEARGYE_MAGIC_ENUM_FLAGS_HPP
// Embedded upstream header: magic_enum_format.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_FORMAT_HPP
#define NEARGYE_MAGIC_ENUM_FORMAT_HPP

// magic_enum.hpp is already embedded above.
// magic_enum_flags.hpp is already embedded above.

namespace magic_enum::detail
{

template <typename E,
          std::enable_if_t<std::is_enum_v<std::decay_t<E>>, int> = 0>
std::string
format_as (E e)
{
  using D = std::decay_t<E>;
  static_assert (std::is_same_v<char, magic_enum::string_view::value_type>,
                 "magic_enum::formatter requires string_view::value_type type "
                 "same as char.");
  if constexpr (magic_enum::detail::supported<D>::value)
    {
      if constexpr (magic_enum::detail::subtype_v<D>
                    == magic_enum::detail::enum_subtype::flags)
        {
          if (const auto name = magic_enum::enum_flags_name<D> (e);
              !name.empty ())
            {
              return { name.data (), name.size () };
            }
        }
      else
        {
          if (const auto name = magic_enum::enum_name<D> (e); !name.empty ())
            {
              return { name.data (), name.size () };
            }
        }
    }
  return std::to_string (magic_enum::enum_integer<D> (e));
}

} // namespace magic_enum::format

// LibDSL: formatting is optional on C++20 standard libraries.
#ifndef MAGIC_ENUM_USE_STD_MODULE
#if __has_include(<format>)
#include <format>
#endif
#endif

#if defined(__cpp_lib_format)

#ifndef MAGIC_ENUM_USE_STD_MODULE
#include <format>
#endif

template <typename E>
struct std::formatter<E,
                      std::enable_if_t<std::is_enum_v<std::decay_t<E>>, char>>
    : std::formatter<std::string_view, char>
{
  template <class FormatContext>
  auto
  format (E e, FormatContext &ctx) const
  {
    return std::formatter<std::string_view, char>::format (
        magic_enum::detail::format_as<E> (e), ctx);
  }
};

#endif

#if defined(FMT_VERSION)

template <typename E>
struct fmt::formatter<E,
                      std::enable_if_t<std::is_enum_v<std::decay_t<E>>, char>>
    : fmt::formatter<std::string_view, char>
{
  template <class FormatContext>
  auto
  format (E e, FormatContext &ctx) const
  {
    return fmt::formatter<std::string_view, char>::format (
        magic_enum::detail::format_as<E> (e), ctx);
  }
};

#endif

#endif // NEARGYE_MAGIC_ENUM_FORMAT_HPP
// Embedded upstream header: magic_enum_fuse.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_FUSE_HPP
#define NEARGYE_MAGIC_ENUM_FUSE_HPP

// magic_enum.hpp is already embedded above.

namespace magic_enum
{

namespace detail
{

template <typename E>
constexpr optional<std::uintmax_t>
fuse_one_enum (optional<std::uintmax_t> hash, E value) noexcept
{
  if (hash)
    {
      if (const auto index = enum_index (value))
        {
          return (*hash << log2 ((enum_count<E> () << 1) - 1)) | *index;
        }
    }
  return {};
}

template <typename E>
constexpr optional<std::uintmax_t>
fuse_enum (E value) noexcept
{
  return fuse_one_enum (0, value);
}

template <typename E, typename... Es>
constexpr optional<std::uintmax_t>
fuse_enum (E head, Es... tail) noexcept
{
  return fuse_one_enum (fuse_enum (tail...), head);
}

template <typename... Es>
constexpr auto
typesafe_fuse_enum (Es... values) noexcept
{
  enum class enum_fuse_t : std::uintmax_t;
  const auto fuse = fuse_enum (values...);
  if (fuse)
    {
      return optional<enum_fuse_t>{ static_cast<enum_fuse_t> (*fuse) };
    }
  return optional<enum_fuse_t>{};
}

} // namespace magic_enum::detail

// Returns a bijective mix of several enum values. This can be used to emulate
// 2D switch/case statements.
template <typename... Es>
[[nodiscard]] constexpr auto
enum_fuse (Es... values) noexcept
{
  static_assert ((std::is_enum_v<std::decay_t<Es>> && ...),
                 "magic_enum::enum_fuse requires enum type.");
  static_assert (sizeof...(Es) >= 2,
                 "magic_enum::enum_fuse requires at least 2 values.");
  static_assert ((detail::log2 (enum_count<std::decay_t<Es>> () + 1) + ...)
                     <= (sizeof (std::uintmax_t) * 8),
                 "magic_enum::enum_fuse does not work for large enums");
#if defined(MAGIC_ENUM_NO_TYPESAFE_ENUM_FUSE)
  const auto fuse = detail::fuse_enum<std::decay_t<Es>...> (values...);
#else
  const auto fuse
      = detail::typesafe_fuse_enum<std::decay_t<Es>...> (values...);
#endif
  return MAGIC_ENUM_ASSERT (fuse), fuse;
}

} // namespace magic_enum

#endif // NEARGYE_MAGIC_ENUM_FUSE_HPP
// Embedded upstream header: magic_enum_iostream.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_IOSTREAM_HPP
#define NEARGYE_MAGIC_ENUM_IOSTREAM_HPP

// magic_enum.hpp is already embedded above.
// magic_enum_flags.hpp is already embedded above.

#ifndef MAGIC_ENUM_USE_STD_MODULE
#include <iosfwd>
#endif

namespace magic_enum
{

namespace ostream_operators
{

template <typename Char, typename Traits, typename E,
          detail::enable_if_t<E, int> = 0>
std::basic_ostream<Char, Traits> &
operator<< (std::basic_ostream<Char, Traits> &os, E value)
{
  using D = std::decay_t<E>;
  using U = underlying_type_t<D>;

  if constexpr (detail::supported<D>::value)
    {
      if constexpr (detail::subtype_v<D> == detail::enum_subtype::flags)
        {
          if (const auto name = enum_flags_name<D> (value); !name.empty ())
            {
              for (const auto c : name)
                {
                  os.put (c);
                }
              return os;
            }
        }
      else
        {
          if (const auto name = enum_name<D> (value); !name.empty ())
            {
              for (const auto c : name)
                {
                  os.put (c);
                }
              return os;
            }
        }
    }
  return (os << static_cast<U> (value));
}

template <typename Char, typename Traits, typename E,
          detail::enable_if_t<E, int> = 0>
std::basic_ostream<Char, Traits> &
operator<< (std::basic_ostream<Char, Traits> &os, optional<E> value)
{
  return value ? (os << *value) : os;
}

} // namespace magic_enum::ostream_operators

namespace istream_operators
{

template <typename Char, typename Traits, typename E,
          detail::enable_if_t<E, int> = 0>
std::basic_istream<Char, Traits> &
operator>> (std::basic_istream<Char, Traits> &is, E &value)
{
  using D = std::decay_t<E>;

  std::basic_string<Char, Traits> s;
  is >> s;
  if constexpr (detail::supported<D>::value)
    {
      if constexpr (detail::subtype_v<D> == detail::enum_subtype::flags)
        {
          if (const auto v = enum_flags_cast<D> (s))
            {
              value = *v;
            }
          else
            {
              is.setstate (std::basic_ios<Char>::failbit);
            }
        }
      else
        {
          if (const auto v = enum_cast<D> (s))
            {
              value = *v;
            }
          else
            {
              is.setstate (std::basic_ios<Char>::failbit);
            }
        }
    }
  else
    {
      is.setstate (std::basic_ios<Char>::failbit);
    }
  return is;
}

} // namespace magic_enum::istream_operators

namespace iostream_operators
{

using magic_enum::ostream_operators::operator<<;
using magic_enum::istream_operators::operator>>;

} // namespace magic_enum::iostream_operators

} // namespace magic_enum

#endif // NEARGYE_MAGIC_ENUM_IOSTREAM_HPP
// Embedded upstream header: magic_enum_switch.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_SWITCH_HPP
#define NEARGYE_MAGIC_ENUM_SWITCH_HPP

// magic_enum.hpp is already embedded above.

namespace magic_enum
{

namespace detail
{

struct default_result_type
{
};

template <typename T> struct identity
{
  using type = T;
};

struct nonesuch
{
};

template <typename F, typename V, bool = std::is_invocable_v<F, V>>
struct invoke_result : identity<nonesuch>
{
};

template <typename F, typename V>
struct invoke_result<F, V, true> : std::invoke_result<F, V>
{
};

template <typename F, typename V>
using invoke_result_t = typename invoke_result<F, V>::type;

template <typename E, enum_subtype S, typename F, std::size_t... I>
constexpr auto
common_invocable (std::index_sequence<I...>) noexcept
{
  static_assert (std::is_enum_v<E>,
                 "magic_enum::detail::invocable_index requires enum type.");

  if constexpr (count_v<E, S> == 0)
    {
      return identity<nonesuch>{};
    }
  else
    {
      return std::common_type<
          invoke_result_t<F, enum_constant<values_v<E, S>[I]>>...>{};
    }
}

template <typename E, enum_subtype S, typename Result, typename F>
constexpr auto
result_type () noexcept
{
  static_assert (std::is_enum_v<E>,
                 "magic_enum::detail::result_type requires enum type.");

  constexpr auto seq = std::make_index_sequence<count_v<E, S>>{};
  using R = typename decltype (common_invocable<E, S, F> (seq))::type;
  if constexpr (std::is_same_v<Result, default_result_type>)
    {
      if constexpr (std::is_same_v<R, nonesuch>)
        {
          return identity<void>{};
        }
      else
        {
          return identity<R>{};
        }
    }
  else
    {
      if constexpr (std::is_convertible_v<R, Result>)
        {
          return identity<Result>{};
        }
      else if constexpr (std::is_convertible_v<Result, R>)
        {
          return identity<R>{};
        }
      else
        {
          return identity<nonesuch>{};
        }
    }
}

template <typename E, enum_subtype S, typename Result, typename F,
          typename D = std::decay_t<E>,
          typename R =
              typename decltype (result_type<D, S, Result, F> ())::type>
using result_t
    = std::enable_if_t<std::is_enum_v<D> && !std::is_same_v<R, nonesuch>, R>;

#if !defined(MAGIC_ENUM_ENABLE_HASH) && !defined(MAGIC_ENUM_ENABLE_HASH_SWITCH)

template <typename T = void>
inline constexpr auto default_result_type_lambda
    = [] () noexcept (std::is_nothrow_default_constructible_v<T>)
  { return T{}; };

template <>
inline constexpr auto default_result_type_lambda<void> = [] () noexcept {};

template <std::size_t I, std::size_t End, typename R, typename E,
          enum_subtype S, typename F, typename Def>
constexpr decltype (auto)
constexpr_switch_impl (F &&f, E value, Def &&def)
{
  if constexpr (I < End)
    {
      constexpr auto v = enum_constant<enum_value<E, I, S> ()>{};
      if (value == v)
        {
          if constexpr (std::is_invocable_r_v<R, F, decltype (v)>)
            {
              return static_cast<R> (std::forward<F> (f) (v));
            }
          else
            {
              return def ();
            }
        }
      else
        {
          return constexpr_switch_impl<I + 1, End, R, E, S> (
              std::forward<F> (f), value, std::forward<Def> (def));
        }
    }
  else
    {
      return def ();
    }
}

template <typename R, typename E, enum_subtype S, typename F, typename Def>
constexpr decltype (auto)
constexpr_switch (F &&f, E value, Def &&def)
{
  static_assert (is_enum_v<E>,
                 "magic_enum::detail::constexpr_switch requires enum type.");

  if constexpr (count_v<E, S> == 0)
    {
      return def ();
    }
  else
    {
      return constexpr_switch_impl<0, count_v<E, S>, R, E, S> (
          std::forward<F> (f), value, std::forward<Def> (def));
    }
}
#endif

} // namespace magic_enum::detail

template <typename Result = detail::default_result_type, typename E,
          detail::enum_subtype S = detail::subtype_v<E>, typename F,
          typename R = detail::result_t<E, S, Result, F>>
constexpr decltype (auto)
enum_switch (F &&f, E value)
{
  using D = std::decay_t<E>;
  static_assert (std::is_enum_v<D>,
                 "magic_enum::enum_switch requires enum type.");
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

#if defined(MAGIC_ENUM_ENABLE_HASH) || defined(MAGIC_ENUM_ENABLE_HASH_SWITCH)
  return detail::constexpr_switch<&detail::values_v<D, S>,
                                  detail::case_call_t::value> (
      std::forward<F> (f), value, detail::default_result_type_lambda<R>);
#else
  return detail::constexpr_switch<R, D, S> (
      std::forward<F> (f), value, detail::default_result_type_lambda<R>);
#endif
}

template <typename Result = detail::default_result_type,
          detail::enum_subtype S, typename E, typename F,
          typename R = detail::result_t<E, S, Result, F>>
constexpr decltype (auto)
enum_switch (F &&f, E value)
{
  return enum_switch<Result, E, S> (std::forward<F> (f), value);
}

template <typename Result, typename E,
          detail::enum_subtype S = detail::subtype_v<E>, typename F,
          typename R = detail::result_t<E, S, Result, F>>
constexpr decltype (auto)
enum_switch (F &&f, E value, Result &&result)
{
  using D = std::decay_t<E>;
  static_assert (std::is_enum_v<D>,
                 "magic_enum::enum_switch requires enum type.");
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");

#if defined(MAGIC_ENUM_ENABLE_HASH) || defined(MAGIC_ENUM_ENABLE_HASH_SWITCH)
  return detail::constexpr_switch<&detail::values_v<D, S>,
                                  detail::case_call_t::value> (
      std::forward<F> (f), value,
      [&result] () -> R { return std::forward<Result> (result); });
#else
  return detail::constexpr_switch<R, D, S> (
      std::forward<F> (f), value,
      [&result] () -> R { return std::forward<Result> (result); });
#endif
}

template <typename Result, detail::enum_subtype S, typename E, typename F,
          typename R = detail::result_t<E, S, Result, F>>
constexpr decltype (auto)
enum_switch (F &&f, E value, Result &&result)
{
  return enum_switch<Result, E, S> (std::forward<F> (f), value,
                                    std::forward<Result> (result));
}

} // namespace magic_enum

template <>
struct std::common_type<magic_enum::detail::nonesuch,
                        magic_enum::detail::nonesuch>
    : magic_enum::detail::identity<magic_enum::detail::nonesuch>
{
};

template <typename T>
struct std::common_type<T, magic_enum::detail::nonesuch>
    : magic_enum::detail::identity<T>
{
};

template <typename T>
struct std::common_type<magic_enum::detail::nonesuch, T>
    : magic_enum::detail::identity<T>
{
};

#endif // NEARGYE_MAGIC_ENUM_SWITCH_HPP
// Embedded upstream header: magic_enum_utility.hpp
//  __  __             _        ______                          _____
// |  \/  |           (_)      |  ____|                        / ____|_     _
// | \  / | __ _  __ _ _  ___  | |__   _ __  _   _ _ __ ___   | |   _| |_ _| |_
// | |\/| |/ _` |/ _` | |/ __| |  __| | '_ \| | | | '_ ` _ \  | |  |_   _|_ _|
// | |  | | (_| | (_| | | (__  | |____| | | | |_| | | | | | | | |____|_|   |_|
// |_|  |_|\__,_|\__, |_|\___| |______|_| |_|\__,_|_| |_| |_|  \_____|
//                __/ | https://github.com/Neargye/magic_enum
//               |___/  version 0.9.8
//
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// SPDX-License-Identifier: MIT
// Copyright (c) 2019 - 2024 Daniil Goncharov <neargye@gmail.com>.
//
// Permission is hereby  granted, free of charge, to any  person obtaining a
// copy of this software and associated  documentation files (the "Software"),
// to deal in the Software  without restriction, including without  limitation
// the rights to  use, copy,  modify, merge,  publish, distribute,  sublicense,
// and/or  sell copies  of  the Software,  and  to  permit persons  to  whom
// the Software  is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE  IS PROVIDED "AS  IS", WITHOUT WARRANTY  OF ANY KIND,  EXPRESS
// OR IMPLIED,  INCLUDING BUT  NOT  LIMITED TO  THE  WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR  A PARTICULAR PURPOSE AND  NONINFRINGEMENT. IN
// NO EVENT  SHALL THE AUTHORS  OR COPYRIGHT  HOLDERS  BE  LIABLE FOR  ANY
// CLAIM,  DAMAGES OR  OTHER LIABILITY, WHETHER IN AN ACTION OF  CONTRACT, TORT
// OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE  OR
// THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#ifndef NEARGYE_MAGIC_ENUM_UTILITY_HPP
#define NEARGYE_MAGIC_ENUM_UTILITY_HPP

// magic_enum.hpp is already embedded above.

namespace magic_enum
{

namespace detail
{

template <typename E, enum_subtype S, typename F, std::size_t... I>
constexpr auto
for_each (F &&f, std::index_sequence<I...>)
{
  constexpr bool has_void_return
      = (std::is_void_v<
             std::invoke_result_t<F, enum_constant<values_v<E, S>[I]>>>
         || ...);
  constexpr bool all_same_return
      = (std::is_same_v<
             std::invoke_result_t<F, enum_constant<values_v<E, S>[0]>>,
             std::invoke_result_t<F, enum_constant<values_v<E, S>[I]>>>
         && ...);

  if constexpr (has_void_return)
    {
      (f (enum_constant<values_v<E, S>[I]> {}), ...);
    }
  else if constexpr (all_same_return)
    {
      return std::array{ f (enum_constant<values_v<E, S>[I]> {})... };
    }
  else
    {
      return std::tuple{ f (enum_constant<values_v<E, S>[I]> {})... };
    }
}

template <typename E, enum_subtype S, typename F, std::size_t... I>
constexpr bool
all_invocable (std::index_sequence<I...>)
{
  if constexpr (count_v<E, S> == 0)
    {
      return false;
    }
  else
    {
      return (std::is_invocable_v<F, enum_constant<values_v<E, S>[I]>> && ...);
    }
}

} // namespace magic_enum::detail

template <typename E, detail::enum_subtype S = detail::subtype_v<E>,
          typename F, detail::enable_if_t<E, int> = 0>
constexpr auto
enum_for_each (F &&f)
{
  using D = std::decay_t<E>;
  static_assert (std::is_enum_v<D>,
                 "magic_enum::enum_for_each requires enum type.");
  static_assert (
      detail::is_reflected_v<D, S>,
      "magic_enum requires enum implementation and valid max and min.");
  constexpr auto sep = std::make_index_sequence<detail::count_v<D, S>>{};

  if constexpr (detail::all_invocable<D, S, F> (sep))
    {
      return detail::for_each<D, S> (std::forward<F> (f), sep);
    }
  else
    {
      static_assert (
          detail::always_false_v<D>,
          "magic_enum::enum_for_each requires invocable of all enum value.");
    }
}

template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_next_value (E value, std::ptrdiff_t n = 1) noexcept
    -> detail::enable_if_t<E, optional<std::decay_t<E>>>
{
  using D = std::decay_t<E>;
  constexpr std::ptrdiff_t count = detail::count_v<D, S>;

  if (const auto i = enum_index<D, S> (value))
    {
      const std::ptrdiff_t index = (static_cast<std::ptrdiff_t> (*i) + n);
      if (index >= 0 && index < count)
        {
          return enum_value<D, S> (static_cast<std::size_t> (index));
        }
    }
  return {};
}

template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_next_value_circular (E value, std::ptrdiff_t n = 1) noexcept
    -> detail::enable_if_t<E, std::decay_t<E>>
{
  using D = std::decay_t<E>;
  constexpr std::ptrdiff_t count = detail::count_v<D, S>;

  if (const auto i = enum_index<D, S> (value))
    {
      const std::ptrdiff_t index
          = ((((static_cast<std::ptrdiff_t> (*i) + n) % count) + count)
             % count);
      if (index >= 0 && index < count)
        {
          return enum_value<D, S> (static_cast<std::size_t> (index));
        }
    }
  return MAGIC_ENUM_ASSERT (false), value;
}

template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_prev_value (E value, std::ptrdiff_t n = 1) noexcept
    -> detail::enable_if_t<E, optional<std::decay_t<E>>>
{
  using D = std::decay_t<E>;
  constexpr std::ptrdiff_t count = detail::count_v<D, S>;

  if (const auto i = enum_index<D, S> (value))
    {
      const std::ptrdiff_t index = (static_cast<std::ptrdiff_t> (*i) - n);
      if (index >= 0 && index < count)
        {
          return enum_value<D, S> (static_cast<std::size_t> (index));
        }
    }
  return {};
}

template <typename E, detail::enum_subtype S = detail::subtype_v<E>>
[[nodiscard]] constexpr auto
enum_prev_value_circular (E value, std::ptrdiff_t n = 1) noexcept
    -> detail::enable_if_t<E, std::decay_t<E>>
{
  using D = std::decay_t<E>;
  constexpr std::ptrdiff_t count = detail::count_v<D, S>;

  if (const auto i = enum_index<D, S> (value))
    {
      const std::ptrdiff_t index
          = ((((static_cast<std::ptrdiff_t> (*i) - n) % count) + count)
             % count);
      if (index >= 0 && index < count)
        {
          return enum_value<D, S> (static_cast<std::size_t> (index));
        }
    }
  return MAGIC_ENUM_ASSERT (false), value;
}

} // namespace magic_enum

#endif // NEARGYE_MAGIC_ENUM_UTILITY_HPP

#endif // NEARGYE_MAGIC_ENUM_ALL_HPP
// END LIBDSL EMBEDDED MAGIC_ENUM

namespace dsl
{

// ============================================================
//  Enum reflection: magic_enum-compatible public API
// ============================================================

/// Complete magic_enum API, also available directly through ::magic_enum.
namespace enum_reflection = ::magic_enum;
namespace customize = ::magic_enum::customize;
namespace containers = ::magic_enum::containers;
namespace bitwise_operators = ::magic_enum::bitwise_operators;
namespace iostream_operators = ::magic_enum::iostream_operators;
namespace istream_operators = ::magic_enum::istream_operators;
namespace ostream_operators = ::magic_enum::ostream_operators;

using ::magic_enum::as_common;
using ::magic_enum::as_flags;
using ::magic_enum::case_insensitive;
using ::magic_enum::Enum;
using ::magic_enum::enum_cast;
using ::magic_enum::enum_constant;
using ::magic_enum::enum_contains;
using ::magic_enum::enum_count;
using ::magic_enum::enum_entries;
using ::magic_enum::enum_flags_cast;
using ::magic_enum::enum_flags_contains;
using ::magic_enum::enum_flags_name;
using ::magic_enum::enum_flags_test;
using ::magic_enum::enum_flags_test_any;
using ::magic_enum::enum_for_each;
using ::magic_enum::enum_fuse;
using ::magic_enum::enum_index;
using ::magic_enum::enum_integer;
using ::magic_enum::enum_name;
using ::magic_enum::enum_names;
using ::magic_enum::enum_next_value;
using ::magic_enum::enum_next_value_circular;
using ::magic_enum::enum_prev_value;
using ::magic_enum::enum_prev_value_circular;
using ::magic_enum::enum_reflected;
using ::magic_enum::enum_switch;
using ::magic_enum::enum_type_name;
using ::magic_enum::enum_underlying;
using ::magic_enum::enum_value;
using ::magic_enum::enum_values;
using ::magic_enum::is_magic_enum_supported;
using ::magic_enum::is_scoped_enum;
using ::magic_enum::is_scoped_enum_v;
using ::magic_enum::is_unscoped_enum;
using ::magic_enum::is_unscoped_enum_v;
using ::magic_enum::underlying_type;
using ::magic_enum::underlying_type_t;

/// Whether an enum uses flags reflection (false for non-enum types).
template <typename T>
struct is_flags
    : std::bool_constant<
          []
            {
              if constexpr (std::is_enum_v<std::decay_t<T>>)
                return ::magic_enum::detail::subtype_v<std::decay_t<T>>
                       == as_flags<>;
              else
                return false;
            }()>
{
};

template <typename T> inline constexpr bool is_flags_v = is_flags<T>::value;

/**
 * @brief Feature tag for enum-reflection integrations.
 *
 * Like PatternMatch, the feature uses free functions in namespace dsl.
 * All reflection helpers are also usable without a DSL base class.
 *
 *   struct Tokens : dsl::DSL<Tokens, dsl::EnumReflection> {};
 */
struct EnumReflection
{
  template <typename Derived> struct Mixin
  {
  };
};

// ============================================================
//  Utility: fixed-length string for use as NTTP
// ============================================================

/**
 * @brief Compile-time fixed-length string, usable as a non-type template
 * parameter.
 *
 * Allows string literals to be used as template arguments:
 *   dsl::leaf<"myTag">(value)
 *   dsl::pattern<"[0-9]+">()
 *
 * @tparam N Length of the string including null terminator.
 */
template <std::size_t N> struct FixedString
{
  char data[N]{};
  constexpr FixedString (const char (&s)[N]) { std::copy_n (s, N, data); }
  constexpr std::string_view
  view () const
  {
    return { data, N - 1 };
  }
  constexpr bool operator== (const FixedString &) const = default;
};

// ============================================================
//  Forward declarations
// ============================================================

struct Pipeline;
struct Operators;
struct PatternMatch;
struct AST;
struct Rewrite;
struct ExprTemplates;
struct CustomLiterals;
struct Memoization;
struct LazyFeature;
struct Monadic;
struct ResultFeature;
struct CombinatorParser;
struct TaskPipeline;

// ============================================================
//  CRTP base: DSL<Derived, Features...>
// ============================================================

/**
 * @brief CRTP base class for all user-defined DSLs.
 *
 * Inherit from this to compose features:
 *
 *   struct MyDSL : dsl::DSL<MyDSL, dsl::Pipeline, dsl::Operators> { ... };
 *
 * The Derived type gets access to all methods provided by each Feature.
 * Features are mixed in via multiple inheritance through FeatureMixin<>.
 *
 * @tparam Derived  The user's DSL class (CRTP pattern).
 * @tparam Features Zero or more feature tags (Pipeline, Operators, etc.).
 */
template <typename Derived, typename... Features>
struct DSL : Features::template Mixin<Derived>...
{
protected:
  constexpr Derived &
  self () noexcept
  {
    return static_cast<Derived &> (*this);
  }
  constexpr const Derived &
  self () const noexcept
  {
    return static_cast<const Derived &> (*this);
  }
};

// ============================================================
//  Predicate wrapper (used by Operators)
// ============================================================

/**
 * @brief Wraps a callable as a composable predicate.
 *
 * Supports &, |, ! composition.
 *
 * @tparam F Callable type: F(auto) -> bool
 *
 * Example:
 *   auto pos  = dsl::predicate([](int x){ return x > 0; });
 *   auto even = dsl::predicate([](int x){ return x % 2 == 0; });
 *   auto rule = pos & even;
 *   rule(4);   // true
 *   rule(3);   // false (odd)
 *   rule(-2);  // false (negative)
 */
template <typename F> struct Predicate
{
  F fn;
  explicit constexpr Predicate (F f) : fn (std::move (f)) {}

  template <typename T>
  constexpr bool
  operator() (T &&v) const
  {
    return fn (std::forward<T> (v));
  }

  /// Conjunction: both predicates must pass.
  template <typename G>
  constexpr auto
  operator& (Predicate<G> other) const
  {
    return dsl::Predicate{ [a = fn, b = other.fn] (auto &&v)
                             { return a (v) && b (v); } };
  }

  /// Disjunction: at least one predicate must pass.
  template <typename G>
  constexpr auto
  operator| (Predicate<G> other) const
  {
    return dsl::Predicate{ [a = fn, b = other.fn] (auto &&v)
                             { return a (v) || b (v); } };
  }

  /// Negation.
  constexpr auto
  operator!() const
  {
    return dsl::Predicate{ [a = fn] (auto &&v) { return !a (v); } };
  }
};

/**
 * @brief Factory for Predicate<F>.
 *
 * Example:
 *   auto is_even = dsl::predicate([](int x){ return x % 2 == 0; });
 */
template <typename F>
constexpr auto
predicate (F &&f)
{
  return Predicate<std::decay_t<F>>{ std::forward<F> (f) };
}

// ============================================================
//  Pipeline stage wrapper
// ============================================================

/**
 * @brief Wraps a callable as a pipeline stage for use with operator|.
 *
 * @tparam F Callable: F(T) -> U
 *
 * Example:
 *   auto double_it = dsl::pipe([](int x){ return x * 2; });
 *   auto result = 5 | double_it;  // 10
 */
template <typename F> struct PipeStage
{
  F fn;
  explicit constexpr PipeStage (F f) : fn (std::move (f)) {}
};

/**
 * @brief Factory for PipeStage<F>.
 *
 * Example:
 *   auto stage = dsl::pipe([](int x){ return x + 1; });
 *   auto r = 4 | stage;  // 5
 */
template <typename F>
constexpr auto
pipe (F &&f)
{
  return PipeStage<std::decay_t<F>>{ std::forward<F> (f) };
}

/// operator| for any value and a PipeStage.
template <typename T, typename F>
constexpr auto
operator| (T &&val, PipeStage<F> stage)
{
  return stage.fn (std::forward<T> (val));
}

// ============================================================
//  Feature: Pipeline
// ============================================================

/**
 * @brief Feature tag: adds pipeline (operator|) support to a DSL.
 *
 * Provides a wrap() method to lift a value into the pipeline.
 *
 * Usage:
 *   struct MyDSL : dsl::DSL<MyDSL, dsl::Pipeline> {};
 *   MyDSL m;
 *   auto r = m.wrap(10)
 *            | dsl::pipe([](int x){ return x * 2; })
 *            | dsl::pipe([](int x){ return x - 1; });
 *   // r == 19
 */
struct Pipeline
{
  template <typename Derived> struct Mixin
  {
    /**
     * @brief Lifts a value into the pipeline.
     * @param v Value to wrap.
     * @return v unchanged; subsequent | stages transform it.
     */
    template <typename T>
    static constexpr T
    wrap (T &&v)
    {
      return std::forward<T> (v);
    }
  };
};

// ============================================================
//  Feature: Operators
// ============================================================

/**
 * @brief Feature tag: adds predicate composition helpers to a DSL.
 *
 * Provides make_pred() as a named factory inside the DSL.
 *
 * Usage:
 *   struct MyDSL : dsl::DSL<MyDSL, dsl::Operators> {};
 *   auto rule = MyDSL::make_pred([](int x){ return x > 0; })
 *             & MyDSL::make_pred([](int x){ return x < 100; });
 *   rule(42);  // true
 *   rule(200); // false
 */
struct Operators
{
  template <typename Derived> struct Mixin
  {
    /**
     * @brief Creates a composable Predicate from a callable.
     * @param f Callable: f(T) -> bool
     */
    template <typename F>
    static constexpr auto
    make_pred (F &&f)
    {
      return dsl::predicate (std::forward<F> (f));
    }
  };
};

// ============================================================
//  PatternMatch: when / otherwise / match
// ============================================================

/**
 * @brief Compile-time string pattern tag for use with when<>.
 *
 * Wraps a FixedString so it can be used as a template argument
 * to distinguish pattern-based dispatch from value-based dispatch.
 *
 * @tparam S The pattern string (e.g., "[0-9]+").
 *
 * Example:
 *   dsl::when<dsl::pattern<"[0-9]+">>(handler)
 */
template <FixedString S> struct pattern
{
  static constexpr std::string_view value = S.view ();

  /**
   * @brief Minimal regex-like match: anchored prefix/suffix, literal chars,
   * [class], *, +.
   *
   * Supported syntax (subset):
   *   .       any character
   *   [abc]   character class
   *   [a-z]   range in class
   *   *       zero or more of previous
   *   +       one or more of previous
   *   ^       (ignored, match is always anchored at start)
   *   $       (ignored, match is always anchored at end)
   *
   * @param input String to test.
   * @return true if the entire input matches the pattern.
   */
  static constexpr bool
  matches (std::string_view input)
  {
    return match_here (S.view (), input);
  }

private:
  static constexpr bool
  match_class (std::string_view cls, char c)
  {
    for (std::size_t i = 0; i < cls.size ();)
      {
        if (i + 2 < cls.size () && cls[i + 1] == '-')
          {
            if (c >= cls[i] && c <= cls[i + 2])
              return true;
            i += 3;
          }
        else
          {
            if (cls[i] == c)
              return true;
            ++i;
          }
      }
    return false;
  }

  static constexpr bool
  match_one (char pat, std::string_view cls, char c)
  {
    if (pat == '[')
      return match_class (cls, c);
    if (pat == '.')
      return true;
    return pat == c;
  }

  static constexpr bool
  match_here (std::string_view pat, std::string_view str)
  {
    if (pat.empty ())
      return str.empty ();
    if (pat[0] == '^')
      return match_here (pat.substr (1), str);
    if (pat == "$")
      return str.empty ();

    // Parse class [...]
    std::string_view cls;
    std::size_t pat_advance = 1;
    char first = pat[0];
    if (first == '[')
      {
        auto end = pat.find (']', 1);
        if (end == std::string_view::npos)
          return false;
        cls = pat.substr (1, end - 1);
        pat_advance = end + 1;
      }

    // Check for quantifier
    char quant = 0;
    if (pat_advance < pat.size ()
        && (pat[pat_advance] == '*' || pat[pat_advance] == '+'))
      quant = pat[pat_advance++];

    auto rest = pat.substr (pat_advance);

    if (quant == '*')
      {
        // Try matching zero occurrences first, then one or more
        if (match_here (rest, str))
          return true;
        while (!str.empty () && match_one (first, cls, str[0]))
          {
            str.remove_prefix (1);
            if (match_here (rest, str))
              return true;
          }
        return false;
      }
    if (quant == '+')
      {
        // One or more
        if (str.empty () || !match_one (first, cls, str[0]))
          return false;
        str.remove_prefix (1);
        if (match_here (rest, str))
          return true;
        while (!str.empty () && match_one (first, cls, str[0]))
          {
            str.remove_prefix (1);
            if (match_here (rest, str))
              return true;
          }
        return false;
      }

    // Exactly one
    if (str.empty () || !match_one (first, cls, str[0]))
      return false;
    return match_here (rest, str.substr (1));
  }
};

// --- when<Key> clause ---

/**
 * @brief A single dispatch clause for dsl::match().
 *
 * Two specializations:
 *   when<EnumOrIntegralValue>(handler)  — value-based dispatch
 *   when<dsl::pattern<"...">>(handler)  — pattern-based dispatch
 *
 * @tparam Key  The value or pattern to match against.
 * @tparam F    Handler callable.
 */
template <auto Key, typename F> struct WhenClause
{
  F handler;
  using handler_type_or_void = F;
  explicit constexpr WhenClause (F f) : handler (std::move (f)) {}

  template <typename K, typename R, typename... Args>
  constexpr bool
  try_invoke (K key, std::optional<R> &out, Args &&...args) const
  {
    auto invoke = [&]
      {
        if constexpr (std::is_void_v<
                          std::invoke_result_t<const F &, K &, Args...>>)
          {
            std::invoke (handler, key, std::forward<Args> (args)...);
            out.emplace ();
          }
        else
          out.emplace (
              std::invoke (handler, key, std::forward<Args> (args)...));
      };
    using KeyT = std::remove_cvref_t<decltype (Key)>;
    if constexpr (requires { KeyT::matches (std::string_view{}); })
      {
        if constexpr (std::convertible_to<K, std::string_view>)
          {
            if (KeyT::matches (std::string_view (key)))
              {
                invoke ();
                return true;
              }
          }
      }
    else if constexpr (std::equality_comparable_with<K, decltype (Key)>)
      {
        if (key == Key)
          {
            invoke ();
            return true;
          }
      }
    return false;
  }
};

/**
 * @brief Factory for a when<Key> clause.
 *
 * Example (value-based):
 *   dsl::when<Color::Red>([](auto key){ return "red"; })
 *
 * Example (pattern-based):
 *   dsl::when<dsl::pattern<"[0-9]+">>(handler)
 */
template <auto Key, typename F>
constexpr auto
when (F &&f)
{
  return WhenClause<Key, std::decay_t<F>>{ std::forward<F> (f) };
}

/// Type-based pattern syntax: when<pattern<"...">>(handler).
template <typename Pattern, typename F>
  requires requires { Pattern::matches (std::string_view{}); }
constexpr auto
when (F &&f)
{
  return when<Pattern{}> (std::forward<F> (f));
}

// --- otherwise clause ---

/**
 * @brief Fallback clause for dsl::match() when no when<> matches.
 *
 * @tparam F Handler callable.
 *
 * Example:
 *   dsl::otherwise([](auto key){ return "unknown"; })
 */
template <typename F> struct OtherwiseClause
{
  F handler;
  using handler_type_or_void = F;
  explicit constexpr OtherwiseClause (F f) : handler (std::move (f)) {}

  template <typename K, typename R, typename... Args>
  constexpr bool
  try_invoke (K, std::optional<R> &, Args &&...) const
  {
    return false;
  }
};

/**
 * @brief Factory for an otherwise clause.
 */
template <typename F>
constexpr auto
otherwise (F &&f)
{
  return OtherwiseClause<std::decay_t<F>>{ std::forward<F> (f) };
}

// --- MatchTable ---

/**
 * @brief Dispatch table built from when<>/otherwise clauses.
 *
 * Created by dsl::match(). Call operator()(key, args...) to dispatch.
 * Handlers may all return void, or values with a common result type.
 *
 * @tparam Clauses  Tuple of WhenClause and OtherwiseClause types.
 *
 * Example:
 *   auto table = dsl::match(
 *       dsl::when<1>([](auto){ return "one"; }),
 *       dsl::when<2>([](auto){ return "two"; }),
 *       dsl::otherwise([](auto){ return "other"; })
 *   );
 *   table(1);  // "one"
 *   table(99); // "other"
 */
template <typename... Clauses> struct MatchTable
{
  std::tuple<Clauses...> clauses;
  explicit constexpr MatchTable (Clauses... cs) : clauses (std::move (cs)...)
  {
  }

  template <typename Key, typename... Args>
  constexpr auto
  operator() (Key key, Args &&...args) const
  {
    using RetT = std::common_type_t<std::invoke_result_t<
        const typename Clauses::handler_type_or_void &, Key &, Args...>...>;
    // Try each when<> clause in order
    using StoredT
        = std::conditional_t<std::is_void_v<RetT>, std::monostate, RetT>;
    std::optional<StoredT> result;
    bool has_otherwise = false;
    bool matched = std::apply (
        [&] (const auto &...c)
          {
            return (c.try_invoke (key, result, std::forward<Args> (args)...)
                    || ...);
          },
        clauses);
    if (!matched)
      {
        // Find and invoke the otherwise clause
        std::apply (
            [&] (const auto &...c)
              {
                ((
                     [&]
                       {
                         using Cls = std::remove_cvref_t<decltype (c)>;
                         if constexpr (std::is_same_v<
                                           Cls, OtherwiseClause<
                                                    typename Cls::
                                                        handler_type_or_void>>)
                           {
                             has_otherwise = true;
                             if (!result)
                               {
                                 if constexpr (std::is_void_v<RetT>)
                                   {
                                     std::invoke (
                                         c.handler, key,
                                         std::forward<Args> (args)...);
                                     result.emplace ();
                                   }
                                 else
                                   result.emplace (std::invoke (
                                       c.handler, key,
                                       std::forward<Args> (args)...));
                               }
                           }
                       }()),
                 ...);
              },
            clauses);
      }
    if (!result && !has_otherwise)
      throw std::runtime_error (
          "dsl::match: no clause matched and no otherwise");
    if constexpr (!std::is_void_v<RetT>)
      return std::move (*result);
  }
};

// Deduction guide
template <typename... Cs> MatchTable (Cs...) -> MatchTable<Cs...>;

/**
 * @brief Builds a MatchTable from when<>/otherwise clauses.
 *
 * Example:
 *   auto t = dsl::match(
 *       dsl::when<0>([](auto){ return "zero"; }),
 *       dsl::otherwise([](auto){ return "nonzero"; })
 *   );
 *   t(0);  // "zero"
 *   t(5);  // "nonzero"
 */
template <typename... Clauses>
constexpr auto
match (Clauses &&...cs)
{
  return MatchTable<std::decay_t<Clauses>...>{ std::forward<Clauses> (cs)... };
}

// ============================================================
//  Feature: PatternMatch
// ============================================================

/**
 * @brief Feature tag: adds pattern matching helpers to a DSL.
 *
 * Exposes dsl::match / dsl::when / dsl::otherwise as static methods
 * on the derived class for convenience.
 *
 * Usage:
 *   struct MyDSL : dsl::DSL<MyDSL, dsl::PatternMatch> {
 *       static constexpr auto table = dsl::match(
 *           dsl::when<1>([](auto){ return "one"; }),
 *           dsl::otherwise([](auto){ return "?"; })
 *       );
 *   };
 */
struct PatternMatch
{
  template <typename Derived> struct Mixin
  {
    // Feature presence marker; no additional methods needed since
    // dsl::match/when/otherwise are free functions in the dsl:: namespace.
  };
};

// ============================================================
//  AST: leaf / node / ASTNode
// ============================================================

/**
 * @brief A value-type AST node.
 *
 * Each node has a tag (compile-time string) and either:
 *   - A leaf value (string representation), or
 *   - A list of child nodes.
 *
 * Nodes are copyable, movable, and support dump() for S-expression output.
 */
class ASTNode
{
public:
  ASTNode () : tag_ (""), is_leaf_ (true) {}

  /// Construct a leaf node.
  ASTNode (std::string_view tag, std::string value)
      : tag_ (tag), value_ (std::move (value)), is_leaf_ (true)
  {
  }

  /// Construct an inner node with children.
  ASTNode (std::string_view tag, std::vector<ASTNode> children)
      : tag_ (tag), children_ (std::move (children)), is_leaf_ (false)
  {
  }

  /// @return The tag string of this node.
  std::string_view
  tag () const
  {
    return tag_;
  }

  /// @return true if this is a leaf (no children).
  bool
  is_leaf () const
  {
    return is_leaf_;
  }

  /// @return The leaf value (empty string if not a leaf).
  const std::string &
  value () const
  {
    return value_;
  }

  /// @return The children of this node (empty if leaf).
  const std::vector<ASTNode> &
  children () const
  {
    return children_;
  }

  /// @return Mutable reference to children.
  std::vector<ASTNode> &
  children ()
  {
    return children_;
  }

  /// @return The i-th child. Throws if out of range.
  const ASTNode &
  child (std::size_t i) const
  {
    return children_.at (i);
  }
  ASTNode &
  child (std::size_t i)
  {
    return children_.at (i);
  }

  /// @return Number of children.
  std::size_t
  size () const
  {
    return children_.size ();
  }

  /**
   * @brief Produces an S-expression string representation.
   *
   * Leaf:  "(tag value)"
   * Inner: "(tag child1 child2 ...)"
   *
   * Example:
   *   node<"add">(leaf<"num">(1), leaf<"num">(2)).dump()
   *   // => "(add (num 1) (num 2))"
   */
  std::string
  dump () const
  {
    std::ostringstream os;
    dump_impl (os);
    return os.str ();
  }

  bool
  operator== (const ASTNode &other) const
  {
    if (tag_ != other.tag_ || is_leaf_ != other.is_leaf_)
      return false;
    if (is_leaf_)
      return value_ == other.value_;
    return children_ == other.children_;
  }

private:
  void
  dump_impl (std::ostringstream &os) const
  {
    os << '(' << tag_;
    if (is_leaf_)
      {
        if (!value_.empty ())
          os << ' ' << value_;
      }
    else
      {
        for (auto &c : children_)
          {
            os << ' ';
            c.dump_impl (os);
          }
      }
    os << ')';
  }

  std::string tag_;
  std::string value_;
  std::vector<ASTNode> children_;
  bool is_leaf_ = true;
};

/**
 * @brief Creates a leaf AST node with the given tag and value.
 *
 * @tparam Tag Compile-time string tag.
 * @param val  The value (converted to string via ostringstream).
 * @return ASTNode leaf.
 *
 * Example:
 *   auto n = dsl::leaf<"num">(42);
 *   n.dump();  // "(num 42)"
 */
template <FixedString Tag, typename T>
ASTNode
leaf (T &&val)
{
  std::ostringstream os;
  os << std::forward<T> (val);
  return ASTNode{ Tag.view (), os.str () };
}

/// Overload for string_view values (avoids extra stream).
template <FixedString Tag>
ASTNode
leaf (std::string_view val)
{
  return ASTNode{ Tag.view (), std::string (val) };
}

/// Overload for const char* values.
template <FixedString Tag>
ASTNode
leaf (const char *val)
{
  return ASTNode{ Tag.view (), std::string (val) };
}

/**
 * @brief Creates an inner AST node with the given tag and children.
 *
 * @tparam Tag Compile-time string tag.
 * @param children  Variadic list of ASTNode children.
 * @return ASTNode inner node.
 *
 * Example:
 *   auto n = dsl::node<"add">(dsl::leaf<"x">(1), dsl::leaf<"y">(2));
 *   n.dump();  // "(add (x 1) (y 2))"
 */
template <FixedString Tag, typename... Children>
  requires (std::convertible_to<Children, ASTNode> && ...)
ASTNode
node (Children &&...children)
{
  std::vector<ASTNode> v;
  v.reserve (sizeof...(children));
  (v.emplace_back (std::forward<Children> (children)), ...);
  return ASTNode{ Tag.view (), std::move (v) };
}

// ============================================================
//  Feature: AST
// ============================================================

/**
 * @brief Feature tag: adds AST construction helpers to a DSL.
 *
 * Provides make_leaf() and make_node() as member functions.
 *
 * Usage:
 *   struct MyDSL : dsl::DSL<MyDSL, dsl::AST> {};
 *   MyDSL m;
 *   auto tree = dsl::node<"root">(dsl::leaf<"val">(42));
 */
struct AST
{
  template <typename Derived> struct Mixin
  {
    /**
     * @brief Creates a leaf node (convenience wrapper).
     */
    template <FixedString Tag, typename T>
    static ASTNode
    make_leaf (T &&val)
    {
      return dsl::leaf<Tag> (std::forward<T> (val));
    }

    /**
     * @brief Creates an inner node (convenience wrapper).
     */
    template <FixedString Tag, typename... Children>
      requires (std::convertible_to<Children, ASTNode> && ...)
    static ASTNode
    make_node (Children &&...children)
    {
      return dsl::node<Tag> (std::forward<Children> (children)...);
    }
  };
};

// ============================================================
//  Rewrite: rule / rewrite_set
// ============================================================

/**
 * @brief A single rewrite rule: predicate + transformer.
 *
 * @tparam Tag   Name of the rule (for debugging/logging).
 * @tparam Pred  Callable: Pred(const ASTNode&) -> bool
 * @tparam Trans Callable: Trans(const ASTNode&) -> ASTNode
 *
 * Example:
 *   auto r = dsl::rule<"elim-double-neg">(
 *       [](const ASTNode& n){ return n.tag()=="not" &&
 * n.child(0).tag()=="not"; },
 *       [](const ASTNode& n){ return n.child(0).child(0); }
 *   );
 */
template <FixedString Tag, typename Pred, typename Trans> struct RewriteRule
{
  Pred pred;
  Trans trans;
  static constexpr std::string_view name = Tag.view ();

  constexpr RewriteRule (Pred p, Trans t)
      : pred (std::move (p)), trans (std::move (t))
  {
  }

  /**
   * @brief Attempts to apply this rule to a node.
   * @param n The node to test and potentially transform.
   * @return The transformed node if pred matched, or std::nullopt.
   */
  std::optional<ASTNode>
  try_apply (const ASTNode &n) const
  {
    if (pred (n))
      return trans (n);
    return std::nullopt;
  }
};

/**
 * @brief Factory for RewriteRule.
 *
 * @tparam Tag  Rule name (FixedString NTTP).
 * @param pred  Predicate: pred(const ASTNode&) -> bool
 * @param trans Transformer: trans(const ASTNode&) -> ASTNode
 */
template <FixedString Tag, typename Pred, typename Trans>
constexpr auto
rule (Pred &&p, Trans &&t)
{
  return RewriteRule<Tag, std::decay_t<Pred>, std::decay_t<Trans>>{
    std::forward<Pred> (p), std::forward<Trans> (t)
  };
}

/**
 * @brief A set of rewrite rules applied repeatedly until fixpoint.
 *
 * @tparam Rules  Variadic list of RewriteRule types.
 *
 * Example:
 *   auto rules = dsl::rewrite_set(
 *       dsl::rule<"r1">(pred1, trans1),
 *       dsl::rule<"r2">(pred2, trans2)
 *   );
 *   auto optimized = rules.apply(tree);
 */
template <typename... Rules> struct RewriteSet
{
  std::tuple<Rules...> rules;
  std::size_t max_iterations = 100;

  explicit constexpr RewriteSet (Rules... rs) : rules (std::move (rs)...) {}

  /**
   * @brief Applies all rules bottom-up until no rule fires or max iterations
   * reached.
   * @param root The AST to rewrite.
   * @return The rewritten AST.
   */
  ASTNode
  apply (ASTNode root) const
  {
    for (std::size_t i = 0; i < max_iterations; ++i)
      {
        auto [changed, result] = rewrite_once (root);
        if (!changed)
          return result;
        root = std::move (result);
      }
    return root;
  }

private:
  /// Single bottom-up pass: rewrite children first, then try rules on the
  /// node.
  std::pair<bool, ASTNode>
  rewrite_once (const ASTNode &n) const
  {
    bool any_changed = false;

    // Recursively rewrite children
    std::vector<ASTNode> new_children;
    if (!n.is_leaf ())
      {
        new_children.reserve (n.children ().size ());
        for (auto &child : n.children ())
          {
            auto [changed, rewritten] = rewrite_once (child);
            any_changed |= changed;
            new_children.push_back (std::move (rewritten));
          }
      }

    ASTNode current
        = n.is_leaf () ? n : ASTNode{ n.tag (), std::move (new_children) };

    // Try each rule on the current node
    std::apply (
        [&] (const auto &...r)
          {
            (
                [&]
                  {
                    if (auto result = r.try_apply (current))
                      {
                        current = std::move (*result);
                        any_changed = true;
                      }
                  }(),
                ...);
          },
        rules);

    return { any_changed, current };
  }
};

/**
 * @brief Factory for RewriteSet.
 *
 * Example:
 *   auto rs = dsl::rewrite_set(rule1, rule2, rule3);
 *   auto tree2 = rs.apply(tree1);
 */
template <typename... Rules>
constexpr auto
rewrite_set (Rules &&...rs)
{
  return RewriteSet<std::decay_t<Rules>...>{ std::forward<Rules> (rs)... };
}

// ============================================================
//  Feature: Rewrite
// ============================================================

/**
 * @brief Feature tag: adds rewrite capabilities to a DSL.
 *
 * Provides a rewrite() convenience method.
 *
 * Usage:
 *   struct MyDSL : dsl::DSL<MyDSL, dsl::AST, dsl::Rewrite> {
 *       static inline auto rules = dsl::rewrite_set(...);
 *   };
 *   MyDSL m;
 *   auto optimized = m.rewrite(tree);
 */
struct Rewrite
{
  template <typename Derived> struct Mixin
  {
    /**
     * @brief Applies the Derived::rules rewrite set to the given tree.
     * @param tree The AST to rewrite.
     * @return Rewritten AST.
     *
     * Requires that Derived defines a static `rules` member of type
     * RewriteSet.
     */
    ASTNode
    rewrite (const ASTNode &tree) const
      requires requires { Derived::rules; }
    {
      return Derived::rules.apply (tree);
    }
  };
};

// ============================================================
//  ExprTemplates: lazy expression trees
// ============================================================

/**
 * @brief Tag type indicating a terminal (leaf) in an expression template tree.
 */
struct ExprTerminal
{
};

/**
 * @brief Binary expression node in an expression template tree.
 *
 * @tparam Op  Operation tag (e.g., std::plus<>, std::multiplies<>).
 * @tparam L   Left operand type.
 * @tparam R   Right operand type.
 *
 * Evaluation is deferred until .eval() is called.
 */
template <typename Op, typename L, typename R> struct BinExpr
{
  L lhs;
  R rhs;

  constexpr BinExpr (L l, R r) : lhs (std::move (l)), rhs (std::move (r)) {}

  /**
   * @brief Evaluates the expression tree recursively.
   *
   * For terminal nodes, returns the stored value.
   * For binary nodes, evaluates both sides and applies Op.
   */
  constexpr auto
  eval () const
  {
    auto l = eval_operand (lhs);
    auto r = eval_operand (rhs);
    return Op{}(l, r);
  }

private:
  template <typename T>
  static constexpr auto
  eval_operand (const T &operand)
  {
    if constexpr (requires { operand.eval (); })
      {
        return operand.eval ();
      }
    else if constexpr (requires { operand.expr_value (); })
      {
        return operand.expr_value ();
      }
    else
      {
        return operand;
      }
  }
};

/**
 * @brief Unary expression node.
 *
 * @tparam Op  Operation tag (e.g., std::negate<>).
 * @tparam E   Operand type.
 */
template <typename Op, typename E> struct UnaryExpr
{
  E operand;

  explicit constexpr UnaryExpr (E e) : operand (std::move (e)) {}

  constexpr auto
  eval () const
  {
    if constexpr (requires { operand.eval (); })
      {
        return Op{}(operand.eval ());
      }
    else if constexpr (requires { operand.expr_value (); })
      {
        return Op{}(operand.expr_value ());
      }
    else
      {
        return Op{}(operand);
      }
  }
};

// ============================================================
//  Feature: ExprTemplates
// ============================================================

/**
 * @brief Feature tag: adds expression template operators to a DSL.
 *
 * The derived class must provide an expr_value() method that returns
 * the underlying value for evaluation.
 *
 * Provides: operator+, operator-, operator*, operator/ (binary)
 *           operator- (unary negation)
 *
 * Usage:
 *   struct Scalar : dsl::DSL<Scalar, dsl::ExprTemplates> {
 *       double val;
 *       double expr_value() const { return val; }
 *   };
 *   Scalar a{3.0}, b{4.0};
 *   auto expr = a + b * a;   // lazy: no computation
 *   double r = expr.eval();  // 3.0 + 4.0*3.0 = 15.0
 */
struct ExprTemplates
{
  template <typename Derived> struct Mixin
  {
    /// operator+ (binary)
    template <typename R>
    friend constexpr auto
    operator+ (const Derived &lhs, const R &rhs)
    {
      return BinExpr<std::plus<>, Derived, R>{ lhs, rhs };
    }

    /// operator- (binary)
    template <typename R>
    friend constexpr auto
    operator- (const Derived &lhs, const R &rhs)
    {
      return BinExpr<std::minus<>, Derived, R>{ lhs, rhs };
    }

    /// operator* (binary)
    template <typename R>
    friend constexpr auto
    operator* (const Derived &lhs, const R &rhs)
    {
      return BinExpr<std::multiplies<>, Derived, R>{ lhs, rhs };
    }

    /// operator/ (binary)
    template <typename R>
    friend constexpr auto
    operator/ (const Derived &lhs, const R &rhs)
    {
      return BinExpr<std::divides<>, Derived, R>{ lhs, rhs };
    }

    /// Unary negation
    friend constexpr auto
    operator- (const Derived &e)
    {
      return UnaryExpr<std::negate<>, Derived>{ e };
    }
  };
};

// Also allow BinExpr on the left side of further operations:

template <typename Op1, typename L1, typename R1, typename R>
constexpr auto
operator+ (const BinExpr<Op1, L1, R1> &lhs, const R &rhs)
{
  return BinExpr<std::plus<>, BinExpr<Op1, L1, R1>, R>{ lhs, rhs };
}

template <typename Op1, typename L1, typename R1, typename R>
constexpr auto
operator- (const BinExpr<Op1, L1, R1> &lhs, const R &rhs)
{
  return BinExpr<std::minus<>, BinExpr<Op1, L1, R1>, R>{ lhs, rhs };
}

template <typename Op1, typename L1, typename R1, typename R>
constexpr auto
operator* (const BinExpr<Op1, L1, R1> &lhs, const R &rhs)
{
  return BinExpr<std::multiplies<>, BinExpr<Op1, L1, R1>, R>{ lhs, rhs };
}

template <typename Op1, typename L1, typename R1, typename R>
constexpr auto
operator/ (const BinExpr<Op1, L1, R1> &lhs, const R &rhs)
{
  return BinExpr<std::divides<>, BinExpr<Op1, L1, R1>, R>{ lhs, rhs };
}

template <typename Op, typename L, typename R>
constexpr auto
operator- (const BinExpr<Op, L, R> &expr)
{
  return UnaryExpr<std::negate<>, BinExpr<Op, L, R>>{ expr };
}

template <typename Op, typename E>
constexpr auto
operator- (const UnaryExpr<Op, E> &expr)
{
  return UnaryExpr<std::negate<>, UnaryExpr<Op, E>>{ expr };
}

template <typename Op, typename E, typename R>
constexpr auto
operator+ (const UnaryExpr<Op, E> &lhs, const R &rhs)
{
  return BinExpr<std::plus<>, UnaryExpr<Op, E>, R>{ lhs, rhs };
}

template <typename Op, typename E, typename R>
constexpr auto
operator- (const UnaryExpr<Op, E> &lhs, const R &rhs)
{
  return BinExpr<std::minus<>, UnaryExpr<Op, E>, R>{ lhs, rhs };
}

template <typename Op, typename E, typename R>
constexpr auto
operator* (const UnaryExpr<Op, E> &lhs, const R &rhs)
{
  return BinExpr<std::multiplies<>, UnaryExpr<Op, E>, R>{ lhs, rhs };
}

template <typename Op, typename E, typename R>
constexpr auto
operator/ (const UnaryExpr<Op, E> &lhs, const R &rhs)
{
  return BinExpr<std::divides<>, UnaryExpr<Op, E>, R>{ lhs, rhs };
}

// ============================================================
//  CustomLiterals: literal suffix registration
// ============================================================

/**
 * @brief A single literal suffix entry.
 *
 * @tparam Suffix  The suffix string (e.g., "_km").
 * @tparam F       Callable: F(long double) -> T
 */
template <FixedString Suffix, typename F> struct LiteralEntry
{
  F handler;
  static constexpr std::string_view suffix = Suffix.view ();

  explicit constexpr LiteralEntry (F f) : handler (std::move (f)) {}
};

/**
 * @brief Factory for LiteralEntry.
 *
 * @tparam Suffix  The suffix string (FixedString NTTP).
 * @param f        Handler: f(long double) -> T
 *
 * Example:
 *   dsl::lit<"_km">([](long double v){ return v * 1000.0L; })
 */
template <FixedString Suffix, typename F>
constexpr auto
lit (F &&f)
{
  return LiteralEntry<Suffix, std::decay_t<F>>{ std::forward<F> (f) };
}

/**
 * @brief A set of literal suffix entries for runtime parsing.
 *
 * @tparam Entries  Variadic list of LiteralEntry types.
 *
 * Example:
 *   constexpr auto lits = dsl::literal_set(
 *       dsl::lit<"_km">([](long double v){ return v * 1000.0L; }),
 *       dsl::lit<"_m"> ([](long double v){ return v; })
 *   );
 *   auto val = lits.parse("3.5_km");  // 3500.0L
 */
template <typename... Entries> struct LiteralSet
{
  std::tuple<Entries...> entries;

  explicit constexpr LiteralSet (Entries... es) : entries (std::move (es)...)
  {
  }

  /**
   * @brief Parses a string like "3.5_km" by finding the matching suffix.
   *
   * @param input  The full literal string (e.g., "3.5_km").
   * @return The result of applying the matched handler to the numeric part.
   * @throws std::runtime_error if no suffix matches.
   */
  long double
  parse (std::string_view input) const
  {
    long double result = 0.0L;
    bool found = false;

    std::apply (
        [&] (const auto &...e)
          {
            (
                [&]
                  {
                    if (found)
                      return;
                    auto suf = e.suffix;
                    if (input.size () > suf.size ()
                        && input.substr (input.size () - suf.size ()) == suf)
                      {
                        auto num_str
                            = input.substr (0, input.size () - suf.size ());
                        long double num = std::stold (std::string (num_str));
                        result = e.handler (num);
                        found = true;
                      }
                  }(),
                ...);
          },
        entries);

    if (!found)
      {
        throw std::runtime_error (
            std::string ("dsl::LiteralSet::parse: no suffix matched for '")
            + std::string (input) + "'");
      }
    return result;
  }
};

/**
 * @brief Factory for LiteralSet.
 *
 * Example:
 *   auto ls = dsl::literal_set(
 *       dsl::lit<"_km">([](long double v){ return v * 1000.0L; }),
 *       dsl::lit<"_cm">([](long double v){ return v / 100.0L; })
 *   );
 */
template <typename... Entries>
constexpr auto
literal_set (Entries &&...es)
{
  return LiteralSet<std::decay_t<Entries>...>{ std::forward<Entries> (es)... };
}

// ============================================================
//  Feature: CustomLiterals
// ============================================================

/**
 * @brief Feature tag: adds literal parsing support to a DSL.
 *
 * The derived class must define a static `literals` member of type LiteralSet.
 *
 * Usage:
 *   struct UnitsDSL : dsl::DSL<UnitsDSL, dsl::CustomLiterals> {
 *       static constexpr auto literals = dsl::literal_set(
 *           dsl::lit<"_km">([](long double v){ return v * 1000.0L; }),
 *           dsl::lit<"_m"> ([](long double v){ return v; })
 *       );
 *   };
 *   auto val = UnitsDSL::parse_literal("5.0_km");  // 5000.0
 */
struct CustomLiterals
{
  template <typename Derived> struct Mixin
  {
    /**
     * @brief Parses a literal string using the Derived::literals set.
     * @param input  String like "3.5_km".
     * @return Parsed value.
     */
    static long double
    parse_literal (std::string_view input)
      requires requires { Derived::literals; }
    {
      return Derived::literals.parse (input);
    }
  };
};

/**
 * @brief Feature tag: adds cache invalidation helper for memoized DSL state.
 *
 * The derived DSL is expected to define `memo_cache` (typically an
 * unordered_map). clear_cache() erases all entries. Thread-safety is
 * intentionally not provided.
 */
struct Memoization
{
  template <typename Derived> struct Mixin
  {
    /// Clears all cached entries stored in `Derived::memo_cache`.
    void
    clear_cache ()
    {
      static_cast<Derived &> (*this).memo_cache.clear ();
    }
  };
};
/** @brief Feature tag for lazy-evaluation related DSL integrations. */
struct LazyFeature
{
  template <typename Derived> struct Mixin
  {
  };
};
/** @brief Feature tag for monadic combinator integrations. */
struct Monadic
{
  template <typename Derived> struct Mixin
  {
  };
};
/** @brief Feature tag for Result-based error-flow integrations. */
struct ResultFeature
{
  template <typename Derived> struct Mixin
  {
  };
};
/** @brief Feature tag for combinatory parser integrations. */
struct CombinatorParser
{
  template <typename Derived> struct Mixin
  {
  };
};
/** @brief Feature tag for task-pipeline integrations. */
struct TaskPipeline
{
  template <typename Derived> struct Mixin
  {
  };
};

/**
 * @brief Wraps a callable with a memoization cache keyed by the first
 * argument.
 *
 * This helper is suitable for expensive pure functions where repeated calls
 * with the same key should return cached results. The key type must be
 * hashable by `std::hash<Key>`. This helper is intentionally not thread-safe.
 *
 * @tparam Key Cache key type.
 * @tparam Value Cached value type.
 * @tparam Fn Callable type with signature compatible with `Value(const Key&)`.
 * @param fn Callable to memoize.
 * @return Callable object that performs memoized lookup.
 *
 * Example:
 *   auto fib = dsl::memoize<int, long long>([](int n){ return n < 2 ? n : 1LL;
 * });
 */
template <typename Key, typename Value, typename Fn> class MemoizedCallable
{
public:
  /// Constructs a memoized callable wrapper.
  explicit MemoizedCallable (Fn fn) : fn_ (std::move (fn)) {}
  /// Evaluates or returns cached value.
  Value
  operator() (const Key &key)
  {
    if (auto it = cache_.find (key); it != cache_.end ())
      return it->second;
    auto value = fn_ (key);
    cache_.emplace (key, value);
    return value;
  }
  /// Clears the memoization cache.
  void
  clear_cache ()
  {
    cache_.clear ();
  }

private:
  Fn fn_;
  std::unordered_map<Key, Value> cache_{};
};
template <typename Key, typename Value, typename Fn>
auto
memoize (Fn &&fn)
{
  return MemoizedCallable<Key, Value, std::decay_t<Fn>>{ std::forward<Fn> (
      fn) };
}

/**
 * @brief Deferred single-shot computation wrapper.
 *
 * Lazy<T> stores a callable and evaluates it only on first access through
 * get()/force(). The computed value is cached for subsequent reads.
 * Unlike ExprTemplates, this models one deferred computation, not an
 * expression tree. This type is not thread-safe by default.
 *
 * @tparam T Value produced by the deferred computation.
 *
 * Example:
 *   dsl::Lazy<std::string> cfg([]{ return std::string("loaded"); });
 *   auto& v = cfg.get();
 */
template <typename T> class Lazy
{
public:
  /// Creates lazy value from producer callable.
  explicit Lazy (std::function<T ()> producer)
      : producer_ (std::move (producer))
  {
  }
  /// Computes the value on first access and returns cached reference.
  T &
  get ()
  {
    if (!value_)
      value_ = producer_ ();
    return *value_;
  }
  /// Alias of get().
  T &
  force ()
  {
    return get ();
  }
  /// Indicates whether value has already been computed.
  bool
  is_computed () const noexcept
  {
    return value_.has_value ();
  }

private:
  std::function<T ()> producer_;
  std::optional<T> value_{};
};

/**
 * @brief Optional-like wrapper with monadic method chaining.
 *
 * This type wraps std::optional semantics and adds fluent
 * map/flat_map/filter/or_else. Monadic laws (left identity/right
 * identity/associativity) apply when map/flat_map functions are pure and
 * side-effect free.
 *
 * @tparam T Contained value type.
 *
 * Example:
 *   auto out = dsl::Maybe<int>(4).map([](int x){ return x + 1; }).or_else(0);
 */
template <typename T> class Maybe
{
public:
  /// Constructs empty Maybe.
  Maybe () = default;
  /// Constructs Maybe with a value.
  Maybe (T value) : value_ (std::move (value)) {}
  /// Constructs Maybe from std::optional.
  Maybe (std::optional<T> value) : value_ (std::move (value)) {}
  /// Checks whether a value is present.
  bool
  has_value () const noexcept
  {
    return value_.has_value ();
  }
  /// Returns underlying std::optional.
  const std::optional<T> &
  as_optional () const
  {
    return value_;
  }
  /// Applies function to contained value, if present.
  /// Reference results are copied into the returned Maybe.
  template <typename Fn>
  auto
  map (Fn &&fn) const
      -> Maybe<std::decay_t<decltype (fn (std::declval<const T &> ()))>>
  {
    using U = std::decay_t<decltype (fn (*value_))>;
    if (!value_)
      return Maybe<U>{};
    return Maybe<U>{ fn (*value_) };
  }
  /// Applies function returning Maybe-like type, if value is present.
  template <typename Fn>
  auto
  flat_map (Fn &&fn) const -> decltype (fn (std::declval<const T &> ()))
  {
    using R = decltype (fn (*value_));
    if (!value_)
      return R{};
    return fn (*value_);
  }
  /// Retains value only if predicate passes.
  template <typename Pred>
  Maybe
  filter (Pred &&pred) const
  {
    if (value_ && pred (*value_))
      return *this;
    return Maybe{};
  }
  /// Returns contained value or fallback.
  T
  or_else (T fallback) const
  {
    return value_.value_or (std::move (fallback));
  }

private:
  std::optional<T> value_{};
};
template <typename Opt, typename Fn>
auto
map (const Opt &opt, Fn &&fn)
    -> std::optional<std::decay_t<decltype (fn (*opt))>>
{
  if (!opt)
    return std::nullopt;
  return fn (*opt);
}
template <typename Opt, typename Fn>
auto
flat_map (const Opt &opt, Fn &&fn) -> decltype (fn (*opt))
{
  using R = decltype (fn (*opt));
  if (!opt)
    return R{};
  return fn (*opt);
}
template <typename Opt, typename Pred>
auto
filter (const Opt &opt, Pred &&pred) -> Opt
{
  if (opt && pred (*opt))
    return opt;
  return std::nullopt;
}
template <typename Opt, typename T>
T
or_else (const Opt &opt, T fallback)
{
  return opt.value_or (std::move (fallback));
}

template <typename T, typename E> class Result
{
public:
  /// Constructs an Ok result.
  Result (T value) : data_ (std::in_place_index<0>, std::move (value)) {}
  /// Constructs an Err result (disabled when T == E to avoid ambiguity).
  Result (E error)
    requires (!std::same_as<T, E>)
      : data_ (std::in_place_index<1>, std::move (error))
  {
  }
  /// True when value branch is active.
  bool
  is_ok () const
  {
    return data_.index () == 0;
  }
  /// True when error branch is active.
  bool
  is_err () const
  {
    return data_.index () == 1;
  }
  /// Returns value or throws if Err.
  T
  unwrap () const
  {
    if (!is_ok ())
      throw std::runtime_error ("dsl::Result::unwrap called on Err");
    return std::get<0> (data_);
  }
  /// Returns the error or throws if Ok (mirrors D Result.unwrap_err).
  E
  unwrap_err () const
  {
    if (is_ok ())
      throw std::runtime_error ("dsl::Result::unwrap_err called on Ok");
    return std::get<1> (data_);
  }
  /// Returns value or fallback when Err.
  T
  unwrap_or (T fallback) const
  {
    return is_ok () ? std::get<0> (data_) : std::move (fallback);
  }
  /// Maps Ok value with function.
  template <typename Fn>
  auto
  map (Fn &&fn) const
      -> Result<std::decay_t<decltype (fn (std::declval<const T &> ()))>, E>
  {
    using U = std::decay_t<decltype (fn (std::declval<const T &> ()))>;
    if (is_ok ())
      return Result<U, E>{ fn (std::get<0> (data_)) };
    return Result<U, E>::from_err (std::get<1> (data_));
  }
  /// Chains operation producing another Result.
  template <typename Fn>
  auto
  and_then (Fn &&fn) const -> decltype (fn (std::declval<const T &> ()))
  {
    using R = decltype (fn (std::declval<const T &> ()));
    if (is_ok ())
      return fn (std::get<0> (data_));
    return R::from_err (std::get<1> (data_));
  }
  /**
   * @brief Transforms the error payload while keeping success values
   * unchanged.
   *
   * @tparam Fn Error transformer callable.
   * @param fn Function applied only when this is an Err.
   * @return Result<T, E2> with transformed error type.
   */
  template <typename Fn>
  auto
  map_err (Fn &&fn) const
      -> Result<T, std::decay_t<decltype (fn (std::declval<const E &> ()))>>
  {
    using E2 = std::decay_t<decltype (fn (std::declval<const E &> ()))>;
    if (is_ok ())
      return Result<T, E2>::from_ok (std::get<0> (data_));
    return Result<T, E2>::from_err (fn (std::get<1> (data_)));
  }
  /// Factory for Ok value.
  static Result
  from_ok (T value)
  {
    return Result{ std::move (value) };
  }
  /// Factory for Err value.
  static Result
  from_err (E error)
  {
    return Result (std::in_place_index<1>, std::move (error));
  }

private:
  Result (std::in_place_index_t<1>, E error)
      : data_ (std::in_place_index<1>, std::move (error))
  {
  }
  std::variant<T, E> data_;
};
template <typename T> struct OkWrap
{
  T value;
};
template <typename E> struct ErrWrap
{
  E error;
};
template <typename T>
OkWrap<T>
Ok (T value)
{
  return { std::move (value) };
}
template <typename E>
ErrWrap<E>
Err (E error)
{
  return { std::move (error) };
}

/**
 * @brief Mutable parser input stream for combinatory parsers.
 *
 * ParsecInput tracks source text and cursor position and provides primitive
 * operations used by low-level parser callables.
 */
struct ParsecInput
{
  std::string_view source{};
  std::size_t pos{ 0 };
  char
  peek () const
  {
    return pos < source.size () ? source[pos] : '\0';
  }
  bool
  eof () const
  {
    return pos >= source.size ();
  }
  char
  consume ()
  {
    return eof () ? '\0' : source[pos++];
  }
  std::string_view
  get_span (std::size_t start) const
  {
    return source.substr (start, pos - start);
  }
};

inline Result<std::string, std::string>
load_parse_input_file (const std::string &path)
{
  std::ifstream in (path, std::ios::in | std::ios::binary);
  if (!in)
    return Result<std::string, std::string>::from_err (
        "dsl::load_parse_input_file: cannot open '" + path + "'");
  std::ostringstream ss;
  ss << in.rdbuf ();
  if (!in.good () && !in.eof ())
    return Result<std::string, std::string>::from_err (
        "dsl::load_parse_input_file: read failed for '" + path + "'");
  return Result<std::string, std::string>::from_ok (ss.str ());
}
enum class ParseFailureKind
{
  Soft,
  Committed
};

struct ParseError
{
  std::size_t pos{ 0 };
  ParseFailureKind kind{ ParseFailureKind::Soft };
  std::vector<std::string> expected{};
};

template <typename T> struct ExpectedResult
{
  using value_type = T;

  std::optional<T> value{};
  ParseError error{};

  ExpectedResult () = default;
  ExpectedResult (std::nullopt_t) : value (std::nullopt) {}
  ExpectedResult (const T &v) : value (v) {}
  ExpectedResult (T &&v) : value (std::move (v)) {}

  static ExpectedResult
  failure (std::size_t pos, ParseFailureKind kind = ParseFailureKind::Soft,
           std::vector<std::string> expected = {})
  {
    ExpectedResult out{};
    out.error = ParseError{ pos, kind, std::move (expected) };
    return out;
  }

  explicit
  operator bool () const
  {
    return value.has_value ();
  }
  T &
  operator* ()
  {
    return *value;
  }
  const T &
  operator* () const
  {
    return *value;
  }
};

/**
 * @brief Functional parser wrapper around `ExpectedResult<T>(ParsecInput&)`.
 *
 * @tparam T Parse output type.
 */
template <typename T> struct Parser
{
  std::function<ExpectedResult<T> (ParsecInput &)> parse;
  ExpectedResult<T>
  operator() (ParsecInput &input) const
  {
    return parse (input);
  }
};

inline void
merge_error (ParseError &dst, const ParseError &src)
{
  if (src.pos > dst.pos)
    {
      dst = src;
      return;
    }
  if (src.pos < dst.pos)
    return;
  if (src.kind == ParseFailureKind::Committed)
    dst.kind = ParseFailureKind::Committed;
  for (const auto &label : src.expected)
    {
      if (std::find (dst.expected.begin (), dst.expected.end (), label)
          == dst.expected.end ())
        dst.expected.push_back (label);
    }
}

template <typename T>
ExpectedResult<T>
fail_expected (const ParsecInput &in, std::string label,
               ParseFailureKind kind = ParseFailureKind::Soft)
{
  return ExpectedResult<T>::failure (in.pos, kind, { std::move (label) });
}

template <typename Fn>
auto
parser (Fn &&fn)
{
  using Ret = decltype (fn (std::declval<ParsecInput &> ()));
  using T = typename Ret::value_type;
  return Parser<T>{ std::forward<Fn> (fn) };
}

template <typename T>
Parser<std::vector<T>>
operator* (const Parser<T> &p)
{
  return parser (
      [p] (ParsecInput &in) -> ExpectedResult<std::vector<T>>
        {
          std::vector<T> out;
          ParseError best_err{};
          while (true)
            {
              std::size_t save = in.pos;
              auto r = p (in);
              if (!r)
                {
                  merge_error (best_err, r.error);
                  if (r.error.kind == ParseFailureKind::Committed)
                    return ExpectedResult<std::vector<T>>::failure (
                        best_err.pos, best_err.kind, best_err.expected);
                  in.pos = save;
                  break;
                }
              if (in.pos == save)
                return fail_expected<std::vector<T>> (
                    in, "<repetition must consume input>",
                    ParseFailureKind::Committed);
              out.push_back (std::move (*r));
            }
          return out;
        });
}
template <typename A, typename B>
Parser<std::pair<A, B>>
operator& (const Parser<A> &a, const Parser<B> &b)
{
  return parser (
      [a, b] (ParsecInput &in) -> ExpectedResult<std::pair<A, B>>
        {
          auto save = in.pos;
          auto ra = a (in);
          if (!ra)
            return ExpectedResult<std::pair<A, B>>::failure (
                ra.error.pos, ra.error.kind, ra.error.expected);
          auto rb = b (in);
          if (!rb)
            {
              bool consumed = in.pos != save;
              in.pos = save;
              auto kind = rb.error.kind;
              if (consumed)
                kind = ParseFailureKind::Committed;
              return ExpectedResult<std::pair<A, B>>::failure (
                  rb.error.pos, kind, rb.error.expected);
            }
          return std::make_pair (std::move (*ra), std::move (*rb));
        });
}
template <typename T>
Parser<T>
operator| (const Parser<T> &a, const Parser<T> &b)
{
  return parser (
      [a, b] (ParsecInput &in) -> ExpectedResult<T>
        {
          auto save = in.pos;
          auto ra = a (in);
          if (ra)
            return ra;
          if (ra.error.kind == ParseFailureKind::Committed)
            return ra;
          in.pos = save;
          auto rb = b (in);
          if (!rb)
            merge_error (rb.error, ra.error);
          return rb;
        });
}
template <typename T>
Parser<std::optional<T>>
optional (const Parser<T> &p)
{
  return parser (
      [p] (ParsecInput &in) -> ExpectedResult<std::optional<T>>
        {
          auto save = in.pos;
          auto r = p (in);
          if (!r)
            {
              if (r.error.kind == ParseFailureKind::Committed)
                return ExpectedResult<std::optional<T>>::failure (
                    r.error.pos, r.error.kind, r.error.expected);
              in.pos = save;
              return std::optional<T>{};
            }
          return std::optional<T>{ std::move (*r) };
        });
}

template <typename T>
Parser<T>
try_parse (const Parser<T> &p)
{
  return parser (
      [p] (ParsecInput &in) -> ExpectedResult<T>
        {
          auto save = in.pos;
          auto r = p (in);
          if (!r)
            {
              in.pos = save;
              r.error.kind = ParseFailureKind::Soft;
            }
          return r;
        });
}

template <typename T>
Parser<T>
labeled (const Parser<T> &p, std::string expected)
{
  return parser (
      [p,
       expected = std::move (expected)] (ParsecInput &in) -> ExpectedResult<T>
        {
          auto r = p (in);
          if (!r)
            r.error.expected = { expected };
          return r;
        });
}

template <typename T> struct ParseOutcome
{
  std::optional<T> value{};
  ParseError error{};
};

template <typename T>
ParseOutcome<T>
run_parser (const Parser<T> &p, std::string_view source)
{
  ParsecInput in{ source, 0 };
  auto r = p (in);
  if (!r)
    return { std::nullopt, r.error };
  if (!in.eof ())
    {
      ParseError trailing{ in.pos,
                           ParseFailureKind::Committed,
                           { "<end-of-input>" } };
      return { std::nullopt, trailing };
    }
  return { std::move (r.value), {} };
}

inline Parser<char>
ch (char c)
{
  return labeled (parser (
                      [c] (ParsecInput &in) -> ExpectedResult<char>
                        {
                          if (!in.eof () && in.peek () == c)
                            return in.consume ();
                          return fail_expected<char> (in, std::string (1, c));
                        }),
                  std::string (1, c));
}

inline Parser<char>
satisfy (std::function<bool (char)> pred, std::string label)
{
  return labeled (parser (
                      [pred = std::move (pred),
                       label] (ParsecInput &in) -> ExpectedResult<char>
                        {
                          if (!in.eof () && pred (in.peek ()))
                            return in.consume ();
                          return fail_expected<char> (in, label);
                        }),
                  std::move (label));
}

enum class TaskPolicy
{
  StopOnError,
  ContinueOnError
};
/**
 * @brief Shared mutable state for task-pipeline execution.
 */
struct TaskState
{
  std::unordered_map<std::string, Result<std::string, std::string>> results{};
  bool suspended{ false };
};
/**
 * @brief Pipeline task unit, either internal callable or external command
 * adapter.
 */
struct Task
{
  std::string name{};
  std::function<Result<std::string, std::string> (TaskState &)> run_fn{};
  Result<std::string, std::string>
  run (TaskState &state) const
  {
    return run_fn (state);
  }
};
/**
 * @brief Sequence of tasks composed by operator|.
 */
struct TaskChain
{
  std::vector<Task> tasks{};
  TaskPolicy policy{ TaskPolicy::StopOnError };
};
inline TaskChain
operator| (Task lhs, Task rhs)
{
  return TaskChain{ { std::move (lhs), std::move (rhs) },
                    TaskPolicy::StopOnError };
}
inline TaskChain
operator| (TaskChain lhs, Task rhs)
{
  lhs.tasks.push_back (std::move (rhs));
  return lhs;
}
template <typename... Args>
TaskState &
run (TaskState &state, const TaskChain &chain, Args &&...)
{
  for (const auto &task : chain.tasks)
    {
      auto result = task.run (state);
      state.results.insert_or_assign (task.name, result);
      if (result.is_err () && chain.policy == TaskPolicy::StopOnError)
        break;
      if (state.suspended)
        break;
    }
  return state;
}
inline void
suspend (TaskState &state)
{
  state.suspended = true;
}
template <typename EventFn>
void
upon (TaskState &state, EventFn &&event, Task task)
{
  if (event ())
    state.results.insert_or_assign (task.name, task.run (state));
}

/**
 * @brief Parser stage metadata passed to semantic hooks.
 */
struct ParserStage
{
  std::size_t begin{};
  std::size_t end{};
  std::string_view span{};
};

/**
 * @brief Runs a parser and invokes semantic action with matched span.
 *
 * @tparam T Parser output type.
 * @tparam ActionFn Action callable type.
 * @param p Parser to execute.
 * @param input Parse input stream.
 * @param semantics Map of production id to matched content.
 * @param action Semantic action callback.
 * @return Optional action result; empty when parse fails.
 */
template <typename T, typename ActionFn>
auto
parse_with_action (
    const Parser<T> &p, ParsecInput &input,
    const std::unordered_map<std::string, std::string> &semantics,
    ActionFn &&action)
    -> std::optional<decltype (action (semantics, ParserStage{}))>
{
  std::size_t begin = input.pos;
  auto r = p (input);
  if (!r)
    return std::nullopt;
  ParserStage stage{ begin, input.pos, input.get_span (begin) };
  return action (semantics, stage);
}

/**
 * @brief Production registration entry for parser table-pass semantics.
 *
 * @tparam Id Compile-time production identifier.
 * @tparam Fn Handler callable.
 */
template <FixedString Id, typename Fn> struct ProductionHandler
{
  Fn fn;
};

/**
 * @brief Registers a production handler keyed by compile-time string ID.
 *
 * @tparam Id Compile-time production identifier.
 * @tparam Fn Handler callable type.
 * @param fn Production handler.
 * @return ProductionHandler object.
 */
template <FixedString Id, typename Fn>
auto
production (Fn &&fn)
{
  return ProductionHandler<Id, std::decay_t<Fn>>{ std::forward<Fn> (fn) };
}

// ============================================================
//  PEG: definitions, rules, channels, matching, combinators
// ============================================================
//
// This section is a purely additive extension: it layers a PEG
// (Parsing Expression Grammar) subsystem on top of the existing
// pattern-matching (`dsl::pattern`) and parser-combinator
// (`dsl::Parser` / `ParsecInput`) machinery above. No existing type,
// function, or layout is modified.

struct PEGDefinition;
struct PEGRule;
struct PEGMatch;
struct PEGParseResult;
struct PEGMatcher;

/**
 * @brief A named logical stream that PEG matches are routed into.
 *
 * Channels suppress or categorize matches without changing the grammar:
 * the built-in @IGNORE channel is used for whitespace/comments, while
 * user-defined channels (created with dsl::new_peg_channel) group matches
 * by category and enable filtering in the PEG matcher.
 */
struct PEGChannel
{
  std::string name{ "@DEFAULT" };

  constexpr bool operator== (const PEGChannel &) const = default;

  /// @return true if this is the built-in @IGNORE channel.
  bool
  is_ignore () const noexcept
  {
    return name == "@IGNORE";
  }
};

/// Built-in channel for ignorable input (whitespace, comments, ...).
inline const PEGChannel PEGIgnoreChannel{ "@IGNORE" };

/// Built-in channel for ordinary (semantic) input.
inline const PEGChannel PEGDefaultChannel{ "@DEFAULT" };

/**
 * @brief Creates a custom PEG channel.
 *
 * Custom channel names must begin with '@'.
 *
 * @param name Channel name, e.g. "@COMMENTS".
 * @throws std::invalid_argument if the name is empty or lacks the '@'
 * prefix.
 */
inline PEGChannel
new_peg_channel (std::string_view name)
{
  if (name.empty () || name.front () != '@')
    throw std::invalid_argument (
        "dsl::new_peg_channel: channel names must begin with '@'");
  return PEGChannel{ std::string (name) };
}

/**
 * @brief Match record handed to PEG semantic actions.
 *
 * `value` is a view into the parsed source text and is only valid for the
 * duration of the parse that produced it.
 */
struct PEGMatch
{
  std::string_view value{};   ///< matched text
  std::size_t begin{ 0 };     ///< start offset in source
  std::size_t end{ 0 };       ///< one-past-end offset in source
  PEGRule *rule{ nullptr };   ///< rule that produced this match
  PEGChannel channel{};       ///< resolved channel of the rule
  void *user_data{ nullptr }; ///< optional extension point

  std::size_t line{ 1 };   ///< 1-based line of `begin`
  std::size_t column{ 1 }; ///< 1-based column of `begin`
  bool ignored{ false };   ///< true if routed to @IGNORE

  /// @return length of the matched text (end - begin).
  std::size_t
  length () const noexcept
  {
    return end - begin;
  }
};

/// Signature of a PEG semantic action.
using PEGSemanticAction = std::function<void (PEGMatch &)>;

namespace peg_detail
{

/// Runtime-compiled matcher for the dsl::pattern regex subset:
/// literals, '.', [class] (with ranges and ^ negation), and */+/?/?!
/// quantifiers. Matching is an unanchored greedy prefix match.
struct CompiledPattern
{
  struct Atom
  {
    bool any{ false };      ///< '.' wildcard
    bool is_class{ false }; ///< [...]
    bool negate{ false };   ///< [^...]
    char ch{ 0 };           ///< literal character
    std::string cls{};      ///< class body, e.g. "a-z0-9"
    char quant{ 0 };        ///< 0, '*', '+', '?', '!'
  };

  std::vector<Atom> atoms{};
  bool valid{ true };
  std::string error{};

  static bool
  class_test (std::string_view cls, bool negate, char c)
  {
    bool hit = false;
    for (std::size_t i = 0; i < cls.size ();)
      {
        if (i + 2 < cls.size () && cls[i + 1] == '-')
          {
            if (c >= cls[i] && c <= cls[i + 2])
              hit = true;
            i += 3;
          }
        else
          {
            if (cls[i] == c)
              hit = true;
            ++i;
          }
      }
    return negate ? !hit : hit;
  }

  static bool
  atom_test (const Atom &a, char c)
  {
    if (a.any)
      return true;
    if (a.is_class)
      return class_test (a.cls, a.negate, c);
    return a.ch == c;
  }

  static CompiledPattern
  compile (std::string_view pat)
  {
    CompiledPattern out;
    std::size_t i = 0;
    while (i < pat.size ())
      {
        // '^'/'$' anchors are accepted and ignored: PEG matching is
        // implicitly anchored at the current position.
        if (pat[i] == '^' || pat[i] == '$')
          {
            ++i;
            continue;
          }
        Atom a;
        if (pat[i] == '.')
          {
            a.any = true;
            ++i;
          }
        else if (pat[i] == '[')
          {
            auto close = pat.find (']', i + 1);
            if (close == std::string_view::npos)
              {
                out.valid = false;
                out.error = "unterminated character class";
                return out;
              }
            a.is_class = true;
            std::string body{ pat.substr (i + 1, close - i - 1) };
            if (!body.empty () && body.front () == '^')
              {
                a.negate = true;
                body.erase (body.begin ());
              }
            a.cls = std::move (body);
            i = close + 1;
          }
        else
          {
            a.ch = pat[i];
            ++i;
          }
        if (i < pat.size ()
            && (pat[i] == '*' || pat[i] == '+' || pat[i] == '?'
                || pat[i] == '!'))
          a.quant = pat[i++];
        out.atoms.push_back (std::move (a));
      }
    return out;
  }

  /// Greedy prefix match starting at `start`; returns match end offset.
  std::optional<std::size_t>
  match_at (std::string_view text, std::size_t start) const
  {
    if (!valid)
      return std::nullopt;
    std::size_t pos = start;
    for (const auto &a : atoms)
      {
        auto avail = [&] { return pos < text.size (); };
        switch (a.quant)
          {
          case '*':
            while (avail () && atom_test (a, text[pos]))
              ++pos;
            break;
          case '+':
            {
              std::size_t n = 0;
              while (avail () && atom_test (a, text[pos]))
                {
                  ++pos;
                  ++n;
                }
              if (n == 0)
                return std::nullopt;
              break;
            }
          case '?':
            if (avail () && atom_test (a, text[pos]))
              ++pos;
            break;
          case '!':
            // Must-fail atom: zero-width negative lookahead.
            if (avail () && atom_test (a, text[pos]))
              return std::nullopt;
            break;
          default:
            if (!avail () || !atom_test (a, text[pos]))
              return std::nullopt;
            ++pos;
            break;
          }
      }
    return pos;
  }
};

inline void
line_col_at (std::string_view text, std::size_t pos, std::size_t &line,
             std::size_t &col)
{
  line = 1;
  col = 1;
  for (std::size_t i = 0; i < pos && i < text.size (); ++i)
    {
      if (text[i] == '\n')
        {
          ++line;
          col = 1;
        }
      else
        ++col;
    }
}

/// A lightweight match-arm consumed by PEGMatcher::operator<<.
struct PEGArm
{
  PEGRule *rule{ nullptr }; ///< nullptr => wildcard
  PEGSemanticAction action{};
  bool is_wildcard{ false };
  bool is_channel{ false }; ///< match any rule on `channel`
  PEGChannel channel{};
};

} // namespace peg_detail

/**
 * @brief A single PEG rule: a compiled pattern plus mutable behavior.
 *
 * Rules are created via PEGDefinition::add_rule<"...">() and remain
 * mutable afterwards: the semantic action, channel, and the guarded
 * (must_fail / if_succeed) behavior may be adjusted at any time.
 *
 * The rule is invocable with a callback to build a matcher arm:
 *   matcher << rule([](dsl::PEGMatch& m){ ... });
 */
struct PEGRule
{
  std::string pattern_text{};
  peg_detail::CompiledPattern compiled{};
  PEGSemanticAction semantic_action{};
  PEGChannel channel{ "@DEFAULT" };
  bool must_fail{ false };        ///< succeed only when the pattern fails
  bool fire_on_neg{ false };      ///< run the action even on negated success
  PEGRule *if_succeed{ nullptr }; ///< rule to attempt when pattern matches
  std::size_t order{ 0 };         ///< declaration order (PEG precedence)

  /// Attempts this rule at `pos`. Returns the match end offset, or
  /// std::nullopt on failure. For must_fail rules, success consumes one
  /// character so tokenizing parses always make progress.
  std::optional<std::size_t>
  try_match (std::string_view text, std::size_t pos) const
  {
    if (must_fail)
      {
        if (compiled.match_at (text, pos))
          return std::nullopt;
        return pos < text.size () ? std::optional<std::size_t> (pos + 1)
                                  : std::nullopt;
      }
    return compiled.match_at (text, pos);
  }

  /// Builds a match-arm binding this rule to a callback.
  template <typename Fn>
  peg_detail::PEGArm
  operator() (Fn &&fn) const
  {
    peg_detail::PEGArm arm;
    arm.rule = const_cast<PEGRule *> (this);
    arm.action = std::forward<Fn> (fn);
    return arm;
  }
};

/**
 * @brief Diagnostics produced by PEGDefinition::parse().
 */
struct PEGParseResult
{
  bool success{ true };
  std::size_t offset{ 0 };
  std::size_t line{ 1 };
  std::size_t column{ 1 };
  std::string message{};

  bool
  ok () const noexcept
  {
    return success;
  }
  bool
  failed () const noexcept
  {
    return !success;
  }
  std::size_t
  error_offset () const noexcept
  {
    return offset;
  }
  std::size_t
  error_line () const noexcept
  {
    return line;
  }
  std::size_t
  error_column () const noexcept
  {
    return column;
  }
  /// @return human-readable failure description (empty on success).
  std::string_view
  error_message () const noexcept
  {
    return message;
  }
};

/**
 * @brief A PEG grammar: an ordered set of rules plus channels and
 * optional inheritance metadata.
 *
 * Create a root grammar with dsl::create_peg_definition(), or extend an
 * existing one with dsl::derive_peg_definition(parent). Derived grammars
 * see parent rules first (parent rules precede child rules at any
 * decision point), and may add new rules or shadow parent behavior
 * without mutating the parent.
 */
struct PEGDefinition
{
  const PEGDefinition *parent{ nullptr };

  /// Adds a rule from a compile-time pattern string, with an optional
  /// semantic action. Returns a reference to the stored rule; the
  /// reference stays valid as long as rules are only appended (and this
  /// definition is alive).
  template <FixedString S, typename Fn>
  PEGRule &
  add_rule (Fn &&action)
  {
    return emplace_rule (S.view (),
                         PEGSemanticAction (std::forward<Fn> (action)));
  }

  template <FixedString S>
  PEGRule &
  add_rule ()
  {
    return emplace_rule (S.view (), PEGSemanticAction{});
  }

  /// @return all rules visible at this level: parent rules first, then
  /// local rules, preserving PEG ordered-choice precedence.
  std::vector<const PEGRule *>
  rules () const
  {
    std::vector<const PEGRule *> out;
    if (parent)
      out = parent->rules ();
    for (const auto &r : local_rules_)
      out.push_back (&r);
    return out;
  }

  /**
   * @brief Parses `text` token by token using ordered choice over all
   * visible rules, invoking semantic actions as matches occur.
   *
   * Matches routed to @IGNORE are recognized and skipped silently.
   * Parsing succeeds when the whole input is consumed.
   */
  PEGParseResult
  parse (std::string_view text) const
  {
    PEGParseResult result;
    auto all = rules ();
    std::size_t pos = 0;
    while (pos < text.size ())
      {
        bool matched = false;
        for (const PEGRule *r : all)
          {
            auto end = r->try_match (text, pos);
            if (!end)
              continue;
            const bool negated = r->must_fail;
            if (!negated && *end == pos)
              {
                // Zero-width positive match would loop forever.
                result.success = false;
                result.offset = pos;
                peg_detail::line_col_at (text, pos, result.line,
                                         result.column);
                result.message
                    = "PEG rule matched empty input; refusing to loop";
                return result;
              }
            matched = true;
            if (!negated || r->fire_on_neg)
              {
                PEGMatch m;
                m.value = text.substr (pos, *end - pos);
                m.begin = pos;
                m.end = *end;
                m.rule = const_cast<PEGRule *> (r);
                m.channel = r->channel;
                m.ignored = r->channel.is_ignore ();
                peg_detail::line_col_at (text, pos, m.line, m.column);
                if (r->semantic_action)
                  r->semantic_action (m);
              }
            if (r->if_succeed)
              {
                if (auto e2 = r->if_succeed->try_match (text, pos))
                  {
                    PEGMatch m;
                    m.value = text.substr (pos, *e2 - pos);
                    m.begin = pos;
                    m.end = *e2;
                    m.rule = r->if_succeed;
                    m.channel = r->if_succeed->channel;
                    m.ignored = r->if_succeed->channel.is_ignore ();
                    peg_detail::line_col_at (text, pos, m.line, m.column);
                    if (r->if_succeed->semantic_action)
                      r->if_succeed->semantic_action (m);
                  }
              }
            pos = *end;
            break; // ordered choice: first success wins
          }
        if (!matched)
          {
            result.success = false;
            result.offset = pos;
            peg_detail::line_col_at (text, pos, result.line, result.column);
            result.message
                = "no PEG rule matched at offset " + std::to_string (pos);
            return result;
          }
      }
    result.offset = pos;
    return result;
  }

private:
  PEGRule &
  emplace_rule (std::string_view pat, PEGSemanticAction action)
  {
    PEGRule r;
    r.pattern_text = std::string (pat);
    r.compiled = peg_detail::CompiledPattern::compile (pat);
    if (!r.compiled.valid)
      throw std::invalid_argument ("dsl::PEGDefinition::add_rule: "
                                   + r.compiled.error + " in pattern '"
                                   + r.pattern_text + "'");
    r.semantic_action = std::move (action);
    r.order = next_order_++;
    local_rules_.push_back (std::move (r));
    return local_rules_.back ();
  }

  std::vector<PEGRule> local_rules_{};
  std::size_t next_order_{ 0 };
};

/// Creates a root PEG definition (parent == nullptr).
inline PEGDefinition
create_peg_definition ()
{
  return PEGDefinition{};
}

/// Derives a PEG definition from `parent`; parent rules stay visible.
inline PEGDefinition
derive_peg_definition (const PEGDefinition &parent)
{
  PEGDefinition d;
  d.parent = &parent;
  return d;
}

/**
 * @brief Fluent, stream-style PEG pattern matcher.
 *
 * Created with dsl::peg_new_matcher(peg, text). Arms are consumed with
 * operator<<; the first arm whose rule matches at the current position
 * wins (PEG ordered choice). The wildcard arm fires when no preceding
 * arm matches, consuming one character by default.
 *
 * Channel filters (only/include/exclude) restrict which rules the rule
 * arms will consider; ignored-channel matches are skipped automatically
 * before any arm is consulted.
 *
 *   auto matcher = dsl::peg_new_matcher(peg, text);
 *   while (!matcher.is_spent())
 *       matcher << ident(cb) << number(cb) << matcher.wildcard(cb);
 *   matcher.close();
 */
struct PEGMatcher
{
  const PEGDefinition *def{ nullptr };
  std::string_view text{};
  std::size_t pos{ 0 };

  bool
  is_spent () const noexcept
  {
    return pos >= text.size ();
  }
  std::size_t
  position () const noexcept
  {
    return pos;
  }
  /// No-op for API symmetry; releases nothing (nothing is held).
  void
  close () noexcept
  {
  }

  /// Restricts matching to a single channel.
  PEGMatcher &
  only (std::string_view channel)
  {
    mode_ = FilterMode::Only;
    channels_.clear ();
    channels_.push_back (std::string (channel));
    return *this;
  }
  /// Adds a channel to the accepted set.
  PEGMatcher &
  include (std::string_view channel)
  {
    if (mode_ == FilterMode::Exclude)
      mode_ = FilterMode::Only;
    channels_.push_back (std::string (channel));
    return *this;
  }
  /// Rejects rules on the given channel.
  PEGMatcher &
  exclude (std::string_view channel)
  {
    if (mode_ != FilterMode::Exclude)
      {
        mode_ = FilterMode::Exclude;
        channels_.clear ();
      }
    channels_.push_back (std::string (channel));
    return *this;
  }
  bool
  channel_allowed (std::string_view name) const
  {
    if (mode_ == FilterMode::All)
      return true;
    bool found = std::find (channels_.begin (), channels_.end (), name)
                 != channels_.end ();
    return mode_ == FilterMode::Only ? found : !found;
  }

  /// Wildcard arm: fires when no rule arm matches at the position.
  template <typename Fn>
  peg_detail::PEGArm
  wildcard (Fn &&fn)
  {
    peg_detail::PEGArm arm;
    arm.is_wildcard = true;
    arm.action = std::forward<Fn> (fn);
    return arm;
  }

  /// Enqueues one match arm. Arms accumulate across chained << calls
  /// until one of them fires at the current position; the first arm
  /// whose rule matches wins (ordered choice). @IGNORE matches are
  /// skipped automatically before arms are consulted.
  PEGMatcher &
  operator<< (const peg_detail::PEGArm &arm)
  {
    arms_.push_back (arm);
    step ();
    return *this;
  }

private:
  /// Tries the accumulated arms once at the current position.
  void
  step ()
  {
    if (arms_.empty () || is_spent ())
      return;
    skip_ignored ();
    if (is_spent ())
      {
        arms_.clear ();
        return;
      }
    // Non-wildcard arms in order: first match wins.
    for (std::size_t i = 0; i < arms_.size (); ++i)
      {
        const auto &arm = arms_[i];
        if (arm.is_wildcard)
          continue;
        if (arm.is_channel)
          {
            for (const PEGRule *r : def->rules ())
              {
                if (r->channel.name != arm.channel.name)
                  continue;
                if (auto end = r->try_match (text, pos))
                  {
                    fire (arm.action, r, pos, *end);
                    arms_.clear ();
                    return;
                  }
              }
            continue;
          }
        if (!arm.rule || !channel_allowed (arm.rule->channel.name))
          continue;
        if (auto end = arm.rule->try_match (text, pos))
          {
            fire (arm.action, arm.rule, pos, *end);
            arms_.clear ();
            return;
          }
      }
    // No rule arm matched: fire the first wildcard arm, if any.
    for (std::size_t i = 0; i < arms_.size (); ++i)
      {
        if (!arms_[i].is_wildcard)
          continue;
        PEGMatch m;
        m.value = text.substr (pos, 1);
        m.begin = pos;
        m.end = pos + 1;
        m.rule = nullptr;
        peg_detail::line_col_at (text, pos, m.line, m.column);
        if (arms_[i].action)
          arms_[i].action (m);
        ++pos; // wildcard consumes one character
        arms_.clear ();
        return;
      }
    // Nothing fired yet: keep the accumulated arms; the next << may
    // provide one that matches at this position.
  }

  void
  skip_ignored ()
  {
    bool progressed = true;
    while (progressed && !is_spent ())
      {
        progressed = false;
        for (const PEGRule *r : def->rules ())
          {
            if (!r->channel.is_ignore ())
              continue;
            if (auto end = r->try_match (text, pos))
              {
                if (*end == pos)
                  continue;
                pos = *end;
                progressed = true;
                break;
              }
          }
      }
  }

  void
  fire (const PEGSemanticAction &action, const PEGRule *rule,
        std::size_t begin, std::size_t end)
  {
    PEGMatch m;
    m.value = text.substr (begin, end - begin);
    m.begin = begin;
    m.end = end;
    m.rule = const_cast<PEGRule *> (rule);
    m.channel = rule->channel;
    m.ignored = rule->channel.is_ignore ();
    peg_detail::line_col_at (text, begin, m.line, m.column);
    pos = end;
    if (action)
      action (m);
    else if (rule->semantic_action)
      rule->semantic_action (m);
  }

  enum class FilterMode
  {
    All,
    Only,
    Exclude
  };
  FilterMode mode_{ FilterMode::All };
  std::vector<std::string> channels_{};
  std::vector<peg_detail::PEGArm> arms_{};
  static constexpr std::size_t npos = static_cast<std::size_t> (-1);
};

/// Creates a fluent PEG matcher over `text` for the grammar `peg`.
inline PEGMatcher
peg_new_matcher (const PEGDefinition &peg, std::string_view text)
{
  PEGMatcher m;
  m.def = &peg;
  m.text = text;
  return m;
}

// ============================================================
//  PEG parser combinators
// ============================================================
//
// Thin, additive wrappers over the existing dsl::Parser machinery with
// strict PEG semantics: ordered choice (operator| already behaves
// ordered), repetition that never commits on partial input, and
// lookahead operators.

namespace peg_detail
{

/// Converts any dsl::Parser<T> into a Parser<PEGMatch> that reports the
/// consumed span. The output value is discarded; the span is kept.
template <typename T>
Parser<PEGMatch>
as_span_parser (const Parser<T> &p)
{
  return parser (
      [p] (ParsecInput &in) -> ExpectedResult<PEGMatch>
        {
          std::size_t begin = in.pos;
          auto r = p (in);
          if (!r)
            return ExpectedResult<PEGMatch>::failure (
                r.error.pos, r.error.kind, r.error.expected);
          PEGMatch m;
          m.begin = begin;
          m.end = in.pos;
          m.value = in.get_span (begin);
          return m;
        });
}

} // namespace peg_detail

/// PEG sequence: parse a, then b, then c... Spans concatenate.
template <typename A, typename B, typename... Rest>
auto
peg_seq (const Parser<A> &a, const Parser<B> &b, const Rest &...rest)
{
  auto ab = parser (
      [a, b] (ParsecInput &in) -> ExpectedResult<PEGMatch>
        {
          std::size_t begin = in.pos;
          auto ra = a (in);
          if (!ra)
            return ExpectedResult<PEGMatch>::failure (
                ra.error.pos, ra.error.kind, ra.error.expected);
          auto rb = b (in);
          if (!rb)
            {
              bool consumed = in.pos != begin;
              in.pos = begin;
              auto kind = rb.error.kind;
              if (consumed)
                kind = ParseFailureKind::Committed;
              return ExpectedResult<PEGMatch>::failure (rb.error.pos, kind,
                                                        rb.error.expected);
            }
          PEGMatch m;
          m.begin = begin;
          m.end = in.pos;
          m.value = in.get_span (begin);
          return m;
        });
  if constexpr (sizeof...(rest) == 0)
    return ab;
  else
    return peg_seq (ab, rest...);
}

/// PEG ordered choice: first successful alternative wins; later
/// alternatives are not tried at that decision point.
template <typename A, typename B, typename... Rest>
auto
peg_choice (const Parser<A> &a, const Parser<B> &b, const Rest &...rest)
{
  auto ab = try_parse (a) | try_parse (b);
  if constexpr (sizeof...(rest) == 0)
    return ab;
  else
    return peg_choice (ab, rest...);
}

/// PEG optional: a? (never fails, never commits).
template <typename T>
auto
peg_opt (const Parser<T> &p)
{
  return optional (try_parse (p));
}

/// PEG zero-or-more: a* (greedy; partial failures backtrack fully).
template <typename T>
auto
peg_many (const Parser<T> &p)
{
  return *try_parse (p);
}

/// PEG one-or-more: a+ (greedy; fails if the first iteration fails).
template <typename T>
auto
peg_many1 (const Parser<T> &p)
{
  return p & *try_parse (p);
}

/// PEG positive lookahead: &a — succeeds if a matches, consumes nothing.
template <typename T>
auto
peg_and (const Parser<T> &p)
{
  return parser (
      [p] (ParsecInput &in) -> ExpectedResult<bool>
        {
          auto save = in.pos;
          auto r = p (in);
          in.pos = save;
          if (!r)
            return ExpectedResult<bool>::failure (
                r.error.pos, ParseFailureKind::Soft, r.error.expected);
          return true;
        });
}

/// PEG negative lookahead: !a — succeeds if a fails, consumes nothing.
template <typename T>
auto
peg_not (const Parser<T> &p)
{
  return parser (
      [p] (ParsecInput &in) -> ExpectedResult<bool>
        {
          auto save = in.pos;
          auto r = p (in);
          in.pos = save;
          if (r)
            return fail_expected<bool> (in, "negative lookahead");
          return true;
        });
}

/// Adapts a PEGRule into a Parser<PEGMatch> honoring must_fail.
inline Parser<PEGMatch>
peg_rule (const PEGRule &rule)
{
  return parser (
      [&rule] (ParsecInput &in) -> ExpectedResult<PEGMatch>
        {
          std::size_t begin = in.pos;
          auto end = rule.try_match (in.source, begin);
          if (!end)
            return fail_expected<PEGMatch> (in, rule.pattern_text);
          in.pos = *end;
          PEGMatch m;
          m.begin = begin;
          m.end = *end;
          m.value = in.source.substr (begin, *end - begin);
          m.rule = const_cast<PEGRule *> (&rule);
          m.channel = rule.channel;
          m.ignored = rule.channel.is_ignore ();
          peg_detail::line_col_at (in.source, begin, m.line, m.column);
          return m;
        });
}

/// Assigns a channel to a parser's PEGMatch result.
template <typename T>
auto
peg_channel (PEGChannel channel, const Parser<T> &p)
{
  return parser (
      [channel = std::move (channel),
       p] (ParsecInput &in) -> ExpectedResult<PEGMatch>
        {
          std::size_t begin = in.pos;
          auto r = p (in);
          if (!r)
            return ExpectedResult<PEGMatch>::failure (
                r.error.pos, r.error.kind, r.error.expected);
          PEGMatch m;
          m.begin = begin;
          m.end = in.pos;
          m.value = in.get_span (begin);
          m.channel = channel;
          m.ignored = channel.is_ignore ();
          peg_detail::line_col_at (in.source, begin, m.line, m.column);
          return m;
        });
}

/// Overload accepting the channel name directly (must begin with '@').
template <typename T>
auto
peg_channel (std::string_view name, const Parser<T> &p)
{
  return peg_channel (new_peg_channel (name), p);
}

// ============================================================
//  S-expressions and equality saturation
// ============================================================

struct SExpressions
{
  template <class Derived> struct Mixin
  {
  };
};
struct EqualitySaturation
{
  template <class Derived> struct Mixin
  {
  };
};
struct Serialization
{
  template <class Derived> struct Mixin
  {
  };
};
struct AbstractIO
{
  template <class Derived> struct Mixin
  {
  };
};
struct Visitors
{
  template <class Derived> struct Mixin
  {
  };
};
struct StaticRegularExpressions
{
  template <class Derived> struct Mixin
  {
  };
};
struct Preprocessing
{
  template <class Derived> struct Mixin
  {
  };
};
struct ContextFreeGrammar
{
  template <class Derived> struct Mixin
  {
  };
};

/// Atoms and lists form the interchange language for rules and grammars.
/// Quoted atoms are data, even when their text begins with '?'.
struct SExpr
{
  bool is_atom = true;
  std::string text;
  std::vector<SExpr> items;
  bool quoted = false;
  static SExpr
  atom (std::string text, bool quoted = false)
  {
    if (text.empty ())
      quoted = true;
    for (unsigned char c : text)
      quoted |= c <= ' ' || c == '(' || c == ')' || c == '"' || c == ';'
                || c == '\\';
    return { true, std::move (text), {}, quoted };
  }
  static SExpr
  list (std::vector<SExpr> items)
  {
    return { false, {}, std::move (items), false };
  }
  bool operator== (const SExpr &) const = default;
  std::string
  dump () const
  {
    if (!is_atom)
      {
        std::string out = "(";
        for (std::size_t i = 0; i < items.size (); ++i)
          {
            if (i)
              out += ' ';
            out += items[i].dump ();
          }
        return out + ')';
      }
    bool quote = quoted || text.empty ();
    for (unsigned char c : text)
      quote |= c <= ' ' || c == '(' || c == ')' || c == '"' || c == ';'
               || c == '\\';
    if (!quote)
      return text;
    std::string out = "\"";
    for (char c : text)
      {
        switch (c)
          {
          case '\n':
            out += "\\n";
            break;
          case '\r':
            out += "\\r";
            break;
          case '\t':
            out += "\\t";
            break;
          case '"':
            out += "\\\"";
            break;
          case '\\':
            out += "\\\\";
            break;
          default:
            out += c;
          }
      }
    return out + '"';
  }
};
namespace sexpr_detail
{
struct Reader
{
  std::string_view source;
  std::size_t pos = 0;
  void
  skip ()
  {
    while (pos < source.size ())
      {
        if (static_cast<unsigned char> (source[pos]) <= ' ')
          ++pos;
        else if (source[pos] == ';')
          {
            while (pos < source.size () && source[pos] != '\n')
              ++pos;
          }
        else
          break;
      }
  }
  [[noreturn]] void
  error (std::string_view message) const
  {
    throw std::invalid_argument ("S-expression at " + std::to_string (pos)
                                 + ": " + std::string (message));
  }
  SExpr
  read (std::size_t depth = 0)
  {
    if (depth > 512)
      error ("nesting limit exceeded");
    skip ();
    if (pos == source.size ())
      error ("expected expression");
    if (source[pos] == ')')
      error ("unexpected ')'");
    if (source[pos] == '(')
      {
        ++pos;
        std::vector<SExpr> items;
        for (;;)
          {
            skip ();
            if (pos == source.size ())
              error ("unterminated list");
            if (source[pos] == ')')
              {
                ++pos;
                return SExpr::list (std::move (items));
              }
            items.push_back (read (depth + 1));
          }
      }
    if (source[pos] == '"')
      {
        ++pos;
        std::string text;
        while (pos < source.size ())
          {
            char c = source[pos++];
            if (c == '"')
              return SExpr::atom (std::move (text), true);
            if (c == '\\')
              {
                if (pos == source.size ())
                  error ("unfinished escape");
                c = source[pos++];
                switch (c)
                  {
                  case 'n':
                    c = '\n';
                    break;
                  case 'r':
                    c = '\r';
                    break;
                  case 't':
                    c = '\t';
                    break;
                  case '\\':
                  case '"':
                    break;
                  default:
                    error ("unknown escape");
                  }
              }
            text += c;
          }
        error ("unterminated quoted atom");
      }
    auto begin = pos;
    while (pos < source.size ()
           && static_cast<unsigned char> (source[pos]) > ' '
           && source[pos] != '(' && source[pos] != ')' && source[pos] != ';')
      ++pos;
    return SExpr::atom (std::string (source.substr (begin, pos - begin)));
  }
};
}
inline std::vector<SExpr>
parse_sexpressions (std::string_view text)
{
  sexpr_detail::Reader reader{ text };
  std::vector<SExpr> out;
  reader.skip ();
  while (reader.pos < text.size ())
    {
      out.push_back (reader.read ());
      reader.skip ();
    }
  return out;
}
inline SExpr
parse_sexpr (std::string_view text)
{
  auto expressions = parse_sexpressions (text);
  if (expressions.size () != 1)
    throw std::invalid_argument ("expected exactly one S-expression");
  return std::move (expressions.front ());
}
inline SExpr
ast_to_sexpr (const ASTNode &node)
{
  std::vector<SExpr> items{ SExpr::atom (std::string (node.tag ())) };
  if (node.is_leaf ())
    items.push_back (SExpr::atom (node.value ()));
  else
    for (const auto &child : node.children ())
      items.push_back (ast_to_sexpr (child));
  return SExpr::list (std::move (items));
}
inline ASTNode
sexpr_to_ast (const SExpr &expression)
{
  if (expression.is_atom)
    return ASTNode ("atom", expression.text);
  if (expression.items.empty () || !expression.items[0].is_atom)
    throw std::invalid_argument ("AST S-expression requires an atom head");
  if (expression.items.size () == 2 && expression.items[1].is_atom)
    return ASTNode (expression.items[0].text, expression.items[1].text);
  std::vector<ASTNode> children;
  for (std::size_t i = 1; i < expression.items.size (); ++i)
    children.push_back (sexpr_to_ast (expression.items[i]));
  return ASTNode (expression.items[0].text, std::move (children));
}

using EClassId = std::size_t;
/// Versioned, bounded S-expression bytecode. Lengths are little-endian u32.
inline std::vector<std::uint8_t>
encode_sexpr (const SExpr &term)
{
  std::vector<std::uint8_t> out{ 'M', 'S', 'X', 1 };
  std::function<void (const SExpr &, unsigned)> put
      = [&] (const SExpr &e, unsigned depth)
    {
      if (depth > 512)
        throw std::invalid_argument ("S-expression nesting limit exceeded");
      auto n = e.is_atom ? e.text.size () : e.items.size ();
      if (n > 0xffffffffu)
        throw std::invalid_argument ("S-expression too large");
      out.push_back (e.is_atom ? (e.quoted ? 1 : 0) : 2);
      for (unsigned i = 0; i < 4; ++i)
        out.push_back (static_cast<std::uint8_t> (n >> (8 * i)));
      if (e.is_atom)
        out.insert (out.end (), e.text.begin (), e.text.end ());
      else
        for (auto &child : e.items)
          put (child, depth + 1);
    };
  put (term, 0);
  return out;
}
inline SExpr
decode_sexpr (const std::vector<std::uint8_t> &bytes)
{
  if (bytes.size () < 4 || bytes[0] != 'M' || bytes[1] != 'S'
      || bytes[2] != 'X' || bytes[3] != 1)
    throw std::invalid_argument ("invalid S-expression bytecode header");
  std::size_t pos = 4;
  std::function<SExpr (unsigned)> get = [&] (unsigned depth) -> SExpr
    {
      if (depth > 512 || bytes.size () - pos < 5)
        throw std::invalid_argument (
            "truncated or deeply nested S-expression bytecode");
      auto tag = bytes[pos++];
      std::uint32_t n = 0;
      for (unsigned i = 0; i < 4; ++i)
        n |= std::uint32_t (bytes[pos++]) << (8 * i);
      if (tag > 2 || n > bytes.size () - pos)
        throw std::invalid_argument (
            "invalid S-expression bytecode length or tag");
      if (tag != 2)
        {
          std::string text (bytes.begin () + pos, bytes.begin () + pos + n);
          pos += n;
          return SExpr::atom (std::move (text), tag == 1);
        }
      if (n > (bytes.size () - pos) / 5)
        throw std::invalid_argument (
            "invalid S-expression bytecode list length");
      std::vector<SExpr> items;
      for (std::uint32_t i = 0; i < n; ++i)
        items.push_back (get (depth + 1));
      return SExpr::list (std::move (items));
    };
  auto result = get (0);
  if (pos != bytes.size ())
    throw std::invalid_argument ("trailing S-expression bytecode");
  return result;
}

using SExprBindings = std::unordered_map<std::string, SExpr>;
inline bool
match_sexpr (const SExpr &pattern, const SExpr &subject,
             SExprBindings &bindings)
{
  if (pattern.is_atom && !pattern.quoted && pattern.text.size () > 1
      && pattern.text[0] == '?')
    {
      auto [p, added] = bindings.emplace (pattern.text, subject);
      return added || p->second == subject;
    }
  if (pattern.is_atom || subject.is_atom)
    return pattern == subject;
  if (pattern.items.size () != subject.items.size ())
    return false;
  for (std::size_t i = 0; i < pattern.items.size (); ++i)
    if (!match_sexpr (pattern.items[i], subject.items[i], bindings))
      return false;
  return true;
}
inline SExpr
substitute_sexpr (const SExpr &term, const SExprBindings &bindings)
{
  if (term.is_atom)
    {
      auto p = bindings.find (term.text);
      return !term.quoted && p != bindings.end () ? p->second : term;
    }
  std::vector<SExpr> items;
  for (auto &child : term.items)
    items.push_back (substitute_sexpr (child, bindings));
  return SExpr::list (std::move (items));
}
using ESubstitution = std::unordered_map<std::string, EClassId>;
struct EMatch
{
  EClassId root;
  ESubstitution bindings;
};
struct ERewriteRule
{
  std::string name;
  SExpr lhs, rhs;
};
inline bool
is_pattern_variable (const SExpr &term)
{
  return term.is_atom && !term.quoted && term.text.size () > 1
         && term.text[0] == '?';
}
inline void
validate_eterm (const SExpr &term, std::unordered_set<std::string> &variables)
{
  if (is_pattern_variable (term))
    {
      variables.insert (term.text);
      return;
    }
  if (term.is_atom)
    return;
  if (term.items.empty () || !term.items[0].is_atom
      || is_pattern_variable (term.items[0]))
    throw std::invalid_argument (
        "e-graph term requires a literal operator head");
  for (std::size_t i = 1; i < term.items.size (); ++i)
    validate_eterm (term.items[i], variables);
}
/// Syntax: (rewrite name lhs rhs), or (= lhs rhs). Variables are ?name.
inline ERewriteRule
sexpr_rule (const SExpr &expression)
{
  if (expression.is_atom || expression.items.empty ()
      || !expression.items[0].is_atom)
    throw std::invalid_argument ("expected S-expression rewrite rule");
  const auto &items = expression.items;
  ERewriteRule rule;
  if (items[0].text == "rewrite" && items.size () == 4 && items[1].is_atom)
    rule = { items[1].text, items[2], items[3] };
  else if ((items[0].text == "=" || items[0].text == "=>")
           && items.size () == 3)
    rule = { items[0].text, items[1], items[2] };
  else
    throw std::invalid_argument (
        "rule syntax is (rewrite name lhs rhs) or (= lhs rhs)");
  std::unordered_set<std::string> left, right;
  validate_eterm (rule.lhs, left);
  validate_eterm (rule.rhs, right);
  for (const auto &variable : right)
    if (!left.contains (variable))
      throw std::invalid_argument ("unbound RHS variable " + variable);
  return rule;
}
inline ERewriteRule
sexpr_rule (std::string_view source)
{
  return sexpr_rule (parse_sexpr (source));
}
inline std::vector<ERewriteRule>
sexpr_rules (std::string_view source)
{
  std::vector<ERewriteRule> rules;
  for (const auto &expression : parse_sexpressions (source))
    rules.push_back (sexpr_rule (expression));
  return rules;
}
struct SaturationLimits
{
  std::size_t iterations = 30, nodes = 100000, matches = 100000;
};
enum class SaturationStop
{
  Saturated,
  IterationLimit,
  NodeLimit,
  MatchLimit
};
struct SaturationResult
{
  SaturationStop stop = SaturationStop::IterationLimit;
  std::size_t iterations = 0, applications = 0;
  bool
  saturated () const
  {
    return stop == SaturationStop::Saturated;
  }
};

/// Hash-consed e-nodes, union-find e-classes, and congruence rebuilding.
/// A rule inserts its RHS and merges it with the matched class; it never
/// deletes alternatives. extract() chooses a minimum-node finite
/// representative.
class EGraph
{
public:
  struct ENode
  {
    std::string op;
    bool atom = false, quoted = false;
    std::vector<EClassId> children;
  };

private:
  struct EClass
  {
    EClassId parent;
    std::vector<ENode> nodes;
  };
  struct NodeLimit
  {
  };
  std::vector<EClass> classes_;
  std::unordered_map<std::string, EClassId> hash_;
  bool dirty_ = false;
  std::size_t revision_ = 0,
              budget_ = std::numeric_limits<std::size_t>::max ();
  std::string
  key (ENode &node)
  {
    std::string out = std::string (node.atom ? "a" : "n")
                      + (node.quoted ? "q" : "u")
                      + std::to_string (node.op.size ()) + ":" + node.op;
    for (auto &child : node.children)
      {
        child = find (child);
        out += ":" + std::to_string (child);
      }
    return out;
  }
  EClassId
  insert (ENode node)
  {
    rebuild ();
    auto encoded = key (node);
    if (auto it = hash_.find (encoded); it != hash_.end ())
      return find (it->second);
    if (hash_.size () >= budget_)
      throw NodeLimit{};
    auto id = classes_.size ();
    classes_.push_back ({ id, { std::move (node) } });
    hash_[std::move (encoded)] = id;
    ++revision_;
    return id;
  }
  std::vector<ESubstitution>
  match_term (const SExpr &term, EClassId root, ESubstitution bindings,
              std::size_t limit)
  {
    root = find (root);
    if (is_pattern_variable (term))
      {
        auto it = bindings.find (term.text);
        if (it != bindings.end () && find (it->second) != root)
          return {};
        bindings[term.text] = root;
        return { std::move (bindings) };
      }
    std::vector<ESubstitution> out;
    for (const auto &node : classes_[root].nodes)
      {
        if (node.atom != term.is_atom)
          continue;
        const auto &head = term.is_atom ? term : term.items[0];
        if (node.op != head.text || node.quoted != head.quoted)
          continue;
        if (term.is_atom)
          {
            out.push_back (bindings);
          }
        else if (node.children.size () + 1 == term.items.size ())
          {
            std::vector<ESubstitution> partial{ bindings };
            for (std::size_t i = 0;
                 i < node.children.size () && !partial.empty (); ++i)
              {
                std::vector<ESubstitution> next;
                for (const auto &b : partial)
                  {
                    auto found = match_term (term.items[i + 1],
                                             node.children[i], b, limit);
                    for (auto &item : found)
                      {
                        next.push_back (std::move (item));
                        if (next.size () >= limit)
                          break;
                      }
                    if (next.size () >= limit)
                      break;
                  }
                partial = std::move (next);
              }
            for (auto &item : partial)
              {
                out.push_back (std::move (item));
                if (out.size () >= limit)
                  break;
              }
          }
        if (out.size () >= limit)
          break;
      }
    return out;
  }
  EClassId
  instantiate (const SExpr &term, const ESubstitution &bindings)
  {
    if (is_pattern_variable (term))
      return find (bindings.at (term.text));
    if (term.is_atom)
      return insert ({ term.text, true, term.quoted, {} });
    ENode node{ term.items[0].text, false, term.items[0].quoted, {} };
    for (std::size_t i = 1; i < term.items.size (); ++i)
      node.children.push_back (instantiate (term.items[i], bindings));
    return insert (std::move (node));
  }

public:
  EClassId
  find (EClassId id)
  {
    if (id >= classes_.size ())
      throw std::out_of_range ("invalid e-class ID");
    auto root = id;
    while (classes_[root].parent != root)
      root = classes_[root].parent;
    while (classes_[id].parent != id)
      {
        auto next = classes_[id].parent;
        classes_[id].parent = root;
        id = next;
      }
    return root;
  }
  bool
  unite (EClassId a, EClassId b)
  {
    a = find (a);
    b = find (b);
    if (a == b)
      return false;
    if (a > b)
      std::swap (a, b);
    classes_[b].parent = a;
    auto &target = classes_[a].nodes;
    for (auto &node : classes_[b].nodes)
      target.push_back (std::move (node));
    classes_[b].nodes.clear ();
    dirty_ = true;
    ++revision_;
    return true;
  }
  void
  rebuild ()
  {
    if (!dirty_)
      return;
    std::vector<std::pair<EClassId, ENode>> nodes;
    for (EClassId i = 0; i < classes_.size (); ++i)
      for (const auto &node : classes_[i].nodes)
        nodes.emplace_back (i, node);
    bool changed;
    do
      {
        changed = false;
        hash_.clear ();
        for (auto &[owner, node] : nodes)
          {
            auto encoded = key (node);
            if (auto it = hash_.find (encoded); it != hash_.end ())
              changed |= unite (owner, it->second);
            else
              hash_[std::move (encoded)] = find (owner);
          }
      }
    while (changed);
    for (auto &cls : classes_)
      cls.nodes.clear ();
    hash_.clear ();
    for (auto &[owner, node] : nodes)
      {
        auto encoded = key (node);
        if (hash_.contains (encoded))
          continue;
        auto root = find (owner);
        hash_[std::move (encoded)] = root;
        classes_[root].nodes.push_back (std::move (node));
      }
    dirty_ = false;
  }
  EClassId
  add (const SExpr &expression)
  {
    std::unordered_set<std::string> variables;
    validate_eterm (expression, variables);
    if (!variables.empty ())
      throw std::invalid_argument (
          "cannot add an unbound pattern to an e-graph");
    return instantiate (expression, {});
  }
  EClassId
  add (std::string_view expression)
  {
    return add (parse_sexpr (expression));
  }
  EClassId
  add (const ASTNode &tree)
  {
    return add (ast_to_sexpr (tree));
  }
  bool
  equivalent (EClassId a, EClassId b)
  {
    rebuild ();
    return find (a) == find (b);
  }
  template <class F>
  bool
  when_equal (EClassId a, EClassId b, F &&rewriter)
  {
    if (!equivalent (a, b))
      return false;
    std::invoke (std::forward<F> (rewriter), *this, find (a));
    return true;
  }
  std::size_t
  node_count ()
  {
    rebuild ();
    return hash_.size ();
  }
  std::size_t
  class_count ()
  {
    rebuild ();
    std::size_t count = 0;
    for (EClassId i = 0; i < classes_.size (); ++i)
      count += find (i) == i;
    return count;
  }
  std::vector<EMatch>
  matches (const SExpr &pattern, std::size_t limit = 100000)
  {
    std::unordered_set<std::string> variables;
    validate_eterm (pattern, variables);
    rebuild ();
    std::vector<EMatch> out;
    if (!limit)
      return out;
    for (EClassId i = 0; i < classes_.size (); ++i)
      if (find (i) == i)
        {
          for (auto &bindings :
               match_term (pattern, i, {}, limit - out.size ()))
            {
              out.push_back ({ i, std::move (bindings) });
              if (out.size () == limit)
                return out;
            }
        }
    return out;
  }
  SaturationResult
  saturate (const std::vector<ERewriteRule> &rules,
            SaturationLimits limits = {},
            std::function<void (const ERewriteRule &, const EMatch &)> on_match
            = {})
  {
    // Validate manually constructed rules as well as parsed rules.
    for (const auto &rule : rules)
      sexpr_rule (
          SExpr::list ({ SExpr::atom ("rewrite"), SExpr::atom (rule.name),
                         rule.lhs, rule.rhs }));
    auto old_budget = budget_;
    budget_ = limits.nodes;
    struct Restore
    {
      std::size_t &value;
      std::size_t old;
      ~Restore () { value = old; }
    } restore{ budget_, old_budget };
    SaturationResult report;
    if (node_count () > limits.nodes)
      {
        report.stop = SaturationStop::NodeLimit;
        return report;
      }
    for (std::size_t iteration = 0; iteration < limits.iterations; ++iteration)
      {
        rebuild ();
        auto before = revision_;
        ++report.iterations;
        for (const auto &rule : rules)
          {
            auto remaining = limits.matches - report.applications;
            auto found = matches (
                rule.lhs, remaining == std::numeric_limits<std::size_t>::max ()
                              ? remaining
                              : remaining + 1);
            for (const auto &match : found)
              {
                if (report.applications == limits.matches)
                  {
                    report.stop = SaturationStop::MatchLimit;
                    return report;
                  }
                try
                  {
                    auto rhs = instantiate (rule.rhs, match.bindings);
                    unite (match.root, rhs);
                  }
                catch (NodeLimit &)
                  {
                    report.stop = SaturationStop::NodeLimit;
                    rebuild ();
                    return report;
                  }
                ++report.applications;
                if (on_match)
                  on_match (rule, match);
              }
          }
        rebuild ();
        if (revision_ == before)
          {
            report.stop = SaturationStop::Saturated;
            return report;
          }
      }
    return report;
  }
  SExpr
  extract (EClassId id)
  {
    rebuild ();
    id = find (id);
    const auto infinity = std::numeric_limits<std::size_t>::max ();
    std::vector<std::size_t> costs (classes_.size (), infinity),
        choice (classes_.size (), infinity);
    bool changed;
    do
      {
        changed = false;
        for (EClassId i = 0; i < classes_.size (); ++i)
          if (find (i) == i)
            {
              for (std::size_t j = 0; j < classes_[i].nodes.size (); ++j)
                {
                  const auto &node = classes_[i].nodes[j];
                  std::size_t cost = 1;
                  for (auto child : node.children)
                    {
                      auto c = costs[find (child)];
                      if (c == infinity || c >= infinity - cost)
                        {
                          cost = infinity;
                          break;
                        }
                      cost += c;
                    }
                  if (cost < costs[i])
                    {
                      costs[i] = cost;
                      choice[i] = j;
                      changed = true;
                    }
                }
            }
      }
    while (changed);
    if (choice[id] == infinity)
      throw std::runtime_error ("e-class has no finite expression");
    std::function<SExpr (EClassId)> build = [&] (EClassId root)
      {
        root = find (root);
        const auto &node = classes_[root].nodes[choice[root]];
        if (node.atom)
          return SExpr::atom (node.op, node.quoted);
        std::vector<SExpr> items{ SExpr::atom (node.op, node.quoted) };
        for (auto child : node.children)
          items.push_back (build (child));
        return SExpr::list (std::move (items));
      };
    return build (id);
  }
  ASTNode
  extract_ast (EClassId id)
  {
    return sexpr_to_ast (extract (id));
  }
};

// ============================================================
//  User-defined serialization and I/O protocols
// ============================================================

/// Backends choose syntax, operations, return types and error handling.
/// These adapters borrow a backend; its lifetime must cover the adapter's use.
template <class B, class T, class Output>
concept SerializerBackend
    = requires (B &backend, const T &value, Output &output) {
        backend.serialize (value, output);
      };
template <class B, class T, class Input>
concept DeserializerBackend = requires (B &backend, Input &input) {
  backend.template deserialize<T> (input);
};
template <class Backend> struct Serializer
{
  Backend &backend;
  explicit Serializer (Backend &backend) : backend (backend) {}
  template <class T, class Output>
    requires SerializerBackend<Backend, T, Output>
  decltype (auto)
  serialize (const T &value, Output &output)
  {
    return backend.serialize (value, output);
  }
};
template <class Backend> struct Deserializer
{
  Backend &backend;
  explicit Deserializer (Backend &backend) : backend (backend) {}
  template <class T, class Input>
    requires DeserializerBackend<Backend, T, Input>
  decltype (auto)
  deserialize (Input &input)
  {
    return backend.template deserialize<T> (input);
  }
};
template <class B>
concept IOBackend = requires (B &backend, std::span<std::byte> out,
                              std::span<const std::byte> in) {
  { backend.read (out) } -> std::convertible_to<std::size_t>;
  { backend.write (in) } -> std::convertible_to<std::size_t>;
};
/// Byte protocol: read/write return transferred counts. Zero read is EOF;
/// short reads/writes are supported. seek/tell are optional backend
/// operations.
template <IOBackend Backend> struct IO
{
  Backend &backend;
  explicit IO (Backend &backend) : backend (backend) {}
  std::size_t
  read (std::span<std::byte> bytes)
  {
    auto n = static_cast<std::size_t> (backend.read (bytes));
    if (n > bytes.size ())
      throw std::runtime_error ("I/O backend returned an invalid read count");
    return n;
  }
  std::size_t
  write (std::span<const std::byte> bytes)
  {
    auto n = static_cast<std::size_t> (backend.write (bytes));
    if (n > bytes.size ())
      throw std::runtime_error ("I/O backend returned an invalid write count");
    return n;
  }
  void
  read_exact (std::span<std::byte> bytes)
  {
    while (!bytes.empty ())
      {
        auto n = read (bytes);
        if (!n)
          throw std::runtime_error ("unexpected I/O EOF");
        bytes = bytes.subspan (n);
      }
  }
  void
  write_all (std::span<const std::byte> bytes)
  {
    while (!bytes.empty ())
      {
        auto n = write (bytes);
        if (!n)
          throw std::runtime_error ("I/O write made no progress");
        bytes = bytes.subspan (n);
      }
  }
  void
  seek (std::size_t position)
    requires requires { backend.seek (position); }
  {
    backend.seek (position);
  }
  auto
  tell ()
    requires requires { backend.tell (); }
  {
    return backend.tell ();
  }
};

// ============================================================
//  Visitors derived from AST schemas
// ============================================================
template <FixedString Tag> struct ASTTag
{
  static constexpr auto value = Tag.view ();
};
template <FixedString Tag, class F> struct VisitorCase
{
  static constexpr auto tag = Tag.view ();
  F fn;
  template <class Node>
  void
  invoke (Node &node)
  {
    if constexpr (std::invocable<F &, ASTTag<Tag>, Node &>)
      std::invoke (fn, ASTTag<Tag>{}, node);
    else
      std::invoke (fn, node);
  }
};
template <FixedString Tag, class F>
auto
on (F &&fn)
{
  return VisitorCase<Tag, std::decay_t<F>>{ std::forward<F> (fn) };
}
enum class VisitOrder
{
  Preorder,
  Postorder
};
template <class... Cases> class ASTVisitor
{
  std::tuple<Cases...> cases_;
  std::vector<std::string> tags_;
  void
  collect (const ASTNode &node)
  {
    if (std::find (tags_.begin (), tags_.end (), node.tag ()) == tags_.end ())
      tags_.emplace_back (node.tag ());
    for (const auto &child : node.children ())
      collect (child);
  }

public:
  ASTVisitor (const ASTNode &schema, Cases... cases)
      : cases_ (std::move (cases)...)
  {
    collect (schema);
    for (const auto &tag : tags_)
      if (!((tag == Cases::tag) || ...))
        throw std::invalid_argument ("visitor lacks a handler for " + tag);
  }
  template <class Node>
  void
  visit (Node &node)
  {
    if (std::find (tags_.begin (), tags_.end (), node.tag ()) == tags_.end ())
      throw std::invalid_argument ("node tag is outside visitor schema");
    bool invoked = false;
    std::apply (
        [&] (auto &...entry)
          {
            ((
                 [&]
                   {
                     if (!invoked
                         && node.tag ()
                                == std::remove_reference_t<
                                    decltype (entry)>::tag)
                       {
                         entry.invoke (node);
                         invoked = true;
                       }
                   }()),
             ...);
          },
        cases_);
  }
  template <class Node>
  void
  walk (Node &node, VisitOrder order = VisitOrder::Preorder)
  {
    if (order == VisitOrder::Preorder)
      visit (node);
    for (auto &child : node.children ())
      walk (child, order);
    if (order == VisitOrder::Postorder)
      visit (node);
  }
};
/// Runtime AST -> template-generated dispatch, with runtime schema validation.
template <class... Cases>
auto
derive_visitor (const ASTNode &schema, Cases &&...cases)
{
  return ASTVisitor<std::decay_t<Cases>...> (schema,
                                             std::forward<Cases> (cases)...);
}
/// A structural, compile-time AST of tags, usable without runtime AST
/// allocation.
template <FixedString Tag, class... Children> struct ASTSchema
{
  static constexpr auto tag = Tag.view ();
  using children = std::tuple<Children...>;
};
template <FixedString Tag, class... Children>
constexpr auto
ast_schema (Children...)
{
  return ASTSchema<Tag, Children...>{};
}
namespace visitor_detail
{
template <class Schema, class... Cases>
constexpr bool
covered ()
{
  constexpr bool own = ((Schema::tag == Cases::tag) || ...);
  return own &&
         []<std::size_t... I> (std::index_sequence<I...>)
           {
             return (
                 covered<std::tuple_element_t<I, typename Schema::children>,
                         Cases...> ()
                 && ...);
           }(std::make_index_sequence<
               std::tuple_size_v<typename Schema::children>>{});
}
template <class Schema>
ASTNode
tree ()
{
  return []<std::size_t... I> (std::index_sequence<I...>)
    {
      return ASTNode (
          Schema::tag,
          std::vector<ASTNode>{ tree<
              std::tuple_element_t<I, typename Schema::children>> ()... });
    }(std::make_index_sequence<
        std::tuple_size_v<typename Schema::children>>{});
}
}
template <class Schema, class... Cases>
auto
compile_visitor (Schema, Cases &&...cases)
{
  static_assert (visitor_detail::covered<Schema, std::decay_t<Cases>...> (),
                 "visitor must handle every schema tag");
  return derive_visitor (visitor_detail::tree<Schema> (),
                         std::forward<Cases> (cases)...);
}
template <class... Cases>
auto
compile_visitor (const ASTNode &schema, Cases &&...cases)
{
  return derive_visitor (schema, std::forward<Cases> (cases)...);
}

// ============================================================
//  Compile-time byte regular expressions and binary streams
// ============================================================

struct RegexMatch
{
  std::size_t begin = 0, end = 0;
  std::size_t
  size () const
  {
    return end - begin;
  }
};
namespace byte_regex_detail
{
enum class Op
{
  Byte,
  Any,
  Class,
  Split,
  Empty,
  Begin,
  End,
  Accept
};
struct State
{
  Op op = Op::Empty;
  int x = -1, y = -1;
  unsigned char byte = 0;
  std::array<bool, 256> chars{};
};
template <std::size_t Capacity> struct Program
{
  std::array<State, Capacity> states{};
  std::size_t size = 0;
  int start = 0;
  bool valid = true;
};
struct Fragment
{
  int start;
  std::vector<std::pair<int, bool>> ends;
};
template <std::size_t Capacity> struct Compiler
{
  std::string_view source;
  std::size_t pos = 0;
  Program<Capacity> program;
  constexpr int
  emit (State state)
  {
    if (program.size == Capacity)
      {
        program.valid = false;
        return 0;
      }
    program.states[program.size] = state;
    return static_cast<int> (program.size++);
  }
  constexpr void
  patch (const Fragment &fragment, int destination)
  {
    for (auto [index, second] : fragment.ends)
      (second ? program.states[index].y : program.states[index].x)
          = destination;
  }
  constexpr Fragment
  one (State state)
  {
    auto index = emit (state);
    return { index, { { index, false } } };
  }
  static constexpr int
  hex (char c)
  {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  }
  constexpr unsigned char
  escaped ()
  {
    if (pos == source.size ())
      {
        program.valid = false;
        return 0;
      }
    auto c = source[pos++];
    switch (c)
      {
      case 'n':
        return '\n';
      case 'r':
        return '\r';
      case 't':
        return '\t';
      case '0':
        return 0;
      case 'x':
        {
          if (pos + 2 > source.size () || hex (source[pos]) < 0
              || hex (source[pos + 1]) < 0)
            {
              program.valid = false;
              return 0;
            }
          auto byte = hex (source[pos]) * 16 + hex (source[pos + 1]);
          pos += 2;
          return static_cast<unsigned char> (byte);
        }
      default:
        return static_cast<unsigned char> (c);
      }
  }
  constexpr Fragment
  atom ()
  {
    if (pos == source.size ())
      return one ({ Op::Empty });
    char c = source[pos++];
    if (c == '(')
      {
        auto fragment = expression ();
        if (pos == source.size () || source[pos++] != ')')
          program.valid = false;
        return fragment;
      }
    State state;
    if (c == '[')
      {
        state.op = Op::Class;
        bool negate = pos < source.size () && source[pos] == '^';
        if (negate)
          ++pos;
        bool any = false;
        while (pos < source.size () && source[pos] != ']')
          {
            unsigned char first = static_cast<unsigned char> (source[pos++]);
            if (first == '\\')
              first = escaped ();
            unsigned char last = first;
            if (pos + 1 < source.size () && source[pos] == '-'
                && source[pos + 1] != ']')
              {
                ++pos;
                last = static_cast<unsigned char> (source[pos++]);
                if (last == '\\')
                  last = escaped ();
              }
            if (first > last)
              program.valid = false;
            for (unsigned value = first; value <= last; ++value)
              state.chars[value] = true;
            any = true;
          }
        if (!any || pos == source.size () || source[pos++] != ']')
          program.valid = false;
        if (negate)
          for (auto &value : state.chars)
            value = !value;
      }
    else if (c == '.')
      state.op = Op::Any;
    else if (c == '^')
      state.op = Op::Begin;
    else if (c == '$')
      state.op = Op::End;
    else
      {
        if (c == '*' || c == '+' || c == '?' || c == ')')
          program.valid = false;
        state.op = Op::Byte;
        state.byte = c == '\\' ? escaped () : static_cast<unsigned char> (c);
      }
    return one (state);
  }
  constexpr Fragment
  repeated ()
  {
    auto fragment = atom ();
    if (pos < source.size ()
        && (source[pos] == '*' || source[pos] == '+' || source[pos] == '?'))
      {
        auto quant = source[pos++];
        auto split = emit ({ Op::Split, fragment.start, -1 });
        if (quant == '?')
          {
            fragment.ends.emplace_back (split, true);
            return { split, std::move (fragment.ends) };
          }
        patch (fragment, split);
        return { quant == '+' ? fragment.start : split, { { split, true } } };
      }
    return fragment;
  }
  constexpr Fragment
  sequence ()
  {
    auto result = one ({ Op::Empty });
    while (pos < source.size () && source[pos] != ')' && source[pos] != '|')
      {
        auto next = repeated ();
        patch (result, next.start);
        result.ends = std::move (next.ends);
      }
    return result;
  }
  constexpr Fragment
  expression ()
  {
    auto left = sequence ();
    while (pos < source.size () && source[pos] == '|')
      {
        ++pos;
        auto right = sequence ();
        auto split = emit ({ Op::Split, left.start, right.start });
        left.ends.insert (left.ends.end (), right.ends.begin (),
                          right.ends.end ());
        left.start = split;
      }
    return left;
  }
  constexpr auto
  compile ()
  {
    auto result = expression ();
    patch (result, emit ({ Op::Accept }));
    program.start = result.start;
    program.valid &= pos == source.size ();
    return program;
  }
};
}
/// Thompson NFA compiled from a string template parameter. Operates on all 256
/// byte values, including NUL. Supports grouping, alternation, . [] [^]
/// ranges,
/// * + ?, ^ $, and escaped literals / \xHH / \0 / \n / \r / \t. No captures.
template <FixedString Source> struct StaticRegex
{
  static constexpr auto program
      = byte_regex_detail::Compiler<Source.view ().size () * 4
                                    + 8>{ Source.view () }
            .compile ();
  static_assert (program.valid, "invalid static byte regular expression");
  static std::optional<std::size_t>
  prefix (std::span<const std::byte> bytes, std::size_t start = 0)
  {
    using byte_regex_detail::Op;
    if (start > bytes.size ())
      return std::nullopt;
    std::vector<int> active, next;
    std::vector<bool> seen (program.size);
    auto closure = [&] (auto &&self, int index, std::size_t pos,
                        std::vector<int> &target) -> void
      {
        if (index < 0 || seen[index])
          return;
        seen[index] = true;
        const auto &state = program.states[index];
        if (state.op == Op::Split)
          {
            self (self, state.x, pos, target);
            self (self, state.y, pos, target);
          }
        else if (state.op == Op::Empty || (state.op == Op::Begin && pos == 0)
                 || (state.op == Op::End && pos == bytes.size ()))
          self (self, state.x, pos, target);
        else if (state.op != Op::Begin && state.op != Op::End)
          target.push_back (index);
      };
    closure (closure, program.start, start, active);
    std::optional<std::size_t> best;
    for (auto pos = start;; ++pos)
      {
        for (int index : active)
          if (program.states[index].op == Op::Accept)
            best = pos;
        if (pos == bytes.size () || active.empty ())
          break;
        next.clear ();
        std::fill (seen.begin (), seen.end (), false);
        auto byte = std::to_integer<unsigned char> (bytes[pos]);
        for (int index : active)
          {
            const auto &state = program.states[index];
            if (state.op == Op::Any
                || (state.op == Op::Byte && state.byte == byte)
                || (state.op == Op::Class && state.chars[byte]))
              closure (closure, state.x, pos + 1, next);
          }
        active.swap (next);
      }
    return best;
  }
  static std::optional<RegexMatch>
  search (std::span<const std::byte> bytes, std::size_t start = 0)
  {
    for (auto i = start; i <= bytes.size (); ++i)
      if (auto end = prefix (bytes, i))
        return RegexMatch{ i, *end };
    return std::nullopt;
  }
  static bool
  matches (std::span<const std::byte> bytes)
  {
    auto end = prefix (bytes);
    return end && *end == bytes.size ();
  }
  static bool
  matches (std::string_view text)
  {
    return matches (std::as_bytes (std::span (text.data (), text.size ())));
  }
};

enum class ByteOrder
{
  Little,
  Big
};
/// Buffered binary stream, with regex-token reads and explicit byte ordering.
/// Views returned by read/next remain valid until the stream's storage
/// changes.
struct BinaryStream
{
  std::vector<std::byte> bytes;
  std::size_t pos = 0;
  BinaryStream () = default;
  explicit BinaryStream (std::span<const std::byte> input)
      : bytes (input.begin (), input.end ())
  {
  }
  bool
  eof () const
  {
    return pos >= bytes.size ();
  }
  std::span<const std::byte>
  read (std::size_t count)
  {
    if (pos > bytes.size () || count > bytes.size () - pos)
      throw std::out_of_range ("binary stream EOF");
    auto view = std::span<const std::byte> (bytes).subspan (pos, count);
    pos += count;
    return view;
  }
  void
  write (std::span<const std::byte> input)
  {
    // Stage the input so appending a view into this stream is well-defined.
    std::vector<std::byte> copy (input.begin (), input.end ());
    bytes.insert (bytes.end (), copy.begin (), copy.end ());
  }
  template <FixedString Regex>
  std::optional<std::span<const std::byte>>
  next ()
  {
    auto end = StaticRegex<Regex>::prefix (bytes, pos);
    if (!end)
      return std::nullopt;
    if (*end == pos)
      throw std::runtime_error ("binary token regex matched empty input");
    return read (*end - pos);
  }
  template <std::unsigned_integral T>
  T
  read_integer (ByteOrder order = ByteOrder::Little)
  {
    auto input = read (sizeof (T));
    T value = 0;
    for (std::size_t i = 0; i < sizeof (T); ++i)
      {
        auto shift = order == ByteOrder::Little ? i : sizeof (T) - 1 - i;
        value |= static_cast<T> (std::to_integer<unsigned char> (input[i]))
                 << (shift * 8);
      }
    return value;
  }
  template <std::unsigned_integral T>
  void
  write_integer (T value, ByteOrder order = ByteOrder::Little)
  {
    for (std::size_t i = 0; i < sizeof (T); ++i)
      {
        auto shift = order == ByteOrder::Little ? i : sizeof (T) - 1 - i;
        bytes.push_back (
            static_cast<std::byte> ((value >> (shift * 8)) & 255));
      }
  }
  template <class Backend>
  static BinaryStream
  load (IO<Backend> &input, std::size_t limit = 64 * 1024 * 1024)
  {
    BinaryStream result;
    std::array<std::byte, 4096> buffer;
    for (;;)
      {
        auto n = input.read (buffer);
        if (!n)
          return result;
        if (n > limit - result.bytes.size ())
          throw std::length_error ("binary stream input limit exceeded");
        result.write (std::span<const std::byte> (buffer).first (n));
      }
  }
  template <class Backend>
  void
  save (IO<Backend> &output) const
  {
    output.write_all (bytes);
  }
};

// ============================================================
//  Explicit context-free grammars (Earley recognition and AST construction)
// ============================================================

struct CFGSymbol
{
  bool terminal = false;
  std::string name;
  static CFGSymbol
  token (std::string text)
  {
    return { true, std::move (text) };
  }
  static CFGSymbol
  nonterminal (std::string name)
  {
    return { false, std::move (name) };
  }
};
struct CFGRule
{
  std::string lhs;
  std::vector<CFGSymbol> rhs;
};
struct CFGParseResult
{
  std::optional<ASTNode> tree;
  std::size_t position = 0;
  std::vector<std::string> expected;
  bool
  ok () const
  {
    return tree.has_value ();
  }
};
/// Grammar terminals are tokens, not characters. The user's lexer chooses the
/// token syntax. Handles epsilon, left recursion and unordered alternatives;
/// for ambiguous grammars, returns the first discovered derivation.
struct CFG
{
  std::string start;
  std::vector<CFGRule> productions;
  void
  add (std::string lhs, std::vector<CFGSymbol> rhs)
  {
    productions.push_back ({ std::move (lhs), std::move (rhs) });
  }
  void
  validate () const
  {
    std::unordered_set<std::string> names;
    for (const auto &rule : productions)
      {
        if (rule.lhs.empty ())
          throw std::invalid_argument ("empty CFG nonterminal name");
        names.insert (rule.lhs);
      }
    if (!names.contains (start))
      throw std::invalid_argument ("undefined CFG start symbol");
    for (const auto &rule : productions)
      for (const auto &symbol : rule.rhs)
        if (!symbol.terminal && !names.contains (symbol.name))
          throw std::invalid_argument ("undefined CFG nonterminal "
                                       + symbol.name);
  }
  CFGParseResult
  parse (const std::vector<std::string> &tokens) const
  {
    validate ();
    auto rules = productions;
    rules.insert (rules.begin (),
                  { "$start", { CFGSymbol::nonterminal (start) } });
    struct Item
    {
      std::size_t rule, dot, origin;
      std::vector<ASTNode> children;
    };
    std::vector<std::vector<Item>> chart (tokens.size () + 1);
    auto insert = [&] (std::size_t position, Item item)
      {
        for (const auto &old : chart[position])
          if (old.rule == item.rule && old.dot == item.dot
              && old.origin == item.origin)
            return;
        chart[position].push_back (std::move (item));
      };
    insert (0, { 0, 0, 0, {} });
    for (std::size_t pos = 0; pos <= tokens.size (); ++pos)
      {
        for (std::size_t index = 0; index < chart[pos].size (); ++index)
          {
            auto item = chart[pos][index];
            const auto &rule = rules[item.rule];
            if (item.dot == rule.rhs.size ())
              {
                auto tree = ASTNode (rule.lhs, item.children);
                for (std::size_t k = 0; k < chart[item.origin].size (); ++k)
                  {
                    auto waiting = chart[item.origin][k];
                    const auto &parent = rules[waiting.rule];
                    if (waiting.dot < parent.rhs.size ()
                        && !parent.rhs[waiting.dot].terminal
                        && parent.rhs[waiting.dot].name == rule.lhs)
                      {
                        ++waiting.dot;
                        waiting.children.push_back (tree);
                        insert (pos, std::move (waiting));
                      }
                  }
              }
            else
              {
                const auto &symbol = rule.rhs[item.dot];
                if (symbol.terminal)
                  {
                    if (pos < tokens.size () && symbol.name == tokens[pos])
                      {
                        ++item.dot;
                        item.children.emplace_back ("token", tokens[pos]);
                        insert (pos + 1, std::move (item));
                      }
                  }
                else
                  {
                    for (std::size_t i = 1; i < rules.size (); ++i)
                      if (rules[i].lhs == symbol.name)
                        insert (pos, { i, 0, pos, {} });
                    // Nullable completions can precede newly inserted waiting
                    // items.
                    for (std::size_t k = 0; k < chart[pos].size (); ++k)
                      {
                        auto completed = chart[pos][k];
                        const auto &child = rules[completed.rule];
                        if (completed.origin == pos
                            && completed.dot == child.rhs.size ()
                            && child.lhs == symbol.name)
                          {
                            auto advanced = item;
                            ++advanced.dot;
                            advanced.children.emplace_back (
                                child.lhs, completed.children);
                            insert (pos, std::move (advanced));
                          }
                      }
                  }
              }
          }
      }
    CFGParseResult result;
    for (const auto &item : chart.back ())
      if (item.rule == 0 && item.dot == 1 && item.origin == 0)
        {
          result.tree = item.children[0];
          result.position = tokens.size ();
          return result;
        }
    for (std::size_t pos = 0; pos <= tokens.size (); ++pos)
      if (!chart[pos].empty ())
        result.position = pos;
    for (const auto &item : chart[result.position])
      {
        const auto &rule = rules[item.rule];
        if (item.dot < rule.rhs.size () && rule.rhs[item.dot].terminal)
          {
            const auto &name = rule.rhs[item.dot].name;
            if (std::find (result.expected.begin (), result.expected.end (),
                           name)
                == result.expected.end ())
              result.expected.push_back (name);
          }
      }
    if (result.position < tokens.size () && result.expected.empty ())
      result.expected.push_back ("<end-of-input>");
    return result;
  }
};
template <FixedString Text> struct CFGTerminal
{
  static CFGSymbol
  symbol ()
  {
    return CFGSymbol::token (std::string (Text.view ()));
  }
};
template <FixedString Name> struct CFGNonterminal
{
  static CFGSymbol
  symbol ()
  {
    return CFGSymbol::nonterminal (std::string (Name.view ()));
  }
};
template <FixedString LHS, class... Symbols> struct CFGProduction
{
  static CFGRule
  rule ()
  {
    return { std::string (LHS.view ()), { Symbols::symbol ()... } };
  }
};
template <FixedString Start, class... Productions>
CFG
make_cfg (Productions...)
{
  CFG grammar{ std::string (Start.view ()), { Productions::rule ()... } };
  grammar.validate ();
  return grammar;
}
/// (grammar (start Expr) (rule Expr (Expr "+" Term) (Term)) ...)
/// Quoted symbols are terminals; unquoted symbols are nonterminals; () is
/// epsilon.
inline CFG
sexpr_grammar (const SExpr &expression)
{
  if (expression.is_atom || expression.items.empty ()
      || expression.items[0].text != "grammar")
    throw std::invalid_argument ("expected (grammar ...) S-expression");
  CFG grammar;
  for (std::size_t i = 1; i < expression.items.size (); ++i)
    {
      const auto &part = expression.items[i];
      const auto &items = part.items;
      if (part.is_atom || items.empty ())
        throw std::invalid_argument ("invalid grammar declaration");
      if (items[0].text == "start" && items.size () == 2 && items[1].is_atom)
        grammar.start = items[1].text;
      else if (items[0].text == "rule" && items.size () >= 3
               && items[1].is_atom)
        {
          for (std::size_t j = 2; j < items.size (); ++j)
            {
              if (items[j].is_atom)
                throw std::invalid_argument ("CFG alternative must be a list");
              std::vector<CFGSymbol> symbols;
              for (const auto &symbol : items[j].items)
                {
                  if (!symbol.is_atom)
                    throw std::invalid_argument ("CFG symbol must be an atom");
                  symbols.push_back ({ symbol.quoted, symbol.text });
                }
              grammar.add (items[1].text, std::move (symbols));
            }
        }
      else
        throw std::invalid_argument ("invalid grammar declaration");
    }
  grammar.validate ();
  return grammar;
}
inline CFG
sexpr_grammar (std::string_view source)
{
  return sexpr_grammar (parse_sexpr (source));
}

// ============================================================
//  Built-in preprocessing, with user-supplied include and scripting backends
// ============================================================

namespace preprocess_detail
{
inline bool
identifier_start (char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
inline bool
identifier_char (char c)
{
  return identifier_start (c) || (c >= '0' && c <= '9');
}
inline std::string_view
trim (std::string_view s)
{
  while (!s.empty () && static_cast<unsigned char> (s.front ()) <= ' ')
    s.remove_prefix (1);
  while (!s.empty () && static_cast<unsigned char> (s.back ()) <= ' ')
    s.remove_suffix (1);
  return s;
}
inline std::string_view
word (std::string_view &s)
{
  s = trim (s);
  std::size_t end = 0;
  while (end < s.size () && identifier_char (s[end]))
    ++end;
  auto result = s.substr (0, end);
  s.remove_prefix (end);
  return result;
}
}
struct PreprocessorMacro
{
  std::string replacement;
  std::vector<std::string> parameters;
  bool function = false;
};
struct Preprocessor
{
  std::unordered_map<std::string, PreprocessorMacro> macros;
  std::function<std::string (std::string_view)> include;
  std::function<std::string (std::string_view, std::string_view)> script;
  std::size_t max_expansion_depth = 100, max_include_depth = 32;
  void
  define (std::string name, std::string replacement)
  {
    macros[std::move (name)] = { std::move (replacement), {}, false };
  }
  void
  define_function (std::string name, std::vector<std::string> parameters,
                   std::string replacement)
  {
    macros[std::move (name)]
        = { std::move (replacement), std::move (parameters), true };
  }

private:
  bool in_comment_ = false;
  std::string
  substitute (std::string_view source,
              const std::unordered_map<std::string, std::string> &values)
  {
    std::string out;
    for (std::size_t i = 0; i < source.size ();)
      {
        if (source[i] == '"' || source[i] == '\'')
          {
            auto quote = source[i];
            out += source[i++];
            while (i < source.size ())
              {
                auto c = source[i++];
                out += c;
                if (c == '\\' && i < source.size ())
                  out += source[i++];
                else if (c == quote)
                  break;
              }
          }
        else if (preprocess_detail::identifier_start (source[i]))
          {
            auto begin = i++;
            while (i < source.size ()
                   && preprocess_detail::identifier_char (source[i]))
              ++i;
            auto name = std::string (source.substr (begin, i - begin));
            auto found = values.find (name);
            out += found == values.end () ? name : found->second;
          }
        else
          out += source[i++];
      }
    return out;
  }
  std::string
  expand_impl (std::string_view source,
               std::unordered_set<std::string> disabled, std::size_t depth)
  {
    if (depth > max_expansion_depth)
      throw std::runtime_error ("macro expansion depth exceeded");
    std::string out;
    for (std::size_t i = 0; i < source.size ();)
      {
        if (in_comment_)
          {
            auto end = source.find ("*/", i);
            if (end == source.npos)
              {
                out += source.substr (i);
                break;
              }
            out += source.substr (i, end + 2 - i);
            i = end + 2;
            in_comment_ = false;
          }
        else if (source.substr (i, 2) == "//")
          {
            out += source.substr (i);
            break;
          }
        else if (source.substr (i, 2) == "/*")
          {
            in_comment_ = true;
            out += "/*";
            i += 2;
          }
        else if (source[i] == '"' || source[i] == '\'')
          {
            auto quote = source[i];
            out += source[i++];
            while (i < source.size ())
              {
                auto c = source[i++];
                out += c;
                if (c == '\\' && i < source.size ())
                  out += source[i++];
                else if (c == quote)
                  break;
              }
          }
        else if (preprocess_detail::identifier_start (source[i]))
          {
            auto begin = i++;
            while (i < source.size ()
                   && preprocess_detail::identifier_char (source[i]))
              ++i;
            auto name = std::string (source.substr (begin, i - begin));
            auto found = macros.find (name);
            if (found == macros.end () || disabled.contains (name))
              {
                out += name;
                continue;
              }
            auto macro = found->second;
            auto replacement = macro.replacement;
            if (macro.function)
              {
                auto cursor = i;
                while (cursor < source.size () && source[cursor] <= ' ')
                  ++cursor;
                if (cursor == source.size () || source[cursor] != '(')
                  {
                    out += name;
                    continue;
                  }
                ++cursor;
                auto arg_begin = cursor;
                std::size_t nesting = 1;
                std::vector<std::string> arguments;
                while (cursor < source.size () && nesting)
                  {
                    char c = source[cursor++];
                    if (c == '"' || c == '\'')
                      {
                        while (cursor < source.size ())
                          {
                            char q = source[cursor++];
                            if (q == '\\' && cursor < source.size ())
                              ++cursor;
                            else if (q == c)
                              break;
                          }
                      }
                    else if (c == '(')
                      ++nesting;
                    else if (c == ')')
                      {
                        if (!--nesting)
                          arguments.emplace_back (
                              preprocess_detail::trim (source.substr (
                                  arg_begin, cursor - arg_begin - 1)));
                      }
                    else if (c == ',' && nesting == 1)
                      {
                        arguments.emplace_back (
                            preprocess_detail::trim (source.substr (
                                arg_begin, cursor - arg_begin - 1)));
                        arg_begin = cursor;
                      }
                  }
                if (nesting)
                  throw std::invalid_argument (
                      "unterminated macro invocation");
                if (macro.parameters.empty () && arguments.size () == 1
                    && arguments[0].empty ())
                  arguments.clear ();
                if (arguments.size () != macro.parameters.size ())
                  throw std::invalid_argument (
                      "macro argument count mismatch for " + name);
                std::unordered_map<std::string, std::string> parameters;
                for (std::size_t a = 0; a < arguments.size (); ++a)
                  parameters[macro.parameters[a]]
                      = expand_impl (arguments[a], disabled, depth + 1);
                replacement = substitute (replacement, parameters);
                i = cursor;
              }
            disabled.insert (name);
            out += expand_impl (replacement, disabled, depth + 1);
            disabled.erase (name);
          }
        else
          out += source[i++];
      }
    return out;
  }
  struct Condition
  {
    std::string_view source;
    std::size_t pos = 0;
    const Preprocessor &owner;
    std::unordered_set<std::string> disabled;
    void
    skip ()
    {
      while (pos < source.size () && source[pos] <= ' ')
        ++pos;
    }
    bool
    take (std::string_view text)
    {
      skip ();
      if (source.substr (pos, text.size ()) != text)
        return false;
      pos += text.size ();
      return true;
    }
    long long
    primary ()
    {
      skip ();
      if (take ("!"))
        return !primary ();
      if (take ("("))
        {
          auto value = either ();
          if (!take (")"))
            throw std::invalid_argument ("missing ')' in #if");
          return value;
        }
      auto rest = source.substr (pos);
      auto name = preprocess_detail::word (rest);
      if (!name.empty () && preprocess_detail::identifier_start (name[0]))
        {
          pos = source.size () - rest.size ();
          if (name == "defined")
            {
              auto paren = take ("(");
              rest = source.substr (pos);
              auto id = preprocess_detail::word (rest);
              pos = source.size () - rest.size ();
              if (id.empty () || (paren && !take (")")))
                throw std::invalid_argument ("invalid defined expression");
              return owner.macros.contains (std::string (id));
            }
          auto found = owner.macros.find (std::string (name));
          if (found == owner.macros.end () || found->second.function
              || disabled.contains (std::string (name)))
            return 0;
          auto next = disabled;
          next.insert (std::string (name));
          return Condition{ found->second.replacement, 0, owner,
                            std::move (next) }
              .evaluate ();
        }
      auto begin = pos;
      if (pos < source.size () && (source[pos] == '-' || source[pos] == '+'))
        ++pos;
      while (pos < source.size ()
             && preprocess_detail::identifier_char (source[pos]))
        ++pos;
      if (begin == pos)
        throw std::invalid_argument ("expected integer or identifier in #if");
      auto integer = source.substr (begin, pos - begin);
      auto digit
          = !integer.empty () && (integer[0] == '-' || integer[0] == '+') ? 1u
                                                                          : 0u;
      int radix
          = integer.size () > digit + 1 && integer[digit] == '0'
                    && (integer[digit + 1] == 'x' || integer[digit + 1] == 'X')
                ? 16
                : 10;
      std::size_t used;
      auto value = std::stoll (std::string (integer), &used, radix);
      if (used != pos - begin)
        throw std::invalid_argument ("invalid #if integer");
      return value;
    }
    long long
    compare ()
    {
      auto a = primary ();
      if (take ("=="))
        return a == primary ();
      if (take ("!="))
        return a != primary ();
      if (take ("<="))
        return a <= primary ();
      if (take (">="))
        return a >= primary ();
      if (take ("<"))
        return a < primary ();
      if (take (">"))
        return a > primary ();
      return a;
    }
    long long
    both ()
    {
      auto a = compare ();
      while (take ("&&"))
        {
          auto b = compare ();
          a = a && b;
        }
      return a;
    }
    long long
    either ()
    {
      auto a = both ();
      while (take ("||"))
        {
          auto b = both ();
          a = a || b;
        }
      return a;
    }
    long long
    evaluate ()
    {
      auto value = either ();
      skip ();
      if (pos != source.size ())
        throw std::invalid_argument ("unsupported #if expression");
      return value;
    }
  };

public:
  std::string
  expand (std::string_view source)
  {
    return expand_impl (source, {}, 0);
  }
  /// Object/function macros (no token-pasting/stringification), includes,
  /// #if/ifdef/ifndef/elif/else/endif, #undef, #error and #lua/#script.
  /// Conditions accept integer constants, defined, !, comparisons, && and ||.
  std::string
  process (std::string_view source, std::size_t depth = 0)
  {
    if (depth > max_include_depth)
      throw std::runtime_error ("preprocessor include depth exceeded");
    std::string joined;
    for (std::size_t i = 0; i < source.size (); ++i)
      {
        if (source[i] == '\\' && i + 1 < source.size ()
            && source[i + 1] == '\n')
          ++i;
        else
          joined += source[i];
      }
    source = joined;
    struct Branch
    {
      bool parent, taken, active, seen_else = false;
    };
    std::vector<Branch> branches;
    std::string output;
    auto active = [&] { return branches.empty () || branches.back ().active; };
    for (std::size_t begin = 0; begin < source.size ();)
      {
        auto end = source.find ('\n', begin);
        bool newline = end != source.npos;
        if (!newline)
          end = source.size ();
        auto line = source.substr (begin, end - begin);
        begin = end + (newline ? 1 : 0);
        auto directive = preprocess_detail::trim (line);
        if (in_comment_ || directive.empty () || directive[0] != '#')
          {
            if (active ())
              {
                output += expand (line);
                if (newline)
                  output += '\n';
              }
            else
              {
                std::unordered_set<std::string> disabled;
                for (const auto &[name, macro] : macros)
                  {
                    (void)macro;
                    disabled.insert (name);
                  }
                expand_impl (line, std::move (disabled), 0);
              }
            continue;
          }
        directive.remove_prefix (1);
        auto command = preprocess_detail::word (directive);
        directive = preprocess_detail::trim (directive);
        if (command == "if" || command == "ifdef" || command == "ifndef")
          {
            bool parent = active (), value = false;
            if (parent)
              {
                if (command == "if")
                  value
                      = Condition{ directive, 0, *this, {} }.evaluate () != 0;
                else
                  {
                    value = macros.contains (std::string (directive));
                    if (command == "ifndef")
                      value = !value;
                  }
              }
            branches.push_back ({ parent, value, parent && value });
          }
        else if (command == "else" || command == "elif")
          {
            if (branches.empty () || branches.back ().seen_else)
              throw std::invalid_argument (
                  "unmatched or duplicate conditional branch");
            auto &branch = branches.back ();
            bool value
                = command == "else"
                  || (branch.parent && !branch.taken
                      && Condition{ directive, 0, *this, {} }.evaluate ());
            branch.active = branch.parent && !branch.taken && value;
            branch.taken |= value;
            branch.seen_else = command == "else";
          }
        else if (command == "endif")
          {
            if (branches.empty ())
              throw std::invalid_argument ("unmatched #endif");
            branches.pop_back ();
          }
        else if (!active ())
          continue;
        else if (command == "define")
          {
            auto name = preprocess_detail::word (directive);
            if (name.empty ()
                || !preprocess_detail::identifier_start (name[0]))
              throw std::invalid_argument ("invalid macro name");
            if (!directive.empty () && directive.front () == '(')
              {
                auto close = directive.find (')');
                if (close == directive.npos)
                  throw std::invalid_argument (
                      "unterminated macro parameters");
                auto params = directive.substr (1, close - 1);
                std::vector<std::string> parameters;
                while (!preprocess_detail::trim (params).empty ())
                  {
                    auto comma = params.find (',');
                    auto param
                        = preprocess_detail::trim (params.substr (0, comma));
                    auto check = param;
                    auto id = preprocess_detail::word (check);
                    if (id.empty ()
                        || !preprocess_detail::identifier_start (id[0])
                        || !preprocess_detail::trim (check).empty ()
                        || std::find (parameters.begin (), parameters.end (),
                                      id)
                               != parameters.end ())
                      throw std::invalid_argument ("invalid macro parameter");
                    parameters.emplace_back (id);
                    if (comma == params.npos)
                      break;
                    params.remove_prefix (comma + 1);
                    if (preprocess_detail::trim (params).empty ())
                      throw std::invalid_argument (
                          "trailing comma in macro parameters");
                  }
                define_function (std::string (name), std::move (parameters),
                                 std::string (preprocess_detail::trim (
                                     directive.substr (close + 1))));
              }
            else
              define (std::string (name),
                      std::string (preprocess_detail::trim (directive)));
          }
        else if (command == "undef")
          macros.erase (std::string (directive));
        else if (command == "include")
          {
            auto expanded_path = expand (directive);
            auto path = preprocess_detail::trim (expanded_path);
            if (path.size () < 2
                || !((path.front () == '"' && path.back () == '"')
                     || (path.front () == '<' && path.back () == '>'))
                || !include)
              throw std::invalid_argument ("#include requires a resolver and "
                                           "a quoted or angle-bracket path");
            output += process (include (path.substr (1, path.size () - 2)),
                               depth + 1);
            if (newline && !output.empty () && output.back () != '\n')
              output += '\n';
          }
        else if (command == "lua" || command == "script")
          {
            if (!script)
              throw std::invalid_argument (
                  "script directive requires a user script backend");
            auto language = command == "lua"
                                ? std::string_view ("lua")
                                : preprocess_detail::word (directive);
            output += expand (
                script (language, preprocess_detail::trim (directive)));
            if (newline)
              output += '\n';
          }
        else if (command == "error")
          throw std::runtime_error (std::string (directive));
        else
          throw std::invalid_argument ("unknown preprocessor directive "
                                       + std::string (command));
      }
    if (!branches.empty ())
      throw std::invalid_argument ("unterminated preprocessor conditional");
    return output;
  }
};
#if defined(LIBDSL_ENABLE_LUA)
/// Link the user's Lua library and define LIBDSL_ENABLE_LUA to enable this
/// bridge. The caller owns the Lua state. Each directive must return a string.
inline auto
lua_script_hook (lua_State *state)
{
  return
      [state] (std::string_view language, std::string_view code) -> std::string
        {
          if (!state || language != "lua")
            throw std::invalid_argument ("invalid Lua script backend");
          int top = lua_gettop (state);
          struct Restore
          {
            lua_State *state;
            int top;
            ~Restore () { lua_settop (state, top); }
          } restore{ state, top };
          if (luaL_loadbuffer (state, code.data (), code.size (),
                               "LibDSL preprocessor")
              || lua_pcall (state, 0, 1, 0))
            throw std::runtime_error (lua_tostring (state, -1)
                                          ? lua_tostring (state, -1)
                                          : "Lua preprocessing failed");
          std::size_t size = 0;
          const char *value = lua_tolstring (state, -1, &size);
          if (!value)
            throw std::runtime_error (
                "Lua preprocessing must return a string");
          return std::string (value, size);
        };
}
#endif

// ============================================================
//  Utility concepts
// ============================================================

/// Concept: T has a feature F mixed in.
template <typename T, typename F>
concept HasFeature = std::derived_from<T, typename F::template Mixin<T>>;

/// Concept: T is a DSL with Pipeline support.
template <typename T>
concept Pipeable = HasFeature<T, Pipeline>;

/// Concept: T is a DSL with ExprTemplates support.
template <typename T>
concept ExprLike = HasFeature<T, ExprTemplates>
                   && requires (const T &t) { t.expr_value (); };

/// Concept: T is a DSL with CustomLiterals support.
template <typename T>
concept HasLiterals
    = HasFeature<T, CustomLiterals> && requires { T::literals; };

/// Concept: T is a DSL with Rewrite support.
template <typename T>
concept Rewritable = HasFeature<T, Rewrite> && requires { T::rules; };

struct Graphs
{
  template <class Derived> struct Mixin
  {
  };
};
struct Terms
{
  template <class Derived> struct Mixin
  {
  };
};
struct TermRewriting
{
  template <class Derived> struct Mixin
  {
  };
};
struct GraphReduction
{
  template <class Derived> struct Mixin
  {
  };
};

using GraphNodeId = std::size_t;
using GraphEdgeId = std::size_t;

inline std::string
dot_quote (std::string_view text)
{
  std::string result = "\"";
  for (unsigned char character : text)
    switch (character)
      {
      case '"':
        result += "\\\"";
        break;
      case '\\':
        result += "\\\\";
        break;
      case '\n':
        result += "\\n";
        break;
      case '\r':
        result += "\\r";
        break;
      case '\t':
        result += '\t';
        break;
      default:
        if (character < 32 || character == 127)
          throw std::invalid_argument (
              "unsupported control character in DOT label");
        result += static_cast<char> (character);
      }
  return result + '"';
}

template <class NodeValue = std::string, class EdgeValue = std::string>
class DirectedGraph
{
public:
  struct Edge
  {
    GraphNodeId source, target;
    EdgeValue value;
  };

private:
  struct Node
  {
    NodeValue value;
    std::vector<GraphEdgeId> incoming, outgoing;
  };
  std::vector<std::optional<Node>> nodes_;
  std::vector<std::optional<Edge>> edges_;
  void
  require_node (GraphNodeId id) const
  {
    if (!contains (id))
      throw std::out_of_range ("invalid graph node");
  }

public:
  bool
  contains (GraphNodeId id) const
  {
    return id < nodes_.size () && nodes_[id].has_value ();
  }
  bool
  contains_edge (GraphEdgeId id) const
  {
    return id < edges_.size () && edges_[id].has_value ();
  }
  GraphNodeId
  add_node (NodeValue value)
  {
    nodes_.push_back (Node{ std::move (value), {}, {} });
    return nodes_.size () - 1;
  }
  GraphEdgeId
  add_edge (GraphNodeId source, GraphNodeId target, EdgeValue value = {})
  {
    require_node (source);
    require_node (target);
    auto id = edges_.size ();
    edges_.push_back (Edge{ source, target, std::move (value) });
    nodes_[source]->outgoing.push_back (id);
    nodes_[target]->incoming.push_back (id);
    return id;
  }
  const NodeValue &
  value (GraphNodeId id) const
  {
    require_node (id);
    return nodes_[id]->value;
  }
  void
  set_value (GraphNodeId id, NodeValue value)
  {
    require_node (id);
    nodes_[id]->value = std::move (value);
  }
  const Edge &
  edge (GraphEdgeId id) const
  {
    if (!contains_edge (id))
      throw std::out_of_range ("invalid graph edge");
    return *edges_[id];
  }
  std::vector<GraphNodeId>
  nodes () const
  {
    std::vector<GraphNodeId> result;
    for (GraphNodeId id = 0; id < nodes_.size (); ++id)
      if (contains (id))
        result.push_back (id);
    return result;
  }
  std::vector<GraphEdgeId>
  edges () const
  {
    std::vector<GraphEdgeId> result;
    for (GraphEdgeId id = 0; id < edges_.size (); ++id)
      if (contains_edge (id))
        result.push_back (id);
    return result;
  }
  std::size_t
  node_count () const
  {
    return nodes ().size ();
  }
  std::size_t
  edge_count () const
  {
    return edges ().size ();
  }
  std::vector<GraphEdgeId>
  incoming (GraphNodeId id) const
  {
    require_node (id);
    return nodes_[id]->incoming;
  }
  std::vector<GraphEdgeId>
  outgoing (GraphNodeId id) const
  {
    require_node (id);
    return nodes_[id]->outgoing;
  }
  std::vector<GraphNodeId>
  successors (GraphNodeId id) const
  {
    std::vector<GraphNodeId> result;
    for (auto link : outgoing (id))
      result.push_back (edge (link).target);
    return result;
  }
  std::vector<GraphNodeId>
  predecessors (GraphNodeId id) const
  {
    std::vector<GraphNodeId> result;
    for (auto link : incoming (id))
      result.push_back (edge (link).source);
    return result;
  }
  void
  remove_edge (GraphEdgeId id)
  {
    const auto &link = edge (id);
    std::erase (nodes_[link.source]->outgoing, id);
    std::erase (nodes_[link.target]->incoming, id);
    edges_[id].reset ();
  }
  void
  remove_node (GraphNodeId id)
  {
    require_node (id);
    for (auto link : outgoing (id))
      remove_edge (link);
    for (auto link : incoming (id))
      remove_edge (link);
    nodes_[id].reset ();
  }
  void
  redirect (GraphNodeId from, GraphNodeId to)
  {
    require_node (from);
    require_node (to);
    if (from == to)
      return;
    for (auto link : incoming (from))
      {
        edges_[link]->target = to;
        nodes_[to]->incoming.push_back (link);
      }
    nodes_[from]->incoming.clear ();
  }
  std::vector<GraphNodeId>
  breadth_first (GraphNodeId root) const
  {
    require_node (root);
    std::vector<GraphNodeId> result{ root };
    std::unordered_set<GraphNodeId> seen{ root };
    for (std::size_t index = 0; index < result.size (); ++index)
      for (auto child : successors (result[index]))
        if (seen.insert (child).second)
          result.push_back (child);
    return result;
  }
  std::vector<GraphNodeId>
  depth_first (GraphNodeId root, bool postorder = false) const
  {
    require_node (root);
    std::vector<GraphNodeId> result;
    std::vector<std::pair<GraphNodeId, bool>> pending{ { root, false } };
    std::unordered_set<GraphNodeId> seen;
    while (!pending.empty ())
      {
        auto [id, expanded] = pending.back ();
        pending.pop_back ();
        if (expanded)
          {
            result.push_back (id);
            continue;
          }
        if (!seen.insert (id).second)
          continue;
        if (postorder)
          pending.emplace_back (id, true);
        else
          result.push_back (id);
        auto children = successors (id);
        for (auto child = children.rbegin (); child != children.rend ();
             ++child)
          pending.emplace_back (*child, false);
      }
    return result;
  }
  std::vector<GraphNodeId>
  topological_sort () const
  {
    std::vector<std::size_t> degrees (nodes_.size ());
    std::vector<GraphNodeId> result;
    auto live = nodes ();
    for (auto id : live)
      {
        degrees[id] = nodes_[id]->incoming.size ();
        if (!degrees[id])
          result.push_back (id);
      }
    for (std::size_t index = 0; index < result.size (); ++index)
      for (auto child : successors (result[index]))
        if (!--degrees[child])
          result.push_back (child);
    if (result.size () != live.size ())
      throw std::invalid_argument ("graph contains a cycle");
    return result;
  }
  std::optional<std::vector<GraphNodeId>>
  shortest_path (GraphNodeId source, GraphNodeId target) const
  {
    require_node (source);
    require_node (target);
    std::vector<GraphNodeId> pending{ source };
    std::unordered_map<GraphNodeId, GraphNodeId> parents{ { source, source } };
    for (std::size_t index = 0; index < pending.size (); ++index)
      {
        auto id = pending[index];
        if (id == target)
          {
            std::vector<GraphNodeId> path{ target };
            while (path.back () != source)
              path.push_back (parents.at (path.back ()));
            std::reverse (path.begin (), path.end ());
            return path;
          }
        for (auto child : successors (id))
          if (parents.emplace (child, id).second)
            pending.push_back (child);
      }
    return std::nullopt;
  }
  std::vector<std::vector<GraphNodeId>>
  strongly_connected_components () const
  {
    std::unordered_set<GraphNodeId> seen;
    std::vector<GraphNodeId> order;
    for (auto root : nodes ())
      {
        if (seen.contains (root))
          continue;
        std::vector<std::pair<GraphNodeId, bool>> pending{ { root, false } };
        while (!pending.empty ())
          {
            auto [id, expanded] = pending.back ();
            pending.pop_back ();
            if (expanded)
              {
                order.push_back (id);
                continue;
              }
            if (!seen.insert (id).second)
              continue;
            pending.emplace_back (id, true);
            auto children = successors (id);
            for (auto child = children.rbegin (); child != children.rend ();
                 ++child)
              pending.emplace_back (*child, false);
          }
      }
    seen.clear ();
    std::vector<std::vector<GraphNodeId>> result;
    for (auto root = order.rbegin (); root != order.rend (); ++root)
      {
        if (!seen.insert (*root).second)
          continue;
        std::vector<GraphNodeId> component{ *root };
        for (std::size_t index = 0; index < component.size (); ++index)
          for (auto parent : predecessors (component[index]))
            if (seen.insert (parent).second)
              component.push_back (parent);
        result.push_back (std::move (component));
      }
    return result;
  }
  template <class NodeLabel, class EdgeLabel>
  std::string
  to_dot (NodeLabel node_label, EdgeLabel edge_label,
          std::string_view name = "G") const
  {
    std::string result = "digraph " + dot_quote (name) + " {\n";
    for (auto id : nodes ())
      result += "  n" + std::to_string (id)
                + " [label=" + dot_quote (node_label (value (id))) + "];\n";
    for (auto id : edges ())
      {
        const auto &link = edge (id);
        result += "  n" + std::to_string (link.source) + " -> n"
                  + std::to_string (link.target)
                  + " [label=" + dot_quote (edge_label (link.value)) + "];\n";
      }
    return result + "}\n";
  }
  std::string
  to_dot (std::string_view name = "G") const
  {
    auto label = [] (const auto &value)
      {
        std::ostringstream stream;
        stream << value;
        return stream.str ();
      };
    return to_dot (label, label, name);
  }
};

struct Term
{
  std::string symbol;
  std::vector<Term> arguments;
  bool is_variable = false;
  static Term
  variable (std::string name)
  {
    if (name.empty ()
        || name.find_first_of (" \t\r\n()\";\\?") != std::string::npos)
      throw std::invalid_argument ("invalid term variable name");
    for (unsigned char character : name)
      if (character <= 32 || character == 127)
        throw std::invalid_argument ("invalid term variable name");
    return { std::move (name), {}, true };
  }
  static Term
  function (std::string symbol, std::vector<Term> arguments = {})
  {
    return { std::move (symbol), std::move (arguments), false };
  }
  bool operator== (const Term &) const = default;
  void
  validate () const
  {
    if (is_variable)
      {
        variable (symbol);
        if (!arguments.empty ())
          throw std::invalid_argument ("variable cannot have arguments");
      }
    for (const auto &child : arguments)
      child.validate ();
  }
  std::unordered_set<std::string>
  variables () const
  {
    std::unordered_set<std::string> result;
    if (is_variable)
      result.insert (symbol);
    for (const auto &child : arguments)
      {
        auto names = child.variables ();
        result.insert (names.begin (), names.end ());
      }
    return result;
  }
  bool
  ground () const
  {
    return variables ().empty ();
  }
  std::size_t
  size () const
  {
    std::size_t result = 1;
    for (const auto &child : arguments)
      result += child.size ();
    return result;
  }
  const Term &
  at (std::span<const std::size_t> position) const
  {
    const Term *result = this;
    for (auto index : position)
      result = &result->arguments.at (index);
    return *result;
  }
  Term
  replaced (std::span<const std::size_t> position,
            const Term &replacement) const
  {
    if (position.empty ())
      return replacement;
    Term result = *this;
    result.arguments.at (position.front ())
        = arguments.at (position.front ())
              .replaced (position.subspan (1), replacement);
    return result;
  }
  SExpr
  sexpr () const
  {
    validate ();
    if (is_variable)
      return SExpr::atom ("?" + symbol);
    auto head
        = SExpr::atom (symbol, !symbol.empty () && symbol.front () == '?');
    if (arguments.empty ())
      return head;
    std::vector<SExpr> items{ head };
    for (const auto &child : arguments)
      items.push_back (child.sexpr ());
    return SExpr::list (std::move (items));
  }
  std::string
  dump () const
  {
    return sexpr ().dump ();
  }
};

inline Term
term_from_sexpr (const SExpr &expression)
{
  if (expression.is_atom)
    {
      if (!expression.quoted && !expression.text.empty ()
          && expression.text.front () == '?')
        return Term::variable (expression.text.substr (1));
      return Term::function (expression.text);
    }
  if (expression.items.empty () || !expression.items.front ().is_atom
      || (!expression.items.front ().quoted
          && !expression.items.front ().text.empty ()
          && expression.items.front ().text.front () == '?'))
    throw std::invalid_argument ("term requires a literal function symbol");
  std::vector<Term> arguments;
  for (std::size_t index = 1; index < expression.items.size (); ++index)
    arguments.push_back (term_from_sexpr (expression.items[index]));
  return Term::function (expression.items.front ().text,
                         std::move (arguments));
}
inline Term
parse_term (std::string_view source)
{
  return term_from_sexpr (parse_sexpr (source));
}

using TermSubstitution = std::unordered_map<std::string, Term>;

inline std::optional<TermSubstitution>
match_term (const Term &pattern, const Term &subject)
{
  pattern.validate ();
  subject.validate ();
  TermSubstitution bindings;
  std::function<bool (const Term &, const Term &)> match
      = [&] (const Term &current, const Term &value)
    {
      if (current.is_variable)
        {
          auto [entry, inserted] = bindings.emplace (current.symbol, value);
          return inserted || entry->second == value;
        }
      if (value.is_variable || current.symbol != value.symbol
          || current.arguments.size () != value.arguments.size ())
        return false;
      for (std::size_t index = 0; index < current.arguments.size (); ++index)
        if (!match (current.arguments[index], value.arguments[index]))
          return false;
      return true;
    };
  if (!match (pattern, subject))
    return std::nullopt;
  return bindings;
}

inline Term
substitute (const Term &term, const TermSubstitution &bindings)
{
  if (term.is_variable)
    {
      auto found = bindings.find (term.symbol);
      return found == bindings.end () ? term : found->second;
    }
  Term result = term;
  for (auto &child : result.arguments)
    child = substitute (child, bindings);
  return result;
}

inline std::optional<TermSubstitution>
unify_terms (Term left, Term right)
{
  left.validate ();
  right.validate ();
  TermSubstitution bindings;
  std::vector<std::pair<Term, Term>> pending{ { std::move (left),
                                                std::move (right) } };
  while (!pending.empty ())
    {
      auto [first, second] = std::move (pending.back ());
      pending.pop_back ();
      first = substitute (first, bindings);
      second = substitute (second, bindings);
      if (first == second)
        continue;
      if (!first.is_variable && second.is_variable)
        std::swap (first, second);
      if (first.is_variable)
        {
          if (second.variables ().contains (first.symbol))
            return std::nullopt;
          TermSubstitution binding{ { first.symbol, second } };
          for (auto &entry : bindings)
            entry.second = substitute (entry.second, binding);
          bindings[first.symbol] = second;
        }
      else
        {
          if (first.symbol != second.symbol
              || first.arguments.size () != second.arguments.size ())
            return std::nullopt;
          for (std::size_t index = 0; index < first.arguments.size (); ++index)
            pending.emplace_back (first.arguments[index],
                                  second.arguments[index]);
        }
    }
  return bindings;
}

struct TermRule
{
  std::string name;
  Term lhs, rhs;
  void
  validate () const
  {
    lhs.validate ();
    rhs.validate ();
    if (lhs.is_variable)
      throw std::invalid_argument ("rewrite left side cannot be a variable");
    auto available = lhs.variables ();
    for (const auto &variable : rhs.variables ())
      if (!available.contains (variable))
        throw std::invalid_argument ("unbound rewrite variable");
  }
};
inline TermRule
term_rule (std::string_view source)
{
  auto parsed = sexpr_rule (source);
  TermRule result{ parsed.name, term_from_sexpr (parsed.lhs),
                   term_from_sexpr (parsed.rhs) };
  result.validate ();
  return result;
}
enum class RewriteStrategy
{
  Outermost,
  Innermost
};
enum class ReductionStop
{
  NormalForm,
  StepLimit
};
struct TermRewriteStep
{
  Term term;
  std::size_t rule_index;
  std::vector<std::size_t> position;
};
struct TermReductionResult
{
  Term term;
  std::size_t steps;
  ReductionStop stop;
  bool
  normal_form () const
  {
    return stop == ReductionStop::NormalForm;
  }
};

class TermRewriteSystem
{
  std::vector<TermRule> rules_;

public:
  void
  add_rule (TermRule rule)
  {
    rule.validate ();
    rules_.push_back (std::move (rule));
  }
  void
  add_rule (std::string_view source)
  {
    add_rule (term_rule (source));
  }
  const std::vector<TermRule> &
  rules () const
  {
    return rules_;
  }
  std::optional<TermRewriteStep>
  rewrite_once (const Term &term,
                RewriteStrategy strategy = RewriteStrategy::Outermost) const
  {
    term.validate ();
    std::vector<std::size_t> position;
    std::optional<TermRewriteStep> result;
    auto at_root = [&] (const Term &current)
      {
        for (std::size_t index = 0; index < rules_.size (); ++index)
          if (auto bindings = match_term (rules_[index].lhs, current))
            {
              auto replacement = substitute (rules_[index].rhs, *bindings);
              result = TermRewriteStep{ term.replaced (position, replacement),
                                        index, position };
              return true;
            }
        return false;
      };
    std::function<bool (const Term &)> visit = [&] (const Term &current)
      {
        if (strategy == RewriteStrategy::Outermost && at_root (current))
          return true;
        for (std::size_t index = 0; index < current.arguments.size (); ++index)
          {
            position.push_back (index);
            if (visit (current.arguments[index]))
              return true;
            position.pop_back ();
          }
        return strategy == RewriteStrategy::Innermost && at_root (current);
      };
    visit (term);
    return result;
  }
  TermReductionResult
  normalize (Term term, std::size_t max_steps = 1000,
             RewriteStrategy strategy = RewriteStrategy::Outermost) const
  {
    std::size_t steps = 0;
    while (auto next = rewrite_once (term, strategy))
      {
        if (steps == max_steps)
          return { std::move (term), steps, ReductionStop::StepLimit };
        term = std::move (next->term);
        ++steps;
      }
    return { std::move (term), steps, ReductionStop::NormalForm };
  }
};

struct TermGraphLabel
{
  std::string symbol;
  bool is_variable = false;
  bool operator== (const TermGraphLabel &) const = default;
};
struct GraphRewriteStep
{
  GraphNodeId root, redex, replacement;
  std::size_t rule_index;
};
struct GraphReductionResult
{
  GraphNodeId root;
  std::size_t steps;
  ReductionStop stop;
  bool
  normal_form () const
  {
    return stop == ReductionStop::NormalForm;
  }
};

class TermGraph
{
  DirectedGraph<TermGraphLabel, std::size_t> graph_;
  using Bindings = std::unordered_map<std::string, GraphNodeId>;
  static std::string
  node_key (const TermGraphLabel &label,
            const std::vector<GraphNodeId> &children)
  {
    std::string key = (label.is_variable ? "v" : "f")
                      + std::to_string (label.symbol.size ()) + ":"
                      + label.symbol;
    for (auto child : children)
      key += ":" + std::to_string (child);
    return key;
  }
  bool
  equal_nodes (GraphNodeId left, GraphNodeId right) const
  {
    std::unordered_map<GraphNodeId, std::unordered_set<GraphNodeId>> seen;
    std::vector<std::pair<GraphNodeId, GraphNodeId>> pending{ { left,
                                                                right } };
    while (!pending.empty ())
      {
        auto [first, second] = pending.back ();
        pending.pop_back ();
        if (first == second || !seen[first].insert (second).second)
          continue;
        if (graph_.value (first) != graph_.value (second))
          return false;
        auto first_children = graph_.successors (first),
             second_children = graph_.successors (second);
        if (first_children.size () != second_children.size ())
          return false;
        for (std::size_t index = 0; index < first_children.size (); ++index)
          pending.emplace_back (first_children[index], second_children[index]);
      }
    return true;
  }
  bool
  match (const Term &pattern, GraphNodeId id, Bindings &bindings) const
  {
    if (pattern.is_variable)
      {
        auto [entry, inserted] = bindings.emplace (pattern.symbol, id);
        return inserted || equal_nodes (entry->second, id);
      }
    auto label = graph_.value (id);
    auto children = graph_.successors (id);
    if (label.is_variable || label.symbol != pattern.symbol
        || children.size () != pattern.arguments.size ())
      return false;
    for (std::size_t index = 0; index < children.size (); ++index)
      if (!match (pattern.arguments[index], children[index], bindings))
        return false;
    return true;
  }
  GraphNodeId
  instantiate (const Term &term, const Bindings &bindings)
  {
    if (term.is_variable)
      return bindings.at (term.symbol);
    std::vector<GraphNodeId> children;
    for (const auto &child : term.arguments)
      children.push_back (instantiate (child, bindings));
    return add_node (term.symbol, children);
  }
  struct Candidate
  {
    GraphNodeId id;
    std::size_t rule;
    Bindings bindings;
  };
  std::optional<Candidate>
  find (GraphNodeId root, const TermRewriteSystem &system,
        RewriteStrategy strategy) const
  {
    for (auto id :
         graph_.depth_first (root, strategy == RewriteStrategy::Innermost))
      for (std::size_t index = 0; index < system.rules ().size (); ++index)
        {
          Bindings bindings;
          if (match (system.rules ()[index].lhs, id, bindings))
            return Candidate{ id, index, std::move (bindings) };
        }
    return std::nullopt;
  }
  GraphRewriteStep
  apply (GraphNodeId root, const TermRewriteSystem &system,
         const Candidate &candidate)
  {
    auto replacement = instantiate (system.rules ()[candidate.rule].rhs,
                                    candidate.bindings);
    graph_.redirect (candidate.id, replacement);
    graph_.remove_node (candidate.id);
    return { root == candidate.id ? replacement : root, candidate.id,
             replacement, candidate.rule };
  }

public:
  const DirectedGraph<TermGraphLabel, std::size_t> &
  graph () const
  {
    return graph_;
  }
  GraphNodeId
  add_node (std::string symbol, const std::vector<GraphNodeId> &children = {})
  {
    for (auto child : children)
      graph_.value (child);
    auto id = graph_.add_node ({ std::move (symbol), false });
    for (std::size_t index = 0; index < children.size (); ++index)
      graph_.add_edge (id, children[index], index);
    return id;
  }
  GraphNodeId
  add (const Term &term, bool share = true)
  {
    term.validate ();
    std::unordered_map<std::string, GraphNodeId> interned;
    if (share)
      for (auto id : graph_.nodes ())
        interned.emplace (node_key (graph_.value (id), graph_.successors (id)),
                          id);
    std::function<GraphNodeId (const Term &)> insert
        = [&] (const Term &current)
      {
        std::vector<GraphNodeId> children;
        for (const auto &child : current.arguments)
          children.push_back (insert (child));
        TermGraphLabel label{ current.symbol, current.is_variable };
        auto key = share ? node_key (label, children) : std::string{};
        if (share)
          if (auto found = interned.find (key); found != interned.end ())
            return found->second;
        auto id = graph_.add_node (label);
        for (std::size_t index = 0; index < children.size (); ++index)
          graph_.add_edge (id, children[index], index);
        if (share)
          interned.emplace (std::move (key), id);
        return id;
      };
    return insert (term);
  }
  GraphNodeId
  add (std::string_view source, bool share = true)
  {
    return add (parse_term (source), share);
  }
  Term
  to_term (GraphNodeId root) const
  {
    auto label = graph_.value (root);
    if (label.is_variable)
      return Term::variable (label.symbol);
    std::vector<Term> arguments;
    for (auto child : graph_.successors (root))
      arguments.push_back (to_term (child));
    return Term::function (label.symbol, std::move (arguments));
  }
  std::optional<GraphRewriteStep>
  rewrite_once (GraphNodeId root, const TermRewriteSystem &system,
                RewriteStrategy strategy = RewriteStrategy::Outermost)
  {
    auto candidate = find (root, system, strategy);
    if (!candidate)
      return std::nullopt;
    return apply (root, system, *candidate);
  }
  GraphReductionResult
  reduce (GraphNodeId root, const TermRewriteSystem &system,
          std::size_t max_steps = 1000,
          RewriteStrategy strategy = RewriteStrategy::Outermost)
  {
    std::size_t steps = 0;
    while (auto candidate = find (root, system, strategy))
      {
        if (steps == max_steps)
          return { root, steps, ReductionStop::StepLimit };
        root = apply (root, system, *candidate).root;
        ++steps;
      }
    return { root, steps, ReductionStop::NormalForm };
  }
  void
  collect_garbage (const std::vector<GraphNodeId> &roots)
  {
    std::unordered_set<GraphNodeId> reachable;
    for (auto root : roots)
      {
        auto visited = graph_.depth_first (root);
        reachable.insert (visited.begin (), visited.end ());
      }
    for (auto id : graph_.nodes ())
      if (!reachable.contains (id))
        graph_.remove_node (id);
  }
  std::string
  to_dot (std::string_view name = "TermGraph") const
  {
    return graph_.to_dot (
        [] (const TermGraphLabel &label)
          { return label.is_variable ? "?" + label.symbol : label.symbol; },
        [] (std::size_t index) { return std::to_string (index); }, name);
  }
};

} // namespace dsl

// ============================================================
//  Language front-end facilities: spans, tokens, diagnostics, REPL
// ============================================================
//
// Purely additive. These facilities are generic: any LibDSL-based language
// can use them. MetaML (MetaML.hpp) is the first consumer.
//
//   dsl::Span / dsl::Trivia / dsl::BasicToken<Kind> / dsl::SourceMap
//   dsl::Diagnostic / dsl::DiagnosticBag / dsl::render_diagnostic
//   dsl::repl::Session<Language>   (also reachable as libdsl::repl::Session)
//
// A REPL Language policy provides:
//   using Program = ...; using Value = ...;
//   dsl::repl::ParseResult<Program> parse(std::string_view source);
//   dsl::Result<Value, std::vector<dsl::Diagnostic>> eval(Program&);
//   std::string format(const Value&);            // "" prints nothing
//   std::string format_error(const dsl::Diagnostic&);

#include <iostream>

namespace dsl
{

/// Half-open byte range [begin, end) plus the 1-based line/column of begin.
struct Span
{
  std::size_t begin = 0;
  std::size_t end = 0;
  std::size_t line = 1;
  std::size_t column = 1;
  std::string file{};
  bool operator== (const Span &) const = default;
};

/// Span covering both a and b (a must start first).
inline Span
merge_spans (const Span &a, const Span &b)
{
  Span s = a;
  if (b.end > s.end)
    s.end = b.end;
  return s;
}

/// Summary of the trivia (whitespace/comments) preceding a token.
struct Trivia
{
  bool space_before = false;   ///< any whitespace or comment precedes
  bool newline_before = false; ///< a line break (or start of input) precedes
};

/// Generic token: a language-defined kind, its exact text and location.
template <class Kind> struct BasicToken
{
  Kind kind{};
  std::string text{};
  Span span{};
  Trivia trivia{};
};
using Token = BasicToken<int>;

/// Maps byte offsets to lines/columns and retrieves source lines.
class SourceMap
{
public:
  SourceMap () : SourceMap (std::string_view{}) {}
  explicit SourceMap (std::string_view text) : text_ (text)
  {
    starts_.push_back (0);
    for (std::size_t i = 0; i < text.size (); ++i)
      if (text[i] == '\n')
        starts_.push_back (i + 1);
  }
  std::pair<std::size_t, std::size_t>
  line_column (std::size_t offset) const
  {
    offset = std::min (offset, text_.size ());
    auto it = std::upper_bound (starts_.begin (), starts_.end (), offset);
    std::size_t line = static_cast<std::size_t> (it - starts_.begin ());
    if (line == 0)
      line = 1;
    return { line, offset - starts_[line - 1] + 1 };
  }
  std::string_view
  line_text (std::size_t line) const
  {
    if (line == 0 || line > starts_.size ())
      return {};
    std::size_t b = starts_[line - 1];
    std::size_t e = b;
    while (e < text_.size () && text_[e] != '\n' && text_[e] != '\r')
      ++e;
    return text_.substr (b, e - b);
  }
  std::size_t
  line_count () const
  {
    return starts_.size ();
  }

private:
  std::string_view text_{};
  std::vector<std::size_t> starts_{};
};

enum class Severity
{
  Error,
  Warning,
  Note,
  Hint
};

inline std::string
severity_name (Severity s)
{
  switch (s)
    {
    case Severity::Error:
      return "error";
    case Severity::Warning:
      return "warning";
    case Severity::Note:
      return "note";
    case Severity::Hint:
      return "hint";
    }
  return "error";
}

struct DiagnosticLabel
{
  Span span{};
  std::string label{};
};

/// Structured fix enabling `--fix`: replace primary_span by `edit`.
struct DiagnosticFix
{
  std::string description{};
  std::string edit{};
};

struct Diagnostic
{
  Severity severity = Severity::Error;
  std::string code{};    ///< e.g. "M0301"
  std::string message{}; ///< single line, user-facing
  Span primary_span{};
  std::vector<DiagnosticLabel> secondary_spans{};
  std::optional<DiagnosticFix> fix{};
  std::vector<std::string> suggestions{}; ///< suggested-fix list (prose)

  /// "error[M0301]: message"
  std::string
  headline () const
  {
    std::string out = severity_name (severity);
    if (!code.empty ())
      out += "[" + code + "]";
    return out + ": " + message;
  }
};

/// Renders a diagnostic with location, source excerpt and caret markers.
inline std::string
render_diagnostic (const Diagnostic &d, std::string_view source = {})
{
  std::string out = d.headline () + "\n";
  const Span &s = d.primary_span;
  std::string file = s.file.empty () ? std::string ("<input>") : s.file;
  out += " --> " + file + ":" + std::to_string (s.line) + ":"
         + std::to_string (s.column) + "\n";
  if (!source.empty ())
    {
      SourceMap map (source);
      auto text = map.line_text (s.line);
      if (!text.empty () || s.line <= map.line_count ())
        {
          std::string num = std::to_string (s.line);
          std::string pad (num.size (), ' ');
          out += pad + " |\n";
          out += num + " | " + std::string (text) + "\n";
          std::size_t width = 1;
          if (s.end > s.begin)
            width = s.end - s.begin;
          std::size_t col = s.column > 0 ? s.column - 1 : 0;
          if (col > text.size ())
            col = text.size ();
          if (col + width > text.size () && text.size () > col)
            width = text.size () - col;
          if (width == 0)
            width = 1;
          out += pad + " | " + std::string (col, ' ')
                 + std::string (width, '^') + "\n";
        }
    }
  for (const auto &l : d.secondary_spans)
    out += " = note: " + l.label + " (" + std::to_string (l.span.line) + ":"
           + std::to_string (l.span.column) + ")\n";
  for (const auto &sug : d.suggestions)
    out += " = help: " + sug + "\n";
  if (d.fix)
    out += " = fix: " + d.fix->description + "\n";
  return out;
}

/// Collects diagnostics; warnings can be disabled by code.
class DiagnosticBag
{
public:
  Diagnostic &
  report (Diagnostic d)
  {
    items_.push_back (std::move (d));
    return items_.back ();
  }
  Diagnostic &
  error (std::string code, std::string message, Span span = {})
  {
    return report ({ Severity::Error, std::move (code), std::move (message),
                     std::move (span) });
  }
  /// Returns nullptr when the warning code is disabled.
  Diagnostic *
  warning (std::string code, std::string message, Span span = {})
  {
    if (is_disabled (code))
      return nullptr;
    return &report ({ Severity::Warning, std::move (code), std::move (message),
                      std::move (span) });
  }
  void
  disable (std::string code)
  {
    if (!is_disabled (code))
      disabled_.push_back (std::move (code));
  }
  bool
  is_disabled (std::string_view code) const
  {
    return std::find (disabled_.begin (), disabled_.end (), code)
           != disabled_.end ();
  }
  const std::vector<std::string> &
  disabled () const
  {
    return disabled_;
  }
  bool
  has_errors () const
  {
    for (const auto &d : items_)
      if (d.severity == Severity::Error)
        return true;
    return false;
  }
  std::size_t
  error_count () const
  {
    std::size_t n = 0;
    for (const auto &d : items_)
      n += d.severity == Severity::Error;
    return n;
  }
  bool
  empty () const
  {
    return items_.empty ();
  }
  const std::vector<Diagnostic> &
  items () const
  {
    return items_;
  }
  /// Deterministic order: by file, then offset; ties keep report order.
  std::vector<Diagnostic>
  sorted () const
  {
    auto out = items_;
    std::stable_sort (out.begin (), out.end (),
                      [] (const Diagnostic &a, const Diagnostic &b)
                        {
                          if (a.primary_span.file != b.primary_span.file)
                            return a.primary_span.file < b.primary_span.file;
                          return a.primary_span.begin < b.primary_span.begin;
                        });
    return out;
  }
  void
  merge (const DiagnosticBag &other)
  {
    for (const auto &d : other.items_)
      items_.push_back (d);
  }
  void
  clear ()
  {
    items_.clear ();
  }

private:
  std::vector<Diagnostic> items_{};
  std::vector<std::string> disabled_{};
};

namespace repl
{

enum class Outcome
{
  Ok,
  Err,
  Incomplete,
  Quit
};

inline std::string
outcome_name (Outcome o)
{
  switch (o)
    {
    case Outcome::Ok:
      return "Ok";
    case Outcome::Err:
      return "Err";
    case Outcome::Incomplete:
      return "Incomplete";
    case Outcome::Quit:
      return "Quit";
    }
  return "Ok";
}

using Suggestions = std::vector<std::string>;

enum class ParseStatus
{
  Ok,
  Err,
  Incomplete
};

template <class Program> struct ParseResult
{
  ParseStatus status = ParseStatus::Ok;
  std::optional<Program> program{};
  std::vector<Diagnostic> diagnostics{};

  static ParseResult
  ok (Program p)
  {
    ParseResult r;
    r.program = std::move (p);
    return r;
  }
  static ParseResult
  err (std::vector<Diagnostic> d)
  {
    ParseResult r;
    r.status = ParseStatus::Err;
    r.diagnostics = std::move (d);
    return r;
  }
  static ParseResult
  incomplete (std::vector<Diagnostic> d = {})
  {
    ParseResult r;
    r.status = ParseStatus::Incomplete;
    r.diagnostics = std::move (d);
    return r;
  }
};

/// Reads one line given a prompt; nullopt on end of input.
using LineReader
    = std::function<std::optional<std::string> (const std::string &prompt)>;

/**
 * @brief Generic, reusable read-eval-print session.
 *
 * Owns the multi-line buffer, directive dispatch (`#name arg` at the start
 * of a form), history, completion and the outcome of the last submission.
 * All language behaviour comes from the Language policy.
 */
template <typename Language> class Session
{
public:
  using DirectiveFn = std::function<void (Session &, std::string_view)>;

  explicit Session (Language &lang) : lang_ (lang), out_ (&std::cout) {}
  Session (Language &lang, std::ostream &out) : lang_ (lang), out_ (&out) {}

  Language &
  language ()
  {
    return lang_;
  }
  std::ostream &
  out ()
  {
    return *out_;
  }
  void
  set_output (std::ostream &out)
  {
    out_ = &out;
  }

  /// Feeds one physical line (without its newline).
  void
  feed (std::string_view line)
  {
    if (buffer_.empty ())
      {
        auto t = trim (line);
        if (t.empty ())
          {
            outcome_ = Outcome::Ok;
            return;
          }
        if (is_directive (t))
          {
            run_directive (t);
            return;
          }
      }
    else
      {
        auto t = trim (line);
        if (t == "#reset")
          {
            buffer_.clear ();
            outcome_ = Outcome::Ok;
            return;
          }
        if (t == "#quit")
          {
            buffer_.clear ();
            outcome_ = Outcome::Quit;
            quit_ = true;
            return;
          }
      }
    buffer_ += line;
    buffer_ += '\n';
    submit (false);
  }

  /// Feeds a complete chunk (several lines) as one submission.
  void
  feed_multiline (std::string_view chunk)
  {
    if (buffer_.empty ())
      {
        auto t = trim (chunk);
        if (t.empty ())
          {
            outcome_ = Outcome::Ok;
            return;
          }
        if (is_directive (t) && t.find ('\n') == std::string_view::npos)
          {
            run_directive (t);
            return;
          }
      }
    buffer_ += chunk;
    if (buffer_.empty () || buffer_.back () != '\n')
      buffer_ += '\n';
    submit (false);
  }

  /// Signals end of input: a pending incomplete form becomes an error.
  void
  finish ()
  {
    if (!buffer_.empty ())
      submit (true);
  }

  Outcome
  result () const
  {
    return outcome_;
  }
  bool
  pending () const
  {
    return !buffer_.empty ();
  }
  const std::string &
  buffer () const
  {
    return buffer_;
  }
  void
  reset ()
  {
    buffer_.clear ();
    outcome_ = Outcome::Ok;
  }
  bool
  quit_requested () const
  {
    return quit_;
  }
  void
  request_quit ()
  {
    quit_ = true;
    outcome_ = Outcome::Quit;
  }
  std::size_t
  error_count () const
  {
    return errors_;
  }
  void
  mark_error ()
  {
    ++errors_;
    outcome_ = Outcome::Err;
  }

  void
  set_prompts (std::string primary, std::string continuation)
  {
    primary_ = std::move (primary);
    continuation_ = std::move (continuation);
  }
  const std::string &
  prompt () const
  {
    return buffer_.empty () ? primary_ : continuation_;
  }

  void
  register_directive (std::string name, std::string help, DirectiveFn fn)
  {
    for (auto &d : directives_)
      if (d.name == name)
        {
          d.help = std::move (help);
          d.fn = std::move (fn);
          return;
        }
    directives_.push_back (
        { std::move (name), std::move (help), std::move (fn) });
  }
  std::vector<std::string>
  directive_names () const
  {
    std::vector<std::string> names{ "help", "quit" };
    for (const auto &d : directives_)
      names.push_back (d.name);
    std::sort (names.begin (), names.end ());
    names.erase (std::unique (names.begin (), names.end ()), names.end ());
    return names;
  }
  /// Code used when an unknown directive is entered.
  void
  set_unknown_directive_code (std::string code)
  {
    unknown_code_ = std::move (code);
  }

  void
  print_help ()
  {
    out () << "Directives:\n";
    out () << "  #help            show this help\n";
    out () << "  #quit            leave the session\n";
    auto sorted = directives_;
    std::sort (sorted.begin (), sorted.end (),
               [] (const auto &a, const auto &b) { return a.name < b.name; });
    for (const auto &d : sorted)
      {
        if (d.name == "help" || d.name == "quit")
          continue;
        std::string head = "  #" + d.name;
        if (head.size () < 19)
          head += std::string (19 - head.size (), ' ');
        else
          head += ' ';
        out () << head << d.help << "\n";
      }
  }

  void
  set_completion (std::function<Suggestions (std::string_view)> cb)
  {
    completion_ = std::move (cb);
  }
  /// Completion candidates for `prefix` (directives when it starts with '#').
  Suggestions
  complete (std::string_view prefix) const
  {
    Suggestions out;
    if (!prefix.empty () && prefix.front () == '#')
      {
        for (const auto &n : directive_names ())
          if (n.compare (0, prefix.size () - 1, prefix.substr (1)) == 0)
            out.push_back ("#" + n);
        return out;
      }
    if (completion_)
      out = completion_ (prefix);
    std::sort (out.begin (), out.end ());
    out.erase (std::unique (out.begin (), out.end ()), out.end ());
    return out;
  }

  void
  add_history (std::string line)
  {
    if (line.empty () || (!history_.empty () && history_.back () == line))
      return;
    history_.push_back (std::move (line));
  }
  const std::vector<std::string> &
  history () const
  {
    return history_;
  }
  bool
  load_history (const std::string &path)
  {
    std::ifstream in (path);
    if (!in)
      return false;
    std::string line;
    while (std::getline (in, line))
      add_history (line);
    return true;
  }
  bool
  save_history (const std::string &path, std::size_t keep = 1000) const
  {
    std::ofstream o (path, std::ios::trunc);
    if (!o)
      return false;
    std::size_t start = history_.size () > keep ? history_.size () - keep : 0;
    for (std::size_t i = start; i < history_.size (); ++i)
      o << history_[i] << "\n";
    return true;
  }

  /**
   * @brief Runs the loop until end of input or #quit.
   * @param interactive print prompts (TTY) and record history.
   * @param reader optional line reader (e.g. GNU Readline); it shows the
   *        prompt itself.
   * @return number of submissions that produced errors.
   */
  std::size_t
  run (std::istream &in, bool interactive, LineReader reader = {})
  {
    while (!quit_)
      {
        std::optional<std::string> line;
        if (reader)
          line = reader (interactive ? prompt () : std::string ());
        else
          {
            if (interactive)
              out () << prompt () << std::flush;
            std::string l;
            if (std::getline (in, l))
              line = std::move (l);
          }
        if (!line)
          break;
        if (!line->empty () && line->back () == '\r')
          line->pop_back ();
        if (interactive)
          add_history (*line);
        feed (*line);
        out () << std::flush;
      }
    if (!quit_)
      finish ();
    out () << std::flush;
    return errors_;
  }

private:
  struct Directive
  {
    std::string name;
    std::string help;
    DirectiveFn fn;
  };

  static std::string_view
  trim (std::string_view s)
  {
    while (!s.empty ()
           && (s.front () == ' ' || s.front () == '\t' || s.front () == '\r'
               || s.front () == '\n'))
      s.remove_prefix (1);
    while (!s.empty ()
           && (s.back () == ' ' || s.back () == '\t' || s.back () == '\r'
               || s.back () == '\n'))
      s.remove_suffix (1);
    return s;
  }
  static bool
  is_ident (char c)
  {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
  }
  static bool
  is_directive (std::string_view t)
  {
    return t.size () >= 2 && t[0] == '#' && is_ident (t[1]);
  }

  void
  run_directive (std::string_view t)
  {
    std::size_t i = 1;
    while (i < t.size () && (is_ident (t[i]) || (t[i] >= '0' && t[i] <= '9')))
      ++i;
    std::string name (t.substr (1, i - 1));
    auto arg = trim (t.substr (i));
    outcome_ = Outcome::Ok;
    for (auto &d : directives_)
      if (d.name == name)
        {
          d.fn (*this, arg);
          return;
        }
    if (name == "quit")
      {
        request_quit ();
        return;
      }
    if (name == "help")
      {
        print_help ();
        return;
      }
    Diagnostic diag;
    diag.code = unknown_code_;
    diag.message = "unknown directive `#" + name + "`; try `#help`";
    diag.primary_span.file = "<directive>";
    out () << lang_.format_error (diag);
    mark_error ();
  }

  void
  submit (bool at_eof)
  {
    auto parsed = lang_.parse (buffer_);
    if (parsed.status == ParseStatus::Incomplete && !at_eof)
      {
        outcome_ = Outcome::Incomplete;
        return;
      }
    std::string source = std::move (buffer_);
    buffer_.clear ();
    if (parsed.status != ParseStatus::Ok || !parsed.program)
      {
        for (const auto &d : parsed.diagnostics)
          out () << lang_.format_error (d);
        mark_error ();
        return;
      }
    auto r = lang_.eval (*parsed.program);
    if (r.is_err ())
      {
        for (const auto &d : r.unwrap_err ())
          out () << lang_.format_error (d);
        mark_error ();
        return;
      }
    outcome_ = Outcome::Ok;
    auto text = lang_.format (r.unwrap ());
    if (!text.empty ())
      {
        out () << text;
        if (text.back () != '\n')
          out () << '\n';
      }
  }

  Language &lang_;
  std::ostream *out_;
  std::string buffer_{};
  Outcome outcome_ = Outcome::Ok;
  bool quit_ = false;
  std::size_t errors_ = 0;
  std::string primary_ = "> ";
  std::string continuation_ = ".. ";
  std::string unknown_code_ = "R0001";
  std::vector<Directive> directives_{};
  std::vector<std::string> history_{};
  std::function<Suggestions (std::string_view)> completion_{};
};

} // namespace repl
} // namespace dsl

/// The toolkit is also reachable as `libdsl` (AGENTS.md naming).
namespace libdsl = dsl;

// ============================================================
// MuLL: a small embeddable language. No process-global interpreter state.
// Packages live in mull/stdlib and native package bindings in mull/native.
// ============================================================
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>

namespace mull
{

// Keep this snapshot in sync with rwbank/mull.sexpr so standalone copies of
// LibDSL.hpp need neither another header nor a runtime file lookup.
inline constexpr std::string_view defaultGraphRules = R"MULL_RW(; Directed MuLL AST reductions. Run language validation before reduction.
; Short-circuit operators return operand values and evaluate only the chosen
; right operand. Preserve evaluation of every operand that can have effects.
; Do not reassociate arithmetic: MuLL numbers use finite IEEE binary64.
(rewrite true-and
  (binary "and" (names) ?site (literal "true" (names) ?left) ?right)
  ?right)
(rewrite false-and
  (binary "and" (names) ?site (literal "false" (names) ?left) ?right)
  (literal "false" (names) ?site))
(rewrite nil-and
  (binary "and" (names) ?site (literal "nil" (names) ?left) ?right)
  (literal "nil" (names) ?site))
(rewrite true-or
  (binary "or" (names) ?site (literal "true" (names) ?left) ?right)
  (literal "true" (names) ?site))
(rewrite false-or
  (binary "or" (names) ?site (literal "false" (names) ?left) ?right)
  ?right)
(rewrite nil-or
  (binary "or" (names) ?site (literal "nil" (names) ?left) ?right)
  ?right)
(rewrite positive-number
  (unary "+" (names) ?site (number ?value (names) ?origin))
  (number ?value (names) ?origin))
(rewrite not-true
  (unary "not" (names) ?site (literal "true" (names) ?origin))
  (literal "false" (names) ?site))
(rewrite not-false
  (unary "not" (names) ?site (literal "false" (names) ?origin))
  (literal "true" (names) ?site))
(rewrite not-nil
  (unary "not" (names) ?site (literal "nil" (names) ?origin))
  (literal "true" (names) ?site))
)MULL_RW";

class GraphRewrite
{
  static constexpr std::size_t maxRuleBytes = 1024 * 1024;
  // A MuLL AST may be 512 nodes deep, plus the (site line column) entries.
  static constexpr std::size_t maxDepth = 514;
  struct RuleBank
  {
    dsl::TermRewriteSystem system;
    std::string source;
  };
  RuleBank bank_;

  // TermGraph expects first-order terms. Distinguish atoms from application
  // heads and quoted data from bare symbols, including zero-argument lists.
  static dsl::Term
  encode (const dsl::SExpr &expression, bool pattern, std::size_t depth,
          std::size_t &weight)
  {
    if (depth > maxDepth)
      throw std::invalid_argument ("graph term nesting limit exceeded");
    if (pattern && dsl::is_pattern_variable (expression))
      return dsl::Term::variable (expression.text.substr (1));
    if (expression.is_atom)
      {
        weight += 1 + expression.text.size ();
        return dsl::Term::function (
            (expression.quoted ? "q" : "a") + expression.text);
      }

    weight += 1;
    std::string symbol = "l";
    std::size_t first = 0;
    if (!expression.items.empty () && expression.items[0].is_atom)
      {
        const auto &head = expression.items[0];
        symbol += (head.quoted ? "q" : "a") + head.text;
        weight += 1 + head.text.size ();
        first = 1;
      }
    std::vector<dsl::Term> children;
    children.reserve (expression.items.size () - first);
    for (std::size_t index = first; index < expression.items.size (); ++index)
      children.push_back (
          encode (expression.items[index], pattern, depth + 1, weight));
    return dsl::Term::function (std::move (symbol), std::move (children));
  }

  static std::optional<dsl::SExpr>
  materialize (const dsl::TermGraph &terms, dsl::GraphNodeId id,
               std::size_t depth, std::size_t &budget)
  {
    // Sharing lets a small graph encode exponentially many AST nodes. Bound
    // expansion before building the tree consumed by MuLL.
    const auto &graph = terms.graph ();
    const auto &symbol = graph.value (id).symbol;
    if (depth > maxDepth || symbol.size () > budget)
      return std::nullopt;
    budget -= symbol.size ();
    if (symbol[0] != 'l')
      return dsl::SExpr::atom (symbol.substr (1), symbol[0] == 'q');

    std::vector<dsl::SExpr> items;
    if (symbol.size () > 1)
      items.push_back (
          dsl::SExpr::atom (symbol.substr (2), symbol[1] == 'q'));
    for (auto child : graph.successors (id))
      {
        auto value = materialize (terms, child, depth + 1, budget);
        if (!value)
          return std::nullopt;
        items.push_back (std::move (*value));
      }
    return dsl::SExpr::list (std::move (items));
  }

  static void
  appendRules (RuleBank &bank, std::string_view source)
  {
    for (const auto &expression : dsl::parse_sexpressions (source))
      {
        const auto rule = dsl::sexpr_rule (expression);
        std::size_t weight = 0;
        bank.system.add_rule ({ rule.name, encode (rule.lhs, true, 0, weight),
                                encode (rule.rhs, true, 0, weight) });
      }
    bank.source.append (source);
  }

public:
  bool optimize = true;
  std::size_t maxSteps = 1000;

  GraphRewrite () { loadRules (defaultGraphRules); }

  /// Custom rules are trusted and must preserve MuLL semantics and AST shape.
  void
  loadRules (std::string_view source)
  {
    if (source.size () > maxRuleBytes)
      throw std::invalid_argument ("graph rules exceed size limit");
    RuleBank next;
    appendRules (next, source);
    bank_ = std::move (next);
  }

  const std::string &
  rulesSource () const
  {
    return bank_.source;
  }

  void
  loadDirectory (const std::filesystem::path &directory)
  {
    std::vector<std::filesystem::path> files;
    for (const auto &entry : std::filesystem::directory_iterator (directory))
      if (entry.path ().extension () == ".sexpr"
          && entry.path ().filename () != "mull-native.sexpr"
          && entry.is_regular_file ())
        files.push_back (entry.path ());
    std::sort (files.begin (), files.end ());
    if (files.empty ())
      throw std::invalid_argument (directory.string ()
                                   + ": no graph rewrite rule files");

    RuleBank next;
    for (const auto &file : files)
      {
        std::ifstream input (file, std::ios::binary);
        if (!input)
          throw std::invalid_argument ("cannot open graph rules: "
                                       + file.string ());
        const auto remaining = maxRuleBytes - next.source.size ();
        std::string source (remaining + 1, '\0');
        input.read (source.data (), source.size ());
        if (input.bad () || (input.fail () && !input.eof ()))
          throw std::invalid_argument ("cannot read graph rules: "
                                       + file.string ());
        source.resize (static_cast<std::size_t> (input.gcount ()));
        if (!source.empty () && source.back () != '\n')
          source += '\n';
        if (source.size () > remaining)
          throw std::invalid_argument (file.string ()
                                       + ": graph rules exceed size limit");
        try
          {
            appendRules (next, source);
          }
        catch (const std::invalid_argument &error)
          {
            throw std::invalid_argument (file.string () + ": " + error.what ());
          }
      }
    bank_ = std::move (next);
  }

  dsl::SExpr
  reduce (const dsl::SExpr &program) const
  {
    if (!optimize || !maxSteps || bank_.system.rules ().empty ())
      return program;
    std::size_t weight = 0;
    dsl::TermGraph graph;
    auto root = graph.add (encode (program, false, 0, weight));
    auto result = graph.reduce (root, bank_.system, maxSteps);
    if (!result.steps)
      return program;
    auto budget = std::max (weight, std::size_t (1024 * 1024));
    auto reduced = materialize (graph, result.root, 0, budget);
    return reduced ? std::move (*reduced) : program;
  }
};

struct Error : std::runtime_error
{
  std::size_t line, column;
  explicit Error (std::string message, std::size_t l = 0, std::size_t c = 0)
      : std::runtime_error (std::move (message)), line (l), column (c)
  {
  }
};

struct Value
{
  using List = std::vector<Value>;
  using Object = std::map<std::string, Value>;
  using Native = std::function<Value (const List &)>;
  using Function = std::shared_ptr<Native>;
  std::variant<std::monostate, bool, double, std::string,
                std::shared_ptr<const List>, std::shared_ptr<const Object>,
                Function>
      data;
  std::size_t nesting = 0;
  Value () = default;
  Value (bool v) : data (v) {}
  Value (double v) : data (v)
  {
    if (!std::isfinite (v))
      throw Error ("non-finite number");
  }
  Value (int v) : Value (double (v)) {}
  Value (std::string v) : data (std::move (v)) {}
  Value (const char *v) : Value (std::string (v)) {}
  Value (List v)
  {
    nesting = 1;
    for (const auto &item : v)
      nesting = std::max (nesting, item.nesting + 1);
    if (nesting > 256)
      throw Error ("collection nesting limit exceeded");
    data = std::make_shared<const List> (std::move (v));
  }
  Value (Object v)
  {
    nesting = 1;
    for (const auto &[key, item] : v)
      nesting = std::max (nesting, item.nesting + 1);
    if (nesting > 256)
      throw Error ("collection nesting limit exceeded");
    data = std::make_shared<const Object> (std::move (v));
  }
  Value (Native v) : data (std::make_shared<Native> (std::move (v))) {}
  bool
  truth () const
  {
    if (std::holds_alternative<std::monostate> (data))
      return false;
    if (auto v = std::get_if<bool> (&data))
      return *v;
    return true; // Zero and empty collections are values, not failure
                 // sentinels.
  }
  double
  number () const
  {
    if (auto v = std::get_if<double> (&data))
      return *v;
    throw Error ("expected number");
  }
  const std::string &
  string () const
  {
    if (auto v = std::get_if<std::string> (&data))
      return *v;
    throw Error ("expected string");
  }
  const List &
  list () const
  {
    if (auto v = std::get_if<std::shared_ptr<const List>> (&data))
      return **v;
    throw Error ("expected list");
  }
  const Object &
  object () const
  {
    if (auto v = std::get_if<std::shared_ptr<const Object>> (&data))
      return **v;
    throw Error ("expected record");
  }
  Value
  member (const std::string &name) const
  {
    const auto &o = object ();
    auto p = o.find (name);
    if (p == o.end ())
      throw Error ("unknown member: " + name);
    return p->second;
  }
  Value
  call (const List &args = {}) const
  {
    if (auto v = std::get_if<Function> (&data))
      return (**v) (args);
    throw Error ("expected function");
  }
  std::string
  type () const
  {
    static constexpr const char *names[]
        = { "nil", "bool", "number", "string", "list", "record", "function" };
    return names[data.index ()];
  }
  std::string
  text () const
  {
    if (data.index () == 0)
      return "nil";
    if (auto v = std::get_if<bool> (&data))
      return *v ? "true" : "false";
    if (auto v = std::get_if<double> (&data))
      {
        char buffer[64];
        auto r = std::to_chars (buffer, buffer + sizeof buffer, *v,
                                std::chars_format::general, 17);
        if (r.ec != std::errc{})
          throw Error ("number formatting failed");
        return { buffer, r.ptr };
      }
    if (auto v = std::get_if<std::string> (&data))
      return *v;
    if (data.index () == 4)
      {
        std::string out = "[";
        bool first = true;
        for (const auto &v : list ())
          {
            if (!first)
              out += ", ";
            first = false;
            out += v.text ();
          }
        return out + "]";
      }
    if (data.index () == 5)
      {
        std::string out = "{";
        bool first = true;
        for (const auto &[k, v] : object ())
          {
            if (!first)
              out += ", ";
            first = false;
            out += k + ": " + v.text ();
          }
        return out + "}";
      }
    return "<function>";
  }
  friend bool
  operator== (const Value &a, const Value &b)
  {
    if (a.data.index () != b.data.index ())
      return false;
    if (a.data.index () == 4)
      return a.list () == b.list ();
    if (a.data.index () == 5)
      return a.object () == b.object ();
    return a.data == b.data;
  }
};

inline void
arity (const Value::List &args, std::size_t n)
{
  if (args.size () != n)
    throw Error ("expected " + std::to_string (n) + " arguments");
}

namespace detail
{
struct Token
{
  std::string text;
  int kind = 0;
  std::size_t line = 1, column = 1;
};
// kind: 0 punctuation/EOF, 1 identifier, 2 number, 3 string.
inline std::vector<Token>
lex (std::string_view source)
{
  std::vector<Token> out;
  std::size_t p = 0, line = 1, column = 1;
  auto take = [&] ()
    {
      char c = source[p++];
      if (c == '\n')
        {
          ++line;
          column = 1;
        }
      else
        ++column;
      return c;
    };
  auto alpha = [] (char c)
    { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
  auto digit = [] (char c) { return c >= '0' && c <= '9'; };
  while (p < source.size ())
    {
      char c = source[p];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
          take ();
          continue;
        }
      if (c == '#'
          || (c == '/' && p + 1 < source.size () && source[p + 1] == '/'))
        {
          while (p < source.size () && source[p] != '\n')
            take ();
          continue;
        }
      Token t;
      t.line = line;
      t.column = column;
      if (alpha (c))
        {
          t.kind = 1;
          do
            {
              t.text += take ();
            }
          while (p < source.size ()
                 && (alpha (source[p]) || digit (source[p])));
        }
      else if (digit (c))
        {
          t.kind = 2;
          do
            {
              t.text += take ();
            }
          while (p < source.size () && digit (source[p]));
          if (p < source.size () && source[p] == '.')
            {
              t.text += take ();
              while (p < source.size () && digit (source[p]))
                t.text += take ();
            }
          if (p < source.size () && (source[p] == 'e' || source[p] == 'E'))
            {
              t.text += take ();
              if (p < source.size () && (source[p] == '+' || source[p] == '-'))
                t.text += take ();
              if (p == source.size () || !digit (source[p]))
                throw Error ("invalid exponent", t.line, t.column);
              while (p < source.size () && digit (source[p]))
                t.text += take ();
            }
        }
      else if (c == '"')
        {
          t.kind = 3;
          take ();
          bool closed = false;
          while (p < source.size ())
            {
              c = take ();
              if (c == '"')
                {
                  closed = true;
                  break;
                }
              if (c == '\\')
                {
                  if (p == source.size ())
                    break;
                  c = take ();
                  switch (c)
                    {
                    case 'n':
                      c = '\n';
                      break;
                    case 'r':
                      c = '\r';
                      break;
                    case 't':
                      c = '\t';
                      break;
                    case '0':
                      c = '\0';
                      break;
                    case '\\':
                    case '"':
                      break;
                    default:
                      throw Error ("invalid string escape", t.line, t.column);
                    }
                }
              t.text += c;
            }
          if (!closed)
            throw Error ("unterminated string", t.line, t.column);
        }
      else
        {
          t.text += take ();
          if (p < source.size ())
            {
              auto pair = t.text + source[p];
              if (pair == "<-" || pair == "==" || pair == "!=" || pair == "<="
                  || pair == ">=")
                t.text += take ();
            }
          if (t.text.size () == 1
              && std::string_view ("+-*/%<>(){}[]:;,!").find (c)
                     == std::string_view::npos)
            throw Error ("unexpected character", t.line, t.column);
        }
      out.push_back (std::move (t));
    }
  out.push_back ({ "", 0, line, column });
  return out;
}

struct Node
{
  std::string op, text;
  std::vector<std::shared_ptr<Node>> children;
  std::vector<std::string> names;
  std::size_t line = 0, column = 0;
};
using N = std::shared_ptr<Node>;
inline dsl::SExpr
lower (const N &node, std::size_t depth = 0)
{
  if (depth > 512)
    throw Error ("IR nesting limit exceeded", node->line, node->column);
  using dsl::SExpr;
  std::vector<SExpr> names{ SExpr::atom ("names") };
  for (const auto &name : node->names)
    names.push_back (SExpr::atom (name, true));
  std::vector<SExpr> items{
    SExpr::atom (node->op), SExpr::atom (node->text, true),
    SExpr::list (std::move (names)),
    SExpr::list ({ SExpr::atom ("site"),
                   SExpr::atom (std::to_string (node->line)),
                   SExpr::atom (std::to_string (node->column)) })
  };
  for (const auto &child : node->children)
    items.push_back (lower (child, depth + 1));
  return SExpr::list (std::move (items));
}
inline N
raise (const dsl::SExpr &term)
{
  auto node = std::make_shared<Node> ();
  node->op = term.items.at (0).text;
  node->text = term.items.at (1).text;
  for (std::size_t i = 1; i < term.items.at (2).items.size (); ++i)
    node->names.push_back (term.items[2].items[i].text);
  node->line = std::stoull (term.items.at (3).items.at (1).text);
  node->column = std::stoull (term.items.at (3).items.at (2).text);
  for (std::size_t i = 4; i < term.items.size (); ++i)
    node->children.push_back (raise (term.items[i]));
  return node;
}
class Parser
{
  std::vector<Token> tokens;
  std::size_t pos = 0, depth = 0;
  struct Guard
  {
    std::size_t &depth;
    explicit Guard (std::size_t &d) : depth (d)
    {
      if (++depth > 256)
        throw Error ("syntax nesting limit exceeded");
    }
    ~Guard () { --depth; }
  };
  const Token &
  peek () const
  {
    return tokens[pos];
  }
  bool
  at (std::string_view s) const
  {
    return peek ().kind != 3 && peek ().text == s;
  }
  bool
  eat (std::string_view s)
  {
    if (!at (s))
      return false;
    ++pos;
    return true;
  }
  [[noreturn]] void
  fail (std::string message) const
  {
    throw Error (std::move (message), peek ().line, peek ().column);
  }
  void
  need (std::string_view s)
  {
    if (!eat (s))
      fail ("expected '" + std::string (s) + "'");
  }
  std::string
  name ()
  {
    if (peek ().kind != 1)
      fail ("expected identifier");
    auto s = tokens[pos++].text;
    if (s == "val" || s == "var" || s == "ref" || s == "fn"
        || s == "if" || s == "else" || s == "while" || s == "return"
        || s == "break" || s == "true" || s == "false" || s == "nil"
        || s == "and" || s == "or" || s == "not")
      fail ("reserved identifier: " + s);
    return s;
  }
  N
  node (std::string op, Token token)
  {
    auto n = std::make_shared<Node> ();
    n->op = std::move (op);
    n->text = token.text;
    n->line = token.line;
    n->column = token.column;
    return n;
  }
  static int
  precedence (std::string_view s)
  {
    if (s == "or")
      return 1;
    if (s == "and")
      return 2;
    if (s == "==" || s == "!=")
      return 3;
    if (s == "<" || s == ">" || s == "<=" || s == ">=")
      return 4;
    if (s == "+" || s == "-")
      return 5;
    if (s == "*" || s == "/" || s == "%")
      return 6;
    return 0;
  }
  N
  expression (int min = 1)
  {
    Guard guard (depth);
    auto token = peek ();
    N left;
    if (eat ("-") || eat ("+") || eat ("!") || eat ("not"))
      {
        left = node ("unary", token);
        left->children.push_back (expression (7));
      }
    else if (eat ("fn"))
      {
        left = node ("fn", token);
        need ("(");
        if (!at (")"))
          do
            {
              auto s = name ();
              if (std::find (left->names.begin (), left->names.end (), s)
                  != left->names.end ())
                fail ("duplicate parameter");
              left->names.push_back (s);
            }
          while (eat (","));
        need (")");
        left->children.push_back (block ());
      }
    else if (eat ("("))
      {
        left = expression ();
        need (")");
      }
    else if (eat ("["))
      {
        left = node ("list", token);
        if (!at ("]"))
          do
            {
              left->children.push_back (expression ());
            }
          while (eat (","));
        need ("]");
      }
    else if (eat ("{"))
      {
        left = node ("object", token);
        if (!at ("}"))
          do
            {
              auto s = peek ().kind == 3 ? tokens[pos++].text : name ();
              need (":");
              if (std::find (left->names.begin (), left->names.end (), s)
                  != left->names.end ())
                fail ("duplicate record key");
              left->names.push_back (s);
              left->children.push_back (expression ());
            }
          while (eat (","));
        need ("}");
      }
    else if (token.kind == 2 || token.kind == 3)
      {
        ++pos;
        left = node (token.kind == 2 ? "number" : "string", token);
      }
    else if (eat ("true") || eat ("false") || eat ("nil"))
      left = node ("literal", token);
    else
      {
        auto s = name ();
        left = node ("name", token);
        left->text = s;
      }
    std::size_t chain = 0;
    for (;;)
      {
        if (++chain > 256)
          fail ("expression chain limit exceeded");
        if (eat ("("))
          {
            auto n = node ("call", token);
            n->children.push_back (left);
            if (!at (")"))
              do
                {
                  n->children.push_back (expression ());
                }
              while (eat (","));
            need (")");
            left = n;
          }
        else if (eat (":"))
          {
            auto n = node ("member", token);
            n->text = name ();
            n->children.push_back (left);
            left = n;
          }
        else if (eat ("["))
          {
            auto n = node ("index", token);
            n->children = { left, expression () };
            need ("]");
            left = n;
          }
        else
          break;
      }
    while (peek ().kind != 3 && precedence (peek ().text) >= min)
      {
        if (++chain > 256)
          fail ("expression chain limit exceeded");
        auto op = tokens[pos++];
        auto n = node ("binary", op);
        n->children = { left, expression (precedence (op.text) + 1) };
        left = n;
      }
    return left;
  }
  N
  block ()
  {
    Guard guard (depth);
    auto n = node ("block", peek ());
    need ("{");
    while (!at ("}"))
      {
        if (at (""))
          fail ("unterminated block");
        n->children.push_back (statement ());
      }
    need ("}");
    return n;
  }
  N
  statement ()
  {
    Guard guard (depth);
    auto t = peek ();
    if (eat ("val") || eat ("var") || eat ("ref"))
      {
        auto n = node (t.text, t);
        n->text = name ();
        need ("<-");
        n->children.push_back (expression ());
        need (";");
        return n;
      }
    if (eat ("if") || eat ("while"))
      {
        auto n = node (t.text, t);
        n->children = { expression (), block () };
        if (t.text == "if" && eat ("else"))
          n->children.push_back (at ("if") ? statement () : block ());
        return n;
      }
    if (eat ("return"))
      {
        auto n = node ("return", t);
        if (!at (";"))
          n->children.push_back (expression ());
        need (";");
        return n;
      }
    if (eat ("break"))
      {
        auto n = node ("break", t);
        need (";");
        return n;
      }
    if (at ("{"))
      return block ();
    auto n = expression ();
    if (eat ("<-"))
      {
        auto assign = node ("assign", t);
        assign->children = { n, expression () };
        n = assign;
      }
    need (";");
    return n;
  }

public:
  explicit Parser (std::string_view source) : tokens (lex (source)) {}
  N
  parse ()
  {
    auto n = node ("program", peek ());
    while (!at (""))
      n->children.push_back (statement ());
    return n;
  }
};
struct Cell
{
  Value value;
  bool mutable_ = false;
};
struct Env
{
  Env *parent = nullptr;
  std::map<std::string, std::shared_ptr<Cell>> values;
  std::shared_ptr<Cell>
  lookup (const std::string &name)
  {
    for (auto e = this; e; e = e->parent)
      {
        auto p = e->values.find (name);
        if (p != e->values.end ())
          return p->second;
      }
    throw Error ("undefined binding: " + name);
  }
};
struct Return
{
  Value value;
};
struct Break
{
};

using BindingScope = std::map<std::string, bool>;

inline void
validate (const Node &node, std::vector<BindingScope> &scopes,
          std::size_t loops = 0, std::size_t captureFloor = 0)
{
  const auto &op = node.op;
  const auto fail = [&] (const std::string &message)
    { throw Error (message, node.line, node.column); };
  if (op == "break" && loops == 0)
    fail ("break outside loop");

  const bool opensScope = op == "block" || op == "fn";
  if (opensScope)
    scopes.emplace_back ();
  if (op == "fn")
    {
      loops = 0;
      captureFloor = scopes.size () - 1;
      for (const auto &name : node.names)
        scopes.back ().emplace (name, true);
    }

  const bool declares = op == "val" || op == "var" || op == "ref";
  if (declares && scopes.back ().contains (node.text))
    fail ("duplicate binding: " + node.text);
  if (op == "ref" || op == "assign")
    {
      const auto &target = *node.children.front ();
      if (target.op != "name")
        fail (op == "ref" ? "ref requires a mutable binding"
                          : "assignment requires a binding");
      // Captures are live: an enclosing scope may gain another binding before
      // the function runs. Resolve captures when the function is called.
      for (auto i = scopes.size (); i > captureFloor; --i)
        if (const auto found = scopes[i - 1].find (target.text);
            found != scopes[i - 1].end ())
          {
            if (!found->second)
              fail (op == "ref" ? "cannot reference immutable binding"
                                : "cannot assign immutable binding");
            break;
          }
    }

  for (std::size_t i = 0; i < node.children.size (); ++i)
    validate (*node.children[i], scopes, loops + (op == "while" && i == 1),
              captureFloor);
  if (declares)
    scopes.back ().emplace (node.text, op != "val");
  if (opensScope)
    scopes.pop_back ();
}
} // namespace detail

/// Values containing script functions are tied to their Runtime's lifetime.
/// One runtime is single-threaded. Use independent runtimes on separate
/// threads.
class Runtime
{
  using N = detail::N;
  using Env = detail::Env;
  std::vector<std::unique_ptr<Env>> frames_;
  std::vector<std::shared_ptr<void>> nativeStates_;
  Env *globals_;
  std::map<std::string, Value> natives_, packages_;
  std::unordered_set<std::string> loading_;
  std::vector<std::filesystem::path> paths_;
  std::string error_;
  std::size_t steps_ = 0, calls_ = 0, evalDepth_ = 0;
  bool running_ = false;
  Env *
  frame (Env *parent)
  {
    if (frames_.size () >= maxFrames)
      throw Error ("environment limit exceeded");
    if (frameObserver)
      frameObserver ();
    frames_.push_back (std::make_unique<Env> ());
    frames_.back ()->parent = parent;
    return frames_.back ().get ();
  }
  static void
  bind (Env *env, const std::string &name, Value value, bool mut = false)
  {
    if (env->values.contains (name))
      throw Error ("duplicate binding: " + name);
    env->values[name] = std::make_shared<detail::Cell> (
        detail::Cell{ std::move (value), mut });
  }
  Value
  eval (const N &n, Env *env)
  {
    if (stepObserver)
      stepObserver (n->line, n->column);
    if (++steps_ > maxSteps)
      throw Error ("execution limit exceeded", n->line, n->column);
    if (evalDepth_ >= 512)
      throw Error ("evaluation nesting limit exceeded", n->line, n->column);
    ++evalDepth_;
    struct Guard
    {
      std::size_t &n;
      ~Guard () { --n; }
    } guard{ evalDepth_ };
    try
      {
        return evaluate (n, env);
      }
    catch (const Error &e)
      {
        if (e.line)
          throw;
        throw Error (e.what (), n->line, n->column);
      }
    catch (const std::exception &e)
      {
        throw Error (e.what (), n->line, n->column);
      }
  }
  Value
  evaluate (const N &n, Env *env)
  {
    const auto &op = n->op;
    auto child
        = [&] (std::size_t i) { return eval (n->children.at (i), env); };
    if (op == "program" || op == "block")
      {
        auto scope = op == "block" ? frame (env) : env;
        Value result;
        for (const auto &c : n->children)
          result = eval (c, scope);
        return result;
      }
    if (op == "number")
      {
        double v;
        auto r = std::from_chars (n->text.data (),
                                  n->text.data () + n->text.size (), v);
        if (r.ec != std::errc{} || r.ptr != n->text.data () + n->text.size ())
          throw Error ("invalid number");
        return Value (v);
      }
    if (op == "string")
      {
        auto s = n->text;
        std::size_t p = 0;
        while ((p = s.find ("$E?", p)) != std::string::npos)
          {
            s.replace (p, 3, error_);
            p += error_.size ();
          }
        return s;
      }
    if (op == "literal")
      return n->text == "nil" ? Value{} : Value (n->text == "true");
    if (op == "name")
      return env->lookup (n->text)->value;
    if (op == "val" || op == "var" || op == "ref")
      {
        if (env->values.contains (n->text))
          throw Error ("duplicate binding: " + n->text);
        if (op == "ref")
          {
            if (n->children[0]->op != "name")
              throw Error ("ref requires a mutable binding");
            auto cell = env->lookup (n->children[0]->text);
            if (!cell->mutable_)
              throw Error ("cannot reference immutable binding");
            env->values[n->text] = cell;
            return cell->value;
          }
        auto v = child (0);
        bind (env, n->text, v, op == "var");
        return v;
      }
    if (op == "assign")
      {
        if (n->children[0]->op != "name")
          throw Error ("assignment requires a binding");
        auto cell = env->lookup (n->children[0]->text);
        if (!cell->mutable_)
          throw Error ("cannot assign immutable binding");
        auto v = child (1);
        cell->value = v;
        return v;
      }
    if (op == "list")
      {
        Value::List v;
        for (const auto &c : n->children)
          v.push_back (eval (c, env));
        return v;
      }
    if (op == "object")
      {
        Value::Object v;
        for (std::size_t i = 0; i < n->names.size (); ++i)
          v.emplace (n->names[i], child (i));
        return v;
      }
    if (op == "member")
      return child (0).member (n->text);
    if (op == "index")
      {
        auto v = child (0);
        auto k = child (1);
        if (v.data.index () == 5)
          return v.member (k.string ());
        auto index = k.number ();
        auto size
            = v.data.index () == 3 ? v.string ().size () : v.list ().size ();
        if (index < 0 || std::floor (index) != index || index >= double (size))
          throw Error ("index out of bounds");
        auto i = static_cast<std::size_t> (index);
        return v.data.index () == 3 ? Value (v.string ().substr (i, 1))
                                    : v.list ()[i];
      }
    if (op == "unary")
      {
        auto v = child (0);
        if (n->text == "!" || n->text == "not")
          return !v.truth ();
        return n->text == "-" ? -v.number () : v.number ();
      }
    if (op == "binary")
      {
        auto a = child (0);
        const auto &s = n->text;
        if (s == "or")
          return a.truth () ? a : child (1);
        if (s == "and")
          return a.truth () ? child (1) : a;
        auto b = child (1);
        if (s == "==")
          return a == b;
        if (s == "!=")
          return !(a == b);
        if (s == "+" && a.data.index () == 3 && b.data.index () == 3)
          return a.string () + b.string ();
        if (s == "+" && a.data.index () == 4 && b.data.index () == 4)
          {
            auto v = a.list ();
            v.insert (v.end (), b.list ().begin (), b.list ().end ());
            return v;
          }
        auto x = a.number (), y = b.number ();
        if (s == "+")
          return x + y;
        if (s == "-")
          return x - y;
        if (s == "*")
          return x * y;
        if (s == "/" || s == "%")
          {
            if (y == 0)
              throw Error ("division by zero");
            return s == "/" ? x / y : std::fmod (x, y);
          }
        if (s == "<")
          return x < y;
        if (s == ">")
          return x > y;
        if (s == "<=")
          return x <= y;
        if (s == ">=")
          return x >= y;
      }
    if (op == "if")
      {
        if (child (0).truth ())
          return child (1);
        return n->children.size () == 3 ? child (2) : Value{};
      }
    if (op == "while")
      {
        Value result;
        try
          {
            while (child (0).truth ())
              result = child (1);
          }
        catch (const detail::Break &)
          {
          }
        return result;
      }
    if (op == "return")
      throw detail::Return{ n->children.empty () ? Value{} : child (0) };
    if (op == "break")
      throw detail::Break{};
    if (op == "fn")
      {
        return Value (Value::Native (
            [this, n, env] (const Value::List &args)
              {
                arity (args, n->names.size ());
                if (calls_ >= maxCallDepth)
                  throw Error ("call depth limit exceeded");
                if (callObserver)
                  callObserver (true);
                ++calls_;
                struct Guard
                {
                  Runtime *vm;
                  ~Guard ()
                  {
                    --vm->calls_;
                    if (vm->callObserver)
                      vm->callObserver (false);
                  }
                } guard{ this };
                auto scope = frame (env);
                for (std::size_t i = 0; i < args.size (); ++i)
                  bind (scope, n->names[i], args[i], true);
                try
                  {
                    return eval (n->children[0], scope);
                  }
                catch (const detail::Return &r)
                  {
                    return r.value;
                  }
                catch (const detail::Break &)
                  {
                    throw Error ("break outside loop");
                  }
              }));
      }
    if (op == "call")
      {
        auto f = child (0);
        Value::List args;
        for (std::size_t i = 1; i < n->children.size (); ++i)
          args.push_back (child (i));
        return f.call (args);
      }
    throw Error ("invalid expression");
  }
  dsl::SExpr
  prepare (std::string_view source, const Env *env) const
  {
    auto tree = detail::Parser (source).parse ();
    auto term = detail::lower (tree);
    std::vector<detail::BindingScope> scopes (1);
    for (const auto &[key, cell] : env->values)
      scopes.back ().emplace (key, cell->mutable_);
    detail::validate (*tree, scopes);
    return rewrites.reduce (term);
  }
  Value
  execute (std::string_view source, Env *env, const std::string &name)
  {
    try
      {
        auto tree = detail::raise (prepare (source, env));
        try
          {
            return eval (tree, env);
          }
        catch (const detail::Return &r)
          {
            return r.value;
          }
        catch (const detail::Break &)
          {
            throw Error ("break outside loop");
          }
      }
    catch (const Error &e)
      {
        throw Error (name + ":" + std::to_string (e.line) + ":"
                         + std::to_string (e.column) + ": " + e.what (),
                     e.line, e.column);
      }
  }

public:
  std::size_t maxSteps = 1000000, maxCallDepth = 128, maxFrames = 100000,
              maxSourceBytes = 4 * 1024 * 1024;
  GraphRewrite rewrites;
  std::function<void (std::string_view)> stdoutSink
      = [] (std::string_view s) { std::cout << s; };
  // Optional backend accounting hooks; empty for ordinary tree evaluation.
  std::function<void (std::size_t, std::size_t)> stepObserver;
  std::function<void ()> frameObserver;
  std::function<void (bool)>
      callObserver; // The leave notification must not throw.
  explicit Runtime (std::vector<std::filesystem::path> paths
                     = { "mull/stdlib",
                         std::filesystem::path (__FILE__).parent_path ()
                         / "mull/stdlib" })
      : paths_ (std::move (paths))
  {
    globals_ = frame (nullptr);
    Value::Object g;
    g["LoadLib"] = Value (Value::Native (
        [this] (const auto &a)
          {
            arity (a, 1);
            return loadLibrary (a[0].string ());
          }));
    g["Native"] = Value (Value::Native (
        [this] (const auto &a)
          {
            arity (a, 1);
            auto p = natives_.find (a[0].string ());
            if (p == natives_.end ())
              throw Error ("unregistered native library: " + a[0].string ());
            return p->second;
          }));
    g["DieWith"] = Value (Value::Native (
        [] (const auto &a) -> Value
          {
            arity (a, 1);
            throw Error (a[0].text ());
          }));
    g["GetStdout"] = Value (Value::Native (
        [this] (const auto &a)
          {
            arity (a, 0);
            return Value (Value::Native (
                [this] (const auto &s)
                  {
                    arity (s, 1);
                    stdoutSink (s[0].string ());
                    return Value{};
                  }));
          }));
    g["Assert"] = Value (Value::Native (
        [] (const auto &a) -> Value
          {
            arity (a, 1);
            if (!a[0].truth ())
              throw Error ("assertion failed");
            return a[0];
          }));
    g["Str"] = Value (Value::Native (
        [] (const auto &a)
          {
            arity (a, 1);
            return Value (a[0].text ());
          }));
    g["Type"] = Value (Value::Native (
        [] (const auto &a)
          {
            arity (a, 1);
            return Value (a[0].type ());
          }));
    g["Len"] = Value (Value::Native (
        [] (const auto &a)
          {
            arity (a, 1);
            const auto &v = a[0];
            return Value (double (v.data.index () == 3   ? v.string ().size ()
                                  : v.data.index () == 5 ? v.object ().size ()
                                                         : v.list ().size ()));
          }));
    bind (globals_, "G", std::move (g));
  }
  Runtime (const Runtime &) = delete;
  Runtime &operator= (const Runtime &) = delete;
  Runtime (Runtime &&) = delete;
  Runtime &operator= (Runtime &&) = delete;
  void
  addLibraryPath (std::filesystem::path path)
  {
    paths_.push_back (std::move (path));
  }
  /// Keep native state alive with this runtime; callbacks may borrow the
  /// pointer. This avoids ownership cycles when state itself stores callable
  /// values.
  template <class T>
  T *
  retainState (std::shared_ptr<T> state)
  {
    auto pointer = state.get ();
    nativeStates_.push_back (std::move (state));
    return pointer;
  }
  void
  registerLibrary (std::string name, Value library)
  {
    natives_[std::move (name)] = std::move (library);
  }
  void
  define (std::string name, Value value, bool mutableBinding = false)
  {
    bind (globals_, name, std::move (value), mutableBinding);
  }
  Value
  get (const std::string &name)
  {
    return globals_->lookup (name)->value;
  }
  const std::string &
  lastError () const
  {
    return error_;
  }
  /// Parse/compile without evaluating the program or importing packages.
  dsl::SExpr
  parse (std::string_view source, const std::string &name = "<input>") const
  {
    if (source.size () > maxSourceBytes)
      throw Error ("source size limit exceeded");
    try
      {
        return detail::lower (detail::Parser (source).parse ());
      }
    catch (const Error &e)
      {
        throw Error (name + ":" + std::to_string (e.line) + ":"
                         + std::to_string (e.column) + ": " + e.what (),
                     e.line, e.column);
      }
  }
  dsl::SExpr
  compile (std::string_view source, const std::string &name = "<input>") const
  {
    if (source.size () > maxSourceBytes)
      throw Error ("source size limit exceeded");
    try
      {
        return prepare (source, globals_);
      }
    catch (const Error &e)
      {
        throw Error (name + ":" + std::to_string (e.line) + ":"
                         + std::to_string (e.column) + ": " + e.what (),
                     e.line, e.column);
      }
  }
  Value
  run (std::string_view source, const std::string &name = "<input>")
  {
    if (running_ || evalDepth_)
      throw Error ("reentrant run is not supported");
    if (source.size () > maxSourceBytes)
      throw Error ("source size limit exceeded");
    steps_ = 0;
    running_ = true;
    struct Guard
    {
      bool &flag;
      ~Guard () { flag = false; }
    } guard{ running_ };
    return execute (source, globals_, name);
  }
  std::string
  readSource (const std::filesystem::path &path) const
  {
    std::ifstream in (path, std::ios::binary);
    if (!in)
      throw Error ("cannot open " + path.string ());
    std::string source;
    char buffer[4096];
    while (in.read (buffer, sizeof buffer) || in.gcount ())
      {
        auto count = static_cast<std::size_t> (in.gcount ());
        if (count > maxSourceBytes - source.size ())
          throw Error ("source size limit exceeded");
        source.append (buffer, count);
      }
    if (in.bad ())
      throw Error ("cannot read " + path.string ());
    return source;
  }
  Value
  runFile (const std::filesystem::path &path)
  {
    return run (readSource (path), path.string ());
  }
  Value
  loadLibrary (const std::string &name)
  {
    try
      {
        if (name.empty () || name == "." || name == ".."
            || name.find_first_not_of ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKL"
                                       "MNOPQRSTUVWXYZ0123456789_-")
                   != std::string::npos)
          throw Error ("invalid library name: " + name);
        if (auto p = packages_.find (name); p != packages_.end ())
          {
            error_.clear ();
            return p->second;
          }
        if (!loading_.insert (name).second)
          throw Error ("cyclic library import: " + name);
        struct Guard
        {
          std::unordered_set<std::string> &s;
          const std::string &n;
          ~Guard () { s.erase (n); }
        } guard{ loading_, name };
        for (const auto &root : paths_)
          {
            auto path = root / name / "Package.mull";
            if (!std::filesystem::is_regular_file (path))
              continue;
            auto scope = frame (nullptr);
            bind (scope, "G", get ("G"));
            auto v = execute (readSource (path), scope, path.string ());
            if (v.data.index () != 5)
              throw Error ("package must return a record");
            packages_[name] = v;
            error_.clear ();
            return v;
          }
        throw Error ("library not found: " + name);
      }
    catch (const std::exception &e)
      {
        error_ = e.what ();
        return {};
      }
  }
};
} // namespace mull

// ISA catalogs (libdsl/instr)
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>

namespace dsl::isa
{
using std::string;
template <class T> using List = std::vector<T>;
template <class T> using Dict = std::map<string, T>;
using uint = unsigned;
namespace fs = std::filesystem;

inline void
require (bool ok, string message)
{
  if (!ok)
    throw std::runtime_error (message);
}
inline uint
number (string s)
{
  uint n;
  auto r = std::from_chars (s.data (), s.data () + s.size (), n);
  require (r.ec == std::errc{} && r.ptr == s.data () + s.size (),
           "invalid number");
  return n;
}
inline string
trim (string s)
{
  auto i = s.find_first_not_of (" \t\r\n");
  return i == string::npos
             ? ""
             : s.substr (i, s.find_last_not_of (" \t\r\n") - i + 1);
}
inline string
take (string &s, string delimiter)
{
  auto i = s.find (delimiter);
  require (i != string::npos, "expected " + delimiter);
  auto first = s.substr (0, i);
  s.erase (0, i + delimiter.size ());
  return first;
}
inline bool
has (string const &s, string token)
{
  return s.find (token) != string::npos;
}
inline bool
starts (string const &s, string token)
{
  return s.find (token) == 0;
}
inline string
unend (string s, char end)
{
  require (!s.empty () && s.back () == end, "missing terminator");
  s.pop_back ();
  return trim (s);
}
inline List<string>
items (string s)
{
  List<string> result;
  while (has (s, ","))
    result.push_back (trim (take (s, ",")));
  if (!trim (s).empty ())
    result.push_back (trim (s));
  return result;
}

// JSON subset emitted by catalog.py. Reject unsupported values explicitly.
struct Json
{
  enum Kind
  {
    object,
    array,
    text,
    integer,
    boolean,
    null_value
  } kind = null_value;
  Dict<Json> fields;
  List<Json> elements;
  string scalar;
  const Json &
  operator[] (const string &key) const
  {
    return fields.at (key);
  }
};
struct Reader
{
  const string &s;
  size_t i = 0;
  bool
  eat (char c)
  {
    while (i < s.size () && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
      ++i;
    if (i == s.size () || s[i] != c)
      return false;
    ++i;
    return true;
  }
  string
  quoted ()
  {
    require (eat ('"'), "expected quoted string");
    string out;
    while (i < s.size ())
      {
        char c = s[i++];
        if (c == '"')
          return out;
        if (c == '\\')
          {
            c = s.at (i++);
            if (c == 'n')
              c = '\n';
            else if (c == 't')
              c = '\t';
            else if (c == 'r')
              c = '\r';
            else
              require (c == '"' || c == '\\' || c == '/',
                       "unsupported escape");
          }
        out += c;
      }
    throw std::runtime_error ("unterminated string");
  }
  Json
  read (unsigned depth = 0)
  {
    require (depth < 64, "deep JSON");
    Json v;
    if (eat ('{'))
      {
        v.kind = Json::object;
        if (!eat ('}'))
          {
            do
              {
                auto key = quoted ();
                require (eat (':'), "expected colon");
                require (v.fields.emplace (key, read (depth + 1)).second,
                         "duplicate key");
              }
            while (eat (','));
            require (eat ('}'), "expected }");
          }
      }
    else if (eat ('['))
      {
        v.kind = Json::array;
        if (!eat (']'))
          {
            do
              {
                v.elements.push_back (read (depth + 1));
              }
            while (eat (','));
            require (eat (']'), "expected ]");
          }
      }
    else if (s.at (i) == '"')
      {
        v.kind = Json::text;
        v.scalar = quoted ();
      }
    else
      {
        auto start = i;
        while (i < s.size ()
               && string (",]} \t\r").find (s[i]) == string::npos)
          ++i;
        v.scalar = s.substr (start, i - start);
        if (v.scalar == "true" || v.scalar == "false")
          v.kind = Json::boolean;
        else if (v.scalar != "null")
          {
            number (v.scalar);
            v.kind = Json::integer;
          }
      }
    return v;
  }
};
inline Json
decode (string s)
{
  Reader reader{ s };
  auto v = reader.read ();
  require (reader.i == s.size (), "trailing JSON");
  return v;
}
inline string
field (const Json &v, string k)
{
  require (v.kind == Json::object, "expected object");
  return v.fields.count (k) ? v[k].scalar : "";
}
inline string
lowerName (string s)
{
  for (auto &c : s)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return s;
}
struct Register
{
  string bank, root;
  uint bits, index, offset;
};
struct Operand
{
  string role, kind;
  List<string> banks;
};
struct Part
{
  string literal, role, view;
};
struct Operation
{
  string name, category, selector, setup, syntax;
  List<Operand> operands;
  List<Part> parts;
};
struct Catalog
{
  string arch, path;
  Dict<string> profile;
  Dict<Register> registers;
  Dict<uint> flags;
  List<Operation> operations;
  List<Json> machines;
  Dict<List<size_t>> byOperation, byMnemonic;
};

inline Register
parseRegister (string &s, string bank)
{
  auto name = take (s, "(");
  auto bits = number (take (s, ")="));
  require (bits > 0, "zero-width register");
  return Register{ bank, name, bits, number (s), 0 };
}

inline void
finishOp (Catalog &db, Operation &op)
{
  require (op.selector != "" && op.syntax != "" && op.category != "",
           "incomplete operation");
  require (op.setup == "" || op.setup == "ordered"
               || op.setup == "commutative",
           "unknown setup");
  string rest = op.syntax;
  while (has (rest, "{"))
    {
      auto literal = take (rest, "{");
      require (!has (literal, "}"), "unexpected brace");
      auto role = take (rest, "}");
      string view;
      if (has (role, ":"))
        {
          auto key = take (role, ":");
          view = role;
          role = key;
          require (view == "i8" || view == "i16" || view == "i32"
                       || view == "i64" || view == "f32" || view == "f64"
                       || view == "mem",
                   "unknown view");
        }
      bool found = (role == "suffix" || role == "scratch") && view == "";
      for (auto arg : op.operands)
        if (arg.role == role && ((arg.kind == "mem") == (view == "mem")))
          found = true;
      require (found, "invalid template operand");
      op.parts.push_back (Part{ literal, role, view });
    }
  require (!has (rest, "}"), "unexpected brace");
  op.parts.push_back (Part{ rest, "", "" });
  db.byOperation[op.name].push_back (db.operations.size ());
  db.operations.push_back (op);
}

inline void
parseLine (Catalog &db, string &section, string &bank, Operation &op, string s)
{
  s = trim (s);
  if (s == "" || starts (s, "//"))
    return;
  if (section != "")
    {
      if (s == "}")
        {
          if (section == "op")
            finishOp (db, op);
          section = "";
          return;
        }
      if (section == "regclass")
        {
          s = unend (s, ',');
          auto reg = parseRegister (s, bank);
          db.registers[reg.root] = reg;
          return;
        }
      auto key = trim (take (s, "="));
      s = unend (s, ';');
      if (starts (s, "\""))
        s = decode (s).scalar;
      if (section == "arch")
        db.profile[key] = s;
      else if (key == "class")
        op.category = s;
      else if (key == "qbe_match")
        op.selector = s;
      else if (key == "syntax")
        op.syntax = s;
      else if (key == "two_address")
        op.setup = s;
      else if (key == "operands")
        {
          for (auto arg : items (s))
            {
              Operand operand;
              operand.role = trim (take (arg, ":"));
              operand.kind = trim (take (arg, "("));
              require (operand.kind == "reg" || operand.kind == "mem",
                       "unknown operand kind");
              arg = unend (arg, ')');
              while (has (arg, "|"))
                operand.banks.push_back (take (arg, "|"));
              operand.banks.push_back (arg);
              op.operands.push_back (operand);
            }
        }
      else
        require (false, "unknown operation attribute");
      return;
    }
  auto tag = take (s, " ");
  s = trim (s);
  if (tag == "arch" || tag == "regclass" || tag == "op")
    {
      auto name = unend (s, '{');
      section = tag;
      if (tag == "arch")
        {
          require (db.arch == "", "duplicate architecture");
          db.arch = name;
        }
      else if (tag == "regclass")
        bank = name;
      else
        {
          op = Operation ();
          op.name = name;
        }
    }
  else if (tag == "machine")
    {
      auto row = decode (s);
      auto form = field (row, "inst");
      if (form != "")
        {
          auto mnemonic
              = lowerName (has (form, " ") ? take (form, " ") : form);
          db.byMnemonic[mnemonic].push_back (db.machines.size ());
        }
      else
        require (field (row, "imports") != "", "missing instruction");
      db.machines.push_back (row);
    }
  else if (tag == "flags")
    {
      auto group = trim (take (s, "{"));
      for (auto entry : items (unend (s, '}')))
        {
          auto key = take (entry, "=");
          db.flags[group + "." + key] = number (entry);
        }
    }
  else if (tag == "special")
    {
      s = unend (s, ';');
      auto reg = parseRegister (s, "special");
      db.registers[reg.root] = reg;
    }
  else if (tag == "alias" || tag == "view")
    {
      auto name = trim (take (s, "="));
      s = unend (s, ';');
      auto parent = tag == "view" ? take (s, "[") : s;
      require (db.registers.count (parent) != 0, "unknown parent register");
      auto reg = db.registers[parent];
      if (tag == "view")
        {
          auto hi = number (take (s, ":"));
          auto lo = number (unend (s, ']'));
          require (lo <= hi && hi < reg.bits, "invalid register slice");
          reg.offset += lo;
          reg.bits = hi - lo + 1;
        }
      db.registers[name] = reg;
    }
  else
    require (false, "unknown ISA declaration");
}

inline size_t
selectOperation (const Catalog &db, string name, string cls)
{
  require (cls == "w" || cls == "l" || cls == "s" || cls == "d",
           "unknown value class");
  const auto operation = db.byOperation.find (name);
  require (operation != db.byOperation.end (), "unknown operation: " + name);
  for (auto i : operation->second)
    {
      const auto &k = db.operations.at (i).selector;
      if (k == "Ka" || k == "K" + cls
          || (k == "Ki" && (cls == "w" || cls == "l")))
        return i;
    }
  throw std::runtime_error ("no matching variant for " + name);
}

inline Catalog
loadFile (const fs::path &path)
{
  std::ifstream input (path);
  require (input.good (), "cannot open " + path.string ());
  Catalog db;
  db.path = fs::absolute (path).string ();
  Operation op;
  string line, section, bank;
  size_t n = 0;
  try
    {
      while (std::getline (input, line))
        {
          ++n;
          parseLine (db, section, bank, op, line);
        }
      require (!input.bad () && section.empty () && !db.arch.empty ()
                   && (db.arch == "wasm" || !db.operations.empty ())
                   && !db.machines.empty (),
               "incomplete catalog");
    }
  catch (const std::exception &e)
    {
      throw std::runtime_error (db.path + ":" + std::to_string (n) + ": "
                                + e.what ());
    }
  return db;
}

inline Catalog
load (string arch, fs::path directory = {})
{
  require (arch == "amd64" || arch == "arm64" || arch == "rv64"
               || arch == "wasm",
           "unknown ISA target");
  if (directory.empty ())
    if (auto env = std::getenv ("LIBDSL_ISA_DIR"))
      directory = env;
  List<fs::path> roots{ directory };
  if (directory.empty ())
    roots = { fs::path (__FILE__).parent_path () / "instr", "libdsl/instr",
              "instr" };
  for (const auto &root : roots)
    {
      auto path = root / (arch + ".isa");
      if (!fs::is_regular_file (path))
        continue;
      auto db = loadFile (path);
      require (db.arch == arch, "architecture mismatch: " + db.path);
      return db;
    }
  throw std::runtime_error ("cannot find " + arch
                            + ".isa; set LIBDSL_ISA_DIR");
}

struct SelectionRule
{
  string pattern, operation;
  std::vector<string> arguments;
  size_t cost = 1;
};
struct Instruction
{
  EClassId result;
  size_t operation;
  std::vector<EClassId> sources;
};
struct Selection
{
  EClassId root;
  size_t cost;
  std::vector<Instruction> instructions;
};

// Cover a rebuilt (optionally saturated) graph with homogeneous register
// tiles.
inline Selection
selectInstructions (const Catalog &db, EGraph &graph, EClassId root,
                    string cls, const std::vector<EClassId> &inputs,
                    const std::vector<SelectionRule> &rules)
{
  require (cls == "w" || cls == "l" || cls == "s" || cls == "d",
           "unknown value class");
  string bank = cls == "w" || cls == "l" ? "GPR" : "FPR";
  graph.rebuild ();
  root = graph.find (root);
  std::unordered_map<EClassId, size_t> costs, choices;
  for (auto id : inputs)
    costs[graph.find (id)] = 0;

  struct Tile
  {
    Instruction inst;
    size_t cost;
  };
  std::vector<Tile> tiles;
  constexpr auto maximum = std::numeric_limits<size_t>::max ();
  for (const auto &rule : rules)
    {
      auto index = selectOperation (db, rule.operation, cls);
      const auto &operands = db.operations[index].operands;
      size_t destinations = 0;
      for (const auto &arg : operands)
        {
          destinations += arg.role == "rd";
          require (
              arg.kind == "reg"
                  && std::find (arg.banks.begin (), arg.banks.end (), bank)
                         != arg.banks.end (),
              "incompatible register operand");
        }
      require (destinations == 1
                   && operands.size () - 1 == rule.arguments.size (),
               "invalid tile signature");
      auto pattern = parse_sexpr (rule.pattern);
      std::unordered_set<string> vars;
      validate_eterm (pattern, vars);
      require (rule.cost > 0 && !is_pattern_variable (pattern),
               "invalid tile cost or pattern");
      require (vars
                   == std::unordered_set<string> (rule.arguments.begin (),
                                                  rule.arguments.end ()),
               "tile variables and arguments differ");
      for (auto &match : graph.matches (pattern, maximum))
        {
          Instruction inst{ match.root, index, {} };
          for (auto &name : rule.arguments)
            inst.sources.push_back (match.bindings.at (name));
          tiles.push_back ({ std::move (inst), rule.cost });
        }
    }

  // Strict improvements and positive costs exclude cyclic winning covers.
  bool changed;
  do
    {
      changed = false;
      for (size_t i = 0; i < tiles.size (); ++i)
        {
          const auto &tile = tiles[i];
          size_t total = tile.cost;
          bool ready = true;
          for (auto id : tile.inst.sources)
            {
              auto it = costs.find (id);
              if (it == costs.end () || it->second > maximum - total)
                {
                  ready = false;
                  break;
                }
              total += it->second;
            }
          auto id = tile.inst.result;
          if (ready && (!costs.count (id) || total < costs.at (id)))
            {
              costs[id] = total;
              choices[id] = i;
              changed = true;
            }
        }
    }
  while (changed);
  require (costs.count (root) != 0, "no representable instruction cover");
  Selection plan{ root, costs.at (root), {} };
  std::vector<EClassId> pending{ root };
  while (!pending.empty ())
    {
      auto id = pending.back ();
      pending.pop_back ();
      if (!choices.count (id))
        continue;
      const auto &inst = tiles[choices.at (id)].inst;
      choices.erase (id);
      plan.instructions.push_back (inst);
      pending.insert (pending.end (), inst.sources.begin (),
                      inst.sources.end ());
    }
  // Every dependency has strictly lower cost than its consumer.
  std::sort (plan.instructions.begin (), plan.instructions.end (),
             [&] (const auto &a, const auto &b)
               {
                 return costs.at (a.result) == costs.at (b.result)
                            ? a.result < b.result
                            : costs.at (a.result) < costs.at (b.result);
               });
  return plan;
}
} // namespace dsl::isa

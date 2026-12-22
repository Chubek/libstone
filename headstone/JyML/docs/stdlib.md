# Portable standard libraries

Each package has a Jyfile and an importable main.jyml. Use the exact
capitalization below. Run `build/jymlc --infer stdlib/Queue/main.jyml`
to inspect inferred signatures. For external bindings read the signatures
in main.jyml. No npm dependencies are required.

```jyml
import "std:Queue";;
import "std:Hex";;
import "std:Rational";;
let q = Queue.enqueue 42 (Queue.empty ());;
let answer = match Queue.peek q with Some n -> n | None -> 0;;
let encoded = Hex.encode b"ABC";;
let half = Rational.add (1,3) (1,6);;
```

## JyML packages

| Import | API and behavior |
|---|---|
| Option | is_some, is_none, map, bind, or_else, value, to_list, to_result. or_else calls its unit thunk only for None. |
| Result | is_ok, map, map_error, bind, fold, to_option, value. fold takes the success handler first. |
| Pair | make, first, second, swap, map, curry, uncurry. |
| Func | compose, flip, on, tap, iterate. Nonpositive iteration counts leave the input unchanged. |
| Predicate | negate, both, either, contramap, between. Boolean combinations short-circuit. Bounds are inclusive. |
| Stack | empty (), push, peek, pop, size, is_empty. pop returns an optional pair of the top and remaining stack. |
| Queue | empty (), enqueue, normalize, dequeue, peek, to_list, size. Persistent two-list FIFO. dequeue returns an optional item and remainder. |
| Range | ascending, descending, indices and by step start stop. Stop is exclusive. by returns Error for zero step. Materializes lists. |
| Lists | head, drop, nth, take, filter_map, partition. Zero-based nth returns None out of bounds. Partition preserves order. |
| Assoc | find, put, remove, keys, values on string-keyed pair lists. put replaces all older bindings for a key. |
| IntSet | contains, add, of_list, union, intersect, difference. List representation with linear membership. Order is unspecified. |
| IntMath | abs, gcd, lcm, divmod, pow. Division truncates toward zero. Zero divisors and negative exponents return None. |
| Rational | make, add, subtract, multiply, divide on integer pairs. Results are reduced with positive denominators. Invalid denominators return None. |
| Interval | make, contains, width, shift, intersect, hull on closed integer intervals. make sorts endpoints. |
| Combinatorics | factorial, permutations n k, choose n k return exact integers in Some for valid nonnegative arguments with k <= n. |

## Packages backed by runtime/portable.mjs

The compiler embeds this dependency-free host module when used. Operations
return JyML results for parse failures and checked shape errors. The floating
point routines use ECMAScript Number arithmetic.

| Import | API and behavior |
|---|---|
| Base64 | encode, decode, encode_url, decode_url. Standard encoding uses padding when required. URL encoding omits it. Both decoders require canonical input. |
| Hex | encode, upper, decode. Accepts pairs of mixed-case hex digits without separators or prefixes. |
| Radix | format base n, parse base text, binary, octal. Signed arbitrary-precision integers in bases 2 through 36. |
| CSV | parse_row, format_row, quote. One comma-separated record without its terminator. Doubled quotes and quoted newlines are supported. Empty input represents one empty field. |
| Lines | split, join, normalize, count. CR and CRLF become LF. Empty and trailing fields count as lines. |
| StringExt | starts_with, ends_with, replace_all, reverse, words. Literal replacement rejects empty needles. Reverse uses scalar order. |
| CodePoint | of_string, to_string, valid, count. Rejects surrogate code points and out-of-range integers. |
| Glob | matches pattern text, filter pattern strings, escape. Whole-string matching with *, ? and backslash escaping. Wildcards can cross slashes. |
| Path | normalize, join, dirname, basename, extension, absolute. Lexical slash-separated paths only. No filesystem access or symlink resolution. |
| QueryString | get, all, set, append, remove. Key first and query last. Uses URLSearchParams form encoding. |
| DateTime | parse, iso, weekday, leap_year. UTC epoch milliseconds. Accepts ISO dates or timestamps with seconds, optional 1–3 fractional digits and Z. Monday is 1. |
| Duration | seconds, minutes, hours, days convert to integer milliseconds. format and parse use signed HH:MM:SS.mmm with unbounded hours. |
| Statistics | sum, mean, median, variance on float arrays. Uses population variance. Empty sum is zero and other empty reductions return None. |
| Vector | dot, add, scale, norm on float arrays. Pairwise operations reject differing lengths. |
| Matrix | identity n, transpose rows cols a, multiply rows inner cols a b. Flat row-major float arrays, positive dimensions, at most 1,048,576 cells per matrix and 67,108,864 multiply-adds. |

Run `make check-stdlib` for JyML import, optimization, type rejection, HTML
packaging and Node runtime tests. Run `make check-platform` to check every
stdlib Jyfile and the existing platform integration fixtures.

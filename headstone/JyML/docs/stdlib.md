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


## Expanded packages and APIs

The standard library now has 71 packages. These additions supply real
operations rather than empty placeholders. Inferred signatures can be
inspected with `build/jymlc --infer stdlib/NAME/main.jyml`.

| Package | New operations or capabilities |
| --- | --- |
| Option / Result | fold, filter, zip, flatten, iter, exists, for_all; result recovery and traversal |
| Lists | last, find, exists, for_all, split_at, take/drop_while, zip/unzip, concat, flat_map, indexed, chunks |
| Queue / Stack | of_list, mapping, folding, append or push_all |
| Assoc / IntSet | update, merge, keyed filter, remove, subset, set equality, symmetric difference |
| Range / IntMath | range count and membership; Euclidean modulo, extended GCD, modular inverse/exponentiation, integer square root |
| Rational / Interval / Combinatorics | reciprocal, compare, truncation, overlap, clamp, Catalan and multinomial |
| Sort | stable merge sort with explicit comparator, merge, sortedness |
| Deque | persistent double-ended queue; push/pop both ends and reverse |
| Heap | persistent leftist heap, merge, insert, peek/pop and sorted extraction |
| OrderedMap | persistent AVL string-key map with caller comparator, insertion, deletion, lookup, ordered fold |
| Graph | directed adjacency, reverse, undirected conversion, BFS and shortest unweighted path |
| Validation | composable validation returning accumulated errors |
| IntArray | bounded range, sort, unique, sum, min/max and sorted binary search |
| Bitwise | exact BigInt bit operations, bounded shifts, masks, test and popcount |
| BytesExt | compare, equality, XOR, bounded fill and endian-aware integer reads/writes |
| Checksum | CRC-32 (IEEE) and Adler-32 |
| Regex | checked regex test, first match, all matches, replacement, split and escaping |
| UUID | host cryptographic v4 generation, syntax check, parse/format and version |
| Math | finite float parsing, logarithms, exponentiation, atan2, constants and rounding |
| StringExt | Unicode-codepoint index/slice, bounded repetition, split/join and trim |
| Statistics / Vector / Matrix | quantile, extrema, standard deviation, cross product, normalize, distance, determinant with partial pivoting, trace |
| Unicode / Crypto / URL | normalization forms, graphemes, SHA-512, HMAC-SHA256, byte equality, URL component access |
| JSON | null, float, keys, array items and indexing, pretty formatting |
| SExpr | bounded nested reader, multiple forms, atom/list construction, list children |
| TOML / YAML | structured table/dotted-key or indentation-based mapping/sequence subset, scalar arrays and comments |
| RPC / Fiber | JSON-RPC 2.0 request/response ID validation, text promise all/race, absolute sleep deadline |

### Scope and limits

- Comparator-based containers require a consistent total order. Deque end
  operations reverse the opposite list when necessary; not a worst-case
  constant-time deque. Graph traversal uses lists for adjacency and visited
  vertices, suitable for moderate graphs.
- Sequence and shift limits reject oversized host allocations, negative
  offsets and invalid dimensions. BigInt helpers retain exact integer
  arithmetic. Floating-point determinant uses standard pivoted elimination
  without an exact-arithmetic guarantee.
- The TOML/YAML readers are explicitly **subsets**, not full standards
  implementations. TOML supports single-line bare/dotted keys, tables,
  quoted character strings, booleans, finite/safe numbers and nested arrays.
  YAML supports indentation-based bare-key maps, block sequences, scalar
  arrays, simple plain/quoted scalars and comments. Unsupported dates,
  multiline strings, aliases, anchors, tags, flow maps and complex keys are
  rejected. `parse_flat` remains available for compatibility.
- Regex uses native ECMAScript regular expressions; it has no execution
  timeout or protection from worst-case regex matching. Use trusted patterns.
  UUID and crypto functions require host Web Crypto support; the equality
  helper makes no constant-time guarantee. RPC uses host Fetch and does not
  provide retries, authentication or a server implementation.
- `make check-stdlib` runs normal/optimized compiled JyML cases and host
  edge-case tests. `make check-platform` type-checks every package.

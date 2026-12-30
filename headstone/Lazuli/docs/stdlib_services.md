# Additional services

`install_services(registry)` registers four bounded Ruby-inspired standard
library profiles independent of the language runtime:

- `require "optparse"` (`"optionparser"` alias) provides `OptionParser.new`,
  `on` with Ruby block, `parse` with explicit Array/arguments and `parse!`
  with explicit mutable Array. Accepts short options/bundles, long options,
  required arguments attached or separate (including `--name=value`),
  non-option permutation, and the `--` terminator. Unknown/missing arguments
  raise typed errors. Duplicate descriptors and optional arguments are
  rejected. Help/banner rendering, coercion classes, switch abbreviations,
  subcommands, completion and implicit ARGV are not included. Block side
  effects before parse errors are not undone.
- `require "pp"` provides `PP.pp`, `PP.singleline_pp`, and Kernel-style
  `pp`. Uses the existing Value inspection policy and wraps arrays/hashes
  using a width budget, with indentation and cycle detection. Output goes
  to the embedding sink or explicit object supporting `write`. This is not
  MRI's full PrettyPrint layout/customization protocol.
- `require "benchmark"` provides block-based `Benchmark.realtime` and
  `Benchmark.measure` (`Benchmark::Tms` label/real/user/system/children/total
  accessors). Clock capability required. Realtime uses the monotonic clock;
  measure also reads POSIX `getrusage` counters, which are process-wide rather
  than isolated per-thread CPU measurements. On non-POSIX hosts, measure
  fails explicitly. No benchmark report DSL.
- `require "logger"` provides StringIO-backed `Logger.new`, severity
  constants/level/level=/progname/progname=/add, debug/info/warn/error/fatal/
  unknown and their predicates, close. Level-filtered emissions use a real
  UTC timestamp and require Clock capability, while suppressed messages do
  not invoke the block or read a clock. File/rotation/formatter/locking
  APIs are not implemented. Require StringIO explicitly before creating
  the sink.

`tests/services.cpp` uses the real Lazuli VM to exercise closure-bearing
options, parsing/argument mutation, typed errors, PP sink, Benchmark
results and denied Clock capability, and Logger severity filtering.

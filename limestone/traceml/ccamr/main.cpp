#include "ltrace.hpp"

#include <charconv>
#include <fstream>
#include <iostream>

namespace {
namespace frontend = limestone::traceml::ccamr_frontend;
namespace ltrace = limestone::traceml::ltrace;
namespace cesk = limestone::traceml::cesk_theta;

[[noreturn]] void error(std::string message) { throw std::runtime_error(std::move(message)); }

template<class Int>
Int number(std::string_view text) {
  Int n = 0;
  const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);
  if (ec != std::errc{} || end != text.data() + text.size()) error("invalid number: " + std::string(text));
  return n;
}

void binding(frontend::Bindings& into, std::string_view text) {
  const size_t eq = text.find('=');
  if (eq == std::string_view::npos || eq == 0 || eq + 1 == text.size())
    error("expected name=integer");
  if (!into.emplace(text.substr(0, eq), number<cesk::Cell>(text.substr(eq + 1))).second)
    error("duplicated parameter: " + std::string(text.substr(0, eq)));
}

void usage() {
  std::cerr << "usage: traceml-ccamr SOURCE FUNCTION [--green N=V] [--blue N=V] [--red N=V]\n"
               "                     [--hot N] [--max-steps N] [--native] [--trace-ir]\n"
               "                     [--dump PATH|-] [--compile-only]\n";
}
} // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    usage();
    return 0;
  }
  if (argc < 3) {
    usage();
    return 2;
  }
  try {
    frontend::Bindings greens, blues, red;
    cesk::ExecutionOptions options;
    bool trace_ir = false, compile_only = false;
    std::string dump;
    for (int i = 3; i < argc; ++i) {
      const std::string_view flag(argv[i]);
      const auto argument = [&]() -> std::string_view {
        if (++i == argc) error("missing argument for " + std::string(flag));
        return argv[i];
      };
      if (flag == "--green") binding(greens, argument());
      else if (flag == "--blue") binding(blues, argument());
      else if (flag == "--red") binding(red, argument());
      else if (flag == "--hot") options.hot_threshold = number<size_t>(argument());
      else if (flag == "--max-steps") options.step_limit = number<size_t>(argument());
      else if (flag == "--native") options.native_loops = true;
      else if (flag == "--trace-ir") trace_ir = true;
      else if (flag == "--compile-only") compile_only = true;
      else if (flag == "--dump") dump = argument();
      else error("unknown flag: " + std::string(flag));
    }
    if (compile_only && (trace_ir || !red.empty()))
      error("--compile-only does not run or record traces");
    auto static_values = greens;
    for (const auto& [name, value] : blues)
      if (!static_values.emplace(name, value).second) error("conflicting stages for " + name);

    constexpr size_t source_limit = 1024 * 1024;
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) error("cannot read source");
    std::string source(source_limit + 1, '\0');
    file.read(source.data(), static_cast<std::streamsize>(source.size()));
    source.resize(static_cast<size_t>(file.gcount()));
    if (file.bad()) error("source read failed");
    if (source.size() > source_limit) error("source too large");
    const auto compiled = frontend::lower(source, argv[2], static_values);
    if (!compiled) error(compiled.error().message);
    const auto& module = compiled.value();
    for (const auto& p : module.parameters) {
      if ((p.role == frontend::Role::Green && !greens.contains(p.name)) ||
          (p.role == frontend::Role::Blue && !blues.contains(p.name)))
        error("supplied binding does not match declared stage: " + p.name);
    }
    if (!dump.empty()) {
      if (dump == "-") std::cout << frontend::print(module);
      else {
        std::ofstream out(dump, std::ios::binary);
        out << frontend::print(module);
        if (!out) error("cannot write tape listing");
      }
    }
    if (compile_only) return 0;
    const auto run = frontend::execute(module, red, options);
    if (!run) error(run.error().message);
    const auto& result = run.value();
    if (result.state.stack.size() != 1 || result.suspended) error("execution did not return one scalar");
    std::cout << "result=";
    if (module.returns_boolean) std::cout << (result.state.stack.back() ? "true" : "false");
    else std::cout << result.state.stack.back();
    std::cout << "\niterations=" << result.completed_trace_iterations << " side_exits="
      << result.side_exits.size() << " native_entries=" << result.native_entries << '\n';
    for (const auto& exit : result.side_exits) {
      const auto& source_pos = module.source.at(exit.resume_pc);
      std::cout << "deopt pc=" << exit.resume_pc << " source=" << source_pos.line
                << ':' << source_pos.column << " steps=" << exit.steps << '\n';
    }
    if (trace_ir) {
      uint32_t id = 0;
      for (const auto& path : result.traces) {
        const auto trace = ltrace::structured(module, path, ++id);
        if (!trace) error(trace.error().message);
        const auto rewritten = ltrace::rewrite(trace.value());
        if (!rewritten) error(rewritten.error().message);
        std::cout << limestone::traceml::trace_ir::print(rewritten.value().trace);
      }
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << argv[1] << ": " << e.what() << '\n';
    return 1;
  }
}

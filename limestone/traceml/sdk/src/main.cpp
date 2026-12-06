#include <traceml/sdk.hpp>

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
int usage() {
  std::cerr <<
      "usage: traceml-sdk --plugin /absolute/file [--plugin /absolute/file ...] COMMAND\n"
      "  list\n"
      "  run CAPABILITY                  (request bytes from stdin)\n"
      "  pipe INPUT_FORMAT ID [ID ...]    (request bytes from stdin)\n"
      "Only load native plugins that you trust.\n";
  return 64;
}
traceml::sdk::Bytes read_input(std::size_t limit) {
  traceml::sdk::Bytes result;
  std::array<char, 4096> buf{};
  while (std::cin) {
    std::cin.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    const auto count = static_cast<std::size_t>(std::cin.gcount());
    if (count > limit - result.size())
      throw std::length_error("stdin exceeds SDK input limit");
    const auto *p = reinterpret_cast<const std::uint8_t *>(buf.data());
    result.insert(result.end(), p, p + count);
  }
  if (std::cin.bad() || !std::cin.eof())
    throw std::runtime_error("cannot read SDK input bytes");
  return result;
}
int print(traceml::sdk::Result r) {
  if (!r.diagnostics.empty())
    std::cerr << r.diagnostics << (r.diagnostics.back() == '\n' ? "" : "\n");
  if (r.status != TRACEML_SDK_OK) {
    std::cerr << "traceml-sdk: " << traceml::sdk::status_name(r.status) << '\n';
    return r.status;
  }
  if (!r.output.empty())
    std::cout.write(reinterpret_cast<const char *>(r.output.data()),
                    static_cast<std::streamsize>(r.output.size()));
  std::cout.flush();
  if (!std::cout) throw std::runtime_error("could not write SDK response to stdout");
  return 0;
}
}  // namespace

int main(int argc, char **argv) {
  using namespace traceml::sdk;
  try {
    int pos = 1;
    if (argc == 2 && std::string_view(argv[pos]) == "--help") {
      usage();
      return 0;
    }
    std::vector<std::string_view> plugins;
    while (pos + 1 < argc && std::string_view(argv[pos]) == "--plugin") {
      plugins.emplace_back(argv[pos + 1]);
      pos += 2;
    }
    if (plugins.empty() || pos >= argc)
      return usage();
    const std::string_view command(argv[pos++]);
    const bool list = command == "list" && pos == argc;
    const bool run = command == "run" && pos + 1 == argc;
    const bool pipe = command == "pipe" && pos + 1 < argc;
    if (!list && !run && !pipe)
      return usage();
    Registry plugins_loaded;
    for (auto file : plugins)
      plugins_loaded.load(file);
    if (list) {
      for (const auto &c : plugins_loaded.list())
        std::cout << c.plugin << '\t' << kind_name(c.kind) << '\t' << c.id
                  << '\t' << c.input_format << '\t' << c.output_format << '\n';
      return 0;
    }
    const Limits limits{};
    const auto input = read_input(limits.input);
    if (run)
      return print(plugins_loaded.run(argv[pos], input, limits));
    const std::string_view format(argv[pos++]);
    std::vector<Stage> stages;
    while (pos < argc)
      stages.push_back({argv[pos++]});
    return print(plugins_loaded.run_pipeline(stages, format, input, limits));
  } catch (const std::length_error &e) {
    std::cerr << "traceml-sdk: " << e.what() << '\n';
    return TRACEML_SDK_LIMIT;
  } catch (const std::exception &e) {
    std::cerr << "traceml-sdk: " << e.what() << '\n';
    return TRACEML_SDK_FAILED;
  }
}

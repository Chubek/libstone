#include <traceml/sdk.hpp>

#include <array>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool ok, const char *why) {
  if (!ok) throw std::runtime_error(why);
}
template<class F> void reject(F fn, std::string_view expected) {
  try {
    fn();
  } catch (const std::runtime_error &e) {
    require(std::string_view(e.what()).find(expected) != std::string_view::npos, e.what());
    return;
  }
  throw std::runtime_error("SDK accepted an invalid module");
}
}  // namespace

int main(int argc, char **argv) {
  using namespace traceml::sdk;
  try {
    require(argc == 6, "expected good, bad ABI, duplicate, missing and second fixtures");
    Registry r;
    reject([&] { r.load("./something.so"); }, "must be absolute");
    try {
      r.load(argv[1]);
    } catch (const std::runtime_error &e) {
      if (std::string_view(e.what()) == "dyninvoke cannot execute this host ABI") {
        std::cout << e.what() << '\n';
        return 77;
      }
      throw;
    }
    reject([&] { r.load(argv[1]); }, "duplicate SDK plugin");
    reject([&] { r.load(argv[2]); }, "incompatible TraceML SDK ABI");
    reject([&] { r.load(argv[3]); }, "duplicate SDK capability");
    reject([&] { r.load(argv[4]); }, "cannot resolve SDK query symbol");
    const auto infos = r.list();
    require(infos.size() == 8, "expected all eight valid capabilities");
    for (std::uint32_t k = TRACEML_SDK_MACHINE; k <= TRACEML_SDK_VERIFICATION; ++k) {
      bool found = false;
      for (const auto &info : infos) found = found || info.kind == k;
      require(found, "missing a capability kind");
    }
    r.load(argv[5]);
    require(r.list().size() == 9, "multiple SDK modules must coexist");
    const Bytes data{'A', 0, 'B', 0xff};
    const std::array<Stage, 4> pipeline{{
      {"fixture.lower"}, {"fixture.validate"}, {"fixture.rewrite"}, {"fixture2.exec", "text/v1"}
    }};
    auto result = r.run_pipeline(pipeline, "text/v1", data);
    require(!result.status && result.output == data, "pipeline must preserve arbitrary bytes");
    require(r.run_pipeline(pipeline, "ir/v1", data).status == TRACEML_SDK_INVALID_INPUT,
            "pipeline must reject mismatch at first stage");

    const std::array<Stage, 2> bad_pipeline{{{"fixture.verify"}, {"fixture.lower"}}};
    require(r.run_pipeline(bad_pipeline, "ir/v1", data).status == TRACEML_SDK_INVALID_INPUT,
            "all pipeline types must be checked before invoking the first stage");
    const std::array<Stage, 2> blocked_pipeline{{{"fixture.verify"}, {"fixture.exec"}}};
    result = r.run_pipeline(blocked_pipeline, "ir/v1", data);
    require(result.status == TRACEML_SDK_UNKNOWN && result.output.empty() &&
            result.diagnostics == "cannot check this property", "unknown verification is not a pass");
    require(r.run("not-installed", data).status == TRACEML_SDK_UNSUPPORTED,
            "failed plugin load must not mutate the registry");
    Limits limits;
    limits.input = 3;
    require(r.run("fixture.exec", data, limits).status == TRACEML_SDK_LIMIT,
            "must reject overlong requests");
    limits.input = 4;
    limits.output = 7;
    result = r.run("fixture.limit", data, limits);
    require(result.status == TRACEML_SDK_LIMIT && result.output.empty(),
            "must catch a plugin ignoring a sink error");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

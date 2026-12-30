#include "internal.hpp"
#include "shiba30_repair.h"

void preprocess_c23(sh_context &, sh_preprocess_options);

void sh_context::preprocess() {
    if (preparer == "identity") {
        source = original;
        return;
    }
    if (preparer == "c23") {
        preprocess_c23(*this, {});
        return;
    }
    customPrepared = true;
    generatedFile = file + " (prepared)";
    preparing = true;
    struct Guard { bool &running; ~Guard() { running = false; } } guard{preparing};
    source = invoke(SH_PREPARE, preparer, file, original, 1);
    require(source.size() <= policy.input_bytes, "prepared input exceeds policy limit");
    // Mappings are claims by the provider: admit only exact byte identity.
    vector<PreparedMapping> merged;
    for (const auto &m : preparedMappings) {
        require(m.end <= source.size() &&
                string_view(source).substr(m.begin,m.end-m.begin) ==
                string_view(original).substr(m.original,m.end-m.begin),
                "preparation mapping does not identify copied original bytes");
        if (!merged.empty() && merged.back().end == m.begin &&
                merged.back().original + merged.back().end - merged.back().begin == m.original) {
            merged.back().end = m.end;
        } else merged.push_back(m);
    }
    preparedMappings.swap(merged);
}
std::optional<ShibaDiagnostics::Span> sh_context::preparedSpan(size_t begin, size_t end) const {
    if (begin > end || end > source.size()) return {};
    if (source == original) return std::pair{begin,end};
    auto it = std::upper_bound(preparedMappings.begin(),preparedMappings.end(),begin,
        [](size_t off,const auto &m) { return off < m.begin; });
    if (it == preparedMappings.begin()) return {};
    --it;
    // At a generated boundary, do not claim a physical insertion point.
    if (begin < it->begin || end > it->end ||
            (begin == end && ((begin == it->end && begin != source.size()) ||
                            (begin == it->begin && begin != 0)))) return {};
    return std::pair{it->original + begin-it->begin,it->original + end-it->begin};
}

void sh_context::resetTranslation() noexcept {
    stage = idle;
    resetPipelineResult();
    file.clear();
    original.clear();
    source.clear();
    output.clear();
    payload.clear();
    target.clear();
    format.clear();
    sink.clear();
    path.clear();
    for (auto &tree : trees) {
        tree.nodes.clear();
        tree.root = SH_NONE;
    }
    extensionNodes.clear();
    ir.clear();
    edges.clear();
    pragmas.clear();
    origins.clear();
    includedFiles.clear();
    filenames.clear();
    logicalFile.clear();
    generatedFile.clear();
    preparedMappings.clear();
    customPrepared = preparing = false;
}
void sh_context::setInput(const void *data, size_t size, const char *filename) {
    require((data || !size) && size <= policy.input_bytes, "invalid input or exceeds policy byte limit");
    // Both arguments may refer to a previous result.
    string inputBytes(size ? static_cast<const char *>(data) : "", size);
    string inputFile = filename ? filename : "<input>";
    resetTranslation();
    error.clear();
    stage = input;
    original = std::move(inputBytes);
    file = std::move(inputFile);
    repairRawMode = false;
    resetSemantics();
    diagnostics.reset(file, original);
    sh_repair_clear_results(this);
    require(original.find('\0') == string::npos, "NUL in source");
}
int sh_preprocess(sh_context *c, const void *data, size_t size, const char *filename,
                  const sh_preprocess_options *options) {
    return c && c->withTranslation([&] {
        auto opt = options ? *options : sh_preprocess_options{};
        c->setInput(data, size, filename);
        c->no_pp = false;
        c->imports = opt.allow_import && sh_policy_allows(c, SH_ALLOW_IMPORTS);
        c->no_system = opt.no_system_includes || !sh_policy_allows(c, SH_ALLOW_IMPORTS);
        c->no_scripts = opt.no_scripts || !sh_policy_allows(c, SH_ALLOW_SCRIPTS);
        preprocess_c23(*c, opt);
        require(c->source.size() <= c->policy.output_bytes, "preprocessor output exceeds policy limit");
        c->output = c->source;
        c->stage = sh_context::done;
    });
}

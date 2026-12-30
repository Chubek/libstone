#pragma once
#include "shiba30.h"
#include "shiba30_policy.h"
#include "semantic_facts.hpp"
#include "diagnostics.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using std::string;
using std::string_view;
using std::vector;
using Ids = vector<sh_id>;
inline void require(bool test, const string &message) {
    if (!test) throw std::runtime_error(message);
}
constexpr size_t limit = 64u << 20;
struct Node {
    string kind, text;
    size_t begin, end;
    Ids children;
    sh_node view() const {
        return {kind.c_str(), text.c_str(), begin, end, children.data(), children.size()};
    }
};
struct Tree {
    std::deque<Node> nodes;
    sh_id root = SH_NONE;
    size_t max_nodes = 2000000u;
    sh_id add(Node n) {
        require(nodes.size() < max_nodes, "tree exceeds node policy limit");
        nodes.push_back(std::move(n));
        return sh_id(nodes.size() - 1);
    }
};
struct Pragma {
    string name, arg;
    size_t line;
};
struct Insn {
    string op, text;
    sh_id origin;
};
struct Edge {
    sh_id from, to;
    string relation;
};
inline const char *atx_slot_name(sh_slot slot) {
    return slot == SH_DECLARATION ? "declaration" : slot == SH_STATEMENT ? "statement" : "primary";
}
struct Atx;
struct Shard;
struct ShibaRepairState;
namespace tourchstone::dynload {
class Library;
}
struct ChildContract {
    string kind, text;
    bool checkText;
};
namespace pp {
struct Macros;
}
struct Handler {
    sh_handler fn = nullptr;
    void *user = nullptr;
    string language, script;
    std::shared_ptr<tourchstone::dynload::Library> library{};
};
struct sh_context {
    sh_policy policy = sh_default_policy();
    string error, file, original, source, output, payload;
    string pipeline, language = "c23", preparer = "c23", target, format, sink, path;
    bool no_pp = false, imports = false, no_system = false, no_scripts = false, running = false;
    bool semanticAnalysis = false, repairRawMode = false;
    bool semanticPublishing = false, semanticHardError = false, semanticDesugared = false;
    sh_semantic_state semanticState = SH_SEMANTIC_NOT_RUN;
    uint64_t semanticRevision = 0;
    string semanticProvider = "c23";
    SemanticFacts semanticFacts;
    sh_semantic_target semanticTarget = semanticFacts.target;
    std::map<string, SemRegistration> semanticProviders;
    vector<std::pair<string, SemRegistration>> semanticRules;
    std::map<sh_semantic_stage,SemRegistration> semanticStages;
    ShibaDiagnostics diagnostics;
    std::shared_ptr<ShibaRepairState> repairState;
    void invalidateSemantics() noexcept {
        invalidateIRVerification();
        ++semanticRevision;
        if (semanticState != SH_SEMANTIC_NOT_RUN) semanticState = SH_SEMANTIC_STALE;
    }
    void resetSemantics();
    void reportFailure() noexcept;
    void analyzeSelected();
    void emitSemantic(sh_id, const char *, const char *, bool);
    std::optional<ShibaDiagnostics::Span> originalSpan(size_t, size_t) const;

    unsigned cStandard = 202311;
    vector<string> includes, defines;
    std::map<std::pair<sh_hook, string>, Handler> hooks;
    std::map<string, std::shared_ptr<Shard>> shards;
    std::map<sh_phase, vector<std::pair<sh_pass, void *>>> passes;
    std::deque<string> luaStages;
    std::map<string, string> luaPlugins;
    pp::Macros *activeMacros = nullptr;
    sh_write stdoutWriter = nullptr, stderrWriter = nullptr;
    void *stdoutUser = nullptr, *stderrUser = nullptr;
    std::map<string, std::pair<size_t, size_t>> contracts;
    std::map<string, std::map<size_t, ChildContract>> childContracts;
    vector<std::shared_ptr<Atx>> atx;
    Tree trees[2];
    std::map<sh_id, std::pair<sh_slot, string>> extensionNodes;
    std::deque<Insn> ir;
    // Trusted adapter annotation; invalidated by every native IR/AST edit.
    string irVerification;
    uint64_t irVerificationRevision = 0;
    sh_semantic_state irVerificationStatus = SH_SEMANTIC_NOT_RUN;
    vector<vector<string>> irEffects;
    vector<string> irSyntheticOrigins;
    void invalidateIRVerification() noexcept {
        irVerification.clear();
        irEffects.clear();
        irSyntheticOrigins.clear();
    }
    std::deque<Edge> edges;
    std::deque<Pragma> pragmas;
    struct Origin {
        size_t offset, line;
        const string *name;
        const string *physical;
    };
    std::set<string> filenames;
    vector<Origin> origins;
    vector<string> includedFiles;
    string logicalFile, generatedFile;
    struct PreparedMapping { size_t begin, end, original; };
    vector<PreparedMapping> preparedMappings;
    bool preparing = false, customPrepared = false;
    std::optional<ShibaDiagnostics::Span> preparedSpan(size_t begin, size_t end) const;
    enum Stage { idle, input, prepared, parsed, transformed, adapted, rendered, done } stage = idle;
    struct PipelineStage {
        string name;
        sh_artifact_level level;
        sh_pass callback = nullptr;
        void *user = nullptr;
        string engine, source, filename; // set for script stages
        std::shared_ptr<void> owner; // set for owned native stages
    };
    struct PipelineTrace {
        string name;
        sh_artifact_level level;
        bool builtin;
    };
    std::map<string, PipelineStage> pipelineStages;
    std::map<string, vector<string>> pipelineBefore, pipelineAfter;
    std::map<string, string> pipelineAnchors;
    vector<PipelineTrace> pipelineTrace;
    std::map<string, string> pipelinePayloads;
    std::set<string> pipelineExecuted;
    string pipelineStop, pipelineHandoff, pipelineActive, pipelineSnapshot;
    sh_pipeline_handoff pipelineHandoffFn = nullptr;
    void *pipelineHandoffUser = nullptr;
    sh_artifact_level pipelineArtifact = SH_ARTIFACT_INPUT;
    size_t pipelinePayloadBytes = 0;
    bool pipelineCallback = false, pipelineHandoffRunning = false;
    bool pipelineAllowsAstMutation() const noexcept {
        return !pipelineHandoffRunning && (!pipelineCallback ||
            (pipelineArtifact >= SH_ARTIFACT_PARSED && pipelineArtifact <= SH_ARTIFACT_TRANSFORMED));
    }
    bool pipelineAllowsIrMutation() const noexcept {
        return !pipelineHandoffRunning && (!pipelineCallback || pipelineArtifact == SH_ARTIFACT_ADAPTED);
    }
    void resetPipelineResult() noexcept;

    void check(bool result, const string &msg) const {
        require(result && error.empty(), error.empty() ? msg : error);
    }
    template <class F> int protect(F f) noexcept {
        try {
            f();
            return 1;
        } catch (const std::exception &e) {
            try {
                error = e.what();
            } catch (...) {
            }
        } catch (...) {
            try {
                error = "unknown exception";
            } catch (...) {
            }
        }
        return 0;
    }
    void resetTranslation() noexcept;
    void setInput(const void *data, size_t size, const char *filename);
    template <class F> int withTranslation(F run) {
        if (running) return sh_fail(this, "compilation locked during compilation or callbacks");
        running = true;
        int result = protect([&] { run(); require(!diagnostics.has_errors(), diagnostics.last_error()); });
        if (!result) {
            reportFailure();
            if (semanticAnalysis && (semanticState != SH_SEMANTIC_NOT_RUN || semanticHardError))
                semanticState = SH_SEMANTIC_INVALID;
            resetTranslation();
        }
        running = false;
        return result;
    }
    string invoke(sh_hook, const string &, const string &, string_view, size_t = 0);
    string script(const string &, const string &, const string &, size_t, string_view = {});
    void validate();
    void analyzeC23();
    void desugar();
    void checkDesugared();
    void passesFor(sh_phase);
    void adapt();
    void parse();
    void preprocess();
    void render();
    void deliver();
    void run();
};
void parse_c(sh_context &);
void register_atx(sh_context &, const sh_atx_spec &);
string xml_tree(const sh_context &);
extern "C" int stream_xml(const char *, size_t, sh_event, void *);

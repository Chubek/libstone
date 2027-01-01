/** @file Jiterati-Pass.hpp
 *  @brief Executable pass pipelines and function-local analysis results.
 */
#ifndef JITERATI_PASS_HPP_INCLUDED
#define JITERATI_PASS_HPP_INCLUDED

#include "Jiterati.hpp"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace jiterati {

class AnalysisManager;

/** Results of the most recent function processed by an analysis pass.
 *  Register colors are virtual, target-independent; -1 denotes a spill.
 *  Results must be recomputed after modifying their input function.
 */
struct PassResult {
    std::vector<Block*> postorder;
    std::unordered_map<Block*, std::unordered_set<Block*>> dominators;
    std::unordered_map<Block*, std::unordered_set<uint32_t>> live_in, live_out;
    std::unordered_set<uint32_t> escaping_allocas;
    std::unordered_map<uint32_t, int> registers;
};

/** Base interface for registered analyses and transformations. */
class Pass {
public:
    virtual ~Pass() = default;
    virtual std::string name() const = 0;
    virtual bool is_analysis() const { return false; }
    virtual bool is_transform() const { return false; }
    /** Analysis output, or nullptr for transformations. */
    virtual PassResult const* result() const { return nullptr; }
    /** Function analyses required before executing this pass. */
    virtual std::vector<std::string> required_analyses() const { return {}; }
    /** Function analyses whose cached results survive this function pass. */
    virtual std::vector<std::string> preserved_analyses() const { return {}; }
};

class FunctionPass : public virtual Pass {
public:
    virtual void run(Function& fn) = 0;
    /** Contextual entry point; existing passes can keep implementing run(fn). */
    virtual void run_with_analyses(Function& fn, AnalysisManager const&) { run(fn); }
};

class ModulePass : public virtual Pass {
public:
    virtual void run(Module& m) = 0;
    /** Required analyses are available for each function in the input module. */
    virtual void run_with_analyses(Module& m, AnalysisManager const&) { run(m); }
};

class AnalysisPass : public virtual Pass {
public:
    virtual bool is_analysis() const final { return true; }
};

class TransformPass : public virtual Pass {
public:
    virtual bool is_transform() const final { return true; }
};

/** Function analysis snapshots; results contain pointers into the input IR. */
class AnalysisManager {
public:
    /** Return a cached result, or nullptr if absent or invalidated. */
    PassResult const* find(Function const& fn, std::string_view name) const;
private:
    friend class PassManager;
    std::unordered_map<Function const*, std::unordered_map<std::string, PassResult>> results_;
};

/** Ordered pipeline with lazy function-analysis dependencies and invalidation. */
class PassManager {
public:
    using AnalysisFactory = std::function<std::unique_ptr<Pass>()>;

    void add(std::unique_ptr<Pass> pass);
    /** Register a factory for a named SDK function analysis. */
    void register_analysis(std::string name, AnalysisFactory factory);
    /** Execute in insertion order. Cache is reset at the start of each run and on failure. */
    void run(Module& m);
    /** Results of the last successful run. Invalidate before editing the input externally. */
    AnalysisManager const& analyses() const { return analyses_; }
    void invalidate();

private:
    void require(Function& fn, std::string_view name);
    void run_function_pass(Function& fn, FunctionPass& pass);
    std::vector<std::unique_ptr<Pass>> passes_;
    std::unordered_map<std::string, AnalysisFactory> factories_;
    std::unordered_set<std::string> resolving_;
    AnalysisManager analyses_;
    bool running_ = false;
};

/** Built-in pass descriptor. Names are canonical kebab-case JPL tokens. */
struct PassInfo {
    std::string_view name;
    std::string_view class_name;
    std::string_view description;
    bool analysis;
};

/** Return the deterministic built-in pass catalog. */
std::vector<PassInfo> const& available_passes();
/** Create a built-in pass; accepts canonical names, class names and legacy aliases.
 *  @throws std::invalid_argument for unknown names.
 */
std::unique_ptr<Pass> create_pass(std::string_view name);
/** Parse semicolon/whitespace-delimited pass names into an executable pipeline.
 *  @throws std::invalid_argument for unknown names.
 */
PassManager parse_jpl_pipeline(std::string_view source);

} // namespace jiterati

#endif // JITERATI_PASS_HPP_INCLUDED

#include "Jiterati-Pass.hpp"

#include <exception>
#include <stdexcept>

namespace jiterati {

std::string_view canonical_pass_name(std::string_view name);

PassResult const* AnalysisManager::find(Function const& fn, std::string_view name) const {
    auto function = results_.find(&fn);
    if (function == results_.end()) return nullptr;
    auto result = function->second.find(std::string(canonical_pass_name(name)));
    return result == function->second.end() ? nullptr : &result->second;
}

void PassManager::add(std::unique_ptr<Pass> pass) {
    if (running_) throw std::logic_error("cannot add a pass during execution");
    if (!pass || pass->name().empty() ||
        (!dynamic_cast<FunctionPass*>(pass.get()) && !dynamic_cast<ModulePass*>(pass.get())) ||
        (pass->is_analysis() && pass->is_transform())) {
        throw std::invalid_argument("invalid pipeline pass");
    }
    passes_.push_back(std::move(pass));
}

void PassManager::register_analysis(std::string name, AnalysisFactory factory) {
    if (running_) throw std::logic_error("cannot register an analysis during execution");
    if (name.empty() || !factory) throw std::invalid_argument("invalid analysis registration");
    auto key = std::string(canonical_pass_name(name));
    for (auto const& info : available_passes()) {
        if (info.name == key) throw std::invalid_argument("reserved pass name: " + name);
    }
    if (!factories_.emplace(std::move(key), std::move(factory)).second) {
        throw std::invalid_argument("duplicate analysis: " + name);
    }
}

void PassManager::invalidate() {
    if (running_) throw std::logic_error("cannot invalidate analyses during execution");
    analyses_.results_.clear();
}

void PassManager::require(Function& fn, std::string_view name) {
    auto key = std::string(canonical_pass_name(name));
    if (resolving_.count(key)) throw std::logic_error("cyclic analysis dependency at " + key);
    if (analyses_.find(fn, key)) return;
    auto factory = factories_.find(key);
    auto pass = factory == factories_.end() ? create_pass(key) : factory->second();
    auto* function_pass = dynamic_cast<FunctionPass*>(pass.get());
    if (!function_pass || dynamic_cast<ModulePass*>(pass.get()) || !pass->is_analysis() ||
        pass->is_transform() || canonical_pass_name(pass->name()) != key) {
        throw std::invalid_argument("expected a function analysis named " + key);
    }
    run_function_pass(fn, *function_pass);
    if (!analyses_.find(fn, key)) throw std::logic_error("analysis produced no result: " + key);
}

void PassManager::run_function_pass(Function& fn, FunctionPass& pass) {
    auto key = std::string(canonical_pass_name(pass.name()));
    if (!resolving_.insert(key).second) {
        throw std::logic_error("cyclic analysis dependency at " + key);
    }
    for (auto const& name : pass.required_analyses()) require(fn, name);
    pass.run_with_analyses(fn, analyses_);
    if (pass.is_analysis()) {
        if (auto* result = pass.result()) analyses_.results_[&fn].insert_or_assign(key, *result);
    } else {
        auto cached = analyses_.results_.find(&fn);
        if (cached != analyses_.results_.end()) {
            std::unordered_set<std::string> preserved;
            for (auto const& name : pass.preserved_analyses()) {
                preserved.emplace(canonical_pass_name(name));
            }
            auto& results = cached->second;
            for (auto it = results.begin(); it != results.end();) {
                if (preserved.count(it->first)) ++it;
                else it = results.erase(it);
            }
        }
    }
    resolving_.erase(key);
}

void PassManager::run(Module& m) {
    invalidate();
    running_ = true;
    try {
        for (auto& pass : passes_) {
            try {
                if (auto* module_pass = dynamic_cast<ModulePass*>(pass.get())) {
                    for (auto const& name : pass->required_analyses()) {
                        for (auto const& fn : m.functions()) {
                            if (!fn) throw std::logic_error("null function in pass input");
                            require(*fn, name);
                        }
                    }
                    module_pass->run_with_analyses(m, analyses_);
                    if (!pass->is_analysis()) analyses_.results_.clear();
                } else {
                    auto& function_pass = dynamic_cast<FunctionPass&>(*pass);
                    // A function pass may edit its CFG, but does not own the module function list.
                    auto const count = m.functions().size();
                    for (std::size_t i = 0; i < count; ++i) {
                        auto* fn = m.functions()[i].get();
                        if (!fn) throw std::logic_error("null function in pass input");
                        run_function_pass(*fn, function_pass);
                        if (m.functions().size() != count || m.functions()[i].get() != fn) {
                            throw std::logic_error("function pass changed the module function list");
                        }
                    }
                }
            } catch (std::exception const& error) {
                std::throw_with_nested(std::runtime_error("pass " + pass->name() + ": " + error.what()));
            }
        }
    } catch (...) {
        resolving_.clear();
        analyses_.results_.clear();
        running_ = false;
        throw;
    }
    running_ = false;
}

} // namespace jiterati

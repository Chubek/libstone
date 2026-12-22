#include "extensions.h"
#include <unordered_map>

namespace domtex {

struct ExtensionManager::Impl {
    std::vector<std::unique_ptr<Extension>> extensions;
    std::unordered_map<std::string, bool> enabled;
};

ExtensionManager::ExtensionManager() : impl_(std::make_unique<Impl>()) {}
ExtensionManager::~ExtensionManager() = default;

void ExtensionManager::register_extension(std::unique_ptr<Extension> ext) {
    impl_->enabled[ext->name()] = true;
    impl_->extensions.push_back(std::move(ext));
}

void ExtensionManager::enable(const std::string& name) { impl_->enabled[name] = true; }
void ExtensionManager::disable(const std::string& name) { impl_->enabled[name] = false; }
bool ExtensionManager::is_enabled(const std::string& name) const {
    auto it = impl_->enabled.find(name);
    return it != impl_->enabled.end() && it->second;
}

void ExtensionManager::initialize_all(Engine& engine) {
    for (auto& ext : impl_->extensions) {
        if (is_enabled(ext->name())) ext->initialize(engine);
    }
}

void ExtensionManager::shutdown_all() {
    for (auto& ext : impl_->extensions) ext->shutdown();
}

void ExtensionManager::fire_begin_document() {
    for (auto& ext : impl_->extensions)
        if (is_enabled(ext->name())) ext->begin_document();
}

void ExtensionManager::fire_end_document() {
    for (auto& ext : impl_->extensions)
        if (is_enabled(ext->name())) ext->end_document();
}

void ExtensionManager::fire_begin_page(int page) {
    for (auto& ext : impl_->extensions)
        if (is_enabled(ext->name())) ext->begin_page(page);
}

void ExtensionManager::fire_end_page(int page) {
    for (auto& ext : impl_->extensions)
        if (is_enabled(ext->name())) ext->end_page(page);
}

std::vector<std::string> ExtensionManager::list_extensions() const {
    std::vector<std::string> names;
    for (const auto& ext : impl_->extensions) names.push_back(ext->name());
    return names;
}

} // namespace domtex

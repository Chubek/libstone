#include "registers.h"

namespace quotex {

struct RegisterSet::Impl {
    std::vector<int32_t> counts;
    std::vector<double> dimens;
    std::vector<double> skips;
    std::vector<double> muskips;
    std::vector<std::string> toks;
    std::unordered_map<std::string, std::pair<RegisterKind, RegisterValue>> named;
};

RegisterSet::RegisterSet() : impl_(std::make_unique<Impl>()) {}
RegisterSet::~RegisterSet() = default;

int RegisterSet::allocate(RegisterKind kind) {
    switch (kind) {
        case RegisterKind::Count:
            impl_->counts.push_back(0);
            return static_cast<int>(impl_->counts.size()) - 1;
        case RegisterKind::Dimen:
            impl_->dimens.push_back(0.0);
            return static_cast<int>(impl_->dimens.size()) - 1;
        case RegisterKind::Skip:
            impl_->skips.push_back(0.0);
            return static_cast<int>(impl_->skips.size()) - 1;
        case RegisterKind::Muskip:
            impl_->muskips.push_back(0.0);
            return static_cast<int>(impl_->muskips.size()) - 1;
        case RegisterKind::Toks:
            impl_->toks.push_back("");
            return static_cast<int>(impl_->toks.size()) - 1;
        case RegisterKind::Box:
            return 0; // Boxes handled separately
    }
    return 0;
}

void RegisterSet::set(RegisterKind kind, int index, const RegisterValue& value) {
    if (index < 0) return;
    switch (kind) {
        case RegisterKind::Count:
            if (index >= 0 && index < static_cast<int>(impl_->counts.size())) {
                if (std::holds_alternative<int32_t>(value)) impl_->counts[index] = std::get<int32_t>(value);
                else if (std::holds_alternative<double>(value)) impl_->counts[index] = static_cast<int32_t>(std::get<double>(value));
            }
            break;
        case RegisterKind::Dimen:
            if (index >= 0 && index < static_cast<int>(impl_->dimens.size())) {
                if (std::holds_alternative<double>(value)) impl_->dimens[index] = std::get<double>(value);
                else impl_->dimens[index] = static_cast<double>(std::get<int32_t>(value));
            }
            break;
        case RegisterKind::Skip:
            if (index >= 0 && index < static_cast<int>(impl_->skips.size())) {
                impl_->skips[index] = std::holds_alternative<double>(value) ? std::get<double>(value)
                                                                           : static_cast<double>(std::get<int32_t>(value));
            }
            break;
        case RegisterKind::Muskip:
            if (index >= 0 && index < static_cast<int>(impl_->muskips.size())) {
                impl_->muskips[index] = std::holds_alternative<double>(value) ? std::get<double>(value)
                                                                             : static_cast<double>(std::get<int32_t>(value));
            }
            break;
        case RegisterKind::Toks:
            if (index >= 0 && index < static_cast<int>(impl_->toks.size())) {
                if (std::holds_alternative<std::string>(value)) impl_->toks[index] = std::get<std::string>(value);
            }
            break;
        case RegisterKind::Box:
            break;
    }
}

RegisterValue RegisterSet::get(RegisterKind kind, int index) const {
    switch (kind) {
        case RegisterKind::Count:
            return (index >= 0 && index < static_cast<int>(impl_->counts.size())) ? RegisterValue{impl_->counts[index]} : RegisterValue{int32_t(0)};
        case RegisterKind::Dimen:
            return (index >= 0 && index < static_cast<int>(impl_->dimens.size())) ? RegisterValue{impl_->dimens[index]} : RegisterValue{0.0};
        case RegisterKind::Skip:
            return (index >= 0 && index < static_cast<int>(impl_->skips.size())) ? RegisterValue{impl_->skips[index]} : RegisterValue{0.0};
        case RegisterKind::Muskip:
            return (index >= 0 && index < static_cast<int>(impl_->muskips.size())) ? RegisterValue{impl_->muskips[index]} : RegisterValue{0.0};
        case RegisterKind::Toks:
            return (index >= 0 && index < static_cast<int>(impl_->toks.size())) ? RegisterValue{impl_->toks[index]} : RegisterValue{std::string{}};
        case RegisterKind::Box:
            return int32_t(0);
    }
    return int32_t(0);
}

void RegisterSet::set_named(const std::string& name, RegisterKind kind,
                            const RegisterValue& value) {
    impl_->named[name] = {kind, value};
}

std::optional<RegisterValue> RegisterSet::get_named(const std::string& name) const {
    auto it = impl_->named.find(name);
    if (it != impl_->named.end()) return it->second.second;
    return std::nullopt;
}

int RegisterSet::count(RegisterKind kind) const {
    switch (kind) {
        case RegisterKind::Count: return static_cast<int>(impl_->counts.size());
        case RegisterKind::Dimen: return static_cast<int>(impl_->dimens.size());
        case RegisterKind::Skip: return static_cast<int>(impl_->skips.size());
        case RegisterKind::Muskip: return static_cast<int>(impl_->muskips.size());
        case RegisterKind::Toks: return static_cast<int>(impl_->toks.size());
        case RegisterKind::Box: return 0;
    }
    return 0;
}

} // namespace quotex

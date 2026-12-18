#pragma once

#include <memory>
#include <string>
#include <utility>

namespace firestone::meta {

// Names are local to one expansion stage. Extensions share their prior entries.
class HideSet {
public:
    bool contains(const std::string& name) const {
        for (auto entry = head_.get(); entry; entry = entry->previous.get()) {
            if (entry->name == name) return true;
        }
        return false;
    }

    HideSet with(const std::string& name) const {
        if (contains(name)) return *this;

        HideSet result;
        result.head_ = std::make_shared<Entry>(name, head_);
        return result;
    }

private:
    struct Entry {
        Entry(const std::string& name, std::shared_ptr<Entry> previous)
            : name(name), previous(std::move(previous)) {}

        ~Entry() {
            // Release an unshared tail iteratively, even for long rescan chains.
            while (previous && previous.use_count() == 1) {
                auto tail = std::move(previous);
                previous = std::move(tail->previous);
            }
        }

        std::string name;
        std::shared_ptr<Entry> previous;
    };

    std::shared_ptr<Entry> head_;
};

} // namespace firestone::meta

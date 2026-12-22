#ifndef QUOTEX_EXTENSIONS_EXTENSIONS_H
#define QUOTEX_EXTENSIONS_EXTENSIONS_H

#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace quotex {

class Engine;

// Base class for all built-in extensions
class Extension {
public:
    virtual ~Extension() = default;

    virtual const char* name() const = 0;
    virtual const char* version() const = 0;

    // Lifecycle hooks
    virtual void initialize(Engine& engine) {}
    virtual void shutdown() {}

    // Document hooks
    virtual void begin_document() {}
    virtual void end_document() {}
    virtual void begin_page(int page) {}
    virtual void end_page(int page) {}
};

class ExtensionManager {
public:
    ExtensionManager();
    ~ExtensionManager();

    // Register a built-in extension
    void register_extension(std::unique_ptr<Extension> ext);

    // Enable/disable an extension by name
    void enable(const std::string& name);
    void disable(const std::string& name);

    // Check if enabled
    bool is_enabled(const std::string& name) const;

    // Initialize all enabled extensions
    void initialize_all(Engine& engine);

    // Shutdown all extensions
    void shutdown_all();

    // Fire hooks
    void fire_begin_document();
    void fire_end_document();
    void fire_begin_page(int page);
    void fire_end_page(int page);

    // List registered extensions
    std::vector<std::string> list_extensions() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif

#include "ccamr_extensions.hpp"

#include <cephyr/config.hpp>
#include <cephyr/diagnostics.hpp>
#include <ccamr/vm.hpp>
#include "headstone/CCAMR/tools/ppx_process.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <deque>
#include <fcntl.h>
#include <limits>
#include <optional>
#include <ranges>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace cephyr {
namespace {

namespace fs = std::filesystem;
using ccamr::Span;
using ccamr::State;
using ccamr::Value;
using Args = std::span<const Value>;

constexpr std::size_t source_limit = 1024 * 1024;
constexpr std::size_t header_limit = 8192;
constexpr std::string_view header_name = "CephyrExtension";
constexpr std::string_view header_example = R"({!CephyrExtension:(v1, "MyExtension")})";

bool valid_selection(std::string_view value) {
    return !value.empty() && value != "-" && value.size() <= 4096 &&
           std::ranges::none_of(value, [](unsigned char ch) { return ch < 0x20 || ch == 0x7f; });
}

std::optional<std::string> extension_name(std::string_view source) {
    if (!source.starts_with("{!"))
        return std::nullopt;
    auto header = ccamr::Parser::leading_directive(source.substr(0, header_limit));
    if (!header || header->name != header_name || !header->target.empty() ||
        header->params.size() != 1 || header->params.front() != "v1" ||
        !header->value || !valid_selection(*header->value) ||
        header->value->find('/') != std::string::npos)
        return std::nullopt;
    return std::move(header->value);
}

// A probe reads only enough to identify a candidate. The selected file is
// reopened, read in full, and its identity is checked again before execution.
std::optional<std::string> read_script(const fs::path &path, Diagnostics *diagnostics) {
    struct File {
        int fd;
        ~File() { if (fd >= 0) close(fd); }
    } file{open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)};
    const auto fail = [&](std::string message) -> std::optional<std::string> {
        if (diagnostics)
            diagnostics->error("cephyr.extension.file", message, Location{path.string()});
        return std::nullopt;
    };
    const auto io_error = [&] {
        return fail("cannot read CCAMR extension: " +
                    std::error_code(errno, std::generic_category()).message());
    };
    struct stat info{};
    if (file.fd < 0 || fstat(file.fd, &info) < 0)
        return io_error();
    if (!S_ISREG(info.st_mode))
        return fail("CCAMR extension must be a regular file");
    if (diagnostics && info.st_size > static_cast<off_t>(source_limit))
        return fail("CCAMR extension exceeds the source size limit");

    const auto limit = diagnostics ? source_limit + 1 : header_limit;
    std::string source;
    std::array<char, 4096> buffer;
    while (source.size() < limit) {
        const auto count = read(file.fd, buffer.data(), std::min(buffer.size(), limit - source.size()));
        if (count == 0)
            break;
        if (count < 0) {
            if (errno == EINTR)
                continue;
            return io_error();
        }
        source.append(buffer.data(), static_cast<std::size_t>(count));
    }
    if (diagnostics && source.size() > source_limit)
        return fail("CCAMR extension exceeds the source size limit");
    return source;
}

std::vector<fs::path> search_dirs(const ExtensionConfig &config) {
    if (config.search_dirs)
        return *config.search_dirs;
    std::vector<fs::path> dirs;
    if (const char *env = std::getenv("CEPHYR_EXTENSION_PATH")) {
        for (auto part : std::string_view(env) | std::views::split(':')) {
            if (!part.empty())
                dirs.emplace_back(std::string_view(part.begin(), part.end()));
        }
    }
    return dirs;
}

bool find_script(std::string_view name, const std::vector<fs::path> &dirs,
                 std::optional<fs::path> &match, Diagnostics &diag) {
    for (const auto &dir : dirs) {
        std::error_code error;
        fs::directory_iterator item(dir, error);
        if (error == std::errc::no_such_file_or_directory)
            continue;
        for (; !error && item != fs::directory_iterator{}; item.increment(error)) {
            std::error_code status_error;
            if (!item->is_regular_file(status_error))
                continue;
            auto source = read_script(item->path(), nullptr);
            if (!source)
                continue;
            try {
                if (extension_name(*source) != name)
                    continue;
            } catch (const ccamr::Error &) {
                continue; // Malformed headers do not advertise a canonical name.
            }
            if (match) {
                diag.error("cephyr.extension.ambiguous",
                           "multiple extensions named '" + std::string(name) + "'", Location{dir.string()});
                return false;
            }
            match = item->path();
        }
        if (error) {
            diag.error("cephyr.extension.search", "cannot search extensions: " + error.message(),
                       Location{dir.string()});
            return false;
        }
        if (match)
            break;
    }
    return true;
}

ccamr::StateOptions state_options(const ExtensionConfig &config, bool allow_ppx) {
    ccamr::StateOptions options;
    options.limits.source_bytes = source_limit;
    options.limits.instructions = 1'000'000;
    auto &caps = options.capabilities;
    for (const auto &root : config.read_roots)
        caps.read_roots.push_back(root.string());
    for (const auto &root : config.write_roots)
        caps.write_roots.push_back(root.string());
    caps.io = caps.filesystem = !caps.read_roots.empty() || !caps.write_roots.empty();
    caps.env = config.allow_env;
    caps.clock = config.allow_clock;
    caps.modules = config.allow_modules;
    caps.process = allow_ppx;
    return options;
}

struct Invocation {
    const cephyr_sdk_input &input;
    const cephyr_sdk_output &output;
    bool emitted = false;
};

struct Script;
struct Registration {
    Script *script;
    std::uint32_t stage;
    std::string name;
    std::string triple;
    std::unique_ptr<ccamr::GcRoot> function;
};

struct Script {
    Script(const ccamr::StateOptions &options, std::string filename,
           std::size_t hook_limit, std::size_t directive_limit)
        : state(options), filename(std::move(filename)), hooks_left(hook_limit),
          directives_left(directive_limit) {}
    ~Script() {
        // Closing the VM can run Lua finalizers. Keep the host context alive
        // and disable registration while closing, including after a load error.
        registering = false;
        registrations.clear();
        machine.reset();
    }

    State state;
    std::shared_ptr<ccamr::vm_detail::Machine> machine;
    std::deque<Registration> registrations;
    std::string filename;
    std::size_t hooks_left;
    std::size_t directives_left;
    Invocation *active = nullptr;
    bool registering = true;
};

constexpr auto script_key = "cephyr.extension.script";

Script &script(State &state) {
    return *reinterpret_cast<Script *>(
        static_cast<std::uintptr_t>(*state.find_value(script_key)->as_light_userdata()));
}

cephyr_sdk_text text(std::string_view value) { return {value.data(), value.size()}; }

[[noreturn]] void fail(Span where, std::string message) {
    ccamr::raise(ccamr::ErrorKind::invalid_argument, where, std::move(message));
}

std::string_view string_arg(Args args, std::size_t index, Span where, bool optional = false) {
    if (optional && (index >= args.size() || args[index].is_nil()))
        return {};
    if (index < args.size())
        if (const auto *value = args[index].as_string())
            return *value;
    fail(where, "expected a string argument");
}

std::int64_t integer_arg(Args args, std::size_t index, Span where, bool optional = false) {
    if (optional && (index >= args.size() || args[index].is_nil()))
        return 0;
    if (index < args.size())
        if (const auto *value = args[index].as_integer())
            return *value;
    fail(where, "expected an integer argument");
}

bool identifier(std::string_view name) {
    constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_";
    return !name.empty() && letters.find(name.front()) != letters.npos &&
           name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789") ==
               name.npos;
}

Value register_callback(State &state, Args args, Span where, std::uint32_t stage) {
    auto &owner = script(state);
    if (!owner.registering)
        fail(where, "callbacks can only be registered while loading the extension");
    auto &remaining = stage == CEPHYR_SDK_DIRECTIVE ? owner.directives_left : owner.hooks_left;
    if (!remaining)
        fail(where, "SDK registration limit exceeded");
    const auto name = string_arg(args, 0, where);
    if (args.size() < 2 || std::string_view(args[1].type()) != "function")
        fail(where, "expected a callback function");
    const auto triple = string_arg(args, 2, where, true);
    owner.registrations.push_back({&owner, stage, std::string(name), std::string(triple),
        std::make_unique<ccamr::GcRoot>(ccamr::gc_heap_of(state), args[1])});
    --remaining;
    return {};
}

Value register_hook(State &state, Args args, Span where) {
    const auto stage = string_arg(args, 0, where);
    if (stage == "desugar")
        return register_callback(state, args.subspan(1), where, CEPHYR_SDK_DESUGAR);
    if (stage == "analyze")
        return register_callback(state, args.subspan(1), where, CEPHYR_SDK_ANALYZE);
    if (stage == "rewrite")
        return register_callback(state, args.subspan(1), where, CEPHYR_SDK_REWRITE);
    fail(where, "expected 'desugar', 'analyze', or 'rewrite'");
}

Value register_directive(State &state, Args args, Span where) {
    return register_callback(state, args, where, CEPHYR_SDK_DIRECTIVE);
}

std::uint32_t coordinate(Args args, std::size_t index, Span where) {
    const auto value = integer_arg(args, index, where, true);
    if (value < 0 || value > std::numeric_limits<std::uint32_t>::max())
        fail(where, "coordinate out of range");
    return static_cast<std::uint32_t>(value);
}

Value report(State &state, Args args, Span where) {
    const auto *active = script(state).active;
    if (!active)
        fail(where, "cephyr.report is available only during a callback");
    const auto severity = string_arg(args, 0, where);
    const auto level = severity == "note" ? CEPHYR_SDK_NOTE :
                       severity == "warning" ? CEPHYR_SDK_WARNING :
                       severity == "error" ? CEPHYR_SDK_ERROR : 0;
    if (!level)
        fail(where, "expected 'note', 'warning', or 'error'");
    const auto code = string_arg(args, 1, where);
    const auto message = string_arg(args, 2, where);
    const auto file = string_arg(args, 3, where, true);
    const auto &output = active->output;
    if (!output.report(output.context, level, text(code), text(message), text(file),
                       coordinate(args, 4, where), coordinate(args, 5, where)))
        fail(where, "SDK diagnostic was rejected");
    return {};
}

Value define_integer(State &state, Args args, Span where) {
    auto *active = script(state).active;
    if (!active || active->input.stage != CEPHYR_SDK_DIRECTIVE)
        fail(where, "cephyr.define_integer is available only during a directive callback");
    if (active->emitted)
        fail(where, "cephyr.define_integer may be called only once per directive");
    const auto name = string_arg(args, 0, where);
    const auto value = integer_arg(args, 1, where);
    if (name.size() > CEPHYR_SDK_MAX_NAME_BYTES || !identifier(name))
        fail(where, "expected an ASCII C identifier");
    if (value < 0 || value > 2147483647)
        fail(where, "expected an integer between 0 and 2147483647");
    const auto declaration = "enum { " + std::string(name) + " = " + std::to_string(value) + " };";
    const auto &output = active->output;
    if (!output.set_text(output.context, text(declaration)))
        fail(where, "SDK directive output was rejected");
    active->emitted = true;
    return {};
}

std::string_view stage_name(std::uint32_t stage) {
    switch (stage) {
    case CEPHYR_SDK_DESUGAR: return "desugar";
    case CEPHYR_SDK_ANALYZE: return "analyze";
    case CEPHYR_SDK_REWRITE: return "rewrite";
    default: return "directive";
    }
}

void call_script(const Registration &entry, const cephyr_sdk_input &input) {
    auto &machine = *entry.script->machine;
    ccamr::GcRoot context(machine.heap(), machine.heap().make_table());
    auto &table = *ccamr::table_of(context.value());
    const auto string_field = [&](const char *key, cephyr_sdk_text field) {
        table.raw_set(Value(key), Value(std::string(field.data ? field.data : "", field.size)));
    };
    const auto integer_field = [&](const char *key, std::uint32_t value) {
        table.raw_set(Value(key), Value(static_cast<std::int64_t>(value)));
    };
    table.raw_set(Value("stage"), Value(std::string(stage_name(input.stage))));
    string_field("text", input.text);
    string_field("input_name", input.input_name);
    string_field("target_triple", input.target_triple);
    string_field("target_architecture", input.target_architecture);
    string_field("target_abi", input.target_abi);
    integer_field("mir_schema_version", input.mir_schema_version);
    integer_field("flags", input.flags);
    if (input.stage == CEPHYR_SDK_DIRECTIVE) {
        string_field("directive_name", input.directive_name);
        integer_field("line", input.line);
        integer_field("column", input.column);
    }
    machine.retained_call_results(entry.function->value(), Args(&context.value(), 1), {});
}

std::uint32_t invoke(const cephyr_sdk_input *input, const cephyr_sdk_output *output,
                     void *user) noexcept {
    const auto &entry = *static_cast<const Registration *>(user);
    Invocation call{*input, *output};
    entry.script->active = &call;
    const auto reject = [&](std::string_view error) {
        entry.script->active = nullptr;
        output->report(output->context, CEPHYR_SDK_ERROR, text("cephyr.extension.callback"),
                       text(error.substr(0, CEPHYR_SDK_MAX_MESSAGE_BYTES)),
                       text(entry.script->filename), 0, 0);
        return CEPHYR_SDK_REJECT;
    };
    try {
        call_script(entry, *input);
    } catch (const std::exception &error) {
        return reject(error.what());
    } catch (...) {
        return reject("unknown CCAMR extension error");
    }
    entry.script->active = nullptr;
    return CEPHYR_SDK_OK;
}

void run_script(Script &owner, const ccamr::Chunk &chunk) {
    auto &state = owner.state;
    if (state.capabilities().process && !ccamr_tool::install_ppx_process(state))
        fail({}, "external PPX is unavailable on this host");
    if (!state.register_value(script_key,
            Value(static_cast<ccamr::LightUserdata>(reinterpret_cast<std::uintptr_t>(&owner)))) ||
        !state.register_value(ccamr::stdlib::meta::kProgramKey,
                              Value(ccamr::sexpr::serialize(chunk))))
        fail({}, "cannot initialize CCAMR extension state");
    state.register_function("cephyr.on", register_hook);
    state.register_function("cephyr.directive", register_directive);
    state.register_function("cephyr.report", report);
    state.register_function("cephyr.define_integer", define_integer);
    auto program = ccamr::compile(chunk, state.limits());
    program.source_name = "@" + owner.filename;
    owner.machine = ccamr::vm_detail::Machine::retained_on(state, std::move(program), state.limits());
    owner.machine->execute_program();
    owner.registering = false;
}

} // namespace

struct CcamrExtensions::Impl {
    std::vector<std::unique_ptr<Script>> scripts;
    std::vector<cephyr_sdk_hook> hooks;
    std::vector<cephyr_sdk_directive> directives;
    cephyr_sdk sdk{};
};

CcamrExtensions::CcamrExtensions() = default;
CcamrExtensions::~CcamrExtensions() = default;

bool CcamrExtensions::load(const ExtensionConfig &config, std::span<const std::string> command_line,
                           bool allow_ppx, const cephyr_sdk *base, Diagnostics &diag) {
    if (config.load.size() + command_line.size() > ExtensionConfig::max_scripts) {
        diag.error("cephyr.extension.options", "too many CCAMR extensions across configuration and command line");
        return false;
    }
    auto loaded = std::make_unique<Impl>();
    constexpr auto directive_fields_size = offsetof(cephyr_sdk, directive_count) +
                                           sizeof(cephyr_sdk::directive_count);
    if (base && base->hook_count)
        loaded->hooks.assign(base->hooks, base->hooks + base->hook_count);
    if (base && base->struct_size >= directive_fields_size && base->directive_count)
        loaded->directives.assign(base->directives, base->directives + base->directive_count);

    const auto dirs = search_dirs(config);
    const auto options = state_options(config, allow_ppx);
    std::set<std::string> names;
    const auto load_one = [&](std::string_view selection, const fs::path &relative_to) {
        if (!valid_selection(selection)) {
            diag.error("cephyr.extension.options", "invalid CCAMR extension name or path");
            return false;
        }
        const bool explicit_path = selection.find('/') != selection.npos;
        std::optional<fs::path> path;
        if (!explicit_path && !find_script(selection, dirs, path, diag))
            return false;
        const bool by_name = path.has_value();
        if (!by_name) {
            if (!explicit_path && !selection.ends_with(".ccamr") && !selection.ends_with(".lua")) {
                diag.error("cephyr.extension.search", "CCAMR extension '" + std::string(selection) +
                                                     "' not found in the extension search path");
                return false;
            }
            path = relative_to / selection;
        }
        const auto source = read_script(*path, &diag);
        if (!source)
            return false;
        const auto filename = path->string();
        try {
            const auto name = extension_name(*source);
            if (!name)
                fail({}, "CCAMR extension must begin with " + std::string(header_example));
            if (by_name && *name != selection)
                fail({}, "extension name changed during discovery");
            if (!names.insert(*name).second)
                fail({}, "duplicate CCAMR extension name '" + *name + "'");
            const auto chunk = ccamr::parse(*source, options.limits);
            const auto headers = std::ranges::count(chunk.directives, header_name, &ccamr::Directive::name);
            if (headers != 1)
                fail({}, "CCAMR extension must contain exactly one CephyrExtension directive");
            auto owner = std::make_unique<Script>(options, filename,
                CEPHYR_SDK_MAX_HOOKS - loaded->hooks.size(),
                CEPHYR_SDK_MAX_DIRECTIVES - loaded->directives.size());
            run_script(*owner, chunk);
            for (auto &entry : owner->registrations) {
                if (entry.stage == CEPHYR_SDK_DIRECTIVE)
                    loaded->directives.push_back({text(entry.name), text(entry.triple), invoke, &entry});
                else
                    loaded->hooks.push_back({entry.stage, text(entry.name), text(entry.triple), invoke, &entry});
            }
            loaded->scripts.push_back(std::move(owner));
            return true;
        } catch (const ccamr::Error &error) {
            const auto position = error.where().begin;
            diag.error("cephyr.extension.load", error.what(),
                       Location{filename, static_cast<unsigned>(position.line),
                                static_cast<unsigned>(position.column)});
            return false;
        }
    };
    for (const auto &selection : config.load)
        if (!load_one(selection, config.base))
            return false;
    for (const auto &selection : command_line)
        if (!load_one(selection, {}))
            return false;
    loaded->sdk = {sizeof(cephyr_sdk), CEPHYR_SDK_ABI_VERSION, loaded->hooks.data(), loaded->hooks.size(),
                   loaded->directives.data(), loaded->directives.size()};
    impl_ = std::move(loaded);
    return true;
}

const cephyr_sdk *CcamrExtensions::sdk() const {
    return impl_ ? &impl_->sdk : nullptr;
}

} // namespace cephyr

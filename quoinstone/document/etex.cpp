#include "etex.hpp"
#include "script_job.hpp"
#include <postscript/dvi.hpp>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdexcept>
#include <system_error>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace quoinstone::document {
namespace {
namespace fs = std::filesystem;

std::string env(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

class Workspace {
public:
    Workspace() {
        std::string pattern = (fs::absolute(fs::temp_directory_path()) / "quointex.XXXXXX").string();
        if (!mkdtemp(pattern.data()))
            throw std::system_error(errno, std::generic_category(), "create e-TeX workspace");
        path = std::move(pattern);
    }

    ~Workspace() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }

    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;
    fs::path path;
};

fs::path texlib_path(const Options& options) {
    fs::path override = options.texlib.empty() ? env("QUOINTEX_TEXLIB") : options.texlib;
    if (!override.empty()) {
        if (!fs::is_directory(override))
            throw std::runtime_error("TeX data directory does not exist: " + override.string());
        return fs::absolute(override);
    }

    return postscript::bundled_texlib();
}

std::string search_path(std::initializer_list<std::string> paths) {
    std::string result;
    for (const auto& path : paths)
        if (!path.empty()) {
            if (!result.empty()) result += ':';
            result += path;
        }
    return result;
}

// Keep simple relative entries relative to the caller when the engine changes directory.
std::string inherited_path(const char* name) {
    const auto value = env(name);
    std::string result;
    for (std::size_t start = 0; start < value.size();) {
        const auto end = value.find_first_of(":;", start);
        auto entry = value.substr(start, end - start);
        const auto prefix = entry.starts_with("!!") ? 2u : 0u;
        if (entry.size() > prefix && entry.find_first_of("/~${", prefix) != prefix)
            entry.insert(prefix, fs::current_path().string() + '/');
        result += entry;
        if (end == value.npos) break;
        result += value[end];
        start = end + 1;
    }
    return result;
}

std::string read_tail(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto offset = in.tellg();
    if (offset < 0) return {};
    const auto size = std::min<std::streamoff>(offset, 16 * 1024);
    in.seekg(offset - size);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (!in.read(text.data(), size)) return {};
    return text;
}

void check_process(int error, const char* action) {
    if (error) throw std::system_error(error, std::generic_category(), action);
}

// A TeX job waits for the host only when a registered script is reached.
// The same connection carries TeX's expansion results and the next command.
class ScriptChannel {
public:
    ScriptChannel() {
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0)
            check_process(errno, "create e-TeX script channel");
        socket_ = fds[0];
        child_ = fds[1];
    }

    ~ScriptChannel() {
        if (child_ != -1) close(child_);
        close(socket_);
    }
    ScriptChannel(const ScriptChannel&) = delete;
    ScriptChannel& operator=(const ScriptChannel&) = delete;

    int child() const noexcept { return child_; }
    void start() { close(child_); child_ = -1; }
    const std::string& transcript() const noexcept { return transcript_; }

    void send_command(std::string command) {
        command += '\n';
        std::string_view remaining(command);
        while (!remaining.empty()) {
            const auto sent = send(socket_, remaining.data(), remaining.size(), MSG_NOSIGNAL);
            if (sent < 0 && errno == EINTR) continue;
            if (sent <= 0) throw std::runtime_error("could not resume e-TeX script: " + transcript_);
            remaining.remove_prefix(static_cast<std::size_t>(sent));
        }
    }

    std::optional<std::string> line() {
        for (;;) {
            const auto end = pending_.find('\n');
            if (end != pending_.npos) {
                auto result = pending_.substr(0, end);
                pending_.erase(0, end + 1);
                return result;
            }
            pollfd ready{socket_, POLLIN, 0};
            const auto polled = poll(&ready, 1, 30000);
            if (polled < 0 && errno == EINTR) continue;
            if (polled < 0) check_process(errno, "poll e-TeX script channel");
            if (polled == 0) throw std::runtime_error("e-TeX script channel timed out");
            char buffer[8192];
            const auto read = recv(socket_, buffer, sizeof buffer, 0);
            if (read < 0 && errno == EINTR) continue;
            if (read < 0) check_process(errno, "read e-TeX script channel");
            if (read == 0) return {};
            pending_.append(buffer, static_cast<std::size_t>(read));
            transcript_.append(buffer, static_cast<std::size_t>(read));
            if (transcript_.size() > 16384) transcript_.erase(0, transcript_.size() - 16384);
            if (pending_.size() > 128 * 1024) throw std::runtime_error("e-TeX response exceeds line limit");
        }
    }

private:
    int socket_, child_;
    std::string pending_, transcript_;
};

std::string value_query(ScriptChannel& channel, std::string_view prefix, const std::string& command) {
    const auto value = std::string(prefix) + "value:";
    channel.send_command(command + "\\quoinwrite{" + value + "\\pdfescapehex{\\quoinvalue}:end}\\quoinwait");
    while (const auto line = channel.line()) {
        if (!line->starts_with(value)) continue;
        auto encoded = line->substr(value.size());
        while (!encoded.ends_with(":end")) {
            const auto part = channel.line();
            if (!part || encoded.size() > 2 * 1024 * 1024)
                throw std::runtime_error("invalid e-TeX script query response");
            encoded += *part;
        }
        encoded.resize(encoded.size() - 4);
        if (encoded.size() % 2) throw std::runtime_error("invalid e-TeX script query response");
        std::string text;
        text.reserve(encoded.size() / 2);
        for (std::size_t offset = 0; offset < encoded.size(); offset += 2) {
            unsigned byte;
            const auto parsed = std::from_chars(encoded.data() + offset, encoded.data() + offset + 2, byte, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != encoded.data() + offset + 2)
                throw std::runtime_error("invalid e-TeX script query response");
            text += static_cast<char>(byte);
        }
        return text;
    }
    throw std::runtime_error("e-TeX terminated during a script query:\n" + channel.transcript());
}

void handle_scripts(ScriptChannel& channel, ScriptJob& scripts, const fs::path& work,
                    std::string_view prefix) {
    const auto request = std::string(prefix) + "script:";
    ScriptBindings bindings;
    bindings.get_count = [&](unsigned index) {
        return value_query(channel, prefix, "\\def\\quoinvalue{\\the\\count" + std::to_string(index) + "}");
    };
    bindings.set_count = [&](unsigned index, int value) {
        value_query(channel, prefix, "\\count" + std::to_string(index) + "=" +
                     std::to_string(value) + "\\relax\\def\\quoinvalue{}");
    };
    bindings.expand = [&](std::string_view text) {
        write_atomic((work / "quointex-query.tex").string(),
                     "\\def\\quoinvalue{" + std::string(text) + "}%\n");
        return value_query(channel, prefix, "\\input ./quointex-query.tex\\relax");
    };
    bindings.define_macro = [&](const std::string& name, unsigned arity, std::string_view text) {
        std::string definition = "\\def\\" + name;
        for (unsigned i = 1; i <= arity; ++i) definition += "#" + std::to_string(i);
        definition += "{" + std::string(text) + "}%\n";
        write_atomic((work / "quointex-query.tex").string(), definition);
        value_query(channel, prefix, "\\input ./quointex-query.tex\\relax\\def\\quoinvalue{}");
    };
    bindings.set_typography = [&](std::string_view name, std::string_view value) {
        std::string command;
        if (name == "papersize") {
            if (value == "a4") command = "\\pdfpagewidth=210mm\\pdfpageheight=297mm\\special{papersize=210mm,297mm}";
            else if (value == "letter") command = "\\pdfpagewidth=8.5in\\pdfpageheight=11in\\special{papersize=8.5in,11in}";
            else throw std::invalid_argument("papersize must be a4 or letter");
        } else {
            static constexpr std::string_view dimensions[]{
                "hsize", "vsize", "parindent", "baselineskip", "leftskip", "rightskip",
                "pdfpagewidth", "pdfpageheight", "fontsize"
            };
            double number;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
            if (std::find(std::begin(dimensions), std::end(dimensions), name) == std::end(dimensions) ||
                parsed.ec != std::errc{} || !(number >= -20000 && number <= 20000))
                throw std::invalid_argument("invalid e-TeX typography parameter or value");
            const std::string_view unit(parsed.ptr, value.data() + value.size() - parsed.ptr);
            if (name == "fontsize") {
                if (number < 1 || number > 72 || (!unit.empty() && unit != "pt"))
                    throw std::invalid_argument("fontsize must be 1..72 pt");
                command = "\\font\\quoinbodyfont=cmr10 at " + std::string(value) +
                          (unit.empty() ? "pt" : "") + "\\quoinbodyfont";
            } else {
                if (unit != "pt" && unit != "bp" && unit != "mm" && unit != "cm" && unit != "in" && unit != "sp")
                    throw std::invalid_argument("e-TeX dimension requires pt, bp, mm, cm, in or sp");
                command = "\\" + std::string(name) + "=" + std::string(value) + "\\relax";
            }
        }
        value_query(channel, prefix, command + "\\def\\quoinvalue{}");
    };
    std::size_t fragment = 0;
    while (const auto line = channel.line()) {
        if (!line->starts_with(request)) continue;
        std::size_t index;
        const auto parsed = std::from_chars(line->data() + request.size(), line->data() + line->size(), index);
        if (parsed.ec != std::errc{} || parsed.ptr != line->data() + line->size())
            throw std::runtime_error("invalid e-TeX script request");
        const auto source = scripts.execute(index, bindings);
        if (source.empty()) {
            channel.send_command("\\quoinfinish");
        } else {
            const auto name = "quointex-fragment-" + std::to_string(++fragment) + ".tex";
            write_atomic((work / name).string(), source + "%\n");
            channel.send_command("\\quoinfinish\\input ./" + name + "\\relax");
        }
    }
}

void run(std::vector<std::string> command, const fs::path& work,
         const std::map<std::string, std::string>& overrides, const char* stage,
         ScriptJob* scripts = nullptr, std::string_view prefix = {}) {
    std::vector<std::string> environment;
    for (auto item = environ; *item; ++item) {
        std::string entry(*item);
        if (!overrides.contains(entry.substr(0, entry.find('=')))) environment.push_back(std::move(entry));
    }
    for (const auto& [key, value] : overrides) environment.push_back(key + '=' + value);
    std::vector<char*> argv, envp;
    for (auto& arg : command) argv.push_back(arg.data());
    for (auto& entry : environment) envp.push_back(entry.data());
    argv.push_back(nullptr);
    envp.push_back(nullptr);

    struct FileActions {
        posix_spawn_file_actions_t value;
        FileActions() { check_process(posix_spawn_file_actions_init(&value), "init e-TeX process"); }
        ~FileActions() { posix_spawn_file_actions_destroy(&value); }
    } actions;
    auto console = work / "quointex-console.txt";
    check_process(posix_spawn_file_actions_addchdir_np(&actions.value, work.c_str()), "set e-TeX directory");
    std::optional<ScriptChannel> channel;
    if (scripts && !scripts->empty()) {
        channel.emplace();
        check_process(posix_spawn_file_actions_adddup2(&actions.value, channel->child(), STDIN_FILENO), "connect e-TeX input");
        check_process(posix_spawn_file_actions_adddup2(&actions.value, channel->child(), STDOUT_FILENO), "connect e-TeX output");
    } else {
        check_process(posix_spawn_file_actions_addopen(&actions.value, STDIN_FILENO, "/dev/null", O_RDONLY, 0), "set e-TeX stdin");
        check_process(posix_spawn_file_actions_addopen(&actions.value, STDOUT_FILENO, console.c_str(),
                                                      O_WRONLY | O_CREAT | O_TRUNC, 0600), "capture e-TeX output");
    }
    check_process(posix_spawn_file_actions_adddup2(&actions.value, STDOUT_FILENO, STDERR_FILENO), "capture e-TeX errors");
    pid_t pid;
    const int error = posix_spawn(&pid, argv.front(), &actions.value, nullptr, argv.data(), envp.data());
    if (error) {
        throw std::system_error(error, std::generic_category(),
            std::string(stage) + ": cannot run bundled engine " + command.front());
    }
    int status;
    if (channel) {
        channel->start();
        try {
            handle_scripts(*channel, *scripts, work, prefix);
        } catch (...) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {}
            throw;
        }
    }
    while (waitpid(pid, &status, 0) == -1)
        if (errno != EINTR) check_process(errno, "wait for e-TeX process");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw std::runtime_error(std::string(stage) + " failed:\n" +
                                 (channel ? channel->transcript() : read_tail(console)));
}

std::string bundled_engine() {
    std::error_code error;
    const auto executable = fs::read_symlink("/proc/self/exe", error);
    if (!error) {
        for (const auto* relative : {"libexec/quointex/pdftex", QUOINSTONE_ETEX_RELATIVE}) {
            const auto path = (executable.parent_path() / relative).lexically_normal();
            if (fs::is_regular_file(path)) return path.string();
        }
    }
    for (const auto* path : {QUOINSTONE_ETEX_BUILD, QUOINSTONE_ETEX_INSTALL})
        if (fs::is_regular_file(path)) return path;
    throw std::runtime_error("bundled QuoinTeX engine is missing; rebuild or reinstall QuoinTeX");
}

bool safe_job_name(std::string_view name) {
    return !name.empty() && name.size() <= 128 && name.front() != '.' &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == name.npos;
}

std::size_t page_count(const std::string& log) {
    const auto report = log.rfind("Output written on ");
    if (report != log.npos) {
        const auto start = log.find('(', report);
        const auto page = log.find(" page", report);
        std::size_t count;
        if (start < page && page != log.npos) {
            const auto number = std::from_chars(log.data() + start + 1, log.data() + page, count);
            if (number.ec == std::errc{} && number.ptr == log.data() + page) return count;
        }
    }
    if (log.find("No pages of output.") != log.npos) return 0;
    throw std::runtime_error("could not read e-TeX page count:\n" + log);
}

std::string read_output(const fs::path& output) {
    std::ifstream in(output, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("e-TeX did not produce " + output.filename().string());
    const auto size = in.tellg();
    if (size <= 0 || size > 256 * 1024 * 1024)
        throw std::runtime_error("invalid e-TeX output size");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    in.seekg(0);
    if (!in.read(bytes.data(), size)) throw std::runtime_error("could not read e-TeX output");
    return bytes;
}
}

bool etex_output(const Options& options) {
    // Existing Quoinstone layout controls explicitly request its semantic renderer.
    const Options defaults;
    return (options.format == Format::pdf || options.format == Format::dvi ||
            options.format == Format::postscript || options.format == Format::tex_format) &&
           !options.semantic && options.use_document_geometry && options.use_document_font_size &&
           options.justify && !options.verify_smt && options.language == defaults.language &&
           options.page_width == defaults.page_width && options.page_height == defaults.page_height &&
           options.margin == defaults.margin && options.font_size == defaults.font_size &&
           options.font.empty() && options.bold_font.empty() && options.italic_font.empty() &&
           options.bold_italic_font.empty() && options.mono_font.empty();
}

Result compile_etex(std::string_view source, const Options& options, const std::string& file, ScriptJob& scripts) {
    if (source.size() > 8 * 1024 * 1024) throw std::runtime_error("source limit exceeded");
    if (source.find('\0') != source.npos) throw std::runtime_error("NUL in document");

    const auto data = texlib_path(options);
    const auto bundled = postscript::bundled_texlib();
    if (bundled.empty() && data.empty())
        throw std::runtime_error("QuoinTeX runtime data is missing; install texlib or set QUOINTEX_TEXLIB");
    const auto source_dir = file.empty() || file == "-" ? fs::current_path() : fs::absolute(file).parent_path();
    const auto config = env("TEXMFCNF");
    const bool dump = options.format == Format::tex_format;
    if (dump && !options.tex_format.empty()) throw std::invalid_argument("a format dump starts from INITeX");
    auto format = options.tex_format.empty() && !dump ? env("QUOINTEX_FORMAT") : options.tex_format;
    if (!format.empty() && !safe_job_name(format))
        throw std::invalid_argument("expected an e-TeX format name; set TEXFORMATS to its search path");
    if (format.ends_with(".fmt")) format.resize(format.size() - 4);

    Workspace workspace;
    const auto& work = workspace.path;
    std::map<std::string, std::string> environment {
        {"TFMFONTS", search_path({inherited_path("TFMFONTS"), inherited_path("TEXFONTS"), data.string(), bundled.string()})},
        {"TEXFORMATS", search_path({work.string(), inherited_path("TEXFORMATS"), source_dir.string(), data.string(), bundled.string()})},
        {"TEXMFCNF", search_path({config.empty() ? "" : inherited_path("TEXMFCNF"), data.string(), bundled.string()})},
        {"TEXFONTMAPS", search_path({inherited_path("TEXFONTMAPS"), data.string(), bundled.string()})},
        {"T1FONTS", search_path({inherited_path("T1FONTS"), (data / "outlines").string(), (bundled / "outlines").string()})},
        {"openout_any", "p"},
        {"max_print_line", "1024"}
    };
    const auto inputs = inherited_path("TEXINPUTS");
    const std::vector<std::string> tex {
        bundled_engine(), "-progname=quointex", "-no-shell-escape",
        "-no-parse-first-line", "-no-mktex=tex", "-no-mktex=tfm", "-no-mktex=fmt", "-no-mktex=pk",
        "-interaction=nonstopmode", "-halt-on-error", "-file-line-error"
    };
    if (format.empty() && !dump) {
        format = "quointex-format";
        environment["TEXINPUTS"] = search_path({inputs, data.string(), bundled.string()});
        auto bootstrap = tex;
        bootstrap.insert(bootstrap.end(), {"-ini", "-etex", "-jobname=" + format, "etex.ini"});
        run(std::move(bootstrap), work, environment, "e-TeX format bootstrap");
        if (!fs::is_regular_file(work / (format + ".fmt")))
            throw std::runtime_error("etex.ini completed without dumping an e-TeX format");
    }

    auto job = fs::path(file).stem().string();
    if (!safe_job_name(job)) job = "quointex";
    write_atomic((work / "quointex-source.tex").string(), source);
    const bool pdf = options.format == Format::pdf;
    const auto prefix = "QuoinScript-" + work.filename().string() + ":";
    std::string prelude;
    if (!scripts.empty()) {
        prelude = "\\newcount\\quoininteraction\n"
                  "\\def\\quoinwait{\\read-1 to\\quoincommand\\quoincommand}\n"
                  "\\def\\quoinfinish{\\interactionmode=\\quoininteraction\\relax}\n"
                  "\\def\\quoinwrite#1{\\begingroup\\newlinechar=-1\\immediate\\write16{#1}\\endgroup}\n"
                  "\\protected\\def\\quoinrunscript#1{\\quoininteraction=\\interactionmode "
                  "\\interactionmode=2 \\quoinwrite{" +
                  prefix + "script:#1}\\quoinwait}\n";
    }
    if (dump) {
        // The script and TeX input run before \dump, so any definitions and
        // register assignments can be loaded by another job.
        const auto init = "\\let\\quoinoriginaldump\\dump\\let\\dump\\relax\n"
                          "\\input etex.ini\n\\let\\dump\\quoinoriginaldump\n" +
                          prelude + "\\input ./quointex-source.tex\n"
                          "\\let\\quoinoriginaldump\\undefined\\let\\quoinwait\\undefined"
                          "\\let\\quoinfinish\\undefined\\let\\quoinwrite\\undefined"
                          "\\let\\quoinrunscript\\undefined\\let\\quoininteraction\\undefined"
                          "\\let\\quoincommand\\undefined\\let\\quoinvalue\\undefined\n\\dump\n";
        write_atomic((work / "quointex-run.tex").string(), init);
        environment["TEXINPUTS"] = search_path({inputs, data.string(), bundled.string(), source_dir.string()});
        auto command = tex;
        command.insert(command.end(), {"-ini", "-etex", "-jobname=" + job, "./quointex-run.tex"});
        run(std::move(command), work, environment, "e-TeX format dump", &scripts, prefix);
        Result result;
        result.bytes = read_output(work / (job + ".fmt"));
        return result;
    }
    write_atomic((work / "quointex-run.tex").string(),
        std::string("\\expandafter\\ifx\\csname eTeXversion\\endcsname\\relax"
                    "\\errmessage{QuoinTeX requires an extended e-TeX format}\\fi\n") +
        (pdf ? "\\pdfmapfile{=quointex.map}\n" : "") +
        prelude +
        "\\input ./quointex-source.tex\n\\bye\n");

    environment["TEXINPUTS"] = search_path({".", source_dir.string(), inputs, data.string(), bundled.string()});
    auto compile = tex;
    compile.insert(compile.end(), {"-fmt=" + format, "-jobname=" + job,
                                   pdf ? "-output-format=pdf" : "-output-format=dvi", "./quointex-run.tex"});
    run(std::move(compile), work, environment, "e-TeX compilation", &scripts, prefix);

    Result result;
    result.pages = page_count(read_tail(work / (job + ".log")));
    if (result.pages > options.max_pages) throw std::runtime_error("page count exceeds limit");
    if (result.pages == 0) return result;

    result.bytes = read_output(work / (job + (pdf ? ".pdf" : ".dvi")));
    if (options.format == Format::postscript) {
        postscript::DviOptions conversion;
        if (!data.empty()) {
            conversion.metrics.push_back(data);
            conversion.outlines.push_back(data / "outlines");
        }
        conversion.max_pages = options.max_pages;
        result.bytes = postscript::dvi_to_postscript(result.bytes, conversion).bytes;
    }
    return result;
}
}

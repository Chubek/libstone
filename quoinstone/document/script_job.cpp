#include "script_job.hpp"
#include "format_io.hpp"
#include "string_literal.hpp"
#include <postscript/dvi.hpp>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cerrno>

namespace quoinstone::document {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t max_source = 8 * 1024 * 1024;
constexpr std::string_view suffixes[] = {".qlua", ".qtxl", ".qrb"};

bool letter(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

bool simple_name(std::string_view name) {
    return !name.empty() && name.size() <= 128 &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == name.npos &&
           name.front() != '.';
}

std::string trim(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\r\n");
    return start == text.npos ? "" : std::string(text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1));
}

std::string language_for(const fs::path& path) {
    if (path.extension() == ".qlua") return "lua";
    if (path.extension() == ".qtxl") return "txl";
    if (path.extension() == ".qrb") return "ruby";
    throw std::invalid_argument("script files must end in .qlua, .qtxl or .qrb: " + path.string());
}


int integer(std::string_view text) {
    int number;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
        throw std::invalid_argument("expected integer, got " + std::string(text));
    return number;
}

std::size_t inline_end(std::string_view text, std::size_t start, bool lua, bool ruby=false) {
    unsigned depth = 1;
    char quote = 0;
    for (auto i = start; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '\\' && i + 1 < text.size()) {
            ++i;
        } else if (quote) {
            if (ch == quote) quote = 0;
        } else if (lua && (ch == '[' || text.substr(i).starts_with("--"))) {
            const auto open = i + (ch == '[' ? 0 : 2);
            auto bracket = open + 1;
            if (open < text.size() && text[open] == '[') {
                while (bracket < text.size() && text[bracket] == '=') ++bracket;
                if (bracket < text.size() && text[bracket] == '[') {
                    const auto end = text.find("]" + std::string(bracket - open - 1, '=') + "]", bracket + 1);
                    if (end == text.npos) break;
                    i = end + bracket - open;
                    continue;
                }
            }
            if (ch != '[') {
                i = text.find('\n', i + 2);
                if (i == text.npos) break;
            }
        } else if (ruby && ch == '#') {
            i = text.find('\n', i); if (i == text.npos) break;
        } else if (ch == '"' || ((lua || ruby) && ch == '\'')) {
            quote = ch;
        } else if (ch == '{') {
            ++depth;
        } else if (ch == '}' && --depth == 0) {
            return i;
        }
    }
    throw SourceError(start, "unterminated script group");
}

std::pair<std::string, std::size_t> tex_group(std::string_view source, std::size_t pos) {
    const auto start = source.find_first_not_of(" \t\r\n", pos);
    if (start == source.npos || source[start] != '{') throw SourceError(pos, "expected braced function argument");
    const auto end = expression_group_end(source, start);
    return {std::string(source.substr(start + 1, end - start - 2)), end};
}

void append_source(std::string& out, std::string_view value) {
    if (value.size() > max_source - out.size()) throw std::length_error("script output limit exceeded");
    if (value.find('\0') != value.npos) throw std::runtime_error("NUL in generated TeX source");
    out += value;
}
}

ScriptJob::ScriptJob(const Evaluators& evaluators, const std::string& file, bool latex, const std::string& texlib, ResourcePolicy policy, Result* tracking)
    : evaluators_(evaluators),
      root_(file.empty() || file == "-" ? fs::current_path() : fs::absolute(file).parent_path()),
      active_dir_(root_), texlib_(texlib), latex_(latex), policy_(std::move(policy)), tracking_(tracking), root_id_(file.empty()||file=="-"?"<memory>":fs::weakly_canonical(file).string()) {
    if(tracking_&&!tracking_->sources.contains(root_id_)&&tracking_->sources.contains("<memory>"))root_id_="<memory>";
    for (const auto& entry:policy_.roots) {
        auto path=fs::canonical(entry);
        if(!fs::is_directory(path)) throw std::invalid_argument("resource root is not a directory");
        allowed_.push_back(std::move(path));
    }
    if (texlib_.empty())
        if (const char* path = std::getenv("QUOINTEX_TEXLIB")) texlib_ = path;
    if (!texlib_.empty() && !fs::is_directory(texlib_)) throw std::runtime_error("invalid TeX library directory");
    if(policy_.restrict_roots&&allowed_.empty()){
        allowed_.push_back(fs::weakly_canonical(root_));
        // Explicitly host-configured and built-in library roots are allowed,
        // but an untrusted source cannot expand the allowlist via TEXINPUTS.
        if(!texlib.empty())allowed_.push_back(fs::canonical(texlib_));
        if(auto bundled=postscript::bundled_texlib();!bundled.empty()&&fs::is_directory(bundled))
            allowed_.push_back(fs::canonical(bundled));
    }
}

fs::path ScriptJob::approved(const fs::path& path,bool host_selected) const {
    auto canonical=fs::canonical(path);
    if(!fs::is_regular_file(canonical))throw std::runtime_error("resource is not a regular file: "+canonical.string());
    if((policy_.restrict_roots || !allowed_.empty()) && !(host_selected&&policy_.roots.empty())){
        const auto inside=[&](const fs::path& root){
            auto relative=canonical.lexically_relative(root);
            return !relative.empty()&&!relative.is_absolute()&&*relative.begin()!="..";
        };
        if(std::none_of(allowed_.begin(),allowed_.end(),inside))
            throw std::runtime_error("resource outside allowed roots: "+canonical.string());
    }
    return canonical;
}
std::string ScriptJob::read_resource(const fs::path& path,std::string_view parent,bool binary,bool host_selected) {
    auto canonical=approved(path,host_selected);
    auto budget=std::min(policy_.max_resource_bytes,policy_.max_total_resource_bytes-resource_bytes_);
    budget=std::min(budget,binary?format_io::limit:max_source);
    std::string text;
    if(policy_.read) text=policy_.read(canonical.string());
    else {
        const int fd=::open(canonical.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
        if(fd<0)throw std::runtime_error("cannot open resource: "+canonical.string());
        struct Close{int fd;~Close(){::close(fd);}} close{fd};
        struct stat st{};
        if(::fstat(fd,&st)<0||!S_ISREG(st.st_mode)||st.st_size<0||static_cast<std::uintmax_t>(st.st_size)>budget)
            throw std::runtime_error("resource size/type limit: "+canonical.string());
#ifdef __linux__
        // Recheck the object actually opened, not just the pre-open pathname.
        const auto actual=approved(fs::path("/proc/self/fd")/std::to_string(fd),host_selected);
        if(actual!=canonical)throw std::runtime_error("resource changed during open");
#else
        if(policy_.restrict_roots||!allowed_.empty())throw std::runtime_error("restricted resource open requires Linux fd verification");
#endif
        char buffer[8192];
        for(;;){auto n=::read(fd,buffer,sizeof(buffer));if(n==0)break;if(n<0){if(errno==EINTR)continue;throw std::runtime_error("resource read failed");}
            if(static_cast<std::size_t>(n)>budget-text.size())throw std::runtime_error("resource bytes limit");
            text.append(buffer,static_cast<std::size_t>(n));}
    }
    if(text.size()>budget||(!binary&&text.find('\0')!=text.npos))throw std::runtime_error("resource bytes limit or NUL: "+canonical.string());
    resource_bytes_+=text.size();
    if(tracking_){
        auto id=canonical.string();
        if(!binary && tracking_->sources.contains(id)){
            if(tracking_->sources.file(id).text()!=text)throw std::runtime_error("resource changed within document: "+id);
        }else if(!binary) tracking_->sources.add(id,text);
        tracking_->include_edges.emplace_back(parent.empty()?root_id_:std::string(parent),id);
    }
    return text;
}

std::string ScriptJob::queue(Action action) {
    if (actions_.size() == 10000) throw std::length_error("too many document scripts");
    if (action.code.size() > max_source - script_bytes_)
        throw std::length_error("script source limit exceeded");
    script_bytes_ += action.code.size();
    actions_.push_back(std::move(action));
    return "\\quoinrunscript{" + std::to_string(actions_.size() - 1) + "}";
}

std::string ScriptJob::prepare(std::string_view source, const std::string& format_script) {
    std::string output;
    if (!format_script.empty()) {
        const auto path = approved(fs::absolute(format_script),true);
        append_source(output, queue({Kind::inline_code, language_for(path), read_resource(path,{},false,true), {}, path}) + "\n");
    }
    for (std::size_t i = 0; i < source.size();) {
        const auto start = i++;
        if (source[start] == '%') {
            auto end = source.find_first_of("\r\n", i);
            if (end == source.npos) end = source.size();
            append_source(output, source.substr(start, end - start));
            i = end;
            continue;
        }
        if (source[start] != '\\' || i == source.size()) {
            append_source(output, source.substr(start, 1));
            continue;
        }
        if (!letter(source[i])) {
            append_source(output, source.substr(start, 2));
            ++i;
            continue;
        }
        const auto name_start = i;
        while (i < source.size() && letter(source[i])) ++i;
        const auto command = source.substr(name_start, i - name_start);
        auto argument = source.find_first_not_of(" \t\n\r", i);
        if (command == "qdef" || command == "qeval" || command == "qexec") {
            auto [first, end] = tex_group(source, i);
            if (command == "qdef") {
                auto [body, after] = tex_group(source, end);
                append_source(output, queue({Kind::function_definition, {}, std::move(body), std::move(first), {}}));
                i = after;
            } else {
                const auto kind = command == "qeval" ? Kind::function_expression : Kind::function_statement;
                append_source(output, queue({kind, {}, std::move(first), {}, {}}));
                i = end;
            }
            continue;
        }
        const auto string_argument = [&](std::size_t at) {
            return at != source.npos && (source[at] == '(' || source[at] == '{');
        };
        if ((command == "concat" || command == "len" || command == "size") && string_argument(argument)) {
            const auto argument_end = [&](std::size_t at) {
                return source[at] == '(' ? string_literal_end(source, at) : expression_group_end(source, at);
            };
            auto end = argument_end(argument);
            if (command == "concat") {
                const auto second = source.find_first_not_of(" \t\r\n", end);
                if (!string_argument(second)) throw SourceError(end, "expected second string expression");
                end = argument_end(second);
            }
            append_source(output, queue({Kind::function_expression, {},
                                          std::string(source.substr(start, end - start)), {}, {}}));
            i = end;
            continue;
        }
        if (evaluators_.contains(std::string(command))) {
            if (argument == source.npos || source[argument] != '{') throw SourceError(start, "script requires a braced body");
            const auto end = inline_end(source, argument + 1, command == "lua", command == "ruby");
            append_source(output, queue({Kind::inline_code, std::string(command),
                                         std::string(source.substr(argument + 1, end - argument - 1)), {}, {}}));
            i = end + 1;
            continue;
        }
        if (command == "begin" && argument != source.npos && source[argument] == '{') {
            const auto group_end = source.find('}', argument + 1);
            if (group_end != source.npos) {
                const auto name = source.substr(argument + 1, group_end - argument - 1);
                const auto block = name == "lu" ? "lua" : name;
                if (evaluators_.contains(std::string(block))) {
                    std::string closing = "\\end{" + std::string(name) + "}";
                    auto end = source.find(closing, group_end + 1);
                    if (name != block) {
                        const std::string alternate = "\\end{" + std::string(block) + "}";
                        const auto other = source.find(alternate, group_end + 1);
                        if (other < end) { end = other; closing = alternate; }
                    }
                    if (end == source.npos) throw SourceError(start, "unterminated script environment");
                    append_source(output, queue({Kind::inline_code, std::string(block),
                        std::string(source.substr(group_end + 1, end - group_end - 1)), {}, {}}));
                    i = end + closing.size();
                    continue;
                }
            }
        }
        if (latex_ && (command == "documentclass" || command == "usepackage")) {
            if (argument != source.npos && source[argument] == '[') {
                const auto end = source.find(']', argument + 1);
                argument = end == source.npos ? end : source.find_first_not_of(" \t\r\n", end + 1);
            }
            if (argument != source.npos && source[argument] == '{') {
                const auto end = source.find('}', argument + 1);
                if (end != source.npos) {
                    const auto kind = command == "documentclass" ? Kind::document_class : Kind::package;
                    std::istringstream names(std::string(source.substr(argument + 1, end - argument - 1)));
                    for (std::string name; std::getline(names, name, ',');) {
                        name = trim(name);
                        if (simple_name(name)) append_source(output, queue({kind, {}, {}, std::move(name), {}}));
                    }
                }
            }
        }
        append_source(output, source.substr(start, i - start));
    }
    return output;
}

fs::path ScriptJob::find_file(std::string_view name, bool script_only) const {
    if (!simple_name(name)) throw std::invalid_argument("invalid TeX script library name");
    std::vector<fs::path> paths{active_dir_, root_};
    if (const char* path = std::getenv("TEXINPUTS")) {
        std::istringstream list(path);
        for (std::string entry; std::getline(list, entry, ':');)
            if (!entry.empty()) paths.emplace_back(entry);
    }
    if (!texlib_.empty()) paths.push_back(texlib_);
    if (const auto path = postscript::bundled_texlib(); !path.empty()) paths.push_back(path);
    for (const auto& path : paths) {
        if (!script_only) {
            const auto input = path / name;
            if (fs::is_regular_file(input)) return approved(input);
        } else {
            for (const auto suffix : suffixes) {
                const auto input = path / (std::string(name) + std::string(suffix));
                if (fs::is_regular_file(input)) return approved(input);
            }
        }
    }
    return {};
}

std::string ScriptJob::activate(std::string_view name, Kind kind, const ScriptBindings& bindings) {
    const std::string key = (kind == Kind::package ? "package:" : "class:") + std::string(name);
    if (loaded_.contains(key)) return {};
    loaded_[key] = true;
    std::string result;
    const auto path = find_file(name, true);
    if (!path.empty()) {
        const auto id = actions_.size();
        queue({Kind::inline_code, language_for(path), read_resource(path), std::string(name), path});
        append_source(result, execute(id, bindings).text);
        if (kind == Kind::package && bindings.register_package) bindings.register_package(std::string(name));
    } else {
        // A TeX library is source, not a host script. Run it through the same
        // bounded resource reader and preprocessing as included documents.
        const auto tex_path = find_file(std::string(name) +
            (kind == Kind::package ? ".sty" : ".cls"), false);
        if (!tex_path.empty()) {
            if (kind == Kind::package && bindings.register_package)
                bindings.register_package(std::string(name));
            if (kind == Kind::document_class && bindings.register_class)
                bindings.register_class(std::string(name), "11", "letter");
            append_source(result, prepare(read_resource(tex_path), {}));
            // Avoid joining the last control word to the document source.
            append_source(result, "\n");
        }
    }
    if (kind == Kind::package) {
        if (const auto package = packages_.find(std::string(name)); package != packages_.end())
            append_source(result, package->second);
    }
    return result;
}

TokenMachine::ScriptOutput ScriptJob::execute(std::size_t id, const ScriptBindings& bindings) {
    if (id >= actions_.size()) throw std::invalid_argument("unknown document script");
    if (remaining_ == 0) throw std::length_error("document script invocation limit");
    if (depth_ == 128) throw std::length_error("document script nesting limit");
    --remaining_;
    ++depth_;
    struct Depth {
        std::size_t& depth;
        ~Depth() { --depth; }
    } restore_depth{depth_};
    const auto action = actions_[id]; // Nested library loads can grow the action list.
    if (action.kind == Kind::function_definition) {
        functions_.define(action.name, action.code);
        return {};
    }
    if (action.kind == Kind::function_expression) {
        auto output = functions_.output(action.code);
        return {std::move(output.text), output.literal};
    }
    if (action.kind == Kind::function_statement) {
        functions_.execute(action.code);
        return {};
    }
    if (action.kind != Kind::inline_code) return {activate(action.name, action.kind, bindings)};
    const auto evaluator = evaluators_.find(action.language);
    if (evaluator == evaluators_.end()) throw std::runtime_error("no embedded " + action.language + " evaluator");
    struct RestoreDirectory {
        fs::path& value;
        fs::path previous;
        ~RestoreDirectory() { value = std::move(previous); }
    } restore{active_dir_, active_dir_};
    if (!action.file.empty()) active_dir_ = action.file.parent_path();
    std::string generated;
    ScriptContext context([&](std::string_view operation, const ScriptContext::Arguments& args) -> std::string {
        auto arity = [&](std::size_t low, std::size_t high) {
            if (args.size() < low || args.size() > high)
                throw std::invalid_argument("wrong number of arguments for tex." + std::string(operation));
        };
        if (operation == "emit") {
            for (const auto& text : args) append_source(generated, text);
        } else if (operation == "get_count" || operation == "set_count") {
            const bool get = operation == "get_count";
            arity(get ? 1 : 2, get ? 1 : 2);
            const auto index = integer(args[0]);
            if (index < 0 || index > 32767) throw std::out_of_range("count register must be 0..32767");
            if (get) return bindings.get_count(static_cast<unsigned>(index));
            bindings.set_count(static_cast<unsigned>(index), integer(args[1]));
        } else if (operation == "expand") {
            arity(1, 1);
            return bindings.expand(args[0]);
        } else if (operation == "define") {
            arity(2, 3);
            auto name = std::string_view(args[0]);
            if (name.starts_with('\\')) name.remove_prefix(1);
            if (name.empty() || !std::all_of(name.begin(), name.end(), letter))
                throw std::invalid_argument("tex.define expects a control word");
            const int count = args.size() == 3 ? integer(args[1]) : 0;
            if (count < 0 || count > 9) throw std::out_of_range("macro arity must be 0..9");
            bindings.define_macro(std::string(name), static_cast<unsigned>(count), args.back());
        } else if (operation == "set_typography") {
            arity(2, 2);
            if (bindings.set_typography) bindings.set_typography(args[0], args[1]);
            else if (args[0] == "fontsize") font_size_ = args[1];
            else if (args[0] == "papersize") paper_size_ = args[1];
            else throw std::invalid_argument("semantic typography supports fontsize and papersize");
        } else if (operation == "define_package") {
            arity(2, 2);
            if (!simple_name(args[0])) throw std::invalid_argument("invalid package name");
            packages_[args[0]] = args[1];
            if (bindings.register_package) bindings.register_package(args[0]);
        } else if (operation == "define_class") {
            arity(3, 3);
            if (!bindings.register_class) throw std::invalid_argument("tex.define_class requires QuoinLaTeX");
            if (!simple_name(args[0])) throw std::invalid_argument("invalid class name");
            bindings.register_class(args[0], args[1], args[2]);
        } else if (operation == "use_package" || operation == "use_class") {
            arity(1, 1);
            if (!simple_name(args[0])) throw std::invalid_argument("invalid TeX library name");
            append_source(generated, activate(args[0], operation == "use_package" ? Kind::package : Kind::document_class, bindings));
            if (operation == "use_class" && latex_) append_source(generated, "\\documentclass{" + args[0] + "}");
        } else if (operation == "input") {
            arity(1, 1);
            const auto path = find_file(args[0], false);
            if (path.empty()) throw std::runtime_error("cannot find TeX library input " + args[0]);
            return read_resource(path,action.file.empty()?root_id_:action.file.string());
        } else {
            throw std::invalid_argument("unknown TeX library operation " + std::string(operation));
        }
        return {};
    });
    try {
        append_source(generated, evaluator->second(action.code, context));
    } catch (const std::exception& error) {
        if (action.file.empty()) throw;
        throw std::runtime_error(action.file.string() + ": " + error.what());
    }
    return {std::move(generated)};
}

std::pair<std::string, std::string> ScriptJob::input(std::string_view name, std::string_view parent) {
    const fs::path file(name);
    if (file.empty() || name.size() > 4096 || name.find('\0') != name.npos)
        throw std::invalid_argument("invalid TeX input filename");
    std::vector<fs::path> paths;
    if (!parent.empty()) paths.push_back(fs::path(parent).parent_path());
    paths.push_back(root_);
    if (const auto* input_paths = std::getenv("TEXINPUTS")) {
        std::istringstream list(input_paths);
        for (std::string dir; std::getline(list, dir, ':');)
            if (!dir.empty()) paths.emplace_back(dir);
    }
    if (!texlib_.empty()) paths.push_back(texlib_);
    if (const auto path = postscript::bundled_texlib(); !path.empty()) paths.push_back(path);
    for (const auto& dir : paths) {
        auto path = dir / file;
        if (!fs::is_regular_file(path) && !file.has_extension()) path += ".tex";
        if (fs::is_regular_file(path)) {path=approved(path);return {prepare(read_resource(path,parent), {}), path.string()};}
    }
    throw std::runtime_error("cannot find TeX input " + std::string(name));
}

std::string ScriptJob::read_svg(std::string_view name, std::string_view parent) {
    if(name.empty() || name.size()>4096 || name.find('\0')!=name.npos)
        throw std::invalid_argument("invalid SVG filename");
    const fs::path file(name);
    if(file.extension()!=".svg")throw std::invalid_argument("includesvg requires a .svg filename");
    if(!parent.empty() && parent!=root_id_){
        const auto sibling=fs::path(parent).parent_path()/file;
        if(fs::is_regular_file(sibling))return read_resource(sibling,parent);
    }
    return read_resource(root_/file,parent);
}

void ScriptJob::dump(format_io::Writer& out) const {
    functions_.dump(out);
    out.text(font_size_);
    out.text(paper_size_);
    out.number(actions_.size());
    for (const auto& action : actions_) {
        out.number(static_cast<unsigned>(action.kind));
        out.text(action.language);
        out.text(action.code);
        out.text(action.name);
        out.text(action.file.string());
    }
    out.number(packages_.size());
    for (const auto& [name, source] : packages_) {
        out.text(name);
        out.text(source);
    }
}

void ScriptJob::load(format_io::Reader& in) {
    functions_.load(in);
    font_size_ = in.text();
    paper_size_ = in.text();
    for (auto count = in.number(10000); count; --count) {
        const auto kind = static_cast<Kind>(in.number(static_cast<unsigned>(Kind::function_statement)));
        auto language = in.text();
        auto code = in.text();
        auto name = in.text();
        auto file = in.text();
        queue({kind, std::move(language), std::move(code), std::move(name), std::move(file)});
    }
    for (auto count = in.number(10000); count; --count) {
        auto name = in.text();
        auto source = in.text();
        if (!simple_name(name) || !packages_.emplace(std::move(name), std::move(source)).second)
            format_io::invalid();
    }
}

}

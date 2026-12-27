#include "internal.hpp"
#include "shiba30_ir.h"
#include "mulib-xml.h"
#include "mulib-utf8.h"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

extern "C" int stream_xtas(const char *, size_t, sh_event, void *);

using Json = nlohmann::json;
static string escapeXML(string_view s) {
    require(mulib_xml_valid_text(s.data(), s.size()), "text cannot be represented in XML 1.0");
    string out;
    for (char c : s) {
        switch (c) {
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '&':
            out += "&amp;";
            break;
        case '\r':
            out += "&#13;";
            break;
        default:
            out += c;
        }
    }
    return out;
}
string xml_tree(const sh_context &c) {
    auto &tree = c.trees[SH_AST];
    require(tree.root != SH_NONE, "missing tree");
    string out = "<tree><root>" + std::to_string(tree.root) + "</root>";
    size_t i = 0;
    for (auto &n : tree.nodes) {
        out += "<node><id>" + std::to_string(i++) + "</id><kind>" + escapeXML(n.kind) +
               "</kind><text>" + escapeXML(n.text) + "</text><begin>" + std::to_string(n.begin) +
               "</begin><end>" + std::to_string(n.end) + "</end>";
        for (auto child : n.children)
            out += "<child>" + std::to_string(child) + "</child>";
        out += "</node>";
    }
    return out + "</tree>";
}
namespace {
struct EventCallback {
    sh_event emit;
    void *user;

    static int send(void *ctx, const char *name, const char *value, size_t depth) noexcept {
        auto &callback = *static_cast<EventCallback *>(ctx);
        try {
            return callback.emit(callback.user, name, value, depth);
        } catch (...) {
            return 0;
        }
    }
};

string quotedCode(string_view text, string_view lang) {
    string out = "\"";
    for (unsigned char c : text) {
        if (c == '\\' || c == '"' || (lang == "tcl" && (c == '$' || c == '[' || c == ']')))
            out += '\\';
        if (c < 32 || c == 127 || (lang == "c" && (c >= 128 || c == '?'))) {
            char code[12];
            std::snprintf(code, sizeof code, lang == "lua" ? "\\%03u" : "\\%03o", unsigned(c));
            out += code;
        } else
            out += char(c);
    }
    return out + '"';
}
string code(sh_context &c, const Tree &tree, const string &lang) {
    bool lua = lang == "lua", tcl = lang == "tcl";
    string decl, out;
    size_t i = 0;
    for (auto &n : tree.nodes) {
        auto id = std::to_string(i++);
        auto kind = quotedCode(n.kind, lang), text = quotedCode(n.text, lang);
        auto begin = std::to_string(n.begin), end = std::to_string(n.end);
        string ids;
        for (auto j : n.children) {
            if (!ids.empty()) ids += tcl ? " " : ",";
            ids += std::to_string(j);
        }
        if (lua) {
            out += "[" + id + "]={kind=" + kind + ",text=" + text + ",begin=" + begin +
                   ",[\"end\"]=" + end + ",children={" + ids + "}},\n";
        } else if (tcl) {
            out += "[dict create kind " + kind + " text " + text + " begin " + begin + " end " +
                   end + " children {" + ids + "}] ";
        } else {
            if (!ids.empty()) decl += "static const sh_id children_" + id + "[]={" + ids + "};\n";
            out += "{" + kind + "," + text + "," + begin + "," + end + "," +
                   (ids.empty() ? "NULL" : "children_" + id) + "," +
                   std::to_string(n.children.size()) + "},\n";
        }
    }
    auto root = std::to_string(tree.root);
    if (lua)
        return c.script(
            lang, "print('return {root=" + root + ",nodes={')\nprint(shiba.argument)\nprint('}}')",
            out, 0);
    if (tcl)
        return c.script(lang,
                        "puts \"return \\[dict create root " + root +
                            " nodes \\[list $shiba_argument\\]\\]\"",
                        out, 0);
    return "#include <shiba30.h>\n" + decl + "const sh_node shiba_nodes[]={\n" + out +
           "};\nconst sh_id shiba_root=" + root +
           ";\nconst size_t shiba_count=" + std::to_string(i) + ";\n";
}
void sexpr(const Json &v, string &out) {
    if (!v.is_structured()) {
        out += v.dump();
        return;
    }
    out += '(';
    bool first = true;
    for (auto it = v.begin(); it != v.end(); ++it) {
        if (!first) out += ' ';
        first = false;
        if (v.is_object()) out += "(" + it.key() + " ";
        sexpr(*it, out);
        if (v.is_object()) out += ')';
    }
    out += ')';
}
string yaml(const Json &doc) {
    const string json = doc.dump(2);
    string out = "---\n";
    size_t start = 0;
    for (size_t i = 0; (i = json.find_first_of("\177\302\342\357", i)) != string::npos;) {
        uint32_t cp;
        size_t used;
        if (!mulib_utf8_decode(reinterpret_cast<const unsigned char *>(json.data() + i),
                               json.size() - i, &cp, &used))
            throw std::runtime_error("YAML strings must be UTF-8");
        // JSON allows these literal characters; YAML rejects them or can fold them as newlines.
        if ((cp >= 0x7f && cp <= 0x9f) || cp == 0x2028 || cp == 0x2029 || cp == 0xfffe ||
            cp == 0xffff) {
            out.append(json, start, i - start);
            char escape[7];
            std::snprintf(escape, sizeof escape, "\\u%04x", unsigned(cp));
            out += escape;
            start = i + used;
        }
        i += used;
    }
    out.append(json, start, string::npos);
    out += "\n...\n";
    return out;
}
int event(void *user, const char *name, const char *value, size_t depth) {
    static_cast<Json *>(user)->push_back(
        {{"event", name}, {"value", value ? value : ""}, {"depth", depth}});
    return 1;
}
void validateBsonText(const Json &v) {
    if (v.is_string()) {
        auto &s = v.get_ref<const string &>();
        require(mulib_utf8_validate(reinterpret_cast<const unsigned char *>(s.data()), s.size()),
                "BSON strings must be UTF-8");
    } else if (v.is_structured()) {
        // All document keys are fixed ASCII literals.
        for (auto &item : v)
            validateBsonText(item);
    }
}
void fileSink(const string &path, const string &data, bool mapped) {
    require(!path.empty(), "file sink needs an output path");
    auto slash = path.find_last_of('/');
    auto name = slash == string::npos ? 0 : slash + 1;
    // Keep the temporary name short and distinct even when the destination does not exist.
    const char *pattern = string_view(path).substr(name).starts_with(".shiba30-")
                              ? ".shiba-XXXXXX"
                              : ".shiba30-XXXXXX";
    string temp = path.substr(0, name) + pattern;
    int fd;
    do {
        temp.replace(temp.size() - 6, 6, "XXXXXX");
        fd = mkostemp(temp.data(), O_CLOEXEC);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) throw std::runtime_error("cannot create output beside " + path);
    try {
        if (mapped && !data.empty()) {
            require(std::in_range<off_t>(data.size()), "mapped output is too large");
            int status;
            // Reserve blocks before writing through the mapping: a sparse file can fault
            // with SIGBUS if allocating a page later runs out of space.
            do {
                status = posix_fallocate(fd, 0, static_cast<off_t>(data.size()));
            } while (status == EINTR);
            require(status == 0, "cannot allocate mapped output");
            void *p = mmap(nullptr, data.size(), PROT_WRITE, MAP_SHARED, fd, 0);
            if (p == MAP_FAILED) throw std::runtime_error("cannot map output");
            std::memcpy(p, data.data(), data.size());
            do {
                status = msync(p, data.size(), MS_SYNC);
            } while (status < 0 && errno == EINTR);
            int unmap = munmap(p, data.size());
            require(!status && !unmap, "cannot flush mapped output");
        } else {
            for (size_t i = 0; i < data.size();) {
                auto n = write(fd, data.data() + i, data.size() - i);
                if (n < 0 && errno == EINTR) continue;
                require(n > 0, "file write failed");
                i += n;
            }
        }
        int status;
        do {
            status = fsync(fd);
        } while (status < 0 && errno == EINTR);
        require(status == 0, "cannot flush output");
        status = close(fd);
        fd = -1;
        require(status == 0, "cannot close output");
        if (rename(temp.c_str(), path.c_str()) != 0)
            throw std::runtime_error("cannot commit output");
    } catch (...) {
        if (fd >= 0) close(fd);
        unlink(temp.c_str());
        throw;
    }
}
} // namespace

int stream_xml(const char *xml, size_t size, sh_event emit, void *user) {
    if (!emit) return -1;
    EventCallback callback{emit, user};
    return stream_xtas(xml, size, EventCallback::send, &callback);
}

extern "C" const char *sh_semantic_state_name(sh_semantic_state status) {
    switch (status) {
    case SH_SEMANTIC_NOT_RUN: return "not-run";
    case SH_SEMANTIC_CHECKED: return "checked";
    case SH_SEMANTIC_INVALID: return "invalid";
    case SH_SEMANTIC_INCOMPLETE: return "incomplete";
    case SH_SEMANTIC_STALE: return "stale";
    }
    return "unknown";
}

extern "C" const char *sh_ir_verification(const sh_context *c) {
    return c && !c->irVerification.empty() &&
           c->irVerificationRevision == c->semanticRevision &&
           c->irVerificationStatus == c->semanticState &&
           c->irEffects.size() == c->ir.size() &&
           c->irSyntheticOrigins.size() == c->ir.size()
        ? c->irVerification.c_str() : nullptr;
}

extern "C" int sh_ir_mark_verified(sh_context *c, const char *contract,
                                    const sh_ir_annotation *rows, size_t count) {
    return c && c->protect([&]{
        require(c->pipelineAllowsIrMutation(), "pipeline artifact is not mutable IR");
        require(contract && (string_view(contract) == "mlvm-flat-ssa" ||
                            string_view(contract) == "firestone-ssa"),
                "unsupported IR verification contract");
        require(count == c->ir.size() && count <= 4096 && (count == 0 || rows),
                "IR verification metadata count mismatch");
        vector<vector<string>> effects;
        vector<string> synthetic;
        effects.reserve(count);
        synthetic.reserve(count);
        for (size_t i=0;i<count;++i) {
            const auto& row=rows[i];
            require(row.effects && row.effect_count && row.effect_count <= 64,
                    "IR verification requires explicit effects");
            vector<string> es;
            for (size_t j=0;j<row.effect_count;++j) {
                require(row.effects[j] && *row.effects[j] && std::strlen(row.effects[j]) <= 1024,
                        "invalid IR effect metadata");
                string e=row.effects[j];
                require(std::find(es.begin(),es.end(),e)==es.end(), "duplicate IR effect");
                es.push_back(std::move(e));
            }
            require(es.size()==1 || std::find(es.begin(),es.end(),"pure")==es.end(),
                    "pure must be the sole IR effect");
            effects.push_back(std::move(es));
            const string why=row.synthetic_reason?row.synthetic_reason:"";
            require(why.size()<=4096 &&
                    (c->ir[i].origin==SH_NONE ? !why.empty() : why.empty()),
                    "invalid IR provenance reason");
            synthetic.push_back(why);
        }
        // Transactional commit: a failed annotation leaves the old one intact.
        string label=contract;
        c->irEffects.swap(effects);
        c->irSyntheticOrigins.swap(synthetic);
        c->irVerification.swap(label);
        c->irVerificationRevision=c->semanticRevision;
        c->irVerificationStatus=c->semanticState;
    });
}

void sh_context::render() {
    Json doc = {{"target", target}, {"file", file}, {"pragmas", Json::array()}};
    for (auto &p : pragmas)
        doc["pragmas"].push_back({{"name", p.name}, {"argument", p.arg}, {"line", p.line}});
    auto &tree = trees[target == "cst" || target == "c-cst" ? SH_CST : SH_AST];
    string text;
    if (target == "source")
        text = source;
    else if (target == "xml")
        text = xml_tree(*this);
    else if (target == "c-ast" || target == "c-cst" || target == "lua" || target == "tcl") {
        require(tree.root != SH_NONE, "missing tree");
        text = code(*this, tree, target.starts_with("c-") ? "c" : target);
    } else if (target == "ast" || target == "cst") {
        require(tree.root != SH_NONE, "missing tree");
        doc["root"] = tree.root;
        auto &nodes = doc["nodes"] = Json::array();
        for (auto &n : tree.nodes)
            nodes.push_back({{"id", nodes.size()},
                             {"kind", n.kind},
                             {"text", n.text},
                             {"begin", n.begin},
                             {"end", n.end},
                             {"children", n.children}});
    } else if (target == "linear" || target == "graph") {
        const char* contract=sh_ir_verification(this);
        doc["semantic_status"]=sh_semantic_state_name(semanticState);
        // Keep uint64 revision exact across BSON/JSON consumers.
        doc["semantic_revision"]=std::to_string(semanticRevision);
        doc["ir_verification"]={{"structural",contract!=nullptr},
                                {"contract",contract?Json(contract):Json(nullptr)},
                                {"semantic_checked",semanticState==SH_SEMANTIC_CHECKED}};
        auto &instructions = doc["instructions"] = Json::array();
        for (size_t index=0;index<ir.size();++index) {
            const auto& n=ir[index];
            Json record={{"op",n.op},{"text",n.text},{"origin",n.origin}};
            if (contract) record["effects"]=irEffects[index];
            if (n.origin==SH_NONE) {
                record["provenance"]={{"kind","synthetic-or-unspecified"}};
                if (contract) record["provenance"]={{"kind","synthetic"},
                                                   {"reason",irSyntheticOrigins[index]}};
            } else if (n.origin<tree.nodes.size()) {
                const auto& node=tree.nodes[n.origin];
                Json p={{"kind","ast-node"},{"node",n.origin},{"prepared_file",file},
                        {"begin",node.begin},{"end",node.end}};
                const char* logical=nullptr; size_t line=0,begin=0,end=0;
                if (sh_location(this,node.begin,&logical,&line) && logical) {
                    p["logical_file"]=logical; p["logical_line"]=line;
                }
                if (sh_source_span(this,node.begin,node.end,&begin,&end)) {
                    p["original_input_begin"]=begin; p["original_input_end"]=end;
                }
                record["provenance"]=std::move(p);
            } else record["provenance"]={{"kind","unavailable"}};
            instructions.push_back(std::move(record));
        }
        if (target == "graph") {
            auto &relations = doc["edges"] = Json::array();
            for (auto &e : edges)
                relations.push_back({{"from", e.from}, {"to", e.to}, {"relation", e.relation}});
        }
    } else if (target == "xtas") {
        auto &events = doc["events"] = Json::array();
        auto xml = xml_tree(*this);
        require(stream_xml(xml.data(), xml.size(), event, &events) == 1, "XTas stream failed");
    } else
        throw std::runtime_error("unknown target: " + target);
    if (target == "source" || target == "xml" || target == "lua" || target == "tcl" ||
        target.starts_with("c-")) {
        if (format == "raw") {
            payload = std::move(text);
            return;
        }
        doc["content"] = std::move(text);
    }
    if (format == "json")
        payload = doc.dump() + "\n";
    else if (format == "yaml")
        payload = yaml(doc);
    else if (format == "sexpr") {
        sexpr(doc, payload);
        payload += '\n';
    } else if (format == "bson") {
        validateBsonText(doc);
        auto bytes = Json::to_bson(doc);
        payload.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    } else
        payload = invoke(SH_FORMAT, format, target, doc.dump());
}
void sh_context::deliver() {
    require(payload.size() <= policy.output_bytes, "serialized output exceeds policy limit");
    if (sink == "memory")
        output = std::move(payload);
    else if (sink == "stdout") {
        if (stdoutWriter) {
            check(stdoutWriter(stdoutUser, payload.data(), payload.size()), "stdout write failed");
            return;
        }
        FILE *out = stdout;
        flockfile(out);
        bool ok = fwrite(payload.data(), 1, payload.size(), out) == payload.size() && !fflush(out);
        funlockfile(out);
        require(ok, "stdout write failed");
    } else if (sink == "file" || sink == "mmap")
        fileSink(path, payload, sink == "mmap");
    else {
        auto it = hooks.find({SH_SINK, sink});
        if (it != hooks.end() && !it->second.fn) {
            auto bytes = invoke(SH_SINK, sink, path, payload);
            if (path.empty())
                output = std::move(bytes);
            else
                fileSink(path, bytes, false);
        } else {
            invoke(SH_SINK, sink, path, payload);
        }
    }
}

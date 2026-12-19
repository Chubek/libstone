#include "internal.hpp"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

using Json = nlohmann::json;
static string escapeXML(string_view s) {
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
    auto &tree = c.trees[0];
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
int event(void *user, const char *name, const char *value, size_t depth) {
    try {
        static_cast<Json *>(user)->push_back(
            {{"event", name}, {"value", value ? value : ""}, {"depth", depth}});
        return 1;
    } catch (...) {
        return 0;
    }
}
void fileSink(const string &path, const string &data, bool mapped) {
    require(!path.empty(), "file sink needs an output path");
    string temp = path + ".XXXXXX";
    int fd = mkstemp(temp.data());
    require(fd >= 0, "cannot create output beside " + path);
    try {
        if (mapped && !data.empty()) {
            require(!ftruncate(fd, data.size()), "cannot size output");
            void *p = mmap(nullptr, data.size(), PROT_WRITE, MAP_SHARED, fd, 0);
            require(p != MAP_FAILED, "cannot map output");
            std::memcpy(p, data.data(), data.size());
            int status = msync(p, data.size(), MS_SYNC);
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
        int status = close(fd);
        fd = -1;
        require(!status && !rename(temp.c_str(), path.c_str()), "cannot commit output");
    } catch (...) {
        if (fd >= 0) close(fd);
        unlink(temp.c_str());
        throw;
    }
}
} // namespace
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
        auto &instructions = doc["instructions"] = Json::array();
        for (auto &n : ir)
            instructions.push_back({{"op", n.op}, {"text", n.text}, {"origin", n.origin}});
        if (target == "graph") {
            auto &relations = doc["edges"] = Json::array();
            for (auto &e : edges)
                relations.push_back({{"from", e.from}, {"to", e.to}, {"relation", e.relation}});
        }
    } else if (target == "xtas") {
        auto &events = doc["events"] = Json::array();
        require(sh_events(this, event, &events), "XTas stream failed");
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
        payload = "---\n" + doc.dump(2) + "\n...\n";
    else if (format == "sexpr") {
        sexpr(doc, payload);
        payload += '\n';
    } else if (format == "bson") {
        auto bytes = Json::to_bson(doc);
        payload.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    } else
        payload = invoke(SH_FORMAT, format, target, doc.dump());
}
void sh_context::deliver() {
    if (sink == "memory")
        output = std::move(payload);
    else if (sink == "stdout")
        require(fwrite(payload.data(), 1, payload.size(), stdout) == payload.size() &&
                    !fflush(stdout),
                "stdout write failed");
    else if (sink == "file" || sink == "mmap")
        fileSink(path, payload, sink == "mmap");
    else
        invoke(SH_SINK, sink, path, payload);
}

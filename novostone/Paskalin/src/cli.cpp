#include "internal.hpp"
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
namespace pask {
namespace {
void usage() {
    cout << "pask run|debug|check|dot|dump|compile|optimize|build FILE [options]\n"
            "  --graph NAME  --output PORT  --workers N  --steps N  --trace  -O  -o FILE\n"
            "  FILE '-' reads stdin (except debug); -o '-' writes stdout (except build)\n"
            "  --name VALUE | name=VALUE     use JSON-like arrays, e.g. --xs '[1,2]'\n";
}
string readInput(const string &path) {
    ifstream file;
    if (path != "-") {
        file.open(path, ios::binary);
        require(bool(file), "cannot open " + path);
    }
    auto &in = path == "-" ? cin : file;
    string data;
    char buffer[8192];
    while (in.read(buffer, sizeof buffer))
        data.append(buffer, sizeof buffer);
    require(in.eof() && !in.bad(), "read failed: " + (path == "-" ? "stdin" : path));
    data.append(buffer, size_t(in.gcount()));
    return data;
}
void save(const string &path, const string &data) {
    if (path.empty() || path == "-") {
        cout << data << flush;
        require(bool(cout), "write failed: stdout");
        return;
    }
    ofstream f(path, ios::binary);
    require(bool(f), "cannot open for writing: " + path);
    f << data;
    f.close();
    require(bool(f), "write failed: " + path);
}
size_t limit(const string &text, const string &name, size_t minimum) {
    size_t n = 0;
    auto end = text.data() + text.size();
    auto [next, error] = from_chars(text.data(), end, n);
    require(error == errc{} && next == end && n >= minimum,
            name + " expects " + (minimum ? "a positive" : "a nonnegative") + " integer, got " +
                quote(text));
    return n;
}
void build(string bytes, string path) {
    namespace fs = filesystem;
    auto dir = fs::canonical("/proc/self/exe").parent_path();
    auto lib = dir / "libpaskalin.a";
    if (!fs::exists(lib))
        lib = dir.parent_path() / "lib/libpaskalin.a";
    require(fs::exists(lib), "cannot find libpaskalin.a");
    char file[] = "/tmp/pask-XXXXXX";
    int fd = mkstemp(file);
    require(fd >= 0, "cannot create temporary file");
    close(fd);
    ostringstream o;
    o << "#include <string>\nnamespace pask {int cli(int,char**,std::string);}\n"
         "int main(int c,char**v){static const unsigned char code[]={";
    for (unsigned char b : bytes)
        o << int(b) << ",";
    o << "};return pask::cli(c,v,std::string((const char*)code,sizeof code));}\n";
    save(file, o.str());
    pid_t child = fork();
    if (!child) {
        execlp("c++", "c++", "-std=c++20", "-x", "c++", file, "-x", "none", lib.c_str(), "-lgmpxx",
               "-lgmp", "-pthread", "-o", path.c_str(), (char *)nullptr);
        _exit(127);
    }
    int status = 0;
    bool ok = child > 0 && waitpid(child, &status, 0) == child && status == 0;
    unlink(file);
    require(ok, "C++ link failed");
}
} // namespace
int cli(int argc, char **argv, string embedded) {
    try {
        bool exe = !embedded.empty();
        if (argc > 1 && string(argv[1]) == "--help") {
            usage();
            return 0;
        }
        if (!exe && argc < 3) {
            usage();
            return 1;
        }
        string cmd = exe ? "run" : argv[1], out, graph;
        require(oneof(cmd, "run debug check dot dump compile optimize build"),
                "unknown command " + cmd);
        map<string, string> raw;
        Options opt;
        bool optimize = false, explicitWorkers = false;
        for (int i = exe ? 1 : 3; i < argc; i++) {
            string k = argv[i];
            auto arg = [&]() {
                require(++i < argc, "missing argument for " + k);
                return string(argv[i]);
            };
            if (k == "--workers") {
                opt.workers = limit(arg(), k, 1);
                explicitWorkers = true;
            } else if (k == "--steps")
                opt.steps = limit(arg(), k, 0);
            else if (k == "--graph")
                graph = arg();
            else if (k == "--output")
                opt.output = arg();
            else if (k == "--trace")
                opt.trace = true;
            else if (k == "-O" || k == "-O3")
                optimize = true;
            else if (k == "-o")
                out = arg();
            else {
                if (k.starts_with("--"))
                    k.erase(0, 2);
                auto j = k.find('=');
                raw[k.substr(0, j)] = j == string::npos ? arg() : k.substr(j + 1);
            }
        }
        string source = exe ? "embedded program" : argv[2];
        require(cmd != "debug" || source != "-",
                "debug requires a file; stdin is used for debugger commands");
        require(cmd != "build" || out != "-", "build requires an executable output path");
        if (!exe)
            embedded = readInput(source);
        Program p;
        try {
            p = Program::load(embedded);
            p.verify();
        } catch (const exception &e) {
            fail((source == "-" ? "stdin" : source) + ": " + e.what());
        }
        if (cmd == "optimize" || optimize)
            p.optimize();
        if (graph.empty())
            graph = p.entry;
        require(p.graphs.count(graph), "unknown graph " + graph);
        auto &g = p.graphs.at(graph);
        if (cmd == "check") {
            save(out, "ok: " + to_string(p.graphs.size()) + " graphs\n");
            return 0;
        }
        if (cmd == "dot")
            save(out, p.dot(graph));
        else if (cmd == "dump" || cmd == "optimize")
            save(out, p.dump());
        else if (cmd == "compile" || cmd == "build") {
            p.entry = graph;
            if (cmd == "compile")
                save(out.empty() ? graph + ".pbc" : out, p.encode());
            else
                build(p.encode(), out.empty() ? "a.out" : out);
        } else {
            if (cmd == "run" && !explicitWorkers && g.attrs.count("workers"))
                opt.workers = limit(g.attrs.at("workers"), graph + " workers attribute", 1);
            Results args;
            for (auto &[k, s] : raw) {
                require(find(g.inputs.begin(), g.inputs.end(), k) != g.inputs.end(),
                        "unknown argument " + k + " for graph " + graph);
                try {
                    bool plainString = g.types.at(k) == "string" && !s.starts_with("\"");
                    args[k] = plainString ? Value(s) : Value::parse(s);
                } catch (const exception &e) {
                    fail("graph " + graph + " argument " + k + ": " + e.what());
                }
            }
            if (cmd == "debug") {
                opt.workers = 1;
                bool running = false;
                string stop;
                map<string, string> history;
                opt.observe = [&, running, stop, history](const string &name, const Node &n,
                                                          const Args &a, const Results &r) mutable {
                    string k = name + "." + n.name;
                    history[k] = Value(a).show() + " => " + Value(r).show();
                    if (running && k != stop)
                        return;
                    running = false;
                    cerr << k << " " << history[k] << "\n";
                    for (string line;;) {
                        cerr << "pask> ";
                        if (!getline(cin, line) || line == "c") {
                            running = true;
                            break;
                        }
                        if (line == "s" || line.empty())
                            break;
                        if (line == "q")
                            fail("debugger stopped");
                        if (line.starts_with("break ")) {
                            stop = line.substr(6);
                            running = true;
                            break;
                        }
                        if (line.starts_with("p ")) {
                            auto id = line.substr(2);
                            cerr << (history.count(id) ? history.at(id) : "unavailable") << "\n";
                        } else if (line == "nodes") {
                            for (auto &[id, v] : history)
                                cerr << id << " " << v << "\n";
                        } else
                            cerr << "s step | c continue | break Graph.node | p Graph.node | nodes "
                                    "| q\n";
                    }
                };
                auto r = p.run(graph, args, opt);
                ostringstream o;
                for (auto &[k, v] : r)
                    o << k << "=" << v.show() << "\n";
                save(out, o.str());
                return 0;
            }
            auto r = p.run(graph, args, opt);
            ostringstream o;
            for (auto &k : g.outputs)
                if (r.count(k) && !g.types.at(k).starts_with("state<"))
                    o << k << "=" << r.at(k).show() << "\n";
            save(out, o.str());
        }
        return 0;
    } catch (const exception &e) {
        cerr << "pask: " << e.what() << "\n";
        return 1;
    }
}
} // namespace pask

#include "internal.hpp"
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
namespace pask {
namespace {
void usage() {
    cout << "pask run|debug|check|dot|dump|compile|optimize|build FILE [options]\n"
            "  --graph NAME  --output PORT  --workers N  --steps N  --trace  -O  -o FILE\n"
            "  --name VALUE | name=VALUE     use JSON-like arrays, e.g. --xs '[1,2]'\n";
}
void save(string path, string data) {
    if (path.empty()) {
        cout << data;
        return;
    }
    ofstream f(path, ios::binary);
    require(bool(f << data), "write failed: " + path);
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
        map<string, string> raw;
        Options opt;
        bool optimize = false;
        if (!exe) {
            ifstream f(argv[2], ios::binary);
            require(bool(f), "cannot open " + string(argv[2]));
            embedded.assign(istreambuf_iterator<char>(f), {});
        }
        for (int i = exe ? 1 : 3; i < argc; i++) {
            string k = argv[i];
            auto arg = [&]() {
                require(++i < argc, "missing argument for " + k);
                return string(argv[i]);
            };
            if (k == "--workers")
                opt.workers = stoul(arg());
            else if (k == "--steps")
                opt.steps = stoul(arg());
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
        auto p = Program::load(embedded);
        p.verify();
        if (cmd == "optimize" || optimize)
            p.optimize();
        if (graph.empty())
            graph = p.entry;
        require(p.graphs.count(graph), "unknown graph " + graph);
        auto &g = p.graphs.at(graph);
        if (opt.workers == 1 && g.attrs.count("workers"))
            opt.workers = stoul(g.attrs.at("workers"));
        if (cmd == "check") {
            cout << "ok: " << p.graphs.size() << " graphs\n";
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
        } else if (cmd == "run" || cmd == "debug") {
            Results args;
            for (auto &[k, s] : raw) {
                require(g.types.count(k), "unknown argument " + k);
                args[k] =
                    g.types.at(k) == "string" && !s.starts_with("\"") ? Value(s) : Value::parse(s);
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
                for (auto &[k, v] : r)
                    cout << k << "=" << v.show() << "\n";
                return 0;
            }
            auto r = p.run(graph, args, opt);
            ostringstream o;
            for (auto &k : g.outputs)
                if (r.count(k) && !g.types.at(k).starts_with("state<"))
                    o << k << "=" << r.at(k).show() << "\n";
            save(out, o.str());
        } else
            fail("unknown command " + cmd);
        return 0;
    } catch (const exception &e) {
        cerr << "pask: " << e.what() << "\n";
        return 1;
    }
}
} // namespace pask

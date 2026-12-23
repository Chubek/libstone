/* C++ catalogue boundary; bundle and transport implementations are C. */
#include "termbox.h"
#include "catalogue.hpp"
#include "dombuild/services.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <map>
#include <unistd.h>
namespace fs = std::filesystem;
static void require(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
static int run(std::vector<std::string> args) {
    std::vector<char *> argv;
    for (auto &a : args) argv.push_back(a.data());
    argv.push_back(nullptr); return tb_run(argv.data());
}
// Relative defaults resolve against the executable directory, so an installed
// prefix can be relocated without rebuilding.
static std::string beside(const char *fallback) {
    if (fallback[0] != '.') return fallback;
    fs::path self = fs::read_symlink("/proc/self/exe").parent_path();
    return (self / fallback).lexically_normal().string();
}
static std::string tool(const char *env, const char *fallback) {
    const char *p = getenv(env);
    return p && *p ? p : beside(fallback);
}

int main(int argc, char **argv) {
    try {
        if (argc < 2 || std::string(argv[1]) == "--help") {
            std::cout << "termboxctl compile ENV NAME [--store DIR] [--directory DIR] [--backend vm|c|native]\n"
                         "termboxctl list [--directory DIR]\n"
                         "termboxctl remove NAME [--directory DIR]\n"
                         "termboxctl launch NAME [--directory DIR] [--inline|--window]\n"
                         "termboxctl instances | send INSTANCE MESSAGE | receive INSTANCE\n"
                         "Use -- before opaque arguments that begin with a dash.\n";
            return argc < 2 ? 2 : 0;
        }
        std::string command = argv[1];
        std::vector<std::string> args;
        std::map<std::string, std::string> options;
        bool window = false, mode_given = false, raw = false;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (raw) { args.push_back(a); continue; }
            if (a == "--") { raw = true; continue; }
            if (a == "--window" || a == "--inline") { window = a == "--window"; mode_given = true; continue; }
            if (a == "--store" || a == "--directory" || a == "--backend") {
                require(i + 1 < argc, "missing option value"); options[a] = argv[++i];
            } else { require(a.rfind("--", 0) != 0, "unknown option: " + a); args.push_back(a); }
        }
        require(!mode_given || command == "launch", "launch mode is only valid with launch");
        require(command == "compile" || (!options.count("--store") && !options.count("--backend")),
                "--store and --backend are only valid with compile");
        fs::path dir = fs::absolute(options.count("--directory") ? fs::path(options["--directory"]) : tb::directory());
        if (command == "compile") {
            require(args.size() == 2 && tb::valid_name(args[1]), "compile requires ENV and a valid NAME");
            std::string backend = options.count("--backend") ? options["--backend"] : "vm";
            require(backend == "vm" || backend == "c" || backend == "native", "backend must be vm, c, or native");
            fs::create_directories(dir);
            std::string temp = (dir / ".compile-XXXXXX").string();
            require(mkdtemp(temp.data()), "cannot create staging directory");
            struct Cleanup { fs::path p; ~Cleanup() { std::error_code ec; fs::remove_all(p, ec); } } cleanup{temp};
            dbld_store *store = nullptr;
            require(!dbld_open(options.count("--store") ? options["--store"].c_str() : nullptr, &store), "cannot open venvfs store");
            struct Store { dbld_store *s; ~Store() { dbld_close(s); } } owner{store};
            char root[4096];
            int rc = dbld_env_root(store, args[0].c_str(), root, sizeof root);
            require(!rc, dbld_error(store));
            fs::path relative = fs::relative(dir, fs::canonical(root));
            require(!relative.empty() && *relative.begin() == "..", "output directory must be outside the environment root");
            std::string archive = temp + "/root.tar.gz";
            rc = dbld_snapshot(store, root, archive.c_str());
            require(!rc, dbld_error(store));
            std::string ts = tool("TERMBOX_TERMSCRIPT", TB_TERMSCRIPT);
            // The VM backend only needs the two frontends from the data
            // directory; the C/native backends need the Termscript driver.
            std::string scripts = tool("TERMBOX_SCRIPTS", TB_SCRIPTS);
            std::string payload[3] = {archive, temp + "/inline", temp + "/window"};
            for (int i = 1; i < 3; ++i) {
                std::string source = scripts + (i == 1 ? "/termbox.tsc" : "/window.tsc");
                require(fs::exists(source), "missing Termscript frontend: " + source);
                if (backend == "vm") fs::copy_file(source, payload[i]);
                else {
                    require(!run({ts, "--backend", backend == "native" ? "qbe" : "c", "-o", payload[i], source}), "Termscript compilation failed");
                    require(!tb_elf_check(payload[i].c_str()), "Termscript did not produce an ELF executable");
                }
            }
            const char *paths[] = {payload[0].c_str(), payload[1].c_str(), payload[2].c_str()};
            std::string output = temp + "/bundle";
            std::string runtime = tool("TERMBOX_RUNTIME", TB_RUNTIME);
            require(!tb_bundle_write(runtime.c_str(), output.c_str(), args[1].c_str(), backend.c_str(), paths),
                    "ELF bundle creation failed (runtime ELF unusable: " + runtime + ")");
            tb::publish(dir, args[1], output);
            std::cout << (dir / args[1]).string() << '\n'; return 0;
        }
        if (command == "list") {
            require(args.empty(), "list takes no arguments");
            for (const auto &name : tb::list(dir)) std::cout << name << '\n';
            return 0;
        }
        if (command == "launch") {
            require(args.size() == 1, "launch requires NAME");
            return run({tb::lookup(dir, args[0]).string(), window ? "--window" : "--inline"});
        }
        if (command == "remove") {
            require(args.size() == 1, "remove requires NAME");
            std::cout << tb::forget(dir, args[0]).string() << '\n'; return 0;
        }
        std::string request;
        if (command == "instances" && args.empty()) request = "LIST";
        else if (command == "send" && args.size() == 2 && tb::valid_name(args[0])) request = "SEND " + args[0] + "\n" + args[1];
        else if (command == "receive" && args.size() == 1 && tb::valid_name(args[0])) request = "RECV " + args[0];
        else throw std::runtime_error("invalid command or arguments; see --help");
        char reply[16384];
        int rc = tb_request(tb::endpoint().c_str(), request.c_str(), reply, sizeof reply);
        std::cout << reply << '\n'; return rc ? 1 : 0;
    } catch (const std::exception &e) { std::cerr << "termboxctl: " << e.what() << '\n'; return 1; }
}

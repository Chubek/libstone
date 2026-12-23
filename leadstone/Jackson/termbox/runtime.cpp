#include "termbox.h"
#include "catalogue.hpp"
#include "dombuild/services.h"
#include <filesystem>
#include <iostream>
#include <fstream>
#include <thread>
#include <atomic>
#include <chrono>
#include <unistd.h>
namespace fs = std::filesystem;
static std::string setting(const char *key, const char *fallback) {
    const char *p = getenv(key); return p && *p ? p : fallback;
}
int main(int argc, char **argv) {
    try {
        bool window = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                std::cout << "usage: Termbox [--inline|--window]\n"
                            "  --inline  reuse the current terminal (default; safe under WSL and MSYS shells)\n"
                            "  --window  open a Termlib X11 compositor window\n";
                return 0;
            }
            if (arg == "--window") window = true;
            else if (arg == "--inline") window = false;
            else throw std::runtime_error("usage: Termbox [--inline|--window]");
        }
        // chdir below makes relative paths meaningless to the frontends.
        std::string tmp = fs::absolute(fs::temp_directory_path() / "termbox-session-XXXXXX").string();
        if (!mkdtemp(tmp.data())) throw std::runtime_error("cannot create session directory");
        struct Cleanup { fs::path p; ~Cleanup() { std::error_code ec; fs::remove_all(p, ec); } } cleanup{tmp};
        char name[128], backend[8];
        if (tb_bundle_read("/proc/self/exe", tmp.c_str(), name, backend)) throw std::runtime_error("invalid or corrupt Termbox ELF bundle");
        dbld_store *store = nullptr;
        if (dbld_open((tmp + "/store").c_str(), &store)) throw std::runtime_error("cannot create session store");
        int rc = dbld_extract(store, (tmp + "/root.tar.gz").c_str(), (tmp + "/root").c_str());
        std::string error = dbld_error(store); dbld_close(store);
        if (rc) throw std::runtime_error(error.empty() ? "cannot extract environment snapshot" : error);
        // 95 keeps NAME-PID inside the 127-character component limit.
        std::string id = std::string(name).substr(0, 95) + "-" + std::to_string(getpid());
        std::string url = tb::endpoint();
        char reply[16384];
        setenv("TERMBOX_INSTANCE", id.c_str(), 1);
        setenv("TERMBOX_ENDPOINT", url.c_str(), 1);
        setenv("TERMBOX_NAME", name, 1);
        setenv("VENVFS_ROOT", (tmp + "/root").c_str(), 1);
        setenv("DOMBUILD_ENV", name, 1);
        setenv("PATH", (tmp + "/root/bin:" + setting("PATH", "/usr/bin:/bin")).c_str(), 1);
        std::string shell = setting("TERMBOX_SHELL", TB_SHELL);
        setenv("TERMBOX_SHELL", shell.c_str(), 1);
        // Fontconfig configuration is inherited by the Termscript subprocess.
        std::ofstream fonts(tmp + "/fonts.conf");
        std::string fontdir = setting("TERMBOX_FONTS", TB_FONTS);
        auto xml = [](const std::string &s) {
            std::string out;
            for (char c : s) { if (c == '&') out += "&amp;"; else if (c == '<') out += "&lt;"; else if (c == '>') out += "&gt;"; else out += c; }
            return out;
        };
        fonts << "<?xml version=\"1.0\"?><!DOCTYPE fontconfig SYSTEM \"fonts.dtd\"><fontconfig><include ignore_missing=\"yes\">/etc/fonts/fonts.conf</include><dir>" << xml(fontdir) << "</dir></fontconfig>";
        fonts.close();
        if (!fonts) throw std::runtime_error("cannot write font configuration");
        setenv("FONTCONFIG_FILE", (tmp + "/fonts.conf").c_str(), 1);
        if (chdir((tmp + "/root").c_str())) throw std::runtime_error("cannot enter environment root");
        std::string program = tmp + (window ? "/window" : "/inline");
        // Bundles are self-contained for c/native; only vm needs the driver,
        // and a bare name is resolved on PATH so the prefix may relocate.
        std::string driver = setting("TERMBOX_TERMSCRIPT", TB_TERMSCRIPT);
        if (tb_request(url.c_str(), ("HELLO " + id).c_str(), reply, sizeof reply))
            throw std::runtime_error(std::string("start termbox-server first: ") + reply);
        std::atomic<bool> done{false};
        std::thread heartbeat([&] {
            unsigned tick = 0;
            while (!done) {
                if (!(tick++ % 20)) {
                    char response[16384];
                    if (tb_request(url.c_str(), ("PING " + id).c_str(), response, sizeof response))
                        tb_request(url.c_str(), ("HELLO " + id).c_str(), response, sizeof response);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
        char *vm[] = {driver.data(), program.data(), nullptr};
        char *compiled[] = {program.data(), nullptr};
        rc = tb_run(std::string(backend) == "vm" ? vm : compiled);
        done = true; heartbeat.join();
        tb_request(url.c_str(), ("BYE " + id).c_str(), reply, sizeof reply);
        return rc;
    } catch (const std::exception &e) { std::cerr << "termbox: " << e.what() << '\n'; return 1; }
}

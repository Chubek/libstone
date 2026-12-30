#include <kerncc/catalog.hpp>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

using namespace millstone::kerncc;

int main(int argc, char** argv) {
    assert(argc == 2);
    auto real = Catalog::read(argv[1]);
    assert(real.records().size() == 2824);
    assert(!real.closure("clip").empty());

    char name[] = "/tmp/opencode/kerncc-catalog-test-XXXXXX";
    auto temp = mkdtemp(name);
    assert(temp);
    auto dir = std::filesystem::path(temp);
    auto write = [&](const std::string& text) {
        std::ofstream out(dir / "MANIFEST.yaml");
        out << text;
        assert(out.good());
    };
    auto rejects = [&](const std::string& text) {
        write(text);
        bool rejected = false;
        try { (void)Catalog::read(dir); } catch (const Error&) { rejected = true; }
        assert(rejected);
    };
    const std::string prefix = "modules:\n- name: a\n  header: a.h\n  implementation: static-inline\n";
    write(prefix + "  dependencies: [b, c]\n"
          "- name: b\n  header: b.h\n  implementation: static-data\n  dependencies: []\n"
          "- name: c\n  header: c.h\n  implementation: static-inline\n  dependencies:\n  - b\n");
    auto catalog = Catalog::read(dir);
    auto closure = catalog.closure("a");
    assert(closure.size() == 3 && closure[0].name == "b" &&
           closure[1].name == "c" && closure[2].name == "a");
    rejects(prefix + "  header: other.h\n");
    rejects(prefix + "  dependencies: []\n  dependencies: [b]\n");
    rejects(prefix + "  dependencies: [b,,c]\n");
    rejects(prefix + "  dependencies: [b,]\n");
    rejects(prefix + "  dependencies: [,b]\n");
    rejects(prefix + "  header:\n");
    rejects(prefix + "  header : other.h\n");
    rejects(prefix + "  - unexpected\n");
    rejects("modules:\n- name: \n  header: a.h\n  implementation: static-inline\n");
    rejects("modules:\n  header: a.h\n");
    std::filesystem::remove(dir / "MANIFEST.yaml");
    std::filesystem::remove(dir);
    std::cout << "catalog frontend regression checks passed\n";
}

#include <quoinstone/document.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace quoinstone::document;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected output directory");
        Document doc;
        doc.title = "Title & <é> 😀";
        doc.author = "Author & Co";
        doc.root = DocumentNode("document", "", {
            DocumentNode("p", "", {DocumentNode("text", "A & <B> \"é\" 😀\t\n")}),
            DocumentNode("label", "section&one")
        });
        Options options;
        for (auto [format, name] : {std::pair{Format::xhtml, "document.xhtml"},
                                    std::pair{Format::epub, "document.epub"}}) {
            options.format = format;
            auto bytes = render(doc, options);
            std::ofstream out(std::string(argv[1]) + "/" + name, std::ios::binary);
            out.write(bytes.data(), bytes.size());
            check(bool(out), "failed to write fixture");
        }
        const std::vector<std::string> invalid = {
            std::string("\0", 1), "\x01", "\xEF\xBF\xBE", "\xEF\xBF\xBF",
            "\x80", "\xC0\x80", "\xE0\x80\x80", "\xF0\x80\x80\x80",
            "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80",
            "\xE2\x82", "\xE2\x28\xA1"
        };
        for (auto format : {Format::html, Format::xhtml, Format::epub}) {
            options.format = format;
            for (const auto& value : invalid) {
                for (int field = 0; field != 3; ++field) {
                    Document bad = doc;
                    if (field == 0) bad.title = value;
                    if (field == 1) bad.root.children[0].children[0].text = value;
                    if (field == 2) bad.root.children[1].text = value;
                    bool rejected = false;
                    try { (void)render(bad, options); }
                    catch (const std::runtime_error&) { rejected = true; }
                    check(rejected, "invalid XML input accepted");
                }
            }
        }
        std::cout << "render XML tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

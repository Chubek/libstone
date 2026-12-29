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

static void write_fixture(const std::string& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), bytes.size());
    check(bool(out), "failed to write fixture");
}

static void drawing_fixtures(const std::string& directory) {
    Compiler compiler;
    auto doc=compiler.parse(R"(\qdraw{36bp}{18bp}{9bp}{
      save; transform 1 0 0 1 5 0;
      rect 0 -7 20 20; rect 5 -3 8 8; eoclip;
      transform 1 0 0 1 2 0;
      rect -20 -20 60 60; fill 1 0 0;
      restore;
      rect 22 -6 20 5; fill 0 0 1;
      move 27 3; cubic 27 14 33 14 33 3; stroke 2 0 1 0;
      text 0 7 6 0 0 0 {A\&B};
    }\par
    \qdraw{12bp}{8bp}{0bp}{rect 0 0 12 8; clip; rect 0 0 12 8; fill 1 0 1;}
    $x$)");
    // The label follows the first clip in document order.
    doc.root.children.emplace_back("label","quoinstone-clip-1");

    Options options;
    options.page_width=100;
    options.page_height=100;
    options.margin=10;
    for (auto format : {Format::html,Format::xhtml,Format::epub,Format::pdf,Format::postscript}) {
        options.format=format;
        write_fixture(directory+"/drawing."+format_name(format),render(doc,options));
    }

    options.format=Format::html;
    bool font_requested=false;
    options.font_provider=[&](bool bold,bool italic,bool mono)->std::string {
        font_requested=!bold && !italic && !mono;
        throw std::runtime_error("test drawing font provider");
    };
    bool rejected=false;
    try { (void)render(doc,options); }
    catch (const std::runtime_error& error) {
        rejected=std::string_view(error.what())=="test drawing font provider";
    }
    check(font_requested && rejected, "SVG drawing label bypassed the font provider");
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
            write_fixture(std::string(argv[1]) + "/" + name, render(doc, options));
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
        drawing_fixtures(argv[1]);
        std::cout << "render XML tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

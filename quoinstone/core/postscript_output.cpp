#include "postscript_output.h"
#include "page_builder.h"
#include "typesetter.h"
#include "tokenizer.h"
#include "parser.h"
#include "../include/domtex/domtex.h"
#include "../output/output_driver.h"
#include <postscript/output.hpp>
#include <postscript/session.hpp>
#include <algorithm>
#include <cstdint>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

// MIT-licensed MicroPython bitmap font, including its copyright and license.
#include "../../third_party/metatk/third_party/micropython/extmod/font_petme128_8x8.h"

namespace quotex {
namespace {

// PageSpec uses TeX scaled points, whereas PostScript uses 1/72-inch points.
double points(int32_t sp, double fallback) {
    return sp > 0 ? static_cast<double>(sp) * 72.0 / (72.27 * 65536.0) : fallback;
}

class PostScriptDriver final : public OutputDriver {
public:
    void begin_document(const std::string&, const PageSpec& spec) override {
        out_.str({});
        out_.clear();
        out_.imbue(std::locale::classic());
        width_ = points(spec.width, 612);
        height_ = points(spec.height, 792);
        left_ = points(spec.left_margin, 72);
        right_ = points(spec.right_margin, 72);
        top_ = points(spec.top_margin, 72);
        bottom_ = points(spec.bottom_margin, 72);
        if (width_ > 14400 || height_ > 14400 ||
            width_ - left_ - right_ < 6 || height_ - top_ - bottom_ < 8)
            throw std::runtime_error("invalid PostScript page dimensions or margins");
        out_ << "%!PS-Adobe-3.0\n<< /PageSize [" << width_ << ' '
             << height_ << "] >> setpagedevice\n0 setgray\n";
        open_ = false;
        count_ = 0;
        glyphs_ = 0;
    }

    void end_document() override { out_ << "%%EOF\n"; }
    void begin_page(int) override { start_page(); }
    void end_page() override {
        if (open_) { out_ << "showpage\n"; open_ = false; }
    }
    void output_node(const TypesetNode& node) override {
        switch (node.type) {
        case NodeType::HList:
        case NodeType::VList:
            break;
        case NodeType::Glyph:
        case NodeType::Ligature:
            for (unsigned char c : node.text) glyph(c);
            break;
        case NodeType::Glue:
            glyph(' ');
            break;
        default:
            throw std::runtime_error("unsupported typeset node in PostScript output");
        }
        for (const auto& child : node.children)
            if (child) output_node(*child);
    }
    void set_output_path(const std::string&) override {}
    void set_metadata(const std::string&, const std::string&) override {}
    void flush() override {}
    std::string source() const { return out_.str(); }
    std::size_t count() const { return count_; }

private:
    void start_page() {
        if (open_) end_page();
        if (++count_ > 1024) throw std::runtime_error("PostScript page limit exceeded");
        out_ << "%%Page: " << count_ << ' ' << count_ << "\n";
        x_ = left_;
        y_ = height_ - top_ - 8;
        open_ = true;
    }
    void glyph(unsigned char c) {
        if (c < 32 || c > 126)
            throw std::runtime_error("PostScript output supports printable ASCII only");
        if (++glyphs_ > 128) throw std::runtime_error("PostScript text limit exceeded");
        if (!open_) start_page();
        if (x_ + 6 > width_ - right_) {
            x_ = left_;
            y_ -= 14;
            if (y_ < bottom_) { end_page(); start_page(); }
        }
        const auto* bitmap = font_petme128_8x8 + (c - 32) * 8;
        // Coalesce vertical pixels to keep the VM's execution cost bounded.
        for (int col = 0; col < 8; ++col) {
            for (int row = 0; row < 8;) {
                if (!(bitmap[col] & (1u << row))) { ++row; continue; }
                const int start = row;
                while (row < 8 && (bitmap[col] & (1u << row))) ++row;
                out_ << x_ + col * .75 << ' ' << y_ + (8 - row) * .75
                     << " .75 " << (row - start) * .75 << " rectfill\n";
            }
        }
        x_ += 6;
    }
    std::ostringstream out_;
    double width_ = 0, height_ = 0, left_ = 0, right_ = 0, top_ = 0, bottom_ = 0;
    double x_ = 0, y_ = 0;
    std::size_t count_ = 0, glyphs_ = 0;
    bool open_ = false;
};

} // namespace

PostScriptResult render_postscript(PageBuilder& builder) {
    try {
        PostScriptDriver driver;
        builder.shipout(driver);
        if (driver.count() == 0) return {{}, "no pages to render", 0};
        auto source = driver.source();
        quoinstone::postscript::PageCollector pages(1024);
        quoinstone::postscript::SessionOptions options;
        options.output = &pages;
        options.execution_step_limit = 65536;
        options.instruction_limit = 100000000;
        quoinstone::postscript::Session session(options);
        auto result = session.evaluate(source);
        if (!result.error.empty())
            return {{}, "PostScript " + result.error + " at byte " +
                        std::to_string(result.offset), 0};
        if (pages.pages().size() != driver.count())
            return {{}, "PostScript page count mismatch", 0};
        return {std::move(source), {}, pages.pages().size()};
    } catch (const std::exception& e) {
        return {{}, e.what(), 0};
    }
}

PostScriptResult compile_postscript(Engine& engine, const std::string& source) {
    try {
        Tokenizer tokenizer;
        tokenizer.set_input(source);
        Parser parser(tokenizer, engine.expander());
        auto ast = parser.parse();
        if (!ast) return {{}, "QuoinTeX parse failed", 0};
        auto node = engine.typesetter().typeset(*ast);
        std::vector<std::unique_ptr<TypesetNode>> pages;
        if (node) pages.push_back(std::move(node));
        engine.page_builder().build_pages(pages);
        return render_postscript(engine.page_builder());
    } catch (const std::exception& e) {
        return {{}, e.what(), 0};
    }
}

} // namespace quotex

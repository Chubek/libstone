#pragma once
#include "orient.hpp"
#include "script_context.hpp"
#include "graphics.hpp"
#include <libmeta/ExpansionManager.hpp>
#include <libmeta/PPX.hpp>
#include <libmeta/ASTExtension.hpp>
#include <libmeta/MetaObject.hpp>
#include <libmeta/Protocol.hpp>
#include <libmeta/Rewrite.hpp>
#include <libfront/Common.hpp>
#include <libfront/ASTContract.hpp>
#include <libir/Graph.hpp>
#include <libdiag/Diagnostic.hpp>
#include <libdiag/SourceManager.hpp>
#include <set>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::document {
using DocumentNode = firestone::front::Node;
using Syntax = firestone::meta::Syntax;
enum class Format { pdf, html, xhtml, epub, postscript, markdown, text, docir, mathml, dvi, tex_format };
struct Document {
    DocumentNode root;
    std::string title="Untitled", author, language="en", class_name="article";
    double font_size=11;
    bool a4=false;
    firestone::ir::DirectedGraph<std::string> dependencies;
};
struct DisplayIR;
struct ResourcePolicy {
    std::vector<std::string> roots;
    bool restrict_roots=true;
    std::size_t max_resource_bytes=8*1024*1024, max_total_resource_bytes=8*1024*1024, max_include_depth=128;
    std::function<std::string(std::string_view)> read;
};
enum class LayoutMode { native, press, certified };
struct Options {
    Format format=Format::pdf;
    std::string font, bold_font, italic_font, bold_italic_font, mono_font;
    std::string math_font; // Explicit standalone TrueType OpenType MATH face; default bundled Noto Sans Math.
    std::string language="en";
    double page_width=612, page_height=792, margin=72, font_size=11;
    bool use_document_geometry=true, use_document_font_size=true, justify=true, verify_smt=false;
    std::size_t max_pages=1024;
    bool semantic=false;
    LayoutMode layout_mode=LayoutMode::native;
    orient::NumeralPolicy numeral_policy=orient::NumeralPolicy::preserve;
    // Receives one aggregate line packing evidence record per selected line.
    std::function<void(std::string_view)> layout_evidence_sink;
    std::string texlib, tex_format;
    std::string format_script; // Trusted .qlua or .qtxl format initializer.
    ResourcePolicy resource_policy;
    std::function<void(const firestone::diag::Diagnostic&)> diagnostic_sink;
    std::function<DisplayIR(const Document&, const Options&)> layout_provider;
    std::function<std::string(bool bold,bool italic,bool mono)> font_provider;
    std::function<std::vector<std::string>()> fallback_fonts_provider;
    std::function<std::string(const Document&,const Options&,std::size_t*)> output_provider;
};
struct Glyph { unsigned id; double x,y,advance; std::string logical; double scale_x=1,scale_y=1; };
struct GlyphRun { std::string font_path; double size; std::vector<Glyph> glyphs; };
struct Rule { double x,y,width,height; };
using PlacedDrawing = graphics::PlacedDrawing;
struct DisplayLine { std::string logical_text; std::vector<GlyphRun> runs; std::vector<Rule> rules; std::size_t semantic_id=0; std::string semantic_role="P"; std::vector<PlacedDrawing> drawings; bool has_math=false; };
struct DisplayPage { double width,height; std::vector<DisplayLine> lines; };
struct DisplayIR { std::vector<DisplayPage> pages; };
struct Result {
    std::string bytes;
    Document document;
    std::string error;
    std::size_t pages=0;
    firestone::diag::Diagnostics diagnostics;
    firestone::diag::SourceManager sources;
    std::vector<std::pair<std::string,std::string>> include_edges;
    explicit operator bool() const noexcept { return error.empty(); }
};
class Compiler {
public:
    using Transform=std::function<std::string(std::string_view)>;
    using Script=std::function<std::string(std::string_view)>;
    using Package=std::function<void(Compiler&)>;
    Compiler();
    void use_plain_tex(bool enable=true) noexcept { plain_tex_=enable; }
    // Kept for SDK source compatibility; selects the native Plain profile.
    void use_etex(bool enable=true) noexcept { use_plain_tex(enable); }
    void define_node(std::string name,std::string node,std::size_t arity);
    void register_environment(std::string name,std::string node);
    void enable_format_declarations() noexcept {format_declarations_=true;}
    void set_default_class(std::string name);
    // Structural macro names omit the backslash; stage 0 is command expansion.
    void define(std::string name, std::size_t arity, firestone::meta::Macro macro);
    void define_extension(std::string name,std::size_t arity,firestone::meta::Macro macro);
    void add_transform(Transform);
    void register_script(std::string command, Script);
    void register_document_script(std::string language, DocumentScript);
    void register_package(std::string name, Package);
    // Manifest registration binds trusted callbacks to exact identities;
    // pin selection and approval are distinct from registration.
    void register_manifest_package(std::string_view manifest, Package, bool approved=false);
    void approve_manifest_package(std::string name,std::string version,bool approved=true);
    void select_package_version(std::string name,std::string version);
    void register_class(std::string name, firestone::meta::MetaClass);
    firestone::meta::PPXPipeline& ppx() noexcept { return ppx_; }
    firestone::meta::SyntaxRewriter& rewriter() noexcept { return rewriter_; }
    firestone::front::Contract& contract() noexcept { return contract_; }
    Document parse(std::string_view source, std::string file = {});
    Result compile(std::string_view source,const Options& options={},std::string file={});
private:
    std::string prepare_source(std::string_view) const;
    Document parse_document(std::string_view, std::string, const Options&, std::string* dump = nullptr, Result* tracking = nullptr);
    void load_packages(const std::vector<std::string>&,std::set<std::string>&);
    void link_manifest_dependencies(Document&) const;
    firestone::meta::ExpansionManager macros_;
    firestone::meta::ASTExtensions extensions_;
    firestone::meta::PPXPipeline ppx_;
    firestone::meta::SyntaxRewriter rewriter_;
    firestone::front::Contract contract_;
    std::map<std::string,std::size_t> arities_, extension_arities_;
    std::map<std::string,Package> packages_;
    using PackageKey=std::pair<std::string,std::string>;
    struct ManifestPackage { std::string manifest; Package loader; bool approved=false; };
    std::map<PackageKey,ManifestPackage> manifest_packages_;
    std::map<std::string,std::string> selected_packages_;
    std::map<std::string,std::string> environments_;
    bool format_declarations_=false;
    bool plain_tex_=false;
    std::string default_class_="plain";
    std::map<std::string,firestone::meta::MetaClass> classes_;
    std::map<std::string,Script> scripts_;
    std::map<std::string,DocumentScript> document_scripts_;
    std::vector<Transform> transforms_;
};
DisplayIR layout(const Document&, const Options&);
// Decode a "drawing" leaf: width/height/depth tags in TeX scaled points
// and the compact drawing operations in the node's text.
graphics::Drawing drawing_from_node(const DocumentNode&);
std::string render(const Document&, const Options&, std::size_t* pages=nullptr);
std::string plain_text(const DocumentNode&);
std::string format_name(Format);
Format parse_format(std::string_view);
// Write in the destination directory and replace only after a successful write.
void write_atomic(const std::string& path,std::string_view bytes);
}

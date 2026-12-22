#ifndef DOMTEX_DOMSCRIPT_BINDINGS_H
#define DOMTEX_DOMSCRIPT_BINDINGS_H

#include <memory>
#include <string>

namespace domtex {

class Engine;

class DomscriptBindings {
public:
    explicit DomscriptBindings(Engine& engine);
    ~DomscriptBindings();

    DomscriptBindings(const DomscriptBindings&) = delete;
    DomscriptBindings& operator=(const DomscriptBindings&) = delete;

    bool initialize();
    bool load_standard_libraries();
    bool execute(const std::string& script);
    bool execute_script(const std::string& script,
                        const std::string& chunk_name = "<domtex>");
    bool execute_file(const std::string& path);
    bool execute_module(const std::string& module_name);
    bool execute_domscript_block(const std::string& script);
    bool run_script(const std::string& script);
    bool eval(const std::string& script,
              const std::string& chunk_name = "<domtex>");

    // Execute a script chunk and capture anything it wrote through the
    // `tex` module (tex.print / tex.write / tex.printf). Returns the
    // evaluation status; output_out holds the captured text (possibly
    // partial when evaluation failed).
    bool eval_with_output(const std::string& script,
                          const std::string& chunk_name,
                          std::string& output_out);
    bool call_function(const std::string& function_name,
                       const std::string& argument_table_source,
                       std::string& output_out,
                       const std::string& chunk_name = "<domtex-call>");

    // Expand embedded Domscript blocks in TeX/LaTeX source, LuaTeX-style:
    //   \begin{domil}...\end{domil}       execute and inject tex.* output
    //   \begin{domscript}...\end{domscript} execute for side effects, strip
    // The legacy domscript environment is only handled when
    // handle_legacy_domscript is true. Unclosed blocks are preserved
    // verbatim so downstream validation can reject them.
    std::string expand_script_blocks(const std::string& source,
                                     bool handle_legacy_domscript);

    bool register_tex_module();
    bool register_ezvizz_module();
    void load_domtex_libraries();
    void register_token_module();
    void register_node_module();
    void register_font_module();
    void register_pdf_module();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif // DOMTEX_DOMSCRIPT_BINDINGS_H

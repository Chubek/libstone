#include <shiba30/frontend_extensions.hpp>
#include <iostream>
#include <memory>

int main() {
    using namespace shiba30::frontend;
    ppx_registry ppx; // declared before native context, so it outlives it
    std::unique_ptr<sh_context, decltype(&sh_free)> ctx(sh_new(), sh_free);
    if (!ctx) return 1;
    sh_atx_spec unless{SH_STATEMENT, "unless",
        "Unless = 'unless' '(' '@expression' ')' '@statement';", "unless", 0, 0};
    if (!sh_atx_register(ctx.get(), &unless)) return 1;
    ppx.on_node("unless", [](ast_builder& b, sh_id, const shiba30::node& n) {
        auto negated = b.add("unary", "!", {n.children.at(2)});
        return b.make("if", "", {negated, n.children.at(4)});
    });
    register_ppx_envelope(ctx.get());
    ppx.on_extension("square", [](ast_builder& b, const ppx_invocation& call) {
        if (!call.payload) throw shiba30::error("square requires an expression");
        return b.make("binary", "*", {*call.payload, b.clone(*call.payload)});
    });
    ppx.install(ctx.get());
    if (!sh_set_semantic_analysis(ctx.get(), 1)) return 1;
    const std::string source = "int f(int x) { unless (x) return 0; return [%square(x)]; }";
    sh_options options{};
    options.no_preprocess = 1;
    options.target = "ast"; options.format = "json"; options.sink = "memory";
    if (!sh_compile(ctx.get(), source.data(), source.size(), "example.c", &options)) {
        std::cerr << sh_error(ctx.get()) << '\n';
        return 1;
    }
    std::cout << shiba30::translation(ctx.get()).output() << '\n';
}

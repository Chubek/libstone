#include <asdl/rewrite.hpp>
#include <extens1bl.h>

#include <array>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace rw = asdl::rewrite;
namespace {
unsigned checks = 0;
void expect(bool yes, std::string_view what) {
    ++checks;
    if (!yes) throw std::runtime_error(std::string(what));
}
template <typename F> void reject(F&& f, std::string_view reason) {
    bool rejected = false;
    try { f(); } catch (const std::exception&) { rejected = true; }
    expect(rejected, reason);
}

struct Case {
    ex1_language id;
    const char* name;
    const char* identity;
    const char* structural_edit;
    const char* malformed;
    const char* no_submit;
    const char* duplicate;
    const char* invalid_arg;
    const char* invalid_atom;
    const char* syntax_error;
    const char* after_submit_error;
    const char* isolated;
};

const std::array<Case, 3> languages = {{
    {
        EX1_CCAMR, "ccamr",
        "return extens1bl('asdl.submit', extens1bl('asdl.input'))",
        "local r=extens1bl('asdl.input'); local a=extens1bl('asdl.children',r); "
        "if not extens1bl('asdl.is_list',r) then error('list expected') end; "
        "local h=extens1bl('asdl.atom',a[1]); "
        "return extens1bl('asdl.submit',extens1bl('asdl.list',{extens1bl('asdl.make_atom',h),a[2],a[2]}))",
        "return extens1bl('asdl.submit','(bad')",
        "return 'no submission'",
        "extens1bl('asdl.submit','x'); return extens1bl('asdl.submit','y')",
        "return extens1bl('asdl.submit',123)",
        "return extens1bl('asdl.submit',extens1bl('asdl.make_atom','bad atom'))",
        "function !",
        "extens1bl('asdl.submit','replacement'); error('abort')",
        "if marker then error('session not isolated') end; marker=true; "
        "return extens1bl('asdl.submit',extens1bl('asdl.input'))"
    },
    {
        EX1_LAZULI, "lazuli",
        "extens1bl('asdl.submit', extens1bl('asdl.input'))",
        "r=extens1bl('asdl.input'); a=extens1bl('asdl.children',r); "
        "h=extens1bl('asdl.atom',a[0]); "
        "extens1bl('asdl.submit',extens1bl('asdl.list',[extens1bl('asdl.make_atom',h),a[1],a[1]]))",
        "extens1bl('asdl.submit','(bad')",
        "'no submission'",
        "extens1bl('asdl.submit','x'); extens1bl('asdl.submit','y')",
        "extens1bl('asdl.submit',123)",
        "extens1bl('asdl.submit',extens1bl('asdl.make_atom','bad atom'))",
        "def !",
        "extens1bl('asdl.submit','replacement'); raise 'abort'",
        "if $marker then raise 'session not isolated' end; $marker=true; "
        "extens1bl('asdl.submit',extens1bl('asdl.input'))"
    },
    {
        EX1_XTL, "xtl",
        "extens1bl asdl.submit [extens1bl asdl.input]",
        "set r [extens1bl asdl.input]; set a [extens1bl asdl.children $r]; "
        "if {![extens1bl asdl.is_list $r]} {error {list expected}}; "
        "set h [extens1bl asdl.atom [lindex $a 0]]; "
        "extens1bl asdl.submit [extens1bl asdl.list [list [extens1bl asdl.make_atom $h] [lindex $a 1] [lindex $a 1]]]",
        "extens1bl asdl.submit {(bad}",
        "set x {no submission}",
        "extens1bl asdl.submit x; extens1bl asdl.submit y",
        // Tcl has string semantics, so an invalid argument count is a real type/arity failure.
        "extens1bl asdl.submit x y",
        "extens1bl asdl.submit [extens1bl asdl.make_atom {bad atom}]",
        "set x {",
        "extens1bl asdl.submit replacement; error abort",
        "if {[info exists marker]} {error {session not isolated}}; set marker 1; "
        "extens1bl asdl.submit [extens1bl asdl.input]"
    }
}};
} // namespace

int main() try {
    const auto root = rw::parse("(Add (Num 2) (Num 3))");
    const auto wanted = rw::parse("(Add (Num 2) (Num 2))");
    unsigned actual = 0;
    for (const auto& c : languages) {
        if (!ex1_available(c.id)) {
            reject([&]{(void)rw::script(root,c.name,c.identity);}, "disabled interpreter fails closed");
            continue;
        }
        ++actual;
        std::cout << "testing " << c.name << std::endl;
        expect(rw::script(root,c.name,c.identity)==root, "identity rewrite");
        expect(rw::script(root,c.name,c.structural_edit)==wanted, "structural edit");
        expect(rw::script(root,c.name,c.isolated)==root, "isolated first session");
        expect(rw::script(root,c.name,c.isolated)==root, "isolated second session");
        reject([&]{(void)rw::script(root,c.name,c.malformed);}, "malformed output");
        reject([&]{(void)rw::script(root,c.name,c.no_submit);}, "missing submission");
        reject([&]{(void)rw::script(root,c.name,c.duplicate);}, "duplicate submission");
        reject([&]{(void)rw::script(root,c.name,c.invalid_arg);}, "invalid argument");
        reject([&]{(void)rw::script(root,c.name,c.invalid_atom);}, "invalid atom");
        reject([&]{(void)rw::script(root,c.name,c.syntax_error);}, "script syntax failure");
        reject([&]{(void)rw::script(root,c.name,c.after_submit_error);}, "post-submission script failure");
        rw::Limits limited;
        limited.steps = 1;
        reject([&]{(void)rw::script(root,c.name,c.identity,limited);}, "callback budget");
        expect(rw::print(root)=="(Add (Num 2) (Num 3))","root unchanged after rejected proposals");
        if (c.id == EX1_CCAMR) {
            expect(rw::script(root,"Lua",c.identity)==root,"Lua selects CCAMR");
            reject([&]{(void)rw::script(root,c.name,
                "extens1bl('asdl.submit','valid'); "
                "pcall(function() extens1bl('asdl.make_atom','bad atom') end); return true");}, "caught native failure remains fatal");
        }
        if (c.id == EX1_LAZULI) {
            expect(rw::script(root,"Ruby",c.identity)==root,"Ruby selects Lazuli");
        }
        if (c.id == EX1_XTL) {
            expect(rw::script(root,"Tcl",c.identity)==root,"Tcl selects Xtl");
            reject([&]{(void)rw::script(root,c.name,
                "extens1bl asdl.submit valid; catch {extens1bl asdl.make_atom {bad atom}}; set result ok");},
                "caught native failure remains fatal");
        }
    }
    reject([&]{(void)rw::script(root,"python","something");}, "unknown interpreter");
    if (actual == 0) { std::cout << "No Extens1bl interpreters enabled\n"; return 77; }
    std::cout << checks << " checks across " << actual << " real interpreters\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "script rewrite test: " << e.what() << '\n';
    return 1;
}

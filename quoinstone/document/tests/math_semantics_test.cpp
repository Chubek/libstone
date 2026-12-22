#include <quoinstone/math.hpp>
#include <iostream>
#include <stdexcept>

using quoinstone::document::DocumentNode;
namespace d = quoinstone::document;
namespace m = quoinstone::postscript::math;

// Keep this test independent of the document renderer.
namespace quoinstone::document {
std::string plain_text(const DocumentNode& n) {
    std::string result=n.text;
    for(const auto& child:n.children)result+=plain_text(child);
    return result;
}
}
static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
template<class F> static void rejects(F f,const char* message){
    try {f();} catch(const std::runtime_error&) {return;}
    throw std::runtime_error(message);
}
static DocumentNode text(std::string s){return {"text",std::move(s)};}
static DocumentNode formula(std::vector<DocumentNode> c){return {"math","",std::move(c)};}
int main(){
    try {
        auto f=d::math_formula(formula({text("12"),{"sup","",{text("2")}},text("+"),{"frac","",{text("a"),text("b")}}}));
        check(f.root.children.size()==4,"digit atoms or fraction");
        check(f.root.children[0].text=="1"&&f.root.children[1].kind==m::Kind::sup,"script must attach to last digit");
        check(f.root.children[3].kind==m::Kind::fraction,"fraction kind");
        auto round=m::decode_comments(m::encode_comments({f}));
        check(m::mathml(round.at(0))==m::mathml(f),"QuoinPS roundtrip");
        auto fence=[](const char* kind,const char* value){return DocumentNode{kind,"",{text(value)}};};
        auto nested=d::math_formula(formula({fence("left-fence","("),text("a"),{"over"},fence("left-fence","["),text("b"),{"atop"},text("c"),fence("right-fence","]"),fence("right-fence",")")}));
        check(nested.root.children[0].kind==m::Kind::fenced,"fence");
        check(nested.root.children[0].children[1].kind==m::Kind::fraction,"fenced fraction");
        rejects([&]{d::math_formula(formula({text("a"),{"over"},text("b"),{"atop"},text("c")}));},"ambiguous fraction accepted");
        rejects([&]{d::math_formula(formula({text("x"),{"sup","",{text("2")}},{"sup","",{text("3")}}}));},"duplicate script accepted");
        rejects([&]{d::math_formula(formula({fence("left-fence","invalid"),fence("right-fence",")")}));},"invalid delimiter accepted");
        rejects([&]{d::math_formula(formula({{"frac","",{text("x")}}}));},"fraction arity accepted");
        rejects([&]{d::math_formula(formula({formula({text("x")})}));},"nested formula accepted");
        rejects([&]{d::math_formula(formula({text(std::string("\xc0\x80",2))}));},"invalid UTF-8 accepted");
        DocumentNode bad{"sup","",{text("2")},{"example.tex",12,13}};
        try {d::math_formula(formula({bad}));throw std::runtime_error("missing script accepted");}
        catch(const std::runtime_error& e){check(std::string(e.what()).find("example.tex:12-13")!=std::string::npos,"missing error location");}
        DocumentNode doc{"document","",{formula({text("x")}),{"displaymath","",{text("y")}}}};
        auto all=d::math_formulas(doc);
        check(all.size()==2&&!all[0].display&&all[1].display,"formula order or display");
        std::cout<<"document math semantics passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}

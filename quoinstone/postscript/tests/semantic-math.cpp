#include <postscript/math.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace quoinstone::postscript::math;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class F> static void rejects(F f) {
    try { f(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("expected rejection");
}

static void check_annotations() {
    const Node x{Kind::identifier, "x", {}};
    const Node equals{Kind::oper, "=", {}};
    const Node plus{Kind::oper, "+", {}};
    const Node note{Kind::text, "wide", {}};
    const Formula over{{Kind::annotation, "overset", {{Kind::row, "", {equals}}, note}}, false};
    const Formula under{{Kind::annotation, "underset", {plus, note}}, false};
    const Formula relation{{Kind::annotation, "stackrel", {x, note}}, true};

    check(atom_class(over.root)==AtomClass::rel, "overset retains a grouped relation");
    check(atom_class(under.root)==AtomClass::bin, "underset retains a binary operator");
    check(atom_class(relation.root)==AtomClass::rel, "stackrel forces relation spacing");
    check(atom_class({Kind::annotation, "overset", {{Kind::large_operator, "∑", {}}, note}})==AtomClass::ord,
          "annotations only inherit binary or relation spacing");
    check(mathml(over).find("<mover accent=\"false\">")!=std::string::npos, "non-accent over markup");
    check(mathml(under).find("<munder accentunder=\"false\">")!=std::string::npos, "non-accent under markup");
    check(linear(relation.root)=="stackrel(wide,x)", "annotation linear reading order");

    auto encoded=encode_comments({over,under,relation});
    check(encoded.starts_with("%%QuoinMath: 3"), "annotations use v3");
    check(encode_comments(decode_comments(encoded))==encoded, "annotation metadata roundtrip");
    encoded[13]='2';
    rejects([&]{(void)decode_comments(encoded);});
    rejects([&]{validate({Kind::annotation, "unknown", {x,note}});});
    rejects([&]{validate({Kind::annotation, "overset", {x}});});

    const Measure measure=[](std::string_view text,double size,bool){
        return Metrics{text.size()*size,.7*size,.2*size};
    };
    auto upper=typeset(over,10,measure),lower=typeset(under,10,measure);
    for(const auto* box:{&upper,&lower}){
        check(box->text.size()==2, "annotation mark count");
        check(box->text[0].y==0&&box->text[1].size==7, "base baseline and annotation style");
        check(std::abs(box->text[0].x+5-14)<1e-9&&box->text[1].x==0&&box->metrics.width==28,
              "wider annotation centered on its base");
    }
    check(upper.text[1].y-1.4>7, "upper annotation clears the base");
    check(lower.text[1].y+4.9<-2, "lower annotation clears the base");
    check(typeset(relation,10,measure).text[1].y>0, "display stackrel uses an upper annotation");

    auto spaced=typeset(Node{Kind::row, "", {x,over.root,x}},10,measure);
    check(std::abs(spaced.text.back().x-(10+28+2*5.*10/18))<1e-9,
          "annotated relation gets thick spacing on both sides");
    const Node choice{Kind::choice, "", {x,x,plus,equals}};
    const Formula nested{{Kind::style, "script", {{Kind::annotation, "overset", {x,choice}}}}, false};
    check(typeset(nested,10,measure).text[1].size==5&&linear(nested)=="overset(=,x)",
          "annotation in script style selects the scriptscript branch");
}

int main() {
    try {
        check_annotations();
        const Node x{Kind::identifier, "x", {}};
        const Node two{Kind::number, "2", {}};
        const Node plus{Kind::oper, "+", {}};
        const Node empty{Kind::row, "", {}};
        const Node text{Kind::text, "a&<>\r\n\tπ", {}};
        const std::vector<Formula> formulas{
            {{Kind::row, "", {x, plus, text}}, false},
            {{Kind::fraction, "", {x, two}}, true},
            {{Kind::stack, "", {x, two}}, false},
            {{Kind::radical, "", {x}}, false},
            {{Kind::root, "", {x, two}}, false},
            {{Kind::sub, "", {x, two}}, false},
            {{Kind::sup, "", {x, two}}, false},
            {{Kind::subsup, "", {x, two, x}}, false},
            {{Kind::fenced, "", {{Kind::oper, "(", {}}, x, empty}}, false}
        };
        auto encoded = encode_comments(formulas);
        auto decoded = decode_comments("%!PS-Adobe-3.0\r\n" + encoded + "showpage\n");
        check(decoded.size() == formulas.size(), "formula count");
        check(mathml_document(formulas) == mathml_document(decoded), "direct/interchange mismatch");
        check(encode_comments(decoded) == encoded, "metadata roundtrip");
        auto markup = mathml(formulas[0]);
        check(markup.find("a&amp;&lt;&gt;&#13;\n\tπ") != std::string::npos, "XML escaping");
        check(mathml(formulas[1]).find("display=\"block\"") != std::string::npos, "display flag");
        check(mathml(formulas[2]).find("linethickness=\"0\"") != std::string::npos, "stack markup");
        check(mathml(formulas.back()).find("fence=\"true\"") != std::string::npos, "fence markup");

        Formula rich{{Kind::style,"display",{{Kind::subsup,"",{{Kind::limits,"limits",{{Kind::large_operator,"∑",{}}}},two,x}}}},false};
        auto wire=encode_comments({rich});
        check(wire.starts_with("%%QuoinMath: 2"),"new nodes use v2");
        check(mathml(decode_comments(wire).front())==mathml(rich),"v2 roundtrip");
        check(mathml(rich).find("<munderover>")!=std::string::npos,"limits markup");
        auto forged=wire;forged[13]='1'; // version 1 cannot carry new discriminants
        rejects([&]{(void)decode_comments(forged);});
        rejects([&]{validate({Kind::style,"invalid",{x}});});
        rejects([&]{validate({Kind::limits,"limits",{x}});});
        rejects([&]{validate({Kind::space,"nan",{}});});
        check(fraction_style({Style::display,false},true).cramped,"denominator cramped");
        check(script_style({Style::text,false},false).level==Style::script,"script transition");
        for (const std::string& bad : {std::string("\xEF\xBF\xBE"), std::string("\xEF\xBF\xBF"),
                                       std::string("\xC0\x80"), std::string("\xED\xA0\x80"),
                                       std::string("\x01", 1)}) {
            Formula f{{Kind::text, bad, {}}, false};
            rejects([&] { (void)mathml(f); });
            rejects([&] { (void)encode_comments({f}); });
        }
        // A syntactically valid version 1 record carrying U+FFFE must also fail.
        rejects([] { (void)decode_comments("%%QuoinMath: 1\n%%QuoinMathData: 000400000003EFBFBE00000000\n%%QuoinMathEnd\n"); });
        rejects([] { (void)decode_comments("%%QuoinMath: 2\n"); });
        rejects([] { (void)decode_comments("%%QuoinMath: 1\n%%QuoinMathData: 0\n%%QuoinMathEnd\n"); });
        rejects([] { (void)decode_comments("%%QuoinMath: 1\n%%QuoinMathData: 00\n"); });
        rejects([] { (void)decode_comments("%%QuoinMathEnd\n"); });
        rejects([] { (void)mathml({{Kind::fraction, "", {}}, false}); });
        rejects([] { (void)mathml_document({}); });
        // A mutated stream must either be rejected or round-trip into a valid
        // canonical typed tree. Never interpret the surrounding PostScript.
        unsigned rng=0x42421337;
        auto next=[&]{rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;};
        auto corpus=encode_comments({rich});
        for(unsigned i=0;i<2048;++i){
            auto altered=corpus;
            altered[next()%altered.size()]=char(next()%128);
            std::vector<Formula> decoded;
            try{decoded=decode_comments(altered);}catch(const std::runtime_error&){continue;}
            if(!decoded.empty()){
                auto canonical=encode_comments(decoded);
                check(encode_comments(decode_comments(canonical))==canonical,"mutated record canonical replay");
            }
        }
        std::cout << "semantic math tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::postscript::math {
// Semantic math is independent of the TeX parser and the PostScript VM.
enum class Kind { row, identifier, number, oper, text, fraction, stack, radical, sub, sup, subsup, root, fenced };
struct Node { Kind kind=Kind::row; std::string text; std::vector<Node> children; };
struct Formula { Node root; bool display=false; };
struct Metrics { double width=0, ascent=0, descent=0; };
struct TextMark { std::string text; double x=0,y=0,size=0; bool italic=false; };
struct RuleMark { double x=0,y=0,width=0,height=0; };
struct Box { Metrics metrics; std::vector<TextMark> text; std::vector<RuleMark> rules; };
using Measure=std::function<Metrics(std::string_view,double,bool)>;
void validate(const Node&);
Box typeset(const Node&,double size,const Measure&);
std::string mathml(const Formula&);
std::string mathml_document(const std::vector<Formula>&);
std::string linear(const Node&);
// Versioned semantic DSC comments. No PostScript execution is needed to extract.
std::string encode_comments(const std::vector<Formula>&);
std::vector<Formula> decode_comments(std::string_view postscript);
}

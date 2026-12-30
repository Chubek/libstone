#include "lazuli/frontend.hpp"
#include "lazuli/bytecode.hpp"
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using lazuli::Kind;
using lazuli::Node;
using lazuli::TokenKind;
namespace {
std::size_t checks=0;
void check(bool condition,std::string_view message){
    ++checks;if(!condition)throw std::runtime_error(std::string(message));
}
Node single(std::string_view source){
    auto tree=lazuli::parse(source);
    check(tree.kind==Kind::Program&&tree.children.size()==1,"single AST expression");
    return std::move(tree.children.front());
}
void spans(const Node& n,std::size_t size){
    if(!n.span.valid(size))throw std::runtime_error("invalid AST byte span");
    for(auto& child:n.children)spans(child,size);
}
void valid(std::string_view source){
    auto tree=lazuli::parse(source);
    spans(tree,source.size());
    ++checks;
}
void rejected(std::string_view source,bool incomplete){
    try{(void)lazuli::parse(source);}
    catch(const lazuli::ParseError& e){
        check(e.incomplete==incomplete,"incorrect diagnostic completeness");
        check(e.span.valid(source.size()),"invalid diagnostic byte span");
        return;
    }
    throw std::runtime_error("source accepted unexpectedly: "+std::string(source));
}
}
int main(int argc,char** argv){
    try{
        // Optional entry point for differential syntax checking without
        // depending on a Ruby runtime from ordinary C++ unit tests.
        if(argc==2&&std::string_view(argv[1])=="--syntax"){
            std::string source((std::istreambuf_iterator<char>(std::cin)),{});
            (void)lazuli::parse(source);return 0;
        }
        auto n=single("1 + 2 * 3 ** 4");
        check(n.kind==Kind::Binary&&n.text=="+"&&n.children[1].text=="*"&&n.children[1].children[1].text=="**","arithmetic precedence");
        n=single("-2**2");
        check(n.kind==Kind::Unary&&n.children[0].kind==Kind::Binary&&n.children[0].text=="**","exponent before unary minus");
        n=single("2**3**2");
        check(n.text=="**"&&n.children[1].text=="**","exponent right associativity");
        n=single("a = b = 3");
        check(n.kind==Kind::Assign&&n.children[1].kind==Kind::Assign,"assignment right associativity");
        n=single("true or false and false");
        check(n.kind==Kind::Logical&&n.text=="and"&&n.children[0].text=="or","and/or share precedence");
        n=single("x = true ? :yes : :no");
        check(n.children[1].kind==Kind::If&&n.children[1].children[1].kind==Kind::Symbol,"ternary before assignment");
        n=single("p(1..)");
        check(n.children[1].kind==Kind::Range&&n.children[1].children[1].kind==Kind::Nil,"endless range");
        n=single("p(..3)");
        check(n.children[1].kind==Kind::Range&&n.children[1].children[0].kind==Kind::Nil,"beginless range");
        n=single("p(...\n3)");
        check(n.children[1].kind==Kind::Range&&n.children[1].text=="..."&&
              n.children[1].children[0].kind==Kind::Nil&&n.children[1].children[1].text=="3",
              "beginless exclusive range with an endpoint is a positional argument");
        n=single("p 1, ...3");
        check(n.children[2].kind==Kind::Range&&n.children[2].text=="...","beginless range after a command argument");

        auto tree=lazuli::parse("p a; a=1; p a");
        check(tree.children[0].children[1].names==std::vector<std::string>{"unbound"},"identifier before declaration is implicit send");
        check(tree.children[1].children[0].names.empty()&&tree.children[2].children[1].names.empty(),"assignment introduces local");
        tree=lazuli::parse("a /2","(repl)",{"a"});
        check(tree.children[0].kind==Kind::Binary&&tree.children[0].children[0].names.empty(),"REPL local lexical state");
        tree=lazuli::parse("p=3; p 4; p -1; p { 4 }");
        check(tree.children[1].kind==Kind::Call&&tree.children[2].kind==Kind::Binary&&tree.children[3].kind==Kind::Call,"known local versus explicit command");
        tree=lazuli::parse("a = 10; p a /2; p /foo/i");
        check(tree.children[1].children[1].kind==Kind::Binary&&tree.children[1].children[1].text=="/","local division disambiguation");
        auto regex=tree.children[2].children[1];
        check(regex.kind==Kind::Regex&&regex.text=="foo"&&regex.names==std::vector<std::string>{"i"},"command regexp with flags");
        n=single("Rational(1,2)");
        check(n.kind==Kind::Call&&n.text=="Rational"&&n.children[0].kind==Kind::Implicit,"uppercase conversion method call");
        check(single("Rational").kind==Kind::Constant,"bare constant distinct from uppercase call");
        n=single("outer inner 1 do |x| x end");
        check(n.kind==Kind::Call&&n.children.back().kind==Kind::BlockLiteral&&n.children[1].kind==Kind::Call,"do block binds outer command");
        n=single("outer inner { |x| x }");
        check(n.kind==Kind::Call&&n.children[1].kind==Kind::Call&&n.children[1].children.back().kind==Kind::BlockLiteral,"brace block binds nearest command");
        n=single("[1].map(&:to_s)");
        check(n.children.back().kind==Kind::Splat&&n.children.back().text=="&","block argument transport");
        n=single("nil&.unknown(1) { 2 }&.to_s");
        check(n.kind==Kind::SafeCall&&n.children[0].kind==Kind::SafeCall&&
              n.children[0].children.back().kind==Kind::BlockLiteral,"safe chained send with arguments and a block");
        n=single("nil\n# continued send\n&./(2)");
        check(n.kind==Kind::SafeCall&&n.text=="/","safe operator send across a comment line");
        n=single("nil&.unknown 1,\n 2");
        check(n.kind==Kind::SafeCall&&n.children.size()==3,"safe command arguments continue after comma");
        tree=lazuli::parse("send = 1; nil&.send /abc/; nil&.send %q[a]; nil&.send ?b; nil&.send :x");
        check(tree.children.size()==5&&tree.children[1].children[1].kind==Kind::Regex&&
              tree.children[2].children[1].kind==Kind::String&&tree.children[3].children[1].kind==Kind::String&&
              tree.children[4].children[1].kind==Kind::Symbol,"selector is a send even when a local shares its name");
        n=single("nil&.return(1)");
        check(n.kind==Kind::SafeCall&&n.text=="return","keyword spelling can be a selector");
        n=single("nil&.value &&= 42");
        check(n.kind==Kind::Assign&&n.children[0].kind==Kind::SafeCall,"safe attribute assignment target");
        auto code=lazuli::compile(n);
        auto& branch=code.functions[code.entry].code.at(2);
        check(branch.op==lazuli::Op::JumpNil&&
              code.functions[code.entry].code.at(branch.arg).op==lazuli::Op::Ret,
              "safe assignment branches past getter and setter");
        branch.arg=code.functions[code.entry].code.size();
        bool bad_target=false;
        try{lazuli::verify(code);}
        catch(const lazuli::BytecodeError&){bad_target=true;}
        check(bad_target,"verifier rejects out-of-range nil branch");
        n=single("def f(a,b=2,*rest,c,&block); [a,b,*rest,c]; end");
        check(n.kind==Kind::Def&&n.names==std::vector<std::string>({"a","b","*rest","c","&block"}),"method parameter ordering and kinds");
        check(n.children.size()==2&&n.children[0].kind==Kind::Assign&&n.children[0].children[0].text=="b","default parameter AST");
        n=single("def f(x=1) = x*2");
        check(n.children.size()==2&&n.children.back().kind==Kind::Block,"endless method body");
        n=single("->(x=3,*rest) { [x,*rest] }");
        check(n.kind==Kind::Lambda&&n.children.front().kind==Kind::Assign&&n.names.back()=="*rest","lambda defaults");
        n=single("class A < B\n def self.hello(name)\n \"hello #{name.upcase}!\"\n end\nend");
        check(n.kind==Kind::Class&&n.children[0].text=="B"&&n.children[1].children[0].text=="self.hello","class and singleton method AST");
        n=single("begin\n raise 'bad'\nrescue RuntimeError => e\n e\nensure\n puts 'done'\nend");
        check(n.kind==Kind::Begin&&n.children.size()==3&&n.children[1].kind==Kind::Rescue&&n.children[1].names[0]=="e"&&n.children[2].kind==Kind::Ensure,"rescue/ensure shape");
        n=single("begin; 1; rescue; 2; else; 3; ensure; 4; end");
        check(n.children.size()==4&&n.children[2].kind==Kind::Block&&n.children[3].kind==Kind::Ensure,"rescue else body");
        n=single("{**h, x:1}");
        check(n.kind==Kind::Hash&&n.children[0].kind==Kind::Splat&&n.children[0].text=="**","hash splat shape");
        n=single("case\nwhen true then 4\nelse\n 6\nend");
        check(n.kind==Kind::Case&&n.text=="subjectless"&&n.children[1].kind==Kind::When,"subjectless case metadata");
        n=single("x += 1 unless false");
        check(n.kind==Kind::If&&n.children[0].kind==Kind::Unary&&n.children[1].kind==Kind::Assign,"modifier unless wraps assignment");
        n=single("{foo:1, :bar=>2, \"x\"=>3}");
        check(n.kind==Kind::Hash&&n.children.size()==3&&n.children[0].children[0].kind==Kind::Symbol,"hash labels and rockets");
        n=single("[0xFF, 0b110, 0o10, 0d12, 12_345, 1.25e-2]");
        check(n.children[0].text=="255"&&n.children[1].text=="6"&&n.children[2].text=="8"&&n.children[3].text=="12"&&n.children[4].text=="12345"&&n.children[5].kind==Kind::Float,"numeric literals");
        n=single("\"x\\n\\x41\\u03bb\\u{1f600}\"");
        check(n.kind==Kind::String&&n.text=="x\nA\xce\xbb\xf0\x9f\x98\x80","double quote Unicode escapes");
        n=single("'\\n'");check(n.text=="\\n","single quote literal escape");
        n=single("\"ab\" \"cd\"");check(n.text=="abcd","adjacent string concatenation");
        n=single("\"hello #{1+2} world\"");
        check(n.kind==Kind::Interpolated&&n.children.size()==3&&n.children[1].kind==Kind::Binary,"interpolation is parsed expression");
        n=single("%q(\\(x\\))");check(n.text=="(x)","paired percent delimiters");
        n=single("%w[\\] \\[ foo\\ bar]");
        check(n.kind==Kind::Array&&n.children[0].text=="]"&&n.children[1].text=="["&&n.children[2].text=="foo bar","word literal escapes");
        n=single("p :+");check(n.children[1].kind==Kind::Symbol&&n.children[1].text=="+","operator symbol");
        n=single("p ?a");check(n.children[1].kind==Kind::String&&n.children[1].text=="a","character literal");
        n=single("x = <<~TEXT\n\tfoo\n  bar\nTEXT");
        check(n.children[1].text=="\tfoo\nbar\n","squiggly heredoc respects tab stops");
        n=single("x = <<'TEXT'\n\\\\n\nTEXT");
        check(n.children[1].text=="\\\\n\n","quoted heredoc preserves backslash");
        n=single("[\"end\",\"if\",\"+\",\")\",\";\"]");
        check(n.children.size()==5&&n.children[0].kind==Kind::String&&n.children[2].text=="+","literal text cannot act as syntax");
        auto tokens=lazuli::lex("# hi\nfoo\n=begin\ncomment\n=end\n");
        check(tokens.front().kind==TokenKind::Comment&&tokens[2].kind==TokenKind::Identifier&&tokens.back().kind==TokenKind::End,"comments and End token");
        check(lazuli::parse("1\n__END__\nignored invalid # {").children.size()==1,"__END__ separates executable source");

        // Representative language syntax categories mirrored in RubySpec's
        // language/{precedence,send,block,def,heredoc,string,symbol,hash,
        // regexp,case,ensure}_spec.rb, with original small regression fixtures.
        constexpr std::string_view examples[]={
            "", "#!/usr/bin/env ruby\n# comment\n", "nil", "true && !false",
            "x=0; while x<10 do; x+=1; next if x==2; break if x>5; end",
            "if x then 1 elsif y then 2 else 3 end", "unless false\n 1\nend",
            "module Foo\n class Bar\n def value; 2; end\n end\nend\nFoo::Bar.new.value",
            "def foo=(x); x; end","def +@; self; end","def f(a=2); super(a); end",
            "foo(1,\n2,\n3)", "arr=[7]; p arr [0]", "foo.(4)",
            "foo(a:1,b:2)","[1,2,3].map do |x|\n x*2\nend",
            "x = <<~TEXT\n  hello\n  world\nTEXT\nputs x",
            "puts <<DOC\nhello\nDOC", "\"#{ {foo:1}[:foo] }\"",
            "x = %i(foo bar)","[1,*[2,3]]","x = 0xff; x >>= 2",
            "def f(&b); b.call(1); end","p [\"a\",\"b\"]"
        };
        for(auto source:examples)valid(source);
        for(auto source:{"if true\n1","def f(x)\n","[1,2","\"unterminated","x=<<~END\nfoo\n","foo("})rejected(source,true);
        for(auto source:{"x&. {}","x&.foo() = 1","(x&.foo) = 1","x&.foo? = 1","x&.[] = 1","x\n\n&.foo",
             "foo(&b) { 1 }","yield(&b)","foo(...)","foo(...\n)","foo(..., 2)","def f(x:);end","1 + )","123__4","0xg","\0x"}) {
            if(*source)rejected(source,false);
        }
        rejected(std::string_view("\0x",2),false);
        rejected(std::string(400,'(')+"1"+std::string(400,')'),false);

        // Deterministic short malformed-input smoke fuzz: reject with the
        // parser's typed error or return a fully range-valid AST.
        std::uint32_t rng=0x9e3779b9u;
        constexpr std::string_view alphabet="x123(){}[]#;,:=+*/'\" \n@?!";
        for(unsigned trial=0;trial<3000;++trial){
            rng=rng*1664525u+1013904223u;
            std::string s;for(auto len=rng%24;len;--len){
                rng=rng*1664525u+1013904223u;s+=alphabet[rng%alphabet.size()];
            }
            try{auto parsed=lazuli::parse(s);spans(parsed,s.size());}
            catch(const lazuli::ParseError& e){check(e.span.valid(s.size()),"fuzz error span");}
        }
        std::cout<<"Lazuli frontend passed "<<checks<<" checks (3000 malformed-input smoke cases).\n";
        return 0;
    }catch(const lazuli::ParseError& e){
        std::cerr<<"parse error @"<<e.span.begin<<": "<<e.what()<<"\n";return 1;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

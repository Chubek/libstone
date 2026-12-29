#pragma once
#include "../Language.hpp"

namespace henpeck::plugins {
// TeX strings are rendered from checked term objects, never copied from
// user-supplied source code or tactic-produced arbitrary document fragments.
inline std::string proof_text(const p::Term& t){
    switch(t.op()){
    case p::Op::Free: return "?"+t.symbol()+":"+p::print(t.type());
    case p::Op::Constant:return t.symbol()+":"+p::print(t.type());
    case p::Op::Bound:return "#"+std::to_string(t.index());
    case p::Op::Number:return t.symbol()+":"+p::print(t.type());
    case p::Op::True:return "true";case p::Op::False:return "false";
    case p::Op::Lambda:case p::Op::Forall:case p::Op::Exists:
        return std::string("(")+(t.op()==p::Op::Lambda?"lambda ":t.op()==p::Op::Forall?"forall ":"exists ")+p::print(t.binder_type())+". "+proof_text(t.args()[0])+")";
    default:
        std::string op=t.op()==p::Op::And?"and":t.op()==p::Op::Or?"or":p::operator_text(t.op());
        if(t.args().size()==1)return "("+op+" "+proof_text(t.args()[0])+")";
        return "("+proof_text(t.args()[0])+" "+op+" "+proof_text(t.args()[1])+")";
    }
}
inline std::string proof_text(const p::Judgment& j){
    std::string s;
    for(const auto& a:j.assumptions){if(!s.empty())s+=", ";s+=proof_text(a);}
    return s+" |- "+proof_text(j.conclusion);
}
inline std::string tex_safe(std::string_view s){
    // Escaping also covers name characters allowed by the theorem checker.
    // Backslashes, circumflex and tildes cannot arise in proof_text() or
    // valid identifiers; fallback prints a visible escape name for safety.
    std::string o;
    for(unsigned char c:s){
        switch(c){
        case '#':case '$':case '%':case '&':case '_':case '{':case '}':o+='\\';o+=char(c);break;
        case '\\':o+="[backslash]";break;
        case '^':o+="[caret]";break;
        case '~':o+="[tilde]";break;
        default:if(c>=32&&c<127)o+=char(c);else throw p::Error("invalid proof document byte");
        }
    }
    return o;
}
class QuoinTeX {
    const p::Theory& theory_;
    p::Limits limits_;
public:
    explicit QuoinTeX(const p::Theory& theory,p::Limits limits={}):theory_(theory),limits_(limits){}
    Files generate(const std::vector<Law>& laws,p::Policy policy={}) const {
        std::string header="\\henpeckheading{Checked Henpeck proofs}\n";
        std::string portable="\\documentclass{article}\n\\begin{document}\n\\section{Checked Henpeck proofs}\n";
        Files files{{"theory.fst",p::serialize_theory(theory_,limits_)}};
        std::set<std::string> seen;
        std::string index="{\"version\":1,\"display_only\":true,"+
            replay_metadata(theory_,policy,limits_.bytes)+",\"laws\":[";
        bool first=true;
        std::size_t total=files.at("theory.fst").size();
        p::bounded(laws.size()<=limits_.nodes,"proof count limit");
        for(const auto& law:laws){
            p::require(proof_name(law.name)&&seen.insert(law.name).second,"invalid or duplicate theorem name");
            p::require(law.goal==law.proof.claim,"certificate proves different judgment");
            auto checked=p::Kernel().check(theory_,law.proof,policy,limits_);
            if(!checked)throw p::Error(checked.diagnostic.message,checked.diagnostic.status);
            const auto& theorem=*checked.theorem;
            auto bytes=p::serialize(law.proof,limits_);
            p::bounded(total<=limits_.bytes&&bytes.size()<=limits_.bytes-total,"proof artifact limit");
            total+=bytes.size();
            files.emplace(law.name+".fsp",std::move(bytes));
            auto append=[&](std::string h,std::string ptext){
                p::bounded(header.size()<=limits_.bytes&&h.size()<=limits_.bytes-header.size(),"document limit");
                p::bounded(portable.size()<=limits_.bytes&&ptext.size()<=limits_.bytes-portable.size(),"document limit");
                header+=h;portable+=ptext;
            };
            auto claim=tex_safe(proof_text(theorem.judgment()));
            std::string status=p::status_name(theorem.status());
            append("\\henpecktheorem{"+tex_safe(law.name)+" ("+tex_safe(status)+")}\n\\henpeckclaim{"+claim+"}\\par\n",
                   "\\subsection{"+tex_safe(law.name)+" ("+tex_safe(status)+")}\\label{hp:"+std::to_string(seen.size())+"}\n\\texttt{"+claim+"}\\par\n");
            std::string ax="Axiom dependencies:";
            if(theorem.dependencies().empty())ax+=" none";
            else for(const auto& a:theorem.dependencies())ax+=" "+a;
            append(tex_safe(ax)+"\\par\n\\henpeckproof{\n",tex_safe(ax)+"\\par\n\\begin{quote}\n");
            for(std::size_t i=0;i<law.proof.nodes.size();++i){
                const auto& n=law.proof.nodes[i];
                auto step="Step "+law.name+"."+std::to_string(i+1)+": "+p::rule_name(n.rule);
                if(!n.premises.empty()){
                    step+=" from";
                    for(auto id:n.premises)step+=" "+law.name+"."+std::to_string(id+1);
                }
                if(!n.name.empty())step+=" ["+n.name+"]";
                for(const auto& t:n.terms)step+="; "+proof_text(t);
                if(!n.clauses.empty())step+="; "+std::to_string(n.clauses.size())+" certificate clauses";
                if(!n.weights.empty())step+="; "+std::to_string(n.weights.size())+" certificate weights";
                auto escaped=tex_safe(step);
                append("\\henpeckstep{"+escaped+"}\\par\n","\\texttt{"+escaped+"}\\par\n");
            }
            auto root="Conclusion at step "+law.name+"."+std::to_string(law.proof.root+1)+".";
            append(tex_safe(root)+"\n}\n",tex_safe(root)+"\n\\end{quote}\n");
            if(!first)index+=",";
            first=false;
            index+="{\"name\":"+q(law.name)+",\"certificate\":"+q(law.name+".fsp")+",\"status\":"+q(status)+",\"root\":"+std::to_string(law.proof.root)+",\"axioms\":[";
            bool initial=true;
            for(const auto& a:theorem.dependencies()){if(!initial)index+=",";initial=false;index+=q(a);}
            index+="]}";
            p::bounded(index.size()<=limits_.bytes,"document index limit");
        }
        portable+="\\end{document}\n";
        index+="]}\n";
        for(auto size:{header.size(),portable.size(),index.size()}){
            p::bounded(total<=limits_.bytes&&size<=limits_.bytes-total,"proof artifact aggregate limit");
            total+=size;
        }
        files.emplace("proof.tex",std::move(header)); // requires Extension.hpp
        files.emplace("proof-portable.tex",std::move(portable)); // ordinary LaTeX / QuoinLaTeX
        files.emplace("proof-index.json",std::move(index));
        return files;
    }
};
} // namespace henpeck::plugins

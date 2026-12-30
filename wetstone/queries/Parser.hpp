#pragma once
#include "Datalog.hpp"
#include <cctype>
#include <istream>
namespace wetstone::query {
// Positive Datalog syntax: edge(a,b). reach(?x,?y) :- edge(?x,?y).
// Identifiers are alphanumeric, "_" or "-", with an optional leading "?".
class Parser {
    std::istream& in;
    std::size_t budget;
    void space(){while(in&&in.peek()!=EOF&&std::isspace(static_cast<unsigned char>(in.peek())))in.get();}
    bool eat(char c){space();if(in.peek()==c){in.get();return true;}return false;}
    void expect(char c){if(!eat(c))throw std::invalid_argument("unexpected Datalog token");}
    std::string identifier(){
        space();std::string s;if(in.peek()=='?')s+=static_cast<char>(in.get());
        while(in.peek()!=EOF){auto c=static_cast<unsigned char>(in.peek());if(!std::isalnum(c)&&c!='_'&&c!='-')break;s+=static_cast<char>(in.get());}
        if(s.empty()||s=="?"||s.size()>4096)throw std::invalid_argument("invalid Datalog identifier");return s;
    }
    Atom atom(){
        if(!budget)throw std::invalid_argument("query size limit");--budget;
        Atom a{identifier(),{}};if(variable(a.predicate))throw std::invalid_argument("variable predicate");
        expect('(');if(!eat(')')){do{a.terms.push_back(identifier());}while(eat(','));expect(')');}return a;
    }
public:
    explicit Parser(std::istream& stream,std::size_t limit=10000):in(stream),budget(limit){}
    std::pair<Database,std::vector<Rule>> parse(){
        Database facts;std::vector<Rule> rules;
        for(;;){space();if(in.peek()==EOF)break;auto head=atom();
            if(eat(':')){expect('-');Rule r{std::move(head),{}};do{r.body.push_back(atom());}while(eat(','));rules.push_back(std::move(r));}
            else {for(const auto& x:head.terms)if(variable(x))throw std::invalid_argument("variable in fact");facts[head.predicate].insert(std::move(head.terms));}
            expect('.');
        }return {std::move(facts),std::move(rules)};
    }
};
}

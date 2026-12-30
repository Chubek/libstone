#include "../sdk/Report.hpp"
#include "../queries/Parser.hpp"
#include <fstream>
#include <iostream>
int main(int argc,char** argv){
    try{
        if(argc!=3){std::cerr<<"usage: wetstone analyze|resources|summarize FILE.wir | query FILE.wql\n";return 2;}
        std::ifstream in(argv[2]);if(!in)throw std::runtime_error("cannot open input");
        std::string command=argv[1];
        if(command=="analyze")std::cout<<wetstone::sdk::analyze_text(in);
        else if(command=="query"){
            auto [facts,rules]=wetstone::query::Parser(in).parse();
            auto result=wetstone::query::evaluate(std::move(facts),rules);
            for(const auto& [p,rows]:result.facts)for(const auto& row:rows){std::cout<<p<<"(";for(std::size_t j=0;j<row.size();++j){if(j)std::cout<<",";std::cout<<row[j];}std::cout<<").\n";}
            if(!result.complete){std::cerr<<"incomplete query\n";return 3;}
        }else if(command=="resources"){
            auto b=wetstone::resource::instruction_count(wetstone::semantic::read(in));
            if(!b.maximum){std::cout<<"unknown: "<<b.reason<<'\n';return 3;}
            std::cout<<*b.maximum<<'\n';
        }else if(command=="summarize"){
            auto f=wetstone::semantic::read(in);std::cout<<f.name<<" blocks="<<f.blocks.size()<<" parameters="<<f.parameters.size()<<'\n';
        }else throw std::invalid_argument("unknown command");
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
}

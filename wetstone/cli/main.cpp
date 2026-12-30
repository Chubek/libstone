#include "../sdk/Report.hpp"
#include "../queries/Parser.hpp"
#if defined(__unix__) || defined(__APPLE__)
#include "../sdk/DynamicPlugin.hpp"
#include "../sdk/PersistentCache.hpp"
#endif
#include <fstream>
#include <iostream>
int main(int argc,char** argv){
    try{
        #if defined(__unix__) || defined(__APPLE__)
        if(argc==4&&std::string(argv[1])=="analyze-cached"){
            std::ifstream in(argv[3]);if(!in)throw std::runtime_error("cannot open input");
            auto f=wetstone::semantic::read_any(in);
            wetstone::sdk::PersistentCache cache(argv[2]);
            wetstone::sdk::CacheKey key{"standard-report","2","WIR1/WIR2",{},100000};
            auto [report,hit]=cache.get_or_compute(key,f,[&](){return wetstone::sdk::analyze_report(f,key.budget);});
            std::cerr<<(hit?"cache hit":"cache miss")<<'\n';std::cout<<report;return 0;
        }
        if(argc==4&&std::string(argv[1])=="plugin"){
            std::ifstream in(argv[3]);if(!in)throw std::runtime_error("cannot open input");
            auto f=wetstone::semantic::read_any(in);
            auto registry=wetstone::sdk::standard_registry();
            wetstone::sdk::DynamicPlugin plugin(argv[2]);auto pass=plugin.pass();auto name=pass.name;registry.add(std::move(pass));
            auto report=registry.analyze(f,{name},100000);
            for(const auto& [key,v]:report.facts.values)if(auto text=std::any_cast<std::string>(&v))std::cout<<key<<": "<<*text<<'\n';
            return report.results.at(name).complete?0:3;
        }
#endif
        if(argc!=3){std::cerr<<"usage: wetstone analyze|resources|summarize FILE.wir | query FILE.wql | analyze-cached DIR FILE.wir | plugin LIB FILE.wir\n";return 2;}
        std::ifstream in(argv[2]);if(!in)throw std::runtime_error("cannot open input");
        std::string command=argv[1];
        if(command=="analyze")std::cout<<wetstone::sdk::analyze_text(in);
        else if(command=="query"){
            auto [facts,rules]=wetstone::query::Parser(in).parse();
            auto result=wetstone::query::evaluate(std::move(facts),rules);
            for(const auto& [p,rows]:result.facts)for(const auto& row:rows){std::cout<<p<<"(";for(std::size_t j=0;j<row.size();++j){if(j)std::cout<<",";std::cout<<row[j];}std::cout<<").\n";}
            if(!result.complete){std::cerr<<"incomplete query\n";return 3;}
        }else if(command=="resources"){
            auto typed=wetstone::semantic::read_any(in);
            for(const auto& [site,m]:typed.metadata)if(m.exceptional_target){std::cout<<"unknown: exceptional edge cost not modeled\n";return 3;}
            auto b=wetstone::resource::instruction_count(typed.body);
            if(!b.maximum){std::cout<<"unknown: "<<b.reason<<'\n';return 3;}
            std::cout<<*b.maximum<<'\n';
        }else if(command=="summarize"){
            auto f=wetstone::semantic::read_any(in).body;std::cout<<f.name<<" blocks="<<f.blocks.size()<<" parameters="<<f.parameters.size()<<'\n';
        }else throw std::invalid_argument("unknown command");
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
}

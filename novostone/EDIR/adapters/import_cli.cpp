#include <edir/adapters.hpp>
#include <edir/serialization.hpp>
#include <iostream>

int main(int argc,char** argv){
    try{
        if(argc<4){
            std::cerr<<"usage: edir-import archml|isa SOURCE OUTPUT [--source-order] [--binary]\n";
            return 2;
        }
        edir::adapters::ImportOptions options;
        bool binary=false;
        for(int i=4;i<argc;++i){
            std::string_view flag=argv[i];
            if(flag=="--source-order")options.overlap_policy=edir::adapters::OverlapPolicy::preserve_source_order;
            else if(flag=="--binary")binary=true;
            else throw std::invalid_argument("unknown option "+std::string(flag));
        }
        edir::adapters::ImportResult result;
        if(std::string_view(argv[1])=="archml")result=edir::adapters::import_archml(argv[2],options);
        else if(std::string_view(argv[1])=="isa")result=edir::adapters::import_simple_isa(argv[2],options);
        else throw std::invalid_argument("unknown source format");
        edir::save_profile(argv[3],result.profile,binary);
        std::cerr<<result.profile.name<<": "<<result.codec_count()<<" codec, "
                 <<result.external_count()<<" external, "<<result.metadata_count()<<" metadata-only forms\n";
        for(const auto& note:result.notes)std::cerr<<note.code<<" "<<note.form_id<<": "<<note.message<<'\n';
    }catch(const std::exception& e){std::cerr<<"edir-import: "<<e.what()<<'\n';return 1;}
}

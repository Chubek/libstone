#include "Amalgam8Base.hpp"
#include "Amalgamate.hpp"
#include "Publication.hpp"
#include "REPLGen/Plugin.hpp"
#include "../amalgam8/Plugin.hpp"
#include <iostream>

int main(int argc,char** argv) {
    using namespace am8;
    try {
        if(argc==4&&(std::string_view(argv[1])=="api"||std::string_view(argv[1])=="cli"||
                     std::string_view(argv[1])=="amir")) {
            Options options;
            options.mode=std::string_view(argv[1])=="cli"?Mode::cli:Mode::api;
            lazuli_plugin::register_plugin(options.native);
            replgen_plugin::register_plugin(options.native);
            if(std::string_view(argv[1])=="amir")publish(argv[3],export_amir_file(argv[2],options));
            else publish(argv[3],compile_file(argv[2],options).source);
            return 0;
        }
        if(argc>=4&&std::string_view(argv[1])=="amalgamate") {
            AmalgamateOptions options;
            options.output_path=fs::path(argv[3]);
            for(int i=4;i<argc;++i)options.include_roots.emplace_back(argv[i]);
            if(fs::exists(*options.output_path)&&fs::equivalent(argv[2],*options.output_path))
                throw Error("amalgamation output must not overwrite its input");
            publish(*options.output_path,amalgamate_header(argv[2],options));
            return 0;
        }
        std::cerr<<"usage: lazuli-am8 api|cli|amir SPEC OUTPUT\n"
                    "       lazuli-am8 amalgamate ENTRY OUTPUT [INCLUDE_ROOT ...]\n";
        return 2;
    } catch(const std::exception& e){std::cerr<<"lazuli-am8: "<<e.what()<<'\n';return 1;}
}

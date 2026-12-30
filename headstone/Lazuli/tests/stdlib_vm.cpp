#include "lazuli/core.hpp"
#include "lazuli/stdlib.hpp"
#include "lazuli/vm.hpp"
#include <cassert>
#include <iostream>
#include <string_view>
int main() {
    using namespace lazuli;
    Registry registry;
    install_core(registry);install_stdlib(registry);
    Interpreter vm(std::move(registry));
    const std::pair<std::string_view,std::string_view> cases[]={
        {"require 'base64'; Base64.strict_encode64('abc')", "\"YWJj\""},
        {"require 'digest'; Digest::SHA256.hexdigest('abc')", "\"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\""},
        {"require 'csv'; CSV.parse(\"a,b\\nc,d\\n\")", "[[\"a\", \"b\"], [\"c\", \"d\"]]"},
        {"require 'json'; JSON.parse('[1,true,null]')", "[1, true, nil]"},
        {"require 'set'; Set.new([1,1,2]).size", "2"},
        {"require 'stringio'; StringIO.new('hello').read", "\"hello\""},
        {"require 'date'; Date.new(2024,2,29).iso8601", "\"2024-02-29\""},
        {"Time.utc(2024,2,29).iso8601", "\"2024-02-29T00:00:00Z\""},
        {"require 'uri'; URI.parse('https://example.test/a').host", "\"example.test\""},
        {"require 'pathname'; Pathname.new('a/../b').cleanpath.to_s", "\"b\""},
        {"require 'prime'; Prime.first(5)", "[2, 3, 5, 7, 11]"},
        {"Math.sqrt(4)", "2.0"}
    };
    for(auto [source,expected]:cases){
        auto result=vm.eval(source).inspect();
        if(result!=expected){std::cerr<<source<<": expected "<<expected<<", got "<<result<<"\n";return 1;}
    }
    std::cout<<std::size(cases)<<" stdlib VM expressions passed\n";
}

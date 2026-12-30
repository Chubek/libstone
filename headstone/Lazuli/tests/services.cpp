#include "lazuli/core.hpp"
#include "lazuli/stdlib_services.hpp"
#include "lazuli/vm.hpp"
#include <cassert>
#include <iostream>
using namespace lazuli;
int main(){
    Registry r;install_core(r);install_stdlib(r);install_services(r);
    Options options;options.capabilities.insert(Capability::Clock);
    std::string output;options.output=[&](std::string_view text){output+=text;};
    Interpreter vm(std::move(r),options);
    auto eval=[&](std::string_view source){return vm.eval(source);};
    auto values=eval(R"(
require 'optparse'
seen = []
parser = OptionParser.new
parser.on('-v', '--verbose') { |x| seen << x }
parser.on('-n NAME', '--name NAME') { |x| seen << x }
argv = ['a', '-v', '--name=Ruby', '-n', 'Lazuli', '--', '--not-an-option']
left = parser.parse!(argv)
[seen, left, argv]
)");
    assert(values.inspect()=="[[true, \"Ruby\", \"Lazuli\"], [\"a\", \"--not-an-option\"], [\"a\", \"--not-an-option\"]]");
    bool bad=false;try{eval("parser.parse(['--bad'])");}catch(const Error& e){bad=e.ruby_class=="OptionParser::InvalidOption";}assert(bad);
    bad=false;try{eval("parser.parse(['--name'])");}catch(const Error& e){bad=e.ruby_class=="OptionParser::MissingArgument";}assert(bad);
    assert(eval("require 'stringio'; require 'pp'; sink = StringIO.new; PP.pp([1, 2, 3], sink); sink.string").as_string()=="[1, 2, 3]\n");
    assert(eval("require 'benchmark'; Benchmark.realtime { 1 + 1 }").as_double()>=0);
#if defined(__unix__) || defined(__APPLE__)
    assert(eval("Benchmark.measure('math') { 1 + 1 }.real").as_double()>=0);
#endif
    auto logs=eval(R"(
require 'logger'
io = StringIO.new
logger = Logger.new(io)
logger.level = Logger::WARN
logger.info('suppressed')
logger.warn('visible')
io.string
)");
    assert(logs.as_string().find("visible")!=std::string::npos);
    assert(logs.as_string().find("suppressed")==std::string::npos);
    Registry denied;install_core(denied);install_stdlib(denied);install_services(denied);
    Interpreter restricted(std::move(denied));bad=false;
    try{restricted.eval("require 'benchmark'; Benchmark.realtime { 1 }");}catch(const Error& e){bad=e.ruby_class=="SecurityError";}assert(bad);
    std::cout<<"stdlib services VM checks passed\n";
}

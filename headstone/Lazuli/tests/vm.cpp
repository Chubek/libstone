#include "lazuli/core.hpp"
#include "lazuli/vm.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace lazuli;

namespace {
void test_loading(){
    namespace fs=std::filesystem;
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto scratch=fs::temp_directory_path()/("lazuli-vm-load-"+std::to_string(nonce));
    if(!fs::create_directory(scratch))throw std::runtime_error("cannot create loader test directory");
    struct Cleanup{
        fs::path directory;
        ~Cleanup(){std::error_code ec;fs::remove_all(directory,ec);}
    } cleanup{scratch};
    const auto root=scratch/"allowed";
    fs::create_directories(root/"sub");
    auto write=[](const fs::path& path,std::string_view text){
        std::ofstream output(path);
        output<<text;
        if(!output)throw std::runtime_error("cannot write "+path.string());
    };
    write(root/"entry.rb",
          "# {!feature_marker}\n"
          "feature_local = 42; $feature_file = __FILE__; $entry_count = ($entry_count || 0) + 1; "
          "$first_child = require_relative 'sub/child'; "
          "def require_later; require_relative 'later'; end");
    write(root/"sub/child.rb","$loop_result = require_relative '../entry'");
    write(root/"later.rb","$later = true");
    write(root/"plain","$loads = ($loads || 0) + 1");
    write(root/"failure.rb","if !$first_attempt; $first_attempt = true; raise 'retry me'; end");
    write(root/"invalid.rb","# {!feature_marker}\ndef missing_end");
    write(scratch/"outside.rb","# {!feature_marker}\n$outside = true");

    Registry registry;install_core(registry);
    registry.feature("built_in",[](Registry& r){r.constant("NativeFixture",Value(9));});
    std::vector<std::string> directive_sources;
    Options options;options.load_paths={root.string()};
    options.directives.add("feature_marker",[&](const Directive&,DirectiveContext& context){
        directive_sources.emplace_back(context.source_name);
    });
    Interpreter denied(registry,options);
    assert(denied.eval("[require('built_in'), require('built_in.rb'), NativeFixture]").inspect()=="[true, false, 9]");
    assert(denied.eval("begin; require 'entry'; rescue LoadError => e; e.path; end").as_string()=="entry");
    assert(denied.eval("begin; load 'plain'; rescue LoadError; true; end").as_bool());
    assert(directive_sources.empty());

    options.capabilities.insert(Capability::Filesystem);
    Interpreter files(std::move(registry),options);
    auto expect=[&](std::string_view source,std::string_view expected){
        auto actual=files.eval(source).inspect();
        if(actual!=expected){
            std::cerr<<"loader mismatch: "<<source<<"\nexpected "<<expected<<", got "<<actual<<"\n";
            std::abort();
        }
    };
    expect("feature_local = 1; Kernel.require('entry')","true");
    expect("[require('entry.rb'), require('sub/../entry'), $first_child, $loop_result, feature_local]",
           "[false, false, true, false, 1]");
    expect("$LOADED_FEATURES.include?($feature_file)","true");
    assert(files.get_global("$feature_file").as_string()==(fs::canonical(root)/"entry.rb").string());
    assert(directive_sources==std::vector<std::string>{files.get_global("$feature_file").as_string()});
    expect("[require_later, require_later, $later]","[true, false, true]");
    expect("[load('plain'), load('plain', false), $loads]","[true, true, 2]");
    expect("before = $LOADED_FEATURES.size; [load('entry.rb'), $entry_count, $LOADED_FEATURES.size == before]",
           "[true, 2, true]");
    expect("begin; load 'entry'; rescue LoadError; true; end","true");
    expect("begin; require 'plain'; rescue LoadError; true; end","true");
    files.set_global("$plain_file",Value::string((root/"plain").string()));
    expect("begin; require $plain_file; rescue LoadError; true; end","true");
    write(root/"plain.rb","$required_plain = true");
    expect("[require($plain_file), $required_plain, $loads]","[true, true, 2]");
    expect("begin; require_relative 'entry'; rescue LoadError; true; end","true");
    expect("begin; require 'invalid'; rescue SyntaxError; true; end","true");
    assert(directive_sources.size()==2);
    write(root/"invalid.rb","$recovered = true");
    expect("[require('invalid'), $recovered]","[true, true]");
    expect("begin; require 'failure'; rescue RuntimeError => e; e.message; end","\"retry me\"");
    expect("[require('failure'), require('failure')]","[true, false]");
    write(root/"load_retry","if !$load_attempt; $load_attempt = true; raise 'try load again'; end");
    expect("begin; load 'load_retry'; rescue RuntimeError => e; e.message; end","\"try load again\"");
    expect("[load('load_retry'), load('load_retry')]","[true, true]");
    expect("class LoadName; def to_path; self; end; def to_str; 'entry'; end; end; require(LoadName.new)",
           "false");
    expect("begin; load :plain; rescue TypeError; true; end","true");
    write(root/"sub/entry.rb","$alternate_entry = true");
    files.set_global("$subdir",Value::string((root/"sub").string()));
    expect("$LOAD_PATH.unshift($subdir); [require('entry'), $alternate_entry]","[false, nil]");
    expect("begin; require '../outside'; rescue LoadError; $outside; end","nil");
    files.set_global("$outside_dir",Value::string(scratch.string()));
    expect("$LOAD_PATH.unshift($outside_dir); begin; require 'outside'; rescue LoadError; $outside; end","nil");

    std::error_code ec;
    fs::create_symlink(scratch/"outside.rb",root/"escape.rb",ec);
    if(!ec)expect("begin; require 'escape'; rescue LoadError; $outside; end","nil");
    ec.clear();
    fs::create_symlink(root/"entry.rb",root/"alias.rb",ec);
    if(!ec)expect("require 'alias'","false");
    assert(directive_sources.size()==2);
    expect("$LOADED_FEATURES.delete($feature_file); require($feature_file)","true");
    assert(directive_sources.size()==3);

    Options named_options;named_options.capabilities.insert(Capability::Filesystem);
    Interpreter named({},named_options);
    assert(named.eval("require_relative 'later'",(root/"driver.rb").string()).as_bool());
    assert(named.eval("begin; require_relative '../outside'; rescue LoadError; $outside; end",
                      (root/"driver.rb").string()).is_nil());

    struct RestoreDirectory {
        fs::path directory=fs::current_path();
        ~RestoreDirectory(){std::error_code ec;fs::current_path(directory,ec);}
    } restore;
    fs::current_path(scratch);
    Options relative_options;relative_options.capabilities.insert(Capability::Filesystem);
    relative_options.load_paths={"allowed"};
    Interpreter relative({},relative_options);
    fs::current_path(root);
    assert(relative.eval("require 'later'").as_bool());
}
}

int main(){
    Registry registry;install_core(registry);
    std::string output;
    Options options;options.output=[&](std::string_view s){output+=s;};
    Interpreter vm(std::move(registry),options);
    unsigned tests=0;
    auto eq=[&](std::string_view source,std::string_view expected){
        try{
            const auto actual=vm.eval(source).inspect();
            if(actual!=expected){std::cerr<<"mismatch: "<<source<<"\nexpected "<<expected<<", got "<<actual<<"\n";std::abort();}
            ++tests;
        }catch(const std::exception& e){std::cerr<<"error for "<<source<<": "<<e.what()<<"\n";throw;}
    };
    eq("a=20; a+22","42");
    eq("a+=1; a","21");
    eq("def lexical; 42; end; [lexical, lexical=1, lexical]","[42, 1, 1]");
    eq("if false; uninitialized_local=4; end; uninitialized_local","nil");
    eq("lexical","1");
    eq("big=2**100; big+1","1267650600228229401496703205377");
    eq("if false; 1; elsif 3>2; 7; else; 9; end","7");
    eq("nil || false || 12","12");
    eq("false && raise('must not evaluate')","false");
    eq("x=0; while x<10; x+=1; if x==3; break x; end; end","3");
    eq("s=0; i=0; until i>=5; i+=1; if i==3; next; end; s+=i; end; s","12");
    eq("def fact(n); if n<=1; 1; else; n*fact(n-1); end; end; fact(6)","720");
    eq("[1,2,3].map {|x| x*2}","[2, 4, 6]");
    eq("z=2; closure_proc=->(x){z+=x;z}; [closure_proc.call(3),closure_proc.call(4),z]","[5, 9, 9]");
    eq("def from_block; [1,2].each {|x| return x+8}; 0; end; from_block","9");
    eq("[1,2,3].each {|x| break x+5}","6");
    eq("[1,2,3].map {|x| if x==2; next 7; end; x}","[1, 7, 3]");
    eq("class A; attr_accessor :n; def initialize(n); @n=n; end; def f; @n*2; end; end; o=A.new(5); o.n+=3; o.f","16");
    eq("class B < A; def f; super + 1; end; end; B.new(3).f","7");
    eq("module M; def f; 10; end; end; class C < B; include M; end; C.new(3).f","10");
    eq("module P; def f; super+2; end; end; class C; prepend P; end; C.new(3).f","12");
    eq("module N; X=5; class K; def f; X; end; end; end; N::K.new.f","5");
    eq("class K; def self.v; 6; end; end; K.v","6");
    eq("class B; private; def secret; 11; end; public; def public_call; secret; end; end; B.new(0).public_call","11");
    eq("begin; raise 'oops'; rescue RuntimeError => e; e.message; ensure; $ens=1; end","\"oops\"");
    eq("$ens","1");
    eq("begin; 1; rescue; 2; else; 3; ensure; $ens+=1; end","3");
    eq("$ens","2");
    eq("begin; begin; raise 'again'; rescue; raise; end; rescue RuntimeError => e; e.message; end","\"again\"");
    eq("case 3; when 0..2; 4; when Integer; 9; else; 1; end","9");
    eq("case; when false; 2; when true; 8; end","8");
    eq("h={a:1}; h[:a]+=9; h[:a]","10");
    eq("merged={a:1, **{a:2,b:3}, **nil, c:4}; [merged[:a],merged[:b],merged[:c]]","[2, 3, 4]");
    eq("nilvar=nil; nilvar ||= 17; nilvar","17");
    eq("r=[1,2]; r[0] ||= 9; r[1] &&= 4; r","[1, 4]");
    eq("x=7; \"number #{x}\"","\"number 7\"");
    eq("puts 'hello'; p 4; nil","nil");assert(output=="hello\n4\n");
    eq("def opt(a,b=2,*rest,c,&block); [a,b,rest,c,block.call(5)]; end; opt(1,9,10,11,12){|x| x+1}","[1, 9, [10, 11], 12, 6]");
    eq("def optional(a,b=a+1); a+b;end; optional(4)","9");
    eq("def add3(a,b,c);a+b+c;end; add3(*[1,2],3)","6");
    eq("[0,*[1,2],*nil,3]","[0, 1, 2, 3]");
    eq("def forward(&b); [1,2].map(&b); end; forward {|x|x+10}","[11, 12]");
    eq("([1,2].map(&->(x){x*x}))","[1, 4]");
    // External bytecode must be verified before touching persistent state.
    auto program=compile(parse("a=999; a"));
    program.functions[program.entry].code.insert(program.functions[program.entry].code.begin(),{Op::Pop,0,0,"",{}, {}});
    bool bad=false;try{(void)vm.execute(program);}catch(const BytecodeError&){bad=true;}
    assert(bad);eq("a","21");
    Registry small_registry;install_core(small_registry);Options small;small.limits.max_steps=50;
    Interpreter bounded(std::move(small_registry),small);
    bool limit=false;try{(void)bounded.eval("while true; end");}catch(const Error&){limit=true;}
    assert(limit);assert(bounded.eval("1+2").as_int()==3);
    std::atomic_bool canceled{true};bounded.set_cancel_flag(&canceled);limit=false;
    try{(void)bounded.eval("1");}catch(const Error&){limit=true;}
    assert(limit);canceled=false;assert(bounded.eval("1").as_int()==1);
    test_loading();
    std::cout<<"VM assertions: "<<tests+5<<"\n";
}

#include "lazuli/lazuli.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace lazuli;
int main(){
    {
        Session denied;
        auto r=denied.eval("File.read('/tmp/lazuli-this-file-does-not-exist')");
        assert(!r.ok()&&r.exception_class=="SecurityError");
        r=denied.eval("ENV['PATH']");assert(!r.ok()&&r.exception_class=="SecurityError");
    }
#if defined(__unix__) || defined(__APPLE__)
    Options opt;opt.capabilities.insert(Capability::Filesystem);Session session(opt);
    auto run=[&](std::string_view s){
        auto r=session.eval(s);if(!r.ok()){std::cerr<<r.exception_class<<": "<<r.message<<'\n';std::abort();}return r.value;
    };
    auto result=run("require 'tmpdir'; Dir.mktmpdir('lazuli-io-') { |d| pth = File.join(d, 'test'); File.write(pth, \"abc\\nxyz\\n\"); File.read(pth) }");
    assert(result.as_string()=="abc\nxyz\n");
    result=run("require 'tempfile'; Tempfile.create('lazuli-') { |f| f.write('hello'); f.rewind; f.read(3) }");
    assert(result.as_string()=="hel");
    auto p=run("path = nil; Dir.mktmpdir('lazuli-io-') { |d| path = d }; path");
    assert(p.is_string()&&!std::filesystem::exists(p.as_string()));
    assert(run("File.join('a','/b')").as_string()=="a/b");
    assert(run("File.basename('/')").as_string()=="/");
    assert(run("Tempfile.create('lazuli-') { |f| f.write(\"a\\nb\\n\"); f.rewind; f.readlines }").inspect()=="[\"a\\n\", \"b\\n\"]");
    std::cout<<"filesystem capability, temporary lifetime, IO and cleanup passed\n";
#endif
}

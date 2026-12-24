#include "internal.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#ifndef MACHINA_INCLUDE_DIR
#define MACHINA_INCLUDE_DIR "/usr/local/include"
#endif
namespace machina {
namespace {
using detail::ensure;
std::string lit(Word x){return std::to_string(x)+"ULL";}
struct Generator {
    std::ostringstream out;std::size_t temp{};
    std::string expression(const Expr& e){
        if(e.kind==Expr::Constant)return lit(e.value);
        if(e.kind==Expr::Variable)return "v"+std::to_string(e.id);
        std::vector<std::string> a;for(auto& x:e.args)a.push_back(expression(x));
        std::string rhs;auto op=e.text;
        if(e.kind==Expr::Unary)rhs="("+op+a[0]+")";
        else if(e.kind==Expr::Binary){
            if(op=="/")rhs="div_word("+a[0]+","+a[1]+")";
            else if(op=="%")rhs="rem_word("+a[0]+","+a[1]+")";
            else if(op==">>")rhs="ashr("+a[0]+","+a[1]+")";
            else if(op=="<<")rhs="("+a[0]+" << ("+a[1]+" & 63ULL))";
            else if(op=="<"||op==">"||op=="<="||op==">=")rhs="(signed_word("+a[0]+") "+op+" signed_word("+a[1]+"))";
            else rhs="("+a[0]+" "+op+" "+a[1]+")";
        }else if(op=="pop"||op=="peek")rhs=op+"(s)";
        else if(op=="load"||op=="read")rhs=(op=="load"?"get_slot(s,":"get_mem(s,")+a[0]+")";
        else if(op=="pc")rhs="s.pc";else if(op=="depth")rhs="s.sp";else if(op=="steps")rhs="s.steps";
        else throw Diagnostic("cannot generate semantic expression");
        auto name="t"+std::to_string(temp++);out<<"Word "<<name<<" = "<<rhs<<";\n";return name;
    }
    void block(const std::vector<Statement>& b){
        for(auto& x:b){
            std::vector<std::string> a;for(auto& e:x.args)a.push_back(expression(e));
            switch(x.kind){
            case Statement::Let:out<<"Word v"<<x.id<<" = "<<a[0]<<";\n";break;
            case Statement::Push:out<<"push(s,"<<a[0]<<");\n";break;
            case Statement::Store:out<<"set_slot(s,"<<a[0]<<","<<a[1]<<");\n";break;
            case Statement::Write:out<<"set_mem(s,"<<a[0]<<","<<a[1]<<");\n";break;
            case Statement::Require:out<<"if(!"<<a[0]<<") throw Fault{Error::Requirement};\n";break;
            case Statement::If:out<<"if("<<a[0]<<"){\n";block(x.yes);out<<"}else{\n";block(x.no);out<<"}\n";break;
            case Statement::Next:out<<"++s.pc;\n";break;
            case Statement::Jump:out<<"s.pc="<<a[0]<<";\n";break;
            case Statement::Halt:out<<"s.result="<<a[0]<<";s.status=Status::Halted;\n";break;
            case Statement::Trap:out<<"throw Fault{Error::ExplicitTrap};\n";break;
            }
            // Control terminators inside conditional branches must skip remaining parent statements.
            if(x.kind==Statement::Next||x.kind==Statement::Jump||x.kind==Statement::Halt)out<<"goto finish_"<<current<<";\n";
        }
    }
    std::size_t current{};
};
std::filesystem::path include_path(const JitOptions& o){
    if(!o.include_dir.empty())return o.include_dir;
    if(const char* x=std::getenv("MACHINA_INCLUDE"))return x;
    if(std::filesystem::exists(std::filesystem::path(MACHINA_INCLUDE_DIR)/"machina/runtime.hpp"))return MACHINA_INCLUDE_DIR;
    return "/usr/local/include";
}
void compile_native(const std::filesystem::path& dir,const JitOptions& o){
    auto src=(dir/"module.cpp").string(),out=(dir/"module.so").string(),log=(dir/"compiler.log").string();
    auto inc=include_path(o).string();
    ensure(std::filesystem::exists(std::filesystem::path(inc)/"machina/runtime.hpp"),"JIT runtime header not found; set MACHINA_INCLUDE");
    std::string compiler=o.compiler;
    if(compiler=="c++"){if(const char* override_path=std::getenv("MACHINA_CXX"))compiler=override_path;}
    std::vector<std::string> args={compiler,"-std=c++17","-fPIC","-shared",o.optimize?"-O2":"-O0","-I",inc,src,"-o",out};
    std::vector<char*> argv;for(auto& x:args)argv.push_back(x.data());argv.push_back(nullptr);
    pid_t pid=fork();if(pid<0)throw Diagnostic("fork failed");
    if(pid==0){
        int fd=open(log.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);
        if(fd<0)_exit(126);
        if(dup2(fd,STDERR_FILENO)<0||dup2(fd,STDOUT_FILENO)<0)_exit(126);
        close(fd);execvp(argv[0],argv.data());_exit(127);
    }
    int status=0;pid_t got;do{got=waitpid(pid,&status,0);}while(got<0&&errno==EINTR);
    if(got<0||!WIFEXITED(status)||WEXITSTATUS(status)!=0){
        std::string msg;try{msg=read_file(log).substr(0,12000);}catch(...){}
        throw Diagnostic("native compiler failed: "+msg);
    }
}
}
std::string Jit::generate(const Machine& m,const Program& p){
    verify(m,p);ensure(p.code.size()<=20000,"native code generation limit: 20000 bytecode instructions");
    Generator g;auto& o=g.out;
    o<<"#include <machina/runtime.hpp>\nusing namespace machina;\n";
    o<<"extern \"C\" void machina_entry(State* ptr, Word budget) noexcept {\n";
    o<<"State& s=*ptr; if(s.status==Status::Yielded)s.status=Status::Running;\n";
    o<<"if(s.status!=Status::Running)return;\nif(!budget){s.status=Status::Yielded;return;}\ntry{switch(s.pc){\n";
    for(std::size_t pc=0;pc<p.code.size();++pc){
        g.current=pc;const auto& op=p.code[pc];const auto& ins=m.instructions[op.code];
        o<<"case "<<pc<<": L_"<<pc<<": {\nif(!begin_step(s,"<<p.code.size()<<",budget)) return;\n";
        o<<"Word before=s.sp;start_effect(s,"<<ins.take<<","<<ins.give<<");\n";
        for(std::size_t i=0;i<op.args.size();++i)o<<"Word v"<<i<<"="<<lit(op.args[i])<<";\n";
        // Separate scope permits terminal edges to jump out past local declarations.
        o<<"{\n";g.block(ins.body);o<<"}\nfinish_"<<pc<<":\n";
        o<<"check_effect(s,before,"<<ins.take<<","<<ins.give<<");\nif(s.status!=Status::Running)return;\n";
        std::vector<Word> dest;if(ins.falls)dest.push_back(pc+1);for(auto n:ins.targets)dest.push_back(op.args[n]);
        std::sort(dest.begin(),dest.end());dest.erase(std::unique(dest.begin(),dest.end()),dest.end());
        for(auto d:dest)o<<"if(s.pc=="<<d<<"ULL)goto L_"<<d<<";\n";
        o<<"throw Fault{Error::BadPC};\n}\n";
    }
    o<<"default: fail(s,Error::BadPC);return; }}catch(const Fault& f){fail(s,f.code);}catch(...){fail(s,Error::Internal);}}\n";
    return o.str();
}
struct Jit::Impl {
    using Entry=void(*)(State*,Word);
    std::filesystem::path dir;void* handle{};Entry entry{};Word machine_id{};
    ~Impl(){if(handle)dlclose(handle);if(!dir.empty()){std::error_code e;std::filesystem::remove_all(dir,e);}}
};
Jit::Jit(const Machine& m,const Program& p,JitOptions o):p_(std::make_unique<Impl>()){
    auto src=generate(m,p);p_->machine_id=m.fingerprint();
    auto path=(std::filesystem::temp_directory_path()/"machina-XXXXXX").string();
    std::vector<char> buf(path.begin(),path.end());buf.push_back(0);
    char* result=mkdtemp(buf.data());ensure(result!=nullptr,"cannot create private JIT directory");p_->dir=result;
    {auto f=std::ofstream(p_->dir/"module.cpp",std::ios::binary);f<<src;f.flush();ensure(bool(f),"cannot write JIT source");}
    compile_native(p_->dir,o);
    p_->handle=dlopen((p_->dir/"module.so").c_str(),RTLD_NOW|RTLD_LOCAL);
    if(!p_->handle)throw Diagnostic(std::string("dlopen: ")+dlerror());
    dlerror();auto* symbol=dlsym(p_->handle,"machina_entry");const char* err=dlerror();if(err)throw Diagnostic(err);
    p_->entry=reinterpret_cast<Impl::Entry>(symbol);ensure(p_->entry!=nullptr,"native entry missing");
}
Jit::~Jit()=default;Jit::Jit(Jit&&) noexcept=default;Jit& Jit::operator=(Jit&&) noexcept=default;
void Jit::run(Runtime& r,Word budget)const{ensure(p_&&p_->entry,"moved-from JIT");ensure(r.machine_id()==p_->machine_id,"runtime machine mismatch");p_->entry(&r.state(),budget);}
ExecutionReport adaptive(const Machine& m,const Program& p,Runtime& r,Word budget,Policy policy){
    ensure(policy.quantum&&policy.baseline_after<=policy.optimize_after,"invalid JIT policy");
    ensure(r.machine_id()==m.fingerprint(),"runtime machine mismatch");
    ExecutionReport report;std::unique_ptr<Jit> baseline,optimized;r.resume();
    while(budget&&r.state().status==Status::Running){
        auto steps=r.state().steps;Word n=std::min(budget,policy.quantum);
        if(steps>=policy.optimize_after){if(!optimized){auto o=policy.native;o.optimize=true;optimized=std::make_unique<Jit>(m,p,o);}optimized->run(r,n);report.optimized_steps+=r.state().steps-steps;}
        else if(steps>=policy.baseline_after){n=std::min(n,policy.optimize_after-steps);if(!baseline){auto o=policy.native;o.optimize=false;baseline=std::make_unique<Jit>(m,p,o);}baseline->run(r,n);report.baseline_steps+=r.state().steps-steps;}
        else {n=std::min(n,policy.baseline_after-steps);interpret(m,p,r,n);report.interpreted_steps+=r.state().steps-steps;}
        Word used=r.state().steps-steps;budget-=used;
        if(!used)break;
        if(budget&&r.state().status==Status::Yielded)r.resume();
    }
    if(!budget&&r.state().status==Status::Running)r.state().status=Status::Yielded;
    return report;
}
}

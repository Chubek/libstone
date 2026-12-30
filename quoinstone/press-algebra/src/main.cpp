#include <press/Press.hpp>
#include <Frontend/Frontend.hpp>
#include <Frontend/Dependent.hpp>
#include <fstream>
#include <iostream>
#include <sstream>
#include <filesystem>

namespace fs=std::filesystem;
using namespace press;
std::string read(const fs::path& path,Limits l={}){
    std::ifstream in(path,std::ios::binary);require(bool(in),"cannot open input");
    std::string out;char buf[4096];
    while(in.read(buf,sizeof buf)||in.gcount()){
        auto n=static_cast<std::size_t>(in.gcount());bounded(n<=l.bytes-out.size(),"input byte limit");out.append(buf,n);
    }
    require(in.eof()&&!in.bad(),"input read error");return out;
}
void save(const fs::path& path,std::string_view text){
    require(!fs::exists(path),"evidence output exists");
    // Reserve a new output directory to avoid overwriting existing files.
    require(fs::create_directory(path),"cannot reserve evidence directory");
    try{
        std::ofstream out(path/"proof.press",std::ios::binary);require(bool(out),"cannot create evidence");
        out.write(text.data(),static_cast<std::streamsize>(text.size()));out.close();require(bool(out),"evidence write error");
    }catch(...){std::error_code ec;fs::remove_all(path,ec);throw;}
}
std::vector<Item> parse(std::string_view text,Limits l={}){
    bounded(text.size()<=l.bytes,"input byte limit");
    std::istringstream lines{std::string(text)};std::string line;std::vector<Item> out;
    while(std::getline(lines,line)){
        auto comment=line.find('#');if(comment!=line.npos)line.resize(comment);
        std::istringstream in(line);std::string op;if(!(in>>op))continue;
        bounded(out.size()<l.items,"item limit");
        auto token=[&](){std::string s;require(bool(in>>s),"missing operand");return s;};
        auto q=[&](){return Q::parse(token());};
        if(op=="box"){
            auto name=token();auto w=q(),h=q(),d=q();out.emplace_back(glyph(name,name,w,h,d,Rect{0,-d,w,h}));
        }else if(op=="kern")out.emplace_back(Kern{q()});
        else if(op=="glue"){
            Glue g;g.natural=q();auto s=q(),t=q();auto rank=token();
            require(rank.size()==1&&rank[0]>='0'&&rank[0]<='3',"glue order must be 0..3");
            auto i=static_cast<std::size_t>(rank[0]-'0');g.stretch[i]=s;g.shrink[i]=t;g.validate();out.emplace_back(g);
        }else if(op=="break"){
            auto kind=token();Penalty p;p.cost=q();
            if(kind=="allow")p.kind=Break::Allowed;
            else if(kind=="forbid")p.kind=Break::Forbidden;
            else if(kind=="force")p.kind=Break::Required;
            else throw Error("unknown break kind");
            auto flag=token();require(flag=="0"||flag=="1","break flag must be 0 or 1");
            p.flagged=flag=="1";p.validate();out.emplace_back(p);
        }else throw Error("unknown operator: "+op);
        std::string extra;require(!(in>>extra),"unexpected operand");
    }return out;
}
void show(const Box& box){
    std::cout<<"box width="<<box.width.str()<<" height="<<box.height.str()<<" depth="<<box.depth.str()<<"\n";
    for(auto& m:box.marks)std::cout<<"  "<<m.id<<" at "<<m.at.x.str()<<","<<m.at.y.str()<<"\n";
}
void check_theories(const fs::path& p){
    namespace lp=Firestone::proof;
    henpeck::Workspace w;w.load(read(p/"PressGeometry.hen"));
    for(auto& x:w.session().proofs()){
        auto& m=x.second;auto c=lp::check_serialized(m.theory,lp::serialize(m.certificate),{{},true});
        require(c&&c.theorem->dependencies().empty()&&c.theorem->judgment()==m.certificate.claim,"HOL law replay failure");
    }
    auto d=henpeck::DependentParser(read(p/"PressSequences.hdt")).parse();
    for(auto& x:d.artifacts)require(bool(henpeck::ind::check_serialized(x.second)),"inductive replay failure");
    require(w.session().proofs().size()>=17&&d.artifacts.size()>=4,"incomplete theory");
    std::cout<<"CHECKED "<<w.session().proofs().size()<<" HOL laws, "<<d.artifacts.size()<<" FHI1 definitions/laws\n";
}
template<Axis A> int execute(const std::string& cmd,const Sequence<A>& s,Dim target,const std::optional<fs::path>& evidence){
    if(cmd=="flow"||cmd=="verify-flow"){
        FlowPolicy policy;policy.ragged_all=true;
        auto r=solve(s,target,policy);
        if(!r){std::cerr<<"infeasible flow\n";return 3;}
        if(cmd=="verify-flow"){
            require(bool(evidence),"expected evidence directory");
            require(proof::replay(s,target,*r,proof::decode_layout(read(*evidence/"proof.press")),policy),"layout evidence rejected");
        }else{
            auto e=proof::certify(s,target,*r,policy);
            require(proof::replay(s,target,*r,e,policy),"layout proof replay failed");
            if(evidence)save(*evidence,proof::encode(e));
        }
        std::cout<<"CHECKED flow cost="<<r->cost.str()<<" fragments="<<r->fragments.size()<<"\n";
        for(auto& f:r->fragments)show(f.box);
    }else{
        auto a=unbroken(s.items);auto f=fit(a,A,target);
        if(!f){std::cerr<<"infeasible fit\n";return 3;}
        if(cmd=="verify"){
            require(bool(evidence),"expected evidence directory");
            require(proof::replay(a,A,*f,proof::decode_fit(read(*evidence/"proof.press"))),"fit evidence rejected");
        }else{
            auto e=proof::certify(a,A,*f);require(proof::replay(a,A,*f,e),"fit proof replay failed");
            if(evidence)save(*evidence,proof::encode(e));
        }
        std::cout<<"CHECKED fit natural="<<f->natural.str()<<" target="<<f->target.str()<<" ratio="<<f->ratio.str()<<" order="<<f->order<<"\n";
        show(materialize(a,A,*f));
    }return 0;
}
int main(int argc,char** argv){
    try{
        if(argc==3&&std::string_view(argv[1])=="check-theories"){check_theories(argv[2]);return 0;}
        if(argc<5||argc>6){
            std::cerr<<"usage: press-algebra pack|verify|flow|verify-flow inline|block TARGET INPUT [EVIDENCE-DIR]\n"
                     <<"       press-algebra check-theories THEORY-DIR\n";return 2;
        }
        std::string cmd=argv[1],axis=argv[2];require(cmd=="pack"||cmd=="verify"||cmd=="flow"||cmd=="verify-flow","unknown command");
        auto width=Q::parse(argv[3]);auto items=parse(read(argv[4]));
        std::optional<fs::path> ev;if(argc==6)ev=argv[5];
        if(axis=="inline")return execute(cmd,Inline{std::move(items)},width,ev);
        if(axis=="block")return execute(cmd,Block{std::move(items)},width,ev);
        throw Error("unknown axis");
    }catch(const Exhausted& e){std::cerr<<"RESOURCE LIMIT: "<<e.what()<<"\n";return 4;}
    catch(const std::exception& e){std::cerr<<"ERROR: "<<e.what()<<"\n";return 1;}
}

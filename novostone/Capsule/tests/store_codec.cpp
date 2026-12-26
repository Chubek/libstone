#include <capsule/capsule.hpp>

#include <algorithm>
#include <array>
#include <barrier>
#include <cstdlib>
#include <future>
#include <iostream>
#include <locale>

namespace {
using namespace capsule;
namespace fs=std::filesystem;

#define CHECK(condition) do { \
    if(!(condition))throw Error("check failed at line "+std::to_string(__LINE__)+": " #condition); \
} while(false)

template<class F> void rejects(F operation){
    try {operation();}
    catch(const Error&){return;}
    throw Error("expected Capsule error");
}

struct Workspace {
    fs::path path;
    Workspace(){
        auto pattern=(fs::temp_directory_path()/"capsule-store-codec-XXXXXX").string();
        if(!::mkdtemp(pattern.data()))throw Error("cannot create regression workspace");
        path=pattern;
    }
    ~Workspace(){std::error_code error;fs::remove_all(path,error);}
};

struct GroupedDigits : std::numpunct<char> {
    char do_thousands_sep() const override{return '_';}
    std::string do_grouping() const override{return "\3";}
};

struct GlobalLocale {
    std::locale previous;
    explicit GlobalLocale(const std::locale& loc):previous(std::locale::global(loc)){}
    ~GlobalLocale(){std::locale::global(previous);}
};

void append_u64(Bytes& bytes,std::uint64_t value){
    for(int shift=56;shift>=0;shift-=8)bytes+=char((value>>shift)&0xff);
}

Bytes field(std::string_view value){
    Bytes bytes;
    append_u64(bytes,value.size());
    bytes+=value;
    return bytes;
}

Manifest example(Store& store){
    Manifest m;
    auto& r=m.recipe;
    r.source=store.put("source");
    r.ir=store.put("initial IR");
    r.target=store.put("target");
    r.toolchain=store.put("toolchain");
    r.semantics=store.put("model");
    r.revision=1234567;
    r.seed=UINT64_MAX;
    r.inputs.emplace("input.b",Input{Category::Cache,store.put("cache"),0,{}});
    r.inputs.emplace("input.a",Input{Category::Observation,store.put("profile"),7,r.target});
    r.environment.emplace("environment.b",Environment{false,{}});
    r.environment.emplace("environment.a",Environment{true,Bytes("\0\xff",2)});
    Stage stage;
    stage.pass={"pass","1",store.put("pass identity")};
    stage.validator={"validator","1",store.put("validator identity")};
    stage.reads={"input.a"};
    stage.environment={"environment.a"};
    r.stages.push_back(stage);

    m.output=r.ir;
    Step step;
    step.before=step.selected=r.ir;
    step.candidate=store.put(Bytes("rejected\0candidate",18));
    step.decision=Decision::Fallback;
    step.evidence={Verdict::Refuted,"model",120000,store.put("counterexample")};
    step.reason="candidate rejected";
    step.inputs=stage.reads;
    step.environment=stage.environment;
    m.steps.push_back(step);
    return m;
}

void check_store(const fs::path& work){
    const auto root=work/"objects-test";
    Store store(root/"");
    const Bytes data("byte\0string",11);
    auto id=store.put(data);
    CHECK(store.put(data)==id);
    CHECK(store.get(id)==data);

    const auto file=work/"export";
    write_file(file,data);
    CHECK(read_file(file,data.size())==data);
    rejects([&]{(void)read_file(file,data.size()-1);});
    rejects([&]{write_file(file,"replacement");});
    CHECK(read_file(file)==data);
    rejects([&]{(void)read_file(file.string()+Bytes("\0suffix",7));});
    const auto absent=work/"absent";
    rejects([&]{write_file(absent.string()+Bytes("\0suffix",7),data);});
    rejects([&]{Store invalid(absent.string()+Bytes("\0suffix",7));});
    CHECK(!fs::exists(absent));

    const auto link=work/"link";
    fs::create_directory_symlink(root,link);
    rejects([&]{Store invalid(link);});
    rejects([&]{Store invalid(link.string()+"///");});

    const auto bad_root=work/"bad-root";
    fs::create_directory(bad_root);
    fs::create_directory_symlink(root/"objects",bad_root/"objects");
    rejects([&]{Store invalid(bad_root);});

    const auto linked_id=hash("linked object");
    const auto linked_file=work/"linked-contents";
    write_file(linked_file,"linked object");
    fs::create_symlink(linked_file,root/"objects"/linked_id);
    rejects([&]{(void)store.get(linked_id);});
    rejects([&]{(void)store.put("linked object");});
    CHECK(fs::is_symlink(root/"objects"/linked_id));

    constexpr std::size_t workers=8;
    std::barrier start(workers);
    std::array<std::future<Digest>,workers> puts;
    const Bytes shared(16384,'x');
    const auto expected=hash(shared);
    for(auto& result:puts){
        result=std::async(std::launch::async,[&]{
            start.arrive_and_wait();
            return store.put(shared);
        });
    }
    for(auto& result:puts)CHECK(result.get()==expected);
    CHECK(store.get(expected)==shared);
    for(auto& entry:fs::directory_iterator(root/"objects"))
        CHECK(valid_digest(entry.path().filename().string()));
}

void check_codec(const Store& store,const Manifest& m){
    const auto recipe=encode(m.recipe);
    const auto manifest=encode(m);
    CHECK(encode(decode_recipe(recipe))==recipe);
    CHECK(encode(decode_manifest(manifest))==manifest);
    CHECK(decode_recipe(recipe)==m.recipe);
    CHECK(decode_manifest(manifest)==m);

    for(auto [first,second]:{std::pair{"input.a","input.b"},std::pair{"environment.a","environment.b"}}){
        const auto first_field=field(first),second_field=field(second);
        for(auto original:{&recipe,&manifest}){
            const auto one=original->find(first_field);
            const auto two=original->find(second_field);
            CHECK(one!=Bytes::npos&&two!=Bytes::npos);
            auto decode=[&](const Bytes& bytes){
                if(original==&recipe)(void)decode_recipe(bytes);
                else (void)decode_manifest(bytes);
            };
            auto duplicate=*original;
            duplicate.replace(two,second_field.size(),first_field);
            rejects([&]{decode(duplicate);});
            auto reordered=*original;
            reordered.replace(one,first_field.size(),second_field);
            reordered.replace(two,second_field.size(),first_field);
            rejects([&]{decode(reordered);});
        }
    }
    auto bad_flag=recipe;
    const auto environment_key=field("environment.b");
    const auto position=recipe.find(environment_key);
    CHECK(position!=Bytes::npos);
    bad_flag[position+environment_key.size()]=2;
    rejects([&]{(void)decode_recipe(bad_flag);});
    auto bad_version=manifest;
    bad_version[std::string_view("HCAP-MANIFEST").size()]=2;
    rejects([&]{(void)decode_manifest(bad_version);});

    auto oversized=m;
    for(unsigned i=0;i<63;++i)
        oversized.recipe.environment.emplace("large"+std::to_string(i),Environment{true,Bytes(65536,'x')});
    CHECK(encode(oversized.recipe).size()<max_manifest);
    oversized.steps.front().evidence.scope=Bytes(65536,'x');
    rejects([&]{(void)encode(oversized);});
    rejects([&]{verify(store,oversized);});

    const auto inspection=inspect(m);
    CHECK(inspection.find("\"\\x00\\xff\"")!=Bytes::npos);
    {
        GlobalLocale locale(std::locale(std::locale::classic(),new GroupedDigits));
        CHECK(inspect(m)==inspection);
        CHECK(encode(m)==manifest);
        CHECK(recipe_id(m.recipe)==hash(recipe));
    }
}

void check_bundle(const fs::path& work,Store& source,const Manifest& m){
    const auto manifest=encode(m);
    const auto id=save(source,m);
    auto refs=references(m);
    CHECK(std::is_sorted(refs.begin(),refs.end()));
    CHECK(std::adjacent_find(refs.begin(),refs.end())==refs.end());
    CHECK(std::binary_search(refs.begin(),refs.end(),m.steps.front().candidate));
    std::vector<Bytes> records;
    for(auto& ref:refs)records.push_back(field(ref)+field(source.get(ref)));
    const auto prefix=Bytes("HCAP-BUNDLE\x01")+field(id)+field(manifest);
    auto wire=[&]{
        Bytes result=prefix;
        append_u64(result,records.size());
        for(const auto& record:records)result+=record;
        return result;
    };

    auto packed=pack(source,id);
    CHECK(wire()==packed);
    const auto clean=work/"receiver";
    Store receiver(clean);
    auto reject_without_writes=[&](std::string_view bytes){
        rejects([&]{(void)unpack(receiver,bytes);});
        CHECK(fs::is_empty(clean/"objects"));
    };
    reject_without_writes(packed+"extra");
    reject_without_writes(std::string_view(packed).substr(0,packed.size()-1));
    auto changed=packed;
    changed.back()^=1;
    reject_without_writes(changed);
    std::swap(records[0],records[1]);
    reject_without_writes(wire());
    std::swap(records[0],records[1]);
    records.push_back(records.back());
    reject_without_writes(wire());
    records.pop_back();
    auto removed=records.back();
    records.pop_back();
    reject_without_writes(wire());
    records.push_back(std::move(removed));
    records.back()=records.front();
    reject_without_writes(wire());

    const auto corrupt=work/"corrupt";
    Store corrupt_store(corrupt);
    write_file(corrupt/"objects"/refs.back(),"corrupt receiver blob");
    rejects([&]{(void)unpack(corrupt_store,packed);});
    CHECK(!fs::exists(corrupt/"objects"/id));

    CHECK(unpack(receiver,packed)==id);
    CHECK(unpack(receiver,packed)==id);
    CHECK(load(receiver,id)==m);
    CHECK(pack(receiver,id)==packed);
}
}

int main(){
    try {
        Workspace work;
        check_store(work.path);
        Store source(work.path/"source");
        auto manifest=example(source);
        check_codec(source,manifest);
        check_bundle(work.path,source,manifest);
    }catch(const std::exception& error){
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}

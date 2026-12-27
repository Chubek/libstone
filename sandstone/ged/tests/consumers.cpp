#include <ged/GED.hpp>
#include <cassert>
#include <array>
#include <filesystem>
#include <iostream>
#ifdef GED_TEST_SANDSLAB
#include <ged/sandslab.hpp>
#endif
#ifdef GED_TEST_SANDAS
#include <ged/sandas.hpp>
#endif
#ifdef GED_TEST_OBJCHAIN
#include <ged/objchain.hpp>
#endif
int main(int argc,char** argv){
    assert(argc==3);
    const auto archml=std::filesystem::path(argv[1]);
    const auto isa=std::filesystem::path(argv[2]);
    ged::Runtime runtime;
    auto p=edir::reference_profile("rv64-mini");runtime.install(p);
    auto s=runtime.open(p.name);
    std::array<uint64_t,3> args{1,2,3};
    auto a=s.encode("rv64.add",args);assert(a);
#ifdef GED_TEST_SANDSLAB
    {
        auto imported=std::make_shared<const ged::ImportedProfile>(
            ged::ImportedProfile::load(ged::Source::simple_isa,isa/"riscv64.isa"));
        auto session=imported->install(runtime);
        auto native=sandslab::isa::load_file(isa/"riscv64.isa");
        sandslab::Program original(native),ged_program(native);
        ged_program.binary_encoder(ged::sandslab_encoder(imported,session));
        for(auto* prog:{&original,&ged_program}) {
            prog->emit("add",{{"rd","x1"},{"rs1","x2"},{"rs2","x3"}});
            prog->emit(sandslab::Instruction{"beq",{{"rs1","x1"},{"rs2","x2"}}},
                       {{"offset","done",sandslab::RelativeBase::instruction,0,1}});
            prog->label("done");
            prog->emit("add",{{"rd","x1"},{"rs1","x2"},{"rs2","x3"}});
        }
        auto x=original.compile(),y=ged_program.compile();
        assert(x.bytes==y.bytes&&x.labels==y.labels&&x.assembly==y.assembly&&y.bytes.size()==12);
        std::cout<<"SandSLAB 3 checked instructions with branch fixup\n";
    }
    {
        auto imported=std::make_shared<const ged::ImportedProfile>(
            ged::ImportedProfile::load(ged::Source::simple_isa,isa/"x86.isa"));
        auto session=imported->install(runtime);
        auto native=sandslab::isa::load_file(isa/"x86.isa");
        sandslab::Program original(native),ged_program(native);
        auto encode=ged::sandslab_encoder(imported,session);
        ged_program.binary_encoder(encode);
        for(const auto* address:{"[rax]","[rsp]","[rbp]","[r13-128]","[r12+r9*8+128]",
                                 "[r12*4+32]","[rip-16]"}) {
            for(auto* prog:{&original,&ged_program})
                prog->emit("mov_load",{{"rd","r10"},{"mem",address}});
        }
        auto x=original.compile(),y=ged_program.compile();
        assert(!y.bytes.empty()&&x.bytes==y.bytes&&x.assembly==y.assembly);
        for(const auto* invalid:{"[rsp*2]","[rax+9223372036854775807+1]",
                                "[rax-9223372036854775807-2]","[rcx*4294967297]"}) {
            bool rejected=false;
            try { encode(native,"mov_load",{{"rd","r10"},{"mem",invalid}}); }
            catch(const sandslab::Error&) { rejected=true; }
            assert(rejected);
        }
        std::cout<<"SandSLAB AMD64 memory forms match the SimpleISA encoder\n";
    }
#endif
#ifdef GED_TEST_SANDAS
    {
        sandstone_asm_t* raw=nullptr;char e[512]{};
        assert(!sandstone_asm_new_archml(&raw,(archml/"riscv64.am").c_str(),e,sizeof e));
        std::unique_ptr<sandstone_asm_t,decltype(&sandstone_asm_free)> assembly(raw,sandstone_asm_free);
        {
            ged::SandASDirective directive(raw,s);
            assert(!sandstone_asm_assemble_string(raw,".text\n.ged rv64.add, 1, 2, 3\n","ged-test.s"));
            size_t n=0;const uint8_t* bytes=nullptr;assert(!sandstone_asm_flat_image(raw,&bytes,&n));
            assert(n==a.bytes.size()&&std::equal(a.bytes.begin(),a.bytes.end(),bytes));
            assert(sandstone_asm_assemble_string(raw,".ged rv64.add, bogus, 2, 3\n","bad.s"));
        }
        assert(sandstone_asm_assemble_string(raw,".ged rv64.add, 1, 2, 3\n","unregistered.s"));
        std::cout<<"SandAS SDK directive emission and failure cases\n";
    }
#endif
#ifdef GED_TEST_OBJCHAIN
    {
        ObjChainError error{};auto o=objchain_object_create(EM_RISCV,0,&error);assert(o);
        std::unique_ptr<ObjChainObject,decltype(&objchain_object_destroy)> object(o,objchain_object_destroy);
        uint32_t section;assert(!objchain_section_create(o,".text",SHT_PROGBITS,SHF_ALLOC|SHF_EXECINSTR,4,&section,&error));
        assert(!ged::append_instruction(o,section,s,a,&error));
        std::vector<edir::Binding> b{uint64_t(1),uint64_t(2),edir::Symbol{"target",0}};
        auto f=s.encode_symbolic("rv64.beq",b);assert(f&&f.fixups.size()==1);
        assert(ged::append_instruction(o,section,s,f,&error));
        assert(ged::append_resolved(o,section,s,f,b,0x1004,[](auto)->std::optional<uint64_t>{return std::nullopt;},&error));
        assert(std::string_view(error.message)=="unresolved symbol: target");
        ObjChainSectionInfo info{};assert(!objchain_section_get(o,section,&info)&&info.size==4);
        assert(!ged::append_resolved(o,section,s,f,b,0x1004,[](auto name)->std::optional<uint64_t>{return name=="target"?std::optional<uint64_t>{0x100c}:std::nullopt;},&error));
        assert(!objchain_section_get(o,section,&info)&&info.size==8);
        assert(std::equal(a.bytes.begin(),a.bytes.end(),info.data));
        auto branch=s.decode({info.data+4,4});assert(branch&&branch.operands[2]==8);
        assert(!objchain_object_validate(o,&error));
        auto path=std::filesystem::temp_directory_path()/"ged-consumer-rv64.o";
        assert(!objchain_object_write(o,path.c_str(),&error));
        auto read=objchain_object_read(path.c_str(),&error);assert(read);
        objchain_object_destroy(read);std::filesystem::remove(path);
        std::cout<<"ObjChain ELF object with resolved GED fixup\n";
    }
#endif
}

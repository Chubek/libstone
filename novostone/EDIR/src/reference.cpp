#include <edir/reference.hpp>
#include <algorithm>
#include <stdexcept>
#include <utility>
namespace edir {
namespace {
Operand imm(std::string name,unsigned width,bool sign=false,unsigned scale=1,OperandKind kind=OperandKind::immediate){
    Operand o;o.name=std::move(name);o.width=static_cast<uint8_t>(width);o.is_signed=sign;o.scale=scale;o.kind=kind;return o;
}
Operand reg(std::string name,unsigned width,std::string bank="gpr"){
    auto o=imm(std::move(name),width,false,1,OperandKind::reg);o.register_bank=std::move(bank);return o;
}
void slice(Operand& o,unsigned wire,unsigned width,unsigned value=0){
    o.slices.push_back({static_cast<uint16_t>(wire),static_cast<uint8_t>(width),static_cast<uint8_t>(value)});
}
// Map conceptual numeric low-bit fields into target wire coordinates. BE
// splits at byte boundaries; value bits remain in increasing order.
void field(Operand& o,unsigned pos,unsigned width,unsigned value,unsigned byte_count,ByteOrder order){
    if(order==ByteOrder::little){slice(o,pos,width,value);return;}
    while(width){
        unsigned count=std::min(width,8-pos%8);
        slice(o,(byte_count-1-pos/8)*8+pos%8,count,value);
        pos+=count;value+=count;width-=count;
    }
}
Bytes word(std::uint64_t n,unsigned count,ByteOrder order){
    Bytes bytes(count);for(unsigned i=0;i<count;++i)bytes[order==ByteOrder::little?i:count-1-i]=static_cast<uint8_t>(n>>(i*8));return bytes;
}
Form form(std::string id,std::string mnemonic,Bytes fixed,Bytes mask,std::vector<Operand> operands={}){
    Form f;f.id=std::move(id);f.mnemonic=std::move(mnemonic);f.fixed=std::move(fixed);f.mask=std::move(mask);f.operands=std::move(operands);f.provenance="EDIR reference miniature; official instruction encoding layout";return f;
}
Form word_form(std::string id,std::string mnemonic,std::uint64_t fixed,std::uint64_t mask,unsigned length,ByteOrder order,std::vector<Operand> operands={}){
    return form(std::move(id),std::move(mnemonic),word(fixed,length,order),word(mask,length,order),std::move(operands));
}
Profile base(std::string name,std::string architecture,std::string mode,unsigned max,ByteOrder order=ByteOrder::little){
    Profile p;p.name=std::move(name);p.architecture=std::move(architecture);p.modes={std::move(mode)};p.default_mode=p.modes.front();p.max_bytes=static_cast<uint16_t>(max);p.byte_order=order;return p;
}
void regs(Profile& p,unsigned count,unsigned bits,std::string prefix,std::string bank="gpr"){
    for(unsigned i=0;i<count;++i)p.registers.push_back({prefix+std::to_string(i),bank,i,static_cast<uint16_t>(bits),{}});
}
Profile rv(){
    auto p=base("rv64-mini","riscv64","rv64",4);regs(p,32,64,"x");
    p.features={{"i",{},{}},{"c",{"i"},{}}};p.default_features={"i","c"};
    // RISC-V parcel length is independent of instruction availability.
    // 48/64-bit and >=80-bit families are recognized but not implemented.
    for(std::uint8_t v:{0,1,2})p.length_rules.push_back({{v,0},{3,0},2});
    for(std::uint8_t v:{3,7,11,15,19,23,27})p.length_rules.push_back({{v,0},{0x1f,0},4});
    p.length_rules.push_back({{0x1f,0},{0x3f,0},6});
    p.length_rules.push_back({{0x3f,0},{0x7f,0},8});
    p.length_rules.push_back({{0x7f,0},{0x7f,0},0});
    for(auto op:{"add","sub"}){
        auto rd=reg("rd",5),rs1=reg("rs1",5),rs2=reg("rs2",5);
        slice(rd,7,5);slice(rs1,15,5);slice(rs2,20,5);
        auto f=word_form(std::string("rv64.")+op,op,std::string_view(op)=="add"?0x33:0x40000033,0xfe00707f,4,p.byte_order,{rd,rs1,rs2});
        f.requires_features={"i"};f.syntax=std::string(op)+" {rd}, {rs1}, {rs2}";f.effects={"register-write"};p.forms.push_back(std::move(f));
    }
    auto rd=reg("rd",5),rs=reg("rs1",5),val=imm("imm",12,true);slice(rd,7,5);slice(rs,15,5);slice(val,20,12);
    auto addi=word_form("rv64.addi","addi",0x13,0x707f,4,p.byte_order,{rd,rs,val});addi.requires_features={"i"};addi.syntax="addi {rd}, {rs1}, {imm}";addi.effects={"register-write"};p.forms.push_back(std::move(addi));
    auto a=reg("rs1",5),b=reg("rs2",5),off=imm("offset",12,true,2,OperandKind::relative);
    slice(a,15,5);slice(b,20,5);slice(off,8,4,0);slice(off,25,6,4);slice(off,7,1,10);slice(off,31,1,11);
    off.relocation=Relocation{"R_RISCV_BRANCH",true,false,0};
    auto beq=word_form("rv64.beq","beq",0x63,0x707f,4,p.byte_order,{a,b,off});beq.requires_features={"i"};beq.syntax="beq {rs1}, {rs2}, {offset}";beq.effects={"control-flow"};p.forms.push_back(std::move(beq));
    auto cr=reg("rd",5),ci=imm("imm",6,true);cr.excluded={0};ci.excluded={0};slice(cr,7,5);slice(ci,2,5);slice(ci,12,1,5);
    auto ca=word_form("rv64.c.addi","c.addi",0x1,0xe003,2,p.byte_order,{cr,ci});ca.requires_features={"c"};ca.syntax="c.addi {rd}, {imm}";p.forms.push_back(std::move(ca));
    auto cn=word_form("rv64.c.nop","c.nop",0x1,0xffff,2,p.byte_order);cn.requires_features={"c"};cn.priority=1;cn.syntax="c.nop";p.forms.push_back(std::move(cn));
    return p;
}
Profile a64(){
    auto p=base("aarch64-mini","aarch64","a64",4);regs(p,31,64,"x");
    p.length_rules.push_back({{0},{0},4});
    p.registers.push_back({"xzr","gpr",31,64,{}});
    auto d=reg("rd",5),n=reg("rn",5),m=reg("rm",5);slice(d,0,5);slice(n,5,5);slice(m,16,5);
    auto add=word_form("a64.add.x","add",0x8b000000,0xffe0fc00,4,p.byte_order,{d,n,m});add.syntax="add {rd}, {rn}, {rm}";add.effects={"register-write"};p.forms.push_back(std::move(add));
    auto offset=imm("offset",26,true,4,OperandKind::relative);slice(offset,0,26);offset.relocation=Relocation{"R_AARCH64_JUMP26",true,false,0};
    auto br=word_form("a64.b","b",0x14000000,0xfc000000,4,p.byte_order,{offset});br.syntax="b {offset}";br.effects={"control-flow"};p.forms.push_back(std::move(br));
    auto r=reg("rn",5);r.excluded={31};slice(r,5,5);
    p.forms.push_back(word_form("a64.ret","ret",0xd65f0000,0xfffffc1f,4,p.byte_order,{r}));
    p.forms.push_back(word_form("a64.nop","nop",0xd503201f,0xffffffff,4,p.byte_order));
    return p;
}
Profile x86(){
    auto p=base("x86-64-mini","x86","long64",15);
    const char* names[]={"rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi","r8","r9","r10","r11","r12","r13","r14","r15"};
    for(unsigned i=0;i<16;++i)p.registers.push_back({names[i],"gpr",i,64,{}});
    auto d=reg("rd",4),s=reg("rs",4);slice(d,16,3);slice(d,0,1,3);slice(s,19,3);slice(s,2,1,3);
    auto add=form("x64.add.rr","add",{0x48,0x01,0xc0},{0xfa,0xff,0xc0},{d,s});add.syntax="add {rd}, {rs}";add.effects={"register-write","arithmetic-flags"};p.forms.push_back(std::move(add));
    auto r=reg("rd",4),v=imm("imm64",64);slice(r,8,3);slice(r,0,1,3);slice(v,16,64);
    auto mov=form("x64.mov.ri","mov",{0x48,0xb8,0,0,0,0,0,0,0,0},{0xfe,0xf8,0,0,0,0,0,0,0,0},{r,v});mov.syntax="mov {rd}, {imm64}";p.forms.push_back(std::move(mov));
    for(unsigned bytes:{1u,4u}){
        auto disp=imm("offset",bytes*8,true,1,OperandKind::relative);slice(disp,8,bytes*8);
        disp.relocation=Relocation{bytes==1?"R_X86_64_PC8":"R_X86_64_PC32",true,true,0};
        Bytes fixed(bytes+1),mask(bytes+1);fixed[0]=bytes==1?0xeb:0xe9;mask[0]=0xff;
        auto j=form(bytes==1?"x64.jmp.rel8":"x64.jmp.rel32","jmp",fixed,mask,{disp});j.canonical_rank=static_cast<int>(bytes);j.effects={"control-flow"};j.syntax="jmp {offset}";p.forms.push_back(std::move(j));
    }
    p.forms.push_back(form("x64.nop","nop",{0x90},{0xff}));
    p.forms.push_back(form("x64.ret","ret",{0xc3},{0xff}));
    return p;
}
Profile wasm(){
    auto p=base("wasm-mini","wasm","wasm",16);
    for(auto [code,bits]:std::vector<std::pair<unsigned,unsigned>>{{0x41,32},{0x42,64}}){
        auto val=imm("value",bits,true);val.encoding=OperandEncoding::sleb;val.leb_policy=LebPolicy::padded;
        auto nm=bits==32?"i32.const":"i64.const";
        p.forms.push_back(form(std::string("wasm.")+nm,nm,{static_cast<uint8_t>(code)},{0xff},{val}));
    }
    auto local=imm("index",32);local.encoding=OperandEncoding::uleb;local.leb_policy=LebPolicy::padded;
    p.forms.push_back(form("wasm.local.get","local.get",{0x20},{0xff},{local}));
    auto label=imm("depth",32);label.encoding=OperandEncoding::uleb;label.leb_policy=LebPolicy::padded;
    p.forms.push_back(form("wasm.br","br",{0x0c},{0xff},{label}));
    p.forms.push_back(form("wasm.i32.add","i32.add",{0x6a},{0xff}));
    p.forms.push_back(form("wasm.end","end",{0x0b},{0xff}));return p;
}
Profile bpf(){
    auto p=base("ebpf-mini","ebpf","little",16);regs(p,11,64,"r");
    // LDDW has two fixed-size instruction slots. All other first-byte
    // patterns are disjointly partitioned into the single-slot family.
    p.length_rules.push_back({{0x18},{0xff},16});
    for(unsigned bit=0;bit<8;++bit){
        const auto mask=static_cast<uint8_t>(0xffu<<bit);
        const auto value=static_cast<uint8_t>((0x18u^(1u<<bit))&mask);
        p.length_rules.push_back({{value},{mask},8});
    }
    auto d=reg("dst",4),s=reg("src",4);d.excluded={10};slice(d,8,4);slice(s,12,4);
    p.forms.push_back(form("bpf.add64.x","add64",{0x0f,0,0,0,0,0,0,0},{0xff,0,0xff,0xff,0xff,0xff,0xff,0xff},{d,s}));
    auto r=reg("dst",4);r.excluded={10};slice(r,8,4);auto value=imm("imm64",64);slice(value,32,32);slice(value,96,32,32);
    Bytes fixed(16),mask(16,0xff);fixed[0]=0x18;mask[1]=0xf0;
    for(unsigned i=4;i<8;i++)mask[i]=0;
    for(unsigned i=12;i<16;i++)mask[i]=0;
    auto load=form("bpf.lddw","lddw",fixed,mask,{r,value});load.effects={"register-write"};p.forms.push_back(std::move(load));
    p.forms.push_back(form("bpf.exit","exit",{0x95,0,0,0,0,0,0,0},Bytes(8,0xff)));return p;
}
Profile ppc(){
    auto p=base("ppc64be-mini","powerpc64","ppc64",4,ByteOrder::big);regs(p,32,64,"r");
    p.length_rules.push_back({{0},{0},4});
    auto d=reg("rt",5),a=reg("ra",5),i=imm("imm",16,true);
    field(d,21,5,0,4,p.byte_order);field(a,16,5,0,4,p.byte_order);field(i,0,16,0,4,p.byte_order);
    p.forms.push_back(word_form("ppc.addi","addi",0x38000000,0xfc000000,4,p.byte_order,{d,a,i}));
    p.forms.push_back(word_form("ppc.blr","blr",0x4e800020,0xffffffff,4,p.byte_order));return p;
}
}
std::vector<std::string> reference_profiles(){return {"rv64-mini","aarch64-mini","x86-64-mini","wasm-mini","ebpf-mini","ppc64be-mini"};}
Profile reference_profile(std::string_view name){
    if(name=="rv64-mini")return rv();
    if(name=="aarch64-mini")return a64();
    if(name=="x86-64-mini")return x86();
    if(name=="wasm-mini")return wasm();
    if(name=="ebpf-mini")return bpf();
    if(name=="ppc64be-mini")return ppc();
    throw std::invalid_argument("unknown EDIR reference profile");
}
}

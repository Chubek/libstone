#pragma once
#include "../utils/SSAValidation.hpp"
#include <iomanip>
#include <istream>
#include <ostream>
namespace wetstone::semantic {
// Versioned text codec for the legacy executable SSA subset, not the
// extended typed metadata. All lengths are checked before allocation.
inline void write(std::ostream& out,const ir::Function& f){
    f.validate();out<<"WIR1 "<<std::quoted(f.name)<<' '<<f.entry<<' '<<f.parameters.size()<<' '<<f.blocks.size()<<'\n';
    for(auto p:f.parameters)out<<p<<' ';out<<'\n';
    for(const auto& b:f.blocks){out<<b.id<<' '<<b.instructions.size()<<'\n';
        for(const auto& i:b.instructions){
            out<<static_cast<unsigned>(i.opcode)<<' '<<i.result.value_or(ir::invalid_value)<<' '<<i.source_line<<' '<<std::quoted(i.symbol)<<' '<<i.arguments.size()<<' '<<i.targets.size()<<' '<<i.phi_predecessors.size();
            for(auto a:i.arguments)out<<' '<<a.is_constant<<' '<<a.literal<<' '<<a.value;
            for(auto t:i.targets)out<<' '<<t;for(auto p:i.phi_predecessors)out<<' '<<p;out<<'\n';
        }
    }if(!out)throw std::runtime_error("wire output failed");
}
inline ir::Function read_budgeted(std::istream& in,std::size_t& budget){
    auto require=[&](bool ok){if(!ok)throw std::invalid_argument("malformed WIR1");};
    auto count=[&](std::size_t n){require(n<=budget);budget-=n;};
    std::string magic;ir::Function f;std::size_t np,nb;
    require(bool(in>>magic>>std::quoted(f.name)>>f.entry>>np>>nb)&&magic=="WIR1");
    count(np);count(nb);for(std::size_t j=0;j<np;++j){ir::ValueId p;require(bool(in>>p));f.parameters.push_back(p);}
    for(std::size_t j=0;j<nb;++j){ir::Block b;std::size_t ni;require(bool(in>>b.id>>ni));count(ni);
        for(std::size_t k=0;k<ni;++k){ir::Instruction i;unsigned op;ir::ValueId result;std::size_t na,nt,nphi;
            require(bool(in>>op>>result>>i.source_line>>std::quoted(i.symbol)>>na>>nt>>nphi)&&op<=static_cast<unsigned>(ir::Opcode::Sanitize));
            i.opcode=static_cast<ir::Opcode>(op);if(result!=ir::invalid_value)i.result=result;count(na);count(nt);count(nphi);
            for(std::size_t z=0;z<na;++z){ir::Operand a;require(bool(in>>a.is_constant>>a.literal>>a.value));i.arguments.push_back(a);}
            for(std::size_t z=0;z<nt;++z){ir::BlockId t;require(bool(in>>t));i.targets.push_back(t);}
            for(std::size_t z=0;z<nphi;++z){ir::BlockId t;require(bool(in>>t));i.phi_predecessors.push_back(t);}
            b.instructions.push_back(std::move(i));
        }f.blocks.push_back(std::move(b));
    }
    in>>std::ws;require(in.eof());ir::verify_ssa(f);return f;
}
inline ir::Function read(std::istream& in,std::size_t budget=1000000){return read_budgeted(in,budget);}
}

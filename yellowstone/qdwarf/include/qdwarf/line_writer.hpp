#pragma once
// DWARF32 v4 line program writer. Addresses are section-relative; each
// sequence exposes its set_address field for the owning object writer.
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <stdexcept>
#include <algorithm>
namespace qdwarf {
struct SourceRow {std::uint64_t offset;std::string file;std::uint64_t line,column;};
struct SourceSequence {std::uint32_t section;std::uint64_t size;std::vector<SourceRow> rows;};
struct LineFixup {std::uint32_t section;std::uint64_t offset;};
struct WrittenLineTable {std::vector<std::uint8_t> bytes;std::vector<LineFixup> fixups;};
inline WrittenLineTable write_line_table(const std::vector<SourceSequence>& sequences,
                                          unsigned address_bytes,bool big_endian) {
    if((address_bytes!=4&&address_bytes!=8)||sequences.size()>4096)throw std::invalid_argument("invalid DWARF line target");
    WrittenLineTable result;auto& b=result.bytes;
    auto byte=[&](unsigned x){if(b.size()>=16u<<20||x>255)throw std::runtime_error("DWARF line size limit");b.push_back(std::uint8_t(x));};
    auto fixed=[&](std::uint64_t x,unsigned n){for(unsigned i=0;i<n;++i)byte(unsigned((x>>(8*(big_endian?n-1-i:i)))&255));};
    auto patch32=[&](size_t pos,std::uint64_t v){
        if(v>UINT32_MAX||pos+4>b.size())throw std::runtime_error("DWARF32 length overflow");
        for(unsigned i=0;i<4;++i)b[pos+i]=std::uint8_t(v>>(8*(big_endian?3-i:i)));
    };
    auto uleb=[&](std::uint64_t x){do{auto p=unsigned(x&127);x>>=7;byte(p|(x?128:0));}while(x);};
    auto sleb=[&](std::int64_t x){for(;;){unsigned p=unsigned(x&127);x>>=7;bool more=!((x==0&&!(p&64))||(x==-1&&(p&64)));byte(p|(more?128:0));if(!more)break;}};
    std::map<std::string,std::uint64_t> files;
    std::vector<std::string> ordered;size_t rows=0;
    for(auto& seq:sequences)for(auto& r:seq.rows){
        if(++rows>100000||r.file.empty()||r.file.size()>4096||r.file.find('\0')!=std::string::npos||!r.line||r.line>INT32_MAX||r.column>INT32_MAX)
            throw std::invalid_argument("invalid DWARF source row");
        if(files.emplace(r.file,files.size()+1).second)ordered.push_back(r.file);
    }
    fixed(0,4);fixed(4,2);fixed(0,4);size_t start=b.size();
    byte(1);byte(1);byte(1);byte(251);byte(14);byte(13);
    for(auto x:{0,1,1,1,1,0,0,0,1,0,0,1})byte(unsigned(x));
    byte(0); // include-directory terminator
    for(auto& file:ordered){for(unsigned char c:file)byte(c);byte(0);uleb(0);uleb(0);uleb(0);}
    byte(0);patch32(6,b.size()-start);
    for(auto& seq:sequences){
        if(seq.rows.empty())continue;
        if(address_bytes==4&&seq.size>UINT32_MAX)throw std::invalid_argument("DWARF address extent");
        byte(0);uleb(address_bytes+1);byte(2);result.fixups.push_back({seq.section,b.size()});fixed(0,address_bytes);
        std::uint64_t address=0,line=1,file=1,col=0;
        for(auto& r:seq.rows){
            if(r.offset<address||r.offset>=seq.size)throw std::invalid_argument("unordered/out-of-range DWARF row");
            if(r.offset!=address){byte(2);uleb(r.offset-address);address=r.offset;}
            if(r.line!=line){byte(3);sleb(std::int64_t(r.line)-std::int64_t(line));line=r.line;}
            auto f=files.at(r.file);
            if(f!=file){byte(4);uleb(f);file=f;}
            if(r.column!=col){byte(5);uleb(r.column);col=r.column;}
            byte(1); // DW_LNS_copy
        }
        if(seq.size!=address){byte(2);uleb(seq.size-address);}
        byte(0);uleb(1);byte(1); // end_sequence
    }
    patch32(0,b.size()-4);return result;
}
}

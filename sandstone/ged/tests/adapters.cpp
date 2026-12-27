#include <ged/adapters.hpp>
#include <cassert>
#include <iostream>
int main(int argc,char** argv){
    assert(argc==3);
    size_t count=0;
    for(auto [kind,dir,ext]:{std::tuple{ged::Source::archml,argv[1],".am"},std::tuple{ged::Source::simple_isa,argv[2],".isa"}}){
        for(const auto& item:std::filesystem::directory_iterator(dir)){
            if(item.path().extension()!=ext||item.path().filename()=="README.md.isa"||item.path().filename()=="banks.am")continue;
            auto p=ged::ImportedProfile::load(kind,item.path());
            ged::Runtime r;auto s=p.install(r);
            assert(s.profile().forms.size()==p.metadata().profile.forms.size());
            ++count;
        }
    }
    std::cout<<"imported "<<count<<" source profiles\n";assert(count>=46);
}

#include <postscript/dvi.hpp>
#include <postscript/math.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>
int main(int argc,char** argv){
    try{
        const auto mode = argc > 1 ? std::string_view(argv[1]) : "";
        if(argc>3||(mode!="--mathml"&&mode!="--dvi-pdf")){
            std::cerr<<"Usage: quoinps --mathml [FILE.ps|-]\n"
                       "       quoinps --dvi-pdf [FILE.dvi|-]\n";return 2;
        }
        std::ifstream file;std::istream* in=&std::cin;if(argc==3&&std::string_view(argv[2])!="-"){file.open(argv[2],std::ios::binary);if(!file)throw std::runtime_error("cannot open input");in=&file;}
        std::string s;char buf[8192];while(in->read(buf,sizeof buf)||in->gcount()){s.append(buf,size_t(in->gcount()));if(s.size()>128*1024*1024)throw std::runtime_error("input size limit");}
        if(!in->eof())throw std::runtime_error("read failed");
        if (mode == "--dvi-pdf") {
            const auto pdf = quoinstone::postscript::dvi_to_pdf(s);
            std::cout.write(pdf.bytes.data(), static_cast<std::streamsize>(pdf.bytes.size()));
        } else {
            std::cout<<quoinstone::postscript::math::mathml_document(quoinstone::postscript::math::decode_comments(s));
        }
        return std::cout?0:1;
    }catch(const std::exception& e){std::cerr<<"quoinps: "<<e.what()<<'\n';return 1;}
}

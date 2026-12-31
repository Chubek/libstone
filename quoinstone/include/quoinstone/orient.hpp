#pragma once
#include <string>
#include <string_view>
#include <stdexcept>
namespace quoinstone::orient {
enum class NumeralPolicy { preserve, latin, arabic_indic, persian };
// Convert only the three decimal digit sets. Other UTF-8 bytes are preserved.
// Apply after parsing to prose, never to source syntax or identifiers.
inline std::string numerals(std::string_view input,NumeralPolicy policy){
    if(policy==NumeralPolicy::preserve)return std::string(input);
    if(policy!=NumeralPolicy::latin&&policy!=NumeralPolicy::arabic_indic&&policy!=NumeralPolicy::persian)
        throw std::invalid_argument("invalid numeral policy");
    std::string out;
    for(size_t i=0;i<input.size();){
        unsigned a=static_cast<unsigned char>(input[i]),digit=10;size_t bytes=1;
        if(a>='0'&&a<='9')digit=a-'0';
        else if(i+1<input.size()){
            unsigned b=static_cast<unsigned char>(input[i+1]);
            if(a==0xd9&&b>=0xa0&&b<=0xa9){digit=b-0xa0;bytes=2;}
            if(a==0xdb&&b>=0xb0&&b<=0xb9){digit=b-0xb0;bytes=2;}
        }
        if(digit==10)out.push_back(input[i]);
        else if(policy==NumeralPolicy::latin)out.push_back(static_cast<char>('0'+digit));
        else{
            out.push_back(static_cast<char>(policy==NumeralPolicy::persian?0xdb:0xd9));
            out.push_back(static_cast<char>((policy==NumeralPolicy::persian?0xb0:0xa0)+digit));
        }
        i+=bytes;
    }
    return out;
}
}

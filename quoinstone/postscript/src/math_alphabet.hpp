#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <stdexcept>
namespace quoinstone::postscript::math::detail {
// Input text has already passed MathIR UTF-8 validation. Unicode Mathematical
// Alphanumeric Symbols encode distinct mathematical alphabets, not merely
// typographic face selection. The exceptions occupy older letterlike symbols.
inline uint32_t variant_cp(uint32_t c,std::string_view variant){
    if(variant.empty()||variant=="normal"||variant=="italic")return c;
    uint32_t upper=0,lower=0,digits=0;
    if(variant=="bold"){upper=0x1D400;lower=0x1D41A;digits=0x1D7CE;}
    else if(variant=="bold-italic"){upper=0x1D468;lower=0x1D482;}
    else if(variant=="double-struck"){upper=0x1D538;lower=0x1D552;digits=0x1D7D8;
        switch(c){case 'C':return 0x2102;case 'H':return 0x210D;case 'N':return 0x2115;case 'P':return 0x2119;case 'Q':return 0x211A;case 'R':return 0x211D;case 'Z':return 0x2124;}}
    else if(variant=="script"){upper=0x1D49C;lower=0x1D4B6;
        switch(c){case 'B':return 0x212C;case 'E':return 0x2130;case 'F':return 0x2131;case 'H':return 0x210B;case 'I':return 0x2110;case 'L':return 0x2112;case 'M':return 0x2133;case 'R':return 0x211B;case 'e':return 0x212F;case 'g':return 0x210A;case 'o':return 0x2134;}}
    else if(variant=="fraktur"){upper=0x1D504;lower=0x1D51E;
        switch(c){case 'C':return 0x212D;case 'H':return 0x210C;case 'I':return 0x2111;case 'R':return 0x211C;case 'Z':return 0x2128;}}
    else if(variant=="sans-serif"){upper=0x1D5A0;lower=0x1D5BA;digits=0x1D7E2;}
    else if(variant=="monospace"){upper=0x1D670;lower=0x1D68A;digits=0x1D7F6;}
    if(c>='A'&&c<='Z'&&upper)return upper+c-'A';
    if(c>='a'&&c<='z'&&lower)return lower+c-'a';
    if(c>='0'&&c<='9'&&digits)return digits+c-'0';
    if(variant=="bold"||variant=="bold-italic"){
        uint32_t greek=variant=="bold"?0x1D6A8:0x1D71C;
        if(c>=0x391&&c<=0x3A9&&c!=0x3A2)return greek+c-0x391;
        if(c>=0x3B1&&c<=0x3C9)return greek+26+c-0x3B1;
        switch(c){case 0x2202:return greek+51;case 0x3F5:return greek+52;case 0x3D1:return greek+53;case 0x3F0:return greek+54;case 0x3D5:return greek+55;case 0x3F1:return greek+56;case 0x3D6:return greek+57;}
    }
    return c;
}
inline std::string variant_text(std::string_view text,std::string_view variant){
    std::string out;
    for(size_t i=0;i<text.size();){
        uint32_t cp=static_cast<unsigned char>(text[i++]);
        unsigned bytes=cp<0x80?0:cp<0xE0?1:cp<0xF0?2:3;
        if(bytes){cp&=(0x7f>>(bytes+1));while(bytes--)cp=(cp<<6)|(static_cast<unsigned char>(text.at(i++))&0x3f);}
        cp=variant_cp(cp,variant);
        if(cp<0x80)out+=char(cp);
        else if(cp<0x800){out+=char(0xc0|(cp>>6));out+=char(0x80|(cp&63));}
        else if(cp<0x10000){out+=char(0xe0|(cp>>12));out+=char(0x80|((cp>>6)&63));out+=char(0x80|(cp&63));}
        else{out+=char(0xf0|(cp>>18));out+=char(0x80|((cp>>12)&63));out+=char(0x80|((cp>>6)&63));out+=char(0x80|(cp&63));}
    }
    return out;
}
}

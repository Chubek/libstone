#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace quoinstone::document::texlayout {
// TeX's scaled point: exactly 65536 sp per TeX pt, max_dimen = 2^30-1 sp.
using Sp = std::int64_t;
inline constexpr Sp unity = 65536, max_dimen = 1073741823;
inline Sp checked(Sp n) {
    if (n < -max_dimen || n > max_dimen) throw std::overflow_error("TeX dimension overflow");
    return n;
}
inline double bp(Sp n) { return double(n) * 7200.0 / (7227.0 * unity); }
inline Sp from_bp(double n) {
    if (!std::isfinite(n) || std::abs(n) > bp(max_dimen)) throw std::overflow_error("TeX dimension overflow");
    return checked(std::llround(n * 7227.0 * unity / 7200.0));
}
inline std::string pt_string(Sp n) {
    checked(n); bool minus = n < 0; if (minus) n = -n;
    auto result = (minus ? std::string("-") : std::string{}) + std::to_string(n / unity);
    auto rem = n % unity;
    if (rem) {
        result += '.';
        while(rem) { rem*=10; result += char('0'+rem/unity); rem %= unity; }
    }
    return result+"pt";
}
// Exact decimal conversion, rounded to the nearest scaled point. Fractional
// input length bounded to nine places to keep products in signed 64 bits.
inline Sp dimension(std::string_view number, std::string_view unit) {
    bool neg = false; if (!number.empty() && (number.front()=='-'||number.front()=='+')) {neg=number.front()=='-';number.remove_prefix(1);}
    std::int64_t numer=0, denom=1;bool dot=false, have=false;unsigned decimals=0;
    for (char c : number) {
        if (c=='.'&&!dot) {dot=true;continue;}
        if(c<'0'||c>'9')throw std::invalid_argument("invalid dimension number");
        have=true;if(dot){if(++decimals>9)continue;denom*=10;}
        if(numer>(std::numeric_limits<std::int64_t>::max()-(c-'0'))/10)throw std::overflow_error("TeX dimension overflow");numer=numer*10+c-'0';
    }
    if(!have)throw std::invalid_argument("dimension needs a number");
    std::int64_t p=unity,q=1;
    if(unit=="sp")p=1;
    else if(unit=="pt"||unit=="fil"||unit=="fill"||unit=="filll"){}
    else if(unit=="pc")p*=12;
    else if(unit=="in"){p*=7227;q=100;}
    else if(unit=="bp"){p*=7227;q=7200;}
    else if(unit=="cm"){p*=7227;q=254;}
    else if(unit=="mm"){p*=7227;q=2540;}
    else if(unit=="dd"){p*=1238;q=1157;}
    else if(unit=="cc"){p*=12*1238;q=1157;}
    else throw std::invalid_argument("unsupported TeX unit");
    const auto divisor=denom*q;
    // Decompose before multiplying, avoiding a fragile host intermediate.
    if(numer/divisor>max_dimen/p)throw std::overflow_error("TeX dimension overflow");
    auto whole=numer/divisor*p;
    // fractional conversion with long division; exact integer arithmetic.
    auto rem=numer%divisor; Sp fractional=0, remprod=0;
    for(int bit=62;bit>=0;--bit) {
        fractional*=2; remprod*=2;
        if((p>>bit)&1) remprod+=rem;
        fractional+=remprod/divisor; remprod%=divisor;
        if(fractional>max_dimen)throw std::overflow_error("TeX dimension overflow");
    }
    if(remprod>=divisor-remprod)++fractional;
    auto value=checked(whole+fractional);return neg?-value:value;
}
struct Glue { Sp width=0, stretch=0, shrink=0; unsigned stretch_order=0, shrink_order=0; };
struct Flex { double natural=0; std::array<double,4> stretch{}, shrink{}; };
inline void add(Flex& f,const Glue& g) {f.natural+=bp(g.width); f.stretch.at(g.stretch_order)+=bp(g.stretch); f.shrink.at(g.shrink_order)+=bp(g.shrink);}
struct Fit { bool feasible=false; double ratio=0; unsigned order=0, fitness=1; double badness=0; };
inline Fit fit(double delta, const Flex& f,bool ragged=false) {
    if(std::abs(delta)<1e-10)return {true,0,0,1,0};
    const auto& amounts=delta>0?f.stretch:f.shrink;
    unsigned order=3;while(order&&amounts[order]<=0)--order;
    if(delta>0&&ragged)return {true,0,0,1,0};
    if(amounts[order]<=0) return delta<0?Fit{}:Fit{true,0,0,3,10000};
    auto ratio=delta/amounts[order];
    if(delta<0&&order==0&&ratio<-1-1e-10)return {};
    if(order)return {true,ratio,order,1,0};
    auto abs=std::min(5.0,std::abs(ratio));
    double badness=std::min(10000.0,100*abs*abs*abs);
    unsigned fitness=ratio<-.5?0:ratio<=.5?1:ratio<=1?2:3;
    return {true,ratio,order,fitness,badness};
}
inline double demerits(Fit f,int penalty,unsigned previous,bool flagged=false,bool previous_flagged=false) {
    if(!f.feasible||penalty>=10000)return std::numeric_limits<double>::infinity();
    auto d=(10+f.badness)*(10+f.badness);
    if(penalty>=0)d+=double(penalty)*penalty;
    else if(penalty>-10000)d-=double(penalty)*penalty;
    if(std::abs(int(f.fitness)-int(previous))>1)d+=10000;
    if(flagged&&previous_flagged)d+=100;
    return d;
}
}

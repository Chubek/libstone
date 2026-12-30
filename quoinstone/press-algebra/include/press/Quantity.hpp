#pragma once
#include <libbignum/BigInt.hpp>
#include <array>
#include <stdexcept>
#include <string_view>

namespace press {
using Integer=firestone::bignum::BigInt;
struct Error:std::runtime_error{using std::runtime_error::runtime_error;};
struct Exhausted:Error{using Error::Error;};
inline void require(bool b,const char* why){if(!b)throw Error(why);}
inline void bounded(bool b,const char* why){if(!b)throw Exhausted(why);}

// Exact rational physical length (or dimensionless ratio/cost). Normalized
// form, positive denominator; a resource limit is explicit, never rounding.
class Q {
    Integer n_{0},d_{1};
    void normalize(){
        require(!d_.is_zero(),"zero denominator");
        if(d_.negative()){n_=-n_;d_=-d_;}
        auto g=firestone::bignum::gcd(n_.abs(),d_);
        n_/=g;d_/=g;
        bounded(n_.bit_length()<=1024&&d_.bit_length()<=1024,"rational precision limit");
    }
public:
    Q()=default;
    Q(std::int64_t n):n_(n){}
    Q(Integer n,Integer d):n_(std::move(n)),d_(std::move(d)){normalize();}
    const Integer& numerator()const{return n_;}
    const Integer& denominator()const{return d_;}
    static Q parse(std::string_view s){
        bounded(s.size()<=620,"quantity token limit");
        auto p=s.find('/');
        if(p==s.npos)return Q(Integer(s),Integer(1));
        require(s.find('/',p+1)==s.npos,"invalid fraction");
        return Q(Integer(s.substr(0,p)),Integer(s.substr(p+1)));
    }
    std::string str()const{return n_.to_string()+(d_==Integer(1)?"":"/"+d_.to_string());}
    Q operator-()const{return Q(-n_,d_);}
    friend Q operator+(const Q&a,const Q&b){return Q(a.n_*b.d_+b.n_*a.d_,a.d_*b.d_);}
    friend Q operator-(const Q&a,const Q&b){return a+-b;}
    friend Q operator*(const Q&a,const Q&b){return Q(a.n_*b.n_,a.d_*b.d_);}
    friend Q operator/(const Q&a,const Q&b){return Q(a.n_*b.d_,a.d_*b.n_);}
    friend bool operator==(const Q&a,const Q&b){return a.n_==b.n_&&a.d_==b.d_;}
    friend bool operator!=(const Q&a,const Q&b){return !(a==b);}
    friend bool operator<(const Q&a,const Q&b){return a.n_*b.d_<b.n_*a.d_;}
    friend bool operator>(const Q&a,const Q&b){return b<a;}
    friend bool operator<=(const Q&a,const Q&b){return !(b<a);}
    friend bool operator>=(const Q&a,const Q&b){return !(a<b);}
    Q& operator+=(const Q&b){return *this=*this+b;}
};
inline Q abs(Q a){return a<Q(0)?-a:a;}
inline Q min(Q a,Q b){return a<b?a:b;}
inline Q max(Q a,Q b){return a<b?b:a;}
inline Q points(Q n){return n;} // reference unit: TeX point
inline Q inches(Q n){return n*Q(Integer(7227),Integer(100));}
inline Q big_points(Q n){return inches(n/Q(72));}
inline Q scaled_points(Q n){return n/Q(65536);}
inline Q millimeters(Q n){return inches(n*Q(Integer(5),Integer(127)));}
using Dim=Q;
struct Point{Dim x,y;};
inline bool operator==(const Point&a,const Point&b){return a.x==b.x&&a.y==b.y;}
inline Point operator+(const Point&a,const Point&b){return {a.x+b.x,a.y+b.y};}
struct Rect{
    Dim x0,y0,x1,y1;
    bool valid()const{return x0<=x1&&y0<=y1;}
};
inline bool operator==(const Rect&a,const Rect&b){return a.x0==b.x0&&a.y0==b.y0&&a.x1==b.x1&&a.y1==b.y1;}
inline Rect translate(Rect r,Point p){return {r.x0+p.x,r.y0+p.y,r.x1+p.x,r.y1+p.y};}
inline Rect hull(Rect a,Rect b){return {min(a.x0,b.x0),min(a.y0,b.y0),max(a.x1,b.x1),max(a.y1,b.y1)};}
struct Affine{
    Q a{1},b,c,d{1},tx,ty;
    Point apply(Point p)const{return {a*p.x+c*p.y+tx,b*p.x+d*p.y+ty};}
    // A(B(p)).
    Affine compose(const Affine& z)const{
        auto t=apply({z.tx,z.ty});return {a*z.a+c*z.b,b*z.a+d*z.b,a*z.c+c*z.d,b*z.c+d*z.d,t.x,t.y};
    }
    Rect bounds(Rect r)const{
        require(r.valid(),"invalid region");
        auto p=apply({r.x0,r.y0});Rect out{p.x,p.y,p.x,p.y};
        for(auto q:{Point{r.x0,r.y1},Point{r.x1,r.y0},Point{r.x1,r.y1}}){
            p=apply(q);out=hull(out,{p.x,p.y,p.x,p.y});
        }return out;
    }
};
}

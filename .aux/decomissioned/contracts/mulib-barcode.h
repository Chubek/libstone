/* ISO C11 linear barcode codec. Define MULIB_IMPL_BARCODE in one TU. */
#ifndef MULIB_BARCODE_H
#define MULIB_BARCODE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { MULIB_BARCODE_EAN8, MULIB_BARCODE_EAN13, MULIB_BARCODE_UPCA,
    MULIB_BARCODE_CODE39, MULIB_BARCODE_CODE128B, MULIB_BARCODE_CODE128C } mulib_barcode_kind;
/* 1=success; 0=invalid or insufficient capacity. No quiet zones in modules.
 * Retail encoders accept payload with or without check digit. Decoders return
 * full checked digits. Other codes accept 1..256 ASCII characters. */
int mulib_barcode_encode(mulib_barcode_kind kind,const char *text,size_t len,
    uint8_t *modules,size_t cap,size_t *written);
int mulib_barcode_decode(mulib_barcode_kind kind,const uint8_t *modules,size_t len,
    char *text,size_t cap,size_t *written);
int mulib_barcode_check_digit(const char *digits,size_t len);
/* Render a symbol to grayscale, including caller-selected quiet zones. */
int mulib_barcode_raster(const uint8_t *modules,size_t len,size_t scale,
    size_t quiet,size_t height,uint8_t *pixels,size_t stride,size_t cap);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_BARCODE) && !defined(MULIB_BARCODE_IMPLEMENTED)
#define MULIB_BARCODE_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static const char *const mbc_l[10]={"0001101","0011001","0010011","0111101","0100011","0110001","0101111","0111011","0110111","0001011"};
static const char *const mbc_g[10]={"0100111","0110011","0011011","0100001","0011101","0111001","0000101","0010001","0001001","0010111"};
static const char *const mbc_par[10]={"LLLLLL","LLGLGG","LLGGLG","LLGGGL","LGLLGG","LGGLLG","LGGGLL","LGLGLG","LGLGGL","LGGLGL"};
static const char mbc_39chars[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-. $/+%*";
static const unsigned mbc_39bits[]={0x034,0x121,0x061,0x160,0x031,0x130,0x070,0x025,0x124,0x064,0x109,0x049,0x148,0x019,0x118,0x058,0x00d,0x10c,0x04c,0x01c,0x103,0x043,0x142,0x013,0x112,0x052,0x007,0x106,0x046,0x016,0x181,0x0c1,0x1c0,0x091,0x190,0x0d0,0x085,0x184,0x0c4,0x0a8,0x0a2,0x08a,0x02a,0x094};
static const char *const mbc_128[]={
"212222","222122","222221","121223","121322","131222","122213","122312","132212","221213","221312","231212","112232","122132","122231","113222","123122","123221","223211","221132","221231","213212","223112","312131","311222","321122","321221","312212","322112","322211","212123","212321","232121","111323","131123","131321","112313","132113","132311","211313","231113","231311","112133","112331","132131","113123","113321","133121","313121","211331","231131","213113","213311","213131","311123","311321","331121","312113","312311","332111","314111","221411","431111","111224","111422","121124","121421","141122","141221","112214","112412","122114","122411","142112","142211","241211","221114","413111","241112","134111","111242","121142","121241","114212","124112","124211","411212","421112","421211","212141","214121","412121","111143","111341","131141","114113","114311","411113","411311","113141","114131","311141","411131","211412","211214","211232","2331112"};
int mulib_barcode_check_digit(const char *s,size_t n){unsigned sum=0,w=3;if(!s||!n)return -1;while(n){unsigned d=(unsigned)(unsigned char)s[--n]-'0';if(d>9)return -1;sum=(sum+w*d)%10;w=4-w;}return (int)((10-sum)%10);}
static void mbc_bits(uint8_t *o,size_t *p,const char *s,int inv){while(*s)o[(*p)++]=(uint8_t)((*s++=='1')^inv);}
static void mbc_widths(uint8_t *o,size_t *p,const char *s){unsigned bit=1;while(*s){int n=*s++-'0';while(n--)o[(*p)++]=(uint8_t)bit;bit^=1;}}
static void mbc_c39(uint8_t *o,size_t *p,unsigned code){for(unsigned i=0;i<9;i++){unsigned n=(code&(1u<<(8-i)))?2:1;while(n--)o[(*p)++]=(uint8_t)(!(i&1));}}
static int mbc_eq(const uint8_t *m,const char *s,int inv){while(*s)if(*m++!=(uint8_t)((*s++=='1')^inv))return 0;return 1;}
static int mbc_digit(const uint8_t *m,const char *const *tab,int inv){for(int i=0;i<10;i++)if(mbc_eq(m,tab[i],inv))return i;return -1;}
int mulib_barcode_encode(mulib_barcode_kind k,const char *s,size_t n,uint8_t *o,size_t cap,size_t *written){uint8_t tmp[4096];size_t p=0;if(!s||!o||!written||!n||n>256)return 0;
 if(k<=MULIB_BARCODE_UPCA&&k>=MULIB_BARCODE_EAN8){char d[14];size_t total=k==MULIB_BARCODE_EAN8?8:k==MULIB_BARCODE_UPCA?12:13, left=total==8?4:6;int c;if(n!=total&&n!=total-1)return 0;c=mulib_barcode_check_digit(s,total-1);if(c<0||(n==total&&s[n-1]!='0'+c))return 0;memcpy(d,s,total-1);d[total-1]=(char)('0'+c);if(k==MULIB_BARCODE_UPCA){memmove(d+1,d,12);d[0]='0';total=13;}size_t start=total==13?1:0;mbc_bits(tmp,&p,"101",0);for(size_t i=0;i<left;i++){int v=d[start+i]-'0';mbc_bits(tmp,&p,total==13&&mbc_par[d[0]-'0'][i]=='G'?mbc_g[v]:mbc_l[v],0);}mbc_bits(tmp,&p,"01010",0);for(size_t i=start+left;i<total;i++)mbc_bits(tmp,&p,mbc_l[d[i]-'0'],1);mbc_bits(tmp,&p,"101",0);
 }else if(k==MULIB_BARCODE_CODE39){mbc_c39(tmp,&p,mbc_39bits[43]);for(size_t i=0;i<n;i++){const char *q=s[i]?strchr(mbc_39chars,s[i]):NULL;if(!q||*q=='*')return 0;tmp[p++]=0;mbc_c39(tmp,&p,mbc_39bits[q-mbc_39chars]);}tmp[p++]=0;mbc_c39(tmp,&p,mbc_39bits[43]);
 }else if(k==MULIB_BARCODE_CODE128B||k==MULIB_BARCODE_CODE128C){unsigned start=k==MULIB_BARCODE_CODE128B?104:105,sum=start,idx=1;mbc_widths(tmp,&p,mbc_128[start]);if(k==MULIB_BARCODE_CODE128C&&(n&1))return 0;for(size_t i=0;i<n;){unsigned v;if(k==MULIB_BARCODE_CODE128B){unsigned ch=(unsigned char)s[i++];if(ch<32||ch>127)return 0;v=ch-32;}else{unsigned a=(unsigned)(unsigned char)s[i++]-'0',b=(unsigned)(unsigned char)s[i++]-'0';if(a>9||b>9)return 0;v=10*a+b;}sum=(sum+idx++*v)%103;mbc_widths(tmp,&p,mbc_128[v]);}mbc_widths(tmp,&p,mbc_128[sum]);mbc_widths(tmp,&p,mbc_128[106]);
 }else return 0;if(cap<p)return 0;memcpy(o,tmp,p);*written=p;return 1;}
static int mbc_matchwidth(const uint8_t *m,size_t n,const char *w){size_t p=0;unsigned bit=1;while(*w){int count=*w++-'0';while(count--){if(p>=n||m[p++]!=bit)return 0;}bit^=1;}return p==n;}
static int mbc_read128(const uint8_t *m){for(int i=0;i<106;i++)if(mbc_matchwidth(m,11,mbc_128[i]))return i;return -1;}
static int mbc_read39(const uint8_t *m){uint8_t t[12];for(int i=0;i<44;i++){size_t p=0;mbc_c39(t,&p,mbc_39bits[i]);if(p==12&&!memcmp(m,t,12))return i;}return -1;}
int mulib_barcode_decode(mulib_barcode_kind k,const uint8_t *m,size_t n,char *out,size_t cap,size_t *written){char t[257];size_t p=0;if(!m||!out||!written||!n||n>4096)return 0;for(size_t i=0;i<n;i++)if(m[i]>1)return 0;
 if(k>=MULIB_BARCODE_EAN8&&k<=MULIB_BARCODE_UPCA){size_t left=k==MULIB_BARCODE_EAN8?4:6;char parity[7]={0};if(n!=11+14*left||!mbc_eq(m,"101",0)||!mbc_eq(m+3+7*left,"01010",0)||!mbc_eq(m+n-3,"101",0))return 0;if(left==6)p=1;for(size_t i=0;i<left;i++){int d=mbc_digit(m+3+7*i,mbc_l,0);parity[i]='L';if(d<0&&left==6){d=mbc_digit(m+3+7*i,mbc_g,0);parity[i]='G';}if(d<0)return 0;t[p++]=(char)('0'+d);}if(left==6){int first=-1;for(int i=0;i<10;i++)if(!strcmp(parity,mbc_par[i]))first=i;if(first<0||(k==MULIB_BARCODE_UPCA&&first!=0))return 0;t[0]=(char)('0'+first);}for(size_t i=0;i<left;i++){int d=mbc_digit(m+8+7*left+7*i,mbc_l,1);if(d<0)return 0;t[p++]=(char)('0'+d);}if(mulib_barcode_check_digit(t,p-1)!=t[p-1]-'0')return 0;if(k==MULIB_BARCODE_UPCA){memmove(t,t+1,--p);}
 }else if(k==MULIB_BARCODE_CODE39){if(n<38||(n+1)%13||mbc_read39(m)!=43||mbc_read39(m+n-12)!=43)return 0;for(size_t i=12;i<n-12;i+=13){if(m[i]!=0)return 0;if(i+1==n-12)break;int d=mbc_read39(m+i+1);if(d<0||d==43||p==256)return 0;t[p++]=mbc_39chars[d];}
 }else if(k==MULIB_BARCODE_CODE128B||k==MULIB_BARCODE_CODE128C){if(n<46||(n-13)%11||!mbc_matchwidth(m+n-13,13,mbc_128[106]))return 0;int start=k==MULIB_BARCODE_CODE128B?104:105;if(mbc_read128(m)!=start)return 0;size_t words=(n-13)/11;unsigned sum=(unsigned)start;for(size_t i=1;i+1<words;i++){int v=mbc_read128(m+11*i);if(v<0||v>(k==MULIB_BARCODE_CODE128B?95:99))return 0;sum=(sum+(unsigned)i*(unsigned)v)%103;if(k==MULIB_BARCODE_CODE128B){if(p==256)return 0;t[p++]=(char)(v+32);}else{if(p>254)return 0;t[p++]=(char)('0'+v/10);t[p++]=(char)('0'+v%10);}}if(mbc_read128(m+11*(words-1))!=(int)sum)return 0;
 }else return 0;if(!p||cap<=p)return 0;memcpy(out,t,p);out[p]=0;*written=p;return 1;}
int mulib_barcode_raster(const uint8_t *m,size_t n,size_t scale,size_t quiet,size_t h,uint8_t *o,size_t stride,size_t cap){if(!m||!o||!n||!scale||!h||quiet>(SIZE_MAX-n)/2)return 0;size_t w=n+2*quiet;if(w>SIZE_MAX/scale)return 0;w*=scale;if(stride<w||h>cap/stride)return 0;for(size_t i=0;i<n;i++)if(m[i]>1)return 0;for(size_t y=0;y<h;y++){uint8_t *row=o+y*stride;memset(row,255,w);for(size_t i=0;i<n;i++)if(m[i])memset(row+(quiet+i)*scale,0,scale);}return 1;}
#ifdef __cplusplus
}
#endif
#endif

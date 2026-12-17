/* ISO C11 QR Model 2 codec; define MULIB_IMPL_QRCODE in one TU. */
#ifndef MULIB_QRCODE_H
#define MULIB_QRCODE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_QR_MAX_SIDE 177
#define MULIB_QR_MAX_MODULES (177u*177u)
#define MULIB_QR_MAX_BYTES 2953
/* Levels are ordered L,M,Q,H. Version=0 chooses smallest; mask=-1 chooses
 * lowest penalty. Grid is row-major, black=1, no quiet zone. */
typedef enum { MULIB_QR_L, MULIB_QR_M, MULIB_QR_Q, MULIB_QR_H } mulib_qr_level;
int mulib_qr_encode(const uint8_t *data,size_t len,int version,mulib_qr_level level,
    int mask,uint8_t *grid,size_t cap,int *side);
/* Decodes byte, numeric and alphanumeric segments in an oriented ideal grid.
 * Corrects symbol errors per RS block. Returns byte length, no NUL appended. */
int mulib_qr_decode(const uint8_t *grid,int side,uint8_t *data,size_t cap,size_t *len);
int mulib_qr_raster(const uint8_t *grid,int side,size_t scale,size_t quiet,
    uint8_t *pixels,size_t stride,size_t cap);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_QRCODE) && !defined(MULIB_QRCODE_IMPLEMENTED)
#define MULIB_QRCODE_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
/* ISO/IEC 18004 Model 2 block counts, total and data codewords per group.
 * Rows version 1..40, levels L,M,Q,H. */
static const uint8_t mqr_blocks[40][4][6]={
 {{1,26,19,0,0,0},{1,26,16,0,0,0},{1,26,13,0,0,0},{1,26,9,0,0,0}},
 {{1,44,34,0,0,0},{1,44,28,0,0,0},{1,44,22,0,0,0},{1,44,16,0,0,0}},
 {{1,70,55,0,0,0},{1,70,44,0,0,0},{2,35,17,0,0,0},{2,35,13,0,0,0}},
 {{1,100,80,0,0,0},{2,50,32,0,0,0},{2,50,24,0,0,0},{4,25,9,0,0,0}},
 {{1,134,108,0,0,0},{2,67,43,0,0,0},{2,33,15,2,34,16},{2,33,11,2,34,12}},
 {{2,86,68,0,0,0},{4,43,27,0,0,0},{4,43,19,0,0,0},{4,43,15,0,0,0}},
 {{2,98,78,0,0,0},{4,49,31,0,0,0},{2,32,14,4,33,15},{4,39,13,1,40,14}},
 {{2,121,97,0,0,0},{2,60,38,2,61,39},{4,40,18,2,41,19},{4,40,14,2,41,15}},
 {{2,146,116,0,0,0},{3,58,36,2,59,37},{4,36,16,4,37,17},{4,36,12,4,37,13}},
 {{2,86,68,2,87,69},{4,69,43,1,70,44},{6,43,19,2,44,20},{6,43,15,2,44,16}},
 {{4,101,81,0,0,0},{1,80,50,4,81,51},{4,50,22,4,51,23},{3,36,12,8,37,13}},
 {{2,116,92,2,117,93},{6,58,36,2,59,37},{4,46,20,6,47,21},{7,42,14,4,43,15}},
 {{4,133,107,0,0,0},{8,59,37,1,60,38},{8,44,20,4,45,21},{12,33,11,4,34,12}},
 {{3,145,115,1,146,116},{4,64,40,5,65,41},{11,36,16,5,37,17},{11,36,12,5,37,13}},
 {{5,109,87,1,110,88},{5,65,41,5,66,42},{5,54,24,7,55,25},{11,36,12,7,37,13}},
 {{5,122,98,1,123,99},{7,73,45,3,74,46},{15,43,19,2,44,20},{3,45,15,13,46,16}},
 {{1,135,107,5,136,108},{10,74,46,1,75,47},{1,50,22,15,51,23},{2,42,14,17,43,15}},
 {{5,150,120,1,151,121},{9,69,43,4,70,44},{17,50,22,1,51,23},{2,42,14,19,43,15}},
 {{3,141,113,4,142,114},{3,70,44,11,71,45},{17,47,21,4,48,22},{9,39,13,16,40,14}},
 {{3,135,107,5,136,108},{3,67,41,13,68,42},{15,54,24,5,55,25},{15,43,15,10,44,16}},
 {{4,144,116,4,145,117},{17,68,42,0,0,0},{17,50,22,6,51,23},{19,46,16,6,47,17}},
 {{2,139,111,7,140,112},{17,74,46,0,0,0},{7,54,24,16,55,25},{34,37,13,0,0,0}},
 {{4,151,121,5,152,122},{4,75,47,14,76,48},{11,54,24,14,55,25},{16,45,15,14,46,16}},
 {{6,147,117,4,148,118},{6,73,45,14,74,46},{11,54,24,16,55,25},{30,46,16,2,47,17}},
 {{8,132,106,4,133,107},{8,75,47,13,76,48},{7,54,24,22,55,25},{22,45,15,13,46,16}},
 {{10,142,114,2,143,115},{19,74,46,4,75,47},{28,50,22,6,51,23},{33,46,16,4,47,17}},
 {{8,152,122,4,153,123},{22,73,45,3,74,46},{8,53,23,26,54,24},{12,45,15,28,46,16}},
 {{3,147,117,10,148,118},{3,73,45,23,74,46},{4,54,24,31,55,25},{11,45,15,31,46,16}},
 {{7,146,116,7,147,117},{21,73,45,7,74,46},{1,53,23,37,54,24},{19,45,15,26,46,16}},
 {{5,145,115,10,146,116},{19,75,47,10,76,48},{15,54,24,25,55,25},{23,45,15,25,46,16}},
 {{13,145,115,3,146,116},{2,74,46,29,75,47},{42,54,24,1,55,25},{23,45,15,28,46,16}},
 {{17,145,115,0,0,0},{10,74,46,23,75,47},{10,54,24,35,55,25},{19,45,15,35,46,16}},
 {{17,145,115,1,146,116},{14,74,46,21,75,47},{29,54,24,19,55,25},{11,45,15,46,46,16}},
 {{13,145,115,6,146,116},{14,74,46,23,75,47},{44,54,24,7,55,25},{59,46,16,1,47,17}},
 {{12,151,121,7,152,122},{12,75,47,26,76,48},{39,54,24,14,55,25},{22,45,15,41,46,16}},
 {{6,151,121,14,152,122},{6,75,47,34,76,48},{46,54,24,10,55,25},{2,45,15,64,46,16}},
 {{17,152,122,4,153,123},{29,74,46,14,75,47},{49,54,24,10,55,25},{24,45,15,46,46,16}},
 {{4,152,122,18,153,123},{13,74,46,32,75,47},{48,54,24,14,55,25},{42,45,15,32,46,16}},
 {{20,147,117,4,148,118},{40,75,47,7,76,48},{43,54,24,22,55,25},{10,45,15,67,46,16}},
 {{19,148,118,6,149,119},{18,75,47,31,76,48},{34,54,24,34,55,25},{20,45,15,61,46,16}},
};
static uint8_t mqr_mul(uint8_t a,uint8_t b){unsigned p=0,x=a;while(b){if(b&1)p^=x;b>>=1;x<<=1;if(x&256)x^=0x11d;}return (uint8_t)p;}
static uint8_t mqr_pow(uint8_t a,unsigned n){uint8_t r=1;while(n){if(n&1)r=mqr_mul(r,a);a=mqr_mul(a,a);n>>=1;}return r;}
static uint8_t mqr_div(uint8_t a,uint8_t b){return mqr_mul(a,mqr_pow(b,254));}
static void mqr_rs(const uint8_t *d,int n,uint8_t *ecc,int k){uint8_t gen[31]={1};uint8_t a=1;for(int i=0;i<k;i++){for(int j=i+1;j>0;j--)gen[j]^=mqr_mul(gen[j-1],a);a=mqr_mul(a,2);}memset(ecc,0,(size_t)k);for(int i=0;i<n;i++){uint8_t f=d[i]^ecc[0];memmove(ecc,ecc+1,(size_t)k-1);ecc[k-1]=0;for(int j=0;j<k;j++)ecc[j]^=mqr_mul(gen[j+1],f);}}
static int mqr_synd(const uint8_t *d,int n,int k,uint8_t *s){int nz=0;uint8_t x=1;for(int i=0;i<k;i++){uint8_t v=0;for(int j=0;j<n;j++)v=mqr_mul(v,x)^d[j];s[i]=v;nz|=v;x=mqr_mul(x,2);}return nz;}
/* Berlekamp-Massey, Chien search, then solve the small Vandermonde system. */
static int mqr_correct(uint8_t *d,int n,int k){uint8_t s[30],c[31]={1},b[31]={1},tmp[31],mat[15][16],x[15];int pos[15],l=0,m=1,found=0;uint8_t prev=1;if(!mqr_synd(d,n,k,s))return 1;
 for(int i=0;i<k;i++){uint8_t delta=s[i];for(int j=1;j<=l;j++)delta^=mqr_mul(c[j],s[i-j]);if(!delta){m++;continue;}memcpy(tmp,c,sizeof c);uint8_t f=mqr_div(delta,prev);for(int j=0;j+m<=k;j++)c[j+m]^=mqr_mul(f,b[j]);if(2*l<=i){l=i+1-l;memcpy(b,tmp,sizeof b);prev=delta;m=1;}else m++;}if(l<1||2*l>k||l>15)return 0;
 for(int i=0;i<n;i++){uint8_t z=mqr_pow(2,(unsigned)(255-(n-1-i))),v=c[l];for(int j=l-1;j>=0;j--)v=mqr_mul(v,z)^c[j];if(!v){if(found==l)return 0;pos[found]=i;x[found++]=mqr_pow(2,(unsigned)(n-1-i));}}if(found!=l)return 0;
 for(int i=0;i<l;i++){for(int j=0;j<l;j++)mat[i][j]=mqr_pow(x[j],(unsigned)i);mat[i][l]=s[i];}for(int i=0;i<l;i++){int p=i;while(p<l&&!mat[p][i])p++;if(p==l)return 0;for(int j=i;j<=l;j++){uint8_t q=mat[i][j];mat[i][j]=mat[p][j];mat[p][j]=q;}uint8_t div=mat[i][i];for(int j=i;j<=l;j++)mat[i][j]=mqr_div(mat[i][j],div);for(int r=0;r<l;r++)if(r!=i){uint8_t f=mat[r][i];for(int j=i;j<=l;j++)mat[r][j]^=mqr_mul(f,mat[i][j]);}}
 for(int i=0;i<l;i++){d[pos[i]]^=mat[i][l];}return !mqr_synd(d,n,k,s);}
static int mqr_capacity(int v,int lev){const uint8_t *b=mqr_blocks[v-1][lev];return b[0]*b[2]+b[3]*b[5];}
static int mqr_total(int v,int lev){const uint8_t *b=mqr_blocks[v-1][lev];return b[0]*b[1]+b[3]*b[4];}
/* Blocks are contiguous in a scratch array. Interleave columns of the data
 * portions, then columns of the equally long parity portions. */
static int mqr_interleave(int v,int lev,uint8_t *data,uint8_t *words,int decode){const uint8_t *spec=mqr_blocks[v-1][lev];uint8_t buf[3706];int start[81],sz[81],ds[81],nb=0,at=0,dpos=0,p=0,maxd=0,k=spec[1]-spec[2];for(int g=0;g<2;g++)for(int j=0;j<spec[3*g];j++){start[nb]=at;sz[nb]=spec[3*g+1];ds[nb]=spec[3*g+2];if(ds[nb]>maxd)maxd=ds[nb];if(!decode){memcpy(buf+at,data+dpos,(size_t)ds[nb]);mqr_rs(buf+at,ds[nb],buf+at+ds[nb],k);}dpos+=ds[nb];at+=sz[nb];nb++;}for(int j=0;j<maxd;j++)for(int i=0;i<nb;i++)if(j<ds[i]){int ix=start[i]+j;if(decode)buf[ix]=words[p++];else words[p++]=buf[ix];}for(int j=0;j<k;j++)for(int i=0;i<nb;i++){int ix=start[i]+ds[i]+j;if(decode)buf[ix]=words[p++];else words[p++]=buf[ix];}if(decode){dpos=0;for(int i=0;i<nb;i++){if(!mqr_correct(buf+start[i],sz[i],k))return 0;memcpy(data+dpos,buf+start[i],(size_t)ds[i]);dpos+=ds[i];}}return 1;}
static void mqr_put(uint8_t *d,int *p,unsigned v,int n){for(int i=n-1;i>=0;i--){d[*p/8]|=(uint8_t)(((v>>i)&1u)<<(7-*p%8));(*p)++;}}
static int mqr_get(const uint8_t *d,int *p,int lim,int n,unsigned *v){if(n>lim-*p)return 0;*v=0;while(n--){*v=(*v<<1)|((d[*p/8]>>(7-*p%8))&1u);(*p)++;}return 1;}
static void mqr_set(uint8_t *a,uint8_t *r,int n,int x,int y,int bit){if(x>=0&&y>=0&&x<n&&y<n){a[y*n+x]=(uint8_t)bit;r[y*n+x]=1;}}
static int mqr_abs(int x){return x<0?-x:x;}
static void mqr_finder(uint8_t *a,uint8_t *r,int n,int x,int y){for(int dy=-4;dy<=4;dy++)for(int dx=-4;dx<=4;dx++){int d=mqr_abs(dx)>mqr_abs(dy)?mqr_abs(dx):mqr_abs(dy);mqr_set(a,r,n,x+dx,y+dy,d!=2&&d!=4);}}
static unsigned mqr_format(int lev,int mask){static const int map[]={1,0,3,2};unsigned v=(unsigned)(map[lev]*8+mask),r=v;for(int i=0;i<10;i++)r=(r<<1)^((r>>9)*0x537u);return ((v<<10)|r)^0x5412u;}
static void mqr_fcoord(int n,int i,int copy,int *x,int *y){if(!copy){*x=8;*y=i;if(i==6||i==7)*y=i+1;else if(i==8){*x=7;*y=8;}else if(i>=9){*x=14-i;*y=8;}}else if(i<8){*x=n-1-i;*y=8;}else{*x=8;*y=n-15+i;}}
static void mqr_fmt(uint8_t *a,uint8_t *r,int n,int lev,int mask){unsigned f=mqr_format(lev,mask);for(int copy=0;copy<2;copy++)for(int i=0;i<15;i++){int x,y;mqr_fcoord(n,i,copy,&x,&y);mqr_set(a,r,n,x,y,(f>>i)&1u);}mqr_set(a,r,n,8,n-8,1);}
static void mqr_patterns(uint8_t *a,uint8_t *r,int v){int n=17+4*v;memset(a,0,(size_t)n*n);memset(r,0,(size_t)n*n);for(int i=0;i<n;i++){mqr_set(a,r,n,6,i,!(i&1));mqr_set(a,r,n,i,6,!(i&1));}mqr_finder(a,r,n,3,3);mqr_finder(a,r,n,n-4,3);mqr_finder(a,r,n,3,n-4);if(v>=2){int count=v/7+2,step=v==32?26:((v*4+count*2+1)/(count*2-2))*2;int p[7];p[0]=6;for(int i=count-1,j=n-7;i>=1;i--,j-=step)p[i]=j;for(int y=0;y<count;y++)for(int x=0;x<count;x++){if((x==0&&(y==0||y==count-1))||(x==count-1&&y==0))continue;for(int dy=-2;dy<=2;dy++)for(int dx=-2;dx<=2;dx++){int d=mqr_abs(dx)>mqr_abs(dy)?mqr_abs(dx):mqr_abs(dy);mqr_set(a,r,n,p[x]+dx,p[y]+dy,d!=1);}}}mqr_fmt(a,r,n,0,0);if(v>=7){unsigned rem=(unsigned)v;for(int i=0;i<12;i++)rem=(rem<<1)^((rem>>11)*0x1f25u);unsigned bits=((unsigned)v<<12)|rem;for(int i=0;i<18;i++){int x=n-11+i%3,y=i/3;int b=(bits>>i)&1u;mqr_set(a,r,n,x,y,b);mqr_set(a,r,n,y,x,b);}}}
static int mqr_mask(int m,int x,int y){switch(m){case 0:return (x+y)%2==0;case 1:return y%2==0;case 2:return x%3==0;case 3:return (x+y)%3==0;case 4:return (y/2+x/3)%2==0;case 5:return (x*y%2+x*y%3)==0;case 6:return (x*y%2+x*y%3)%2==0;default:return ((x+y)%2+x*y%3)%2==0;}}
static void mqr_place(uint8_t *a,const uint8_t *r,int n,uint8_t *w,int total,int mask,int read){int p=0;if(read)memset(w,0,(size_t)total);for(int right=n-1;right>=1;right-=2){if(right==6)right=5;for(int k=0;k<n;k++){int y=((right+1)&2)?k:n-1-k;for(int j=0;j<2;j++){int x=right-j,ix=y*n+x;if(r[ix])continue;int m=mqr_mask(mask,x,y);if(read){if(p<total*8)w[p/8]|=(uint8_t)((a[ix]^m)<<(7-p%8));}else{int bit=p<total*8?((w[p/8]>>(7-p%8))&1):0;a[ix]=(uint8_t)(bit^m);}p++;}}}}
static int mqr_penalty(const uint8_t *a,int n){int p=0,black=0;for(int i=0;i<n;i++)for(int j=0;j<n;j++){black+=a[i*n+j];if(i&&j&&a[i*n+j]==a[(i-1)*n+j]&&a[i*n+j]==a[i*n+j-1]&&a[i*n+j]==a[(i-1)*n+j-1])p+=3;}for(int axis=0;axis<2;axis++)for(int i=0;i<n;i++){int run=0,last=-1;unsigned bits=0;for(int j=0;j<n;j++){int b=axis?a[j*n+i]:a[i*n+j];if(b==last){if(++run==5)p+=3;else if(run>5)p++;}else{run=1;last=b;}bits=((bits<<1)|(unsigned)b)&2047u;if(j>=10&&(bits==0x05d||bits==0x5d0))p+=40;}}p+=10*(mqr_abs(black*20-n*n*10)/(n*n));return p;}
int mulib_qr_encode(const uint8_t *data,size_t len,int v,mulib_qr_level level,int mask,uint8_t *grid,size_t cap,int *side){uint8_t d[2956]={0},w[3706],a[MULIB_QR_MAX_MODULES],r[MULIB_QR_MAX_MODULES];int p=0;if((len&&!data)||!grid||!side||len>MULIB_QR_MAX_BYTES||v<0||v>40||level<0||level>3||mask< -1||mask>7)return 0;if(!v){for(v=1;v<=40;v++)if((v>=10||len<=255)&&4+(v<10?8:16)+8*len<=(size_t)mqr_capacity(v,level)*8)break;}if(v>40||(! (v>=10||len<=255)))return 0;int dc=mqr_capacity(v,level),total=mqr_total(v,level),n=17+4*v;if(cap<(size_t)n*n||4+(v<10?8:16)+8*len>(size_t)dc*8)return 0;mqr_put(d,&p,4,4);mqr_put(d,&p,(unsigned)len,v<10?8:16);for(size_t i=0;i<len;i++)mqr_put(d,&p,data[i],8);p+=dc*8-p<4?dc*8-p:4;p=(p+7)&~7;for(int i=p/8,j=0;i<dc;i++,j++)d[i]=(uint8_t)(j%2?0x11:0xec);mqr_interleave(v,level,d,w,0);int best=2147483647;for(int m=0;m<8;m++){if(mask>=0&&m!=mask)continue;mqr_patterns(a,r,v);mqr_fmt(a,r,n,level,m);mqr_place(a,r,n,w,total,m,0);int score=mqr_penalty(a,n);if(score<best){memcpy(grid,a,(size_t)n*n);best=score;}}*side=n;return 1;}
static int mqr_hamming(unsigned x){int n=0;while(x){x&=x-1;n++;}return n;}
static int mqr_readfmt(const uint8_t *a,int n,int *lev,int *mask){unsigned f[2]={0,0};int winner=-1;for(int c=0;c<2;c++)for(int i=0;i<15;i++){int x,y;mqr_fcoord(n,i,c,&x,&y);f[c]|=(unsigned)a[y*n+x]<<i;}for(int c=0;c<2;c++){int found=-1;for(int l=0;l<4;l++)for(int m=0;m<8;m++)if(mqr_hamming(f[c]^mqr_format(l,m))<=3)found=l*8+m;if(found>=0){if(winner>=0&&winner!=found)return 0;winner=found;}}if(winner<0)return 0;*lev=winner/8;*mask=winner%8;return 1;}
int mulib_qr_decode(const uint8_t *grid,int n,uint8_t *data,size_t cap,size_t *len){uint8_t a[MULIB_QR_MAX_MODULES],r[MULIB_QR_MAX_MODULES],d[2956],w[3706],out[7089];int lev,mask,p=0;size_t z=0;static const char alnum[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";if(!grid||!data||!len||n<21||n>177||(n-17)%4)return 0;int v=(n-17)/4;for(int i=0;i<n*n;i++)if(grid[i]>1)return 0;if(!mqr_readfmt(grid,n,&lev,&mask))return 0;mqr_patterns(a,r,v);memcpy(a,grid,(size_t)n*n);mqr_place(a,r,n,w,mqr_total(v,lev),mask,1);if(!mqr_interleave(v,lev,d,w,1))return 0;int lim=mqr_capacity(v,lev)*8;while(p+4<=lim){unsigned mode,count,bits;if(!mqr_get(d,&p,lim,4,&mode))return 0;if(mode==0)break;if(mode==4)bits=v<10?8:16;else if(mode==1)bits=v<10?10:v<27?12:14;else if(mode==2)bits=v<10?9:v<27?11:13;else return 0;if(!mqr_get(d,&p,lim,(int)bits,&count)||count>sizeof(out)-z)return 0;while(count){unsigned val;int take=mode==4?1:mode==1?(count>=3?3:(int)count):(count>=2?2:1);int nb=mode==4?8:mode==1?(take==3?10:take==2?7:4):(take==2?11:6);if(!mqr_get(d,&p,lim,nb,&val))return 0;if(mode==4)out[z++]=(uint8_t)val;else if(mode==1){unsigned max=take==3?1000:take==2?100:10;if(val>=max)return 0;for(int j=take-1;j>=0;j--){out[z+j]=(uint8_t)('0'+val%10);val/=10;}z+=(size_t)take;}else{if(val>=(unsigned)(take==2?2025:45))return 0;if(take==2)out[z++]=(uint8_t)alnum[val/45];out[z++]=(uint8_t)alnum[val%45];}count-=(unsigned)take;}}if(z>cap)return 0;memcpy(data,out,z);*len=z;return 1;}
int mulib_qr_raster(const uint8_t *a,int n,size_t scale,size_t quiet,uint8_t *o,size_t stride,size_t cap){if(!a||!o||n<21||n>177||(n-17)%4||!scale||quiet>(SIZE_MAX-(size_t)n)/2)return 0;size_t w=(size_t)n+2*quiet;if(w>SIZE_MAX/scale)return 0;w*=scale;if(stride<w||w>cap/stride)return 0;for(int i=0;i<n*n;i++)if(a[i]>1)return 0;for(size_t y=0;y<w;y++){uint8_t *row=o+y*stride;memset(row,255,w);if(y/scale<quiet||y/scale>=quiet+(size_t)n)continue;for(int x=0;x<n;x++)if(a[(y/scale-quiet)*(size_t)n+(size_t)x])memset(row+(quiet+(size_t)x)*scale,0,scale);}return 1;}
#ifdef __cplusplus
}
#endif
#endif

/* ISO C11 RFID/NFC data-link helpers. Define MULIB_IMPL_RFID in one TU. */
#ifndef MULIB_RFID_H
#define MULIB_RFID_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { MULIB_RFID_CRC_A, MULIB_RFID_CRC_B, MULIB_RFID_CRC_15693 } mulib_rfid_crc_kind;
/* CRC wire order is low byte first. Returns 1 or 0 for invalid arguments. */
int mulib_rfid_crc(mulib_rfid_crc_kind kind,const uint8_t *bytes,size_t n,uint16_t *out);
int mulib_rfid_crc_check(mulib_rfid_crc_kind kind,const uint8_t *frame,size_t n);
/* ISO 14443-A UID: complete cascade blocks (4 data bytes + BCC),
 * with one SAK byte per level (already CRC-verified by transport). */
int mulib_rfid_uid_a(const uint8_t *blocks,const uint8_t *sak,size_t levels,uint8_t uid[10],size_t *len);
/* ISO 15693 inventory, no AFI, one slot; mask bits in wire order, LSB first. */
int mulib_rfid_v_inventory(const uint8_t *mask,unsigned bits,uint8_t *frame,size_t cap,size_t *len);
/* Inventory response includes CRC, UID returned in conventional MSB-first order. */
int mulib_rfid_v_inventory_response(const uint8_t *frame,size_t n,uint8_t uid[8],uint8_t *dsfid);
/* LF EM4100: normalized 64-bit frame, one byte per bit, MSB first. */
int mulib_rfid_em4100_decode(const uint8_t bits[64],uint8_t id[5]);
/* EPC SGTIN-96: numeric fields, partition specifies decimal digit widths.
 * This is a data-format codec, not a tag programmer. */
typedef struct { uint8_t filter,partition; uint32_t item_reference; uint64_t company_prefix,serial; } mulib_rfid_sgtin96;
int mulib_rfid_sgtin96_encode(const mulib_rfid_sgtin96 *epc,uint8_t bytes[12]);
int mulib_rfid_sgtin96_decode(const uint8_t bytes[12],mulib_rfid_sgtin96 *epc);
/* Nonchunked NFC Data Exchange Format (NDEF). Views borrow input storage. */
typedef struct { uint8_t tnf,first,last; const uint8_t *type,*id,*payload; size_t type_len,id_len,payload_len; } mulib_rfid_ndef_record;
int mulib_rfid_ndef_next(const uint8_t *message,size_t n,size_t *offset,mulib_rfid_ndef_record *record);
int mulib_rfid_ndef_write(const mulib_rfid_ndef_record *record,uint8_t *out,size_t cap,size_t *len);
/* Locate first NDEF TLV in Type 2/5 data area (not including capability container). */
int mulib_rfid_ndef_tlv(const uint8_t *bytes,size_t n,const uint8_t **message,size_t *len);
/* NDEF well-known Text record view; encoding is 0=UTF-8, 1=UTF-16. */
int mulib_rfid_ndef_text(const mulib_rfid_ndef_record *r,const uint8_t **lang,size_t *lang_len,const uint8_t **text,size_t *text_len,int *utf16);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RFID) && !defined(MULIB_RFID_IMPLEMENTED)
#define MULIB_RFID_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_rfid_crc(mulib_rfid_crc_kind kind,const uint8_t *p,size_t n,uint16_t *out){if(kind<MULIB_RFID_CRC_A||kind>MULIB_RFID_CRC_15693||(!p&&n)||!out)return 0;uint16_t c=kind==MULIB_RFID_CRC_A?0x6363:0xffff;for(size_t i=0;i<n;i++){c^=p[i];for(int j=0;j<8;j++)c=(uint16_t)((c>>1)^((c&1)?0x8408:0));}*out=kind==MULIB_RFID_CRC_A?c:(uint16_t)~c;return 1;}
int mulib_rfid_crc_check(mulib_rfid_crc_kind k,const uint8_t *p,size_t n){uint16_t c;if(!p||n<2||!mulib_rfid_crc(k,p,n-2,&c))return 0;return p[n-2]==(uint8_t)c&&p[n-1]==(uint8_t)(c>>8);}
int mulib_rfid_uid_a(const uint8_t *b,const uint8_t *sak,size_t levels,uint8_t uid[10],size_t *len){uint8_t t[10];size_t p=0;if(!b||!sak||!uid||!len||levels<1||levels>3)return 0;for(size_t i=0;i<levels;i++){const uint8_t *q=b+5*i;int more=i+1<levels;if((q[0]^q[1]^q[2]^q[3])!=q[4]||!!(sak[i]&4)!=more)return 0;if(more){if(q[0]!=0x88)return 0;memcpy(t+p,q+1,3);p+=3;}else{if(q[0]==0x88)return 0;memcpy(t+p,q,4);p+=4;}}memcpy(uid,t,p);*len=p;return 1;}
int mulib_rfid_v_inventory(const uint8_t *mask,unsigned bits,uint8_t *out,size_t cap,size_t *len){uint8_t t[13]={0x26,0x01,0};uint16_t c;if(bits>64||(!mask&&bits)||!out||!len)return 0;size_t n=(bits+7)/8,p=3+n;if(cap<p+2)return 0;t[2]=(uint8_t)bits;if(n)memcpy(t+3,mask,n);if(bits%8)t[p-1]&=(uint8_t)((1u<<(bits%8))-1);mulib_rfid_crc(MULIB_RFID_CRC_15693,t,p,&c);t[p++]=(uint8_t)c;t[p++]=(uint8_t)(c>>8);memcpy(out,t,p);*len=p;return 1;}
int mulib_rfid_v_inventory_response(const uint8_t *f,size_t n,uint8_t uid[8],uint8_t *dsfid){if(!f||!uid||!dsfid||n!=12||(f[0]&1)||!mulib_rfid_crc_check(MULIB_RFID_CRC_15693,f,n))return 0;uint8_t t[8];for(int i=0;i<8;i++)t[i]=f[9-i];*dsfid=f[1];memcpy(uid,t,8);return 1;}
int mulib_rfid_em4100_decode(const uint8_t b[64],uint8_t id[5]){uint8_t t[5]={0},col[4]={0};if(!b||!id)return 0;for(int i=0;i<64;i++)if(b[i]>1)return 0;for(int i=0;i<9;i++)if(!b[i])return 0;for(int r=0;r<10;r++){unsigned d=0,p=0;for(int j=0;j<4;j++){unsigned v=b[9+5*r+j];p^=v;col[j]^=(uint8_t)v;d=(d<<1)|v;}if(p!=b[13+5*r])return 0;t[r/2]|=(uint8_t)(d<<(r%2?0:4));}for(int j=0;j<4;j++)if(col[j]!=b[59+j])return 0;if(b[63])return 0;memcpy(id,t,5);return 1;}
static const unsigned mr_cpbits[7]={40,37,34,30,27,24,20};
static const unsigned mr_itbits[7]={4,7,10,14,17,20,24};
static const uint64_t mr_cplimit[7]={UINT64_C(1000000000000),UINT64_C(100000000000),UINT64_C(10000000000),UINT64_C(1000000000),UINT64_C(100000000),UINT64_C(10000000),UINT64_C(1000000)};
static const uint32_t mr_itlimit[7]={10,100,1000,10000,100000,1000000,10000000};
static int mr_valid(const mulib_rfid_sgtin96 *e){return e&&e->partition<7&&e->filter<8&&e->company_prefix<mr_cplimit[e->partition]&&e->item_reference<mr_itlimit[e->partition]&&e->serial<(UINT64_C(1)<<38);}
static void mr_put(uint8_t *b,unsigned *p,uint64_t v,unsigned n){while(n){--n;b[*p/8]|=(uint8_t)(((v>>n)&1)<<(7-*p%8));(*p)++;}}
static uint64_t mr_get(const uint8_t *b,unsigned *p,unsigned n){uint64_t v=0;while(n--){v=(v<<1)|((b[*p/8]>>(7-*p%8))&1);(*p)++;}return v;}
int mulib_rfid_sgtin96_encode(const mulib_rfid_sgtin96 *e,uint8_t b[12]){uint8_t t[12]={0};unsigned p=0;if(!b||!mr_valid(e))return 0;mr_put(t,&p,0x30,8);mr_put(t,&p,e->filter,3);mr_put(t,&p,e->partition,3);mr_put(t,&p,e->company_prefix,mr_cpbits[e->partition]);mr_put(t,&p,e->item_reference,mr_itbits[e->partition]);mr_put(t,&p,e->serial,38);memcpy(b,t,12);return 1;}
int mulib_rfid_sgtin96_decode(const uint8_t b[12],mulib_rfid_sgtin96 *e){mulib_rfid_sgtin96 t;unsigned p=0;if(!b||!e||mr_get(b,&p,8)!=0x30)return 0;t.filter=(uint8_t)mr_get(b,&p,3);t.partition=(uint8_t)mr_get(b,&p,3);if(t.partition>6)return 0;t.company_prefix=mr_get(b,&p,mr_cpbits[t.partition]);t.item_reference=(uint32_t)mr_get(b,&p,mr_itbits[t.partition]);t.serial=mr_get(b,&p,38);if(!mr_valid(&t))return 0;*e=t;return 1;}
static int mr_ndef_valid(const mulib_rfid_ndef_record *r){if(!r||r->tnf>5||r->first>1||r->last>1||r->type_len>255||r->id_len>255||r->payload_len>UINT32_MAX||(!r->type&&r->type_len)||(!r->id&&r->id_len)||(!r->payload&&r->payload_len))return 0;if(r->tnf==0)return !r->type_len&&!r->id_len&&!r->payload_len;if(r->tnf==5)return !r->type_len;return r->type_len!=0;}
int mulib_rfid_ndef_next(const uint8_t *m,size_t n,size_t *offset,mulib_rfid_ndef_record *r){mulib_rfid_ndef_record t;size_t p,tl,il=0,pl;unsigned h;if(!m||!offset||!r||*offset>n)return 0;p=*offset;if(n-p<2)return 0;h=m[p++];tl=m[p++];if((h&0x20)||!!(h&0x80)!=(*offset==0))return 0;if(h&0x10){if(n-p<1)return 0;pl=m[p++];}else{if(n-p<4)return 0;pl=((uint32_t)m[p]<<24)|((uint32_t)m[p+1]<<16)|((uint32_t)m[p+2]<<8)|m[p+3];p+=4;}if(h&8){if(n-p<1)return 0;il=m[p++];}if(tl>n-p)return 0;t.type=m+p;p+=tl;if(il>n-p)return 0;t.id=m+p;p+=il;if(pl>n-p)return 0;t.payload=m+p;p+=pl;t.tnf=(uint8_t)(h&7);t.first=(uint8_t)!!(h&128);t.last=(uint8_t)!!(h&64);t.type_len=tl;t.id_len=il;t.payload_len=pl;if(!mr_ndef_valid(&t)||t.last!=(p==n))return 0;*r=t;*offset=p;return 1;}
int mulib_rfid_ndef_write(const mulib_rfid_ndef_record *r,uint8_t *o,size_t cap,size_t *len){if(!o||!len||!mr_ndef_valid(r))return 0;size_t p=0,head=2+(r->payload_len<=255?1:4)+(r->id_len?1:0);if(head>cap||r->type_len>cap-head||r->id_len>cap-head-r->type_len||r->payload_len>cap-head-r->type_len-r->id_len)return 0;o[p++]=(uint8_t)((r->first?128:0)|(r->last?64:0)|(r->payload_len<=255?16:0)|(r->id_len?8:0)|r->tnf);o[p++]=(uint8_t)r->type_len;if(r->payload_len<=255)o[p++]=(uint8_t)r->payload_len;else for(int i=3;i>=0;i--)o[p++]=(uint8_t)(r->payload_len>>(8*i));if(r->id_len)o[p++]=(uint8_t)r->id_len;if(r->type_len)memcpy(o+p,r->type,r->type_len);p+=r->type_len;if(r->id_len)memcpy(o+p,r->id,r->id_len);p+=r->id_len;if(r->payload_len)memcpy(o+p,r->payload,r->payload_len);p+=r->payload_len;*len=p;return 1;}
int mulib_rfid_ndef_tlv(const uint8_t *b,size_t n,const uint8_t **msg,size_t *len){if(!b||!msg||!len)return 0;size_t p=0;while(p<n){unsigned t=b[p++];if(t==0)continue;if(t==0xfe||p==n)return 0;size_t l=b[p++];if(l==255){if(n-p<2)return 0;l=(size_t)b[p]*256+b[p+1];p+=2;if(l<255)return 0;}if(l>n-p)return 0;if(t==3){*msg=b+p;*len=l;return 1;}p+=l;}return 0;}
int mulib_rfid_ndef_text(const mulib_rfid_ndef_record *r,const uint8_t **lang,size_t *ll,const uint8_t **text,size_t *tl,int *utf16){if(!r||!lang||!ll||!text||!tl||!utf16||r->tnf!=1||r->type_len!=1||!r->type||r->type[0]!='T'||!r->payload||!r->payload_len)return 0;unsigned status=r->payload[0],n=status&63;if((status&64)||!n||n>r->payload_len-1)return 0;*lang=r->payload+1;*ll=n;*text=r->payload+1+n;*tl=r->payload_len-1-n;*utf16=!!(status&128);return 1;}
#ifdef __cplusplus
}
#endif
#endif

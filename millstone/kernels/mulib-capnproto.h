/** @file mulib-capnproto.h
 * @brief Unpacked Cap'n Proto segment framing and near-pointer views.
 * Structs, primitive/pointer lists, composite struct lists and text views.
 * Far/capability pointers, packed transport and full graph verification not
 * supported. Caller selects segment and schema; views borrow input.
 */
#ifndef MULIB_CAPNPROTO_H
#define MULIB_CAPNPROTO_H
#include "mulib-schemawire.h"

typedef struct mulib_capnproto_segment { const unsigned char *data; size_t words; } mulib_capnproto_segment_t;
typedef struct mulib_capnproto_struct {
    mulib_capnproto_segment_t segment;
    size_t word;
    uint16_t data_words,pointer_words;
    int is_null;
} mulib_capnproto_struct_t;
typedef struct mulib_capnproto_list {
    mulib_capnproto_segment_t segment;
    size_t word, element_count;
    unsigned element_size;
    uint16_t data_words,pointer_words;
    int is_null;
} mulib_capnproto_list_t;
static inline int mulib_capnproto_message_read(mulib_schemawire_reader_t *r,mulib_capnproto_segment_t *segments,size_t capacity,size_t *count)
{
    if(!r||!segments||!count) return 0;
    mulib_schemawire_reader_t c=*r; uint64_t k,n; size_t total=0;
    if(!mulib_schemawire_uint_read(&c,4,0,&k)||k>=512||k>=capacity) return 0;
    size_t cnt=(size_t)k+1;
    size_t table=c.offset;
    for(size_t i=0;i<cnt;i++) {
        if(!mulib_schemawire_uint_read(&c,4,0,&n)||n>(SIZE_MAX-total)/8||(!i&&!n)) return 0;
        total+=(size_t)n*8;
    }
    if(!(cnt&1)&&!mulib_schemawire_uint_read(&c,4,0,&n)) return 0;
    if(!mulib_schemawire_can_read(&c,total)) return 0;
    size_t data_start=c.offset; c.offset+=total;
    mulib_schemawire_reader_t lengths=*r; lengths.offset=table;
    for(size_t i=0;i<cnt;i++) {
        if(!mulib_schemawire_uint_read(&lengths,4,0,&n)) return 0;
        segments[i].data=r->data+data_start; segments[i].words=(size_t)n; data_start+=(size_t)n*8;
    }
    *r=c; *count=cnt; return 1;
}
/** Write framed segments from prebuilt word-aligned byte arrays. */
static inline int mulib_capnproto_message_write(mulib_schemawire_writer_t *w,const mulib_capnproto_segment_t *segments,size_t count)
{
    if(!segments||!count||count>512||!segments[0].words) return 0;
    size_t total=4*(1+count+((count&1)?0:1));
    for(size_t i=0;i<count;i++) {
        if((!segments[i].data&&segments[i].words)||segments[i].words>UINT32_MAX||
           segments[i].words>(SIZE_MAX-total)/8) return 0;
        total+=segments[i].words*8;
    }
    if(!mulib_schemawire_can_write(w,total)) return 0;
    mulib_schemawire_uint_write(w,4,0,count-1);
    for(size_t i=0;i<count;i++) mulib_schemawire_uint_write(w,4,0,segments[i].words);
    if(!(count&1)) mulib_schemawire_uint_write(w,4,0,0);
    for(size_t i=0;i<count;i++) mulib_schemawire_put(w,segments[i].data,segments[i].words*8);
    return 1;
}
static inline int mulib_capnproto_word(mulib_capnproto_segment_t s,size_t word,uint64_t *out)
{
    if(word>=s.words||s.words>SIZE_MAX/8) return 0;
    mulib_schemawire_reader_t r={s.data,s.words*8,word*8};
    return mulib_schemawire_uint_read(&r,8,0,out);
}
static inline int mulib_capnproto_target_(size_t ptr,size_t words,uint64_t raw,size_t *out)
{
    if(!out||ptr>=words) return 0;
    ptr++;
    uint64_t delta=(raw>>2)&UINT64_C(0x3fffffff);
    if(delta&UINT64_C(0x20000000)) {
        uint64_t magnitude=UINT64_C(0x40000000)-delta;
        if(magnitude>ptr) return 0;
        *out=ptr-(size_t)magnitude;
    } else {
        if(delta>words-ptr) return 0;
        *out=ptr+(size_t)delta;
    }
    return 1;
}
static inline int mulib_capnproto_struct_read(mulib_capnproto_segment_t s,size_t ptr,mulib_capnproto_struct_t *out)
{
    uint64_t raw; size_t target;
    if(!out||!mulib_capnproto_word(s,ptr,&raw)||(raw&3)||
       !mulib_capnproto_target_(ptr,s.words,raw,&target)) return 0;
    uint16_t d=(uint16_t)(raw>>32),p=(uint16_t)(raw>>48);
    if((size_t)d+(size_t)p>s.words-target) return 0;
    mulib_capnproto_struct_t v={s,target,d,p,!raw}; *out=v; return 1;
}
static inline int mulib_capnproto_struct_uint(const mulib_capnproto_struct_t *s,size_t offset,unsigned width,uint64_t *out)
{
    if(!s||!out||s->segment.words>SIZE_MAX/8||s->word>s->segment.words||
       s->data_words>s->segment.words-s->word||offset>(size_t)s->data_words*8||
       !width||width>8||width>(size_t)s->data_words*8-offset) return 0;
    mulib_schemawire_reader_t r={s->segment.data,s->segment.words*8,s->word*8+offset};
    return mulib_schemawire_uint_read(&r,width,0,out);
}
/** Read the stored bit at a data-section bit offset (before default XOR). */
static inline int mulib_capnproto_struct_bit(const mulib_capnproto_struct_t *s,size_t offset,int *out)
{
    uint64_t byte;
    if(!out||!mulib_capnproto_struct_uint(s,offset/8,1,&byte)) return 0;
    *out=(int)((byte>>(offset%8))&1); return 1;
}
/** Return pointer word address; absent field is signaled as failure.
 * Schema defaults XOR'ed by caller. */
static inline int mulib_capnproto_struct_pointer(const mulib_capnproto_struct_t *s,unsigned field,size_t *word)
{
    if(!s||!word||field>=s->pointer_words||s->word>s->segment.words||
       (size_t)s->data_words+(size_t)s->pointer_words>s->segment.words-s->word) return 0;
    *word=s->word+s->data_words+field; return 1;
}
static inline int mulib_capnproto_list_read(mulib_capnproto_segment_t s,size_t ptr,mulib_capnproto_list_t *out)
{
    uint64_t raw; size_t target;
    if(!out||!mulib_capnproto_word(s,ptr,&raw)) return 0;
    if(!raw) { mulib_capnproto_list_t v={s,ptr+1,0,0,0,0,1}; *out=v; return 1; }
    if((raw&3)!=1||!mulib_capnproto_target_(ptr,s.words,raw,&target)) return 0;
    unsigned sz=(unsigned)((raw>>32)&7); size_t n=(size_t)(raw>>35),words=0;
    uint16_t d=0,p=0;
    switch(sz) {
    case 0: break;
    case 1: words=n/64+!!(n%64); break;
    case 2: words=n/8+!!(n%8); break;
    case 3: words=n/4+!!(n%4); break;
    case 4: words=n/2+!!(n%2); break;
    case 5: case 6: words=n; break;
    case 7: {
        uint64_t tag;
        if(!mulib_capnproto_word(s,target,&tag)||(tag&3)) return 0;
        target++;
        words=n; n=(size_t)((tag>>2)&UINT64_C(0x3fffffff));
        d=(uint16_t)(tag>>32); p=(uint16_t)(tag>>48);
        size_t stride=(size_t)d+(size_t)p;
        /* Noncanonical encoders can reserve more words than the elements use. */
        if(stride && n>words/stride) return 0;
        break;
    }
    default: return 0;
    }
    if(words>s.words-target) return 0;
    mulib_capnproto_list_t v={s,target,n,sz,d,p,0}; *out=v; return 1;
}
static inline int mulib_capnproto_list_uint(const mulib_capnproto_list_t *l,size_t index,uint64_t *out)
{
    if(!l||!out||index>=l->element_count||l->element_size>5||
       l->segment.words>SIZE_MAX/8||l->word>l->segment.words) return 0;
    if(!l->element_size) { *out=0; return 1; }
    size_t start=l->word*8;
    if(l->element_size==1) {
        size_t i=index/8;
        if(i>=l->segment.words*8-start||!l->segment.data) return 0;
        *out=(l->segment.data[start+i]>>(index%8))&1; return 1;
    }
    unsigned width=1u<<(l->element_size-2);
    if(index>(SIZE_MAX-start)/width) return 0;
    mulib_schemawire_reader_t r={l->segment.data,l->segment.words*8,start+index*width};
    return mulib_schemawire_uint_read(&r,width,0,out);
}
/** Return the address (word index) of an element of a pointer list. */
static inline int mulib_capnproto_list_pointer(const mulib_capnproto_list_t *l,size_t index,size_t *word)
{
    if(!l||!word||l->element_size!=6||index>=l->element_count||l->word>l->segment.words||
       index>=l->segment.words-l->word) return 0;
    *word=l->word+index; return 1;
}
static inline int mulib_capnproto_list_struct(const mulib_capnproto_list_t *l,size_t index,mulib_capnproto_struct_t *out)
{
    if(!l||!out||l->element_size!=7||index>=l->element_count||l->word>l->segment.words) return 0;
    size_t stride=(size_t)l->data_words+(size_t)l->pointer_words;
    if(stride && (index> (l->segment.words-l->word)/stride ||
       stride>l->segment.words-l->word-index*stride)) return 0;
    mulib_capnproto_struct_t v={l->segment,l->word+index*stride,l->data_words,l->pointer_words,0}; *out=v; return 1;
}
static inline int mulib_capnproto_list_text(const mulib_capnproto_list_t *l,int text,mulib_schemawire_span_t *out)
{
    if(!l||!out||l->element_size!=2||l->segment.words>SIZE_MAX/8||
       l->word>l->segment.words||l->element_count>(l->segment.words-l->word)*8||
       (!l->segment.data&&l->segment.words)) return 0;
    const unsigned char *p=l->segment.data?l->segment.data+l->word*8:NULL;
    size_t n=l->element_count;
    if(text) { if(!n||p[n-1]||!mulib_schemawire_utf8(p,n-1)) return 0; --n; }
    out->data=p; out->length=n; return 1;
}
/** Near-pointer words for a preallocated segment. Relative offset in words
 * measured from the end of the pointer cell. */
static inline int mulib_capnproto_struct_pointer_word(int32_t relative,uint16_t data_words,uint16_t pointer_words,uint64_t *out)
{
    if(!out||relative<-(INT32_C(1)<<29)||relative>((INT32_C(1)<<29)-1)) return 0;
    /* Empty struct needs nonzero pointer representation: offset -1. */
    if(!data_words&&!pointer_words&&!relative) relative=-1;
    *out=((uint64_t)((uint32_t)relative&0x3fffffffu)<<2)|((uint64_t)data_words<<32)|((uint64_t)pointer_words<<48);
    return 1;
}
static inline int mulib_capnproto_list_pointer_word(int32_t relative,unsigned element_size,uint32_t count,uint64_t *out)
{
    if(!out||relative<-(INT32_C(1)<<29)||relative>((INT32_C(1)<<29)-1)||element_size>7||count>0x1fffffffu) return 0;
    *out=1|((uint64_t)((uint32_t)relative&0x3fffffffu)<<2)|((uint64_t)element_size<<32)|((uint64_t)count<<35); return 1;
}
/** Tag immediately preceding inline-composite elements. Count here is
 * the number of elements, unlike the word count in their list pointer. */
static inline int mulib_capnproto_composite_tag_word(uint32_t count,uint16_t data_words,uint16_t pointer_words,uint64_t *out)
{
    if(!out||count>0x3fffffffu) return 0;
    *out=((uint64_t)count<<2)|((uint64_t)data_words<<32)|((uint64_t)pointer_words<<48);
    return 1;
}
#endif

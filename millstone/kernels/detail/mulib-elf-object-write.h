#ifndef MULIB_DETAIL_ELF_OBJECT_WRITE_H
#define MULIB_DETAIL_ELF_OBJECT_WRITE_H
#include "../mulib-objmodel.h"
#include "../mulib-binalign.h"
#include "../mulib-binlayout.h"
#include <stdlib.h>

/* Internal checked little-endian ET_REL serializer, ELF32/ELF64 RELA.
 * Caller-provided capacity, output unmodified on failure. */
typedef struct {
    uint32_t name,type,link,info;
    uint64_t flags,off,size,align,ent;
    const unsigned char *data;
} mulib_detail_elf_sh;
static inline void mulib_detail_elf_put(unsigned char *p,unsigned width,uint64_t v) {
    for(unsigned i=0;i<width;i++)p[i]=(unsigned char)(v>>(i*8));
}
static inline int mulib_detail_elf_str(unsigned char *p,size_t cap,size_t *n,const char *s,uint32_t *off) {
    size_t z=strlen(s)+1;
    if(*n>cap||z>cap-*n||*n>UINT32_MAX||z>UINT32_MAX-*n)return 0;
    *off=(uint32_t)*n;memcpy(p+*n,s,z);*n+=z;return 1;
}
static inline int mulib_detail_elf_write(const mulib_objmodel *m,unsigned bits,unsigned char *out,size_t cap,size_t *used) {
    if(!out||!used||!mulib_objmodel_valid(m)||m->target.format!=1||m->target.be||
       m->target.bits!=bits||(bits!=32&&bits!=64)||m->ns>30000||m->ny>UINT32_MAX-1)return 0;
    unsigned w=bits/8,eh=bits==64?64:52,shsize=bits==64?64:40,
             symsize=bits==64?24:16,relsize=3*w;
    size_t nrsec=0;
    for(size_t i=0;i<m->ns;i++){
        const mulib_objsection *s=m->sections+i;
        if(s->size!=s->memory&&s->size!=0)return 0;
        for(size_t j=0;j<m->nr;j++)if(m->relocs[j].section==i){
            if(!s->size)return 0;
            nrsec++;break;
        }
    }
    size_t nsec=1+m->ns+nrsec+3;
    if(nsec>=0xff00||m->ny+1>SIZE_MAX/symsize||m->nr>SIZE_MAX/relsize)return 0;
    size_t st=m->ns+nrsec+1,strings=st+1,names=st+2;
    int ok=0;
    unsigned char *tmp=(unsigned char *)calloc(cap?cap:1,1);
    mulib_detail_elf_sh *sh=(mulib_detail_elf_sh *)calloc(nsec,sizeof *sh);
    unsigned char *str=(unsigned char *)calloc(cap?cap:1,1),*shstr=(unsigned char *)calloc(cap?cap:1,1);
    uint32_t *ids=(uint32_t *)calloc(m->ny?m->ny:1,sizeof *ids);
    size_t sn=1,hn=1,relidx=m->ns+1,first=1,next=0,nameoff=1;
    uint64_t pos=eh,aligned=0;
    if(!tmp||!sh||!str||!shstr||!ids||cap<eh)goto done;
    for(size_t i=0;i<m->ns;i++){
        const mulib_objsection *s=m->sections+i;mulib_detail_elf_sh *h=sh+i+1;
        if(!mulib_detail_elf_str(shstr,cap,&hn,s->name,&h->name))goto done;
        h->type=s->size?1:8;h->flags=s->flags;h->size=s->memory;h->align=s->align;h->data=s->data;
        size_t count=0;for(size_t j=0;j<m->nr;j++)if(m->relocs[j].section==i)count++;
        if(count){
            mulib_detail_elf_sh *r=sh+relidx++;
            if(strlen(s->name)>SIZE_MAX-6)goto done;
            size_t len=strlen(s->name)+6;
            char *label=(char *)malloc(len);if(!label)goto done;
            snprintf(label,len,".rela%s",s->name);
            int good=mulib_detail_elf_str(shstr,cap,&hn,label,&r->name);free(label);if(!good)goto done;
            r->type=4;r->flags=0x40;r->size=count*relsize;r->align=w;r->ent=relsize;r->link=(uint32_t)st;r->info=(uint32_t)i+1;
        }
    }
    for(size_t i=0;i<m->ny;i++)if(m->symbols[i].binding==4)ids[i]=(uint32_t)first++;
    next=first;for(size_t i=0;i<m->ny;i++)if(m->symbols[i].binding!=4)ids[i]=(uint32_t)next++;
    sh[st].type=2;sh[st].link=(uint32_t)strings;sh[st].info=(uint32_t)first;sh[st].ent=symsize;sh[st].align=w;sh[st].size=(m->ny+1)*symsize;
    sh[strings].type=3;sh[strings].align=1;sh[names].type=3;sh[names].align=1;
    if(!mulib_detail_elf_str(shstr,cap,&hn,".symtab",&sh[st].name)||
       !mulib_detail_elf_str(shstr,cap,&hn,".strtab",&sh[strings].name)||
       !mulib_detail_elf_str(shstr,cap,&hn,".shstrtab",&sh[names].name))goto done;
    /* Reserve the exact symbol-name strings now. */
    for(size_t i=0;i<m->ny;i++){uint32_t off;if(!mulib_detail_elf_str(str,cap,&sn,m->symbols[i].name,&off))goto done;}
    sh[strings].size=sn;sh[strings].data=str;sh[names].size=hn;sh[names].data=shstr;
    for(size_t i=1;i<nsec;i++){
        mulib_detail_elf_sh *h=sh+i;
        if(!mulib_binalign_up(pos,h->align,&aligned)||aligned>cap||
            (h->type!=8&&h->size>cap-aligned))goto done;
        h->off=aligned;pos=aligned+(h->type==8?0:h->size);
        if(h->data&&h->type!=8)memcpy(tmp+h->off,h->data,(size_t)h->size);
        if(bits==32&&(h->size>UINT32_MAX||h->off>UINT32_MAX||h->flags>UINT32_MAX||h->align>UINT32_MAX))goto done;
    }
    if(!mulib_binalign_up(pos,w,&aligned)||aligned>cap||nsec>(cap-aligned)/shsize||
       (bits==32&&aligned>UINT32_MAX))goto done;
    for(size_t i=0;i<m->ny;i++){
        const mulib_objsymbol *s=m->symbols+i;unsigned char *p=tmp+sh[st].off+(size_t)ids[i]*symsize;
        unsigned bind=s->binding==4?0:s->binding==1?2:1;
        uint16_t sec=s->section==SIZE_MAX?(s->binding==2?0xfff2:0):(uint16_t)(s->section+1);
        if(bits==32&&(s->value>UINT32_MAX||s->size>UINT32_MAX))goto done;
        mulib_detail_elf_put(p,4,nameoff);nameoff+=strlen(s->name)+1;
        if(bits==64){p[4]=(unsigned char)(bind<<4);p[5]=(unsigned char)s->visibility;mulib_detail_elf_put(p+6,2,sec);mulib_detail_elf_put(p+8,8,s->value);mulib_detail_elf_put(p+16,8,s->size);}
        else{mulib_detail_elf_put(p+4,4,s->value);mulib_detail_elf_put(p+8,4,s->size);p[12]=(unsigned char)(bind<<4);p[13]=(unsigned char)s->visibility;mulib_detail_elf_put(p+14,2,sec);}
    }
    for(size_t i=m->ns+1;i<st;i++){
        size_t k=0;
        for(size_t j=0;j<m->nr;j++){
            const mulib_objreloc *r=m->relocs+j;if(r->section+1!=sh[i].info)continue;
            if(bits==32&&(r->type>255||ids[r->symbol]>0xffffff||r->offset>UINT32_MAX||r->addend<INT32_MIN||r->addend>INT32_MAX))goto done;
            uint64_t info=bits==64?((uint64_t)ids[r->symbol]<<32)|r->type:((uint64_t)ids[r->symbol]<<8)|r->type;
            unsigned char *p=tmp+sh[i].off+k++*relsize;
            mulib_detail_elf_put(p,w,r->offset);mulib_detail_elf_put(p+w,w,info);mulib_detail_elf_put(p+2*w,w,(uint64_t)r->addend);
        }
    }
    memcpy(tmp,"\177ELF",4);tmp[4]=bits==64?2:1;tmp[5]=1;tmp[6]=1;
    mulib_detail_elf_put(tmp+16,2,1);mulib_detail_elf_put(tmp+18,2,m->target.machine);
    mulib_detail_elf_put(tmp+20,4,1);mulib_detail_elf_put(tmp+(bits==64?40:32),w,aligned);
    mulib_detail_elf_put(tmp+(bits==64?52:40),2,eh);
    mulib_detail_elf_put(tmp+(bits==64?58:46),2,shsize);
    mulib_detail_elf_put(tmp+(bits==64?60:48),2,nsec);
    mulib_detail_elf_put(tmp+(bits==64?62:50),2,names);
    for(size_t i=1;i<nsec;i++){
        unsigned char *p=tmp+aligned+i*shsize;mulib_detail_elf_sh *h=sh+i;
        mulib_detail_elf_put(p,4,h->name);mulib_detail_elf_put(p+4,4,h->type);
        mulib_detail_elf_put(p+8,w,h->flags);
        mulib_detail_elf_put(p+8+2*w,w,h->off);mulib_detail_elf_put(p+8+3*w,w,h->size);
        mulib_detail_elf_put(p+8+4*w,4,h->link);mulib_detail_elf_put(p+12+4*w,4,h->info);
        mulib_detail_elf_put(p+16+4*w,w,h->align);mulib_detail_elf_put(p+16+5*w,w,h->ent);
    }
    *used=(size_t)aligned+nsec*shsize;memcpy(out,tmp,*used);ok=1;
done:
    free(tmp);free(sh);free(str);free(shstr);free(ids);return ok;
}
#endif

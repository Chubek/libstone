/* Internal adapter, included by mulib-yantlr-stdlib.h after compiler helpers. */
#ifndef MULIB_YANTLR_FLOW_H
#define MULIB_YANTLR_FLOW_H
#include "y1-flow.h"
/* Use the public YANTLR value API; no access to the evaluator internals. */
typedef const mulib_yantlr_value_t y1f_val;
static int y1f_u32(y1f_val *v,uint32_t *out) {
 double x=mulib_yantlr_numeric(v);
 if(mulib_yantlr_typeof(v)!=MULIB_YANTLR_NUMBER||x<0||x>UINT32_MAX||floor(x)!=x)return 0;
 *out=(uint32_t)x;return 1;
}
static int y1f_field(y1f_val *v,const char *name,uint32_t def,uint32_t *out) {
 y1f_val *x=mulib_yantlr_member(v,name);if(!x){*out=def;return 1;}return y1f_u32(x,out);
}
static int y1f_fail(mulib_yantlr_run_t *r,const char *msg,size_t row) {
 char b[192];snprintf(b,sizeof b,"flow: %s (row %zu)",msg,row);
 return mulib_yantlr_fail(r,MULIB_YANTLR_TYPE,b);
}
static int y1f_load(mulib_yantlr_run_t *r,y1f_val *spec,y1f_program *p,y1f_ins **owned) {
 uint32_t regs,mem,args;size_t i,j,n,bad=0;y1f_ins *code;
 y1f_val *rows=mulib_yantlr_member(spec,"code");n=mulib_yantlr_size(rows);
 if(mulib_yantlr_typeof(spec)!=MULIB_YANTLR_RECORD||mulib_yantlr_typeof(rows)!=MULIB_YANTLR_ARRAY||
    !n||n>Y1F_MAX_ROWS||!y1f_field(spec,"registers",0,&regs)||!y1f_field(spec,"memory",0,&mem)||
    !y1f_field(spec,"arguments",0,&args))return y1f_fail(r,"expected bounded code and register/memory/argument counts",0);
 code=calloc(n,sizeof *code);if(!code)return mulib_yantlr_fail(r,MULIB_YANTLR_MEMORY,"flow: allocation failed");
 for(i=0;i<n;++i){
  y1f_val *row=mulib_yantlr_at(rows,i);size_t len;const char *name=mulib_yantlr_text(mulib_yantlr_at(row,0),&len);
  uint32_t x[3]={0,0,0};
  if(mulib_yantlr_typeof(row)!=MULIB_YANTLR_ARRAY||!name||memchr(name,0,len))goto invalid;
  for(j=0;j<Y1F_COUNT&&strcmp(name,y1f_names[j]);++j){}
  if(j==Y1F_COUNT||mulib_yantlr_size(row)!=y1f_arity[j]+1u)goto invalid;
  for(size_t k=0;k<y1f_arity[j];++k)if(!y1f_u32(mulib_yantlr_at(row,k+1),&x[k]))goto invalid;
  code[i]=(y1f_ins){(uint32_t)j,x[0],x[1],x[2]};
 }
 *p=(y1f_program){code,n,regs,mem,args};
 if(!y1f_validate(p,&bad)){free(code);return y1f_fail(r,"invalid operand or control-flow target",bad);}
 *owned=code;return 1;
invalid:free(code);return y1f_fail(r,"invalid instruction",i);
}
typedef struct {mulib_yantlr_run_t *run;mulib_strbuf_t buf;size_t max;} y1f_sink;
static int y1f_sink_write(void *u,const char *s,size_t n) {
 y1f_sink *w=u;return mulib_yantlr_stdlib_append_(w->run,&w->buf,s,n,w->max);
}
static int y1f_dispatch(mulib_yantlr_run_t *r,const char *service,y1f_val *spec,
    const mulib_yantlr_stdlib_options_t *o,y1f_val **out) {
 y1f_program p;y1f_ins *code=NULL;int ok=0;*out=NULL;
 if(!y1f_load(r,spec,&p,&code))return 0;
 if(p.count>o->max_items||p.regs>o->max_items||p.mem>o->max_items||p.args>o->max_items){
  mulib_yantlr_fail(r,MULIB_YANTLR_LIMIT,"flow: provider item limit");goto done;
 }
 if(!strcmp(service,"Services[Flow]::Validate"))*out=mulib_yantlr_bool(r,1);
 else if(!strcmp(service,"Services[Flow]::Analyze")){
  unsigned char seen[Y1F_MAX_ROWS];size_t n=y1f_reach(&p,seen),j=0; y1f_val *items[Y1F_MAX_ROWS];
  const char *keys[]={"instructions","reachable","unreachable"};y1f_val *v[3];
  for(size_t i=0;i<p.count;++i)if(!seen[i]){items[j]=mulib_yantlr_number(r,(double)i);if(!items[j++])goto done;}
  v[0]=mulib_yantlr_number(r,(double)p.count);v[1]=mulib_yantlr_number(r,(double)n);v[2]=mulib_yantlr_array(r,items,j);
  if(v[0]&&v[1]&&v[2])*out=mulib_yantlr_record(r,keys,v,3);
 }else if(!strcmp(service,"Services[Flow]::C11")){
  y1f_val *v=mulib_yantlr_member(spec,"name");size_t n;const char *name=v?mulib_yantlr_text(v,&n):"module";
  y1f_sink w={r,{0},o->max_bytes};mulib_strbuf_init(&w.buf);
  if((v&&(!name||memchr(name,0,n)))||!y1f_identifier(name))mulib_yantlr_fail(r,MULIB_YANTLR_TYPE,"flow: invalid C symbol suffix");
  else if(y1f_emit_c(&p,name,y1f_sink_write,&w))*out=mulib_yantlr_string(r,w.buf.data,w.buf.length);
  mulib_strbuf_free(&w.buf);
 }else if(!strcmp(service,"Services[Flow]::Run")){
  y1f_val *input=mulib_yantlr_member(spec,"input");uint32_t argv[Y1F_MAX_SLOTS],fuel;size_t i;
  if((input&&mulib_yantlr_typeof(input)!=MULIB_YANTLR_ARRAY)||mulib_yantlr_size(input)!=p.args||
     !y1f_field(spec,"fuel",Y1F_MAX_FUEL,&fuel)||!fuel||fuel>Y1F_MAX_FUEL){y1f_fail(r,"invalid input or fuel",0);goto done;}
  for(i=0;i<p.args;++i)if(!y1f_u32(mulib_yantlr_at(input,i),argv+i)){y1f_fail(r,"invalid u32 input",i);goto done;}
  y1f_result z=y1f_run(&p,argv,p.args,fuel);
  if(z.status==Y1F_OOM){mulib_yantlr_fail(r,MULIB_YANTLR_MEMORY,"flow: allocation failed");goto done;}
  const char *status[]={"ok","bad-program","bad-args","fuel","bounds","division-by-zero","stack","memory"};
  const char *keys[]={"status","value","steps","pc"};y1f_val *v[4];
  v[0]=mulib_yantlr_string(r,status[z.status],strlen(status[z.status]));v[1]=z.status==Y1F_OK?mulib_yantlr_number(r,z.value):mulib_yantlr_null(r);
  v[2]=mulib_yantlr_number(r,(double)z.steps);v[3]=mulib_yantlr_number(r,(double)z.pc);
  if(v[0]&&v[1]&&v[2]&&v[3])*out=mulib_yantlr_record(r,keys,v,4);
 }
 ok=*out!=NULL;
done:free(code);return ok;
}
#endif

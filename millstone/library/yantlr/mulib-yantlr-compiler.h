/* Internal provider implementation included by mulib-yantlr-stdlib.h.
 * All output stays in the evaluation arena or the artifact transaction. */
#include <stdarg.h>
#include <stdio.h>
typedef const mulib_yantlr_value_t y1c_value_;
typedef struct {
  mulib_yantlr_run_t *run;
  const mulib_yantlr_stdlib_options_t *options;
  mulib_strbuf_t buf;
} y1c_writer_;

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf,2,3)))
#endif
static int y1c_write_(y1c_writer_ *w, const char *fmt, ...) {
  char text[1024];
  va_list ap;
  int n;
  va_start(ap,fmt);
  n=vsnprintf(text,sizeof text,fmt,ap);
  va_end(ap);
  if (n<0 || (size_t)n>=sizeof text)
    return mulib_yantlr_fail(w->run,MULIB_YANTLR_LIMIT,"compiler: generated line too long");
  return mulib_yantlr_stdlib_append_(w->run,&w->buf,text,(size_t)n,w->options->max_bytes);
}
static y1c_value_ *y1c_take_(y1c_writer_ *w) {
  y1c_value_ *v=mulib_yantlr_string(w->run,w->buf.data?w->buf.data:"",w->buf.length);
  mulib_strbuf_free(&w->buf);
  mulib_strbuf_init(&w->buf);
  return v;
}
static const char *y1c_text_(y1c_value_ *v) {
  size_t n;
  const char *p=mulib_yantlr_text(v,&n);
  return p && !memchr(p,0,n)?p:NULL;
}
static int y1c_id_(const char *s) {
  if (!s || !*s || strlen(s)>64 || (*s>='0' && *s<='9')) return 0;
  return strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==strlen(s);
}
static int y1c_index_(y1c_value_ *v,size_t limit,size_t *out) {
  double n=mulib_yantlr_numeric(v);
  if (mulib_yantlr_typeof(v)!=MULIB_YANTLR_NUMBER || n<0 || n>=limit || floor(n)!=n) return 0;
  *out=(size_t)n;
  return 1;
}
static y1c_value_ *y1c_str_(mulib_yantlr_run_t *r,const char *s) {
  return mulib_yantlr_string(r,s,strlen(s));
}
static int y1c_error_(y1c_writer_ *w,const char *msg) {
  return mulib_yantlr_fail(w->run,MULIB_YANTLR_TYPE,msg);
}

/* Generate a C parser or prefix lexer against the same MuLIB PEG dialect
 * used by Parse::Run. Decimal byte arrays avoid source interpolation. */
static y1c_value_ *y1c_parser_(y1c_writer_ *w,y1c_value_ *spec,const char *name,int lex) {
  size_t i,n;
  const char *src=mulib_yantlr_text(mulib_yantlr_member(spec,"grammar"),&n);
  const char *syntax=y1c_text_(mulib_yantlr_member(spec,"syntax"));
  int ebnf=syntax && !strcmp(syntax,"ebnf");
  mulib_peg_error_t error={0};
  mulib_peg_t *g;
  if ((mulib_yantlr_member(spec,"syntax") && !syntax) || !src || !n || n>w->options->max_bytes || (syntax && !ebnf && strcmp(syntax,"peg"))) {
    y1c_error_(w,"compiler: expected nonempty PEG or EBNF grammar"); return NULL;
  }
  g=ebnf?mulib_peg_compile_ebnf(src,n,&error):mulib_peg_compile(src,n,&error);
  if (!g) {
    mulib_yantlr_fail(w->run,MULIB_YANTLR_SYNTAX,error.message?error.message:"invalid grammar");
    return NULL;
  }
  mulib_peg_destroy(g);
  if (!y1c_write_(w,"#include \"mulib-peg.h\"\nint y1_%s_%s(const char *s,size_t n,mulib_parsec_result_t *r){\n"
      "static const char grammar[]={\n",name,lex?"next":"parse")) return NULL;
  for (i=0;i<n;++i)
    if (!y1c_write_(w,"(char)%u,%s",(unsigned char)src[i],i%24==23?"\n":"")) return NULL;
  if (!y1c_write_(w,"0};\nmulib_peg_error_t e={0};\nmulib_peg_t *g=mulib_peg_compile%s(grammar,sizeof grammar-1,&e);\n"
      "if(!g) return -1;\nint ok=mulib_peg_run(g,NULL,s,n,%d,NULL,r);\n"
      "mulib_peg_destroy(g);\n%sreturn ok;\n}\n",ebnf?"_ebnf":"",!lex,
      lex?"if(ok==1 && !r->consumed) return 0;\n":"")) return NULL;
  return y1c_take_(w);
}

/* Unsigned 32-bit SSA. Instruction identifiers are original row numbers.
 * Dead nodes are removed before pressure-aware dependency scheduling. */
typedef struct {
  unsigned op;
  size_t a,b,reg,uses,height;
  uint32_t imm;
  int live,scheduled;
} y1c_node_;

static int y1c_program_(y1c_writer_ *w,y1c_value_ *spec,const char *name,y1c_value_ **out) {
  static const char *const ops[]={"const","arg","add","sub","mul","and","or","xor","eq","lt"};
  static const char *const infix[]={"","","+","-","*","&","|","^","==","<"};
  static const char *const assembly[]={"","","addl","subl","imull","andl","orl","xorl"};
  static const char *const keys[]={"ir","registers","arguments","removed","folded","c11","header","vm","amd64","runtime","schedule","spills"};
  mulib_yantlr_run_t *r=w->run;
  y1c_value_ *rows=mulib_yantlr_member(spec,"program"), *fields[12]={0};
  size_t n=mulib_yantlr_size(rows),i,j,k,m=0,peak=0,args=0,folded=0,result;
  y1c_node_ *nodes;
  size_t *order,*pool,available=0;
  y1c_value_ **ir;
  int ok=0;
  if (mulib_yantlr_typeof(rows)!=MULIB_YANTLR_ARRAY || !n || n>4096 || n>w->options->max_items)
    return y1c_error_(w,"compiler: expected 1..4096 program rows");
  nodes=calloc(n,sizeof *nodes);
  order=calloc(n,sizeof *order);
  pool=calloc(n,sizeof *pool);
  ir=calloc(n,sizeof *ir);
  if (!nodes || !order || !pool || !ir) {
    mulib_yantlr_fail(r,MULIB_YANTLR_MEMORY,"compiler: allocation failed"); goto done;
  }
  for (i=0;i<n;++i) {
    y1c_node_ *p=nodes+i;
    y1c_value_ *row=mulib_yantlr_at(rows,i), *operand=mulib_yantlr_at(row,1);
    const char *op=y1c_text_(mulib_yantlr_at(row,0));
    if (!op || mulib_yantlr_typeof(row)!=MULIB_YANTLR_ARRAY) goto invalid;
    for (j=0;j<sizeof ops/sizeof *ops && strcmp(op,ops[j]);++j) {}
    if (j==sizeof ops/sizeof *ops || mulib_yantlr_size(row)!=(j<2?2u:3u)) goto invalid;
    p->op=(unsigned)j;
    if (j==0) {
      double d=mulib_yantlr_numeric(operand);
      if (mulib_yantlr_typeof(operand)!=MULIB_YANTLR_NUMBER || d<0 || d>UINT32_MAX || d!=floor(d)) goto invalid;
      p->imm=(uint32_t)d;
    } else if (j==1) {
      if (!y1c_index_(operand,4096,&k)) goto invalid;
      p->imm=(uint32_t)k;
      if (args<=k) args=k+1;
    } else {
      uint32_t x,y;
      if (!y1c_index_(operand,i,&p->a) || !y1c_index_(mulib_yantlr_at(row,2),i,&p->b)) goto invalid;
      if (nodes[p->a].op || nodes[p->b].op) continue;
      x=nodes[p->a].imm; y=nodes[p->b].imm;
      switch(j) {
        case 2: p->imm=x+y; break; case 3: p->imm=x-y; break;
        case 4: p->imm=x*y; break; case 5: p->imm=x&y; break;
        case 6: p->imm=x|y; break; case 7: p->imm=x^y; break;
        case 8: p->imm=x==y; break; default: p->imm=x<y; break;
      }
      p->op=0; ++folded;
    }
  }
  result=n-1;
  if (mulib_yantlr_member(spec,"result") && !y1c_index_(mulib_yantlr_member(spec,"result"),n,&result)) goto invalid;
  nodes[result].live=1;
  for (i=n;i--;) {
    y1c_node_ *p=nodes+i;
    if (!p->live || p->op<2) continue;
    for (j=0;j<2;++j) {
      y1c_node_ *q=nodes+(j?p->b:p->a);
      q->live=1; ++q->uses;
      if (q->height<=p->height) q->height=p->height+1;
    }
  }
  for (;;) {
    size_t best=n;
    y1c_node_ *p;
    for (i=0;i<n;++i) {
      p=nodes+i;
      if (!p->live || p->scheduled || (p->op>=2 &&
          (!nodes[p->a].scheduled || !nodes[p->b].scheduled))) continue;
      if (best==n || p->height>nodes[best].height) best=i;
    }
    if (best==n) break;
    p=nodes+best;
    if (p->op>=2) {
      if (!--nodes[p->a].uses) pool[available++]=nodes[p->a].reg;
      if (!--nodes[p->b].uses) pool[available++]=nodes[p->b].reg;
    }
    p->reg=available?pool[--available]:peak++;
    p->scheduled=1;
    order[m++]=best;
  }
  result=nodes[result].reg;
  for (i=0;i<m;++i) {
    y1c_node_ *p=nodes+order[i];
    y1c_value_ *row[]={y1c_str_(r,ops[p->op]),mulib_yantlr_number(r,(double)p->reg),
      mulib_yantlr_number(r,p->op<2?(double)p->imm:(double)nodes[p->a].reg),
      mulib_yantlr_number(r,(double)nodes[p->b].reg)};
    if (!row[0] || !row[1] || !row[2] || !row[3] ||
        !(ir[i]=mulib_yantlr_array(r,row,p->op<2?3:4))) goto done;
  }
  fields[0]=mulib_yantlr_array(r,ir,m);
  for (i=0;i<m;++i)
    if (!(ir[i]=mulib_yantlr_number(r,(double)order[i]))) goto done;
  fields[10]=mulib_yantlr_array(r,ir,m);
  fields[11]=mulib_yantlr_number(r,peak>6?(double)(peak-6):0);
  fields[1]=mulib_yantlr_number(r,(double)peak);
  fields[2]=mulib_yantlr_number(r,(double)args);
  fields[3]=mulib_yantlr_number(r,(double)(n-m));
  fields[4]=mulib_yantlr_number(r,(double)folded);
#define Y1C_WRITE(...) do { if (!y1c_write_(w,__VA_ARGS__)) goto done; } while (0)
  Y1C_WRITE("#include <stdint.h>\nuint32_t y1_%s(const uint32_t *a){\nuint32_t v[%zu]; (void)a;\n",name,peak);
  for (i=0;i<m;++i) {
    y1c_node_ *p=nodes+order[i];
    if (!p->op) Y1C_WRITE("v[%zu]=%uu;\n",p->reg,(unsigned)p->imm);
    else if (p->op==1) Y1C_WRITE("v[%zu]=a[%u];\n",p->reg,(unsigned)p->imm);
    else Y1C_WRITE("v[%zu]=v[%zu]%sv[%zu];\n",p->reg,nodes[p->a].reg,infix[p->op],nodes[p->b].reg);
  }
  Y1C_WRITE("return v[%zu];\n}\n",result);
  fields[5]=y1c_take_(w);
  Y1C_WRITE("#include <stdint.h>\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n"
            "uint32_t y1_%s(const uint32_t *);\nuint32_t y1_%s_vm(const uint32_t *);\n"
            "#include <stddef.h>\nint y1_%s_run(const uint32_t *,size_t,uint32_t *);\n"
            "#ifdef __cplusplus\n}\n#endif\n",name,name,name);
  fields[6]=y1c_take_(w);
  Y1C_WRITE("#include <stdint.h>\nuint32_t y1_%s_vm(const uint32_t *a){\n"
            "static const uint32_t code[][4]={\n",name);
  for (i=0;i<m;++i) {
    y1c_node_ *p=nodes+order[i];
    Y1C_WRITE("{%u,%zu,%uu,%zu},\n",p->op,p->reg,
      (unsigned)(p->op<2?p->imm:nodes[p->a].reg),p->op<2?0:nodes[p->b].reg);
  }
  Y1C_WRITE("};\nuint32_t v[%zu];\nfor(unsigned i=0;i<%zu;++i){\n"
            "const uint32_t *p=code[i]; uint32_t d=p[1],x=p[2],y=p[3];\n"
            "switch(p[0]){\ncase 0:v[d]=x;break;\ncase 1:v[d]=a[x];break;\n",peak,m);
  for (i=2;i<sizeof ops/sizeof *ops;++i)
    Y1C_WRITE("case %zu:v[d]=v[x]%sv[y];break;\n",i,infix[i]);
  Y1C_WRITE("}}\nreturn v[%zu];\n}\n",result);
  fields[7]=y1c_take_(w);
  /* System V AMD64. First six slots use caller-saved registers, then spill. */
  {
    static const char *const regs[]={"%ecx","%edx","%esi","%r8d","%r9d","%r10d"};
    size_t frame=peak>6?(peak-6)*4:0;
    Y1C_WRITE(".text\n.globl y1_%s\n.type y1_%s,@function\ny1_%s:\n",name,name,name);
    if (frame) Y1C_WRITE("subq $%zu, %%rsp\n",frame);
    for (i=0;i<m;++i) {
      y1c_node_ *p=nodes+order[i];
      char loc[3][48];
      size_t slots[]={p->reg,nodes[p->a].reg,nodes[p->b].reg};
      for (j=0;j<3;++j) {
        if (slots[j]<6) snprintf(loc[j],48,"%s",regs[slots[j]]);
        else snprintf(loc[j],48,"%zu(%%rsp)",4*(slots[j]-6));
      }
      if (!p->op) Y1C_WRITE("movl $%u, %%eax\n",(unsigned)p->imm);
      else if (p->op==1) Y1C_WRITE("movl %u(%%rdi), %%eax\n",(unsigned)p->imm*4);
      else {
        Y1C_WRITE("movl %s, %%eax\n",loc[1]);
        if (p->op<8) Y1C_WRITE("%s %s, %%eax\n",assembly[p->op],loc[2]);
        else Y1C_WRITE("cmpl %s, %%eax\n%s %%al\nmovzbl %%al, %%eax\n",loc[2],p->op==8?"sete":"setb");
      }
      Y1C_WRITE("movl %%eax, %s\n",loc[0]);
    }
    if (frame) Y1C_WRITE("addq $%zu, %%rsp\n",frame);
    Y1C_WRITE("ret\n.section .note.GNU-stack,\"\",@progbits\n");
  }
  fields[8]=y1c_take_(w);
  Y1C_WRITE("#include <stdint.h>\n#include <stddef.h>\nextern uint32_t y1_%s(const uint32_t *);\n"
            "int y1_%s_run(const uint32_t *a,size_t n,uint32_t *out){\n"
            "if(!out || n!=%zu || (n && !a)) return 0;\n*out=y1_%s(a); return 1;\n}\n",name,name,args,name);
  fields[9]=y1c_take_(w);
#undef Y1C_WRITE
  for (i=0;i<12;++i) if (!fields[i]) goto done;
  *out=mulib_yantlr_record(r,keys,fields,12);
  ok=*out!=NULL;
  goto done;
invalid:
  y1c_error_(w,"compiler: expected typed u32 SSA rows with backward references");
done:
  free(nodes); free(order); free(pool); free(ir);
  return ok;
}

/* Typed constructor signatures [name,result,[operand types...]].
 * Child indexes address earlier nodes so validation is iterative and bounded. */
static y1c_value_ *y1c_schema_(y1c_writer_ *w,y1c_value_ *nodes,const char *name) {
  size_t i,j,n=mulib_yantlr_size(nodes),width=1;
  if (!n || n>4096 || n>w->options->max_items || mulib_yantlr_typeof(nodes)!=MULIB_YANTLR_ARRAY)
    goto invalid;
  if (!y1c_write_(w,"#pragma once\n#include <stddef.h>\n#include <stdint.h>\n#include <string.h>\n"
                   "enum y1_%s_tag {\n",name)) return NULL;
  for (i=0;i<n;++i) {
    y1c_value_ *row=mulib_yantlr_at(nodes,i), *args=mulib_yantlr_at(row,2);
    const char *tag=y1c_text_(mulib_yantlr_at(row,0));
    if (mulib_yantlr_typeof(row)!=MULIB_YANTLR_ARRAY || mulib_yantlr_size(row)!=3 ||
        !y1c_id_(tag) || !y1c_id_(y1c_text_(mulib_yantlr_at(row,1))) ||
        mulib_yantlr_typeof(args)!=MULIB_YANTLR_ARRAY || mulib_yantlr_size(args)>64) goto invalid;
    for (j=0;j<i;++j)
      if (!strcmp(tag,y1c_text_(mulib_yantlr_at(mulib_yantlr_at(nodes,j),0)))) goto invalid;
    if (width<mulib_yantlr_size(args)) width=mulib_yantlr_size(args);
    if (!y1c_write_(w,"y1_%s_tag_%s=%zu,\n",name,tag,i)) return NULL;
  }
  if (!y1c_write_(w,"};\ntypedef struct { enum y1_%s_tag tag; size_t begin,end,arity,child[%zu];"
       " uint32_t payload; } y1_%s_node;\n"
       "static inline const char *y1_%s_type(unsigned t){\nswitch(t){\n",name,width,name,name)) return NULL;
  for (i=0;i<n;++i)
    if (!y1c_write_(w,"case %zu:return \"%s\";\n",i,
         y1c_text_(mulib_yantlr_at(mulib_yantlr_at(nodes,i),1)))) return NULL;
  if (!y1c_write_(w,"default:return NULL;}}\n"
      "static inline int y1_%s_check(const y1_%s_node *v,size_t n,size_t *bad){\n"
      "if(!v || !n) return 0;\nfor(size_t i=0;i<n;i++){\n"
      "const y1_%s_node *p=v+i;\nif(bad) *bad=i;\nif(p->end<p->begin) return 0;\nswitch(p->tag){\n",
      name,name,name)) return NULL;
  for (i=0;i<n;++i) {
    y1c_value_ *args=mulib_yantlr_at(mulib_yantlr_at(nodes,i),2);
    if (!y1c_write_(w,"case %zu:\nif(p->arity!=%zu) return 0;\n",i,mulib_yantlr_size(args))) return NULL;
    for (j=0;j<mulib_yantlr_size(args);++j) {
      const char *type=y1c_text_(mulib_yantlr_at(args,j));
      if (!y1c_id_(type)) goto invalid;
      if (!y1c_write_(w,"if(p->child[%zu]>=i || strcmp(y1_%s_type(v[p->child[%zu]].tag),\"%s\")) return 0;\n",
                      j,name,j,type)) return NULL;
    }
    if (!y1c_write_(w,"break;\n")) return NULL;
  }
  if (!y1c_write_(w,"default:return 0;\n}}\nreturn 1;\n}\n")) return NULL;
  return y1c_take_(w);
invalid:
  y1c_error_(w,"compiler: expected unique [constructor,result,[types]] signatures");
  return NULL;
}

/* The descriptive specimens contain natural language. Build an indexed,
 * lossless plan for review instead of passing prose to a native compiler. */
static int y1c_plan_(y1c_writer_ *w,const char *service,y1c_value_ *spec,y1c_value_ **out) {
  const char *const keys[]={"status","provider","sections","spec"};
  size_t i,n=mulib_yantlr_size(spec);
  mulib_yantlr_run_t *r=w->run;
  y1c_value_ *values[4], **sections;
  if (!n) return mulib_yantlr_fail(r,MULIB_YANTLR_SERVICE,"compiler: missing service definition");
  if (n>w->options->max_items) return mulib_yantlr_fail(r,MULIB_YANTLR_LIMIT,"compiler: too many sections");
  sections=mulib_yantlr_stdlib_alloc_(r,n,sizeof *sections);
  if (!sections) return 0;
  for (i=0;i<n;++i) {
    const char *const names[]={"key","count","kind"};
    size_t len;
    const char *key=mulib_yantlr_key(spec,i,&len);
    y1c_value_ *item=mulib_yantlr_at(spec,i);
    y1c_value_ *row[]={mulib_yantlr_string(r,key,len),mulib_yantlr_number(r,(double)mulib_yantlr_size(item)),
                      mulib_yantlr_number(r,(double)mulib_yantlr_typeof(item))};
    if (!row[0] || !row[1] || !row[2] || !(sections[i]=mulib_yantlr_record(r,names,row,3))) break;
  }
  values[2]=i==n?mulib_yantlr_array(r,sections,n):NULL;
  free(sections);
  values[0]=y1c_str_(r,"specification-only");
  values[1]=y1c_str_(r,service);
  values[3]=spec;
  return values[0] && values[1] && values[2] && (*out=mulib_yantlr_record(r,keys,values,4))!=NULL;
}

/* Lower nested expressions into definition-before-use rows. Parameter names
 * and lexical let bindings share a scope chain. Every row has u32 type. */
typedef struct y1c_scope_ {
  const char *name;
  size_t index;
  const struct y1c_scope_ *outer;
} y1c_scope_;
typedef struct {
  y1c_writer_ *writer;
  y1c_value_ **rows;
  size_t count,capacity,visits;
} y1c_lower_;

static int y1c_row_(y1c_lower_ *l,const char *op,y1c_value_ *x,y1c_value_ *y,size_t *id) {
  mulib_yantlr_run_t *r=l->writer->run;
  y1c_value_ *parts[]={y1c_str_(r,op),x,y};
  if (l->count>=l->capacity) return mulib_yantlr_fail(r,MULIB_YANTLR_LIMIT,"IR instruction limit");
  if (!parts[0] || !x) return 0;
  *id=l->count;
  l->rows[l->count]=mulib_yantlr_array(r,parts,y?3:2);
  return l->rows[l->count++]!=NULL;
}
static int y1c_expr_(y1c_lower_ *l,y1c_value_ *x,const y1c_scope_ *env,unsigned depth,size_t *id) {
  y1c_writer_ *w=l->writer;
  const char *name=y1c_text_(x), *op;
  size_t a,b;
  y1c_value_ *left,*right;
  if (depth>w->options->max_depth || ++l->visits>w->options->max_items)
    return mulib_yantlr_fail(w->run,MULIB_YANTLR_LIMIT,"expression limit");
  if (name) {
    for (;env;env=env->outer) if (!strcmp(name,env->name)) { *id=env->index; return 1; }
    return mulib_yantlr_fail(w->run,MULIB_YANTLR_NAME,"undefined expression variable");
  }
  if (mulib_yantlr_typeof(x)==MULIB_YANTLR_NUMBER) {
    double d=mulib_yantlr_numeric(x);
    if (d<0 || d>UINT32_MAX || d!=floor(d)) return y1c_error_(w,"expected u32 literal");
    return y1c_row_(l,"const",x,NULL,id);
  }
  op=y1c_text_(mulib_yantlr_at(x,0));
  if (!op || mulib_yantlr_typeof(x)!=MULIB_YANTLR_ARRAY) return y1c_error_(w,"invalid expression");
  if (!strcmp(op,"let")) {
    y1c_scope_ scope={y1c_text_(mulib_yantlr_at(x,1)),0,env};
    if (!y1c_id_(scope.name) || mulib_yantlr_size(x)!=4) return y1c_error_(w,"invalid let");
    return y1c_expr_(l,mulib_yantlr_at(x,2),env,depth+1,&scope.index) &&
           y1c_expr_(l,mulib_yantlr_at(x,3),&scope,depth+1,id);
  }
  if (mulib_yantlr_size(x)!=3 || (strcmp(op,"add") && strcmp(op,"sub") && strcmp(op,"mul") &&
      strcmp(op,"and") && strcmp(op,"or") && strcmp(op,"xor") && strcmp(op,"eq") && strcmp(op,"lt")))
    return y1c_error_(w,"unknown binary operator or incorrect arity");
  if (!y1c_expr_(l,mulib_yantlr_at(x,1),env,depth+1,&a) ||
      !y1c_expr_(l,mulib_yantlr_at(x,2),env,depth+1,&b)) return 0;
  left=mulib_yantlr_number(w->run,(double)a);
  right=mulib_yantlr_number(w->run,(double)b);
  return left && right && y1c_row_(l,op,left,right,id);
}
static y1c_value_ *y1c_lower_expr_(y1c_writer_ *w,y1c_value_ *spec,const char *name) {
  y1c_value_ *params=mulib_yantlr_member(spec,"params"), *result=NULL;
  const char *const keys[]={"name","program","result"};
  y1c_value_ *fields[3];
  size_t n=mulib_yantlr_size(params),i,j,id;
  y1c_lower_ l={w,NULL,0,w->options->max_items<4096?w->options->max_items:4096,0};
  y1c_scope_ *scope;
  if ((params && mulib_yantlr_typeof(params)!=MULIB_YANTLR_ARRAY) || n>l.capacity) {
    y1c_error_(w,"invalid parameter list"); return NULL;
  }
  scope=calloc(n+1,sizeof *scope);
  l.rows=calloc(l.capacity,sizeof *l.rows);
  if (!scope || !l.rows) { mulib_yantlr_fail(w->run,MULIB_YANTLR_MEMORY,"lowering allocation"); goto done; }
  for (i=0;i<n;++i) {
    scope[i].name=y1c_text_(mulib_yantlr_at(params,i));
    if (!y1c_id_(scope[i].name)) { y1c_error_(w,"invalid parameter"); goto done; }
    for (j=0;j<i;++j) if (!strcmp(scope[j].name,scope[i].name)) {
      mulib_yantlr_fail(w->run,MULIB_YANTLR_DUPLICATE,"duplicate parameter"); goto done;
    }
    scope[i].outer=i?scope+i-1:NULL;
    if (!y1c_row_(&l,"arg",mulib_yantlr_number(w->run,(double)i),NULL,&scope[i].index)) goto done;
  }
  if (!y1c_expr_(&l,mulib_yantlr_member(spec,"expr"),n?scope+n-1:NULL,0,&id)) goto done;
  fields[0]=y1c_str_(w->run,name);
  fields[1]=mulib_yantlr_array(w->run,l.rows,l.count);
  fields[2]=mulib_yantlr_number(w->run,(double)id);
  if (fields[0] && fields[1] && fields[2]) result=mulib_yantlr_record(w->run,keys,fields,3);
done:
  free(scope); free(l.rows); return result;
}

/* Generate adapters for explicit scalar C declarations. No header scraping,
 * guessed calling conventions, linker side effects or dynamic loading. */
static const char *y1c_ctype_(y1c_value_ *v) {
  const char *t=y1c_text_(v);
  if (!t) return NULL;
  if (!strcmp(t,"u32")) return "uint32_t";
  if (!strcmp(t,"i32")) return "int32_t";
  if (!strcmp(t,"f64")) return "double";
  return NULL;
}
static y1c_value_ *y1c_ffi_(y1c_writer_ *w,y1c_value_ *functions,const char *name) {
  size_t i,j,n=mulib_yantlr_size(functions);
  static const char *const reserved[]={
    "auto","break","case","char","const","continue","default","do","double","else","enum",
    "extern","float","for","goto","if","inline","int","long","register","restrict","return",
    "short","signed","sizeof","static","struct","switch","typedef","union","unsigned","void",
    "volatile","while","uint32_t","int32_t","size_t","NULL","_Alignas","_Alignof","_Atomic",
    "_Bool","_Complex","_Generic","_Imaginary","_Noreturn","_Static_assert","_Thread_local"
  };
  if (!n || n>w->options->max_items || mulib_yantlr_typeof(functions)!=MULIB_YANTLR_ARRAY) goto bad;
  if (!y1c_write_(w,"#pragma once\n#include <stddef.h>\n#include <stdint.h>\n")) return NULL;
  for (i=0;i<n;++i) {
    y1c_value_ *f=mulib_yantlr_at(functions,i), *args=mulib_yantlr_at(f,2);
    const char *symbol=y1c_text_(mulib_yantlr_at(f,0)), *ret=y1c_ctype_(mulib_yantlr_at(f,1));
    size_t arity=mulib_yantlr_size(args);
    if (mulib_yantlr_typeof(f)!=MULIB_YANTLR_ARRAY || mulib_yantlr_size(f)!=3 ||
        !y1c_id_(symbol) || !ret || mulib_yantlr_typeof(args)!=MULIB_YANTLR_ARRAY || arity>64) goto bad;
    for (j=0;j<sizeof reserved/sizeof *reserved;++j) if (!strcmp(symbol,reserved[j])) goto bad;
    if (!strncmp(symbol,"y1_",3)) goto bad;
    for (j=0;j<i;++j)
      if (!strcmp(symbol,y1c_text_(mulib_yantlr_at(mulib_yantlr_at(functions,j),0)))) goto bad;
    if (!y1c_write_(w,"extern %s %s(",ret,symbol)) return NULL;
    if (!arity && !y1c_write_(w,"void")) return NULL;
    for (j=0;j<arity;++j) {
      const char *arg=y1c_ctype_(mulib_yantlr_at(args,j));
      if (!arg) goto bad;
      if (!y1c_write_(w,"%s%s",j?",":"",arg)) return NULL;
    }
    if (!y1c_write_(w,");\nstatic inline int y1_%s_call_%s(void *y1_dst,const void *const *y1_argv,size_t y1_n){\n"
      "if(!y1_dst || y1_n!=%zu || (y1_n && !y1_argv)) return 0;\n"
      "for(size_t i=0;i<y1_n;i++) if(!y1_argv[i]) return 0;\n"
      "*(%s *)y1_dst=%s(",name,symbol,arity,ret,symbol)) return NULL;
    for (j=0;j<arity;++j)
      if (!y1c_write_(w,"%s*(const %s *)y1_argv[%zu]",j?",":"",y1c_ctype_(mulib_yantlr_at(args,j)),j)) return NULL;
    if (!y1c_write_(w,");\nreturn 1;\n}\n")) return NULL;
  }
  return y1c_take_(w);
bad:
  y1c_error_(w,"FFI: expected unique [symbol,result,[arguments]] with i32, u32 or f64 types");
  return NULL;
}

static int y1c_dispatch_(mulib_yantlr_run_t *r,const char *service,y1c_value_ *spec,
                         const mulib_yantlr_stdlib_options_t *o,y1c_value_ **out) {
  y1c_writer_ w={r,o,{0}};
  const char *name;
  int ok=0;
  if (mulib_yantlr_typeof(spec)!=MULIB_YANTLR_RECORD) return y1c_error_(&w,"compiler: expected record");
  name=mulib_yantlr_member(spec,"name")?y1c_text_(mulib_yantlr_member(spec,"name")):"module";
  if (mulib_yantlr_boolean(mulib_yantlr_member(spec,"specificationOnly")))
    return y1c_plan_(&w,service,spec,out);
  if (!mulib_yantlr_size(spec))
    return mulib_yantlr_fail(r,MULIB_YANTLR_SERVICE,"compiler: missing service definition");
  if (!!mulib_yantlr_member(spec,"program")+!!mulib_yantlr_member(spec,"expr")+
      !!mulib_yantlr_member(spec,"functions")+!!mulib_yantlr_member(spec,"nodes")+!!mulib_yantlr_member(spec,"grammar")!=1)
    return y1c_error_(&w,"compiler: expected one of program, expr, functions, nodes, grammar");
  if (strstr(service,"::Profile") || strstr(service,"::Dependencies") ||
      strstr(service,"::Cases") || strstr(service,"[Test]") || strstr(service,"[Module]") ||
      strstr(service,"[Language]::Define") || strstr(service,"::Ownership"))
    return y1c_error_(&w,"compiler: this service requires an explicit descriptive specification");
  if (!y1c_id_(name)) return y1c_error_(&w,"compiler: invalid C symbol suffix");
  mulib_strbuf_init(&w.buf);
  if (mulib_yantlr_member(spec,"functions")) {
    if (!strstr(service,"[FFI]") && !strstr(service,"::Interop"))
      return y1c_error_(&w,"compiler: functions require an FFI provider");
    *out=y1c_ffi_(&w,mulib_yantlr_member(spec,"functions"),name);
    ok=*out!=NULL;
  } else if (mulib_yantlr_member(spec,"grammar")) {
    int lex=strstr(service,"[Lex")!=NULL || strstr(service,"::Lexer")!=NULL;
    if (!lex && !strstr(service,"[Parse") && !strstr(service,"::Parser"))
      return y1c_error_(&w,"compiler: grammar requires a lexer or parser provider");
    *out=y1c_parser_(&w,spec,name,lex);
    ok=*out!=NULL;
  } else if (mulib_yantlr_member(spec,"nodes")) {
    if (!strstr(service,"[AST]") && !strstr(service,"[Semantic]") && !strstr(service,"::Semantics"))
      return y1c_error_(&w,"compiler: nodes require an AST or semantic provider");
    *out=y1c_schema_(&w,mulib_yantlr_member(spec,"nodes"),name);
    ok=*out!=NULL;
  } else {
    const char *select=NULL;
    if (strstr(service,"[Lex") || strstr(service,"[Parse") || strstr(service,"[AST]") ||
        strstr(service,"::Lexer") || strstr(service,"::Parser"))
      return y1c_error_(&w,"compiler: expected grammar or node signatures");
    if (mulib_yantlr_member(spec,"expr")) {
      spec=y1c_lower_expr_(&w,spec,name);
      if (!spec) return 0;
      if (strstr(service,"::Lowering") || strstr(service,"::Resolve") ||
          strstr(service,"::Semantics") || strstr(service,"::Machine")) { *out=spec; return 1; }
    }
    if (strstr(service,"::Toolchain")) {
      char input[80],object[80];
      y1c_value_ *argv[6];
      size_t i;
      snprintf(input,sizeof input,"%s.c",name);
      snprintf(object,sizeof object,"%s.o",name);
      if (!y1c_program_(&w,spec,name,out)) { mulib_strbuf_free(&w.buf); return 0; }
      argv[0]=y1c_str_(r,"cc"); argv[1]=y1c_str_(r,"-std=c11"); argv[2]=y1c_str_(r,"-c");
      argv[3]=y1c_str_(r,input); argv[4]=y1c_str_(r,"-o"); argv[5]=y1c_str_(r,object);
      for (i=0;i<6;++i) if (!argv[i]) return 0;
      if (!mulib_yantlr_emit(r,input,mulib_yantlr_text(mulib_yantlr_member(*out,"c11"),NULL),
          strlen(mulib_yantlr_text(mulib_yantlr_member(*out,"c11"),NULL)))) return 0;
      *out=mulib_yantlr_array(r,argv,6);
      return *out!=NULL;
    }
    if (strstr(service,"::C11")) select="c11";
    else if (strstr(service,"::AMD64") || strstr(service,"::Native")) select="amd64";
    else if (strstr(service,"[VM]") || strstr(service,"::VM")) select="vm";
    else if (strstr(service,"[FFI]") || strstr(service,"::Interop")) select="header";
    else if (strstr(service,"[Runtime]") || strstr(service,"::Runtime")) select="runtime";
    else if (strstr(service,"[Rewrite]") || strstr(service,"::Rewrite")) select="ir";
    else if (strstr(service,"::Schedule")) select="schedule";
    ok=y1c_program_(&w,spec,name,out);
    if (ok && select) *out=mulib_yantlr_member(*out,select);
  }
  mulib_strbuf_free(&w.buf);
  return ok;
}

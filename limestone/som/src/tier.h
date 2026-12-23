/* Included only by the optional tiered VM. */
int som_jit_enable(som_vm *v,size_t threshold){
    if(!v || v->busy)return 0;
    v->threshold=threshold;
    return 1;
}
som_jit_stats som_jit_statistics(const som_vm *v){
    return v?v->stats:(som_jit_stats){0};
}

static int lower_integer(Method *m,Node *x,som_ir_module *ir,size_t depth){
    if(!x || depth>64 || ir->nc>=127)return 0;
    som_ir_insn ins={.line=x->line};
    if(x->op==LITERAL){
        ins.op=SOM_IR_INT;
        if(!som_get_int(x->value,&ins.integer))return 0;
    }else if(x->op==VARIABLE){
        if(SAME(x->name,"self") || SAME(x->name,"super"))return 0;
        Slot *s=m->body->vars;
        while(s && !SAME(x->name,s->name)){s=s->next;ins.a++;}
        if(!s || ins.a>=m->count)return 0;
        ins.op=SOM_IR_LOAD;
    }else if(x->op==SEND && x->count==1){
        if(SAME(x->name,"+"))ins.op=SOM_IR_ADD;
        else if(SAME(x->name,"-"))ins.op=SOM_IR_SUB;
        else if(SAME(x->name,"*"))ins.op=SOM_IR_MUL;
        else return 0;
        if(!lower_integer(m,x->left,ir,depth+1) ||
           !lower_integer(m,x->args,ir,depth+1) || ir->nc>=127)return 0;
        m->cost++;
    }else return 0;
    ir->code[ir->nc++]=ins;
    m->cost++;
    return 1;
}
static void promote(som_vm *v,Method *m){
    som_ir_insn code[128];
    som_ir_func f={.owner=SIZE_MAX,.arity=m->count,.locals=m->count};
    som_ir_module ir={.code=code,.funcs=&f,.nf=1};
    Node *x=m->body->left;
    m->tried=1;
    if(v->stats.compiled<256 && x && !x->next && x->op==RETURN &&
       x->left && x->left->op==SEND && lower_integer(m,x->left,&ir,0)){
        ir.code[ir.nc++]=(som_ir_insn){.op=SOM_IR_RETURN,.line=x->line};
        f.end=ir.nc;
        m->cost++;
        m->native=som_jit_compile(&ir,0,NULL,0);
    }
    if(m->native){
        m->linked=v->compiled;v->compiled=m;
        v->stats.compiled++;
    }else v->stats.rejected++;
}
static Obj try_native(som_vm *v,Method *m,const Obj *args){
    if(!m->tried && ++m->calls>=v->threshold)promote(v,m);
    if(!m->native)return NULL;
    int64_t in[ARGS],out;
    if(v->fuel<m->cost || v->conf.depth-v->depth<m->cost)goto miss;
    for(size_t i=0;i<m->count;i++)if(!som_get_int(args[i],in+i))goto miss;
    /* SDK primitives may replace an arithmetic selector after compilation. */
    for(Obj k=v->types[SOM_INTEGER];k;k=k->u.type.parent)
        if(method_in(k,0,"+") || method_in(k,0,"-") || method_in(k,0,"*"))goto miss;
    if(!som_jit_call(m->native,in,m->count,&out))goto miss;
    v->fuel-=m->cost;
    v->stats.hits++;
    return integer(v,out);
miss:
    v->stats.misses++;
    return NULL;
}

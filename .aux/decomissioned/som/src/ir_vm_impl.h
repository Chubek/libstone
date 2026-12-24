/* Private SOM VM integration for the v1 IR interpreter. */

SomIRFrame *som_ir_push(som_vm *v,SomIRRun *run,size_t count) {
    if(v->depth>=v->conf.depth) {
        som_fail(v,"IR nesting limit exceeded");
        return NULL;
    }
    if(count>(SIZE_MAX-sizeof(SomIRFrame))/sizeof(Obj)) {
        som_fail(v,"IR frame too large");
        return NULL;
    }
    size_t bytes=sizeof(SomIRFrame)+count*sizeof(Obj);
    if(bytes>v->conf.heap_bytes-v->used) {
        som_fail(v,"IR frame exceeds heap budget");
        return NULL;
    }
    SomIRFrame *f=calloc(1,bytes);
    if(!f) {
        som_fail(v,"IR frame allocation failed");
        return NULL;
    }
    f->previous=v->ir_frame;
    f->run=run;
    f->bytes=bytes;
    v->ir_frame=f;
    v->used+=bytes;
    v->depth++;
    return f;
}

void som_ir_pop(som_vm *v) {
    SomIRFrame *f=v->ir_frame;
    v->ir_frame=f->previous;
    v->used-=f->bytes+f->marks_bytes;
    free(f->marks);
    free(f);
    v->depth--;
}

int som_ir_reserve_marks(som_vm *v,SomIRFrame *f,size_t count) {
    if(count>SIZE_MAX/sizeof *f->marks) {
        som_fail(v,"IR loop stack too large");
        return 0;
    }
    size_t bytes=count*sizeof *f->marks;
    if(bytes-f->marks_bytes>v->conf.heap_bytes-v->used) {
        som_fail(v,"IR loop stack exceeds heap budget");
        return 0;
    }
    size_t *marks=realloc(f->marks,bytes);
    if(!marks) {
        som_fail(v,"IR loop allocation failed");
        return 0;
    }
    v->used+=bytes-f->marks_bytes;
    f->marks_bytes=bytes;
    f->marks=marks;
    return 1;
}

void *som_ir_alloc(som_vm *v,size_t size) { return alloc_vm(v,size); }
int som_ir_owns(som_vm *v,Obj x) { return x&&x->vm==v; }
int som_ir_returning(som_vm *v) { return v->returning!=NULL; }

Obj som_ir_declare_class(som_vm *v,const char *name,const char *superclass) {
    Obj parent=superclass?som_global(v,superclass):v->types[SOM_INSTANCE];
    if(som_type(parent)!=SOM_CLASS || parent->u.type.instance_class)
        stop(v,"unknown superclass %s",superclass);
    Obj k=som_global(v,name);
    if(k) {
        if(som_type(k)!=SOM_CLASS || k->u.type.instance_class)
            stop(v,"%s is not a class",name);
        if(superclass && k->u.type.parent!=parent) stop(v,"superclass mismatch for %s",name);
    } else {
        k=klass(v,copy(v,name,strlen(name)),parent);
        Slot **tail=&k->fields;
        for(Slot *field=parent->fields;field;field=field->next) {
            bind(v,tail,field->name,v->nil);
            tail=&(*tail)->next;
        }
        bind(v,&v->globals,k->u.type.name,k);
    }
    k->ir_class=1;
    return k;
}

Obj som_ir_define(som_vm *v,Obj self,const char *name,Obj owner,const SomIRCode *code,size_t id) {
    if(owner && owner->u.type.instance_class) stop(v,"invalid IR method owner");
    Obj signature=symbol(v,name);
    Obj holder=owner?owner:self->cls;
    Obj table=holder->u.type.instance_class;
    if(!table) table=holder;
    Method **link=&table->u.type.methods;
    int side=holder!=table;
    while(*link && ((*link)->side!=side || !SAME((*link)->name,name))) link=&(*link)->next;
    Method *m=alloc_cell(v,sizeof *m,HEAP_METHOD);
    m->name=signature->u.str;
    m->side=side;
    m->next=*link?(*link)->next:NULL;
    m->count=code->module.funcs[id].arity;
    m->ir=code;
    m->ir_function=id;
    *link=m;
    return signature;
}

Obj som_ir_field(som_vm *v,Obj self,const char *name,Obj assigned) {
    Slot *field=find(self->fields,name);
    if(field) {
        if(assigned) field->value=assigned;
        return field->value;
    }
    if(self->kind==SOM_INSTANCE) {
        for(Obj k=self->cls;k;k=k->u.type.parent) {
            if(!k->ir_class) continue;
            if(assigned) bind(v,&self->fields,symbol(v,name)->u.str,assigned);
            return assigned?assigned:v->nil;
        }
    }
    return som_fail(v,assigned?"invalid IR field assignment":"unknown IR field");
}

static int hash_key_equal(Obj a,Obj b) {
    if(a->kind!=b->kind) return 0;
    switch(a->kind) {
    case SOM_STRING: case SOM_SYMBOL:
        return a->byte_length==b->byte_length&&!memcmp(a->u.str,b->u.str,a->byte_length);
    case SOM_INTEGER:
        return numeric_order(a,b)==0;
    case SOM_DOUBLE:
        return a->u.d==b->u.d;
    default:
        return a==b;
    }
}

int som_ir_is_hash(som_vm *v,Obj x) { return x->cls==v->ir_hash_class; }
Obj som_ir_hash_items(Obj x) { return x->u.hash.pairs; }
size_t som_ir_hash_size(Obj x) { return x->u.hash.count; }

static size_t hash_offset(Obj x,Obj key) {
    Obj items=som_ir_hash_items(x);
    size_t i=0;
    for(;i<x->u.hash.count*2;i+=2)
        if(hash_key_equal(items->u.array.items[i],key)) break;
    return i;
}

Obj som_ir_hash_index(som_vm *v,Obj x,Obj key,Obj assigned) {
    Obj items=som_ir_hash_items(x);
    size_t offset=hash_offset(x,key);
    int found=offset<x->u.hash.count*2;
    if(!assigned) return found?items->u.array.items[offset+1]:v->nil;
    if(!found) {
        if(offset==items->u.array.n) {
            size_t capacity=offset?offset*2:8;
            if(capacity<offset) stop(v,"hash too large");
            Obj grown=array_or_stop(v,capacity);
            if(offset) memcpy(grown->u.array.items,items->u.array.items,offset*sizeof(Obj));
            x->u.hash.pairs=items=grown;
        }
        items->u.array.items[offset]=key;
        x->u.hash.count++;
    }
    items->u.array.items[offset+1]=assigned;
    return assigned;
}

Obj som_ir_hash(som_vm *v,size_t size,const Obj *pairs) {
    if(!v->ir_hash_class) v->ir_hash_class=klass(v,"Hash",v->types[SOM_INSTANCE]);
    Obj x=instance(v,v->ir_hash_class);
    x->u.hash.pairs=array_or_stop(v,size*2);
    for(size_t i=0;i<size*2;i+=2) som_ir_hash_index(v,x,pairs[i],pairs[i+1]);
    return x;
}

void som_ir_array_truncate(Obj x,size_t count) { x->u.array.n=count; }

static Obj ir_builtin(som_vm *v,Obj x,const char *name,size_t n,const Obj *args) {
    if(x==v->ir_hash_class && SAME(name,"new")) {
        if(n) stop(v,"wrong argument count for new");
        return som_ir_hash(v,0,NULL);
    }
    if(x->kind==SOM_CLASS && x->ir_class && SAME(name,"new")) {
        Obj holder=x;
        Method *init=find_method(&holder,"initialize");
        if(n!=(init?init->count:0)) stop(v,"wrong argument count for new");
        Obj object=allocate_instance(v,x);
        if(init) {
            ValueRoots roots={v->roots,&object,1};
            v->roots=&roots;
            dispatch(v,object,NULL,"initialize",n,args);
            v->roots=roots.previous;
        }
        return object;
    }
    if(!som_ir_is_hash(v,x)) return NULL;
    size_t count=x->u.hash.count;
    if(SAME(name,"at:") && n==1) return som_ir_hash_index(v,x,args[0],NULL);
    if(SAME(name,"at:put:") && n==2) return som_ir_hash_index(v,x,args[0],args[1]);
    if((SAME(name,"key?")||SAME(name,"has_key?")) && n==1)
        return som_bool(v,hash_offset(x,args[0])<count*2);
    if(n) return NULL;
    if(SAME(name,"length")||SAME(name,"size")) return integer(v,(int64_t)count);
    if(SAME(name,"empty?")) return som_bool(v,!count);
    int values=SAME(name,"values");
    if(values||SAME(name,"keys")) {
        Obj items=som_ir_hash_items(x),list=array_or_stop(v,count);
        for(size_t i=0;i<count;i++) list->u.array.items[i]=items->u.array.items[2*i+values];
        return list;
    }
    return NULL;
}

Obj som_ir_send(som_vm *v,Obj x,const char *name,size_t n,const Obj *args) {
    int append=SAME(name,"push")||SAME(name,"append");
    int pop=SAME(name,"pop"),empty=SAME(name,"empty?");
    if(x->kind==SOM_ARRAY && (append||pop||empty)) {
        Obj holder=x->cls;
        if(find_method(&holder,name)) return dispatch(v,x,NULL,name,n,args);
        size_t length=x->u.array.n;
        if(append) {
            if(n>SIZE_MAX/sizeof(Obj)-length) return som_fail(v,"array too large");
            size_t needed=length+n;
            if(needed>x->u.array.capacity) {
                size_t capacity=length>SIZE_MAX/sizeof(Obj)/2?needed:length*2;
                if(capacity<needed) capacity=needed;
                Obj *items=alloc_vm(v,capacity*sizeof(Obj));
                if(length) memcpy(items,x->u.array.items,length*sizeof(Obj));
                x->u.array.items=items;
                x->u.array.capacity=capacity;
            }
            if(n) memcpy(x->u.array.items+length,args,n*sizeof(Obj));
            x->u.array.n=needed;
            return x;
        }
        if(n) return som_fail(v,"wrong argument count for array operation");
        if(empty) return som_bool(v,!length);
        return length?x->u.array.items[--x->u.array.n]:v->nil;
    }
    return dispatch(v,x,NULL,name,n,args);
}

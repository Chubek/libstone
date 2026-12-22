#include "scope.h"

/* Namespace aliases are late-bound command name prefixes, not script macros.
 * Store them on the declaring namespace so namespace deletion retires them. */
static char *Absolute(Namespace *ns, const char *name) {
    if (name[0] == ':' && name[1] == ':') {
        while (*name == ':') ++name;
        ns = NULL;
    }
    const char *prefix = ns ? ns->publicInfo.fullName : "::";
    const char *sep = ns && ns->parent ? "::" : "";
    size_t n = strlen(prefix) + strlen(sep) + strlen(name) + 1;
    char *result = dt_malloc(n);
    if (result) {
        snprintf(result,n,"%s%s%s",prefix,sep,name);
        /* Canonicalize runs of namespace separator colons. */
        char *w=result;
        for (const char *r=result; *r;) {
            if (r[0]==':' && r[1]==':') {
                *w++=':'; *w++=':';
                while (*r==':') ++r;
            } else *w++=*r++;
        }
        *w=0;
    }
    return result;
}

static Xtl_Alias *FindPrefix(Xtl_Interp *ip, char *absolute, size_t *length) {
    size_t n = strlen(absolute);
    /* Longest declared prefix wins. Search from full name towards root. */
    for (size_t i=n; i>2;) {
        char saved = absolute[i]; absolute[i]=0;
        char *simple=NULL;
        Namespace *ns=Xtl_NsSplitCommand(ip,absolute,0,&simple);
        Xtl_Alias *found=NULL;
        if (ns && !ns->deleted)
            for (Xtl_Alias *a=ns->aliases;a;a=a->next)
                if (strcmp(a->name,simple)==0) { found=a; break; }
        absolute[i]=saved;
        if (found) { *length=i; return found; }
        do { --i; } while (i>1 && !(absolute[i]==':' && absolute[i+1]==':'));
    }
    return NULL;
}

int Xtl_AliasExpand(Xtl_Interp *ip, const char *name, char **expanded) {
    *expanded=NULL;
    char *cur=Absolute(ip->curNs,name);
    if (!cur) return Xtl_SetError(ip,"out of memory");
    size_t length=0;
    Xtl_Alias *a=FindPrefix(ip,cur,&length);
    if (!a && ip->curNs!=ip->globalNs && strncmp(name,"::",2)!=0) {
        dt_free(cur); cur=Absolute(ip->globalNs,name);
        if (!cur) return Xtl_SetError(ip,"out of memory");
        a=FindPrefix(ip,cur,&length);
    }
    if (!a) { dt_free(cur); return XTL_OK; }
    for (int hops=0; a; ++hops) {
        size_t tn=strlen(a->target);
        const char *suffix=cur+length;
        if (tn==2 && strcmp(a->target,"::")==0 && suffix[0]==':' && suffix[1]==':') suffix+=2;
        size_t sn=strlen(suffix);
        if (hops>=64 || tn+sn>65536) {
            dt_free(cur); return Xtl_SetError(ip,"command alias cycle or expansion limit exceeded");
        }
        char *next=dt_malloc(tn+sn+1);
        if (!next) { dt_free(cur); return Xtl_SetError(ip,"out of memory"); }
        memcpy(next,a->target,tn); memcpy(next+tn,suffix,sn+1);
        dt_free(cur); cur=next;
        a=FindPrefix(ip,cur,&length);
    }
    *expanded=cur;
    return XTL_OK;
}

static int AliasCmd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc!=3) return Xtl_WrongArgs(ip,"alias name target | alias -delete name | alias -resolve name");
    const char *name=Xtl_GetString(objv[1]), *target=Xtl_GetString(objv[2]);
    if (strlen(name)!=(size_t)objv[1]->length || strlen(target)!=(size_t)objv[2]->length)
        return Xtl_SetError(ip,"alias names and targets cannot contain NUL");
    if (strlen(name)>65536 || strlen(target)>65536)
        return Xtl_SetError(ip,"alias name or target exceeds expansion limit");
    if (strcmp(name,"-resolve")==0) {
        char *resolved=NULL;
        int code=Xtl_AliasExpand(ip,target,&resolved);
        if (code==XTL_OK) Xtl_SetResultStr(ip,resolved?resolved:target);
        dt_free(resolved); return code;
    }
    int deleting=strcmp(name,"-delete")==0;
    if (deleting) name=target;
    if (!*name || (!deleting && !*target))
        return Xtl_SetError(ip,"alias names and targets must be nonempty");
    char *simple=NULL;
    Namespace *ns=Xtl_NsSplitCommand(ip,name,!deleting,&simple);
    if (!ns || !*simple) return Xtl_SetError(ip,"invalid alias name");
    Xtl_Alias **slot=&ns->aliases;
    while (*slot && strcmp((*slot)->name,simple)!=0) slot=&(*slot)->next;
    if (deleting) {
        if (!*slot) return Xtl_SetError(ip,"unknown alias %s",name);
        Xtl_Alias *a=*slot; *slot=a->next;
        dt_free(a->name); dt_free(a->target); dt_free(a);
    } else {
        char *canonical=Absolute(ip->curNs,target);
        if (!canonical) return Xtl_SetError(ip,"out of memory");
        if (Xtl_NsFindCommand(ns,simple)) {
            dt_free(canonical); return Xtl_SetError(ip,"alias conflicts with existing command %s",name);
        }
        Xtl_Alias *previous=*slot, *a=dt_calloc(1,sizeof(*a));
        if (!a) { dt_free(canonical); return Xtl_SetError(ip,"out of memory"); }
        a->name=dt_strdup(simple); a->target=canonical;
        if (!a->name) { dt_free(a->target); dt_free(a); return Xtl_SetError(ip,"out of memory"); }
        a->next=previous?previous->next:NULL;
        *slot=a;
        char *test=NULL;
        int status=Xtl_AliasExpand(ip,name,&test);
        dt_free(test);
        if (status!=XTL_OK) {
            *slot=previous; dt_free(a->name); dt_free(a->target); dt_free(a);
            return status;
        }
        if (previous) { dt_free(previous->name); dt_free(previous->target); dt_free(previous); }
    }
    ip->guardEpoch++;
    Xtl_ResetResult(ip);
    return XTL_OK;
}

int Xtl_AliasInit(Xtl_Interp *ip) {
    return Xtl_CreateObjCommand(ip,"::alias",AliasCmd,NULL,NULL);
}

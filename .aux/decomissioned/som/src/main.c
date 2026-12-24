#ifdef SOM_JIT
#include "som_jit.h"
#endif
#include "som.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define CLASSPATH_SEPARATOR ';'
#else
#define CLASSPATH_SEPARATOR ':'
#endif

static int file_argument(const char *arg) {
    size_t length=strlen(arg);
    if(length>=4&&!strcmp(arg+length-4,".som")) return 1;
#ifdef _WIN32
    struct _stat info;
    return !_stat(arg,&info)&&!(info.st_mode&_S_IFDIR);
#else
    struct stat info;
    return !stat(arg,&info)&&!S_ISDIR(info.st_mode);
#endif
}

static size_t directory_length(const char *path) {
    size_t length=0;
#ifdef _WIN32
    if(path[0]&&path[1]==':') length=2;
#endif
    for(size_t i=0;path[i];i++) {
        if(path[i]=='/'
#ifdef _WIN32
            ||path[i]=='\\'
#endif
        ) length=i+1;
    }
    return length;
}

static int configure_classpath(som_vm *vm,const char *path,char **files,size_t count) {
    size_t entries=count+1, dirs=0;
    if(path) {
        entries++;
        for(const char *p=path;*p;p++) if(*p==CLASSPATH_SEPARATOR) entries++;
    }
    if(entries>SIZE_MAX/sizeof(const char *)) return 0;
    const char **parts=malloc(entries*sizeof *parts);
    if(!parts) return 0;
    char *list=NULL;
    int ok=0;
    for(size_t i=0;i<count;i++) {
        size_t length=directory_length(files[i]);
        if(!length) continue;
        char *dir=malloc(length+1);
        if(!dir) goto done;
        memcpy(dir,files[i],length); dir[length]=0;
        parts[dirs++]=dir;
    }
    entries=dirs;
    if(path) {
        size_t length=strlen(path)+1;
        list=malloc(length);
        if(!list) goto done;
        memcpy(list,path,length);
        parts[entries++]=list;
        for(char *p=list;*p;p++) {
            if(*p==CLASSPATH_SEPARATOR) {
                *p=0;
                parts[entries++]=p+1;
            }
        }
    }
    parts[entries++]=".";
    ok=som_set_classpath(vm,entries,parts);
done:
    for(size_t i=0;i<dirs;i++) free((void *)parts[i]);
    free(list);
    free(parts);
    return ok;
}

static som_value run(som_vm *vm,som_value cls,int argc,char **argv,int legacy) {
    som_value name=som_send(vm,cls,"name",0,NULL);
    if(!name) return NULL;
    som_value args=som_array(vm,(size_t)argc+1);
    if(!args||!som_put(args,1,legacy?name:som_string(vm,som_get_string(name)))) return NULL;
    for(int i=0;i<argc;i++)
        if(!som_put(args,(size_t)i+2,som_string(vm,argv[i]))) return NULL;
    if(!legacy) return som_run(vm,cls,args);
    som_value obj=som_send(vm,cls,"new",0,NULL);
    return obj?som_send(vm,obj,"run:",1,&args):NULL;
}

static int usage(void) {
    fputs("usage: som [-cp path] [-e 'expression' | Class [args...]\n"
          "                      | Class.som ... [-e 'expression' | [--] args...]]\n",stderr);
    return 2;
}

int main(int argc,char **argv) {
    int first=1;
    const char *path=NULL;
    if(first<argc&&!strcmp(argv[first],"-cp")) {
        if(argc-first<3) return usage();
        path=argv[first+1]; first+=2;
    }
    if(first==argc) return usage();
    int after_files=first;
    while(after_files<argc&&argv[after_files][0]!='-'&&file_argument(argv[after_files]))
        after_files++;
    int i=after_files;
    const char *class_name=NULL;
    if(i==first&&argv[i][0]!='-') class_name=argv[i++];
    int eval=i<argc&&!strcmp(argv[i],"-e");
    int separator=i<argc&&!strcmp(argv[i],"--");
    if((eval&&argc-i!=2)||(!class_name&&after_files==first&&!eval)) return usage();

    som_vm *vm=som_create(NULL);
    if(!vm) return 1;
    som_enable_bigints(vm);
#ifdef SOM_JIT
    som_jit_enable(vm,8);
#endif
    int status=1;
    som_value k=NULL,r=NULL;
    if(!configure_classpath(vm,path,argv+first,(size_t)(after_files-first))) {
        if(!*som_error(vm)) fputs("som: out of memory setting classpath\n",stderr);
        goto done;
    }
    for(int file=first;file<after_files;file++) {
        k=som_load_file(vm,argv[file]);
        if(!k) goto done;
    }
    if(class_name) {
        k=som_load_class(vm,class_name);
        if(!k) goto done;
    }
    if(eval) {
        r=som_eval(vm,argv[i+1]);
        if(r) r=som_send(vm,r,"println",0,NULL);
    } else {
        i+=separator;
        r=run(vm,k,argc-i,argv+i,separator&&!class_name);
    }
    if(r) status=0;
done:
    if(status&&!som_exit_status(vm,&status)&&*som_error(vm))
        fprintf(stderr,"som: %s\n",som_error(vm));
    som_destroy(vm);
    return status;
}

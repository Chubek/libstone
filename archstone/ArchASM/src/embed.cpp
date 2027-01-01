#include <archasm/archasm.h>
#include <Python.h>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <stdexcept>
namespace {
thread_local std::string error;
std::mutex init_mutex;
struct Ref {void operator()(PyObject* obj)const noexcept {Py_XDECREF(obj);}};
using Py=std::unique_ptr<PyObject,Ref>;
struct GIL {PyGILState_STATE state=PyGILState_Ensure();~GIL(){PyGILState_Release(state);}};
void need(bool b,const char* why){if(!b)throw std::runtime_error(why);}
std::string python_error(){
    PyObject *type=nullptr,*value=nullptr,*trace=nullptr;
    PyErr_Fetch(&type,&value,&trace);PyErr_NormalizeException(&type,&value,&trace);
    Py t(type),v(value),tr(trace);Py s(v?PyObject_Str(v.get()):nullptr);
    const char* text=s?PyUnicode_AsUTF8(s.get()):nullptr;
    std::string msg=text?text:"Python assembly error";PyErr_Clear();return msg;
}
void copy(const char* data,Py_ssize_t length,aa_buffer* out){
    need(out&&length>=0&&length<=32*(1<<20),"embedding output limit");
    auto n=static_cast<size_t>(length);auto* ptr=static_cast<uint8_t*>(std::malloc(n?n:1));
    need(ptr,"allocation failed");if(n)std::memcpy(ptr,data,n);out->data=ptr;out->size=n;
}
}
extern "C" {
unsigned aa_embed_abi_version(void){return 1;}
const char* aa_embed_error(void){return error.c_str();}
int aa_embed_initialize(void){
    try{std::lock_guard lock(init_mutex);if(!Py_IsInitialized()){Py_Initialize();PyEval_SaveThread();}error.clear();return 0;}
    catch(const std::exception& e){error=e.what();return 1;}
}
int aa_embed_add_path(const char* root){
    if(!Py_IsInitialized()||!root){error="CPython not initialized or invalid path";return 1;}
    GIL gil;
    Py value(PyUnicode_DecodeFSDefault(root));auto* paths=PySys_GetObject("path");
    if(!value||!paths||PyList_Insert(paths,0,value.get())<0){error=python_error();return 1;}
    error.clear();return 0;
}
int aa_embed_assemble(const char* target,const char* source,size_t size,const char* options,aa_buffer* artifact,aa_buffer* manifest){
    if(!Py_IsInitialized()||!target||!source||size>1u<<20||!options||!artifact||!manifest||artifact==manifest){error="invalid assembly request or uninitialized interpreter";return 1;}
    GIL gil;aa_buffer a{},m{};
    try{
        Py mod(PyImport_ImportModule("archasm.api"));need(bool(mod),"import ArchASM SDK");
        Py fn(PyObject_GetAttrString(mod.get(),"compile_request"));need(bool(fn)&&PyCallable_Check(fn.get()),"missing ArchASM compile API");
        Py t(PyUnicode_FromString(target)),s(PyUnicode_DecodeUTF8(source,static_cast<Py_ssize_t>(size),"strict")),o(PyUnicode_FromString(options));
        need(bool(t)&&bool(s)&&bool(o),"invalid input encoding");
        Py r(PyObject_CallFunctionObjArgs(fn.get(),t.get(),s.get(),o.get(),nullptr));need(bool(r),"ArchASM compilation failed");
        need(PyTuple_Check(r.get())&&PyTuple_Size(r.get())==2,"invalid ArchASM result");
        auto* raw=PyTuple_GetItem(r.get(),0);auto* meta=PyTuple_GetItem(r.get(),1);
        char* bytes=nullptr;Py_ssize_t n=0,mlen=0;
        need(PyBytes_AsStringAndSize(raw,&bytes,&n)==0,"invalid artifact");const char* mt=PyUnicode_AsUTF8AndSize(meta,&mlen);need(mt,"invalid manifest");
        copy(bytes,n,&a);copy(mt,mlen,&m);*artifact=a;*manifest=m;error.clear();return 0;
    }catch(const std::exception& e){
        aa_buffer_free(&a);aa_buffer_free(&m);error=PyErr_Occurred()?python_error():e.what();return 1;
    }catch(...){aa_buffer_free(&a);aa_buffer_free(&m);PyErr_Clear();error="unknown embedding error";return 1;}
}
}

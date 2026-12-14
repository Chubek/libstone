#include "internal.h"
#include <ctype.h>
#include <limits.h>
#include <stdint.h>

typedef struct {
    unsigned char *data;
    int pos, len, cap;
} Buffer;

static int reserve(Xtl_Interp *ip, Buffer *b, int n)
{
    if (n < 0 || b->pos > INT_MAX / 2 - n)
        return Xtl_SetError(ip, "binary value too large");
    int end = b->pos + n;
    if (end > b->cap) {
        int cap = end < 64 ? 64 : end;
        unsigned char *p = dt_realloc(b->data, (size_t)cap);
        if (!p) return Xtl_SetError(ip, "out of memory");
        b->data = p; b->cap = cap;
    }
    if (end > b->len) {
        memset(b->data + b->len, 0, (size_t)(end - b->len));
        b->len = end;
    }
    return XTL_OK;
}

static int byte_result(Xtl_Interp *ip, const unsigned char *p, int n)
{
    Xtl_Obj *o = Tcl_NewByteArrayObj(p, n);
    if (!o) return Xtl_SetError(ip, "out of memory");
    Xtl_SetObjResult(ip, o);
    return XTL_OK;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Numeric encodings are packed without alignment. */
static int numeric(char c, int *size, int *big, int *floating)
{
    uint16_t one = 1;
    int nativeBig = *(unsigned char *)&one == 0;
    *floating = 0;
    switch (c) {
    case 'c': *size=1; *big=0; break;
    case 's': *size=2; *big=0; break;
    case 'S': *size=2; *big=1; break;
    case 't': *size=2; *big=nativeBig; break;
    case 'i': *size=4; *big=0; break;
    case 'I': *size=4; *big=1; break;
    case 'n': *size=4; *big=nativeBig; break;
    case 'w': *size=8; *big=0; break;
    case 'W': *size=8; *big=1; break;
    case 'm': *size=8; *big=nativeBig; break;
    case 'f': *size=4; *big=nativeBig; *floating=1; break;
    case 'r': *size=4; *big=0; *floating=1; break;
    case 'R': *size=4; *big=1; *floating=1; break;
    case 'd': *size=8; *big=nativeBig; *floating=1; break;
    case 'q': *size=8; *big=0; *floating=1; break;
    case 'Q': *size=8; *big=1; *floating=1; break;
    default: return 0;
    }
    return 1;
}

static int fields(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int scan)
{
    int fmtidx = scan ? 3 : 2, arg = fmtidx + 1, converted = 0;
    if (objc <= fmtidx) return Xtl_WrongArgs(ip, scan ?
        "binary scan string formatString ?varName ...?" :
        "binary format formatString ?arg ...?");
    int flen;
    const char *fmt = Xtl_GetStringFromObj(objv[fmtidx], &flen);
    Tcl_Size inputLen = 0;
    unsigned char *input = NULL;
    if (scan) {
        input = Tcl_GetBytesFromObj(ip, objv[2], &inputLen);
        if (!input) return XTL_ERROR;
    }
    Buffer b = {0};
    int rc = XTL_OK;
    for (int i = 0; i < flen && rc == XTL_OK;) {
        char type = fmt[i++];
        if (isspace((unsigned char)type)) continue;
        int uns = 0, count = 1, specified = 0, star = 0;
        if (i < flen && fmt[i] == 'u') { uns = 1; i++; }
        if (i < flen && fmt[i] == '*') { star = specified = 1; i++; }
        else if (i < flen && isdigit((unsigned char)fmt[i])) {
            specified = 1; count = 0;
            while (i < flen && isdigit((unsigned char)fmt[i])) {
                if (count > (INT_MAX - (fmt[i]-'0')) / 10) {
                    rc = Xtl_SetError(ip, "count too large"); break;
                }
                count = count * 10 + fmt[i++] - '0';
            }
            if (rc != XTL_OK) break;
        }
        if (type == 'x' || type == 'X' || type == '@') {
            if (type == '@' && !specified) { rc = Xtl_SetError(ip, "missing count for @ field"); break; }
            if (!scan && type == 'x' && star) { rc = Xtl_SetError(ip, "cannot use * with x field"); break; }
            if (type == 'X') b.pos = star || count > b.pos ? 0 : b.pos - count;
            else if (type == '@') b.pos = star ? (scan ? (int)inputLen : b.len) : count;
            else if (scan) b.pos = star || count > inputLen - b.pos ? (int)inputLen : b.pos + count;
            else {
                if ((rc = reserve(ip, &b, count)) != XTL_OK) break;
                if (count) memset(b.data + b.pos, 0, (size_t)count);
                b.pos += count;
            }
            if (scan && b.pos > inputLen) b.pos = (int)inputLen;
            if (!scan && b.pos > b.len) {
                int target = b.pos; b.pos = b.len;
                rc = reserve(ip, &b, target - b.pos); b.pos = target;
            }
            continue;
        }
        int size = 0, big = 0, floating = 0;
        int isnum = numeric(type, &size, &big, &floating);
        int text = type == 'a' || type == 'A' || type == 'h' || type == 'H' || type == 'b' || type == 'B';
        if (!isnum && !text) { rc = Xtl_SetError(ip, "unsupported binary field specifier \"%c\"", type); break; }
        if (arg >= objc) { rc = Xtl_SetError(ip, "not enough arguments for all format specifiers"); break; }
        Xtl_Obj *value = objv[arg++];
        if (scan) {
            int remaining = (int)inputLen - b.pos;
            int units = count;
            if (star) units = isnum ? remaining / size : (type == 'h' || type == 'H') ? remaining * 2 :
                (type == 'b' || type == 'B') ? remaining * 8 : remaining;
            int bytes = isnum ? (units > INT_MAX / size ? INT_MAX : units * size) :
                (type == 'h' || type == 'H') ? units / 2 + units % 2 :
                (type == 'b' || type == 'B') ? units / 8 + !!(units % 8) : units;
            if (bytes > remaining) break;
            Xtl_Obj *out = NULL;
            if (type == 'a' || type == 'A') {
                int n = units;
                if (type == 'A') while (n && (input[b.pos+n-1] == 0 || input[b.pos+n-1] == ' ')) n--;
                out = Tcl_NewByteArrayObj(input + b.pos, n);
                if (out) Xtl_IncrRefCount(out);
            } else if (text) {
                char *s = dt_malloc((size_t)units + 1);
                if (!s) { rc = Xtl_SetError(ip, "out of memory"); break; }
                static const char digits[] = "0123456789abcdef";
                for (int j=0; j<units; j++) {
                    int shift = (type == 'H') ? (j%2 ? 0 : 4) : (type == 'h') ? (j%2 ? 4 : 0) :
                                (type == 'B') ? 7-j%8 : j%8;
                    s[j] = digits[(input[b.pos + j / ((type=='h'||type=='H') ? 2 : 8)] >> shift) & ((type=='h'||type=='H') ? 15 : 1)];
                }
                out = Xtl_NewStringObj(s, units); dt_free(s);
            } else {
                if (specified) out = Xtl_NewListObj();
                for (int j=0; j<units; j++) {
                    uint64_t bits = 0;
                    for (int k=0; k<size; k++) bits |= (uint64_t)input[b.pos+j*size+k] << (8*(big ? size-1-k : k));
                    Xtl_Obj *item;
                    if (floating) {
                        double d;
                        if (size == 4) { uint32_t v=(uint32_t)bits; float f; memcpy(&f,&v,4); d=f; }
                        else memcpy(&d,&bits,8);
                        item = Xtl_NewDoubleObj(d);
                    } else {
                        if (!uns && size < 8 && (bits & ((uint64_t)1 << (size*8-1)))) bits |= UINT64_MAX << (size*8);
                        if (uns && size == 8 && bits > INT64_MAX) {
                            char str[32]; snprintf(str,sizeof str,"%llu",(unsigned long long)bits);
                            item = Xtl_NewStringObj(str,-1);
                        } else item = Xtl_NewIntObj((long)(int64_t)bits);
                    }
                    if (!item || (specified && Xtl_ListAppendObj(out,item) != XTL_OK)) {
                        if (item) Xtl_DecrRefCount(item);
                        if (out) Xtl_DecrRefCount(out);
                        out = NULL; break;
                    }
                    if (specified) Xtl_DecrRefCount(item); else out = item;
                }
            }
            if (!out) { rc = Xtl_SetError(ip, "out of memory"); break; }
            rc = Xtl_SetVar(ip, Xtl_GetString(value), out, 0);
            Xtl_DecrRefCount(out);
            if (rc != XTL_OK) break;
            b.pos += bytes; converted++;
        } else if (isnum) {
            int units = count, available = 1;
            if (specified) {
                if (Xtl_ListObjLength(ip, value, &available) != XTL_OK) { rc = XTL_ERROR; break; }
                if (star) units = available;
                if (units > available) { rc = Xtl_SetError(ip, "number of elements in list does not match count"); break; }
            }
            if (units > INT_MAX / size || (rc = reserve(ip, &b, units * size)) != XTL_OK) { rc = XTL_ERROR; break; }
            for (int j=0; j<units; j++) {
                Xtl_Obj *item = value;
                if (specified && Xtl_ListObjIndex(ip, value, j, &item) != XTL_OK) { rc = XTL_ERROR; break; }
                uint64_t bits;
                if (floating) {
                    double d;
                    if (Xtl_GetDoubleFromObj(ip,item,&d) != XTL_OK) {
                        if (specified) Xtl_DecrRefCount(item);
                        rc = XTL_ERROR; break;
                    }
                    if (size == 4) { float f=(float)d; uint32_t v; memcpy(&v,&f,4); bits=v; }
                    else memcpy(&bits,&d,8);
                } else {
                    long v;
                    if (Xtl_GetIntFromObj(ip,item,&v) != XTL_OK) {
                        if (specified) Xtl_DecrRefCount(item);
                        rc = XTL_ERROR; break;
                    }
                    bits=(uint64_t)v;
                }
                if (specified) Xtl_DecrRefCount(item);
                for (int k=0; k<size; k++) b.data[b.pos++] = (unsigned char)(bits >> (8*(big ? size-1-k : k)));
            }
        } else {
            Tcl_Size n;
            unsigned char *s = Tcl_GetByteArrayFromObj(value, &n);
            if (!s) { rc = Xtl_SetError(ip, "invalid byte string"); break; }
            int units = star ? (int)n : count;
            int bytes = (type == 'h' || type == 'H') ? units/2 + units%2 :
                (type == 'b' || type == 'B') ? units/8 + !!(units%8) : units;
            if ((rc = reserve(ip, &b, bytes)) != XTL_OK) break;
            if (bytes) memset(b.data+b.pos, type == 'A' ? ' ' : 0, (size_t)bytes);
            for (int j=0; j<units && j<n; j++) {
                if (type == 'a' || type == 'A') b.data[b.pos+j]=s[j];
                else {
                    int v = (type == 'h' || type == 'H') ? hexval(s[j]) : (s[j]=='0' || s[j]=='1' ? s[j]-'0' : -1);
                    if (v < 0) { rc = Xtl_SetError(ip, "invalid digit in binary format"); break; }
                    int shift = type=='H' ? (j%2 ? 0 : 4) : type=='h' ? (j%2 ? 4 : 0) : type=='B' ? 7-j%8 : j%8;
                    b.data[b.pos+j/((type=='h'||type=='H') ? 2 : 8)] |= (unsigned char)(v << shift);
                }
            }
            b.pos += bytes;
        }
    }
    if (rc == XTL_OK) {
        if (scan) {
            Xtl_Obj *o = Xtl_NewIntObj(converted);
            if (!o) rc = Xtl_SetError(ip,"out of memory");
            else { Xtl_SetObjResult(ip,o); Xtl_DecrRefCount(o); }
        } else rc = byte_result(ip,b.data,b.len);
    }
    dt_free(b.data);
    return rc;
}

static int codec(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int decode)
{
    if (objc < 4) return Xtl_WrongArgs(ip, decode ? "binary decode encoding ?options? data" : "binary encode encoding ?options? data");
    const char *encoding = Xtl_GetString(objv[2]);
    int hex = !strcmp(encoding,"hex"), base64 = !strcmp(encoding,"base64"), strict = 0, maxlen = 0;
    const char *wrap = "\n"; int wraplen = 1;
    if (!hex && !base64) return Xtl_SetError(ip,"unsupported binary encoding \"%s\"", encoding);
    for (int i=3; i<objc-1; i++) {
        const char *opt = Xtl_GetString(objv[i]);
        if (decode && !strcmp(opt,"-strict")) strict=1;
        else if (!decode && base64 && !strcmp(opt,"-maxlen") && i+1<objc-1) {
            long v; if (Xtl_GetIntFromObj(ip,objv[++i],&v) != XTL_OK) return XTL_ERROR;
            if (v > INT_MAX || v < 0) return Xtl_SetError(ip,"invalid maximum line length");
            maxlen=(int)v;
        } else if (!decode && base64 && !strcmp(opt,"-wrapchar") && i+1<objc-1)
            wrap=Xtl_GetStringFromObj(objv[++i],&wraplen);
        else return Xtl_SetError(ip,"bad option \"%s\"",opt);
    }
    Tcl_Size n;
    unsigned char *s = Tcl_GetBytesFromObj(ip,objv[objc-1],&n);
    if (!s) return XTL_ERROR;
    Buffer b={0}; int rc=XTL_OK;
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!decode) {
        int line=0;
        for (int i=0; i<n;) {
            char group[4]; int count;
            if (hex) { group[0]="0123456789abcdef"[s[i]>>4]; group[1]="0123456789abcdef"[s[i++]&15]; count=2; }
            else {
                int left=(int)n-i, a=s[i++], c=left>1?s[i++]:0, d=left>2?s[i++]:0;
                group[0]=alphabet[a>>2]; group[1]=alphabet[((a&3)<<4)|(c>>4)];
                group[2]=left>1?alphabet[((c&15)<<2)|(d>>6)]:'=';
                group[3]=left>2?alphabet[d&63]:'='; count=4;
            }
            if (maxlen && line && line+count>maxlen) {
                if ((rc=reserve(ip,&b,wraplen))!=XTL_OK) break;
                memcpy(b.data+b.pos,wrap,(size_t)wraplen); b.pos+=wraplen; line=0;
            }
            if ((rc=reserve(ip,&b,count))!=XTL_OK) break;
            memcpy(b.data+b.pos,group,(size_t)count); b.pos+=count; line+=count;
        }
    } else {
        int acc=0, bits=0, ended=0, digits=0, pads=0;
        for (int i=0;i<n;i++) {
            int v;
            if (hex) v=hexval(s[i]);
            else {
                const char *p = s[i] ? strchr(alphabet,s[i]) : NULL;
                v=p ? (int)(p-alphabet) : -1;
                if (s[i]=='=') {
                    if (strict && (digits % 4 < 2 || ++pads > (digits % 4 == 2 ? 2 : 1))) {
                        rc=Xtl_SetError(ip,"invalid padding in base64 data"); break;
                    }
                    ended=1; continue;
                }
            }
            digits++;
            if (v<0 || ended) {
                if (!strict && (base64 || isspace(s[i]))) continue;
                rc=Xtl_SetError(ip,"invalid character in encoded data"); break;
            }
            acc=(acc << (hex?4:6)) | v; bits += hex?4:6;
            if (bits>=8) {
                bits-=8;
                if ((rc=reserve(ip,&b,1))!=XTL_OK) break;
                b.data[b.pos++]=(unsigned char)(acc>>bits);
                acc &= (1<<bits)-1;
            }
        }
        if (rc==XTL_OK && base64 && digits % 4 == 1)
            rc=Xtl_SetError(ip,"incomplete base64 data");
    }
    if (rc==XTL_OK) {
        if (decode) rc=byte_result(ip,b.data,b.len);
        else {
            Xtl_Obj *o=Xtl_NewStringObj((const char *)(b.data ? b.data : (unsigned char *)""),b.len);
            if (!o) rc=Xtl_SetError(ip,"out of memory");
            else { Xtl_SetObjResult(ip,o); Xtl_DecrRefCount(o); }
        }
    }
    dt_free(b.data); return rc;
}

static int binary_cmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip,"binary subcommand ?arg ...?");
    const char *sub = Xtl_GetString(objv[1]);
    if (!strcmp(sub,"format")) return fields(ip,objc,objv,0);
    if (!strcmp(sub,"scan")) return fields(ip,objc,objv,1);
    if (!strcmp(sub,"encode")) return codec(ip,objc,objv,0);
    if (!strcmp(sub,"decode")) return codec(ip,objc,objv,1);
    return Xtl_SetError(ip,"bad binary subcommand \"%s\"",sub);
}

int Xtl_BinaryCmdInit(Xtl_Interp *ip)
{
    return Xtl_CreateObjCommand(ip,"binary",binary_cmd,NULL,NULL);
}

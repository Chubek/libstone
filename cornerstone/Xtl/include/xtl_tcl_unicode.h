#ifndef XTL_TCL_UNICODE_H
#define XTL_TCL_UNICODE_H

#include <wchar.h>

#define TCL_COMBINE 0x1000000

typedef enum {
    TCL_NFC, TCL_NFD, TCL_NFKC, TCL_NFKD
} Tcl_UnicodeNormalizationForm;

int Tcl_UtfToNormalized(Tcl_Interp *interp, const char *src, Tcl_Size numBytes,
        Tcl_UnicodeNormalizationForm normForm, int profile, char *dst,
        Tcl_Size dstLen, Tcl_Size *dstWrotePtr);
int Tcl_UtfToNormalizedDString(Tcl_Interp *interp, const char *src, Tcl_Size numBytes,
        Tcl_UnicodeNormalizationForm normForm, int profile, Tcl_DString *dstPtr);

Tcl_Size Tcl_UtfToChar16(const char *, unsigned short *);
Tcl_Size Tcl_UtfToWChar(const char *, wchar_t *);
Tcl_Size Tcl_Char16Len(const unsigned short *);
Tcl_Size Tcl_WCharLen(const wchar_t *);
char *Tcl_Char16ToUtfDString(const unsigned short *, Tcl_Size, Tcl_DString *);
char *Tcl_WCharToUtfDString(const wchar_t *, Tcl_Size, Tcl_DString *);
unsigned short *Tcl_UtfToChar16DString(const char *, Tcl_Size, Tcl_DString *);
wchar_t *Tcl_UtfToWCharDString(const char *, Tcl_Size, Tcl_DString *);

int Tcl_UniCharIsAlnum(int);
int Tcl_UniCharIsAlpha(int);
int Tcl_UniCharIsControl(int);
int Tcl_UniCharIsDigit(int);
int Tcl_UniCharIsGraph(int);
int Tcl_UniCharIsLower(int);
int Tcl_UniCharIsPrint(int);
int Tcl_UniCharIsPunct(int);
int Tcl_UniCharIsSpace(int);
int Tcl_UniCharIsUpper(int);
int Tcl_UniCharIsWordChar(int);
int Tcl_UniCharToUpper(int);
int Tcl_UniCharToLower(int);
int Tcl_UniCharToTitle(int);
Tcl_Size Tcl_UtfToUpper(char *);
Tcl_Size Tcl_UtfToLower(char *);
Tcl_Size Tcl_UtfToTitle(char *);

#endif

/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfvalidate.c -lm -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFVALIDATE
#include "mulib-pdfvalidate.h"
#include <assert.h>
#include <stdio.h>
int main(void){static const char pdf[]="%PDF-1.4\n1 0 obj\n<< /Type /XRef /Root 1 0 R >>\nendobj\nstartxref\n9\n%%EOF\n";mulib_pdfvalidate_report_t r;int ok=mulib_pdfvalidate_scan((mulib_typecore_slice_t){(const unsigned char*)pdf,sizeof pdf-1},&r);printf("valid=%d pdf=%u.%u objects=%zu table=%d stream=%d\n",ok,r.major,r.minor,r.objects,r.xref_table,r.xref_stream);return 0;}

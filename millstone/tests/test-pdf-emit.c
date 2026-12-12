/* Compile with -Ikernels. Optional argument saves the integration fixture. */
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_PDF
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFANNOT
#define MULIB_IMPL_PDFCANVAS
#define MULIB_IMPL_PDFFONT
#define MULIB_IMPL_PDFIMAGE
#define MULIB_IMPL_PDFMETADATA
#define MULIB_IMPL_PDFOUTLINE
#define MULIB_IMPL_PDFSTRUCTURE
#include "mulib-pdf.h"
#include "mulib-pdfannot.h"
#include "mulib-pdfcanvas.h"
#include "mulib-pdffont.h"
#include "mulib-pdfimage.h"
#include "mulib-pdfmetadata.h"
#include "mulib-pdfoutline.h"
#include "mulib-pdfstructure.h"
#include <assert.h>

static void graphics(void)
{
    mulib_pdf_t d = {0};
    mulib_buffer_t bytes = {0};
    size_t p;
    double m[] = {1,0,0,1,20,20};
    double xy[] = {0,0,10,20,30,40,50,60};
    assert(!mulib_pdf_add_page(&d, 200, 200, &p));
    assert(mulib_pdf_restore(&d,p) == MULIB_PDF_EINVAL);
    assert(!mulib_pdf_save(&d,p));
    assert(!mulib_pdf_concat(&d,p,m));
    assert(!mulib_pdf_cubic(&d,p,xy,2));
    xy[7] = NAN;
    assert(mulib_pdf_cubic(&d,p,xy,2) == MULIB_PDF_EINVAL);
    assert(mulib_pdf_write(&d,&bytes) == MULIB_PDF_EINVAL && !bytes.length);
    assert(!mulib_pdf_restore(&d,p));
    assert(!mulib_pdf_write(&d,&bytes));
    assert(strstr(d.pages[p].content.data, "20.000 cm\n2.000 w 0.000 0.000 m "));
    assert(strstr(d.pages[p].content.data, "60.000 c S\nQ\n"));
    mulib_pdf_free(&d);
    mulib_buffer_free(&bytes);
}

static mulib_typecore_slice_t slice(mulib_typecore_buf_t b)
{
    return (mulib_typecore_slice_t){b.data,b.size};
}

int main(int argc, char **argv)
{
    graphics();
    mulib_typecore_buf_t obj[11] = {0}, content = {0}, pdf = {0};
    mulib_typecore_slice_t bodies[11];
    mulib_pdfmetadata_table_t meta = {0};
    mulib_pdfimage_view_t image;
    unsigned char rgb[] = {255,0,0,0,255,0};
    assert(mulib_typecore_text(&obj[0], "<< /Type /Catalog /Pages 2 0 R /Outlines 9 0 R >>"));
    assert(mulib_typecore_text(&obj[1], "<< /Type /Pages /Kids [3 0 R] /Count 1 >>"));
    assert(mulib_typecore_text(&obj[2],
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Contents 4 0 R "
        "/Resources << /Font << /F1 5 0 R >> /XObject << /Im1 6 0 R >> >> /Annots [7 0 R] >>"));
    assert(mulib_typecore_text(&content,"BT /F1 16 Tf 30 250 Td (Quoistone) Tj ET\n"));
    assert(mulib_pdfcanvas_image(1,30,100,100,50,&content));
    assert(mulib_pdfstructure_stream(slice(content),&obj[3]));
    assert(!mulib_pdffont_standard("Courier /Bad",&obj[4]));
    assert(mulib_pdffont_standard("Courier-Bold",&obj[4]));
    assert(mulib_pdfimage_open(&image,rgb,sizeof rgb));
    assert(!mulib_pdfimage_xobject(&image,SIZE_MAX,2,3,&obj[5]));
    assert(!mulib_pdfimage_xobject(&image,2,2,3,&obj[5]));
    assert(mulib_pdfimage_xobject(&image,2,1,3,&obj[5]));
    assert(mulib_pdfannot_text(10,10,30,30,"A (note)",&obj[6]));
    assert(mulib_pdfmetadata_set(&meta,"Title","Test \xF0\x9F\x8C\x8D"));
    assert(mulib_pdfmetadata_info(&meta,&obj[7]));
    size_t original = obj[7].size;
    assert(mulib_pdfmetadata_set(&meta,"Author","\xff"));
    assert(!mulib_pdfmetadata_info(&meta,&obj[7]) && obj[7].size == original);
    assert(mulib_pdfoutline_root(10,2,&obj[8]));
    assert(mulib_pdfoutline_item(9,10,2,0,3,"First",&obj[9]));
    assert(mulib_pdfoutline_item(9,10,2,1,3,"Second",&obj[10]));
    for (size_t i=0; i<11; ++i) bodies[i]=slice(obj[i]);
    assert(!mulib_pdfstructure_write(bodies,11,12,8,&pdf) && !pdf.size);
    assert(mulib_pdfstructure_write(bodies,11,1,8,&pdf));
    assert(!mulib_pdfstructure_write(bodies,11,1,8,&pdf));
    assert(mulib_typecore_ends(&pdf));
    const char *tail = (const char *)pdf.data + pdf.size - 100;
    const char *start = strstr(tail,"startxref\n");
    size_t xref;
    assert(start && sscanf(start,"startxref%zu",&xref)==1 && xref < pdf.size);
    const char *entries = (const char *)pdf.data + xref;
    assert(!strncmp(entries,"xref\n0 12\n",10));
    for (size_t i=1; i<=11; ++i) {
        size_t pos, id;
        assert(sscanf(entries+10+20*i,"%zu",&pos)==1 && pos<xref);
        assert(sscanf((const char *)pdf.data+pos,"%zu",&id)==1 && id==i);
    }
    if (argc == 2) {
        FILE *f = fopen(argv[1],"wb");
        assert(f && fwrite(pdf.data,1,pdf.size,f)==pdf.size && !fclose(f));
    }
    for (size_t i=0; i<11; ++i) mulib_typecore_free(&obj[i]);
    mulib_typecore_free(&content);
    mulib_typecore_free(&pdf);
    mulib_pdfmetadata_destroy(&meta);
    return 0;
}

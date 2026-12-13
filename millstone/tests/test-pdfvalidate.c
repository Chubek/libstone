/* Standalone API contract test for mulib-pdfvalidate. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFVALIDATE
#include "mulib-pdfvalidate.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    char good[512];
    const char *head =
        "%PDF-1.4\n"
        "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
        "2 0 obj\n<< /Type /Pages /Count 0 >>\nendobj\n";
    size_t head_len = strlen(head), xref_pos;
    memcpy(good, head, head_len);
    xref_pos = head_len;
    int good_len = snprintf(good + head_len, sizeof good - head_len,
                            "xref\n0 3\n0000000000 65535 f \n"
                            "0000000009 00000 n \n0000000060 00000 n \n"
                            "trailer\n<< /Size 3 /Root 1 0 R >>\n"
                            "startxref\n%zu\n%%%%EOF\n",
                            xref_pos);
    assert(good_len > 0);
    good_len += (int)head_len;
    static const char stream[] =
        "%PDF-1.5\n"
        "1 0 obj\n<< /Type /XRef /Root 1 0 R >>\nendobj\n"
        "startxref\n9\n%%EOF\n";
    static const char preamble[] = "junk\n%PDF-1.7\n";
    mulib_pdfvalidate_report_t report;
    unsigned major = 0, minor = 0;

    assert(mulib_pdfvalidate_header(
        (mulib_typecore_slice_t){(const unsigned char *)preamble,
                                 sizeof preamble - 1}, &major, &minor));
    assert(major == 1 && minor == 7);
    assert(!mulib_pdfvalidate_header(
        (mulib_typecore_slice_t){(const unsigned char *)"%PDF-x.y", 8},
        &major, &minor));

    assert(mulib_pdfvalidate_scan(
        (mulib_typecore_slice_t){(const unsigned char *)good,
                                 (size_t)good_len},
        &report));
    assert(report.header && report.eof && report.startxref
           && report.xref_table && !report.xref_stream && report.trailer
           && report.root && report.objects == 2);
    assert(report.major == 1 && report.minor == 4);
    assert(mulib_pdfvalidate_scan(
        (mulib_typecore_slice_t){(const unsigned char *)stream,
                                 sizeof stream - 1}, &report));
    assert(report.valid && report.xref_stream && !report.xref_table
           && report.root);
    assert(!mulib_pdfvalidate_scan(
        (mulib_typecore_slice_t){(const unsigned char *)"%PDF-1.4\n%%EOF\n", 14},
        &report));
    assert(!report.startxref && !report.valid);
    assert(!mulib_pdfvalidate_scan(
        (mulib_typecore_slice_t){(const unsigned char *)"not a pdf", 9},
        &report));
    assert(!report.valid);
    return 0;
}

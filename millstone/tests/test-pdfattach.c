#include <stdlib.h>
#include <stddef.h>
static long allocations = -1;
static void *test_realloc(void *p, size_t n)
{
    if (allocations == 0) return NULL;
    if (allocations > 0) --allocations;
    return realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFATTACH
#include "mulib-pdfattach.h"
#include <assert.h>
#include <string.h>

static void equal(const mulib_typecore_buf_t *b, const void *s, size_t n)
{
    assert(b->size == n && !memcmp(b->data, s, n));
}

int main(void)
{
    mulib_typecore_buf_t b = {0};
    static const unsigned char data[] = {0, '\n', 'e', 'n', 'd', 's', 't', 'r', 'e', 'a', 'm', 255};
    static const char prefix[] = "<< /Type /EmbeddedFile /Length 12 /Subtype /application#2Foctet-stream >>\nstream\n";
    static const char suffix[] = "\nendstream";
    mulib_pdfattach_entry_t names[] = {{"a", 3}, {"aa", 4}, {"\xF0\x9F\x98\x80", 5}};
    assert(mulib_pdfattach_stream(data, sizeof data, "application/octet-stream", &b));
    assert(b.size == sizeof prefix - 1 + sizeof data + sizeof suffix - 1);
    assert(!memcmp(b.data, prefix, sizeof prefix - 1));
    assert(!memcmp(b.data + sizeof prefix - 1, data, sizeof data));
    assert(!memcmp(b.data + sizeof prefix - 1 + sizeof data, suffix, sizeof suffix - 1));
    mulib_typecore_free(&b);
    assert(mulib_pdfattach_stream(NULL, 0, NULL, &b));
    equal(&b, "<< /Type /EmbeddedFile /Length 0 >>\nstream\n\nendstream",
          sizeof("<< /Type /EmbeddedFile /Length 0 >>\nstream\n\nendstream") - 1);
    mulib_typecore_free(&b);
    assert(mulib_pdfattach_filespec("a(\xC3\xA9).txt", "ok", 7, &b));
    equal(&b, "<< /Type /Filespec /F <FEFF0061002800E90029002E007400780074> /UF <FEFF0061002800E90029002E007400780074> /Desc <FEFF006F006B> /EF << /F 7 0 R /UF 7 0 R >> >>",
          sizeof("<< /Type /Filespec /F <FEFF0061002800E90029002E007400780074> /UF <FEFF0061002800E90029002E007400780074> /Desc <FEFF006F006B> /EF << /F 7 0 R /UF 7 0 R >> >>") - 1);
    mulib_typecore_free(&b);
    assert(mulib_pdfattach_names(names, 3, &b));
    equal(&b, "<< /Names [ <FEFF0061> 3 0 R <FEFF00610061> 4 0 R <FEFFD83DDE00> 5 0 R ] >>",
          sizeof("<< /Names [ <FEFF0061> 3 0 R <FEFF00610061> 4 0 R <FEFFD83DDE00> 5 0 R ] >>") - 1);
    mulib_typecore_free(&b);

    assert(mulib_typecore_text(&b, "unchanged"));
    assert(!mulib_pdfattach_stream(NULL, 1, NULL, &b));
    assert(!mulib_pdfattach_stream(data, sizeof data, "bad mime", &b));
    assert(!mulib_pdfattach_filespec("\xC0\x80", NULL, 1, &b));
    assert(!mulib_pdfattach_filespec("a", NULL, 0, &b));
    assert(!mulib_pdfattach_filespec("a", "\xFF", 1, &b));
    names[1].name = "a";
    assert(!mulib_pdfattach_names(names, 3, &b));
    names[1].name = "0";
    assert(!mulib_pdfattach_names(names, 3, &b));
    assert(!mulib_pdfattach_names(names, 0, &b));
    equal(&b, "unchanged", 9);
    mulib_typecore_free(&b);

    /* Fail each allocation, including the final append to the caller. */
    names[1].name = "aa";
    for (long n = 0; n < 20; ++n) {
        int ok;
        allocations = -1;
        assert(mulib_typecore_text(&b, "unchanged"));
        allocations = n;
        ok = mulib_pdfattach_names(names, 3, &b);
        if (!ok) equal(&b, "unchanged", 9);
        mulib_typecore_free(&b);
        if (ok) break;
        assert(n != 19);
    }
    return 0;
}

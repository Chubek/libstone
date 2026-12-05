#include <assert.h>
#include <math.h>
#include <string.h>
#include "mulib-scrape-fingerprint.h"

static int same(msk_view v, const char *s) {
    return v.p && v.n == strlen(s) && !memcmp(v.p, s, v.n);
}

int main(void) {
    const char *html = "<main><p hidden>secret</p><p id='' class='a b'>"
                       "Hi &amp; bye<script>ignored</script></p></main>";
    mulib_scrape_documentir d = {0};
    assert(mulib_scrape_ir_parse(&d, html, strlen(html), 32, 8));
    assert(d.count == 8);
    msk_view value = {"unchanged", 9};
    assert(mulib_scrape_ir_attr_find(&d, 2, "HIDDEN", &value));
    assert(value.p && value.n == 0);
    assert(mulib_scrape_ir_attr_find(&d, 4, "id", &value));
    assert(value.p && value.n == 0);
    value = msk_v("unchanged");
    assert(!mulib_scrape_ir_attr_find(&d, 4, "absent", &value));
    assert(same(value, "unchanged"));
    assert(mulib_scrape_ir_attr_find(&d, 4, "CLASS", NULL));
    assert(same(mulib_scrape_ir_attr_get(&d, 4, "class"), "a b"));
    assert(mulib_scrape_ir_match(&d, 4, "p.a.b"));
    msk_buf text = {0};
    assert(mulib_scrape_ir_text(&d, 0, &text));
    assert(!strcmp(text.p, "Hi & bye"));
    msk_free(&text);

    mulib_scrape_fingerprint a, b;
    assert(mulib_scrape_fingerprint_make(&d, 4, &a));
    assert(fabs(mulib_scrape_fingerprint_similarity(a, a) - 1.0) < 1e-12);
    b = a;
    b.id = 42;
    assert(fabs(mulib_scrape_fingerprint_similarity(a, b) - .9) < 1e-12);
    assert(mulib_scrape_fingerprint_similarity(a, b) ==
           mulib_scrape_fingerprint_similarity(b, a));
    assert(!mulib_scrape_fingerprint_make(&d, 0, &b));
    assert(!mulib_scrape_fingerprint_make(&d, 3, &b));

    char *old = d.html;
    assert(!mulib_scrape_ir_parse(&d, "<a", 2, 32, 8));
    assert(d.html == old && same(mulib_scrape_ir_tag(&d, 4), "p"));
    assert(!mulib_scrape_ir_parse(&d, html, strlen(html), 2, 8));
    assert(d.html == old);
    assert(!mulib_scrape_ir_parse(&d, "<a><b></b></a>", 14, 32, 1));
    assert(d.html == old);
    mulib_scrape_ir_free(&d);
    return 0;
}

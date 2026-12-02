#include <assert.h>
#include <stddef.h>
#include <stdlib.h>

static size_t allocation_count;
static size_t fail_at;

static int fail_allocation(void)
{
    return ++allocation_count == fail_at;
}

static void *test_malloc(size_t size)
{
    return fail_allocation() ? NULL : malloc(size);
}

static void *test_calloc(size_t count, size_t size)
{
    return fail_allocation() ? NULL : calloc(count, size);
}

static void *test_realloc(void *ptr, size_t size)
{
    return fail_allocation() ? NULL : realloc(ptr, size);
}

#define malloc test_malloc
#define calloc test_calloc
#define realloc test_realloc
#include "mulib-scrape-template.h"
#undef malloc
#undef calloc
#undef realloc

static void check_parse_allocation_failures(void)
{
    const char before[] = "<p>before</p>";
    const char after[] =
        "<main id='row'><i a='1' b='2' c='3' d='4' e='5' f='6' g='7' h='8'>a</i>"
        "<b>b</b><i>c</i><b>d</b></main>";
    mulib_scrape_documentir document = {0};
    assert(mulib_scrape_ir_parse(&document, before, sizeof before - 1, 64, 16));
    const char *original = document.html;
    for (size_t step = 1; ; step++) {
        allocation_count = 0;
        fail_at = step;
        if (mulib_scrape_ir_parse(&document, after, sizeof after - 1, 64, 16)) {
            assert(step > allocation_count);
            assert(mulib_scrape_ir_match(&document, 1, "main#row"));
            break;
        }
        assert(step <= allocation_count);
        assert(document.html == original && strcmp(document.html, before) == 0);
    }
    fail_at = 0;
    mulib_scrape_ir_free(&document);
}

static void check_template_allocation_failures(void)
{
    const char html[] = "<div><b>A</b></div><div><b>B</b></div>";
    const size_t roots[] = {1, 4};
    mulib_scrape_documentir document = {0};
    mulib_scrape_template template = {0};
    assert(mulib_scrape_ir_parse(&document, html, sizeof html - 1, 32, 16));
    assert(mulib_scrape_template_learn(&document, roots, 2, &template));
    const mulib_scrape_template_field *original = template.fields;
    for (size_t step = 1; ; step++) {
        allocation_count = 0;
        fail_at = step;
        if (mulib_scrape_template_learn(&document, roots, 2, &template)) {
            assert(step > allocation_count);
            assert(template.count == 1);
            break;
        }
        assert(step <= allocation_count);
        assert(template.fields == original && template.count == 1);
    }
    fail_at = 0;
    mulib_scrape_template_free(&template);
    mulib_scrape_ir_free(&document);
}

int main(void)
{
    check_parse_allocation_failures();
    check_template_allocation_failures();
    return 0;
}

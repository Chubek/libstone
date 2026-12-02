#include "mulib-scrape-engine.h"

#include <cassert>
#include <cstring>

static int allow(void *, const char *url)
{
    return std::strcmp(url, "https://example.test/") == 0;
}

static int fetch(void *, const char *, msk_buf *body, unsigned *status)
{
    *status = 200;
    return msk_put(body, "<article>MuLIB &amp; C++</article>");
}

static int extract(const mulib_scrape_pipeline_context *ctx, msk_view,
                   msk_buf *out, void *)
{
    return mulib_scrape_ir_match(ctx->document, 1, "article") &&
           mulib_scrape_ir_text(ctx->document, 1, out);
}

int main()
{
    const mulib_scrape_engine_config config = {fetch, allow, nullptr, 1024, 32, 16, 1024};
    const mulib_scrape_stage stage = {"article text", extract, nullptr};
    mulib_scrape_engine_report report{};
    msk_buf output{};
    assert(mulib_scrape_engine_run_ex(&config, "https://example.test/", &stage,
                                     1, &output, &report) == MULIB_SCRAPE_ENGINE_OK);
    assert(report.status == 200 && msk_eq(msk_span(output.p, output.n), msk_v("MuLIB & C++")));
    msk_free(&output);
}

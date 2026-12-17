#ifndef MULIB_SCRAPE_GRID_H
#define MULIB_SCRAPE_GRID_H
#include "mulib-scrape-documentir.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { char **cells; size_t rows, cols; } mulib_scrape_grid;

/* Initialize outputs to zero; failed extraction preserves the previous grid. */
static inline void mulib_scrape_grid_free(mulib_scrape_grid *g) {
    if (!g) return;
    for (size_t i = 0; i < g->rows * g->cols; i++) free(g->cells[i]);
    free(g->cells);
    g->cells = NULL; g->rows = g->cols = 0;
}
static inline size_t msk_grid_span(msk_view v, size_t max) {
    if (!v.n) return 1;
    size_t n = 0;
    for (size_t i = 0; i < v.n; i++) {
        unsigned c = (unsigned char)v.p[i];
        if (c < '0' || c > '9' || (size_t)(c-'0') > max || n > (max-(c-'0'))/10) return 0;
        n = n*10 + c-'0';
    }
    return n && n <= max ? n : 0;
}
static inline size_t msk_grid_ancestor(const mulib_scrape_documentir *d, size_t n, const char *tag) {
    for (size_t p = d->nodes[n].parent; p != MSK_NPOS; p = d->nodes[p].parent)
        if (msk_ieq(mulib_scrape_ir_tag(d,p),msk_v(tag))) return p;
    return MSK_NPOS;
}
/* Next node in preorder, confined to root's subtree. */
static inline size_t msk_grid_next(const mulib_scrape_documentir *d, size_t root, size_t node, int descend) {
    if (descend && d->nodes[node].first != MSK_NPOS) return d->nodes[node].first;
    while (node != root && d->nodes[node].next == MSK_NPOS) node = d->nodes[node].parent;
    return node == root ? MSK_NPOS : d->nodes[node].next;
}
/* Expand positive spans; nested tables do not contribute rows or cells. Nested
 * table text inside an outer cell is included by the shared text extractor. */
static inline int mulib_scrape_grid_extract(const mulib_scrape_documentir *d, size_t table, size_t max_rows, size_t max_cols, mulib_scrape_grid *out) {
    if (!d || !out || table >= d->count || !msk_ieq(mulib_scrape_ir_tag(d,table),msk_v("table")) ||
        !max_rows || !max_cols || max_rows > 10000 || max_cols > 10000 || max_rows > 1000000/max_cols) return 0;
    mulib_scrape_grid tmp = MSK_ZERO_INIT, g = MSK_ZERO_INIT;
    tmp.rows = max_rows; tmp.cols = max_cols;
    tmp.cells = (char **)calloc(max_rows*max_cols,sizeof(char *));
    if (!tmp.cells) return 0;
    size_t row = 0, usedr = 0, usedc = 0;
    for (size_t i = msk_grid_next(d,table,table,1); i != MSK_NPOS;) {
        msk_view tag = mulib_scrape_ir_tag(d,i);
        if (msk_ieq(tag,msk_v("table"))) { i = msk_grid_next(d,table,i,0); continue; }
        if (!msk_ieq(tag,msk_v("tr"))) { i = msk_grid_next(d,table,i,1); continue; }
        if (row >= max_rows) goto fail;
        size_t col = 0;
        for (size_t j = msk_grid_next(d,i,i,1); j != MSK_NPOS;) {
            msk_view t = mulib_scrape_ir_tag(d,j);
            if (msk_ieq(t,msk_v("table")) || msk_ieq(t,msk_v("tr"))) { j = msk_grid_next(d,i,j,0); continue; }
            if (!msk_ieq(t,msk_v("td")) && !msk_ieq(t,msk_v("th"))) { j = msk_grid_next(d,i,j,1); continue; }
            while (col < max_cols && tmp.cells[row*max_cols+col]) col++;
            size_t rs = msk_grid_span(mulib_scrape_ir_attr_get(d,j,"rowspan"),max_rows);
            size_t cs = msk_grid_span(mulib_scrape_ir_attr_get(d,j,"colspan"),max_cols);
            if (!rs || !cs || rs > max_rows-row || cs > max_cols-col) goto fail;
            msk_buf b = MSK_ZERO_INIT;
            if (!mulib_scrape_ir_text(d,j,&b)) { msk_free(&b); goto fail; }
            for (size_t r = row; r < row+rs; r++) for (size_t c = col; c < col+cs; c++) {
                size_t x = r*max_cols+c;
                if (tmp.cells[x]) { msk_free(&b); goto fail; }
                tmp.cells[x] = msk_dup(msk_span(b.p,b.n));
                if (!tmp.cells[x]) { msk_free(&b); goto fail; }
            }
            msk_free(&b);
            if (row+rs > usedr) usedr = row+rs;
            if (col+cs > usedc) usedc = col+cs;
            col += cs;
            j = msk_grid_next(d,i,j,0);
        }
        row++;
        if (row > usedr) usedr = row;
        i = msk_grid_next(d,table,i,0);
    }
    g.rows = usedr; g.cols = usedc;
    if (usedr && usedc) {
        g.cells = (char **)calloc(usedr*usedc,sizeof(char *));
        if (!g.cells) goto fail;
        for (size_t r=0; r<usedr; r++) for (size_t c=0; c<usedc; c++) {
            size_t j = r*max_cols+c;
            g.cells[r*usedc+c] = tmp.cells[j]; tmp.cells[j] = NULL;
        }
    }
    mulib_scrape_grid_free(&tmp); mulib_scrape_grid_free(out); *out = g; return 1;
fail:
    mulib_scrape_grid_free(&tmp); return 0;
}
/* RFC 4180-style quoting. Spreadsheet formula safety is the caller's policy. */
static inline int mulib_scrape_grid_csv(const mulib_scrape_grid *g, msk_buf *out) {
    if (!g || !out || (g->rows && g->cols && !g->cells) || (g->cols && g->rows > SIZE_MAX/g->cols)) return 0;
    msk_buf b = MSK_ZERO_INIT;
    for (size_t r=0; r<g->rows; r++) {
        for (size_t c=0; c<g->cols; c++) {
            const char *s = g->cells[r*g->cols+c];
            if ((c && !msk_put(&b,",")) || !msk_put(&b,"\"")) goto fail;
            for (; s && *s; s++) {
                if (*s == '"' && !msk_put(&b,"\"")) goto fail;
                if (!msk_add(&b,s,1)) goto fail;
            }
            if (!msk_put(&b,"\"")) goto fail;
        }
        if (!msk_put(&b,"\r\n")) goto fail;
    }
    if (!msk_add(out,b.p,b.n)) goto fail;
    msk_free(&b); return 1;
fail:
    msk_free(&b); return 0;
}
#ifdef __cplusplus
}
#endif
#endif

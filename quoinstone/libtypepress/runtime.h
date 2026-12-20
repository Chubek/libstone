/* Minimal ABI declarations for the Linux runtime-only example build. */
typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;
typedef struct {
  double xx, yx, xy, yy, x0, y0;
} cairo_matrix_t;
typedef struct _PangoLayout PangoLayout;
typedef struct _PangoFontDescription PangoFontDescription;
typedef struct _HyphenDict HyphenDict;
HyphenDict *hnj_hyphen_load(const char *);
void hnj_hyphen_free(HyphenDict *);
int hnj_hyphen_hyphenate2(HyphenDict *, const char *, int, char *, char *,
                          char ***, int **, int **);
cairo_surface_t *cairo_pdf_surface_create(const char *, double, double),
    *cairo_ps_surface_create(const char *, double, double),
    *cairo_svg_surface_create(const char *, double, double),
    *cairo_image_surface_create(int, int, int);
void cairo_surface_destroy(cairo_surface_t *),
    cairo_surface_finish(cairo_surface_t *);
int cairo_surface_status(cairo_surface_t *);
cairo_t *cairo_create(cairo_surface_t *);
int cairo_status(cairo_t *);
void cairo_destroy(cairo_t *), cairo_save(cairo_t *), cairo_restore(cairo_t *),
    cairo_show_page(cairo_t *), cairo_close_path(cairo_t *),
    cairo_clip(cairo_t *), cairo_fill(cairo_t *), cairo_stroke(cairo_t *),
    cairo_new_path(cairo_t *), cairo_new_sub_path(cairo_t *);
void cairo_transform(cairo_t *, const cairo_matrix_t *),
    cairo_move_to(cairo_t *, double, double),
    cairo_line_to(cairo_t *, double, double),
    cairo_set_line_width(cairo_t *, double),
    cairo_set_source_rgb(cairo_t *, double, double, double),
    cairo_arc(cairo_t *, double, double, double, double, double),
    cairo_rectangle(cairo_t *, double, double, double, double),
    cairo_curve_to(cairo_t *, double, double, double, double, double, double);
PangoLayout *pango_cairo_create_layout(cairo_t *);
PangoFontDescription *pango_font_description_from_string(const char *);
void pango_font_description_set_absolute_size(PangoFontDescription *, double),
    pango_font_description_free(PangoFontDescription *),
    pango_layout_set_font_description(PangoLayout *,
                                      const PangoFontDescription *),
    pango_layout_set_text(PangoLayout *, const char *, int),
    pango_layout_get_size(PangoLayout *, int *, int *),
    pango_cairo_show_layout(cairo_t *, PangoLayout *), g_object_unref(void *);
int pango_layout_get_baseline(PangoLayout *);

/** @file mulib-browser-runtime.h
 * @brief Bounded, caller-clocked native DOM + MicroJS document host.
 * Define MULIB_IMPL_BROWSER_RUNTIME in one C11 translation unit.
 * This is a restricted automation profile, not a conforming browser.
 */
#ifndef MULIB_BROWSER_RUNTIME_H
#define MULIB_BROWSER_RUNTIME_H
#include "mulib-microjs.h"
#include "mulib-dom.h"
#include "mulib-html-dombridge.h"
#include "mulib-browser-fetch.h"
#include "mulib-browser-eventloop.h"
#include "mulib-webtimers.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct mulib_browser_runtime mulib_browser_runtime_t;
typedef struct mulib_browser_runtime_limits
{
  mulib_html_dombridge_limits_t html;
  mulib_microjs_limits_t js;
  size_t heap_bytes, max_wrappers, max_mutations, max_text_units;
  size_t max_pending_jobs, max_jobs_per_turn;
} mulib_browser_runtime_limits_t;

typedef struct mulib_browser_runtime_turn
{
  size_t callbacks, errors;
  int checkpoint;
  mulib_microjs_error_t first_error;
} mulib_browser_runtime_turn_t;

mulib_browser_runtime_limits_t mulib_browser_runtime_default_limits (void);
mulib_browser_runtime_t *mulib_browser_runtime_create (
    const mulib_browser_runtime_limits_t *limits);
void mulib_browser_runtime_destroy (mulib_browser_runtime_t *runtime);
/* Transactional page replacement. Markup scripts remain inert. The old
 * document, realm and queued callbacks survive failure, and are discarded
 * together on success. */
mulib_html_dombridge_status_t mulib_browser_runtime_load_html (
    mulib_browser_runtime_t *, const char *, size_t);
/* Host-authorized synchronous navigation using the supplied fetch policy.
 * Returns 1 on commit; status is unchanged on failure. No implicit scripts,
 * subresource requests, redirects or credential management are added here. */
int mulib_browser_runtime_load_url (mulib_browser_runtime_t *,
    const mulib_browser_fetch_t *, const char *, unsigned *status);
/* Borrowed read-only view, valid until the next successful load/destroy. */
const mulib_dom_node_t *mulib_browser_runtime_document (
    const mulib_browser_runtime_t *);
/* Explicit host-authorized script; must be at a microtask checkpoint.
 * Output and error follow MicroJS conventions. Call step to drain jobs. */
mulib_microjs_status_t mulib_browser_runtime_eval (
    mulib_browser_runtime_t *, const char *, size_t,
    mulib_microjs_value_t *, mulib_microjs_error_t *);
/* One bounded turn: finish pending microtasks before taking a due timer.
 * A timer turn runs one timer and then a bounded microtask checkpoint.
 * now_ms is monotonic. Callback failures are reported but consumed.
 * Returns 0 on invalid/reentrant call; output then remains unchanged. */
int mulib_browser_runtime_step (mulib_browser_runtime_t *, uint64_t now_ms,
    mulib_browser_runtime_turn_t *out);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_BROWSER_RUNTIME) && !defined(MULIB_BROWSER_RUNTIME_IMPLEMENTED)
#define MULIB_BROWSER_RUNTIME_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MULIB_BR_SAFE_INTEGER_ UINT64_C(9007199254740991)

typedef struct mulib_br_page_ mulib_br_page_;
typedef struct mulib_br_wrapper_
{
  mulib_br_page_ *page;
  mulib_dom_node_t *node;
  mulib_microjs_value_t object;
} mulib_br_wrapper_;
typedef struct mulib_br_timer_
{
  uint64_t id;
  mulib_microjs_value_t function;
} mulib_br_timer_;
struct mulib_br_page_
{
  mulib_browser_runtime_limits_t limits;
  mulib_dom_document_t *document;
  mulib_microjs_t *js;
  mulib_browser_eventloop_t loop;
  mulib_webtimers_t timers;
  mulib_br_timer_ callbacks[64];
  mulib_br_wrapper_ *wrappers;
  size_t count, mutations;
  uint64_t now;
  mulib_browser_runtime_turn_t turn;
};
struct mulib_browser_runtime
{
  mulib_browser_runtime_limits_t limits;
  mulib_br_page_ *page;
  uint64_t now;
  int busy;
};

typedef struct mulib_br_job_
{
  mulib_br_page_ *page;
  mulib_microjs_value_t function;
} mulib_br_job_;

static void mulib_br_record_error_ (mulib_br_page_ *p,
    mulib_microjs_status_t status, const mulib_microjs_error_t *error)
{
  if (!p->turn.errors)
    {
      p->turn.first_error = *error;
      p->turn.first_error.code = status;
    }
  ++p->turn.errors;
}

static void mulib_br_invoke_ (mulib_br_page_ *p,
    const mulib_microjs_value_t *fn)
{
  mulib_microjs_value_t value = { 0 };
  mulib_microjs_error_t error = { 0 };
  mulib_microjs_status_t status = mulib_microjs_call (
      p->js, fn, NULL, 0, &value, &error);
  if (status != MULIB_MICROJS_OK)
    mulib_br_record_error_ (p, status, &error);
  mulib_microjs_value_free (&value);
}

static void mulib_br_job_run_ (void *ctx)
{
  mulib_br_job_ *job = ctx;
  mulib_br_invoke_ (job->page, &job->function);
}
static void mulib_br_job_free_ (void *ctx)
{
  mulib_br_job_ *job = ctx;
  mulib_microjs_value_free (&job->function);
  free (job);
}

static mulib_microjs_status_t mulib_br_queue_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  mulib_br_page_ *p = ctx;
  if (n != 1 || args[0].type != MULIB_MICROJS_FUNCTION)
    return MULIB_MICROJS_TYPE;
  if (p->loop.microtasks.len - p->loop.microtasks.head >= p->limits.max_pending_jobs)
    return MULIB_MICROJS_LIMIT;
  mulib_br_job_ *job = calloc (1, sizeof *job);
  if (!job) return MULIB_MICROJS_MEMORY;
  job->page = p;
  mulib_microjs_status_t status = mulib_microjs_value_copy (js, args, &job->function);
  if (status == MULIB_MICROJS_OK && !mulib_browser_eventloop_post_owned (
      &p->loop, mulib_br_job_run_, job, mulib_br_job_free_))
    status = MULIB_MICROJS_MEMORY;
  if (status != MULIB_MICROJS_OK) mulib_br_job_free_ (job);
  else out->type = MULIB_MICROJS_UNDEFINED;
  return status;
}

static int mulib_br_integer_ (const mulib_microjs_value_t *v, uint64_t *out)
{
  if (v->type != MULIB_MICROJS_NUMBER || !isfinite (v->number)
      || v->number < 0 || v->number > (double)MULIB_BR_SAFE_INTEGER_
      || floor (v->number) != v->number)
    return 0;
  *out = (uint64_t)v->number;
  return 1;
}

static mulib_microjs_status_t mulib_br_timeout_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  mulib_br_page_ *p = ctx;
  uint64_t delay = 0;
  if (!n || n > 2 || args[0].type != MULIB_MICROJS_FUNCTION
      || (n == 2 && !mulib_br_integer_ (&args[1], &delay)))
    return MULIB_MICROJS_TYPE;
  if (p->timers.next_id >= MULIB_BR_SAFE_INTEGER_ || UINT64_MAX - p->now < delay)
    return MULIB_MICROJS_LIMIT;
  size_t i = 0;
  while (i < 64 && p->callbacks[i].id) ++i;
  if (i == 64) return MULIB_MICROJS_LIMIT;
  mulib_microjs_status_t status = mulib_microjs_value_copy (
      js, args, &p->callbacks[i].function);
  if (status != MULIB_MICROJS_OK) return status;
  uint64_t id = mulib_webtimers_add (&p->timers, p->now, delay);
  if (!id)
    {
      mulib_microjs_value_free (&p->callbacks[i].function);
      return MULIB_MICROJS_LIMIT;
    }
  p->callbacks[i].id = id;
  out->type = MULIB_MICROJS_NUMBER;
  out->number = (double)id;
  return MULIB_MICROJS_OK;
}

static mulib_microjs_status_t mulib_br_cancel_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  (void)js;
  mulib_br_page_ *p = ctx;
  uint64_t id;
  if (n != 1 || !mulib_br_integer_ (args, &id)) return MULIB_MICROJS_TYPE;
  if (id && mulib_webtimers_cancel (&p->timers, id))
    for (size_t i = 0; i < 64; ++i)
      if (p->callbacks[i].id == id)
        {
          p->callbacks[i].id = 0;
          mulib_microjs_value_free (&p->callbacks[i].function);
          break;
        }
  out->type = MULIB_MICROJS_UNDEFINED;
  return MULIB_MICROJS_OK;
}

/* The core's public values are WTF-8. Names require an actual C string;
 * text values cross the native DOMString boundary without losing surrogates. */
static int mulib_br_name_ (const mulib_microjs_value_t *v)
{
  return v->type == MULIB_MICROJS_STRING && v->string && v->length
      && v->length <= 256 && !memchr (v->string, 0, v->length);
}

static mulib_microjs_status_t mulib_br_text_value_ (mulib_br_page_ *p,
    mulib_dom_string_t text, mulib_microjs_value_t *out)
{
  if (text.length > p->limits.max_text_units) return MULIB_MICROJS_LIMIT;
  mulib_buffer_t bytes = { 0 };
  if (!mulib_dom_string_to_wtf8 (text, &bytes)
      || !mulib_buffer_append (&bytes, "", 1))
    {
      mulib_buffer_free (&bytes);
      return MULIB_MICROJS_MEMORY;
    }
  out->type = MULIB_MICROJS_STRING;
  out->string = (char *)bytes.data;
  out->length = bytes.length - 1;
  return MULIB_MICROJS_OK;
}

static mulib_microjs_status_t mulib_br_dom_error_ (mulib_dom_error_t e)
{
  return e == MULIB_DOM_OUT_OF_MEMORY ? MULIB_MICROJS_MEMORY
      : e == MULIB_DOM_LIMIT_ERR ? MULIB_MICROJS_LIMIT : MULIB_MICROJS_TYPE;
}

static mulib_microjs_status_t mulib_br_get_text_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  (void)js; (void)args;
  mulib_br_wrapper_ *w = ctx;
  if (n) return MULIB_MICROJS_TYPE;
  /* Bound accumulation BEFORE allocating: walk descendants, which are
   * document-owned. Only Text/CDATA count, just as native textContent. */
  size_t units = 0;
  for (mulib_dom_node_t *node = mulib_dom_first_child (w->node); node; )
    {
      mulib_dom_type_t kind = mulib_dom_node_type (node);
      if (kind == MULIB_DOM_TEXT || kind == MULIB_DOM_CDATA)
        {
          size_t len = mulib_dom_node_value (node).length;
          if (len > w->page->limits.max_text_units - units)
            return MULIB_MICROJS_LIMIT;
          units += len;
        }
      mulib_dom_node_t *next = mulib_dom_first_child (node);
      if (!next)
        {
          while (node != w->node && !mulib_dom_next_sibling (node))
            node = mulib_dom_parent (node);
          if (node != w->node) next = mulib_dom_next_sibling (node);
        }
      node = next;
    }
  mulib_buffer_t buffer = { 0 };
  mulib_dom_error_t e = MULIB_DOM_OK;
  if (!mulib_dom_text_content (w->node, &buffer, &e))
    {
      mulib_buffer_free (&buffer);
      return mulib_br_dom_error_ (e);
    }
  mulib_dom_string_t text = { (const uint16_t *)buffer.data,
                             buffer.length / sizeof (uint16_t) };
  mulib_microjs_status_t status = mulib_br_text_value_ (w->page, text, out);
  mulib_buffer_free (&buffer);
  return status;
}

static mulib_microjs_status_t mulib_br_set_text_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  (void)js;
  mulib_br_wrapper_ *w = ctx;
  mulib_br_page_ *p = w->page;
  if (n != 1 || args[0].type != MULIB_MICROJS_STRING)
    return MULIB_MICROJS_TYPE;
  if (p->mutations >= p->limits.max_mutations
      || args[0].length > p->limits.max_text_units * 3)
    return MULIB_MICROJS_LIMIT;
  mulib_buffer_t text = { 0 };
  if (!mulib_dom_wtf8_to_string (args[0].string, args[0].length, &text))
    { mulib_buffer_free (&text); return MULIB_MICROJS_MEMORY; }
  mulib_dom_string_t s = { (const uint16_t *)text.data,
                          text.length / sizeof (uint16_t) };
  mulib_dom_error_t e = MULIB_DOM_OK;
  mulib_microjs_status_t status = MULIB_MICROJS_OK;
  if (s.length > p->limits.max_text_units) status = MULIB_MICROJS_LIMIT;
  else
    {
      /* Charge attempted native mutations as well: an allocator failure
       * must not provide a way to evade the host allocation quota. */
      ++p->mutations;
      if (!mulib_dom_set_text_content (w->node, s, &e))
        status = mulib_br_dom_error_ (e);
      else out->type = MULIB_MICROJS_UNDEFINED;
    }
  mulib_buffer_free (&text);
  return status;
}

static mulib_microjs_status_t mulib_br_attribute_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  (void)js;
  mulib_br_wrapper_ *w = ctx;
  if (n != 1 || !mulib_br_name_ (args)) return MULIB_MICROJS_TYPE;
  mulib_dom_node_t *attr = mulib_dom_get_attribute_node (w->node, NULL, args[0].string);
  if (!attr) { out->type = MULIB_MICROJS_NULL; return MULIB_MICROJS_OK; }
  return mulib_br_text_value_ (w->page, mulib_dom_node_value (attr), out);
}

static mulib_microjs_status_t mulib_br_wrap_ (mulib_br_page_ *,
    mulib_dom_node_t *, mulib_microjs_value_t *);

static mulib_microjs_status_t mulib_br_query_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  (void)js;
  mulib_br_wrapper_ *w = ctx;
  if (n != 1 || !mulib_br_name_ (args)) return MULIB_MICROJS_TYPE;
  mulib_dom_node_t *found = NULL;
  mulib_dom_error_t e = MULIB_DOM_OK;
  if (!mulib_dom_query_native_first (w->node, args[0].string,
      MULIB_DOM_NODE_LIMIT, &found, &e)) return mulib_br_dom_error_ (e);
  return mulib_br_wrap_ (w->page, found, out);
}

static mulib_microjs_status_t mulib_br_id_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *args, size_t n,
    mulib_microjs_value_t *out, void *ctx)
{
  (void)js;
  mulib_br_wrapper_ *w = ctx;
  if (n != 1 || args[0].type != MULIB_MICROJS_STRING)
    return MULIB_MICROJS_TYPE;
  if (args[0].length > w->page->limits.max_text_units * 3)
    return MULIB_MICROJS_LIMIT;
  mulib_buffer_t bytes = { 0 };
  if (!mulib_dom_wtf8_to_string (args[0].string, args[0].length, &bytes))
    { mulib_buffer_free (&bytes); return MULIB_MICROJS_MEMORY; }
  mulib_dom_string_t id = { (const uint16_t *)bytes.data,
                           bytes.length / sizeof (uint16_t) };
  mulib_microjs_status_t status = MULIB_MICROJS_LIMIT;
  if (id.length <= w->page->limits.max_text_units)
    status = mulib_br_wrap_ (w->page, mulib_dom_get_element_by_id (w->node, id), out);
  mulib_buffer_free (&bytes);
  return status;
}

static mulib_microjs_status_t mulib_br_method_ (mulib_microjs_t *js,
    const mulib_microjs_value_t *obj, const char *name,
    mulib_microjs_native_fn fn, void *ctx)
{
  mulib_microjs_value_t method = { 0 };
  mulib_microjs_status_t status = mulib_microjs_make_native (js, fn, ctx, &method);
  if (status == MULIB_MICROJS_OK)
    status = mulib_microjs_set_property (js, obj, name, &method);
  mulib_microjs_value_free (&method);
  return status;
}

static mulib_microjs_status_t mulib_br_wrap_ (mulib_br_page_ *p,
    mulib_dom_node_t *node, mulib_microjs_value_t *out)
{
  if (!node) { out->type = MULIB_MICROJS_NULL; return MULIB_MICROJS_OK; }
  for (size_t i = 0; i < p->count; ++i)
    if (p->wrappers[i].node == node)
      return mulib_microjs_value_copy (p->js, &p->wrappers[i].object, out);
  if (p->count >= p->limits.max_wrappers) return MULIB_MICROJS_LIMIT;
  mulib_br_wrapper_ *w = &p->wrappers[p->count];
  w->page = p; w->node = node;
  mulib_microjs_status_t status = mulib_microjs_make_object (p->js, 0, &w->object);
  if (status == MULIB_MICROJS_OK)
    status = mulib_br_method_ (p->js, &w->object, "querySelector", mulib_br_query_, w);
  if (status == MULIB_MICROJS_OK && mulib_dom_node_type (node) == MULIB_DOM_DOCUMENT)
    status = mulib_br_method_ (p->js, &w->object, "getElementById", mulib_br_id_, w);
  if (status == MULIB_MICROJS_OK && mulib_dom_node_type (node) == MULIB_DOM_ELEMENT)
    {
      status = mulib_br_method_ (p->js, &w->object, "getTextContent", mulib_br_get_text_, w);
      if (status == MULIB_MICROJS_OK)
        status = mulib_br_method_ (p->js, &w->object, "setTextContent", mulib_br_set_text_, w);
      if (status == MULIB_MICROJS_OK)
        status = mulib_br_method_ (p->js, &w->object, "getAttribute", mulib_br_attribute_, w);
    }
  if (status == MULIB_MICROJS_OK)
    status = mulib_microjs_value_copy (p->js, &w->object, out);
  if (status == MULIB_MICROJS_OK) ++p->count;
  else { mulib_microjs_value_free (&w->object); w->node = NULL; }
  return status;
}

static void mulib_br_page_free_ (mulib_br_page_ *p)
{
  if (!p) return;
  mulib_browser_eventloop_free (&p->loop);
  for (size_t i = 0; i < 64; ++i)
    mulib_microjs_value_free (&p->callbacks[i].function);
  for (size_t i = 0; i < p->count; ++i)
    mulib_microjs_value_free (&p->wrappers[i].object);
  mulib_microjs_destroy (p->js);
  mulib_dom_document_destroy (p->document);
  free (p->wrappers);
  free (p);
}

mulib_browser_runtime_limits_t mulib_browser_runtime_default_limits (void)
{
  mulib_browser_runtime_limits_t l = { 0 };
  l.html = (mulib_html_dombridge_limits_t){ 1024 * 1024, 8192, 128 };
  l.js = mulib_microjs_default_limits ();
  l.heap_bytes = 16 * 1024 * 1024;
  l.max_wrappers = 256;
  l.max_mutations = 128;
  l.max_text_units = 16384;
  l.max_pending_jobs = 128;
  l.max_jobs_per_turn = 64;
  return l;
}

mulib_browser_runtime_t *mulib_browser_runtime_create (
    const mulib_browser_runtime_limits_t *limits)
{
  mulib_browser_runtime_limits_t l = limits ? *limits : mulib_browser_runtime_default_limits ();
  if (!l.html.max_bytes || l.html.max_bytes > MULIB_DOM_STRING_LIMIT
      || !l.html.max_nodes || l.html.max_nodes > MULIB_DOM_NODE_LIMIT
      || !l.html.max_depth || l.html.max_depth > MULIB_DOM_DEPTH_LIMIT
      || !l.heap_bytes || !l.max_wrappers || l.max_wrappers > l.html.max_nodes
      || !l.max_text_units || l.max_text_units > MULIB_DOM_STRING_LIMIT / 3
      || l.max_mutations > MULIB_DOM_NODE_LIMIT - l.html.max_nodes
      || (l.max_mutations && l.max_text_units > MULIB_DOM_STRING_LIMIT / l.max_mutations)
      || !l.max_pending_jobs || l.max_pending_jobs > 65536
      || !l.max_jobs_per_turn || l.max_jobs_per_turn > l.max_pending_jobs)
    return NULL;
  mulib_browser_runtime_t *r = calloc (1, sizeof *r);
  if (r) r->limits = l;
  return r;
}

void mulib_browser_runtime_destroy (mulib_browser_runtime_t *r)
{
  if (!r || r->busy) return;
  mulib_br_page_free_ (r->page);
  free (r);
}

static mulib_html_dombridge_status_t mulib_br_load_ (
    mulib_browser_runtime_t *r, const char *html, size_t length)
{
  mulib_br_page_ *p = calloc (1, sizeof *p);
  if (!p) return MULIB_HTML_DOMBRIDGE_OUT_OF_MEMORY;
  p->limits = r->limits; p->now = r->now;
  mulib_html_dombridge_status_t status = mulib_html_dombridge_parse_ex (
      html, length, &p->limits.html, MULIB_HTML_DOMBRIDGE_INERT_SCRIPT, &p->document);
  if (status != MULIB_HTML_DOMBRIDGE_OK) goto fail;
  p->wrappers = calloc (p->limits.max_wrappers, sizeof *p->wrappers);
  p->js = mulib_microjs_create_with_heap (&p->limits.js, p->limits.heap_bytes);
  status = MULIB_HTML_DOMBRIDGE_OUT_OF_MEMORY;
  if (!p->wrappers || !p->js) goto fail;
  p->loop.microtasks.limit = p->limits.max_pending_jobs;
  p->loop.max_tasks_per_turn = p->limits.max_jobs_per_turn;
  mulib_microjs_value_t doc = { 0 };
  mulib_microjs_status_t js = mulib_br_wrap_ (p, mulib_dom_document_node (p->document), &doc);
  if (js == MULIB_MICROJS_OK) js = mulib_microjs_set_global (p->js, "document", &doc);
  mulib_microjs_value_free (&doc);
  if (js == MULIB_MICROJS_OK) js = mulib_microjs_bind (p->js, "queueMicrotask", mulib_br_queue_, p);
  if (js == MULIB_MICROJS_OK) js = mulib_microjs_bind (p->js, "setTimeout", mulib_br_timeout_, p);
  if (js == MULIB_MICROJS_OK) js = mulib_microjs_bind (p->js, "clearTimeout", mulib_br_cancel_, p);
  if (js != MULIB_MICROJS_OK)
    {
      status = js == MULIB_MICROJS_LIMIT ? MULIB_HTML_DOMBRIDGE_LIMIT
          : js == MULIB_MICROJS_MEMORY ? MULIB_HTML_DOMBRIDGE_OUT_OF_MEMORY
          : MULIB_HTML_DOMBRIDGE_INVALID_ARGUMENT;
      goto fail;
    }
  mulib_br_page_free_ (r->page);
  r->page = p;
  return MULIB_HTML_DOMBRIDGE_OK;
fail:
  mulib_br_page_free_ (p);
  return status;
}

mulib_html_dombridge_status_t mulib_browser_runtime_load_html (
    mulib_browser_runtime_t *r, const char *html, size_t length)
{
  if (!r || r->busy || (!html && length)) return MULIB_HTML_DOMBRIDGE_INVALID_ARGUMENT;
  r->busy = 1;
  mulib_html_dombridge_status_t status = mulib_br_load_ (r, html, length);
  r->busy = 0;
  return status;
}

static int mulib_br_html_type_ (const char *type)
{
  static const char html[] = "text/html";
  for (size_t i = 0; i < sizeof html - 1; ++i)
    {
      unsigned char c = (unsigned char)*type++;
      if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 'a' - 'A');
      if (c != (unsigned char)html[i]) return 0;
    }
  while (*type == ' ' || *type == '\t') ++type;
  return !*type || *type == ';';
}

int mulib_browser_runtime_load_url (mulib_browser_runtime_t *r,
    const mulib_browser_fetch_t *fetch, const char *url, unsigned *status)
{
  if (!r || r->busy || !fetch || !url || !status) return 0;
  r->busy = 1;
  mulib_browser_fetch_t f = *fetch;
  if (!f.client.policy.max_bytes || f.client.policy.max_bytes > r->limits.html.max_bytes)
    f.client.policy.max_bytes = r->limits.html.max_bytes;
  mulib_bounded_text_buffer_t body = { 0 };
  body.limit = r->limits.html.max_bytes;
  unsigned code = 0;
  char type[128] = { 0 };
  int ok = mulib_browser_fetch_get (&f, url, &body, &code, type, sizeof type)
      && code >= 200 && code < 300 && mulib_br_html_type_ (type)
      && mulib_br_load_ (r, body.data, body.len) == MULIB_HTML_DOMBRIDGE_OK;
  mulib_bounded_text_buffer_free (&body);
  if (ok) *status = code;
  r->busy = 0;
  return ok;
}

const mulib_dom_node_t *mulib_browser_runtime_document (const mulib_browser_runtime_t *r)
{
  return r && r->page ? mulib_dom_document_node (r->page->document) : NULL;
}

mulib_microjs_status_t mulib_browser_runtime_eval (mulib_browser_runtime_t *r,
    const char *src, size_t length, mulib_microjs_value_t *out,
    mulib_microjs_error_t *error)
{
  if (!r || r->busy || !r->page || !mulib_browser_eventloop_at_checkpoint (&r->page->loop))
    {
      if (error) *error = (mulib_microjs_error_t){ MULIB_MICROJS_INVALID, 0, 1, 1,
          "runtime busy, no document, or pending microtask checkpoint" };
      return MULIB_MICROJS_INVALID;
    }
  r->busy = 1;
  mulib_microjs_status_t status = mulib_microjs_eval (r->page->js, src, length, out, error);
  r->busy = 0;
  return status;
}

int mulib_browser_runtime_step (mulib_browser_runtime_t *r, uint64_t now,
    mulib_browser_runtime_turn_t *out)
{
  if (!r || r->busy || !r->page || !out || now < r->now) return 0;
  r->busy = 1;
  mulib_br_page_ *p = r->page;
  p->now = r->now = now;
  memset (&p->turn, 0, sizeof p->turn);
  if (mulib_browser_eventloop_at_checkpoint (&p->loop))
    {
      uint64_t id = mulib_webtimers_next (&p->timers, now);
      if (id)
        for (size_t i = 0; i < 64; ++i)
          if (p->callbacks[i].id == id)
            {
              /* Move the owned root before calling: the callback may reuse
               * this timer slot or cancel another timer. */
              mulib_microjs_value_t fn = p->callbacks[i].function;
              memset (&p->callbacks[i], 0, sizeof p->callbacks[i]);
              mulib_br_invoke_ (p, &fn);
              mulib_microjs_value_free (&fn);
              ++p->turn.callbacks;
              break;
            }
    }
  p->turn.callbacks += mulib_browser_eventloop_step (&p->loop);
  p->turn.checkpoint = mulib_browser_eventloop_at_checkpoint (&p->loop);
  *out = p->turn;
  r->busy = 0;
  return 1;
}
#undef MULIB_BR_SAFE_INTEGER_
#endif

#include "fixtures/browser_runtime_impl.h"
#include <assert.h>
#include <string.h>

static const char markup[] = "<title>fixture</title><script>throw 99; &amp; < 3</script>"
    "<main><p id='result' class='row'>old</p><p>other</p></main>";

static mulib_microjs_value_t eval (mulib_browser_runtime_t *r, const char *src)
{
  mulib_microjs_value_t out = { 0 };
  mulib_microjs_error_t error = { 0 };
  assert (mulib_browser_runtime_eval (r, src, strlen (src), &out, &error) == MULIB_MICROJS_OK);
  return out;
}
static void str (mulib_browser_runtime_t *r, const char *src, const char *expected)
{
  mulib_microjs_value_t v = eval (r, src);
  assert (v.type == MULIB_MICROJS_STRING && v.length == strlen (expected));
  assert (!memcmp (v.string, expected, v.length));
  mulib_microjs_value_free (&v);
}
static void boolean (mulib_browser_runtime_t *r, const char *src)
{
  mulib_microjs_value_t v = eval (r, src);
  assert (v.type == MULIB_MICROJS_BOOLEAN && v.boolean);
  mulib_microjs_value_free (&v);
}
static void reject (mulib_browser_runtime_t *r, const char *src, mulib_microjs_status_t expected)
{
  mulib_microjs_value_t v = { 0 };
  mulib_microjs_error_t error = { 0 };
  assert (mulib_browser_runtime_eval (r, src, strlen (src), &v, &error) == expected);
  mulib_microjs_value_free (&v);
}

struct transport_state { mulib_browser_runtime_t *r; int calls, fail; };
static int transport (void *ctx, const char *url, mulib_bounded_text_buffer_t *body,
    unsigned *status, char *type, size_t cap)
{
  struct transport_state *s = ctx;
  ++s->calls;
  assert (!strcmp (url, "https://example.com/fixture"));
  assert (mulib_browser_runtime_load_html (s->r, "", 0) == MULIB_HTML_DOMBRIDGE_INVALID_ARGUMENT);
  mulib_browser_runtime_destroy (s->r); /* reentry ignored */
  *status = s->fail == 1 ? 404 : 200;
  return mulib_bounded_text_copy (type, cap, s->fail == 2 ? "application/json" : "Text/HTML; charset=UTF-8")
      && mulib_bounded_text_text (body, markup);
}

static void noop (void *ctx) { (void)ctx; }
static void substrate_checks (void)
{
  mulib_microjs_microtasks_t queue = { 0 };
  queue.limit = 3;
  for (size_t i = 0; i < 3; ++i)
    assert (mulib_microjs_microtask_post (&queue, noop, NULL));
  assert (queue.cap == 3 && !mulib_microjs_microtask_post (&queue, noop, NULL));
  assert (mulib_microjs_microtask_drain (&queue, 1) == 1);
  assert (mulib_microjs_microtask_post (&queue, noop, NULL));
  assert (queue.cap == 3 && mulib_microjs_microtask_drain (&queue, 3) == 3);
  mulib_microjs_microtask_free (&queue);
  const char wtf[] = { (char)0xed, (char)0xa0, (char)0x80, 0, 'X',
                      (char)0xf0, (char)0x9f, (char)0x98, (char)0x80 };
  const uint16_t want[] = { 0xd800, 0, 'X', 0xd83d, 0xde00 };
  mulib_buffer_t utf16 = { 0 }, bytes = { 0 };
  assert (!mulib_dom_utf8_to_string (wtf, sizeof wtf, &utf16) && !utf16.length);
  assert (mulib_dom_wtf8_to_string (wtf, sizeof wtf, &utf16));
  assert (utf16.length == sizeof want && !memcmp (utf16.data, want, sizeof want));
  assert (!mulib_dom_wtf8_to_string ("\xed\xa0", 2, &utf16));
  assert (utf16.length == sizeof want && !memcmp (utf16.data, want, sizeof want));
  mulib_dom_string_t text = { (const uint16_t *)utf16.data, utf16.length / sizeof (uint16_t) };
  assert (mulib_dom_string_to_wtf8 (text, &bytes) && bytes.length == sizeof wtf);
  assert (!memcmp (bytes.data, wtf, sizeof wtf));
  mulib_buffer_free (&bytes);
  assert (mulib_dom_string_to_utf8 (text, &bytes) && bytes.length == sizeof wtf);
  assert (!memcmp (bytes.data, "\xef\xbf\xbd", 3));
  mulib_buffer_free (&bytes); mulib_buffer_free (&utf16);
}

int main (void)
{
  substrate_checks ();
  mulib_browser_runtime_limits_t l = mulib_browser_runtime_default_limits ();
  l.max_pending_jobs = 3; l.max_jobs_per_turn = 1;
  l.max_wrappers = 8; l.max_mutations = 2;
  mulib_browser_runtime_t *r = mulib_browser_runtime_create (&l);
  assert (r && !mulib_browser_runtime_document (r));
  mulib_dom_document_t *plain = NULL;
  assert (mulib_html_dombridge_parse (markup, strlen (markup), &l.html, &plain)
      == MULIB_HTML_DOMBRIDGE_UNSUPPORTED && !plain);
  assert (mulib_html_dombridge_parse_ex (markup, strlen (markup), &l.html, 2u, &plain)
      == MULIB_HTML_DOMBRIDGE_INVALID_ARGUMENT && !plain);
  assert (mulib_browser_runtime_load_html (r, markup, strlen (markup)) == MULIB_HTML_DOMBRIDGE_OK);
  str (r, "document.querySelector('script').getTextContent()", "throw 99; &amp; < 3");
  boolean (r, "document.querySelector('#result') === document.querySelector('.row')");
  boolean (r, "document.querySelector('main').querySelector('p') === document.querySelector('#result')");
  boolean (r, "document.querySelector('#absent') === null");
  boolean (r, "document.getElementById('result') === document.querySelector('#result')");
  boolean (r, "document.getElementById('absent') === null");
  boolean (r, "document.querySelector('p').getAttribute('absent') === null");
  str (r, "document.querySelector('p').getAttribute('id')", "result");
  str (r, "document.querySelector('p').getTextContent()", "old");
  mulib_microjs_value_t v = eval (r,
      "var order=''; var target=document.querySelector('p');"
      "queueMicrotask(function(){order+='A';queueMicrotask(function(){order+='C';});});"
      "queueMicrotask(function(){order+='B';});"
      "setTimeout(function(){order+='T';target.setTextContent('updated');"
      "queueMicrotask(function(){order+='M';});},5);"
      "var cancelled=setTimeout(function(){order+='X';},1);clearTimeout(cancelled);");
  mulib_microjs_value_free (&v);
  reject (r, "order", MULIB_MICROJS_INVALID);
  mulib_browser_runtime_turn_t turn = { 0 };
  assert (mulib_browser_runtime_step (r, 5, &turn) && turn.callbacks == 1 && !turn.checkpoint);
  assert (mulib_browser_runtime_step (r, 5, &turn) && turn.callbacks == 1 && !turn.checkpoint);
  assert (mulib_browser_runtime_step (r, 5, &turn) && turn.callbacks == 1 && turn.checkpoint);
  str (r, "order", "ABC");
  assert (mulib_browser_runtime_step (r, 5, &turn) && turn.callbacks == 2 && turn.checkpoint && !turn.errors);
  str (r, "order", "ABCTM");
  str (r, "target.getTextContent()", "updated");
  assert (!mulib_browser_runtime_step (r, 4, &turn));
  v = eval (r, "queueMicrotask(function(){throw 1;});queueMicrotask(function(){order+='E';});");
  mulib_microjs_value_free (&v);
  assert (mulib_browser_runtime_step (r, 5, &turn) && turn.errors == 1 && !turn.checkpoint);
  assert (mulib_browser_runtime_step (r, 5, &turn) && !turn.errors && turn.checkpoint);
  str (r, "order", "ABCTME");
  /* Quota exhaustion preserves the previous DOM text. */
  v = eval (r, "target.setTextContent('\\uD800\\u0000Z');"); mulib_microjs_value_free (&v);
  boolean (r, "target.getTextContent() === '\\uD800\\u0000Z'");
  reject (r, "target.setTextContent('third')", MULIB_MICROJS_LIMIT);
  boolean (r, "target.getTextContent() === '\\uD800\\u0000Z'");
  reject (r, "document.querySelector('p > a')", MULIB_MICROJS_TYPE);
  reject (r, "setTimeout(function(){},-1)", MULIB_MICROJS_TYPE);
  /* Failed navigation retains the realm and pending work. */
  v = eval (r, "queueMicrotask(function(){order+='F';});"); mulib_microjs_value_free (&v);
  const mulib_dom_node_t *old = mulib_browser_runtime_document (r);
  assert (mulib_browser_runtime_load_html (r, "<script>", 8) != MULIB_HTML_DOMBRIDGE_OK);
  assert (mulib_browser_runtime_document (r) == old);
  assert (mulib_browser_runtime_step (r, 5, &turn) && turn.callbacks == 1 && turn.checkpoint);
  str (r, "order", "ABCTMEF");
  struct transport_state ts = { r, 0, 1 };
  mulib_browser_fetch_t f = { 0 };
  f.client.transport = transport; f.client.ctx = &ts; f.client.policy.allow_https = 1;
  f.enforce_same_origin = 1;
  assert (mulib_browser_origin_parse ("https://example.com/", &f.initiator));
  unsigned status = 999;
  assert (!mulib_browser_runtime_load_url (r, &f, "https://other.example/", &status));
  assert (!ts.calls && status == 999);
  assert (!mulib_browser_runtime_load_url (r, &f, "https://example.com/fixture", &status));
  ts.fail = 2;
  assert (!mulib_browser_runtime_load_url (r, &f, "https://example.com/fixture", &status));
  assert (status == 999 && mulib_browser_runtime_document (r) == old);
  v = eval (r, "setTimeout(function(){throw 99;},0);queueMicrotask(function(){throw 99;});");
  mulib_microjs_value_free (&v);
  ts.fail = 0;
  assert (mulib_browser_runtime_load_url (r, &f, "https://example.com/fixture", &status));
  assert (status == 200 && ts.calls == 3);
  assert (mulib_browser_runtime_step (r, 5, &turn) && !turn.callbacks && !turn.errors);
  boolean (r, "typeof order === 'undefined'");
  str (r, "document.querySelector('p').getTextContent()", "old");
  /* The caller can hold a result root across realm destruction. */
  v = eval (r, "document.querySelector('p')");
  mulib_browser_runtime_destroy (r);
  mulib_microjs_value_free (&v);
  return 0;
}

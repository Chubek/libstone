#include "../../tests/fixtures/browser_runtime_impl.h"
#include <stdio.h>
#include <string.h>
int main (void)
{
  const char html[] = "<main><h1 id='title'>Hello</h1></main>";
  const char js[] = "var h=document.querySelector('#title');"
      "queueMicrotask(function(){h.setTextContent('Hello from MicroJS');});";
  const char query[] = "document.querySelector('#title').getTextContent()";
  mulib_browser_runtime_t *r = mulib_browser_runtime_create (NULL);
  mulib_microjs_value_t result = { 0 };
  mulib_browser_runtime_turn_t turn;
  int ok = r && mulib_browser_runtime_load_html (r, html, strlen (html)) == MULIB_HTML_DOMBRIDGE_OK
      && mulib_browser_runtime_eval (r, js, strlen (js), &result, NULL) == MULIB_MICROJS_OK;
  mulib_microjs_value_free (&result);
  if (ok) ok = mulib_browser_runtime_step (r, 0, &turn) && turn.checkpoint && !turn.errors
      && mulib_browser_runtime_eval (r, query, strlen (query), &result, NULL) == MULIB_MICROJS_OK;
  if (ok && result.type == MULIB_MICROJS_STRING)
    { fwrite (result.string, 1, result.length, stdout); putchar ('\n'); }
  else ok = 0;
  mulib_microjs_value_free (&result);
  mulib_browser_runtime_destroy (r);
  return ok ? 0 : 1;
}

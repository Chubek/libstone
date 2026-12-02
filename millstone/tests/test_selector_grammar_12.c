#define MULIB_IMPL_CSS_SELECTOR
#define MULIB_IMPL_DOM_QUERY
#define MULIB_IMPL_HTML_TEXTSTREAM
#define MULIB_IMPL_HTML_TOKENIZER
#define MULIB_IMPL_HTML_TREEBUILDER
#define MULIB_IMPL_BOUNDED_TEXT
#define MULIB_IMPL_UTF8
#include "mulib-css-selector.h"
#include <assert.h>
#include <string.h>

int
main (void)
{
  const char *html = "<div id='target' class='alpha\vb beta\tgamma'></div>"
                     "<a class='alpha:hover'></a><-thing></-thing>";
  mulib_html_tree_node_t *root = NULL;
  assert (mulib_html_tree_parse (html, strlen (html), 20, 10, &root));
  const mulib_html_tree_node_t *div = root->first_child;
  const mulib_html_tree_node_t *a = div->next_sibling;
  assert (mulib_css_selector_matches (div, "DIV"));
  assert (mulib_css_selector_matches (div, "#target"));
  assert (mulib_css_selector_matches (div, ".beta"));
  assert (mulib_css_selector_matches (div, ".gamma"));
  assert (!mulib_css_selector_matches (div, ".alpha"));
  assert (!mulib_css_selector_matches (div, ".b"));
  assert (!mulib_css_selector_matches (a, ".alpha:hover"));
  const char *invalid[] = { "", "#", ".", "div:hover", ".alpha:hover",
                            "div::before", "#123", ".-1", "-", "div,span",
                            "div span", "[id]", "\\61", NULL };
  for (size_t i = 0; invalid[i]; ++i)
    {
      assert (mulib_css_selector_specificity (invalid[i]) == -1);
      assert (!mulib_dom_query_matches (div, invalid[i]));
    }
  assert (mulib_css_selector_specificity (NULL) == -1);
  assert (mulib_css_selector_specificity ("*") == 0);
  assert (mulib_css_selector_specificity ("--name") == 1);
  assert (mulib_css_selector_specificity (".-name") == 10);
  assert (mulib_css_selector_specificity ("#\xc3\xa9") == 100);
  assert (mulib_dom_query_all (root, ".beta", NULL, 0, 20) == 1);
  mulib_html_tree_free (root);
  return 0;
}

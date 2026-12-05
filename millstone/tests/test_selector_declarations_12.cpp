#include "mulib-css-selector.h"

extern "C" int selector_declarations_12 (const mulib_html_tree_node_t *node)
{
  return mulib_css_selector_matches (node, "div")
         + mulib_css_selector_specificity ("div");
}

/* Internal grammar for the unescaped simple-selector subset. */
#ifndef MULIB_DETAIL_SIMPLE_SELECTOR_H
#define MULIB_DETAIL_SIMPLE_SELECTOR_H

static inline int
mulib_simple_selector_name_start_ (unsigned char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
         || c == '_' || c >= 0x80;
}

static inline int
mulib_simple_selector_specificity_ (const char *s)
{
  if (!s || !*s)
    return -1;
  if (s[0] == '*' && !s[1])
    return 0;
  int specificity = *s == '#' ? 100 : *s == '.' ? 10 : 1;
  const unsigned char *p = (const unsigned char *)s;
  if (specificity != 1)
    p++;
  if (*p == '-')
    {
      p++;
      if (*p != '-' && !mulib_simple_selector_name_start_ (*p))
        return -1;
    }
  else if (!mulib_simple_selector_name_start_ (*p))
    return -1;
  p++;
  for (; *p; p++)
    if (!mulib_simple_selector_name_start_ (*p) && *p != '-'
        && !(*p >= '0' && *p <= '9'))
      return -1;
  return specificity;
}

#endif

#define MULIB_IMPL_ROBOTS
#include "mulib-robots.h"
#include <assert.h>

int
main (void)
{
  const char *r = "User-agent: *\nDisallow: /private/*/secret$\n"
                  "Allow: /private/public/secret$\n";
  assert (!mulib_robots_allowed (r, "bot", "/private/a/secret"));
  assert (!mulib_robots_allowed (r, "bot", "/private/a/b/secret"));
  assert (mulib_robots_allowed (r, "bot", "/private/a/secret/more"));
  assert (mulib_robots_allowed (r, "bot", "/private/public/secret"));
  assert (!mulib_robots_allowed ("User-agent: *\nDisallow: *\n", "bot", "/"));
  assert (mulib_robots_allowed ("User-agent: *\nDisallow: *\nAllow: *\n",
                                "bot", "/"));
  assert (!mulib_robots_allowed ("User-agent: bot\nSitemap: https://x/\n"
                                 "User-agent: other\nDisallow: /x\n",
                                 "bot", "/x"));
  assert (mulib_robots_allowed ("User-agent: *\nDisallow: /\n"
                                "User-agent: bot\nAllow: /ok\n",
                                "bot", "/other"));
  assert (!mulib_robots_allowed ("User-agent: bot\nDisallow: /a*b*c$\n",
                                 "bot", "/axbyc"));
  assert (mulib_robots_allowed ("User-agent: bot\nDisallow: /a*b*c$\n",
                                "bot", "/axbyd"));
  return 0;
}

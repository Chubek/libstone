#include "mulib-ocicontainer.h"
#define MULIB_IMPL_OCICONTAINER
#include "mulib-ocicontainer.h"
#include "mulib-ocicontainer.h"
#include <assert.h>
#include <string.h>

int
main (void)
{
  mulib_ocicontainer_t c, saved;
  assert (mulib_ocicontainer_create (&c, "demo-1"));
  saved = c;
  assert (!mulib_ocicontainer_create (&c, "../bad"));
  assert (!memcmp (&c, &saved, sizeof c));
  assert (!mulib_ocicontainer_transition (&c, MULIB_OCICONTAINER_STOPPED, 0));
  assert (mulib_ocicontainer_transition (&c, MULIB_OCICONTAINER_RUNNING, 0));
  saved = c;
  assert (!mulib_ocicontainer_transition (&c, MULIB_OCICONTAINER_STOPPED, 256));
  assert (!memcmp (&c, &saved, sizeof c));
  assert (mulib_ocicontainer_transition (&c, MULIB_OCICONTAINER_STOPPED, 42));
  assert (c.exit_code == 42);
  assert (mulib_ocicontainer_transition (&c, MULIB_OCICONTAINER_DELETED, 0));
  assert (!mulib_ocicontainer_can_transition (&c, MULIB_OCICONTAINER_RUNNING));
  return 0;
}

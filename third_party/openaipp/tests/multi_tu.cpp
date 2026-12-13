#include <OpenAI.hpp>

#include <cassert>
#include <string_view>

std::string_view peer_version ();

int main ()
{
  assert (peer_version () == openapipp::core::kVersion);
  assert (openapipp::low::generated::find ("createResponse"));
}

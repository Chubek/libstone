#include <OpenAI.hpp>
#include <OpenAIpp.hpp>

int main ()
{
  openapipp::core::ClientConfig config;
  config.base_url = "http://127.0.0.1:9/v1";
  const openapipp::high::Client client (config);
  return client.config ().base_url == config.base_url ? 0 : 1;
}

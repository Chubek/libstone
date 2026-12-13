#include <iostream>
#include <string>

#include <OpenAIpp/High/Client.hpp>

int main (int argc, char **argv)
{
  if (argc != 3)
    {
      std::cerr << "usage: openaipp_responses MODEL PROMPT\n";
      return 2;
    }
  try
    {
      auto client = openapipp::high::Client::from_env ();
      openapipp::high::ResponseRequest request;
      request.model = argv[1];
      request.input = std::string (argv[2]);
      std::cout << client.responses ().create (request).output_text () << '\n';
    }
  catch (const std::exception &error)
    {
      std::cerr << error.what () << '\n';
      return 1;
    }
}

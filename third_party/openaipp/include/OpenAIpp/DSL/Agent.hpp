/// @file OpenAIpp/DSL/Agent.hpp
/// @brief Bounded tool-execution workflow for the Responses API.
#pragma once

#include <cstddef>
#include <exception>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <OpenAIpp/DSL/Pipeline.hpp>

namespace openapipp::dsl
{
using ToolHandler = std::function<core::json (const high::FunctionCall &)>;

struct ToolLoopOptions
{
  int max_rounds = 4;
  std::size_t max_calls_per_round = 8;
};

/// @brief Run a Responses request, executing function calls up to a budget.
inline dtk::Result<high::Response, core::Error>
run_tool_loop (high::Client client, RequestSpec spec, ToolHandler handler,
               ToolLoopOptions options = {})
{
  using Result = dtk::Result<high::Response, core::Error>;
  try
    {
      if (options.max_rounds <= 0 || options.max_rounds > 16)
        return Result::from_err (
            core::Error (core::ErrorCode::invalid_argument,
                         "tool loop max_rounds must be in 1..16"));
      if (options.max_calls_per_round == 0)
        return Result::from_err (
            core::Error (core::ErrorCode::invalid_argument,
                         "tool loop max_calls_per_round must be positive"));

      spec.merged_request ().validate ();
      auto api = client.responses ();

      for (int round = 0; round < options.max_rounds; ++round)
        {
          high::Response response = api.create (spec.merged_request ());

          std::vector<high::FunctionCall> calls;
          for (const auto &item : response.output)
            if (const auto *call = std::get_if<high::FunctionCall> (&item))
              calls.push_back (*call);

          if (calls.empty ())
            return Result::from_ok (std::move (response));
          if (calls.size () > options.max_calls_per_round)
            return Result::from_err (core::Error (
                core::ErrorCode::internal,
                "tool call budget exceeded for one round"));

          std::vector<high::InputItem> outputs;
          outputs.reserve (calls.size ());
          for (const auto &call : calls)
            {
              if (!handler)
                return Result::from_err (
                    core::Error (core::ErrorCode::internal,
                                 "tool call received but no handler is set"));
              core::json value;
              try
                {
                  value = handler (call);
                }
              catch (const std::exception &error)
                {
                  return Result::from_err (core::Error (
                      core::ErrorCode::internal,
                      std::string ("tool handler failed: ") + error.what ()));
                }
              high::FunctionCallOutput output;
              output.call_id = call.call_id;
              output.output = value.is_string () ? value.get<std::string> ()
                                                 : core::json_dump (value);
              outputs.push_back (std::move (output));
            }

          spec.request.previous_response_id = response.id.value ();
          spec.request.input = std::move (outputs);
        }
    }
  catch (const core::Error &error)
    {
      return Result::from_err (error);
    }
  catch (const std::exception &error)
    {
      return Result::from_err (
          core::Error (core::ErrorCode::internal, error.what ()));
    }

  return Result::from_err (core::Error (core::ErrorCode::internal,
                                        "tool loop exceeded max_rounds"));
}

/// @brief Stage form of run_tool_loop.
inline auto
agentic (high::Client client, ToolHandler handler,
         ToolLoopOptions options = {})
{
  return dtk::pipe ([client = std::move (client),
                     handler = std::move (handler), options] (
                        RequestSpec spec) mutable {
    return run_tool_loop (client, std::move (spec), handler, options);
  });
}

/// @brief Apply a RequestSpec stage only when a predicate is true.
template <class Predicate, class Stage>
auto
when (Predicate predicate, Stage stage)
{
  return dtk::pipe ([predicate = std::move (predicate),
                     stage = std::move (stage)] (RequestSpec spec) mutable {
    if (predicate (spec))
      return stage.fn (std::move (spec));
    return spec;
  });
}

/// @brief Apply a RequestSpec stage only when a predicate is false.
template <class Predicate, class Stage>
auto
unless (Predicate predicate, Stage stage)
{
  return when ([predicate = std::move (predicate)] (const RequestSpec &spec) {
    return !predicate (spec);
  }, std::move (stage));
}
} // namespace openapipp::dsl

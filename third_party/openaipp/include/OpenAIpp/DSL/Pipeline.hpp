/// @file OpenAIpp/DSL/Pipeline.hpp
/// @brief Effectful DSL stages and dsl::Result integration.
#pragma once

#include <exception>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include <OpenAIpp/DSL/Spec.hpp>

namespace openapipp::dsl
{
/// @brief Extract the error branch of a dsl::Result without throwing.
template <class T, class E>
std::optional<E>
error_of (const dtk::Result<T, E> &result)
{
  std::optional<E> error;
  result.map_err ([&error] (E value) {
    error = std::move (value);
    return 0;
  });
  return error;
}

/// @brief Execute a spec against the Responses API.
///
/// The client is copied into the stage (the copy shares the underlying HTTP
/// client), so the stage never retains a reference to a caller temporary.
inline auto
execute (high::Client client)
{
  return dtk::pipe ([client = std::move (client)] (RequestSpec spec) mutable {
    using Result = dtk::Result<high::Response, core::Error>;
    try
      {
        auto request = spec.merged_request ();
        request.validate ();
        return Result::from_ok (client.responses ().create (request));
      }
    catch (const core::Error &error)
      {
        return Result::from_err (error);
      }
    catch (const std::exception &error)
      {
        return Result::from_err (core::Error (core::ErrorCode::internal,
                                              error.what ()));
      }
  });
}

/// @brief Continue a Result pipeline with any DSLtk pipe stage.
template <class T, class E, class F>
auto
operator| (dtk::Result<T, E> result, dtk::PipeStage<F> stage)
    -> decltype (stage.fn (std::move (result)))
{
  return stage.fn (std::move (result));
}

/// @brief Extract the concatenated output text from a response Result.
inline auto
output_text ()
{
  return dtk::pipe (
      [] (dtk::Result<high::Response, core::Error> result) {
        using Result = dtk::Result<std::string, core::Error>;
        if (auto error = error_of (result))
          return Result::from_err (std::move (*error));
        return Result::from_ok (result.unwrap ().output_text ());
      });
}

/// @brief Identity stage that keeps a response Result unchanged.
inline auto
response ()
{
  return dtk::pipe (
      [] (dtk::Result<high::Response, core::Error> result) { return result; });
}

/// @brief Return the success value or rethrow the stored error.
template <class T, class E>
T
unwrap_or_throw (dtk::Result<T, E> result)
{
  if (auto error = error_of (result))
    {
      if constexpr (std::is_base_of_v<std::exception, E>)
        throw *error;
      else
        throw core::Error (core::ErrorCode::internal,
                           "DSL pipeline failed");
    }
  return result.unwrap ();
}
} // namespace openapipp::dsl

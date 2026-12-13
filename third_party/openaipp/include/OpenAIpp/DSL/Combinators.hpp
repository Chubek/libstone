/// @file OpenAIpp/DSL/Combinators.hpp
/// @brief Pure pipe stages that build and validate a request specification.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include <OpenAIpp/DSL/Spec.hpp>

namespace openapipp::dsl
{
inline auto
model (std::string value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.model = std::move (value);
    return spec;
  });
}

inline auto
input (std::string value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.input = std::move (value);
    return spec;
  });
}

inline auto
input (std::vector<high::InputItem> items)
{
  return dtk::pipe ([items = std::move (items)] (RequestSpec spec) mutable {
    spec.request.input = std::move (items);
    return spec;
  });
}

inline auto
instructions (std::string value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.instructions = std::move (value);
    return spec;
  });
}

inline auto
temperature (double value)
{
  return dtk::pipe ([value] (RequestSpec spec) {
    spec.request.temperature = value;
    return spec;
  });
}

inline auto
top_p (double value)
{
  return dtk::pipe ([value] (RequestSpec spec) {
    spec.request.top_p = value;
    return spec;
  });
}

inline auto
max_output_tokens (int value)
{
  return dtk::pipe ([value] (RequestSpec spec) {
    spec.request.max_output_tokens = value;
    return spec;
  });
}

inline auto
tools (std::vector<high::Tool> value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.tools = std::move (value);
    return spec;
  });
}

inline auto
tool_choice (high::ToolChoice value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.tool_choice = std::move (value);
    return spec;
  });
}

inline auto
store (bool value)
{
  return dtk::pipe ([value] (RequestSpec spec) {
    spec.request.store = value;
    return spec;
  });
}

inline auto
metadata (core::Metadata value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.metadata = std::move (value);
    return spec;
  });
}

inline auto
text_format (core::json value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.text = std::move (value);
    return spec;
  });
}

inline auto
reasoning (core::json value)
{
  return dtk::pipe ([value = std::move (value)] (RequestSpec spec) mutable {
    spec.request.reasoning = std::move (value);
    return spec;
  });
}

inline auto
raw_field (std::string key, core::json value)
{
  return dtk::pipe ([key = std::move (key), value = std::move (value)] (
                        RequestSpec spec) mutable {
    spec.extra[key] = std::move (value);
    return spec;
  });
}

/// @brief Validate a specification, mapping failures into dsl::Result.
inline auto
validate ()
{
  return dtk::pipe ([] (RequestSpec spec) {
    using Result = dtk::Result<RequestSpec, core::Error>;
    try
      {
        spec.merged_request ().validate ();
        return Result::from_ok (std::move (spec));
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
} // namespace openapipp::dsl

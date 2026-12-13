/// @file OpenAIpp/High/Responses.hpp
/// @brief Typed Responses API requests, outputs and stream events.
#pragma once

#include <concepts>
#include <cstdint>
#include <type_traits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Types.hpp>

namespace openapipp::high
{
/// @brief Message roles accepted by the Responses API.
enum class Role
{
  system,
  developer,
  user,
  assistant,
  tool,
  function,
  unknown
};

inline std::string_view
to_string (Role role)
{
  switch (role)
    {
    case Role::system:
      return "system";
    case Role::developer:
      return "developer";
    case Role::user:
      return "user";
    case Role::assistant:
      return "assistant";
    case Role::tool:
      return "tool";
    case Role::function:
      return "function";
    case Role::unknown:
      return "unknown";
    }
  return "unknown";
}

inline Role
role_from_string (std::string_view value)
{
  if (value == "system")
    return Role::system;
  if (value == "developer")
    return Role::developer;
  if (value == "user")
    return Role::user;
  if (value == "assistant")
    return Role::assistant;
  if (value == "tool")
    return Role::tool;
  if (value == "function")
    return Role::function;
  return Role::unknown;
}

struct InputText
{
  std::string text;
  core::json raw;

  static InputText
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      InputText part;
      part.text = source.value ("text", "");
      part.raw = source;
      return part;
    });
  }
};

struct InputImage
{
  std::string url;
  std::string file_id;
  std::string detail;
  core::json raw;

  static InputImage
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      InputImage part;
      const auto image = source.find ("image_url");
      if (image != source.end ())
        {
          if (image->is_string ())
            part.url = image->get<std::string> ();
          else if (image->is_object ())
            {
              part.url = image->value ("url", "");
              part.detail = image->value ("detail", "");
            }
        }
      part.file_id = source.value ("file_id", "");
      if (part.detail.empty ())
        part.detail = source.value ("detail", "");
      part.raw = source;
      return part;
    });
  }
};

struct InputFile
{
  std::string file_id;
  std::string filename;
  std::string file_data;
  core::json raw;

  static InputFile
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      InputFile part;
      part.file_id = source.value ("file_id", "");
      part.filename = source.value ("filename", "");
      part.file_data = source.value ("file_data", "");
      part.raw = source;
      return part;
    });
  }
};

struct RawContent
{
  core::json value;

  RawContent () = default;
  template <class T>
    requires std::same_as<std::remove_cvref_t<T>, core::json>
  explicit RawContent (T &&input) : value (std::forward<T> (input))
  {
  }
};

using ContentPart
    = std::variant<InputText, InputImage, InputFile, RawContent>;

inline void
to_json (core::json &target, const InputText &part)
{
  target = { { "type", "input_text" }, { "text", part.text } };
}

inline void
to_json (core::json &target, const InputImage &part)
{
  target = { { "type", "input_image" } };
  if (!part.file_id.empty ())
    target["file_id"] = part.file_id;
  else
    {
      target["image_url"] = part.url;
      if (!part.detail.empty ())
        target["detail"] = part.detail;
    }
}

inline void
to_json (core::json &target, const InputFile &part)
{
  target = { { "type", "input_file" } };
  if (!part.file_id.empty ())
    target["file_id"] = part.file_id;
  if (!part.filename.empty ())
    target["filename"] = part.filename;
  if (!part.file_data.empty ())
    target["file_data"] = part.file_data;
}

inline void
to_json (core::json &target, const ContentPart &part)
{
  std::visit (
      [&] (const auto &value) {
        using T = std::decay_t<decltype (value)>;
        if constexpr (std::is_same_v<T, RawContent>)
          target = value.value;
        else
          to_json (target, value);
      },
      part);
}

inline void
from_json (const core::json &source, ContentPart &part)
{
  if (source.is_string ())
    {
      InputText text;
      text.text = source.get<std::string> ();
      text.raw = source;
      part = std::move (text);
      return;
    }
  if (!source.is_object ())
    {
      part = RawContent{ source };
      return;
    }
  const std::string type = source.value ("type", "");
  if (type == "input_image" || source.contains ("image_url"))
    part = InputImage::from_json (source);
  else if (type == "input_file" || source.contains ("file_id"))
    part = InputFile::from_json (source);
  else if (type == "input_text" || source.contains ("text"))
    part = InputText::from_json (source);
  else
    part = RawContent{ source };
}

struct InputMessage
{
  Role role = Role::user;
  std::variant<std::string, std::vector<ContentPart>> content;
  std::string name;
  core::json raw;

  static InputMessage
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      InputMessage message;
      message.role = role_from_string (source.value ("role", "user"));
      message.name = source.value ("name", "");
      const auto value = source.find ("content");
      if (value != source.end () && value->is_array ())
        {
          std::vector<ContentPart> parts;
          for (const auto &item : *value)
            {
              ContentPart part;
              high::from_json (item, part);
              parts.push_back (std::move (part));
            }
          message.content = std::move (parts);
        }
      else if (value != source.end () && value->is_string ())
        message.content = value->get<std::string> ();
      message.raw = source;
      return message;
    });
  }
};

inline void
to_json (core::json &target, const InputMessage &message)
{
  target = { { "role", std::string (to_string (message.role)) } };
  if (std::holds_alternative<std::string> (message.content))
    target["content"] = std::get<std::string> (message.content);
  else
    {
      target["content"] = core::json::array ();
      for (const auto &part : std::get<std::vector<ContentPart>> (message.content))
        {
          core::json encoded;
          to_json (encoded, part);
          target["content"].push_back (std::move (encoded));
        }
    }
  if (!message.name.empty ())
    target["name"] = message.name;
}

inline void
from_json (const core::json &source, InputMessage &message)
{
  message = InputMessage::from_json (source);
}

struct FunctionCallOutput
{
  std::string call_id;
  std::string output;
  core::json raw;

  static FunctionCallOutput
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      FunctionCallOutput out;
      out.call_id = source.value ("call_id", "");
      const auto value = source.find ("output");
      if (value != source.end ())
        out.output = value->is_string () ? value->get<std::string> ()
                                         : core::json_dump (*value);
      out.raw = source;
      return out;
    });
  }
};

inline void
to_json (core::json &target, const FunctionCallOutput &output)
{
  target = { { "type", "function_call_output" },
             { "call_id", output.call_id },
             { "output", output.output } };
}

struct ItemReference
{
  std::string id;
  core::json raw;

  static ItemReference
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ItemReference ref;
      ref.id = source.value ("id", "");
      ref.raw = source;
      return ref;
    });
  }
};

inline void
to_json (core::json &target, const ItemReference &reference)
{
  target = { { "type", "item_reference" }, { "id", reference.id } };
}

struct RawItem
{
  core::json value;

  RawItem () = default;
  template <class T>
    requires std::same_as<std::remove_cvref_t<T>, core::json>
  explicit RawItem (T &&input) : value (std::forward<T> (input))
  {
  }
};

using InputItem = std::variant<InputMessage, FunctionCallOutput,
                               ItemReference, RawItem>;
using ResponseInput = std::variant<std::string, std::vector<InputItem>>;

inline void
to_json (core::json &target, const InputItem &item)
{
  std::visit (
      [&] (const auto &value) {
        using T = std::decay_t<decltype (value)>;
        if constexpr (std::is_same_v<T, RawItem>)
          target = value.value;
        else
          to_json (target, value);
      },
      item);
}

inline void
from_json (const core::json &source, InputItem &item)
{
  if (!source.is_object ())
    {
      item = RawItem{ source };
      return;
    }
  const std::string type = source.value ("type", "");
  if (type == "function_call_output")
    item = FunctionCallOutput::from_json (source);
  else if (type == "item_reference")
    item = ItemReference::from_json (source);
  else if (source.contains ("role"))
    item = InputMessage::from_json (source);
  else
    item = RawItem{ source };
}

inline void
to_json (core::json &target, const ResponseInput &input)
{
  if (std::holds_alternative<std::string> (input))
    target = std::get<std::string> (input);
  else
    {
      target = core::json::array ();
      for (const auto &item : std::get<std::vector<InputItem>> (input))
        {
          core::json encoded;
          to_json (encoded, item);
          target.push_back (std::move (encoded));
        }
    }
}

inline void
from_json (const core::json &source, ResponseInput &input)
{
  if (source.is_string ())
    {
      input = source.get<std::string> ();
      return;
    }
  if (!source.is_array ())
    throw core::JsonError ("response input must be a string or an array");
  std::vector<InputItem> items;
  for (const auto &value : source)
    {
      InputItem item;
      from_json (value, item);
      items.push_back (std::move (item));
    }
  input = std::move (items);
}

/// @brief A cursor page of input items.
struct InputItemPage
{
  std::vector<InputItem> data;
  bool has_more = false;
  std::optional<std::string> first_id;
  std::optional<std::string> last_id;
  core::json raw;

  static InputItemPage
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      if (!source.is_object ())
        throw core::JsonError ("input item page must be an object");
      InputItemPage page;
      const auto items = source.find ("data");
      if (items == source.end () || !items->is_array ())
        throw core::JsonError ("input item page is missing data");
      for (const auto &value : *items)
        {
          InputItem item;
          high::from_json (value, item);
          page.data.push_back (std::move (item));
        }
      page.has_more = source.value ("has_more", false);
      if (source.contains ("first_id") && source.at ("first_id").is_string ())
        page.first_id = source.at ("first_id").get<std::string> ();
      if (source.contains ("last_id") && source.at ("last_id").is_string ())
        page.last_id = source.at ("last_id").get<std::string> ();
      page.raw = source;
      return page;
    });
  }
};

struct FunctionTool
{
  std::string name;
  std::string description;
  core::json parameters = core::json::object ();
  bool strict = false;
  core::json raw;

  static FunctionTool
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      FunctionTool tool;
      tool.name = source.value ("name", "");
      tool.description = detail::optional_string (source, "description");
      if (source.contains ("parameters"))
        tool.parameters = source.at ("parameters");
      if (source.contains ("strict") && source.at ("strict").is_boolean ())
        tool.strict = source.at ("strict").get<bool> ();
      tool.raw = source;
      return tool;
    });
  }
};

inline void
to_json (core::json &target, const FunctionTool &tool)
{
  target = tool.raw.is_object () ? tool.raw : core::json::object ();
  target["type"] = "function";
  target["name"] = tool.name;
  if (!tool.description.empty ())
    target["description"] = tool.description;
  target["parameters"] = tool.parameters;
  if (tool.strict || !target.contains ("strict") || !target["strict"].is_null ())
    target["strict"] = tool.strict;
}

struct BuiltinTool
{
  std::string type;
  core::json config = core::json::object ();

  static BuiltinTool
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      BuiltinTool tool;
      tool.type = source.value ("type", "");
      tool.config = source;
      return tool;
    });
  }
};

inline void
to_json (core::json &target, const BuiltinTool &tool)
{
  target = tool.config.is_object () ? tool.config : core::json::object ();
  target["type"] = tool.type;
}

struct RawTool
{
  core::json value;

  RawTool () = default;
  template <class T>
    requires std::same_as<std::remove_cvref_t<T>, core::json>
  explicit RawTool (T &&input) : value (std::forward<T> (input))
  {
  }
};

using Tool = std::variant<FunctionTool, BuiltinTool, RawTool>;

inline void
to_json (core::json &target, const Tool &tool)
{
  std::visit (
      [&] (const auto &value) {
        using T = std::decay_t<decltype (value)>;
        if constexpr (std::is_same_v<T, RawTool>)
          target = value.value;
        else
          to_json (target, value);
      },
      tool);
}

inline void
from_json (const core::json &source, Tool &tool)
{
  if (!source.is_object ())
    {
      tool = RawTool{ source };
      return;
    }
  if (source.value ("type", "") == "function" && source.contains ("name"))
    tool = FunctionTool::from_json (source);
  else
    tool = BuiltinTool::from_json (source);
}

struct FunctionToolChoice
{
  std::string name;
};

using ToolChoice = std::variant<std::string, FunctionToolChoice, RawTool>;

inline void
to_json (core::json &target, const ToolChoice &choice)
{
  if (std::holds_alternative<std::string> (choice))
    target = std::get<std::string> (choice);
  else if (auto function = std::get_if<FunctionToolChoice> (&choice))
    target = { { "type", "function" }, { "name", function->name } };
  else
    target = std::get<RawTool> (choice).value;
}

inline void
from_json (const core::json &source, ToolChoice &choice)
{
  if (source.is_string ())
    choice = source.get<std::string> ();
  else if (source.is_object () && source.value ("type", "") == "function"
           && source.contains ("name"))
    choice = FunctionToolChoice{ source.value ("name", "") };
  else
    choice = RawTool{ source };
}

/// @brief A Responses API request; unset optionals are omitted.
struct ResponseRequest
{
  std::string model;
  ResponseInput input = std::string{};
  std::optional<std::string> instructions;
  std::optional<double> temperature;
  std::optional<double> top_p;
  std::optional<int> max_output_tokens;
  std::vector<Tool> tools;
  std::optional<ToolChoice> tool_choice;
  std::optional<bool> parallel_tool_calls;
  std::optional<bool> store;
  std::optional<bool> stream;
  std::optional<std::string> previous_response_id;
  std::optional<std::string> truncation;
  std::optional<std::string> user;
  core::Metadata metadata;
  std::optional<core::json> text;
  std::optional<core::json> reasoning;
  core::json extra = core::json::object ();

  void
  validate () const
  {
    if (model.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "response request requires a model");
    if (std::holds_alternative<std::string> (input)
        && std::get<std::string> (input).empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "response request requires input");
    if (temperature && (*temperature < 0.0 || *temperature > 2.0))
      throw core::Error (core::ErrorCode::invalid_argument,
                         "temperature must be in [0, 2]");
    if (top_p && (*top_p < 0.0 || *top_p > 1.0))
      throw core::Error (core::ErrorCode::invalid_argument,
                         "top_p must be in [0, 1]");
    if (max_output_tokens && *max_output_tokens <= 0)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "max_output_tokens must be positive");
  }

  [[nodiscard]] core::json
  to_json () const
  {
    if (model.empty ())
      throw core::JsonError ("response request requires a model");
    core::json body = core::json::object ();
    body["model"] = model;
    high::to_json (body["input"], input);
    if (instructions)
      body["instructions"] = *instructions;
    if (temperature)
      body["temperature"] = *temperature;
    if (top_p)
      body["top_p"] = *top_p;
    if (max_output_tokens)
      body["max_output_tokens"] = *max_output_tokens;
    if (!tools.empty ())
      {
        body["tools"] = core::json::array ();
        for (const auto &tool : tools)
          {
            core::json encoded;
            high::to_json (encoded, tool);
            body["tools"].push_back (std::move (encoded));
          }
      }
    if (tool_choice)
      {
        core::json encoded;
        high::to_json (encoded, *tool_choice);
        body["tool_choice"] = std::move (encoded);
      }
    if (parallel_tool_calls)
      body["parallel_tool_calls"] = *parallel_tool_calls;
    if (store)
      body["store"] = *store;
    if (stream)
      body["stream"] = *stream;
    if (previous_response_id)
      body["previous_response_id"] = *previous_response_id;
    if (truncation)
      body["truncation"] = *truncation;
    if (user)
      body["user"] = *user;
    if (!metadata.empty ())
      body["metadata"] = metadata;
    if (text)
      body["text"] = *text;
    if (reasoning)
      body["reasoning"] = *reasoning;
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }

  static ResponseRequest
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ResponseRequest request;
      request.model = source.value ("model", "");
      if (source.contains ("input"))
        high::from_json (source.at ("input"), request.input);
      if (source.contains ("instructions"))
        request.instructions = source.at ("instructions").get<std::string> ();
      if (source.contains ("temperature"))
        request.temperature = source.at ("temperature").get<double> ();
      if (source.contains ("top_p"))
        request.top_p = source.at ("top_p").get<double> ();
      if (source.contains ("max_output_tokens"))
        request.max_output_tokens = source.at ("max_output_tokens").get<int> ();
      if (source.contains ("tools"))
        for (const auto &item : source.at ("tools"))
          {
            Tool tool;
            high::from_json (item, tool);
            request.tools.push_back (std::move (tool));
          }
      if (source.contains ("tool_choice"))
        {
          ToolChoice choice;
          high::from_json (source.at ("tool_choice"), choice);
          request.tool_choice = std::move (choice);
        }
      if (source.contains ("parallel_tool_calls"))
        request.parallel_tool_calls
            = source.at ("parallel_tool_calls").get<bool> ();
      if (source.contains ("store"))
        request.store = source.at ("store").get<bool> ();
      if (source.contains ("stream"))
        request.stream = source.at ("stream").get<bool> ();
      if (source.contains ("previous_response_id"))
        request.previous_response_id
            = source.at ("previous_response_id").get<std::string> ();
      if (source.contains ("truncation"))
        request.truncation = source.at ("truncation").get<std::string> ();
      if (source.contains ("user"))
        request.user = source.at ("user").get<std::string> ();
      if (source.contains ("metadata") && source.at ("metadata").is_object ())
        request.metadata
            = source.at ("metadata").get<core::Metadata> ();
      if (source.contains ("text"))
        request.text = source.at ("text");
      if (source.contains ("reasoning"))
        request.reasoning = source.at ("reasoning");

      static constexpr const char *known[] = {
        "model", "input", "instructions", "temperature", "top_p",
        "max_output_tokens", "tools", "tool_choice", "parallel_tool_calls",
        "store", "stream", "previous_response_id", "truncation", "user",
        "metadata", "text", "reasoning"
      };
      for (const auto &item : source.items ())
        {
          bool is_known = false;
          for (const char *key : known)
            if (item.key () == key)
              {
                is_known = true;
                break;
              }
          if (!is_known)
            request.extra[item.key ()] = item.value ();
        }
      return request;
    });
  }
};

inline void
to_json (core::json &target, const ResponseRequest &request)
{
  target = request.to_json ();
}

inline void
from_json (const core::json &source, ResponseRequest &request)
{
  request = ResponseRequest::from_json (source);
}

enum class ResponseStatus
{
  completed,
  failed,
  in_progress,
  cancelled,
  queued,
  incomplete,
  unknown
};

inline ResponseStatus
response_status_from_string (std::string_view value)
{
  if (value == "completed")
    return ResponseStatus::completed;
  if (value == "failed")
    return ResponseStatus::failed;
  if (value == "in_progress")
    return ResponseStatus::in_progress;
  if (value == "cancelled")
    return ResponseStatus::cancelled;
  if (value == "queued")
    return ResponseStatus::queued;
  if (value == "incomplete")
    return ResponseStatus::incomplete;
  return ResponseStatus::unknown;
}

inline std::string_view
to_string (ResponseStatus status)
{
  switch (status)
    {
    case ResponseStatus::completed:
      return "completed";
    case ResponseStatus::failed:
      return "failed";
    case ResponseStatus::in_progress:
      return "in_progress";
    case ResponseStatus::cancelled:
      return "cancelled";
    case ResponseStatus::queued:
      return "queued";
    case ResponseStatus::incomplete:
      return "incomplete";
    case ResponseStatus::unknown:
      return "unknown";
    }
  return "unknown";
}

struct OutputText
{
  std::string text;
  core::json annotations = core::json::array ();
  core::json raw;
};

struct OutputRefusal
{
  std::string refusal;
  core::json raw;
};

struct UnknownContent
{
  std::string type;
  core::json raw;
};

using OutputContent
    = std::variant<OutputText, OutputRefusal, UnknownContent>;

struct OutputMessage
{
  std::string id;
  ResponseStatus status = ResponseStatus::unknown;
  Role role = Role::assistant;
  std::vector<OutputContent> content;
  core::json raw;

  static OutputMessage
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      OutputMessage message;
      message.id = source.value ("id", "");
      message.status
          = response_status_from_string (source.value ("status", ""));
      message.role = role_from_string (source.value ("role", "assistant"));
      if (source.contains ("content"))
        for (const auto &item : source.at ("content"))
          {
            const std::string type = item.value ("type", "");
            if (type == "output_text")
              {
                OutputText part;
                part.text = item.value ("text", "");
                if (item.contains ("annotations"))
                  part.annotations = item.at ("annotations");
                part.raw = item;
                message.content.push_back (std::move (part));
              }
            else if (type == "refusal")
              {
                OutputRefusal part;
                part.refusal = item.value ("refusal", "");
                part.raw = item;
                message.content.push_back (std::move (part));
              }
            else
              message.content.push_back (
                  UnknownContent{ type, item });
          }
      message.raw = source;
      return message;
    });
  }

  [[nodiscard]] std::string
  text () const
  {
    std::string out;
    for (const auto &part : content)
      if (const auto *text = std::get_if<OutputText> (&part))
        out += text->text;
    return out;
  }

  [[nodiscard]] std::string
  refusal () const
  {
    for (const auto &part : content)
      if (const auto *value = std::get_if<OutputRefusal> (&part))
        return value->refusal;
    return {};
  }
};

struct FunctionCall
{
  std::string id;
  std::string call_id;
  std::string name;
  std::string arguments;
  ResponseStatus status = ResponseStatus::unknown;
  core::json raw;

  [[nodiscard]] core::json
  parsed_arguments () const
  {
    return core::json_parse (arguments.empty () ? "{}" : arguments);
  }

  static FunctionCall
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      FunctionCall call;
      call.id = source.value ("id", "");
      call.call_id = source.value ("call_id", "");
      call.name = source.value ("name", "");
      call.arguments = source.value ("arguments", "{}");
      call.status = response_status_from_string (source.value ("status", ""));
      call.raw = source;
      return call;
    });
  }
};

struct ReasoningItem
{
  std::string id;
  std::string summary;
  core::json raw;

  static ReasoningItem
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ReasoningItem item;
      item.id = source.value ("id", "");
      if (source.contains ("summary"))
        for (const auto &part : source.at ("summary"))
          if (part.is_object ())
            item.summary += part.value ("text", "");
      item.raw = source;
      return item;
    });
  }
};

struct UnknownItem
{
  std::string type;
  core::json raw;
};

using OutputItem
    = std::variant<OutputMessage, FunctionCall, ReasoningItem, UnknownItem>;

inline void
to_json (core::json &target, const OutputItem &item)
{
  std::visit (
      [&] (const auto &value) {
        using T = std::decay_t<decltype (value)>;
        if constexpr (std::is_same_v<T, OutputMessage>)
          {
            target = { { "type", "message" }, { "role",
                                                std::string (to_string (value.role)) } };
            target["content"] = core::json::array ();
            for (const auto &part : value.content)
              if (const auto *text = std::get_if<OutputText> (&part))
                target["content"].push_back (
                    { { "type", "output_text" }, { "text", text->text } });
              else if (const auto *refusal
                       = std::get_if<OutputRefusal> (&part))
                target["content"].push_back (
                    { { "type", "refusal" }, { "refusal", refusal->refusal } });
          }
        else if constexpr (std::is_same_v<T, FunctionCall>)
          target = { { "type", "function_call" }, { "call_id", value.call_id },
                     { "name", value.name }, { "arguments", value.arguments } };
        else if constexpr (std::is_same_v<T, ReasoningItem>)
          target = { { "type", "reasoning" }, { "summary", value.summary } };
        else if constexpr (std::is_same_v<T, UnknownItem>)
          target = value.raw;
      },
      item);
}

inline void
from_json (const core::json &source, OutputItem &item)
{
  if (!source.is_object ())
    {
      item = source;
      return;
    }
  const std::string type = source.value ("type", "");
  if (type == "message")
    item = OutputMessage::from_json (source);
  else if (type == "function_call")
    item = FunctionCall::from_json (source);
  else if (type == "reasoning")
    item = ReasoningItem::from_json (source);
  else
    item = UnknownItem{ type, source };
}

struct Response
{
  core::ResponseId id;
  std::string object;
  std::int64_t created_at = 0;
  ResponseStatus status = ResponseStatus::unknown;
  std::string model;
  std::vector<OutputItem> output;
  std::optional<Usage> usage;
  std::optional<ResponseError> error;
  std::optional<core::json> incomplete_details;
  std::optional<std::string> instructions;
  core::Metadata metadata;
  std::optional<std::string> previous_response_id;
  core::json raw;

  [[nodiscard]] std::string
  output_text () const
  {
    std::string out;
    for (const auto &item : output)
      if (const auto *message = std::get_if<OutputMessage> (&item))
        out += message->text ();
    return out;
  }

  static Response
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      Response response;
      response.id = core::ResponseId (source.at ("id").get<std::string> ());
      response.object = source.value ("object", "response");
      response.created_at = source.value ("created_at", std::int64_t{ 0 });
      response.status
          = response_status_from_string (source.value ("status", ""));
      response.model = source.value ("model", "");
      if (source.contains ("output"))
        for (const auto &item : source.at ("output"))
          {
            OutputItem decoded;
            high::from_json (item, decoded);
            response.output.push_back (std::move (decoded));
          }
      if (source.contains ("usage") && source.at ("usage").is_object ())
        response.usage = Usage::from_json (source.at ("usage"));
      if (source.contains ("error") && source.at ("error").is_object ())
        response.error = ResponseError::from_json (source.at ("error"));
      if (source.contains ("incomplete_details"))
        response.incomplete_details = source.at ("incomplete_details");
      if (source.contains ("instructions")
          && source.at ("instructions").is_string ())
        response.instructions = source.at ("instructions").get<std::string> ();
      if (source.contains ("metadata") && source.at ("metadata").is_object ())
        response.metadata = source.at ("metadata").get<core::Metadata> ();
      if (source.contains ("previous_response_id")
          && source.at ("previous_response_id").is_string ())
        response.previous_response_id
            = source.at ("previous_response_id").get<std::string> ();
      response.raw = source;
      return response;
    });
  }
};

inline void
to_json (core::json &target, const Response &response)
{
  target = { { "id", response.id.value () },
             { "object", response.object },
             { "created_at", response.created_at },
             { "status", std::string (to_string (response.status)) },
             { "model", response.model } };
  target["output"] = core::json::array ();
  for (const auto &item : response.output)
    {
      core::json encoded;
      to_json (encoded, item);
      target["output"].push_back (std::move (encoded));
    }
  if (response.usage)
    target["usage"] = *response.usage;
  if (response.error)
    target["error"] = *response.error;
  if (!response.metadata.empty ())
    target["metadata"] = response.metadata;
}

inline void
from_json (const core::json &source, Response &response)
{
  response = Response::from_json (source);
}

/// @brief One decoded server-sent event from the Responses API.
struct ResponseStreamEvent
{
  std::string type;
  std::int64_t sequence_number = 0;
  core::json raw;
  std::optional<Response> response;
  std::optional<OutputItem> item;
  std::optional<int> output_index;
  std::optional<int> content_index;
  std::optional<std::string> delta;
  std::optional<std::string> text;
  std::string event_name; ///< Name from the SSE envelope, if supplied.
};

inline ResponseStreamEvent
decode_response_stream_event (const core::json &data,
                              std::string_view event_name = {})
{
  return detail::decode ([&] {
    if (!data.is_object ())
      throw core::JsonError ("response stream event must be an object");
    ResponseStreamEvent event;
    event.type = data.value ("type", std::string (event_name));
    event.sequence_number
        = data.value ("sequence_number", std::int64_t{ 0 });
    event.raw = data;
    if (data.contains ("response") && data.at ("response").is_object ())
      event.response = Response::from_json (data.at ("response"));
    if (data.contains ("item") && !data.at ("item").is_null ())
      {
        OutputItem item;
        high::from_json (data.at ("item"), item);
        event.item = std::move (item);
      }
    if (data.contains ("output_index") && data.at ("output_index").is_number ())
      event.output_index = data.at ("output_index").get<int> ();
    if (data.contains ("content_index")
        && data.at ("content_index").is_number ())
      event.content_index = data.at ("content_index").get<int> ();
    if (data.contains ("delta") && data.at ("delta").is_string ())
      event.delta = data.at ("delta").get<std::string> ();
    if (data.contains ("text") && data.at ("text").is_string ())
      event.text = data.at ("text").get<std::string> ();
    return event;
  });
}
} // namespace openapipp::high

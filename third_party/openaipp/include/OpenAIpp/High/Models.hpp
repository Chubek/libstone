/// @file OpenAIpp/High/Models.hpp
/// @brief Typed model metadata.
#pragma once

#include <cstdint>
#include <string>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Types.hpp>

namespace openapipp::high
{
/// @brief A model returned by the Models API.
struct Model
{
  core::ModelId id;
  std::string object;
  std::int64_t created = 0;
  std::string owned_by;
  core::json raw;

  static Model
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      Model model;
      model.id = core::ModelId (source.at ("id").get<std::string> ());
      model.object = source.value ("object", "model");
      model.created = source.value ("created", std::int64_t{ 0 });
      model.owned_by = source.value ("owned_by", "");
      model.raw = source;
      return model;
    });
  }
};

inline void
to_json (core::json &target, const Model &model)
{
  target = { { "id", model.id.value () },
             { "object", model.object },
             { "created", model.created },
             { "owned_by", model.owned_by } };
}

inline void
from_json (const core::json &source, Model &model)
{
  model = Model::from_json (source);
}

using ModelPage = core::Page<Model>;
} // namespace openapipp::high

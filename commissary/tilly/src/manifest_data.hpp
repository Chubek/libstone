#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace tilly_manifest_data {
// Parse the restricted, deterministic YAML subset used by manifests.
nlohmann::json yaml(const std::string &source);

// Check text hygiene (UTF-8 and control characters) before schema validation.
void validate_text(const nlohmann::json &data, std::string_view context);

// Validate data against a JSON Schema, enforcing the schema's meta-schema and
// declared $id before structural validation.
void validate(const nlohmann::json &data, const char *schema, std::string_view context);
}

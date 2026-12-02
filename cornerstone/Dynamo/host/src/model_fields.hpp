#ifndef DYNAMO_MODEL_FIELDS_HPP
#define DYNAMO_MODEL_FIELDS_HPP

#include "ccamr_ingest.hpp"

#include <initializer_list>
#include <optional>
#include <string_view>

namespace dynamo::model_detail {

using Kind = CcamrKind;
using Value = CcamrValue;

struct Location {
    std::string_view path;

    [[noreturn]] void error(ccamr::Span span, const std::string &message) const;
    const Value &expect(const Value &value, Kind kind, std::string_view field) const;
    std::string text(const Value &value, std::string_view field) const;
};

struct Record {
    Location loc;
    const Value &value;

    Record(Location location, const Value &table, std::string_view label);
    void allow(std::initializer_list<std::string_view> keys) const;
    const Value *find(std::string_view name) const;
    const Value &require(std::string_view name) const;
    std::string text(std::string_view name) const;
    std::optional<std::string> optional_text(std::string_view name) const;
};

const std::vector<CcamrField> &array(Location loc, const Value &value, std::string_view label);
std::vector<std::string> strings(Location loc, const Value &value, std::string_view label);
std::string type_name(Location loc, const Value &value, std::string_view label);

} // namespace dynamo::model_detail

#endif

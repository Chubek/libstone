#include "novostone/Datalog/Datalog.hpp"

#include <charconv>
#include <exception>
#include <limits>
#include <optional>
#include <sstream>
#include <nlohmann/json.hpp>
#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/parser.h>
#include <yaml-cpp/exceptions.h>

// Keep the embedded kernel private to this component.
#define mulib_csv_parse novo_dl_csv_parse
#define MULIB_IMPL_CSV
#include "mulib-csv.h"
#undef MULIB_IMPL_CSV
#undef mulib_csv_parse

namespace novostone::datalog {
namespace {
using Json = nlohmann::json;
using YAML::Mark;
using YAML::anchor_t;
using Style = YAML::EmitterStyle::value;

// Stream both structured formats into the same flat, schema-checked row.
// Only a sequence of rows is legal, so nested values fail at their opener.
class Reader final : public nlohmann::json_sax<Json>, public YAML::EventHandler {
  const Module& module;
  const std::string& relation;
  const Schema& schema;
  std::size_t limit;
  int depth = 0;
  bool mapping = false;
  std::optional<std::size_t> column;
  std::map<std::string, std::size_t> labels;
  std::set<std::size_t> seen;
  Tuple row;
  std::vector<std::size_t> order;
  bool header = false;
  std::exception_ptr error;

  [[noreturn]] void fail(const std::string& why) const {
    throw std::invalid_argument(relation + " row " + std::to_string(count + 1) + ": " + why);
  }
  std::size_t lookup(const std::string& name) {
    auto it = labels.find(name);
    if (labels.size() != schema.columns.size()) fail("named data requires all columns to be named");
    if (it == labels.end()) fail("unknown column " + name);
    if (!seen.insert(it->second).second) fail("duplicate column " + name);
    return it->second;
  }
  std::size_t index() const {
    if (depth != 2 || (mapping && !column)) fail("expected a row of scalar fields");
    auto i = column.value_or(row.size());
    if (i >= schema.columns.size()) fail("too many fields");
    return i;
  }
  template<class T> bool put(T value) {
    const auto i = index();
    if (mapping) row[i] = std::move(value);
    else row.emplace_back(std::move(value));
    column.reset();
    return true;
  }
  Value convert(std::size_t i, const std::string& text) const {
    if (schema.columns[i] == Type::Symbol) return text;
    std::int64_t n;
    auto end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, n);
    if (result.ec != std::errc{} || result.ptr != end)
      fail("expected signed 64-bit integer in column " + std::to_string(i + 1));
    return n;
  }
  void finish() {
    if (count >= limit) fail("data row limit exceeded");
    try { module.program.validate_fact(relation, row); }
    catch (const std::invalid_argument& e) { fail(e.what()); }
    rows.insert(std::move(row));
    row.clear();
    ++count;
  }
  static int csv_row(void* context, const char* const* fields, std::size_t size) {
    auto& r = *static_cast<Reader*>(context);
    try {
      if (size != r.schema.columns.size()) r.fail("CSV width mismatch");
      if (r.header) {
        for (std::size_t i = 0; i < size; ++i) r.order[i] = r.lookup(fields[i]);
        r.header = false;
      } else {
        r.row.resize(size);
        for (std::size_t i = 0; i < size; ++i)
          r.row[r.order[i]] = r.convert(r.order[i], fields[i]);
        r.finish();
      }
      return 1;
    } catch (...) {
      r.error = std::current_exception();
      return 0;
    }
  }

public:
  Relation rows;
  std::size_t count = 0;
  Reader(const Module& m, const std::string& name, const Schema& s, std::size_t max_rows)
      : module(m), relation(name), schema(s), limit(max_rows) {
    for (std::size_t i = 0; i < s.names.size(); ++i)
      if (!s.names[i].empty()) labels.emplace(s.names[i], i);
  }
  void csv(const std::string& data, bool named) {
    header = named;
    for (std::size_t i = 0; i < schema.columns.size(); ++i) order.push_back(i);
    if (!novo_dl_csv_parse(data.c_str(), csv_row, this)) {
      if (error) std::rethrow_exception(error);
      fail("invalid CSV");
    }
    if (header) fail("missing CSV header");
  }

  bool start_array(std::size_t) override {
    if (depth >= 2) fail("nested field");
    ++depth;
    return true;
  }
  bool end_array() override {
    if (depth == 2) finish();
    --depth;
    return true;
  }
  bool start_object(std::size_t) override {
    if (depth != 1) fail("expected a sequence of rows");
    ++depth;
    mapping = true;
    seen.clear();
    row.resize(schema.columns.size());
    return true;
  }
  bool key(std::string& name) override { column = lookup(name); return true; }
  bool end_object() override {
    if (column || seen.size() != row.size()) fail("missing column");
    finish();
    mapping = false;
    --depth;
    return true;
  }
  bool string(std::string& s) override { return put(s); }
  bool number_integer(std::int64_t n) override { return put(n); }
  bool number_unsigned(std::uint64_t n) override {
    if (n > std::uint64_t(std::numeric_limits<std::int64_t>::max())) fail("integer overflow");
    return put(static_cast<std::int64_t>(n));
  }
  bool number_float(double, const std::string&) override { fail("non-integer number"); }
  bool boolean(bool) override { fail("Boolean field"); }
  bool binary(Json::binary_t&) override { fail("binary field"); }
  bool null() override { fail("null field"); }
  bool parse_error(std::size_t pos, const std::string&, const Json::exception& e) override {
    fail("JSON byte " + std::to_string(pos) + ": " + e.what());
  }

  void OnDocumentStart(const Mark&) override {}
  void OnDocumentEnd() override {}
  void OnNull(const Mark&, anchor_t) override { fail("null field"); }
  void OnAlias(const Mark&, anchor_t) override { fail("YAML aliases unsupported"); }
  void OnAnchor(const Mark&, const std::string&) override { fail("YAML anchors unsupported"); }
  void OnScalar(const Mark&, const std::string& tag, anchor_t, const std::string& s) override {
    if (tag != "?" && tag != "!") fail("explicit YAML tag");
    if (mapping && !column) column = lookup(s);
    else put(convert(index(), s));
  }
  void OnSequenceStart(const Mark&, const std::string& tag, anchor_t, Style) override {
    if (tag != "?") fail("explicit YAML tag");
    start_array(0);
  }
  void OnSequenceEnd() override { end_array(); }
  void OnMapStart(const Mark&, const std::string& tag, anchor_t, Style) override {
    if (tag != "?") fail("explicit YAML tag");
    start_object(0);
  }
  void OnMapEnd() override { end_object(); }
};
}

std::size_t load_data(Module& module, const std::string& relation, std::string_view format,
                      std::string_view data, ParseLimits limits) {
  const auto& schemas = module.program.schemas();
  auto it = schemas.find(relation);
  if (it == schemas.end() || it->second.derived)
    throw std::invalid_argument("data requires a declared base relation: " + relation);
  if (data.size() > limits.bytes || data.find('\0') != std::string_view::npos)
    throw std::invalid_argument("oversized data or embedded NUL");
  Reader reader(module, relation, it->second, limits.statements);
  std::string input(data);
  if (format == "csv" || format == "csv_header") reader.csv(input, format == "csv_header");
  else if (format == "json") {
    if (!Json::sax_parse(input, &reader)) throw std::invalid_argument("invalid JSON data");
  } else if (format == "yaml") {
    try {
      std::istringstream stream(input);
      YAML::Parser parser(stream);
      if (!parser.HandleNextDocument(reader) || parser.HandleNextDocument(reader))
        throw std::invalid_argument("expected one YAML document");
    } catch (const YAML::Exception& e) {
      throw std::invalid_argument(relation + ": " + e.what());
    }
  } else throw std::invalid_argument("unknown data format: " + std::string(format));
  if (!reader.rows.empty()) module.facts[relation].merge(reader.rows);
  return reader.count;
}
} // namespace novostone::datalog

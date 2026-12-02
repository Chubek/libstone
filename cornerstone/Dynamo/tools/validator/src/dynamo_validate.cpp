// dynamo-validate — Dynamo contract validator (Phase 2).
//
// Validates data-plane contract documents against their JSON Schemas,
// built directly on third_party/valijson (header-only) with the system
// jsoncpp parser. This is a standalone tool; it is deliberately NOT part
// of the aggregate CMake build (see cornerstone/Dynamo/AGENTS.md §8).
//
// Interface (documented in tools/validator/README.md):
//
//   dynamo-validate <document.json> <schema.json>
//   dynamo-validate --project <project-dir>
//
// Exit codes:
//   0  every document validated successfully
//   1  at least one document failed validation
//   2  operational error (usage, I/O, malformed JSON, schema load
//      failure, schema-strictness audit failure, ambiguous schema pairing)
//
// The validator validates documents only. It never executes IRs, facet
// scripts or example semantics, and it never reports a document as
// "executed" — only "valid" or "invalid".

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <json/json.h>

#include <valijson/adapters/jsoncpp_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validation_results.hpp>
#include <valijson/validator.hpp>

namespace {

constexpr int kExitValid = 0;
constexpr int kExitInvalid = 1;
constexpr int kExitError = 2;

// ---------------------------------------------------------------------------
// Strict JSON loading.
//
// Malformed input is an operational error (exit 2), never silently accepted.
// Unknown top-level syntax garbage, duplicate keys and trailing extras are
// rejected by jsoncpp's strict reader settings.
// ---------------------------------------------------------------------------

bool loadJsonFile(const std::filesystem::path &path, Json::Value &out,
                  std::string &error)
{
    std::ifstream stream(path);
    if (!stream.good()) {
        error = "cannot open '" + path.string() + "'";
        return false;
    }

    Json::CharReaderBuilder builder;
    builder["failIfExtra"] = true;      // reject trailing content
    builder["rejectDupKeys"] = true;    // reject duplicate object keys
    builder["allowComments"] = false;   // JSON, not JSON5
    builder["strictRoot"] = true;

    std::string raw((std::istreambuf_iterator<char>(stream)),
                    std::istreambuf_iterator<char>());
    Json::CharReader *reader = builder.newCharReader();
    const bool ok =
        reader->parse(raw.data(), raw.data() + raw.size(), &out, &error);
    delete reader;
    if (!ok) {
        error = "malformed JSON in '" + path.string() + "': " + error;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Schema-strictness audit.
//
// AGENTS.md §7 invariant 4: "unknown keys, missing constraints and ambiguous
// patterns are errors". Valijson honours additionalProperties:false, but only
// if the schema author wrote it. This audit rejects schemas that would let
// unknown keys pass, so a permissive schema fails loudly instead of silently
// weakening the contract.
//
// Rule: every subschema that declares "properties" and applies to objects
// (i.e. does not restrict itself to non-object types) must declare
// "additionalProperties": false.
// ---------------------------------------------------------------------------

bool schemaAppliesToObjects(const Json::Value &node)
{
    if (!node.isObject() || !node.isMember("type")) {
        return true; // unconstrained: additionalProperties would apply
    }
    const Json::Value &type = node["type"];
    if (type.isString()) {
        return type.asString() == "object";
    }
    if (type.isArray()) {
        for (const Json::Value &t : type) {
            if (t.isString() && t.asString() == "object") {
                return true;
            }
        }
        return false;
    }
    return true;
}

bool auditSchemaNode(const Json::Value &node, const std::string &at,
                     std::vector<std::string> &problems)
{
    if (node.isObject()) {
        const bool hasProperties =
            node.isMember("properties") && node["properties"].isObject();
        if (hasProperties && schemaAppliesToObjects(node)) {
            const Json::Value &ap = node.get("additionalProperties",
                                            Json::Value::nullSingleton());
            if (!(ap.isBool() && ap.asBool() == false)) {
                // additionalProperties missing, true, or a schema — all allow
                // unknown keys.
                problems.push_back(
                        at + ": object schema declares \"properties\" but "
                     "does not set \"additionalProperties\": false");
            }
        }
        for (const std::string &key : node.getMemberNames()) {
            auditSchemaNode(node[key], at + "/" + key, problems);
        }
    } else if (node.isArray()) {
        for (Json::ArrayIndex i = 0; i < node.size(); ++i) {
            auditSchemaNode(node[i],
                            at + "/" + std::to_string(i), problems);
        }
    }
    return problems.empty();
}

// ---------------------------------------------------------------------------
// Validation of one document against one schema, via valijson.
// ---------------------------------------------------------------------------

// Loads, audits and compiles a schema.
bool loadSchema(const std::filesystem::path &path,
                bool strictAudit, Json::Value &schemaRoot,
                valijson::Schema &schema, std::string &error)
{
    std::string parseError;
    if (!loadJsonFile(path, schemaRoot, parseError)) {
        error = "schema load failed: " + parseError;
        return false;
    }
    if (!schemaRoot.isObject()) {
        error = "schema load failed: '" + path.string() +
                "' is not a JSON object";
        return false;
    }

    if (strictAudit) {
        std::vector<std::string> problems;
        auditSchemaNode(schemaRoot, path.string(), problems);
        if (!problems.empty()) {
            std::ostringstream oss;
            oss << "schema-strictness audit failed for '" << path.string()
                << "' (unknown keys must be errors, so every object schema "
                   "with \"properties\" must set \"additionalProperties\": "
                   "false; pass --no-strict-schema to bypass):";
            for (const std::string &p : problems) {
                oss << "\n  - " << p;
            }
            error = oss.str();
            return false;
        }
    }

    try {
        valijson::SchemaParser parser(
            valijson::SchemaParser::kDraft7);
        parser.populateSchema(valijson::adapters::JsonCppAdapter(schemaRoot),
                              schema);
    } catch (const std::exception &e) {
        error = "schema load failed for '" + path.string() + "': " + e.what();
        return false;
    }
    return true;
}

// Returns true when valid; on failure fills `diagnostics` (one line each).
bool validateDocument(const Json::Value &docRoot,
                      const valijson::Schema &schema,
                      std::vector<std::string> &diagnostics)
{
    valijson::ValidationResults results;
    valijson::Validator validator(
        valijson::Validator::kStrongTypes);
    if (validator.validate(*schema.root(),
                           valijson::adapters::JsonCppAdapter(docRoot),
                           &results)) {
        return true;
    }
    for (const valijson::ValidationResults::Error &e : results) {
        std::ostringstream oss;
        oss << (e.jsonPointer.empty() ? "<root>" : e.jsonPointer) << ": "
            << e.description;
        diagnostics.push_back(oss.str());
    }
    return false;
}

// ---------------------------------------------------------------------------
// Project mode: pair every JSON contract in <project>/contracts/ with its
// schema and validate it.
//
// Pairing rule (documented in tools/validator/README.md and docs/04):
//   - a document `X.json` is governed by `X.schema.json` (exact stem match);
//   - otherwise by the unique schema whose stem is a proper dotted prefix of
//     X's stem (so `program.schema.json` governs `program.before.json` and
//     `program.after.json`);
//   - zero matches is an error; more than one is an ambiguous-pattern error.
//
// Non-JSON contracts (*.yaml, *.csv, *.sexp, *.scm, *.smt2, ...) are listed
// and skipped here: they are validated from their canonical JSON views by
// the Dynamo gate script (tools/gates/dynamo-gates.sh) or by the facet layer.
// ---------------------------------------------------------------------------

std::string stemOf(const std::string &filename)
{
    const size_t dot = filename.rfind('.');
    return (dot == std::string::npos) ? filename : filename.substr(0, dot);
}

bool isSchemaFilename(const std::string &filename)
{
    return stemOf(filename).size() > 7 &&
           stemOf(filename).compare(stemOf(filename).size() - 7, 7,
                                    ".schema") == 0;
}

// dotted-prefix test: "program" governs "program.before" but not "programx"
bool dottedPrefix(const std::string &schemaStem, const std::string &docStem)
{
    return docStem.size() > schemaStem.size() &&
           docStem.compare(0, schemaStem.size(), schemaStem) == 0 &&
           docStem[schemaStem.size()] == '.';
}

int runProjectMode(const std::filesystem::path &project, bool strictAudit,
                   bool &anyInvalid)
{
    const std::filesystem::path contracts = project / "contracts";
    std::error_code ec;
    if (!std::filesystem::is_directory(contracts, ec)) {
        std::cerr << "error: no contracts/ directory under '"
                  << project.string() << "'\n";
        return kExitError;
    }

    std::vector<std::filesystem::path> docs;
    std::vector<std::filesystem::path> schemas;
    std::vector<std::string> allStems; // every file in contracts/, any format
    for (const std::filesystem::directory_entry &entry :
         std::filesystem::directory_iterator(contracts)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const std::string name = entry.path().filename().string();
        allStems.push_back(stemOf(name));
        if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0) {
            if (isSchemaFilename(name)) {
                schemas.push_back(entry.path());
            } else {
                docs.push_back(entry.path());
            }
        }
    }
    std::sort(docs.begin(), docs.end());
    std::sort(schemas.begin(), schemas.end());

    int status = kExitValid;

    // Validate every document.
    for (const std::filesystem::path &doc : docs) {
        const std::string docStem = stemOf(doc.filename().string());

        std::vector<std::filesystem::path> matches;
        for (const std::filesystem::path &s : schemas) {
            const std::string sStem =
                stemOf(s.filename().string()); // e.g. "program.schema"
            const std::string sKey = sStem.substr(0, sStem.size() - 7);
            if (sKey == docStem || dottedPrefix(sKey, docStem)) {
                matches.push_back(s);
            }
        }
        if (matches.empty()) {
            std::cerr << "error: contract '" << doc.string()
                      << "' has no governing *.schema.json\n";
            status = kExitError;
            continue;
        }
        if (matches.size() > 1) {
            std::cerr << "error: contract '" << doc.string()
                      << "' matches multiple schemas (ambiguous):\n";
            for (const std::filesystem::path &s : matches) {
                std::cerr << "  - " << s.filename().string() << "\n";
            }
            status = kExitError;
            continue;
        }

        const std::filesystem::path &schemaPath = matches.front();

        Json::Value docRoot;
        std::string error;
        if (!loadJsonFile(doc, docRoot, error)) {
            std::cerr << "error: " << error << "\n";
            status = kExitError;
            continue;
        }

        Json::Value schemaRoot;
        valijson::Schema schema;
        if (!loadSchema(schemaPath, strictAudit, schemaRoot, schema, error)) {
            std::cerr << "error: " << error << "\n";
            status = kExitError;
            continue;
        }

        std::vector<std::string> diagnostics;
        if (validateDocument(docRoot, schema, diagnostics)) {
            std::cout << "valid   " << doc.filename().string() << " ("
                      << schemaPath.filename().string() << ")\n";
        } else {
            anyInvalid = true;
            std::cout << "invalid " << doc.filename().string() << " ("
                      << schemaPath.filename().string() << ")\n";
            for (const std::string &d : diagnostics) {
                std::cout << "    " << doc.filename().string() << d << "\n";
            }
        }
    }

    // Every schema must govern at least one document. A schema is used when
    // any file in contracts/ (JSON or not) shares its stem or carries its
    // stem as a dotted prefix: YAML/CSV contracts are validated from their
    // canonical JSON views by the gate script, not here.
    for (const std::filesystem::path &s : schemas) {
        const std::string sStem =
            stemOf(s.filename().string()).substr(
                0, stemOf(s.filename().string()).size() - 7);
        bool used = false;
        for (const std::string &stem : allStems) {
            if (stem == sStem + ".schema") {
                continue; // the schema's own stem
            }
            if (stem == sStem || dottedPrefix(sStem, stem)) {
                used = true;
                break;
            }
        }
        if (!used) {
            std::cerr << "error: schema '" << s.string()
                      << "' governs no contract document\n";
            status = kExitError;
        }
    }

    // Non-JSON contracts: listed, validated elsewhere (see README).
    for (const std::filesystem::directory_entry &entry :
         std::filesystem::directory_iterator(contracts)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const std::string name = entry.path().filename().string();
        const std::string ext = entry.path().extension().string();
        if (ext != ".json") {
            std::cout << "skipped " << name
                  << " (non-JSON contract; validated via its canonical JSON "
                     "view by tools/gates or the facet layer)\n";
        }
    }

    return status;
}

// ---------------------------------------------------------------------------

void printUsage(std::ostream &os)
{
    os << "usage:\n"
          "  dynamo-validate <document.json> <schema.json>\n"
          "      validate one JSON document against one JSON Schema\n"
          "  dynamo-validate --project <project-dir>\n"
          "      validate every JSON contract in <project-dir>/contracts/\n"
          "      against its governing *.schema.json\n"
          "\n"
          "options:\n"
          "  --no-strict-schema   skip the schema-strictness audit\n"
          "                       (default: reject schemas that do not set\n"
          "                       \"additionalProperties\": false on objects\n"
          "                       that declare \"properties\")\n"
          "\n"
          "exit codes: 0 valid, 1 invalid document, 2 operational error\n";
}

} // namespace

int main(int argc, char **argv)
{
    bool strictAudit = true;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--no-strict-schema") {
            strictAudit = false;
        } else if (arg == "--help" || arg == "-h") {
            printUsage(std::cout);
            return kExitValid;
        } else if (arg == "--project") {
            if (i + 1 >= argc) {
                std::cerr << "error: --project requires a directory argument\n";
                return kExitError;
            }
            const std::filesystem::path project = argv[++i];
            bool anyInvalid = false;
            const int status =
                runProjectMode(project, strictAudit, anyInvalid);
            if (status != kExitValid) {
                return status;
            }
            return anyInvalid ? kExitInvalid : kExitValid;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "error: unknown option '" << arg << "'\n";
            printUsage(std::cerr);
            return kExitError;
        } else {
            positional.push_back(arg);
        }
    }

    if (positional.size() != 2) {
        std::cerr << "error: expected exactly one document and one schema\n";
        printUsage(std::cerr);
        return kExitError;
    }

    const std::filesystem::path docPath = positional[0];
    const std::filesystem::path schemaPath = positional[1];

    Json::Value docRoot;
    std::string error;
    if (!loadJsonFile(docPath, docRoot, error)) {
        std::cerr << "error: " << error << "\n";
        return kExitError;
    }

    Json::Value schemaRoot;
    valijson::Schema schema;
    if (!loadSchema(schemaPath, strictAudit, schemaRoot, schema, error)) {
        std::cerr << "error: " << error << "\n";
        return kExitError;
    }

    std::vector<std::string> diagnostics;
    if (validateDocument(docRoot, schema, diagnostics)) {
        std::cout << "valid   " << docPath.string() << " ("
                  << schemaPath.string() << ")\n";
        return kExitValid;
    }

    std::cout << "invalid " << docPath.string() << " ("
              << schemaPath.string() << ")\n";
    for (const std::string &d : diagnostics) {
        std::cout << "    " << d << "\n";
    }
    return kExitInvalid;
}

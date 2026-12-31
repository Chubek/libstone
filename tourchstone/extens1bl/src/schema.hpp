#pragma once
#include "extens1bl.h"
#include <memory>
#include <string>
#include <vector>
namespace ex1 {
struct Schema {
    ex1_type type=EX1_NIL;
    std::shared_ptr<const Schema> item;
};
struct Signature {
    std::vector<Schema> params;
    Schema result;
    std::string canonical;
};
std::string schema_name(const Schema&);
std::string signature_name(const std::vector<Schema>&,const Schema&);
Signature parse_signature(const char*);
Schema parse_schema(const char*);
}

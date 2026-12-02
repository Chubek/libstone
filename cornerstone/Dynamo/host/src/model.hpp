#ifndef DYNAMO_MODEL_HPP
#define DYNAMO_MODEL_HPP

#include <dynamo/ldynamo.hpp>

namespace dynamo {

struct OperandType {
    std::string name;
    std::string type;
    bool is_term;
};

struct IrModel {
    std::string name;
    std::string kind;
    std::vector<Operation> operations;
    std::vector<OperandType> operand_types;
    std::optional<std::string> evaluation;
    std::optional<std::string> next;
    std::string serialized_ast;
    std::vector<FacetDescriptor> facets;
};

IrModel normalize(const Project &project);

} // namespace dynamo

#endif

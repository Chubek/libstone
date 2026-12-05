#ifndef DYNAMO_MODEL_HPP
#define DYNAMO_MODEL_HPP

#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>
#include <dynamo/stack_vm.hpp>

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
    std::optional<GraphicalProfile> graphical;
    std::optional<TreeProfile> tree;
    std::optional<StackVmProfile> stack_vm;
    std::optional<RegisterVmProfile> register_vm;
    std::vector<OperandType> operand_types;
    std::optional<std::string> evaluation;
    std::optional<std::string> next;
    std::string serialized_ast;
    std::vector<ProfileDirective> directives;
    std::vector<FacetDescriptor> facets;
};

IrModel normalize(const Project &project);

} // namespace dynamo

#endif

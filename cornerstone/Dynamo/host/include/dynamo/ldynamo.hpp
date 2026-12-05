#ifndef DYNAMO_LDYNAMO_HPP
#define DYNAMO_LDYNAMO_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace dynamo {

struct Source {
    std::string path; // Diagnostic label and default facet name source.
    std::string text;
};

struct FacetSource {
    std::string kind;
    Source source;
};

// The caller loads and validates the project manifest and data-plane contracts.
struct Project {
    std::string name;
    std::string kind;
    Source control;
    std::vector<FacetSource> facets;
};

// Frontend limits apply to the original CCAMR bytes, before parsing.
inline constexpr std::size_t ccamr_max_source_bytes = 256 * 1024;
inline constexpr std::size_t ccamr_max_project_source_bytes = 1024 * 1024;
inline constexpr std::size_t ccamr_max_facet_sources = 64;

struct SourcePosition {
    std::size_t offset, line, column;
};

struct SourceRange {
    SourcePosition begin, end;
};

struct ProfileDirective {
    std::string name;
    std::optional<std::string> target; // Absent for a chunk-wide directive.
    std::vector<std::string> params;
    SourceRange location;
    std::optional<SourceRange> statement;
};

struct Operation {
    std::string name; // Stable operation identifier; indices are for enumeration.
    std::vector<std::string> operands;
    std::optional<std::string> result;
};

// Declaration metadata only. The SSA invariant API maps these names to
// structural verification and explicit project contract predicates.
struct GraphicalProfile {
    std::optional<std::string> node_type, edge_type;
    std::vector<std::string> kinds, invariants, effects;
};

struct TreeOperator {
    std::string name;
    std::size_t arity = 0;
    std::string type;
    std::vector<std::string> traits;
};

// Operator and type declarations in source order. Traits and invariants are
// declarations; inspection does not establish that they hold.
struct TreeProfile {
    std::string expr_type;
    std::string width_type;
    std::vector<TreeOperator> operators;
    std::vector<std::string> invariants;
};

struct ProfileField;

struct FunctionDeclaration {
    std::size_t line;
    std::size_t column;
};

using ProfileValue =
    std::variant<std::monostate, bool, std::int64_t, double, std::string,
                 FunctionDeclaration, std::vector<ProfileField>>;

struct ProfileField {
    std::optional<std::string> name; // Absent for array entries.
    ProfileValue value;             // monostate represents an explicit nil.
};

namespace detail { struct FacetCallback; }

struct FacetDescriptor {
    std::string kind;
    std::string name; // Stable within its facet kind.
    std::string ir;
    std::string form;
    std::string source_path;
    std::vector<ProfileField> payload;
    std::string serialized_ast; // CCAMR S-expression AST, including directives.
    std::vector<ProfileDirective> directives;
    std::shared_ptr<const detail::FacetCallback> callback;
};

struct StackVmProfile;
struct RegisterVmProfile;
struct IrModel;

// Immutable model. References returned by its accessors are tied to the
// lifetime of the underlying model, shared by copies of this handle.
class Model {
public:
    Model(const Model &) noexcept = default;
    Model &operator=(const Model &) noexcept = default;

    const std::string &name() const noexcept;
    const std::string &kind() const noexcept;
    const std::vector<Operation> &operations() const noexcept;
    std::size_t operation_count() const noexcept;
    // Null for non-graphical models; omitted lists are empty.
    const GraphicalProfile *graphical_profile() const noexcept;
    const TreeProfile *tree_profile() const noexcept;
    const StackVmProfile *stack_vm_profile() const noexcept;
    const RegisterVmProfile *register_vm_profile() const noexcept;
    const std::string &control_ast() const noexcept;
    const std::vector<ProfileDirective> &control_directives() const noexcept;
    const std::vector<FacetDescriptor> &facets() const noexcept;

    // Resolves a declared profile by exact kind and name. No backend runs.
    const FacetDescriptor *find_facet(std::string_view kind,
                                      std::string_view name) const noexcept;

private:
    explicit Model(std::shared_ptr<const IrModel> ir) noexcept;
    std::shared_ptr<const IrModel> ir_;

    friend Model build(const Project &project);
    friend std::string emit_c11(const Model &model);
    friend std::string emit_markdown(const Model &model);
};

// Parse and normalize the supported CCAMR declaration subset without executing
// scripts or invoking backend engines. Invalid input throws std::runtime_error.
Model build(const Project &project);

// Emit a standalone C11 header with operation metadata and structural helpers.
std::string emit_c11(const Model &model);

} // namespace dynamo

#endif

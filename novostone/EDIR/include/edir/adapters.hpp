#ifndef NOVOSTONE_EDIR_ADAPTERS_HPP
#define NOVOSTONE_EDIR_ADAPTERS_HPP
#include <edir/model.hpp>
#include <filesystem>

// This is the actual C struct tag in Sandstone's DSymspec.h. Consumers using
// this adapter supply an existing generated catalog; no Lua is executed here.
struct dsymspec_target;

namespace edir::adapters {
enum class OverlapPolicy {
    reject_ambiguous,       // retain conflicting forms as unavailable records
    preserve_source_order   // explicit ArchML compatibility, not an ISA proof
};
struct ImportOptions {
    OverlapPolicy overlap_policy=OverlapPolicy::reject_ambiguous;
    std::size_t max_source_bytes=16u*1024u*1024u;
    std::size_t max_forms=16384;
};
struct ImportNote {
    std::string form_id,code,message;
};
struct ImportVariant {
    std::string form_id, source_id;
};
struct ImportResult {
    Profile profile;
    std::vector<ImportNote> notes;
    // Expanded adapter forms preserve their source operation identity.
    // Unlisted form IDs are the original source IDs.
    std::vector<ImportVariant> variants;
    // Canonical upstream document for ArchML, original source for SimpleISA,
    // textual inventory of DSymspec declarations. Not interpreted by EDIR.
    std::string source_metadata;
    std::size_t codec_count() const noexcept;
    std::size_t external_count() const noexcept;
    std::size_t metadata_count() const noexcept;
};

// Loads a literal ArchML document with Sandstone's actual validated parser.
// Never evaluates trusted-Scheme expansion code. Numeric bit coordinates,
// width, signedness, scale, class/fixed restrictions and mode features
// retain their upstream meaning. No claim of full architectural coverage.
ImportResult import_archml(const std::filesystem::path&, ImportOptions={});
// Uses the actual SimpleISA parser. Fixed fields and representable
// canonical streams are admitted; non-invertible recipes are catalogued.
ImportResult import_simple_isa(const std::filesystem::path&, ImportOptions={});
// Imports declared forms (or the encoder catalog if no forms were declared)
// as explicit external/metadata-only records. A forward recipe is not a
// bidirectional decoding rule. The caller owns the generated descriptor.
ImportResult import_dsymspec(const ::dsymspec_target&, ImportOptions={});
} // namespace edir::adapters
#endif

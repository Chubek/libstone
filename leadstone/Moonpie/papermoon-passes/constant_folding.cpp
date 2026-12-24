#include <moonpie/papermoon/pass_manager.hpp>
#include <mach7/patterns.hpp>

using namespace moonpie;
using namespace moonpie::papermoon;
using namespace mach7;

class ConstantFoldingPass : public PaperMoonPass {
public:
    void run(ASTNode* root) override {
        fold_constants(root);
    }
    
    const char* name() const override {
        return "constant-folding";
    }
    
private:
    void fold_constants(ASTNode* node) {
        Match(*node) {
            Case(C<BinaryOp>("+", C<Literal>(var<int>(a)), C<Literal>(var<int>(b)))) {
                // Replace with folded constant
                *node = Literal(a + b);
            }
        } EndMatch
        
        for (auto* child : node->children) {
            fold_constants(child);
        }
    }
};

extern "C" HEDLEY_EXPORT
void papermoon_register_passes(PassManager& pm) {
    pm.register_pass(new ConstantFoldingPass(), 100);
}

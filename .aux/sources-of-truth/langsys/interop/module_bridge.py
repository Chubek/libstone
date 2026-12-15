"""Bridge module imports and exports between language runtimes."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.module_bridge", category="interop", stage="linking",
    operations=("resolve_imports", "publish_exports", "adapt_module", "check_cycles"),
    input_types=("module_graph", "runtime_manifest"), output_types=("module_bindings",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)

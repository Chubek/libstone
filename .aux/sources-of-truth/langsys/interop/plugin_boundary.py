"""Load plugins through a versioned capability boundary."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.plugin_boundary", category="interop", stage="linking",
    operations=("load_plugin", "negotiate_capabilities", "bind_entrypoints", "unload_plugin"),
    input_types=("plugin_manifest", "host_abi"), output_types=("plugin_handle",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)

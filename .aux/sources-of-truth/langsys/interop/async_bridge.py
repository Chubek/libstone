"""Bridge futures, promises, and event loops across language runtimes."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.async_bridge", category="interop", stage="runtime",
    operations=("adapt_future", "schedule_task", "propagate_cancel", "propagate_error"),
    input_types=("async_value", "event_loop"), output_types=("foreign_promise",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)

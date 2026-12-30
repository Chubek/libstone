// Stand-in declaration for Clang's host launch hook. This example builds device
// code only and does not provide a SYCL runtime or a host definition.
template <class Name, class... Args>
void sycl_kernel_launch(const char *, Args &&...);

struct KernelName;

[[clang::sycl_kernel_entry_point(KernelName)]]
void kernel(int *out) {
    *out = 7;
}

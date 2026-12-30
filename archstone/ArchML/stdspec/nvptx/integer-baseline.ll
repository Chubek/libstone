target triple = "nvptx64-nvidia-cuda"

define ptx_kernel void @integer_baseline(ptr addrspace(1) %output, i32 %a, i32 %b) {
entry:
  %sum = add i32 %a, %b
  %delta = sub i32 %a, %b
  %product = mul i32 %sum, %delta
  %shifted = shl i32 %product, 2
  %mixed = xor i32 %shifted, %b
  %ordered = icmp ult i32 %a, %b
  %result = select i1 %ordered, i32 %mixed, i32 %product
  store i32 %result, ptr addrspace(1) %output, align 4
  ret void
}

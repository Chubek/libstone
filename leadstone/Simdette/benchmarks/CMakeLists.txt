foreach(name dot_product mandelbrot linalg_matrices data)
    add_executable(bench_${name} bench_${name}.cpp)
    target_link_libraries(bench_${name} PRIVATE Simdette::simdette)
endforeach()

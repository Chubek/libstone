project('simdette', 'cpp', version: '0.2.1', license: 'MIT',
  meson_version: '>=0.56.0', default_options: ['cpp_std=c++20'])
inc = include_directories('include')
simdette_dep = declare_dependency(include_directories: inc)
if get_option('build_tests')
  foreach name : ['addition','math','memory_load','linalg_vectors','linalg_matrices','linalg_fuzz','comprehensive','traits','portable_simd','native_arm_rvv','runtime_arm_rvv']
    exe = executable('test_' + name, 'tests/test_' + name + '.cpp', dependencies: simdette_dep)
    test(name, exe)
  endforeach
endif
if get_option('install_headers')
  install_subdir('include/simdette', install_dir: get_option('includedir'))
endif

Simdette User Manual
====================

Welcome to the Simdette User Manual. This guide teaches you how to use Simdette,
a header-only C++20 abstraction library for SIMD intrinsics.

.. toctree::
   :maxdepth: 2
   :caption: Contents:

   introduction
   getting-started
   core-concepts
   architecture-support
   math-operations
   memory-management
   examples
   best-practices

Introduction
------------

Simdette provides a high-level, operator-overloaded frontend for CPU SIMD intrinsics,
allowing you to write vectorized code without knowing any intrinsics.

Key Features
------------

- **Zero-intrinsic knowledge required**: Write code like ``a + b`` and it maps to hardware
- **Cross-platform**: Supports x86 (SSE, AVX, AVX2, AVX-512), ARM (NEON, SVE), WebAssembly (SIMD128)
- **Header-only**: No compilation or installation needed
- **C++20**: Uses concepts and constraints for type safety

Quick Start
-----------

.. code-block:: cpp

   #include "simdette/simdette.hpp"

   using f32x4 = simdette::batch<float, simdette::default_arch>;

   f32x4 a{1.0f, 2.0f, 3.0f, 4.0f};
   f32x4 b{5.0f, 6.0f, 7.0f, 8.0f};

   f32x4 sum = a + b;          // Element-wise addition
   f32x4 prod = a * b;         // Element-wise multiplication
   f32x4 mask = a < b;         // Comparison (returns mask)

Table of Contents
-----------------

1. :doc:`introduction` - Overview and quick start
2. :doc:`getting-started` - Setting up your project
3. :doc:`core-concepts` - Understanding batches and architectures
4. :doc:`architecture-support` - Detailed architecture-specific information
5. :doc:`math-operations` - Available math functions
6. :doc:`memory-management` - Memory alignment and access
7. :doc:`examples` - Complete usage examples
8. :doc:`best-practices` - Performance tips and best practices

Index
-----

* :ref:`genindex`
* :ref:`modindex`

// ============================================================================
// Simdette Example: Mandelbrot Set Generation
// ============================================================================
// This example demonstrates a compute-intensive SIMD application: generating
// the Mandelbrot fractal set using parallel computation.
// ============================================================================

#include "simdette/simdette.hpp"
#include <iostream>
#include <vector>
#include <cmath>
#include <complex>
#include <chrono>
#include <cstdint>

// ============================================================================
// Scalar Implementation
// ============================================================================

int mandelbrot_scalar(std::complex<double> c, int max_iterations) {
    std::complex<double> z(0.0, 0.0);
    int iteration = 0;
    
    while (iteration < max_iterations && std::abs(z) < 2.0) {
        z = z * z + c;
        ++iteration;
    }
    
    return iteration;
}

// ============================================================================
// SIMD Implementation (using complex number decomposition)
// ============================================================================

struct MandelbrotConfig {
    double re_min, re_max;
    double im_min, im_max;
    int width, height;
    int max_iterations;
};

std::vector<uint8_t> mandelbrot_simd(const MandelbrotConfig& config) {
    using B=simdette::batch<double>;
    std::vector<uint8_t> pixels(static_cast<std::size_t>(config.width)*config.height);
    double re_step=(config.re_max-config.re_min)/config.width;
    double im_step=(config.im_max-config.im_min)/config.height;
    for(int y=0;y<config.height;++y)for(int x=0;x<config.width;x+=static_cast<int>(B::width)){
        B::array_type re{};
        auto n=std::min<std::size_t>(B::width,config.width-x);
        for(std::size_t j=0;j<n;++j)re[j]=config.re_min+(x+j)*re_step;
        auto it=simdette::mandelbrot_iterations(B::from_array(re),B(config.im_min+y*im_step),config.max_iterations);
        for(std::size_t j=0;j<n;++j)pixels[y*config.width+x+j]=simdette::saturating_cast<std::uint8_t>(it[j]);
    }
    return pixels;
}

// ============================================================================
// Coloring
// ============================================================================

uint32_t color_from_iteration(int iteration, int max_iterations) {
    if (iteration == max_iterations) {
        return 0xFF000000;  // Black for interior
    }
    
    // Smooth coloring
    float t = static_cast<float>(iteration) / max_iterations;
    
    uint8_t r = static_cast<uint8_t>(sin(t * 10.0f + 0.0f) * 127.5f + 127.5f);
    uint8_t g = static_cast<uint8_t>(sin(t * 10.0f + 2.0f) * 127.5f + 127.5f);
    uint8_t b = static_cast<uint8_t>(sin(t * 10.0f + 4.0f) * 127.5f + 127.5f);
    
    return (255u << 24) | (std::uint32_t(b) << 16) | (std::uint32_t(g) << 8) | r;
}

// ============================================================================
// ASCII Visualization
// ============================================================================

void print_ascii(const std::vector<uint8_t>& pixels, int width, int height) {
    std::cout << "Mandelbrot Set (ASCII):\n";
    std::cout << "========================\n\n";
    
    const char* chars = " .:-=+*#%@";
    
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int idx = y * width + x;
            int intensity = pixels[idx];
            int char_idx = intensity * (11 - 1) / 255;
            char_idx = std::min(char_idx, 10);
            std::cout << chars[char_idx];
        }
        std::cout << "\n";
    }
    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=== Simdette Mandelbrot Example ===\n\n";
    
    MandelbrotConfig config{
        -2.5, 1.0,    // Real range
        -1.5, 1.5,    // Imaginary range
        80, 60,       // Resolution (ASCII display)
        100           // Max iterations
    };
    
    std::cout << "Configuration:\n";
    std::cout << "  Real range: [" << config.re_min << ", " << config.re_max << "]\n";
    std::cout << "  Imag range: [" << config.im_min << ", " << config.im_max << "]\n";
    std::cout << "  Resolution: " << config.width << "x" << config.height << "\n";
    std::cout << "  Max iterations: " << config.max_iterations << "\n\n";
    
    // Generate Mandelbrot set
    std::cout << "Generating Mandelbrot set...\n";
    
    auto start = std::chrono::high_resolution_clock::now();
    auto pixels = mandelbrot_simd(config);
    auto end = std::chrono::high_resolution_clock::now();
    
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    std::cout << "Generation time: " << duration << " ms\n\n";
    
    // Print ASCII representation
    print_ascii(pixels, config.width, config.height);
    
    // Color histogram
    std::vector<int> histogram(256, 0);
    for (uint8_t p : pixels) {
        histogram[p]++;
    }
    
    std::cout << "Iteration histogram (first 20 bins):\n";
    for (int i = 0; i < 20; ++i) {
        std::cout << "  Iteration " << i << ": " << histogram[i] << " pixels\n";
    }
    
    std::cout << "\n=== Mandelbrot Example Complete ===\n";
    
    return 0;
}

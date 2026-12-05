#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest.h"

#include <core/lib.hpp>
#include <renderers/renderer.hpp>

int main(int argc, char** argv) {
    initialize_core_lib();
    initialize_renderer_lib();
    return doctest::Context(argc, argv).run();
}

#include <core/lib.cpp>
#include <math/mat2.cpp>
#include <math/mat3.cpp>
#include <math/mat4.cpp>
#include <math/vec2.cpp>
#include <math/vec3.cpp>

#include "structs/test_swap_back_list.cpp"
#include "test_array.cpp"
#include "test_clipping.cpp"
#include "test_mat2.cpp"
#include "test_mat3.cpp"
#include "test_mat4.cpp"
#include "test_memory_arena.cpp"
#include "test_render_line_bresenham.cpp"
#include "test_renderer.cpp"
#include "test_simd.cpp"
#include "test_sort.cpp"
#include "test_string8.cpp"

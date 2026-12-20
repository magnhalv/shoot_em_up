#include "core/color.hpp"
#include "platform/assert.hpp"
#include <cstdio>
#include <renderers/renderer.hpp>

auto create_frame_buffer(MemoryArena& arena, i32 width, i32 height) -> Buffer2D {
    Buffer2D buffer = {};
    buffer.width = width;
    buffer.height = height;
    buffer.bytes_per_pixel = BYTES_PER_PIXEL;
    buffer.pitch = buffer.width * buffer.bytes_per_pixel;
    buffer.memory_size = buffer.pitch * buffer.height;
    buffer.memory = arena.allocate(buffer.memory_size);
    return buffer;
}

auto initialize_renderer_lib() -> void {
    if (cpu_supports_avx512f()) {
        apply_frame_buffer = apply_frame_buffer_AVX512;
    }
    else {
        apply_frame_buffer = apply_frame_buffer_scalar;
    }
    apply_frame_buffer = apply_frame_buffer_scalar;
}

auto sample_buffer(Buffer2D* src, Buffer2D* dest) {
}

auto apply_frame_buffer_AVX512(Buffer2D* src, Buffer2D* dest) -> void {

    Assert(dest->bytes_per_pixel == src->bytes_per_pixel);
    Assert(dest->width >= src->width);
    Assert(dest->height >= src->height);

    // We know this is within bounds.
    // ivec2 src_start = { tile->rect.min_x, tile->rect.min_y };
    // ivec2 src_end = { tile->rect.max_x, tile->rect.max_y };
    //
    // ivec2 dest_start = { tile->rect.min_x * scale.x, tile->rect.min_y * scale.y };
    // ivec2 dest_end = { tile->rect.max_x * scale.x, tile->rect.max_y * scale.y };
    //
    // const i32 LANE_COUNT = 16;
    // if (scale.x == 1) {
    //     for (i32 y = dest_start.y; y < dest_end.y; y++) {
    //         u32* dest = GET_PIXEL(dest, dest_start.x, y);
    //
    //         i32 offset_y = y - dest_start.y;
    //         u32* src = GET_PIXEL(src, src_start.x, (i32)(src_start.y + offset_y));
    //         for (i32 x = dest_start.x; x < dest_end.x; x += LANE_COUNT) {
    //             __m512i src_colors_v16 = _mm512_load_epi32(src);
    //             __mmask16 mask_16 = _mm512_cmpgt_epu32_mask(src_colors_v16, _mm512_setzero_si512());
    //             _mm512_mask_storeu_epi32((void*)dest, mask_16, src_colors_v16);
    //             dest += LANE_COUNT;
    //             src += LANE_COUNT;
    //         }
    //     }
    // }
    // else if (scale.x == 4) {
    //     __m512i repeat_v16 = _mm512_setr_epi32(0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3);
    //     i32 dx = LANE_COUNT / 4;
    //     f32 dy = 1.0f / 4.0f;
    //     f32 offset_y = 0;
    //     for (i32 y = dest_start.y; y < dest_end.y; y++) {
    //         u32* dest = GET_PIXEL(dest, dest_start.x, y);
    //
    //         u32* src = GET_PIXEL(src, src_start.x, (i32)(src_start.y + offset_y));
    //         for (i32 x = dest_start.x; x < dest_end.x; x += LANE_COUNT) {
    //             __m128i src_v4 = _mm_load_si128((__m128i const*)(src));
    //             __m512i src_colors_v16 = _mm512_permutexvar_epi32(repeat_v16, _mm512_castsi128_si512(src_v4));
    //             // Store all values that are not 0
    //             __mmask16 mask16 = _mm512_cmpgt_epu32_mask(src_colors_v16, _mm512_setzero_si512());
    //             _mm512_mask_storeu_epi32((void*)dest, mask16, src_colors_v16);
    //             dest += LANE_COUNT;
    //             src += dx;
    //         }
    //         offset_y += dy;
    //     }
    // }
    // else if (scale.x == 16) {
    //     f32 dy = 1.0f / 16.0f;
    //     f32 offset_y = 0;
    //     for (i32 y = dest_start.y; y < dest_end.y; y++) {
    //         u32* dest = GET_PIXEL(dest, dest_start.x, y);
    //
    //         u32* src = GET_PIXEL(src, src_start.x, (i32)(src_start.y + offset_y));
    //         for (i32 x = dest_start.x; x < dest_end.x; x += LANE_COUNT) {
    //             __m512i src_v16 = _mm512_set1_epi32((i32)*src);
    //             // Store all values that are not 0
    //             __mmask16 mask16 = _mm512_cmpgt_epu32_mask(src_v16, _mm512_setzero_si512());
    //             _mm512_mask_storeu_epi32((void*)dest, mask16, src_v16);
    //             dest += LANE_COUNT;
    //             src++;
    //         }
    //         offset_y += dy;
    //     }
    // }
    // else {
    //     InvalidCodePath;
    // }
}

auto apply_frame_buffer_scalar(Buffer2D* src_buf, Buffer2D* dest_buf) -> void {
    Assert(dest_buf->bytes_per_pixel == src_buf->bytes_per_pixel);
    Assert(dest_buf->width <= src_buf->width);
    Assert(dest_buf->height <= src_buf->height);

    i32 box_dim_x = src_buf->width / dest_buf->width;
    i32 box_dim_y = src_buf->height / dest_buf->height;

    if (box_dim_x == 1 && box_dim_y == 1) {
        for (i32 y = 0; y < dest_buf->height; y++) {
            f32 frac_y = (f32)y / dest_buf->height;
            for (i32 x = 0; x < dest_buf->width; x++) {
                f32 frac_x = (f32)x / dest_buf->width;

                i32 src_x = (i32)(src_buf->width * frac_x);
                i32 src_y = (i32)(src_buf->height * frac_y);

                u32 src_color = *src_buf->get_pixel(src_x, src_y);
                if (src_color > 0) {
                    dest_buf->set(x, y, src_color);
                }
            }
        }
    }
    else {
        for (i32 y = 0; y < dest_buf->height; y++) {
            f32 frac_y = (f32)y / dest_buf->height;
            for (i32 x = 0; x < dest_buf->width; x++) {
                f32 frac_x = (f32)x / dest_buf->width;

                i32 src_x = (i32)(src_buf->width * frac_x);
                i32 src_y = (i32)(src_buf->height * frac_y);
                vec4 c_l1 = {};
                f32 r = 1.0f / (box_dim_y * box_dim_x);

                i32 box_end_x = hm::min(src_x + box_dim_x, src_buf->width);
                i32 box_end_y = hm::min(src_y + box_dim_y, src_buf->height);
                for (i32 box_y = src_y; box_y < box_end_y; box_y++) {
                    for (i32 box_x = src_x; box_x < box_end_x; box_x++) {
                        u32 src_color = *src_buf->get_pixel(box_x, box_y);
                        if (src_color == 0) {
                            continue;
                        }
                        vec4 l1 = unpack4x8_srgb255_to_linear1(src_color);
                        c_l1 = c_l1 + (l1 * r);
                    }
                }
                u32 c_packed = linear1_to_packed8x4_srgb255(c_l1);
                dest_buf->set(x, y, c_packed);
            }
        }
    }
}

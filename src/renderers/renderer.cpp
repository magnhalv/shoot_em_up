#include <platform/assert.hpp>

#include <core/color.hpp>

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

auto apply_frame_buffer_AVX512(Buffer2D* src, Buffer2D* dest, Rectangle2i dest_rect) -> void {
    InvalidCodePath;
}

auto apply_frame_buffer_scalar(Buffer2D* src_buf, Buffer2D* dest_buf, Rectangle2i rect) -> void {
    Assert(dest_buf->bytes_per_pixel == src_buf->bytes_per_pixel);
    Assert(dest_buf->width <= src_buf->width);
    Assert(dest_buf->height <= src_buf->height);

    i32 box_dim_x = src_buf->width / dest_buf->width;
    i32 box_dim_y = src_buf->height / dest_buf->height;

    i32 min_x = rect.min_x;
    i32 max_x = rect.max_x;
    i32 min_y = rect.min_y;
    i32 max_y = rect.max_y;

    if (box_dim_x == 1 && box_dim_y == 1) {
        for (i32 y = min_y; y < max_y; y++) {
            f32 frac_y = (f32)y / dest_buf->height;
            for (i32 x = min_x; x < max_x; x++) {
                f32 frac_x = (f32)x / dest_buf->width;

                i32 src_x = (i32)(src_buf->width * frac_x);
                i32 src_y = (i32)(src_buf->height * frac_y);

                if (src_buf->kind == Buffer2dKind__RGBA8) {
                    u32 src_color = *src_buf->get_pixel(src_x, src_y);
                    dest_buf->set(x, y, src_color);
                }
                else {
                    f32 channel = *src_buf->get_pixel_f32(src_x, src_y);
                    u8 c8 = (u8)(channel);
                    u32 c = c8 << 24 | c8 << 16 | c8 << 8 | c8;
                    dest_buf->set(x, y, c);
                }
            }
        }
    }
    else {
        for (i32 y = min_y; y < max_y; y++) {
            f32 frac_y = (f32)y / dest_buf->height;
            for (i32 x = min_x; x < max_x; x++) {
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
                        vec4 l1;
                        if (src_buf->kind == Buffer2dKind__RGBA8) {
                            l1 = unpack4x8_srgb255_to_linear1(src_color);
                        }
                        else {
                            f32 channel = *src_buf->get_pixel_f32(src_x, src_y);
                            u8 c8 = (u8)(channel);
                            u32 c = c8 << 24 | c8 << 16 | c8 << 8 | c8;
                            l1 = unpack4x8_srgb255_to_linear1(c);
                        }
                        c_l1 = c_l1 + (l1 * r);
                    }
                }
                u32 c_packed = linear1_to_packed8x4_srgb255(c_l1);
                dest_buf->set(x, y, c_packed);
            }
        }
    }
}

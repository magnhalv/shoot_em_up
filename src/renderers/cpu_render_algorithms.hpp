#pragma once

#include <cmath>
#include <math/math.hpp>
#include <platform/platform.hpp>
#include <platform/types.hpp>

#include <core/array.hpp>
#include <core/base_thread_context.hpp>
#include <core/color.hpp>
#include <core/list.hpp>
#include <core/memory.hpp>
#include <core/memory_arena.hpp>
#include <core/util.hpp>

#include <math/util.hpp>
#include <math/vec2.hpp>
#include <math/vec4.hpp>

#include "core/mesh.hpp"
#include "renderer.hpp"

const i32 PIXEL_SIZE = 4;

struct Bitmap {
    void* data;
    i32 width;
    i32 height;
    i32 size;
    i32 count;
    i32 pitch;
    i32 bytes_per_pixel;

    auto inline at(i32 i) -> u32 {
        i32 location = (i * bytes_per_pixel);
        Assert(location < size);
        return *(u32*)((u8*)data + location);
    }
    auto inline at(i32 x, i32 y) -> u32 {
        i32 location = (y * pitch) + (x * bytes_per_pixel);
        Assert(location < size);
        return *(u32*)((u8*)data + location);
    }

    auto inline set(i32 x, i32 y, u32 value) -> void {
        i32 location = (y * pitch) + (x * bytes_per_pixel);
        Assert(location < size);
        *(u32*)((u8*)data + location) = value;
    }

    static auto create(i32 width, i32 height, MemoryArena* arena) -> Bitmap {
        Bitmap result;
        result.width = width;
        result.height = height;
        result.count = width * height;
        result.size = width * height * PIXEL_SIZE;
        result.pitch = width * PIXEL_SIZE;
        result.bytes_per_pixel = PIXEL_SIZE;
        result.data = arena->allocate(result.size);
        return result;
    }
};

struct Texture {
    Array<Bitmap> mip_levels;

    // TODO:
    // void* memory
    // void* memory_size
};

struct TriangleAttribute {
    Texture* texture;
    TextureWrapMode texture_wrap_mode;
    StackArray<vec2, 3> uv;
    Material material;

    StackArray<vec3, 3> P_world;
    StackArray<vec3, 3> N_world;
    bool shadow;
};

// Note, z is in view space, whereas x and y are in clip space
auto inline viewport_to_canvas(f32 x, f32 y, f32 z_view, i32 window_width, i32 window_height) -> vec3 {
    const f32 new_x = (x * 0.5f + 0.5f) * (window_width);
    const f32 new_y = (y * 0.5f + 0.5f) * (window_height);
    return { new_x, new_y, 1 / z_view };
}

auto inline project_vertex(vec4 v, i32 window_width, i32 window_height) -> vec3 {
    return viewport_to_canvas(v.x / v.w, v.y / v.w, v.w, window_width, window_height);
}

auto inline is_inside_view(vec4 p) -> bool {
    return in_range(-p.w, p.x, p.w) && in_range(-p.w, p.y, p.w) && in_range(-p.w, p.z, p.w);
}

// TODO: Premultiplied alpha
auto inline generate_mip_map_texture(u32* data, i32 width, i32 height, MemoryArena* arena) -> Texture {
    Texture result = {};

    i32 level_count = floor_log2(hm::max(width, height)) + 1;

    result.mip_levels = Array<Bitmap>::create(level_count, arena);

    result.mip_levels[0] = Bitmap::create(width, height, arena);
    copy_memory_from_to(data, result.mip_levels[0].data, result.mip_levels[0].size);

    const i32 mask_size = 2;
    for (i32 level = 1; level < level_count; level++) {
        Bitmap* src_level = &result.mip_levels[level - 1];

        i32 target_width = hm::max(src_level->width / 2, 1);
        i32 target_height = hm::max(src_level->height / 2, 1);

        Bitmap* target_level = &result.mip_levels[level];
        *target_level = Bitmap::create(target_width, target_height, arena);

        for (i32 y = 0; y < target_height; y++) {
            for (i32 x = 0; x < target_width; x++) {
                i32 x0 = clamp(x * mask_size, 0, src_level->width - 1);
                i32 y0 = clamp(y * mask_size, 0, src_level->height - 1);
                i32 x1 = clamp(x0 + 1, 0, src_level->width - 1);
                i32 y1 = clamp(y0 + 1, 0, src_level->height - 1);
                vec4 c00 = unpack4x8_srgb255_to_linear1(src_level->at(x0, y0));
                vec4 c10 = unpack4x8_srgb255_to_linear1(src_level->at(x1, y0));
                vec4 c01 = unpack4x8_srgb255_to_linear1(src_level->at(x0, y1));
                vec4 c11 = unpack4x8_srgb255_to_linear1(src_level->at(x1, y1));
                vec4 c = (c00 + c10 + c01 + c11) * 0.25;
                u32 packed_color = linear1_to_packed8x4_srgb255(c);

                target_level->set(x, y, packed_color);
            }
        }
    }
    return result;
}

auto inline render_line_bresenham_x(
    i32 xs, i32 ys, i32 xe, i32 ye, i32 dx, i32 dy, u32 color, Rectangle2i clip_rect, Buffer2D& buffer) {
    i32 e = -(dx >> 1);

    i32 y_inc = dy > 0 ? 1 : -1;
    dy = dy > 0 ? dy : -dy;
    i32 x = xs;
    i32 y = ys;
    while (x <= xe) {
        if (is_inside(ivec2(x, y), clip_rect)) {
            u32* dest = (u32*)((u8*)buffer.memory + (y * buffer.pitch) + (x * buffer.bytes_per_pixel));
            *dest = color;
        }
        x++;
        e += dy;
        if (e >= 0) {
            y += y_inc;
            e -= dx;
        }
    }
}

auto inline render_line_bresenham_y(
    i32 xs, i32 ys, i32 xe, i32 ye, i32 dx, i32 dy, u32 color, Rectangle2i clip_rect, Buffer2D& buffer) {
    i32 e = -(dy >> 1);

    i32 x = xs;
    i32 y = ys;

    i32 x_inc = dx > 0 ? 1 : -1;
    dx = abs(dx);

    while (y <= ye) {
        if (is_inside(ivec2(x, y), clip_rect)) {
            buffer.set(x, y, color);
        }

        y++;
        e += dx;
        if (e >= 0) {
            x = x + x_inc;
            e -= dy;
        }
    }
}

auto inline render_line_bresenham(vec2 start, vec2 end, vec4 color, Rectangle2i clip_rect, Buffer2D& buffer) -> void {
    i32 xs = round_f32_to_i32(start.x);
    i32 xe = round_f32_to_i32(end.x);
    i32 ys = round_f32_to_i32(start.y);
    i32 ye = round_f32_to_i32(end.y);

    i32 dx = xe - xs;
    i32 dy = ye - ys;

    u32 color_packed = pack_color_8x4(color);
    bool is_x_major = abs(dx) >= abs(dy);
    if (is_x_major) {
        if (dx >= 0) {
            render_line_bresenham_x(xs, ys, xe, ye, dx, dy, color_packed, clip_rect, buffer);
        }
        else {
            render_line_bresenham_x(xe, ye, xs, ys, -dx, -dy, color_packed, clip_rect, buffer);
        }
    }
    else {
        if (dy >= 0) {
            render_line_bresenham_y(xs, ys, xe, ye, dx, dy, color_packed, clip_rect, buffer);
        }
        else {
            render_line_bresenham_y(xe, ye, xs, ys, -dx, -dy, color_packed, clip_rect, buffer);
        }
    }
}

auto inline set_pixel(i32 x, i32 y, u32 color, Rectangle2i clip_rect, Buffer2D& buffer) {
    if (is_inside(ivec2(x, y), clip_rect)) {
        buffer.set(x, y, color);
    }
}

auto inline set_pixel_with_z_buffer(i32 x, i32 y, f32 z, u32 color, Rectangle2i clip_rect, FrameBuffer& buffer) {
    f32* curr_z = buffer.z.get_pixel_f32(x, y);
    // z > curr_z even though z grows forward. This is due to the 1/z which gives a smaller z-component the further away it is.
    if (is_inside(ivec2(x, y), clip_rect) && z > *curr_z) {
        buffer.color.set(x, y, color);
        buffer.z.set_f32(x, y, z);
    }
}

auto inline set_pixels(i32 x_start, i32 x_end, i32 y, u32 color, Rectangle2i clip_rect, Buffer2D& buffer) {
    if (!in_range(clip_rect.min_y, y, clip_rect.max_y)) {
        return;
    }
    x_start = hm::max(x_start, clip_rect.min_x);
    x_end = hm::min(x_end, clip_rect.max_x);
    Assert(x_start <= x_end);
    set_memory_u32(buffer.get_pixel(x_start, y), color, x_end - x_start);
}

auto inline set_8_pixels(i32 x, i32 y, i32 cx, i32 cy, u32 color, Rectangle2i clip_rect, Buffer2D& buffer) {
    set_pixel(cx + x, cy + y, color, clip_rect, buffer);
    set_pixel(cx - x, cy + y, color, clip_rect, buffer);

    set_pixel(cx + x, cy - y, color, clip_rect, buffer);
    set_pixel(cx - x, cy - y, color, clip_rect, buffer);

    set_pixel(cx + y, cy + x, color, clip_rect, buffer);
    set_pixel(cx - y, cy + x, color, clip_rect, buffer);

    set_pixel(cx + y, cy - x, color, clip_rect, buffer);
    set_pixel(cx - y, cy - x, color, clip_rect, buffer);
}

auto inline fill_8_pixels(i32 x, i32 y, i32 cx, i32 cy, u32 color, Rectangle2i clip_rect, Buffer2D& buffer) {
    set_8_pixels(x, y, cx, cy, color, clip_rect, buffer);
    {
        // Note, order matters here! Assuming that start < end
        i32 xs = cx - x + 1;
        i32 ys = cy + y;
        i32 xe = cx + x - 1;
        i32 ye = cy + y;
        i32 dx = xe - xs;
        i32 dy = ye - ys;
        render_line_bresenham_x(xs, ys, xe, ye, dx, dy, color, clip_rect, buffer);
    }

    {
        i32 xs = cx - x + 1;
        i32 ys = cy - y;
        i32 xe = cx + x - 1;
        i32 ye = cy - y;
        i32 dx = xe - xs;
        i32 dy = ye - ys;
        render_line_bresenham_x(xs, ys, xe, ye, dx, dy, color, clip_rect, buffer);
    }

    {
        i32 xs = cx - y + 1;
        i32 ys = cy + x;
        i32 xe = cx + y - 1;
        i32 ye = cy + x;
        i32 dx = xe - xs;
        i32 dy = ye - ys;
        render_line_bresenham_x(xs, ys, xe, ye, dx, dy, color, clip_rect, buffer);
    }

    {
        i32 xs = cx - y + 1;
        i32 ys = cy - x;
        i32 xe = cx + y - 1;
        i32 ye = cy - x;
        i32 dx = xe - xs;
        i32 dy = ye - ys;
        render_line_bresenham_x(xs, ys, xe, ye, dx, dy, color, clip_rect, buffer);
    }
}

auto inline render_circle_bresenham(vec2 P, f32 radius, vec4 color, Rectangle2i clip_rect, Buffer2D& buffer) -> void {
    i32 x = 0;
    i32 y = round_f32_to_i32(radius);
    i32 e = -y;

    i32 px = round_f32_to_i32(P.x);
    i32 py = round_f32_to_i32(P.y);
    u32 c = pack_color_8x4(color);
    while (x <= y) {
        set_8_pixels(x, y, px, py, c, clip_rect, buffer);
        e = e + (2 * x) + 1;
        x++;
        if (e >= 0) {
            e = e - (2 * y) + 2;
            y--;
        }
    }
}

auto inline render_filled_circle_bresenham(vec2 P, f32 radius, vec4 color, Rectangle2i clip_rect, Buffer2D& buffer) -> void {
    i32 x = 0;
    i32 y = round_f32_to_i32(radius);
    i32 e = -y;

    i32 px = round_f32_to_i32(P.x);
    i32 py = round_f32_to_i32(P.y);
    u32 c = pack_color_8x4(color);
    while (x <= y) {
        fill_8_pixels(x, y, px, py, c, clip_rect, buffer);
        e = e + (2 * x) + 1;
        x++;
        if (e >= 0) {
            e = e - (2 * y) + 2;
            y--;
        }
    }
}

/// @brief: Moving from i0 to i1, this function will return all the "d"s for every discrete value of i between i0 and i1
auto inline interpolate_i32(i32 i0, i32 d0, i32 i1, i32 d1, MemoryArena* arena) -> Array<i32> {
    Assert(i0 <= i1);
    if (i0 == i1) {
        auto result = Array<i32>::create(1, arena);
        result[0] = d0;
        return result;
    }
    i32 length = (i1 - i0) + 1;
    auto result = Array<i32>::create(length, arena);

    f32 a = ((f32)(d1 - d0)) / (i1 - i0); // dd/di
    f32 d = (f32)d0;
    for (i32 i = 0; i < length; i++) {
        result[i] = round_f32_to_i32(d);
        d += a;
    }
    return result;
}

/// @brief: Moving from i-1 to i1, this function will return all the "d"s for every discrete value of i between i0 and i1
auto inline interpolate_f32(i32 i0, f32 d0, i32 i1, f32 d1, MemoryArena* arena) -> Array<f32> {
    // Assert(i0 <= i1);
    if (i0 == i1) {
        auto result = Array<f32>::create(1, arena);
        result[0] = d0;
        return result;
    }
    i32 length = abs(i1 - i0) + 1;
    auto result = Array<f32>::create(length, arena);

    f32 a = (d1 - d0) / (i1 - i0); // dd/di
    f32 d = d0;
    for (i32 i = 0; i < length; i++) {
        result[i] = d;
        d += a;
    }
    return result;
}

auto inline rasterize_line_gambetta_internal(
    vec3 P0, vec3 P1, u32 color, Rectangle2i clip_rect, FrameBuffer& buffer, MemoryArena* arena) -> void {
    if (abs(P1.x - P0.x) > abs(P1.y - P0.y)) {
        if (P0.x > P1.x) {
            vec3_swap(P0, P1);
        }
        i32 x0 = round_f32_to_i32(P0.x);
        i32 y0 = round_f32_to_i32(P0.y);
        i32 x1 = round_f32_to_i32(P1.x);
        i32 y1 = round_f32_to_i32(P1.y);
        Array<i32> ys = interpolate_i32(x0, y0, x1, y1, arena);
        for (i32 x = x0; x <= x1; x++) {
            set_pixel(x, ys[x - x0], color, clip_rect, buffer.color);
        }
    }
    else {
        if (P0.y > P1.y) {
            vec3_swap(P0, P1);
        }
        i32 x0 = round_f32_to_i32(P0.x);
        i32 y0 = round_f32_to_i32(P0.y);
        i32 x1 = round_f32_to_i32(P1.x);
        i32 y1 = round_f32_to_i32(P1.y);
        Array<i32> xs = interpolate_i32(y0, x0, y1, x1, arena);
        for (i32 y = y0; y <= y1; y++) {
            set_pixel(xs[y - y0], y, color, clip_rect, buffer.color);
        }
    }
}

auto inline render_line_gambetta_intensity_internal(vec3 P0, vec3 P1, f32 h0, f32 h1, vec4 color_l1,
    Rectangle2i clip_rect, Buffer2D& buffer, MemoryArena* arena) -> void {
    if (abs(P1.x - P0.x) > abs(P1.y - P0.y)) {
        if (P0.x > P1.x) {
            vec3_swap(P0, P1);
            swap_f32(h0, h1);
        }
        i32 x0 = round_f32_to_i32(P0.x);
        i32 y0 = round_f32_to_i32(P0.y);
        i32 x1 = round_f32_to_i32(P1.x);
        i32 y1 = round_f32_to_i32(P1.y);
        Array<i32> ys = interpolate_i32(x0, y0, x1, y1, arena);
        Array<f32> hs = interpolate_f32(x0, h0, x1, h1, arena);
        for (i32 x = x0; x <= x1; x++) {
            i32 index = x - x0;
            vec4 h_corrected_color = hs[index] * color_l1;
            set_pixel(x, ys[x - x0], linear1_to_packed8x4_srgb255(h_corrected_color), clip_rect, buffer);
        }
    }
    else {
        if (P0.y > P1.y) {
            vec3_swap(P0, P1);
            swap_f32(h0, h1);
        }
        i32 x0 = round_f32_to_i32(P0.x);
        i32 y0 = round_f32_to_i32(P0.y);
        i32 x1 = round_f32_to_i32(P1.x);
        i32 y1 = round_f32_to_i32(P1.y);
        Array<i32> xs = interpolate_i32(y0, x0, y1, x1, arena);
        Array<f32> hs = interpolate_f32(y0, h0, y1, h1, arena);
        for (i32 y = y0; y <= y1; y++) {
            i32 index = y - y0;
            vec4 h_corrected_color = hs[index] * color_l1;
            set_pixel(xs[y - y0], y, linear1_to_packed8x4_srgb255(h_corrected_color), clip_rect, buffer);
        }
    }
}

auto inline render_line_gambetta(vec3 P0, vec3 P1, vec4 color, Rectangle2i clip_rect, FrameBuffer& buffer, MemoryArena* arena)
    -> void {
    u32 c = pack_color_8x4(color);
    rasterize_line_gambetta_internal(P0, P1, c, clip_rect, buffer, arena);
}

auto inline rasterize_triangle_writeframe_gambetta(
    vec3 P0, vec3 P1, vec3 P2, vec4 color, Rectangle2i clip_rect, FrameBuffer& buffer, MemoryArena* arena) -> void {
    render_line_gambetta(P0, P1, color, clip_rect, buffer, arena);
    render_line_gambetta(P1, P2, color, clip_rect, buffer, arena);
    render_line_gambetta(P2, P0, color, clip_rect, buffer, arena);
}

auto inline rasterize_triangle_filled_gambetta(
    vec3 P0, vec3 P1, vec3 P2, vec4 color, Rectangle2i clip_rect, FrameBuffer& buffer, MemoryArena* arena) -> void {

    // P0 on the bottom, P2 on top
    if (P1.y < P0.y) {
        vec3_swap(P0, P1);
    }
    if (P2.y < P0.y) {
        vec3_swap(P0, P2);
    }
    if (P2.y < P1.y) {
        vec3_swap(P1, P2);
    }

    u32 packed_color = pack_color_8x4(color);

    i32 x0 = floor_f32_to_i32(P0.x);
    i32 y0 = floor_f32_to_i32(P0.y);
    f32 z0 = P0.z;
    i32 x1 = floor_f32_to_i32(P1.x);
    i32 y1 = floor_f32_to_i32(P1.y);
    f32 z1 = P1.z;
    i32 x2 = floor_f32_to_i32(P2.x);
    i32 y2 = floor_f32_to_i32(P2.y);
    f32 z2 = P2.z;

    Array<i32> x01 = interpolate_i32(y0, x0, y1, x1, arena);
    Array<f32> z01 = interpolate_f32(y0, z0, y1, z1, arena);
    Array<i32> x12 = interpolate_i32(y1, x1, y2, x2, arena);
    Array<f32> z12 = interpolate_f32(y1, z1, y2, z2, arena);

    x01 = span(x01, 0, x01.count() - 1);
    z01 = span(z01, 0, z01.count() - 1);
    Array<i32> x012 = concat(x01, x12, arena);
    Array<f32> z012 = concat(z01, z12, arena);

    Array<i32> x02 = interpolate_i32(y0, x0, y2, x2, arena);
    Array<f32> z02 = interpolate_f32(y0, z0, y2, z2, arena);

    Array<i32> x_left;
    Array<i32> x_right;
    Array<f32> z_left;
    Array<f32> z_right;
    {
        i32 m = (i32)((x012.count() - 1) / 2);
        if (x02[m] < x012[m]) {
            x_left = x02;
            x_right = x012;

            z_left = z02;
            z_right = z012;
        }
        else {
            x_right = x02;
            x_left = x012;

            z_right = z02;
            z_left = z012;
        }
    }

    {
        i32 m = (i32)((z012.count() - 1) / 2);
        if (z02[m] < z012[m]) {
        }
        else {
        }
    }

    for (i32 y = y0; y <= y2; y++) {
        i32 y_idx = y - y0;
        i32 x_l = x_left[y_idx];
        i32 x_r = x_right[y_idx];
        Array<f32> z_l_to_r = interpolate_f32(x_l, z_left[y_idx], x_r, z_right[y_idx], arena);
        for (i32 x = x_l; x <= x_r; x++) {
            set_pixel_with_z_buffer(x, y, z_l_to_r[x - x_l], packed_color, clip_rect, buffer);
        }
    }

    // Hmm, gotta figure out what to do about this
    // render_line_gambetta_internal(P0, P1, packed_color, clip_rect, buffer, arena);
    // render_line_gambetta_internal(P1, P2, packed_color, clip_rect, buffer, arena);
    // render_line_gambetta_internal(P2, P0, packed_color, clip_rect, buffer, arena);
}

auto inline tex_sample_bilinear_linear1(Bitmap* bitmap, TextureWrapMode wrap_mode, vec2 uv) -> vec4 {
    f32 tx = (uv.x * bitmap->width) - .5f;
    f32 ty = (uv.y * bitmap->height) - .5f;

    f32 fx = get_fraction_f32(tx);
    f32 fy = get_fraction_f32(ty);

    i32 x0 = floor_f32_to_i32(tx);
    i32 y0 = floor_f32_to_i32(ty);
    i32 x1 = x0 + 1;
    i32 y1 = y0 + 1;

    if (wrap_mode == TextureWrapMode__Repeat) {
        // TODO: This not quite working. I think I need to clamp uv to the "max uv".
        x0 = ((x0 % bitmap->width) + bitmap->width) % bitmap->width;
        x1 = ((x1 % bitmap->width) + bitmap->width) % bitmap->width;
        y0 = ((y0 % bitmap->height) + bitmap->height) % bitmap->height;
        y1 = ((y1 % bitmap->height) + bitmap->height) % bitmap->height;
    }
    else { // TextureWrapMode__Stretch: clamp to edge
        x0 = clamp(x0, 0, bitmap->width - 1);
        x1 = clamp(x1, 0, bitmap->width - 1);
        y0 = clamp(y0, 0, bitmap->height - 1);
        y1 = clamp(y1, 0, bitmap->height - 1);
    }

    vec4 t00 = unpack4x8_srgb255_to_linear1(*((u32*)((u8*)bitmap->data + (bitmap->pitch * y0)) + x0));
    vec4 t10 = unpack4x8_srgb255_to_linear1(*((u32*)((u8*)bitmap->data + (bitmap->pitch * y0)) + x1));
    vec4 t01 = unpack4x8_srgb255_to_linear1(*((u32*)((u8*)bitmap->data + (bitmap->pitch * y1)) + x0));
    vec4 t11 = unpack4x8_srgb255_to_linear1(*((u32*)((u8*)bitmap->data + (bitmap->pitch * y1)) + x1));

    vec4 result = lerp(      //
        lerp(t00, fx, t10),  //
        fy,                  //
        lerp(t01, fx, t11)); //
    return result;
}

// Trilinear since we sample across mip maps in one dimension, and across the texture in 2 dimensions (uv)
auto inline tex_sample_trilinear_linear1(Texture* texture, TextureWrapMode wrap_mode, vec2 uv, vec2 duv_dx, vec2 duv_dy) -> vec4 {

    Bitmap* bitmap0 = &texture->mip_levels[0];

    vec2 size = vec2((f32)bitmap0->width, (f32)bitmap0->height);
    f32 duv_dx_mag = mag(duv_dx * size);
    f32 duv_dy_mag = mag(duv_dy * size);

    f32 D = hm::max(duv_dx_mag, duv_dy_mag);
    D = hm::max(0.0000001f, D);
    f32 k = log2f(D);

    i32 max_mip_level = (i32)texture->mip_levels.count() - 1;
    i32 k0 = clamp(floor_f32_to_i32(k), 0, max_mip_level);
    i32 k1 = clamp(k0 + 1, 0, max_mip_level);

    f32 t = get_fraction_f32(k);

    Bitmap* b0 = &texture->mip_levels[k0];
    Bitmap* b1 = &texture->mip_levels[k1];
    vec4 c0 = tex_sample_bilinear_linear1(b0, wrap_mode, uv);
    vec4 c1 = tex_sample_bilinear_linear1(b1, wrap_mode, uv);

    return lerp(c0, t, c1);
}

auto inline triangle_area(vec3 P0, vec3 P1, vec3 P2) -> f32 {
    return ((P0.y - P2.y) * (P1.x - P2.x)) + ((P1.y - P2.y) * (P2.x - P0.x));
}

auto inline A_T_1(f32 px, f32 py, f32 x2, f32 y2, f32 x3, f32 y3) -> f32 {
    return ((py - y3) * (x2 - x3)) + ((y2 - y3) * (x3 - px));
}

auto inline A_T_2(f32 px, f32 py, f32 x1, f32 y1, f32 x3, f32 y3) -> f32 {
    return ((py - y1) * (x3 - x1)) + ((y3 - y1) * (x1 - px));
}

auto inline A_T_3(f32 px, f32 py, f32 x1, f32 y1, f32 x2, f32 y2) -> f32 {
    return ((py - y2) * (x1 - x2)) + ((y1 - y2) * (x2 - px));
}

auto inline rasterize_triangle_shadow(                             //
    vec3 P1, vec3 P2, vec3 P3,                                     //
    vec4 camera_pos_W,                                             //
    Rectangle2i clip_rect, FrameBuffer& buffer, MemoryArena* arena //
    ) -> void {
    i32 x_min = floor_f32_to_i32(hm::min(P1.x, P2.x, P3.x));
    i32 y_min = floor_f32_to_i32(hm::min(P1.y, P2.y, P3.y));
    i32 x_max = ceil_f32_to_i32(hm::max(P1.x, P2.x, P3.x));
    i32 y_max = ceil_f32_to_i32(hm::max(P1.y, P2.y, P3.y));

    x_min = hm::max(clip_rect.min_x, x_min);
    y_min = hm::max(clip_rect.min_y, y_min);
    x_max = hm::min(clip_rect.max_x, x_max);
    y_max = hm::min(clip_rect.max_y, y_max);

    const f32 x1 = P1.x;
    const f32 y1 = P1.y;
    const f32 z1 = P1.z;
    const f32 x2 = P2.x;
    const f32 y2 = P2.y;
    const f32 z2 = P2.z;
    const f32 x3 = P3.x;
    const f32 y3 = P3.y;
    const f32 z3 = P3.z;

    const f32 A = ((y1 - y3) * (x2 - x3)) + ((y2 - y3) * (x3 - x1));

    const f32 f12_x0y0 = ((y2 - y3) * x1) + ((x3 - x2) * y1) + (x2 * y3) - (x3 * y2);
    const f32 f20_x1y1 = ((y3 - y1) * x2) + ((x1 - x3) * y2) + (x3 * y1) - (x1 * y3);
    const f32 f01_x2y2 = ((y1 - y2) * x3) + ((x2 - x1) * y3) + (x1 * y2) - (x2 * y1);
    // Offscreen-point. Used to determine whether the triangel should draw its edge or not, Useful when shared with another triangle.
    const f32 f12_osp = ((y2 - y3) * -1.0f) + ((x3 - x2) * -1.0f) + (x2 * y3) - (x3 * y2);
    const f32 f20_osp = ((y3 - y1) * -1.0f) + ((x1 - x3) * -1.0f) + (x3 * y1) - (x1 * y3);
    const f32 f01_osp = ((y1 - y2) * -1.0f) + ((x2 - x1) * -1.0f) + (x1 * y2) - (x2 * y1);

    const f32 f12_check = f12_x0y0 * f12_osp;
    const f32 f20_check = f20_x1y1 * f20_osp;
    const f32 f01_check = f01_x2y2 * f01_osp;

    // The differentiate of A_T_0, A_T_2, A_T_3
    f32 db1_dx = (y3 - y2) / A;
    f32 db1_dy = (x2 - x3) / A;

    f32 db2_dx = (y1 - y3) / A;
    f32 db2_dy = (x3 - x1) / A;

    f32 db3_dx = (y2 - y1) / A;
    f32 db3_dy = (x1 - x2) / A;

    f32 px_min = (f32)x_min + 0.5f;
    f32 py_min = (f32)y_min + 0.5f;

    f32 b1_min = A_T_1(px_min, py_min, x2, y2, x3, y3) / A;
    f32 b2_min = A_T_2(px_min, py_min, x1, y1, x3, y3) / A;
    f32 b3_min = A_T_3(px_min, py_min, x1, y1, x2, y2) / A;

    for (i32 y = y_min; y < y_max; y++) {
        // Potentially we'll recompute b1, b2, b3 on every y to avoid floating point prectision drift
        f32 b1 = b1_min;
        f32 b2 = b2_min;
        f32 b3 = b3_min;
        for (i32 x = x_min; x < x_max; x++) {
            if (b1 >= 0 && b2 >= 0 && b3 >= 0) {
                if ((b1 > 0 || f12_check > 0) && //
                    (b2 > 0 || f20_check > 0) && //
                    (b3 > 0 || f01_check > 0)    //
                ) {
                    f32 inv_z = (b1)*z1 + (b2)*z2 + (b3)*z3;
                    f32 curr_inv_z = *buffer.shadow.get_pixel_f32(x, y);
                    // z > curr_z even though z grows forward. This is due to the 1/z which gives a smaller z-component the further away it is.
                    if (inv_z > curr_inv_z) {
                        buffer.shadow.set_f32(x, y, inv_z);
                    }
                }
            }

            b1 += db1_dx;
            b2 += db2_dx;
            b3 += db3_dx;
        }
        b1_min += db1_dy;
        b2_min += db2_dy;
        b3_min += db3_dy;
    }
}
auto inline rasterize_triangle(                                    //
    vec3 P1, vec3 P2, vec3 P3,                                     //
    vec4 color,                                                    //
    TriangleAttribute attr,                                        //
    Array<Light> lights, vec4 camera_pos_W,                        //
    mat4 view_to_clip,                                             //
    Rectangle2i clip_rect, FrameBuffer& buffer, MemoryArena* arena //
    ) -> void {

    // u32 packed_color = pack_color_8x4(color);

    i32 x_min = floor_f32_to_i32(hm::min(P1.x, P2.x, P3.x));
    i32 y_min = floor_f32_to_i32(hm::min(P1.y, P2.y, P3.y));
    i32 x_max = ceil_f32_to_i32(hm::max(P1.x, P2.x, P3.x));
    i32 y_max = ceil_f32_to_i32(hm::max(P1.y, P2.y, P3.y));

    x_min = hm::max(clip_rect.min_x, x_min);
    y_min = hm::max(clip_rect.min_y, y_min);
    x_max = hm::min(clip_rect.max_x, x_max);
    y_max = hm::min(clip_rect.max_y, y_max);

    const f32 x1 = P1.x;
    const f32 y1 = P1.y;
    const f32 z1 = P1.z;
    const f32 x2 = P2.x;
    const f32 y2 = P2.y;
    const f32 z2 = P2.z;
    const f32 x3 = P3.x;
    const f32 y3 = P3.y;
    const f32 z3 = P3.z;

    const f32 A = ((y1 - y3) * (x2 - x3)) + ((y2 - y3) * (x3 - x1));

    const f32 f12_x0y0 = ((y2 - y3) * x1) + ((x3 - x2) * y1) + (x2 * y3) - (x3 * y2);
    const f32 f20_x1y1 = ((y3 - y1) * x2) + ((x1 - x3) * y2) + (x3 * y1) - (x1 * y3);
    const f32 f01_x2y2 = ((y1 - y2) * x3) + ((x2 - x1) * y3) + (x1 * y2) - (x2 * y1);
    // Offscreen-point. Used to determine whether the triangel should draw its edge or not, Useful when shared with another triangle.
    const f32 f12_osp = ((y2 - y3) * -1.0f) + ((x3 - x2) * -1.0f) + (x2 * y3) - (x3 * y2);
    const f32 f20_osp = ((y3 - y1) * -1.0f) + ((x1 - x3) * -1.0f) + (x3 * y1) - (x1 * y3);
    const f32 f01_osp = ((y1 - y2) * -1.0f) + ((x2 - x1) * -1.0f) + (x1 * y2) - (x2 * y1);

    const f32 f12_check = f12_x0y0 * f12_osp;
    const f32 f20_check = f20_x1y1 * f20_osp;
    const f32 f01_check = f01_x2y2 * f01_osp;

    const vec2 uv1 = attr.uv[0] * z1;
    const vec2 uv2 = attr.uv[1] * z2;
    const vec2 uv3 = attr.uv[2] * z3;

    const vec3 P1_W = attr.P_world[0] * z1;
    const vec3 P2_W = attr.P_world[1] * z2;
    const vec3 P3_W = attr.P_world[2] * z3;

    // The differentiate of A_T_0, A_T_2, A_T_3
    f32 db1_dx = (y3 - y2) / A;
    f32 db1_dy = (x2 - x3) / A;

    f32 db2_dx = (y1 - y3) / A;
    f32 db2_dy = (x3 - x1) / A;

    f32 db3_dx = (y2 - y1) / A;
    f32 db3_dy = (x1 - x2) / A;

    f32 px_min = (f32)x_min + 0.5f;
    f32 py_min = (f32)y_min + 0.5f;

    f32 b1_min = A_T_1(px_min, py_min, x2, y2, x3, y3) / A;
    f32 b2_min = A_T_2(px_min, py_min, x1, y1, x3, y3) / A;
    f32 b3_min = A_T_3(px_min, py_min, x1, y1, x2, y2) / A;

    // uv(x) = f(x) / g(x) = ((b1 * uv1) + (b2 * uv2) + (b3 * uv3)) / ((b1*z1) + (b2*z2) + (b3*z3))
    // Using the quotient rule, we get:
    // uv'(x) = (f'(x)*g(x) - f(x)*g'(x)) / (g(x))^2
    vec2 df_dx = (db1_dx * uv1) + (db2_dx * uv2) + (db3_dx * uv3);
    vec2 df_dy = (db1_dy * uv1) + (db2_dy * uv2) + (db3_dy * uv3);
    f32 dg_dx = (db1_dx * z1) + (db2_dx * z2) + (db3_dx * z3);
    f32 dg_dy = (db1_dy * z1) + (db2_dy * z2) + (db3_dy * z3);

    for (i32 y = y_min; y < y_max; y++) {
        // Potentially we'll recompute b1, b2, b3 on every y to avoid floating point prectision drift
        f32 b1 = b1_min;
        f32 b2 = b2_min;
        f32 b3 = b3_min;
        for (i32 x = x_min; x < x_max; x++) {
            if (b1 >= 0 && b2 >= 0 && b3 >= 0) {
                if ((b1 > 0 || f12_check > 0) && //
                    (b2 > 0 || f20_check > 0) && //
                    (b3 > 0 || f01_check > 0)    //
                ) {
                    f32 one_over_w = (b1)*z1 + (b2)*z2 + (b3)*z3;

                    // woho, we have the point in word space now.
                    vec3 P_W = ((P1_W * b1) + (P2_W * b2) + (P3_W * b3)) / one_over_w;

                    { // if color
                        vec4 m_diff = color;
                        // if texture
                        if (attr.texture) {
                            vec2 f = ((b1 * uv1) + (b2 * uv2) + (b3 * uv3));
                            f32 g = (b1)*z1 + (b2)*z2 + (b3)*z3;

                            vec2 duv_dx = ((df_dx * g) - (f * dg_dx)) / (g * g);
                            vec2 duv_dy = ((df_dy * g) - (f * dg_dy)) / (g * g);

                            vec2 uv = f / g;

                            m_diff = tex_sample_trilinear_linear1(attr.texture, attr.texture_wrap_mode, uv, duv_dx, duv_dy);
                        }

                        m_diff.x = m_diff.x * attr.material.diffuse.x;
                        m_diff.y = m_diff.y * attr.material.diffuse.y;
                        m_diff.z = m_diff.z * attr.material.diffuse.z;

                        vec4 c_out = {};
                        { // if lights
                            for (auto& light : lights) {

                                mat4 W_to_shadow_view = lookAt(light.spot.P, light.spot.P + light.spot.L, vec3(0.0f, 1.0f, 0.0f));
                                vec4 P_W_V4 = vec4(P_W, 1.0f);
                                vec4 P_clip_shadow = P_W_V4 * W_to_shadow_view * view_to_clip;
                                f32 light_z = F32_MIN;
                                i32 width = buffer.shadow.width;
                                i32 height = buffer.shadow.height;
                                vec3 P = project_vertex(P_clip_shadow, width, height);
                                {
                                    if (P.x >= 0 && P.x < width && P.y >= 0 && P.y < height && P_clip_shadow.w > 0) {
                                        light_z = *buffer.shadow.get_pixel_f32((i32)P.x, (i32)P.y);
                                    }
                                }
                                if (0.005f < light_z - P.z) {
                                    continue;
                                }

                                vec4 s_diff = srgb_to_linear1(light.color);
                                vec4 s_spec = srgb_to_linear1(light.color);

                                vec3 N1_W = attr.N_world[0];
                                vec3 N2_W = attr.N_world[1];
                                vec3 N3_W = attr.N_world[2];
                                vec3 N_W = normalized(((N1_W * b1) + (N2_W * b2) + (N3_W * b3)) / one_over_w);
                                if (light.kind == LightKind__Point) {
                                    // candidate for extraction
                                    f32 I = 0.0f;
                                    {
                                        f32 d_min = light.d_min;
                                        f32 d_max = light.d_max;
                                        f32 d_min_sqr = d_min * d_min;
                                        vec3 to_light = light.point.P - P_W;
                                        f32 d_sqr = dot(to_light, to_light);
                                        d_sqr = hm::max(d_sqr, d_min_sqr);
                                        f32 d = len(light.point.P - P_W);
                                        if (d < d_min) {
                                            I = 1.0f;
                                        }
                                        else {
                                            I = d_min_sqr / d_sqr;
                                        }
                                        // else if (d < light.d_max) {
                                        //     I = (d_max - d) / (d_max - d_min);
                                        // }
                                    }

                                    vec3 l = normalized(light.point.P - P_W);
                                    vec4 c_spec = {};
                                    {
                                        f32 n_dot_l = dot(N_W, l);
                                        if (n_dot_l > 0.0f) {
                                            vec3 v = normalized(camera_pos_W.xyz() - P_W);
                                            vec3 r = normalized((2.0f * (dot(N_W, l)) * N_W) - l);
                                            f32 contribution = pow(hm::max(dot(v, r), 0.0f), attr.material.gls);
                                            vec4 m_spec = attr.material.specular;
                                            c_spec.x = s_spec.x * m_spec.x * contribution;
                                            c_spec.y = s_spec.y * m_spec.y * contribution;
                                            c_spec.z = s_spec.z * m_spec.z * contribution;
                                        }
                                    }
                                    vec4 c_diff = {};
                                    {
                                        f32 contribution = hm::max(dot(N_W, l), 0.0f);
                                        c_diff.x = s_diff.x * m_diff.x * contribution;
                                        c_diff.y = s_diff.y * m_diff.y * contribution;
                                        c_diff.z = s_diff.z * m_diff.z * contribution;
                                    }
                                    c_out = c_out + (I * (c_spec + c_diff));
                                }
                                else if (light.kind == LightKind__Spot) {
                                    vec3 L = light.spot.L;
                                    vec3 PL = normalized(P_W - light.spot.P);
                                    bool is_inside = light.spot.angle < dot(L, PL);
                                    if (is_inside) {
                                        f32 I = 0.0f;
                                        {
                                            f32 d_min = light.d_min;
                                            f32 d_max = light.d_max;
                                            f32 d_min_sqr = d_min * d_min;
                                            vec3 to_light = light.spot.P - P_W;
                                            f32 d_sqr = dot(to_light, to_light);
                                            d_sqr = hm::max(d_sqr, d_min_sqr);
                                            f32 d = len(light.spot.P - P_W);
                                            if (d < d_min) {
                                                I = 1.0f;
                                            }
                                            else {
                                                I = d_min_sqr / d_sqr;
                                            }
                                            // else if (d < light.d_max) {
                                            //     I = (d_max - d) / (d_max - d_min);
                                            // }
                                        }

                                        vec3 l = normalized(light.spot.P - P_W);
                                        vec4 c_spec = {};
                                        {
                                            f32 n_dot_l = dot(N_W, l);
                                            if (n_dot_l > 0.0f) {
                                                vec3 v = normalized(camera_pos_W.xyz() - P_W);
                                                vec3 r = normalized((2.0f * (dot(N_W, l)) * N_W) - l);
                                                f32 contribution = pow(hm::max(dot(v, r), 0.0f), attr.material.gls);
                                                vec4 m_spec = attr.material.specular;
                                                c_spec.x = s_spec.x * m_spec.x * contribution;
                                                c_spec.y = s_spec.y * m_spec.y * contribution;
                                                c_spec.z = s_spec.z * m_spec.z * contribution;
                                            }
                                        }
                                        vec4 c_diff = {};
                                        {
                                            f32 contribution = hm::max(dot(N_W, l), 0.0f);
                                            c_diff.x = s_diff.x * m_diff.x * contribution;
                                            c_diff.y = s_diff.y * m_diff.y * contribution;
                                            c_diff.z = s_diff.z * m_diff.z * contribution;
                                        }
                                        c_out = c_out + (I * (c_spec + c_diff));
                                    }
                                }
                            }

                            vec4 c_ambi = srgb_to_linear1(attr.material.ambient);
                            vec4 c_emis = srgb_to_linear1(attr.material.emission);
                            c_out = c_out + c_ambi + c_emis;
                            c_out.w = m_diff.w;
                        }

                        u32 packed_c_out = linear1_to_packed8x4_srgb255(c_out);
                        set_pixel_with_z_buffer(x, y, one_over_w, packed_c_out, clip_rect, buffer);
                    }
                }
            }

            b1 += db1_dx;
            b2 += db2_dx;
            b3 += db3_dx;
        }
        b1_min += db1_dy;
        b2_min += db2_dy;
        b3_min += db3_dy;
    }
}

auto inline rasterize_shaded_triangle_gambetta(vec3 P0, vec3 P1, vec3 P2, f32 h0, f32 h1, f32 h2, vec4 color,
    Rectangle2i clip_rect, Buffer2D& buffer, MemoryArena* arena) -> void {

    if (P1.y < P0.y) {
        vec3_swap(P0, P1);
        swap_f32(h0, h1);
    }
    if (P2.y < P0.y) {
        vec3_swap(P0, P2);
        swap_f32(h0, h2);
    }
    if (P2.y < P1.y) {
        vec3_swap(P1, P2);
        swap_f32(h1, h2);
    }

    vec4 color_l1 = srgb_to_linear1(color);

    i32 x0 = round_f32_to_i32(P0.x);
    i32 y0 = round_f32_to_i32(P0.y);
    i32 x1 = round_f32_to_i32(P1.x);
    i32 y1 = round_f32_to_i32(P1.y);
    i32 x2 = round_f32_to_i32(P2.x);
    i32 y2 = round_f32_to_i32(P2.y);

    Array<i32> x01 = interpolate_i32(y0, x0, y1, x1, arena);
    Array<f32> h01 = interpolate_f32(y0, h0, y1, h1, arena);

    Array<i32> x12 = interpolate_i32(y1, x1, y2, x2, arena);
    Array<f32> h12 = interpolate_f32(y1, h1, y2, h2, arena);

    x01 = span(x01, 0, x01.count() - 1);
    h01 = span(h01, 0, h01.count() - 1);
    Array<i32> x012 = concat(x01, x12, arena);
    Array<f32> h012 = concat(h01, h12, arena);

    Array<i32> x02 = interpolate_i32(y0, x0, y2, x2, arena);
    Array<f32> h02 = interpolate_f32(y0, h0, y2, h2, arena);

    i32 m = (i32)x012.count() / 2;
    Array<i32> x_left;
    Array<i32> x_right;

    Array<f32> h_left;
    Array<f32> h_right;
    if (x02[m] <= x012[m]) {
        x_left = x02;
        h_left = h02;

        x_right = x012;
        h_right = h012;
    }
    else {
        x_right = x02;
        h_right = h02;

        x_left = x012;
        h_left = h012;
    }

    for (i32 y = y0; y < y2; y++) {
        const i32 y_idx = y - y0;
        const i32 x_l = x_left[y_idx];
        const i32 x_r = x_right[y_idx];

        Array<f32> h_l_to_r = interpolate_f32(x_l, h_left[y_idx], x_r, h_right[y_idx], arena);
        for (i32 x = x_l; x < x_r; x++) {
            vec4 h_corrected_color = h_l_to_r[x - x_l] * color_l1;
            set_pixel(x, y, linear1_to_packed8x4_srgb255(h_corrected_color), clip_rect, buffer);
        }
    }

    // render_line_gambetta_intensity_internal(P0, P1, h0, h1, color_l1, clip_rect, buffer, arena);
    // render_line_gambetta_intensity_internal(P1, P2, h1, h2, color_l1, clip_rect, buffer, arena);
    // render_line_gambetta_intensity_internal(P2, P0, h2, h0, color_l1, clip_rect, buffer, arena);
}

enum PlaneIdx : i8 {
    PlaneIdx_X = 0,
    PlaneIdx_Y = 1,
    PlaneIdx_Z = 2,
    PlaneIdx_Count = 3,
};

enum PlaneDirection : i8 {
    PlaneDirection_Forward = 1,
    PlaneDirection_Backwards = -1,
};

auto inline clip_triangle_against_plane(                                //
    List<vec4>& vertices,                                               //
    Array<ivec3> in_indices, List<ivec3>& out_indices,                  //
    Array<TriangleAttribute> attrs, List<TriangleAttribute>& out_attrs, //
    PlaneIdx plane_index, PlaneDirection plane_direction                //
) {
    Assert(plane_index >= 0 && plane_index < PlaneIdx_Count);
    Assert(plane_direction == 1 || plane_direction == -1);

    f32 dir = (f32)plane_direction;
    for (Size t_idx = 0; t_idx < in_indices.count(); t_idx++) {
        ivec3 triangle_indices = in_indices[t_idx];
        TriangleAttribute attr = attrs[t_idx];
        vec4 v0 = vertices[triangle_indices.x];
        vec4 v1 = vertices[triangle_indices.y];
        vec4 v2 = vertices[triangle_indices.z];

        const i32 Edge_Count = 3;
        f32 ds[Edge_Count] = {
            v0.v[plane_index] + (dir * v0.w),
            v1.v[plane_index] + (dir * v1.w),
            v2.v[plane_index] + (dir * v2.w),
        };
        vec4 v[Edge_Count] = { v0, v1, v2 };

        i32 out_count = 0;
        i32 in_count = 0;
        i32 out_idx[Edge_Count] = { -1, -1, -1 };
        i32 in_idx[Edge_Count] = { -1, -1, -1 };
        for (auto i = 0; i < 3; i++) {
            if ((dir * ds[i]) < 0) {
                out_idx[out_count++] = i;
            }
            else {
                in_idx[in_count++] = i;
            }
        }

        // Nothing out, simply output the triangle and its attributes
        if (out_count == 0) {
            out_indices.push(triangle_indices);
            out_attrs.push(attr);
        }
        // One vertice is out, so we have to create two new triangles
        else if (out_count == 1) {
            i32 a_idx = out_idx[0];
            i32 b_idx = (a_idx + 1) % Edge_Count;
            i32 c_idx = (a_idx + 2) % Edge_Count;
            vec4 a = v[a_idx];
            vec4 b = v[b_idx];
            vec4 c = v[c_idx];

            vec2 a_uv = attr.uv[a_idx];
            vec2 b_uv = attr.uv[b_idx];
            vec2 c_uv = attr.uv[c_idx];

            vec3 a_P = attr.P_world[a_idx];
            vec3 b_P = attr.P_world[b_idx];
            vec3 c_P = attr.P_world[c_idx];

            vec3 a_N = attr.N_world[a_idx];
            vec3 b_N = attr.N_world[b_idx];
            vec3 c_N = attr.N_world[c_idx];

            // ab
            vec4 ab = {};
            vec2 ab_uv = {};
            vec3 ab_P = {};
            vec3 ab_N = {};
            {
                f32 d_a = ds[a_idx];
                f32 d_b = ds[b_idx];
                f32 t = -(d_a) / (d_b - d_a);
                ab = lerp(a, t, b);
                ab_uv = lerp(a_uv, t, b_uv);
                ab_P = lerp(a_P, t, b_P);
                ab_N = lerp(a_N, t, b_N);
            }

            vec4 ac = {};
            vec2 ac_uv = {};
            vec3 ac_P = {};
            vec3 ac_N = {};
            {
                f32 d_a = ds[a_idx];
                f32 d_c = ds[c_idx];
                f32 t = -(d_a) / (d_c - d_a);
                ac = lerp(a, t, c);
                ac_uv = lerp(a_uv, t, c_uv);
                ac_P = lerp(a_P, t, c_P);
                ac_N = lerp(a_N, t, c_N);
            }

            i32 start_idx = vertices.count();
            vertices.push(ab);
            vertices.push(b);
            vertices.push(c);
            vertices.push(ac);

            ivec3 ab_b_c_indices = {
                start_idx,     //
                start_idx + 1, //
                start_idx + 2  //
            };
            ivec3 ac_ab_c_indices = {
                start_idx + 3, //
                start_idx + 0, //
                start_idx + 2  //
            };
            // ab -> b -> c;
            out_indices.push(ab_b_c_indices);
            // // ac -> ab -> c;
            out_indices.push(ac_ab_c_indices);

            TriangleAttribute ab_b_c_attr = attr;
            ab_b_c_attr.uv = {
                ab_uv, //
                b_uv,  //
                c_uv   //
            };
            ab_b_c_attr.P_world = {
                ab_P,
                b_P,
                c_P,
            };
            ab_b_c_attr.N_world = {
                ab_N, //
                b_N,  //
                c_N   //
            };
            out_attrs.push(ab_b_c_attr);
            TriangleAttribute ac_ab_c_attr = attr;
            ac_ab_c_attr.uv = {
                ac_uv, //
                ab_uv, //
                c_uv   //
            };
            ac_ab_c_attr.P_world = {
                ac_P, //
                ab_P, //
                c_P   //
            };
            ac_ab_c_attr.N_world = {
                ac_N, //
                ab_N, //
                c_N   //
            };
            out_attrs.push(ac_ab_c_attr);
        }
        // Two vertices is out, so we have to create a single triangle
        else if (out_count == 2) {
            i32 a_idx = in_idx[0];
            i32 b_idx = (a_idx + 1) % Edge_Count;
            i32 c_idx = (a_idx + 2) % Edge_Count;

            vec4 a = v[a_idx];
            vec4 b = v[b_idx];
            vec4 c = v[c_idx];

            vec2 a_uv = attr.uv[a_idx];
            vec2 b_uv = attr.uv[b_idx];
            vec2 c_uv = attr.uv[c_idx];

            vec3 a_P = attr.P_world[a_idx];
            vec3 b_P = attr.P_world[b_idx];
            vec3 c_P = attr.P_world[c_idx];

            vec3 a_N = attr.N_world[a_idx];
            vec3 b_N = attr.N_world[b_idx];
            vec3 c_N = attr.N_world[c_idx];

            vec4 ab;
            vec2 ab_uv;
            vec3 ab_P;
            vec3 ab_N;
            // b'
            {
                f32 d_a = ds[a_idx];
                f32 d_b = ds[b_idx];
                f32 t = -(d_a) / (d_b - d_a);
                ab = lerp(a, t, b);
                ab_uv = lerp(a_uv, t, b_uv);
                ab_P = lerp(a_P, t, b_P);
                ab_N = lerp(a_N, t, b_N);
            }
            vec4 ac;
            vec2 ac_uv;
            vec3 ac_P;
            vec3 ac_N;
            {
                f32 d_a = ds[a_idx];
                f32 d_c = ds[c_idx];
                f32 t = -(d_a) / (d_c - d_a);
                ac = lerp(a, t, c);
                ac_uv = lerp(a_uv, t, c_uv);
                ac_P = lerp(a_P, t, c_P);
                ac_N = lerp(a_N, t, c_N);
            }

            i32 start_idx = vertices.count();
            vertices.push(a);
            vertices.push(ab);
            vertices.push(ac);

            ivec3 a_bNew_cNew_indices = {
                start_idx,     //
                start_idx + 1, //
                start_idx + 2  //
            };
            out_indices.push(a_bNew_cNew_indices);
            TriangleAttribute new_attr = attr;
            new_attr.uv = {
                a_uv,  //
                ab_uv, //
                ac_uv  //
            };
            new_attr.P_world = {
                a_P,  //
                ab_P, //
                ac_P  //
            };
            new_attr.N_world = {
                a_N,  //
                ab_N, //
                ac_N  //
            };
            out_attrs.push(new_attr);
        }
        else if (out_count == 3) {
        }
    }
}

auto inline clip_triangles_against_z_planes(                               //
    List<vec4>& vertices,                                                  //
    Array<ivec3> indices, List<ivec3>& clipped_indices,                    //
    Array<TriangleAttribute> attrs, List<TriangleAttribute>& clipped_attrs //
) {
    Temp temp = scratch_begin();
    auto temp_indices = List<ivec3>::create(clipped_indices.max_count(), temp.arena);
    auto temp_attrs = List<TriangleAttribute>::create(clipped_attrs.max_count(), temp.arena);

    clip_triangle_against_plane(           //
        vertices,                          //
        indices, temp_indices,             //
        attrs, temp_attrs,                 //
        PlaneIdx_Z, PlaneDirection_Forward //
    );
    clipped_indices.clear();
    clip_triangle_against_plane(                  //
        vertices,                                 //
        temp_indices.to_array(), clipped_indices, //
        temp_attrs.to_array(), clipped_attrs,     //
        PlaneIdx_Z, PlaneDirection_Backwards      //
    );

    scratch_end(temp);
}

const Size MAX_VERTEX_COUNT = 5 * 2048;
const Size MAX_TRIANGLE_COUNT = 5 * 1024;

static auto get_texture(TextureId id, Array<Texture> textures) -> Texture* {
    Texture* result = &textures[id.v];
    if (result->mip_levels.count() > 0) {
        return result;
    }
    return &textures[0];
}

auto inline render_mesh_gambetta( //
    TriMesh* mesh,
    Array<MeshInstance> instances, //
    Array<Texture> textures, Array<Light> lights,
    const mat4& world_to_view,                 //
    const mat4& view_to_clip,                  //
    const vec4& camera_position,               //
    bool is_wireframe,                         //
    Rectangle2i clip_rect, FrameBuffer& buffer //
    ) -> void {
    Temp temp = scratch_begin();
    for (const auto& instance : instances) {
        mat4 M_to_W = instance.transform.to_mat4();
        mat4 W_to_M = inverse(M_to_W);
        vec4 cam_pos_M = camera_position * W_to_M;

        // Backface culling
        auto not_culled_triangles = List<ivec3>::create(mesh->triangles.count(), temp.arena);
        auto attrs = List<TriangleAttribute>::create(mesh->triangles.count(), temp.arena);
        for (u32 i = 0; i < mesh->triangles.count(); i++) {
            const ivec3 triangle = mesh->triangles[i];
            const ivec3 ni = mesh->normal_indices[i];
            const i32 sampe_vertex_idx = triangle.x;
            const vec4 sample_vertex = mesh->vertices[sampe_vertex_idx];
            const vec3 cam_direction_M = (sample_vertex - cam_pos_M).xyz();

            vec3 N1 = mesh->normals[ni.x];
            vec3 N2 = mesh->normals[ni.y];
            vec3 N3 = mesh->normals[ni.z];

            vec4 P0 = mesh->vertices[triangle.x];
            vec4 P1 = mesh->vertices[triangle.y];
            vec4 P2 = mesh->vertices[triangle.z];
            vec3 triangle_normal = face_normal(P0, P1, P2);

            if (dot(cam_direction_M, triangle_normal) < 0) {
                not_culled_triangles.push(mesh->triangles[i]);
                TriangleAttribute attr = {};

                if (instance.texture_id.v > 0) {
                    attr.texture = get_texture(instance.texture_id, textures);
                    attr.texture_wrap_mode = instance.texture_wrap_mode;
                    attr.uv[0] = mesh->uv[mesh->uv_indices[i].x];
                    attr.uv[1] = mesh->uv[mesh->uv_indices[i].y];
                    attr.uv[2] = mesh->uv[mesh->uv_indices[i].z];
                }
                attr.material = instance.material;

                attr.N_world[0] = normalized((vec4(N1, 0.0f) * M_to_W).xyz());
                attr.N_world[1] = normalized((vec4(N2, 0.0f) * M_to_W).xyz());
                attr.N_world[2] = normalized((vec4(N3, 0.0f) * M_to_W).xyz());

                attr.P_world[0] = (P0 * M_to_W).xyz();
                attr.P_world[1] = (P1 * M_to_W).xyz();
                attr.P_world[2] = (P2 * M_to_W).xyz();

                attrs.push(attr);
            }
        }

        // Transform to clip space
        auto clip_space_vertices = List<vec4>::create(MAX_VERTEX_COUNT, temp.arena);
        mat4 M_to_V = M_to_W * world_to_view;
        mat4 M_to_Clip = M_to_V * view_to_clip;
        for (u32 i = 0; i < mesh->vertices.count(); i++) {
            clip_space_vertices.push(mesh->vertices[i] * M_to_Clip);
        }

        // Clip triangles
        auto clipped_triangles = List<ivec3>::create(MAX_TRIANGLE_COUNT, temp.arena);
        auto clipped_attrs = List<TriangleAttribute>::create(MAX_TRIANGLE_COUNT, temp.arena);
        clip_triangles_against_z_planes(                        //
            clip_space_vertices,                                //
            not_culled_triangles.to_array(), clipped_triangles, //
            attrs.to_array(), clipped_attrs                     //
        );

        // Projection
        auto projected_vertices = Array<vec3>::create(clip_space_vertices.count(), temp.arena);
        for (i32 i = 0; i < clip_space_vertices.count(); i++) {
            projected_vertices[i] = project_vertex(clip_space_vertices[i], buffer.color.width, buffer.color.height);
        }

        // Rasterize
        for (i32 i = 0; i < clipped_triangles.count(); i++) {
            ivec3 index = clipped_triangles[i];
            vec3 a = projected_vertices[index.x];
            vec3 b = projected_vertices[index.y];
            vec3 c = projected_vertices[index.z];
            // printf("Index %d, Count %lld\n", index.x, intensities.count());
            vec4 color = instance.colors[i % instance.colors.count()];
            // vec4 color = instance.colors[0];
            //  vec4 color = instance.colors[i % instance.colors.count()];
            if (is_wireframe) {
                rasterize_triangle_writeframe_gambetta( //
                    a, b, c, color, clip_rect, buffer, temp.arena);
            }
            else {
                rasterize_triangle(               //
                    a, b, c,                      //
                    color,                        //
                    clipped_attrs[i],             //
                    lights, camera_position,      //
                    view_to_clip,                 //
                    clip_rect, buffer, temp.arena //
                );
            }
        }
        scratch_end(temp);
    }
}

auto inline render_mesh_shadow( //
    TriMesh* mesh,
    Array<MeshInstance> instances,             //
    const mat4& world_to_view,                 //
    const mat4& view_to_clip,                  //
    const vec4& camera_position,               //
    Rectangle2i clip_rect, FrameBuffer& buffer //
    ) -> void {
    Temp temp = scratch_begin();
    for (const auto& instance : instances) {
        mat4 M_to_W = instance.transform.to_mat4();
        mat4 W_to_M = inverse(M_to_W);
        vec4 cam_pos_M = camera_position * W_to_M;

        // Backface culling
        auto not_culled_triangles = List<ivec3>::create(mesh->triangles.count(), temp.arena);
        auto attrs = List<TriangleAttribute>::create(mesh->triangles.count(), temp.arena);
        for (u32 i = 0; i < mesh->triangles.count(); i++) {
            const ivec3 triangle = mesh->triangles[i];

            vec4 P0 = mesh->vertices[triangle.x];
            vec4 P1 = mesh->vertices[triangle.y];
            vec4 P2 = mesh->vertices[triangle.z];

            vec4 V1 = (P1 - P0) * 0.5f;
            vec4 V2 = (P2 - P0) * 0.5f;
            vec4 center = P0 + V1 + V2;
            const vec3 cam_direction_M = (center - cam_pos_M).xyz();

            vec3 triangle_normal = face_normal(P0, P1, P2);

            if (dot(cam_direction_M, triangle_normal) < 0) {
                not_culled_triangles.push(mesh->triangles[i]);
                TriangleAttribute attr = {};
                attrs.push(attr);
            }
        }

        // Transform to clip space
        auto clip_space_vertices = List<vec4>::create(MAX_VERTEX_COUNT, temp.arena);
        mat4 M_to_V = M_to_W * world_to_view;
        mat4 M_to_Clip = M_to_V * view_to_clip;
        for (u32 i = 0; i < mesh->vertices.count(); i++) {
            clip_space_vertices.push(mesh->vertices[i] * M_to_Clip);
        }

        // Clip triangles
        auto clipped_triangles = List<ivec3>::create(MAX_TRIANGLE_COUNT, temp.arena);
        auto clipped_attrs = List<TriangleAttribute>::create(MAX_TRIANGLE_COUNT, temp.arena);
        clip_triangles_against_z_planes(                        //
            clip_space_vertices,                                //
            not_culled_triangles.to_array(), clipped_triangles, //
            attrs.to_array(), clipped_attrs                     //
        );

        // Projection
        auto projected_vertices = Array<vec3>::create(clip_space_vertices.count(), temp.arena);
        for (i32 i = 0; i < clip_space_vertices.count(); i++) {
            projected_vertices[i] = project_vertex(clip_space_vertices[i], buffer.color.width, buffer.color.height);
        }

        // Rasterize
        for (i32 i = 0; i < clipped_triangles.count(); i++) {
            ivec3 index = clipped_triangles[i];
            vec3 a = projected_vertices[index.x];
            vec3 b = projected_vertices[index.y];
            vec3 c = projected_vertices[index.z];
            rasterize_triangle_shadow(        //
                a, b, c,                      //
                camera_position,              //
                clip_rect, buffer, temp.arena //
            );
        }
        scratch_end(temp);
    }
}

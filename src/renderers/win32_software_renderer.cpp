#include <cstdio>
#include <immintrin.h>
#include <platform/platform.hpp>

#include <math/mat2.hpp>
#include <math/mat3.hpp>
#include <math/math.hpp>
#include <math/simd.hpp>
#include <math/util.hpp>

#include <core/logger.hpp>
#include <core/memory.hpp>
#include <core/memory_arena.hpp>
#include <core/sort.hpp>
#include <engine/structs/swap_back_list.hpp>
// TODO: Move to core
#include <engine/hm_assert.hpp>
#include <engine/profiling.hpp>

#include <renderers/cpu_render_algorithms.hpp>
#include <renderers/renderer.hpp>
#include <renderers/win32_renderer.hpp>

#include "../core/lib.cpp"
#include "../math/unit.cpp"
#include "core/base_thread_context.hpp"
#include "core/lib.hpp"
#include "math/vec3.hpp"
#include "platform/types.hpp"
#include "renderer.cpp"

struct WindowDimension {
    i32 width;
    i32 height;
};

struct Win32RenderInfo {
    BITMAPINFO Info;
    Buffer2D offscreen_buffer;
};

// TODO: This should probably go to an arena
struct SWRendererState {
    Win32RenderInfo platform_render_info;
    StackList<FrameBuffer, 5> frame_buffers;
    MemoryArena permanent;
    MemoryArena transient;

    StackArray<Texture, MaxTextureId> textures;
};

static SWRendererState state = {};

DebugTable* global_debug_table = nullptr;

static WindowDimension get_window_dimension(HWND window) {
    WindowDimension result;
    RECT clientRect;
    GetClientRect(window, &clientRect);
    result.width = clientRect.right - clientRect.left;
    result.height = clientRect.bottom - clientRect.top;
    return result;
}

internal void resize_buffer_2D(Buffer2D* buffer, i32 width, i32 height, i32 bytes_per_pixel) {
    // TODO: Bulletproof this
    // Maybe don't free first, free after, then free first if that fails. I.e. if VirtualAlloc fails.
    if (buffer->memory) {
        VirtualFree(buffer->memory, 0, MEM_RELEASE);
    }
    buffer->width = width;
    buffer->height = height;
    buffer->bytes_per_pixel = bytes_per_pixel;
    buffer->memory_size = buffer->bytes_per_pixel * (buffer->width * buffer->height);
    buffer->memory = VirtualAlloc(0, buffer->memory_size, MEM_COMMIT, PAGE_READWRITE);
    buffer->pitch = buffer->width * buffer->bytes_per_pixel;
    // Should always be 64KB aligned from virtual alloc
    Assert(is_aligned(buffer->memory, KiloBytes(64)));
}
static void resize_dib_section(Win32RenderInfo* info, int width, int height) {
    resize_buffer_2D(&info->offscreen_buffer, width, height, BYTES_PER_PIXEL);
    info->Info.bmiHeader.biSize = sizeof(info->Info.bmiHeader);
    info->Info.bmiHeader.biWidth = info->offscreen_buffer.width;
    info->Info.bmiHeader.biHeight = info->offscreen_buffer.height;
    info->Info.bmiHeader.biPlanes = 1;
    info->Info.bmiHeader.biBitCount = BYTES_PER_PIXEL * 8;
    info->Info.bmiHeader.biCompression = BI_RGB;
}

auto square(f32 v) -> f32 {
    return v * v;
}

auto square_root(f32 v) -> f32 {
    return sqrtf(v);
}

inline auto srgb_to_linear1_2(vec4 color) -> color_v8 {
    color_v8 result = {};

    f32 r = srgb_to_linear1_lookup(color.r);
    f32 g = srgb_to_linear1_lookup(color.g);
    f32 b = srgb_to_linear1_lookup(color.b);
    f32 a = color.a;

    result.r = _mm256_set1_ps(r);
    result.g = _mm256_set1_ps(g);
    result.b = _mm256_set1_ps(b);
    result.a = _mm256_set1_ps(a);
    return result;
}

static void draw_rectangle(Rectangle2f rect, vec4 color, f32 border_thickness, vec4 border_color, Tile* tile, Buffer2D* buffer) {
    if (color.a <= 0.0f) {
        return;
    }
    vec4 color_l1 = srgb_to_linear1(color);
    u32 color_packed = pack_color_8x4(color);

    i32 min_x = round_f32_to_i32(rect.min_x);
    i32 max_x = round_f32_to_i32(rect.max_x);
    i32 min_y = round_f32_to_i32(rect.min_y);
    i32 max_y = round_f32_to_i32(rect.max_y);

    i32 border_min_x = min_x;
    i32 border_max_x = max_x;
    i32 border_min_y = min_y;
    i32 border_max_y = max_y;

    min_x += round_f32_to_i32(border_thickness);
    max_x -= round_f32_to_i32(border_thickness);
    min_y += round_f32_to_i32(border_thickness);
    max_y -= round_f32_to_i32(border_thickness);

    min_x = hm::max(tile->rect.min_x, min_x);
    max_x = hm::min(tile->rect.max_x, max_x);
    min_y = hm::max(tile->rect.min_y, min_y);
    max_y = hm::min(tile->rect.max_y, max_y);

    border_min_x = hm::max(tile->rect.min_x, border_min_x);
    border_max_x = hm::min(tile->rect.max_x, border_max_x);
    border_min_y = hm::max(tile->rect.min_y, border_min_y);
    border_max_y = hm::min(tile->rect.max_y, border_max_y);

    i32 left_border_count = hm::max(min_x - border_min_x, 0);
    i32 x_count = hm::max(max_x - min_x, 0);
    i32 right_border_count = hm::max(border_max_x - max_x, 0);

    if (border_min_y < border_max_y && border_min_x < border_max_x) {
        tile->is_dirty = true;
    }
    else {
        return;
    }

    if (color.a < 1.0f) {
        for (i32 y = min_y; y < max_y; y++) {
            for (i32 x = min_x; x < max_x; x++) {
                u32* dest = (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (x * buffer->bytes_per_pixel));

                vec4 dest_l1 = unpack4x8_srgb255_to_linear1(*dest);

                // Cout = Cf * Af + Cb * (1 - Af)
                vec4 blended_l1 = color_l1;
                blended_l1 = color_l1 * color_l1.a + (dest_l1 * (1.0f - color_l1.a));
                *dest = linear1_to_packed8x4_srgb255(blended_l1);
            }
        }
    }
    else {
        if (border_thickness > 0) {
            u32 border_color_packed = pack_color_8x4(border_color);
            for (i32 y = border_min_y; y < min_y; y++) {
                u32* dest = (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (border_min_x * buffer->bytes_per_pixel));
                set_memory_u32(dest, border_color_packed, border_max_x - border_min_x);
            }
            for (i32 y = min_y; y < max_y; y++) {
                u32* dest = (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (border_min_x * buffer->bytes_per_pixel));
                {
                    Assert(border_min_x <= min_x);
                    set_memory_u32(dest, border_color_packed, left_border_count);
                    dest += left_border_count;
                }
                {
                    set_memory_u32(dest, color_packed, x_count);
                    dest += x_count;
                }
                {
                    Assert(max_x <= border_max_x);
                    set_memory_u32(dest, border_color_packed, right_border_count);
                }
            }
            for (i32 y = max_y; y < border_max_y; y++) {
                u32* dest = (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (border_min_x * buffer->bytes_per_pixel));
                set_memory_u32(dest, border_color_packed, border_max_x - border_min_x);
            }
        }
        else {

            for (i32 y = min_y; y < max_y; y++) {
                u32* dest = (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (min_x * buffer->bytes_per_pixel));
                set_memory_u32(dest, color_packed, x_count);
            }
        }
    }
}

static void clear_check_pattern(FrameBuffer& buffer, Tile* tile, vec4 color1, vec4 color2) {
    tile->is_dirty = true;
    u32 packed_color1 = pack_color_8x4(color1);
    u32 packed_color2 = pack_color_8x4(color2);

    u32 min_x = hm::max(tile->rect.min_x, 0);
    u32 max_x = hm::min(tile->rect.max_x, buffer.width);
    u32 min_y = hm::max(tile->rect.min_y, 0);
    u32 max_y = hm::min(tile->rect.max_y, buffer.height);

    for (u32 y = min_y; y < max_y; y++) {
        for (u32 x = min_x; x < max_x; x++) {
            u32 color = (y + x) % 2 == 0 ? packed_color1 : packed_color2;
            buffer.color.set(x, y, color);
        }
        void* dest = (void*)buffer.z.get_pixel(min_x, y);
        clear_memory(dest, buffer.z.bytes_per_pixel * (max_x - min_x));

        dest = (void*)buffer.shadow.get_pixel(min_x, y);
        clear_memory(dest, buffer.shadow.bytes_per_pixel * (max_x - min_x));
    }
}

static auto get_texture(TextureId id) -> Texture* {
    Texture* result = &state.textures[id.v];
    if (result->mip_levels.count() > 0) {
        return result;
    }
    return &state.textures[0];
}

static auto clear(vec4 color, Tile* tile, FrameBuffer* buffer) {
    if (tile->is_initialized == false) {
        tile->is_dirty = true;
        tile->is_initialized = true;
    }
    else if (tile->is_dirty == false) {
        return;
    }
    u32 color_packed = pack_color_8x4(color);

    for (i32 y = tile->rect.min_y; y < tile->rect.max_y; y++) {
        u32* dest = buffer->color.get_pixel(tile->rect.min_x, y);
        set_memory_u32(dest, color_packed, tile->rect.max_x - tile->rect.min_x);
    }

    tile->is_dirty = false;
}

auto color_channel_f32_to_u8(f32 channel) {
    u8 result = 0;
    if (channel < 0) {
        result = 0;
    }
    else if (channel > 255.0f) {
        result = 255;
    }
    else {
        result = (u8)(channel + 0.5f);
    }
    return result;
}

static auto draw_bitmap(Quadrilateral quad,     //
    vec2 offset, vec2 scale, f32 rotation,      //
    vec4 color,                                 //
    i32 texture_id, ivec2 uv_min, ivec2 uv_max, //
    f32 border_thickness, vec4 border_color,    //
    Tile* tile, Buffer2D* buffer                //
) {
    f32 model_width = (quad.br.x - quad.bl.x);
    f32 model_height = (quad.tr.y - quad.br.y);

    f32 screen_space_width = (quad.br.x - quad.bl.x) * scale.x;
    f32 screen_space_height = (quad.tr.y - quad.br.y) * scale.y;

    vec2 translation = offset;

    mat2 rot_mat = mat2_rotate(rotation);
    mat2 scale_mat = mat2_scale(scale);

    // model to camera
    mat2 M_m_to_c = rot_mat * scale_mat;
    mat2 M_c_to_m = inverse(M_m_to_c);

    vec2 bl_c = quad.bl * M_m_to_c;
    vec2 tl_c = quad.tl * M_m_to_c;
    vec2 tr_c = quad.tr * M_m_to_c;
    vec2 br_c = quad.br * M_m_to_c;

    bl_c = bl_c + translation;
    tl_c = tl_c + translation;
    tr_c = tr_c + translation;
    br_c = br_c + translation;

    vec2 bl_border_c, tl_border_c, tr_border_c, br_border_c;
    {
        bl_border_c = quad.bl * scale_mat;
        tl_border_c = quad.tl * scale_mat;
        tr_border_c = quad.tr * scale_mat;
        br_border_c = quad.br * scale_mat;

        bl_border_c = bl_border_c + vec2(border_thickness, border_thickness);
        tl_border_c = tl_border_c + vec2(border_thickness, -border_thickness);
        tr_border_c = tr_border_c + vec2(-border_thickness, -border_thickness);
        br_border_c = br_border_c + vec2(-border_thickness, border_thickness);

        bl_border_c = bl_border_c * rot_mat;
        tl_border_c = tl_border_c * rot_mat;
        tr_border_c = tr_border_c * rot_mat;
        br_border_c = br_border_c * rot_mat;

        bl_border_c = bl_border_c + translation;
        tl_border_c = tl_border_c + translation;
        tr_border_c = tr_border_c + translation;
        br_border_c = br_border_c + translation;
    }

    i32 min_x = round_f32_to_i32(hm::min(bl_c.x, tl_c.x, tr_c.x, br_c.x));
    i32 max_x = round_f32_to_i32(hm::max(bl_c.x, tl_c.x, tr_c.x, br_c.x));
    i32 min_y = round_f32_to_i32(hm::min(bl_c.y, tl_c.y, tr_c.y, br_c.y));
    i32 max_y = round_f32_to_i32(hm::max(bl_c.y, tl_c.y, tr_c.y, br_c.y));

    min_x = hm::max(min_x, tile->rect.min_x);
    max_x = hm::min(max_x, tile->rect.max_x);
    min_y = hm::max(min_y, tile->rect.min_y);
    max_y = hm::min(max_y, tile->rect.max_y);

    // min_x = hm::max(min_x, 0);
    // max_x = hm::min(max_x, state.frame_buffer.width);
    // min_y = hm::max(min_y, 0);
    // max_y = hm::min(max_y, state.frame_buffer.height);

    vec2 edge1 = tl_c - bl_c;
    vec2 edge2 = tr_c - tl_c;
    vec2 edge3 = br_c - tr_c;
    vec2 edge4 = bl_c - br_c;

    vec2 edge1_border = tl_border_c - bl_border_c;
    vec2 edge2_border = tr_border_c - tl_border_c;
    vec2 edge3_border = br_border_c - tr_border_c;
    vec2 edge4_border = bl_border_c - br_border_c;

    Bitmap* texture = &state.textures[texture_id].mip_levels[0];
    i32 u_min = uv_min.x;
    i32 u_max = uv_max.x;
    i32 v_min = uv_min.y;
    i32 v_max = uv_max.y;

    if (u_max == 0 || v_max == 0) {
        u_max = texture->width;
        v_max = texture->height;
    }

    f32 tex_range_u = (f32)(u_max - u_min);
    f32 tex_range_v = (f32)(v_max - v_min);

    f32 scaled_du = (scale.x * (f32)tex_range_u) / (screen_space_width);
    f32 scaled_dv = (scale.y * (f32)tex_range_v) / (screen_space_height);

    vec2 ds_dx = vec2(M_c_to_m.xx * scaled_du, M_c_to_m.xy * scaled_dv);
    vec2 ds_dy = vec2(M_c_to_m.yx * scaled_du, M_c_to_m.yy * scaled_dv);

    // model space, but scaled!
    f32 start_x_m = (f32)min_x - translation.x;
    f32 start_y_m = (f32)min_y - translation.y;

    // Start coordinate for the "current" texel row in texel space
    f32 texel_u_row = (start_x_m * M_c_to_m.xx + start_y_m * M_c_to_m.yx + model_width * 0.5f) * scaled_du + (f32)u_min;
    f32 texel_v_row = (start_x_m * M_c_to_m.xy + start_y_m * M_c_to_m.yy + model_height * 0.5f) * scaled_dv + (f32)v_min;

    vec4 default_color_l1 = srgb_to_linear1(color);
    for (int y = min_y; y < max_y; y++) {
        f32 u = texel_u_row;
        f32 v = texel_v_row;
        for (int x = min_x; x < max_x; x++) {
            u8* dest = ((u8*)buffer->memory + (y * buffer->pitch) + (x * buffer->bytes_per_pixel));
            u32* pixel = (u32*)dest;

            vec2 camera_point{ (f32)x + 0.5f, (f32)y + 0.5f };

            bool is_inside = true;
            if (rotation != 0.0f) {
                f32 dot1 = dot(camera_point - bl_c, edge1);
                f32 dot2 = dot(camera_point - tl_c, edge2);
                f32 dot3 = dot(camera_point - tr_c, edge3);
                f32 dot4 = dot(camera_point - br_c, edge4);
                is_inside = dot1 > 0 && dot2 > 0 && dot3 > 0 && dot4 > 0;
            }

            if (is_inside) {
                bool is_on_border = false;
                if (border_thickness > 0.0f) {
                    f32 dot1 = dot(camera_point - bl_border_c, edge1_border);
                    f32 dot2 = dot(camera_point - tl_border_c, edge2_border);
                    f32 dot3 = dot(camera_point - tr_border_c, edge3_border);
                    f32 dot4 = dot(camera_point - br_border_c, edge4_border);
                    is_on_border = !(dot1 > 0 && dot2 > 0 && dot3 > 0 && dot4 > 0);
                }

                vec4 src_color_l1;
                if (is_on_border) {
                    src_color_l1 = srgb_to_linear1(border_color);
                }
                else {
                    if (texture_id == 0) {
                        src_color_l1 = default_color_l1;
                    }
                    else {
                        i32 x0 = (i32)floor(u);
                        i32 y0 = (i32)floor(v);
                        i32 x1 = x0 + 1;
                        i32 y1 = y0 + 1;

                        x0 = clamp(x0, u_min, u_max);
                        y0 = clamp(y0, v_min, v_max);
                        x1 = clamp(x1, u_min, u_max);
                        y1 = clamp(y1, v_min, v_max);

                        f32 u_frac = clamp(u - (f32)x0, 0.0f, 1.0f);
                        f32 v_frac = clamp(v - (f32)y0, 0.0f, 1.0f);

                        Assert(texture->bytes_per_pixel == 4);
                        u32* data = (u32*)texture->data;
                        // Bilinear filtering
                        vec4 texel00_l1 = unpack4x8_srgb255_to_linear1(*(data + (y0 * texture->width) + x0));
                        vec4 texel10_l1 = unpack4x8_srgb255_to_linear1(*((u32*)texture->data + (y0 * texture->width) + x1));
                        vec4 texel01_l1 = unpack4x8_srgb255_to_linear1(*((u32*)texture->data + (y1 * texture->width) + x0));
                        vec4 texel11_l1 = unpack4x8_srgb255_to_linear1(*((u32*)texture->data + (y1 * texture->width) + x1));

                        src_color_l1 = lerp(                       //
                            lerp(texel00_l1, u_frac, texel10_l1),  //
                            v_frac,                                //
                            lerp(texel01_l1, u_frac, texel11_l1)); //
                    }
                }

                vec4 dest_l1 = unpack4x8_srgb255_to_linear1(*pixel);

                // Cout = Cf * Af + Cb * (1 - Af)
                vec4 blended = src_color_l1;
                if (blended.a < 1.0f) {
                    blended = src_color_l1 * src_color_l1.a + (dest_l1 * (1.0f - src_color_l1.a));
                }
                // vec4 blended = dest_l1 * (1.0f - src_color_l1.a) + src_color_l1;

                *pixel = linear1_to_packed8x4_srgb255(blended);
            }
            u += ds_dx.x;
            v += ds_dx.y;
        }
        texel_u_row += ds_dy.x;
        texel_v_row += ds_dy.y;
    }
}

static auto draw_bitmap_avx2(                   //
    Quadrilateral quad,                         //
    vec2 offset, vec2 scale, f32 rotation,      //
    vec4 color,                                 //
    i32 texture_id, ivec2 uv_min, ivec2 uv_max, //
    f32 border_thickness, vec4 border_color,    //
    Tile* tile, Buffer2D* buffer                //
) {
    f32 model_width = (quad.br.x - quad.bl.x);
    f32 model_height = (quad.tr.y - quad.br.y);

    f32 scaled_width = (quad.br.x - quad.bl.x) * scale.x;
    f32 scaled_height = (quad.tr.y - quad.br.y) * scale.y;

    /*printf("Model width: %f\n", model_width);*/
    /*printf("Scaled width: %f\n", scaled_width);*/

    vec2 translation = offset;

    mat2 rot_mat = mat2_rotate(rotation);
    mat2 scale_mat = mat2_scale(scale);

    // model to camera
    mat2 M_m_to_c = rot_mat * scale_mat;
    mat2 M_c_to_m = inverse(M_m_to_c);

    vec2 bl_c = quad.bl * M_m_to_c;
    vec2 tl_c = quad.tl * M_m_to_c;
    vec2 tr_c = quad.tr * M_m_to_c;
    vec2 br_c = quad.br * M_m_to_c;

    bl_c = bl_c + translation;
    tl_c = tl_c + translation;
    tr_c = tr_c + translation;
    br_c = br_c + translation;

    i32 min_x = round_f32_to_i32(hm::min(bl_c.x, tl_c.x, tr_c.x, br_c.x));
    i32 max_x = round_f32_to_i32(hm::max(bl_c.x, tl_c.x, tr_c.x, br_c.x));
    i32 min_y = round_f32_to_i32(hm::min(bl_c.y, tl_c.y, tr_c.y, br_c.y));
    i32 max_y = round_f32_to_i32(hm::max(bl_c.y, tl_c.y, tr_c.y, br_c.y));

    min_x = hm::max(min_x, tile->rect.min_x);
    max_x = hm::min(max_x, tile->rect.max_x);
    min_y = hm::max(min_y, tile->rect.min_y);
    max_y = hm::min(max_y, tile->rect.max_y);

    vec2 edge1 = tl_c - bl_c;
    vec2 edge2 = tr_c - tl_c;
    vec2 edge3 = br_c - tr_c;
    vec2 edge4 = bl_c - br_c;

    Bitmap* bitmap = &state.textures[texture_id].mip_levels[0];
    i32 u_min = uv_min.x;
    i32 u_max = uv_max.x;
    i32 v_min = uv_min.y;
    i32 v_max = uv_max.y;

    if (u_max == 0 || v_max == 0) {
        u_max = bitmap->width - 1;
        v_max = bitmap->height - 1;
    }

    f32 tex_range_u = (f32)(u_max - u_min);
    f32 tex_range_v = (f32)(v_max - v_min);

    f32 scaled_du = (scale.x * (f32)tex_range_u) / (scaled_width);
    f32 scaled_dv = (scale.y * (f32)tex_range_v) / (scaled_height);

    vec2 ds_dx = vec2(M_c_to_m.xx * scaled_du, M_c_to_m.xy * scaled_dv);
    vec2 ds_dy = vec2(M_c_to_m.yx * scaled_du, M_c_to_m.yy * scaled_dv);

    // model space, but scaled!
    f32 start_x_m = (f32)min_x - translation.x;
    f32 start_y_m = (f32)min_y - translation.y;

    // Start coordinate for the "current" texel row in texel space
    f32 texel_u_row = (start_x_m * M_c_to_m.xx + start_y_m * M_c_to_m.yx + model_width * 0.5f) * scaled_du + (f32)u_min;
    f32 texel_v_row = (start_x_m * M_c_to_m.xy + start_y_m * M_c_to_m.yy + model_height * 0.5f) * scaled_dv + (f32)v_min;

    color_v8 default_color_l1_v8 = srgb_to_linear1_2(color);
    for (int y = min_y; y < max_y; y++) {
        /*f32 u = texel_u_row;*/
        /*f32 v = texel_v_row;*/

        __m256 u_v8 = _mm256_set1_ps(texel_u_row);
        __m256 v_v8 = _mm256_set1_ps(texel_v_row);
        {
            __m256 lane = _mm256_setr_ps(0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f);
            __m256 du_dx_v8 = _mm256_set1_ps(ds_dx.x);
            __m256 dv_dx_v8 = _mm256_set1_ps(ds_dx.y);
            u_v8 = _mm256_fmadd_ps(lane, du_dx_v8, u_v8);
            v_v8 = _mm256_fmadd_ps(lane, dv_dx_v8, v_v8);
        }
        const u32 Lane_Width = 8;
        for (int x = min_x; x < max_x; x += Lane_Width) {
            u8* dest = ((u8*)buffer->memory + (y * buffer->pitch) + (x * buffer->bytes_per_pixel));
            u32* pixel = (u32*)dest;

            __m256i is_inside_v8 = _mm256_set1_epi32(0xFFFFFFFF);
            if (rotation != 0.0f) {
                __m256 cp_x_v8 = _mm256_set1_ps((f32)x);
                __m256 incr_v8 = _mm256_setr_ps(0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f);
                cp_x_v8 = _mm256_add_ps(cp_x_v8, incr_v8);
                __m256 cp_y_v8 = _mm256_set1_ps((f32)y);

                __m256 dot1_v8;
                {
                    __m256 x_v8 = _mm256_set1_ps(bl_c.x);
                    __m256 y_v8 = _mm256_set1_ps(bl_c.y);

                    x_v8 = _mm256_sub_ps(cp_x_v8, x_v8);
                    y_v8 = _mm256_sub_ps(cp_y_v8, y_v8);

                    __m256 edge1_x_v8 = _mm256_set1_ps(edge1.x);
                    __m256 edge1_y_v8 = _mm256_set1_ps(edge1.y);

                    dot1_v8 = dot(x_v8, y_v8, edge1_x_v8, edge1_y_v8);
                }
                __m256 dot2_v8;
                {
                    __m256 x_v8 = _mm256_set1_ps(tl_c.x);
                    __m256 y_v8 = _mm256_set1_ps(tl_c.y);

                    x_v8 = _mm256_sub_ps(cp_x_v8, x_v8);
                    y_v8 = _mm256_sub_ps(cp_y_v8, y_v8);

                    __m256 edge2_x_v8 = _mm256_set1_ps(edge2.x);
                    __m256 edge2_y_v8 = _mm256_set1_ps(edge2.y);

                    dot2_v8 = dot(x_v8, y_v8, edge2_x_v8, edge2_y_v8);
                }
                __m256 dot3_v8;
                {
                    __m256 x_v8 = _mm256_set1_ps(tr_c.x);
                    __m256 y_v8 = _mm256_set1_ps(tr_c.y);

                    x_v8 = _mm256_sub_ps(cp_x_v8, x_v8);
                    y_v8 = _mm256_sub_ps(cp_y_v8, y_v8);

                    __m256 edge3_x_v8 = _mm256_set1_ps(edge3.x);
                    __m256 edge3_y_v8 = _mm256_set1_ps(edge3.y);

                    dot3_v8 = dot(x_v8, y_v8, edge3_x_v8, edge3_y_v8);
                }
                __m256 dot4_v8;
                {
                    __m256 x_v8 = _mm256_set1_ps(br_c.x);
                    __m256 y_v8 = _mm256_set1_ps(br_c.y);

                    x_v8 = _mm256_sub_ps(cp_x_v8, x_v8);
                    y_v8 = _mm256_sub_ps(cp_y_v8, y_v8);

                    __m256 edge4_x_v8 = _mm256_set1_ps(edge4.x);
                    __m256 edge4_y_v8 = _mm256_set1_ps(edge4.y);

                    dot4_v8 = dot(x_v8, y_v8, edge4_x_v8, edge4_y_v8);
                }
                // is_inside = dot1 > 0 && dot2 > 0 && dot3 > 0 && dot4 > 0;
                {
                    const __m256 zero_v8 = _mm256_setzero_ps();
                    __m256 is_inside_dot1_v8 = _mm256_cmp_ps(dot1_v8, zero_v8, _CMP_GT_OQ);
                    __m256 is_inside_dot2_v8 = _mm256_cmp_ps(dot2_v8, zero_v8, _CMP_GT_OQ);
                    __m256 is_inside_dot3_v8 = _mm256_cmp_ps(dot3_v8, zero_v8, _CMP_GT_OQ);
                    __m256 is_inside_dot4_v8 = _mm256_cmp_ps(dot4_v8, zero_v8, _CMP_GT_OQ);

                    __m256 is_inside_v8f = _mm256_and_ps(is_inside_dot1_v8, is_inside_dot2_v8);
                    is_inside_v8f = _mm256_and_ps(is_inside_v8f, is_inside_dot3_v8);
                    is_inside_v8f = _mm256_and_ps(is_inside_v8f, is_inside_dot4_v8);
                    is_inside_v8 = _mm256_castps_si256(is_inside_v8f);
                }
            }

            color_v8 src_color_l1_v8 = {};
            if (texture_id == 0) {
                src_color_l1_v8 = default_color_l1_v8;
            }
            else {
                __m256i one_v8 = _mm256_set1_epi32(1);
                __m256i x0_v8 = _mm256_cvttps_epi32(_mm256_floor_ps(u_v8));
                __m256i y0_v8 = _mm256_cvttps_epi32(_mm256_floor_ps(v_v8));
                __m256i x1_v8 = _mm256_add_epi32(x0_v8, one_v8);
                __m256i y1_v8 = _mm256_add_epi32(y0_v8, one_v8);

                __m256 u_frac_v8 = _mm256_sub_ps(u_v8, _mm256_floor_ps(u_v8));
                __m256 v_frac_v8 = _mm256_sub_ps(v_v8, _mm256_floor_ps(v_v8));

                x0_v8 = clamp_i32_v8(u_min, x0_v8, u_max);
                x1_v8 = clamp_i32_v8(u_min, x1_v8, u_max);
                y0_v8 = clamp_i32_v8(v_min, y0_v8, v_max);
                y1_v8 = clamp_i32_v8(v_min, y1_v8, v_max);

                Assert(bitmap->bytes_per_pixel == 4);
                u32* data = (u32*)bitmap->data;
                // Bilinear filtering

                /*vec4 texel00_l1 = unpack4x8_srgb255_to_linear1(*(data + (y0 * texture->width) + x0));*/
                /*vec4 texel10_l1 =*/
                /*    unpack4x8_srgb255_to_linear1(*((u32*)state.textures[texture_id].data + (y0 * texture->width) + x1));*/
                /*vec4 texel01_l1 =*/
                /*    unpack4x8_srgb255_to_linear1(*((u32*)state.textures[texture_id].data + (y1 * texture->width) + x0));*/
                /*vec4 texel11_l1 =*/
                /*    unpack4x8_srgb255_to_linear1(*((u32*)state.textures[texture_id].data + (y1 * texture->width) + x1));*/

                __m256i width_v8 = _mm256_set1_epi32(bitmap->width);

                __m256i texel_idx_00_v8 = _mm256_add_epi32(x0_v8, _mm256_mullo_epi32(y0_v8, width_v8));
                __m256i texel_idx_10_v8 = _mm256_add_epi32(x1_v8, _mm256_mullo_epi32(y0_v8, width_v8));
                __m256i texel_idx_01_v8 = _mm256_add_epi32(x0_v8, _mm256_mullo_epi32(y1_v8, width_v8));
                __m256i texel_idx_11_v8 = _mm256_add_epi32(x1_v8, _mm256_mullo_epi32(y1_v8, width_v8));

                __m256i texel00_srgba255_v8 = _mm256_i32gather_epi32((const i32*)data, texel_idx_00_v8, sizeof(u32));
                __m256i texel01_srgba255_v8 = _mm256_i32gather_epi32((const i32*)data, texel_idx_01_v8, sizeof(u32));
                __m256i texel10_srgba255_v8 = _mm256_i32gather_epi32((const i32*)data, texel_idx_10_v8, sizeof(u32));
                __m256i texel11_srgba255_v8 = _mm256_i32gather_epi32((const i32*)data, texel_idx_11_v8, sizeof(u32));

                color_v8 texel00_v8 = get_color(texel00_srgba255_v8);
                color_v8 texel10_v8 = get_color(texel10_srgba255_v8);
                color_v8 texel01_v8 = get_color(texel01_srgba255_v8);
                color_v8 texel11_v8 = get_color(texel11_srgba255_v8);

                src_color_l1_v8 = lerp(                      //
                    lerp(texel00_v8, u_frac_v8, texel10_v8), //
                    v_frac_v8,                               //
                    lerp(texel01_v8, u_frac_v8, texel11_v8)  //
                );
            }

            __m256i destination_v8 = _mm256_loadu_si256((const __m256i*)pixel);
            color_v8 destination_color_v8 = get_color(destination_v8);
            color_v8 blended_v8 = blend_color_v8(destination_color_v8, src_color_l1_v8);

            __m256i pixel_v8 = pack4x8_linear1_to_srgb255(blended_v8);
            __m256i result_v8 = _mm256_blendv_epi8(destination_v8, pixel_v8, is_inside_v8);

            i32 lanes_remaining = hm::min(max_x - x, (i32)Lane_Width);
            if (lanes_remaining < (i32)Lane_Width) {
                // build a partial mask and use _mm256_maskstore_epi32
                i32 partial_mask[8] = {};
                for (i32 i = 0; i < lanes_remaining; i++)
                    partial_mask[i] = 0xFFFFFFFF;
                __m256i store_mask = _mm256_loadu_si256((__m256i*)partial_mask);
                _mm256_maskstore_epi32((i32*)pixel, store_mask, pixel_v8);
            }
            else {
                _mm256_storeu_si256((__m256i*)pixel, result_v8);
            }

            {
                __m256 du_dx_v8 = _mm256_set1_ps(Lane_Width * ds_dx.x);
                __m256 dv_dx_v8 = _mm256_set1_ps(Lane_Width * ds_dx.y);
                u_v8 = _mm256_add_ps(u_v8, du_dx_v8);
                v_v8 = _mm256_add_ps(v_v8, dv_dx_v8);
            }
        }
        texel_u_row += ds_dy.x;
        texel_v_row += ds_dy.y;
    }
}

extern "C" __declspec(dllexport) RENDERER_INIT(win32_renderer_init) {
    initialize_core_lib();
    initialize_renderer_lib();
    log_info("Using software renderer.");

    // TODO: We should check for need of resizing on every draw call.

    // resize_dib_section(&state.global_offscreen_buffer, 48, 58);
    resize_dib_section(&state.platform_render_info, CLIENT_WIDTH, CLIENT_HEIGHT);
    log_info("Resolution: %d x %d", CLIENT_WIDTH, CLIENT_HEIGHT);

    HM_ASSERT(memory != nullptr);
    HM_ASSERT(memory->memory != nullptr);
    state.permanent.init(memory->memory, memory->size);
    state.transient = *state.permanent.allocate_arena(MegaBytes(10));

    Platform = platform_api;
    global_debug_table = Platform->debug_table;

    u32 data[1] = { pack_color_8x4(vec4(1.0f, 0.0f, 1.0f, 1.0f)) };
    state.textures[0] = generate_mip_map_texture(data, 1, 1, &state.permanent);
    Assert(state.textures[0].mip_levels.count() == 1)
}

extern "C" __declspec(dllexport) RENDERER_DELETE_CONTEXT(win32_renderer_delete_context) {
}

extern "C" __declspec(dllexport) RENDERER_ADD_TEXTURE(win32_renderer_add_texture) {
    Assert(texture_id != 0);
    if (texture_id >= MaxTextureId) {
        // TODO: Return empty texture
        log_error("Max texture id is %d, %d provided.", MaxTextureId, texture_id);
        HM_ASSERT(false);
        return false;
    }

    Assert(bytes_per_pixel == 4);
    Texture* texture = &state.textures[texture_id];
    if (texture->mip_levels.count() == 0) {
        Temp temp = scratch_begin();
        Bitmap temp_bitmap = Bitmap::create(width, height, temp.arena);

        // Windows want ARGB
        u32* source = (u32*)data;
        u32* dest = (u32*)temp_bitmap.data;
        for (auto i = 0; i < temp_bitmap.count; i++) {
            u8 red = (*source >> 0) & 0xFF;
            u8 green = (*source >> 8) & 0xFF;
            u8 blue = (*source >> 16) & 0xFF;
            u8 alpha = (*source >> 24) & 0xFF;
            *dest++ = alpha << 24 | red << 16 | green << 8 | blue;
            source++;
        }

        *texture = generate_mip_map_texture((u32*)temp_bitmap.data, temp_bitmap.width, temp_bitmap.height, &state.permanent);
        log_info("Texture added");
        scratch_end(temp);
        return true;
    }
    else {
        return false;
    }
}

auto execute_render_commands(i32 job_id, RenderGroup* group, //
    i32* command_render_order,                               //
    Tile* tile,                                              //
    FrameBuffer* framebuffer, bool shadow) -> void {

    if (shadow) {
        Temp temp = scratch_begin();
        for (i32 i = 0; i < group->sort_keys.count(); i++) {
            u64 base_address = group->sort_entries_offset[command_render_order[i]];
            RenderGroupEntryHeader* header = (RenderGroupEntryHeader*)(group->push_buffer + base_address);
            base_address += sizeof(RenderGroupEntryHeader);

            void* data = (u8*)header + sizeof(*header);
            switch (header->type) {
            case RenderCommands_RenderEntryClear: {
                TIMED_BLOCK("render_entry_clear");
                RenderEntryClear* entry = (RenderEntryClear*)data;
                clear(entry->color, tile, framebuffer);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryClearCheckPattern: {
                TIMED_BLOCK("clear_check_pattern");
                auto* entry = (RenderEntryClearCheckPattern*)data;
                clear_check_pattern(*framebuffer, tile, entry->color1, entry->color2);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryLine: {
                TIMED_BLOCK("render_entry_line");
                RenderEntryLine* entry = (RenderEntryLine*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryCircle: {
                TIMED_BLOCK("render_entry_circle");
                auto entry = (RenderEntryCircle*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryFilledCircle: {
                TIMED_BLOCK("render_filled_circle");
                auto entry = (RenderEntryFilledCircle*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryTriangle: {
                TIMED_BLOCK("render_entry_triangle");
                auto entry = (RenderEntryTriangle*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryFilledTriangle: {
                TIMED_BLOCK("render_entry_filled_triangle");
                auto entry = (RenderEntryFilledTriangle*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryShadedTriangle: {
                TIMED_BLOCK("render_entry_shaded_triangle");
                auto entry = (RenderEntryShadedTriangle*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryTriMesh: {
                TIMED_BLOCK("render_entry_tri_mesh");
                auto entry = (RenderEntryTriMesh*)data;
                if (group->lights.count() > 0) {
                    auto light = group->lights[0];
                    mat4 world_to_shadow_view = lookAt(light.spot.P, light.spot.P + light.spot.L, vec3(0.0f, 1.0f, 0.0f));
                    vec4 P = vec4(light.spot.P, 1.0f);
                    render_mesh_shadow(       //
                        &entry->model,        //
                        entry->instances,     //
                        world_to_shadow_view, //
                        group->view_to_clip,  //
                        P,                    //
                        tile->rect, *framebuffer);
                }
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryTriMeshWireframe: {
                TIMED_BLOCK("render_entry_wireframe");
                auto entry = (RenderEntryTriMesh*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryBitmap: {
                TIMED_BLOCK("render_entry_bitmap");
                auto* entry = (RenderEntryBitmap*)data;
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryQuad: {
                TIMED_BLOCK("render_entry_quad");
                auto* entry = (RenderEntryQuad*)data;
                base_address += sizeof(*entry);
            } break;
            default: InvalidCodePath;
            }
        }
        scratch_end(temp);
    }
    else {
        Temp temp = scratch_begin();
        for (i32 i = 0; i < group->sort_keys.count(); i++) {
            u64 base_address = group->sort_entries_offset[command_render_order[i]];
            RenderGroupEntryHeader* header = (RenderGroupEntryHeader*)(group->push_buffer + base_address);
            base_address += sizeof(RenderGroupEntryHeader);

            void* data = (u8*)header + sizeof(*header);
            switch (header->type) {
            case RenderCommands_RenderEntryClear: {
                TIMED_BLOCK("render_entry_clear");
                RenderEntryClear* entry = (RenderEntryClear*)data;
                //               clear(entry->color, tile, framebuffer);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryClearCheckPattern: {
                TIMED_BLOCK("clear_check_pattern");
                auto* entry = (RenderEntryClearCheckPattern*)data;
                //                clear_check_pattern(*framebuffer, tile, entry->color1, entry->color2);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryLine: {
                TIMED_BLOCK("render_entry_line");
                RenderEntryLine* entry = (RenderEntryLine*)data;
                render_line_gambetta(entry->start, entry->end, entry->color, tile->rect, *framebuffer, temp.arena);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryCircle: {
                TIMED_BLOCK("render_entry_circle");
                auto entry = (RenderEntryCircle*)data;
                render_circle_bresenham(entry->P, entry->radius, entry->color, tile->rect, framebuffer->color);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryFilledCircle: {
                TIMED_BLOCK("render_filled_circle");
                auto entry = (RenderEntryFilledCircle*)data;
                render_filled_circle_bresenham(entry->P, entry->radius, entry->color, tile->rect, framebuffer->color);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryTriangle: {
                TIMED_BLOCK("render_entry_triangle");
                auto entry = (RenderEntryTriangle*)data;
                TriangleAttribute attr = {};

                Texture* texture = get_texture(entry->texture_id);
                attr.texture = texture;
                attr.uv[0] = entry->uv[0];
                attr.uv[1] = entry->uv[1];
                attr.uv[2] = entry->uv[2];

                // rasterize_triangle(                      //
                //     entry->P0, entry->P1, entry->P2,     //
                //     entry->color, attr,                  //
                //     {}, {}, {},                          //
                //     tile->rect, *framebuffer, temp.arena //
                // );
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryFilledTriangle: {
                TIMED_BLOCK("render_entry_filled_triangle");
                auto entry = (RenderEntryFilledTriangle*)data;
                TriangleAttribute attr = {};
                // rasterize_triangle(                      //
                //     entry->P0, entry->P1, entry->P2,     //
                //     entry->color, attr,                  //
                //     {}, {}, {},                          //
                //     tile->rect, *framebuffer, temp.arena //
                // );
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryShadedTriangle: {
                TIMED_BLOCK("render_entry_shaded_triangle");
                auto entry = (RenderEntryShadedTriangle*)data;
                rasterize_shaded_triangle_gambetta(entry->P0, entry->P1, entry->P2, entry->h0, entry->h1, entry->h2,
                    entry->color, tile->rect, framebuffer->color, temp.arena);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryTriMesh: {
                TIMED_BLOCK("render_entry_tri_mesh");
                auto entry = (RenderEntryTriMesh*)data;
                render_mesh_gambetta( //
                    &entry->model,    //
                    entry->instances, //
                    state.textures.to_array(),
                    group->lights.to_array(), //
                    group->world_to_view,     //
                    group->view_to_clip,      //
                    group->camera_position,   //
                                              //                    world_to_shadow_view,     //
                    false, tile->rect, *framebuffer);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryTriMeshWireframe: {
                TIMED_BLOCK("render_entry_wireframe");
                auto entry = (RenderEntryTriMesh*)data;
                render_mesh_gambetta(          //
                    &entry->model,             //
                    entry->instances,          //
                    state.textures.to_array(), //
                    group->lights.to_array(),  //
                    group->world_to_view,      //
                    group->view_to_clip,       //
                    group->camera_position,    //
                                               //                    world_to_shadow_view,      //
                    true, tile->rect, *framebuffer);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryBitmap: {
                TIMED_BLOCK("render_entry_bitmap");
                auto* entry = (RenderEntryBitmap*)data;
                draw_bitmap_avx2(                                               //
                    entry->quad,                                                //
                    entry->offset, entry->scale, entry->rotation, entry->color, //
                    entry->texture_id, entry->uv_min, entry->uv_max,            //
                    entry->border_thickness, entry->border_color,               //
                    tile, &framebuffer->color);
                base_address += sizeof(*entry);
            } break;
            case RenderCommands_RenderEntryQuad: {
                TIMED_BLOCK("render_entry_quad");
                auto* entry = (RenderEntryQuad*)data;
                draw_rectangle(                                   //
                    entry->quad,                                  //
                    entry->color,                                 //
                    entry->border_thickness, entry->border_color, //
                    tile, &framebuffer->color                     //
                );
                base_address += sizeof(*entry);
            } break;
            default: InvalidCodePath;
            }
        }
        scratch_end(temp);
    }
}

struct RenderTileJob {
    i32 id;
    RenderGroup* group;
    i32* command_render_order;
    Tile* tile;
    FrameBuffer* framebuffer;
    bool shadow;
};

static PLATFORM_WORK_QUEUE_CALLBACK(execute_render_tile_job) {
    set_tctx_selected(context);
    RenderTileJob* job = (RenderTileJob*)data;

    Assert(job);
    Assert(job->group);

    TIMED_BLOCK("execute_render_commands");
    execute_render_commands(job->id, job->group, job->command_render_order, job->tile, job->framebuffer, job->shadow);
    MemoryBarrier(); // TODO: remove?
}

extern "C" __declspec(dllexport) RENDERER_RENDER(win32_renderer_render) {
    set_tctx_selected(thread_context);
    Temp temp = scratch_begin();
    FrameBuffer* buffer = &state.frame_buffers[handle.v];
    i32* command_render_order = merge_sort_indices(group->sort_keys.data(), group->sort_keys.count(), temp.arena);

    {
        Array<RenderTileJob> render_tile_jobs = Array<RenderTileJob>::create(buffer->tiles.count(), temp.arena);
        for (u32 i = 0; i < buffer->tiles.count(); i++) {
            RenderTileJob* job = &render_tile_jobs[i];
            job->id = i;
            job->tile = &buffer->tiles[i];
            job->group = group;
            job->command_render_order = command_render_order;
            job->framebuffer = buffer;
            job->shadow = true;

            Platform->add_work_queue_entry(thread_context->queue, execute_render_tile_job, job);
        }

        Platform->complete_all_work(thread_context);
    }
    {
        Array<RenderTileJob> render_tile_jobs = Array<RenderTileJob>::create(buffer->tiles.count(), temp.arena);
        for (u32 i = 0; i < buffer->tiles.count(); i++) {
            RenderTileJob* job = &render_tile_jobs[i];
            job->id = i;
            job->tile = &buffer->tiles[i];
            job->group = group;
            job->command_render_order = command_render_order;
            job->framebuffer = buffer;
            job->shadow = false;

            Platform->add_work_queue_entry(thread_context->queue, execute_render_tile_job, job);
        }

        Platform->complete_all_work(thread_context);
    }

    scratch_end(temp);
}

extern "C" __declspec(dllexport) RENDERER_BEGIN_FRAME(win32_renderer_begin_frame) {
    state.transient.clear();
}

extern "C" __declspec(dllexport) RENDERER_END_FRAME(win32_renderer_end_frame) {
    Win32RenderContext* win32_context = (Win32RenderContext*)context;
    HDC device_context = GetDC(win32_context->window);

    i32 width = state.platform_render_info.offscreen_buffer.width;
    i32 height = state.platform_render_info.offscreen_buffer.height;

    u32 result = StretchDIBits(                             //
        device_context,                                     //
        0, 0,                                               //
        width, height, 0, 0,                                //
        width, height,                                      //
        state.platform_render_info.offscreen_buffer.memory, //
        &state.platform_render_info.Info,                   //
        DIB_RGB_COLORS, SRCCOPY                             //
    );
    if (result == 0 || result == GDI_ERROR) {
        log_error("StretchDIBits failed\n");
    }

    ReleaseDC(win32_context->window, device_context);
}

extern "C" __declspec(dllexport) RENDERER_CREATE_FRAMEBUFFER(win32_renderer_create_framebuffer) {
    Assert(!state.frame_buffers.is_full());

    FrameBufferHandle handle = { .v = (i32)state.frame_buffers.count() };
    FrameBuffer* fb = state.frame_buffers.push();
    fb->width = width;
    fb->height = height;
    {
        Buffer2D* f = &fb->color;
        resize_buffer_2D(f, width, height, sizeof(u32));
    }
    {
        Buffer2D* z = &fb->z;
        resize_buffer_2D(z, width, height, sizeof(f32));
        z->kind = Buffer2dKind__F32;
    }
    {
        Buffer2D* shadow = &fb->shadow;
        resize_buffer_2D(shadow, width, height, sizeof(f32));
        shadow->kind = Buffer2dKind__F32;
    }
    fb->tiles = generate_tiles(width, height, width / 8, height / 5, &state.permanent);

    return handle;
}

struct ApplyFramebufferJob {
    i32 id;
    Buffer2D* src;
    Buffer2D* dest;
    Rectangle2i dest_rect;
};
static PLATFORM_WORK_QUEUE_CALLBACK(execute_apply_frame_buffer_job) {
    TIMED_BLOCK("execute_apply_frame_buffer_job");
    auto job = (ApplyFramebufferJob*)data;
    Assert(job);

    apply_frame_buffer(job->src, job->dest, job->dest_rect);
    MemoryBarrier(); // TODO: remove?
}

inline auto buffer2d_slice(Buffer2D buffer, ivec2 offset, ivec2 dims) -> Buffer2D {
    Buffer2D result = {
        .width = dims.x,
        .height = dims.y,
        .pitch = buffer.pitch,
        .bytes_per_pixel = buffer.bytes_per_pixel,

        .memory = buffer.get_mem(offset.x, offset.y),
        .memory_size = dims.x * dims.y * buffer.bytes_per_pixel,
    };
    return result;
}

inline auto buffer2d_split_in_rects(Buffer2D buffer, i32 x_count, i32 y_count, MemoryArena* arena) -> Array<Rectangle2i> {
    i32 rect_dim_x = hm::ceil((f32)buffer.width / x_count);
    i32 rect_dim_y = hm::ceil((f32)buffer.height / y_count);

    i32 rect_count = x_count * y_count;
    auto result = List<Rectangle2i>::create(rect_count, arena);
    for (i32 y = 0; y < y_count; y++) {
        i32 y_start = y * rect_dim_y;
        i32 y_end = hm::min(y_start + rect_dim_y, buffer.height);
        for (i32 x = 0; x < x_count; x++) {
            i32 x_start = x * rect_dim_x;
            i32 x_end = hm::min(x_start + rect_dim_x, buffer.width);
            Rectangle2i r = {
                .min_x = x_start,
                .max_x = x_end,
                .min_y = y_start,
                .max_y = y_end,
            };
            result.push(r);
        }
    }
    return result.to_array();
}

extern "C" __declspec(dllexport) RENDERER_APPLY_FRAMEBUFFER(win32_renderer_apply_framebuffer) {
    FrameBuffer* sample_buffer = &state.frame_buffers[handle.v];
    Buffer2D* dest_buffer = &state.platform_render_info.offscreen_buffer;

    Buffer2D dest_slice = buffer2d_slice(*dest_buffer, offset, dims);

    Array<Rectangle2i> rects = buffer2d_split_in_rects(dest_slice, 8, 8, &state.transient);
    if (kind == FBK__Color) {
        Array<ApplyFramebufferJob> jobs = Array<ApplyFramebufferJob>::create(rects.count(), &state.transient);
        for (u32 i = 0; i < jobs.count(); i++) {
            ApplyFramebufferJob* job = &jobs[i];
            job->id = i;
            job->src = &sample_buffer->color;
            job->dest = &dest_slice;
            job->dest_rect = rects[i];
            Platform->add_work_queue_entry(thread_context->queue, execute_apply_frame_buffer_job, job);
        }

        Platform->complete_all_work(thread_context);
    }
    else if (kind == FBK__Shadow) {
        vec2 min_max = buffer2D_min_max(&sample_buffer->shadow);
        f32 min = min_max.x;
        f32 max = min_max.y;
        f32 delta = max - min;
        for (i32 y = 0; y < sample_buffer->shadow.height; y++) {
            for (i32 x = 0; x < sample_buffer->shadow.width; x++) {
                f32 v = *sample_buffer->shadow.get_pixel_f32(x, y);
                v = clamp((v - min) / delta, 0.0f, 1.0f) * 255.0f;
                sample_buffer->shadow.set_f32(x, y, v);
            }
        }

        Array<ApplyFramebufferJob> jobs = Array<ApplyFramebufferJob>::create(rects.count(), &state.transient);
        for (u32 i = 0; i < jobs.count(); i++) {
            ApplyFramebufferJob* job = &jobs[i];
            job->id = i;
            job->src = &sample_buffer->shadow;
            job->dest = &dest_slice;
            job->dest_rect = rects[i];
            Platform->add_work_queue_entry(thread_context->queue, execute_apply_frame_buffer_job, job);
        }

        Platform->complete_all_work(thread_context);
    }
}

extern "C" __declspec(dllexport) RENDERER_GET_COLOR(win32_renderer_get_color) {
    Color result = {};
    return result;
}

// TODO: I need this to handle redraw calls from windows, e.g. if you move the window, or move a window above it
// case WM_PAINT: {
//     PAINTSTRUCT paint;
//     HDC deviceContext = BeginPaint(window, &paint);
//     int x = paint.rcPaint.left;
//     int y = paint.rcPaint.top;
//     int width = paint.rcPaint.right - x;
//     int height = paint.rcPaint.bottom - y;
//     local_persist DWORD color = WHITENESS;
//     PatBlt(deviceContext, x, y, width, height, color);
//
//     Win32_WindowDimension dimension = win32_get_window_dimension(window);
//     PatBlt(deviceContext, 0, 0, dimension.width, dimension.height, BLACKNESS);
//     win32_DisplayBufferInWindows(deviceContext, //
//         dimension.width, dimension.height,      //
//         global_offscreen_buffer,                //
//         x, y,                                   //
//         width, height);
//
//     if (color == WHITENESS) {
//         color = BLACKNESS;
//     }
//     else {
//         color = WHITENESS;
//     }
//
//     EndPaint(window, &paint);
// } break;

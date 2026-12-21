#pragma once

#include <core/memory.hpp>
#include <platform/platform.hpp>
#include <platform/types.hpp>

#include <math/transform.hpp>
#include <math/util.hpp>
#include <math/vec2.hpp>
#include <math/vec3.hpp>
#include <math/vec4.hpp>

#include <core/array.hpp>
#include <core/list.hpp>

#include <engine/hugin_file_formats.hpp>

#include <renderers/light.hpp>

// Move somewhere else
//

enum RendererType : i32 {
    RendererType_Software, //
    RendererType_OpenGL    //
};

struct TextureId {
    i32 v;
};

// TODO: delete
typedef struct {
    vec2 bl;
    vec2 tl;
    vec2 tr;
    vec2 br;
} Quadrilateral;

enum RenderGroupEntryType {                      //
    RenderCommands_RenderEntryClear,             //
    RenderCommands_RenderEntryClearCheckPattern, //
    RenderCommands_RenderEntryBitmap,            //
    RenderCommands_RenderEntryQuad,              //
    RenderCommands_RenderEntryLine,              //
    RenderCommands_RenderEntryCircle,            //
    RenderCommands_RenderEntryFilledCircle,      //
    RenderCommands_RenderEntryTriangle,          //
    RenderCommands_RenderEntryFilledTriangle,    //
    RenderCommands_RenderEntryShadedTriangle,    //
    RenderCommands_RenderEntryTriMesh,           //
    RenderCommands_RenderEntryTriMeshWireframe   //
};

struct RenderGroupEntryHeader {
    RenderGroupEntryType type;
};

struct RenderEntryClear {
    vec4 color; // r,g,b,a
};

struct RenderEntryClearCheckPattern {
    vec4 color1; // r,g,b,a
    vec4 color2; // r,g,b,a
};

struct RenderEntryQuad {
    Rectangle2f quad;
    vec4 color;
    f32 border_thickness;
    vec4 border_color;
};

struct RenderEntryBitmap {
    Quadrilateral quad;
    Quadrilateral uv;
    vec4 color;
    vec2 offset;
    f32 rotation;
    vec2 scale;
    i32 texture_id;
    ivec2 uv_min;
    ivec2 uv_max;
    f32 border_thickness;
    vec4 border_color;
};

struct RenderEntryLine {
    vec3 start;
    vec3 end;
    vec4 color;
};

struct RenderEntryCircle {
    vec2 P;
    f32 radius;
    vec4 color;
};

struct RenderEntryFilledCircle {
    vec2 P;
    f32 radius;
    vec4 color;
};

struct RenderEntryTriangle {
    union {
        struct {
            vec3 P0;
            vec3 P1;
            vec3 P2;
        };
        vec3 vertices[3];
    };

    TextureId texture_id;
    vec2 uv[3];

    vec4 color;
};

struct RenderEntryFilledTriangle {
    union {
        struct {
            vec3 P0;
            vec3 P1;
            vec3 P2;
        };
        vec3 vertices[3];
    };
    vec4 color;
};

struct RenderEntryShadedTriangle {
    union {
        struct {
            vec3 P0;
            vec3 P1;
            vec3 P2;
        };
        vec2 vertices[3];
    };
    f32 h0;
    f32 h1;
    f32 h2;
    vec4 color;
};

enum TextureWrapMode {
    TextureWrapMode__Repeat = 0,
    TextureWrapMode__Stretch,
};

struct TriMesh {
    Array<vec4> vertices;
    Array<vec2> uv;
    Array<vec3> normals;

    Array<ivec3> triangles;
    Array<ivec3> uv_indices;
    Array<ivec3> normal_indices;
};

struct MeshInstance {
    TextureWrapMode texture_wrap_mode;
    TextureId texture_id;
    Transform transform;
    Array<vec4> colors;
    Material material;
};

struct RenderEntryTriMesh {
    TriMesh model;
    Array<MeshInstance> instances;
};

struct RenderEntryPolygonInstances {
    Array<vec3> vertices;
    Array<ivec3> triangles;
    Array<vec4> colors;
};

struct RenderGroup {
    List<u64> sort_entries_offset;
    List<i32> sort_keys;

    StackList<Light, 5> lights;
    vec4 camera_position;
    mat4 world_to_view;
    mat4 view_to_clip;

    u64 max_push_buffer_size;
    u64 push_buffer_size;
    u8* push_buffer;
};

// INTERNAL

struct Buffer2DTile {
    i32 width;
    i32 height;
    i32 pitch;
    i32 bytes_per_pixel;

    void* memory;
};

struct Tile {
    Rectangle2i rect;
    bool is_dirty;
    bool is_initialized;
};

struct Buffer2D {
    i32 width;
    i32 height;
    i32 pitch;
    i32 bytes_per_pixel;

    void* memory;
    i32 memory_size;

    auto inline set(i32 x, i32 y, u32 color) -> void {
        Assert(x >= 0 && x < width);
        Assert(y >= 0 && y < height);
        Assert(bytes_per_pixel == 4);
        u32* dest = (u32*)((u8*)memory + (y * pitch) + (x * bytes_per_pixel));
        *dest = color;
    }

    auto inline get_pixel(i32 x, i32 y) -> u32* {
        Assert(x >= 0 && x < width);
        Assert(y >= 0 && y < height);
        Assert(bytes_per_pixel == 4);
        return (u32*)((u8*)memory + (y * pitch) + (x * bytes_per_pixel));
    }

    auto inline set_f32(i32 x, i32 y, f32 pixel) -> void {
        Assert(x >= 0 && x < width);
        Assert(y >= 0 && y < height);
        Assert(bytes_per_pixel == 4);
        f32* dest = (f32*)((u8*)memory + (y * pitch) + (x * bytes_per_pixel));
        *dest = pixel;
    }

    auto inline get_pixel_f32(i32 x, i32 y) -> f32* {
        Assert(x >= 0 && x < width);
        Assert(y >= 0 && y < height);
        Assert(bytes_per_pixel == 4);
        return (f32*)((u8*)memory + (y * pitch) + (x * bytes_per_pixel));
    }

    auto inline get_mem(i32 x, i32 y) -> void* {
        Assert(x >= 0 && x < width);
        Assert(y >= 0 && y < height);
        return ((u8*)memory + (y * pitch) + (x * bytes_per_pixel));
    }
};

struct FrameBuffer {
    i32 width;
    i32 height;
    Buffer2D color;
    Buffer2D z;
    Buffer2D shadow;
    Array<Tile> tiles;
};

auto inline generate_tiles(i32 width, i32 height, i32 tile_dim_x, i32 tile_dim_y, MemoryArena* arena) -> Array<Tile> {
    Assert(width % tile_dim_x == 0);
    Assert(height % tile_dim_y == 0);
    i32 tile_count_x = width / tile_dim_x;
    i32 tile_count_y = height / tile_dim_y;

    Array<Tile> result = Array<Tile>::create(tile_count_x * tile_count_y, arena);
    for (i32 y = 0; y < tile_count_y; y++) {
        for (i32 x = 0; x < tile_count_x; x++) {
            Rectangle2i rect = {
                .min_x = x * tile_dim_x,
                .max_x = (x + 1) * tile_dim_x,
                .min_y = y * tile_dim_y,
                .max_y = (y + 1) * tile_dim_y,

            };
            result[(y * tile_count_x) + x] = { .rect = rect, .is_dirty = false, .is_initialized = false };
        }
    }
    return result;
}

auto inline generate_tiles(i32 tile_count_x, i32 tile_count_y, Buffer2D* buffer, MemoryArena* arena) -> Array<Buffer2D> {
    i32 width = buffer->width;
    i32 height = buffer->height;
    i32 tile_dim_x = width / tile_count_x;
    i32 tile_dim_y = height / tile_count_y;

    Array<Buffer2D> result = Array<Buffer2D>::create(tile_count_x * tile_count_y, arena);
    for (i32 tile_y = 0; tile_y < tile_count_y; tile_y++) {
        for (i32 tile_x = 0; tile_x < tile_count_x; tile_x++) {

            i32 remainder_x = width - (tile_x + 1) * tile_dim_x;
            i32 remainder_y = height - (tile_y + 1) * tile_dim_y;
            // Buffer2D rect = {
            //     .width = hm::min(remainder_x, tile_dim_x),
            //     .height = hm::min(remainder_y, tile_dim_y),
            //
            // };
            // result[(tile_y * tile_count_x) + tile_x] = { .rect = rect, .is_dirty = false };
            //
            //
            //
        }
    }
    return result;
}

auto inline set_pixel(Buffer2D* buffer, i32 x, i32 y, u32 color) -> void {
    Assert(x >= 0 && x < buffer->width);
    Assert(y >= 0 && y < buffer->height);
    Assert(sizeof(color) == sizeof(u32));
    u32* dest = (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (x * buffer->bytes_per_pixel));
    *dest = color;
}

auto inline get_pixel(Buffer2D* buffer, i32 x, i32 y) -> u32* {
    Assert(x >= 0 && x < buffer->width);
    Assert(y >= 0 && y < buffer->height);
    return (u32*)((u8*)buffer->memory + (y * buffer->pitch) + (x * buffer->bytes_per_pixel));
}

#define GET_PIXEL(buffer_ptr, x, y) \
    ((u32*)((u8*)(buffer_ptr)->memory + ((y) * (buffer_ptr)->pitch) + ((x) * (buffer_ptr)->bytes_per_pixel)))

inline void apply_frame_buffer_no_init(Buffer2D* src, Buffer2D* dest, Rectangle2i dest_rect) {
    crash_and_burn("apply_frame_buffer has not been initialized. Call initialize_renderer_lib() first.");
}
typedef void (*apply_frame_buffer_fn)(Buffer2D* src, Buffer2D* dest, Rectangle2i dest_rect);
global_variable apply_frame_buffer_fn apply_frame_buffer = apply_frame_buffer_no_init;

void apply_frame_buffer_scalar(Buffer2D* src, Buffer2D* dest, Rectangle2i dest_rect);
void apply_frame_buffer_AVX512(Buffer2D* src, Buffer2D* dest, Rectangle2i dest_rect);
auto initialize_renderer_lib() -> void;

// INTERNAL END

#define PushRenderElement(group, type, sort_key) \
    (type*)push_render_element_(group, sizeof(type), RenderCommands_##type, sort_key)
auto inline push_render_element_(RenderGroup* render_group, u32 size, RenderGroupEntryType type, i32 sort_key) {
    void* result = 0;

    u64 total_size = size + sizeof(RenderGroupEntryHeader);
    if ((render_group->push_buffer_size + total_size) < render_group->max_push_buffer_size) {
        RenderGroupEntryHeader* header = (RenderGroupEntryHeader*)(render_group->push_buffer + render_group->push_buffer_size);
        ZeroSize(total_size, header);
        header->type = type;
        result = (u8*)(header) + sizeof(*header);
        render_group->sort_entries_offset.push(render_group->push_buffer_size);
        render_group->sort_keys.push(sort_key);

        render_group->push_buffer_size += total_size;
    }
    else {
        // TODO: return a null struct perhaps?
        InvalidCodePath;
    }

    return result;
}

const i32 MaxTextureId = 1024;

struct FrameBufferHandle {
    i32 v;
};

struct PackedColor {
    u32 v;
};

struct Color {
    vec4 v;
};

#define RENDERER_API __cdecl

#define RENDERER_INIT(name) void name(void* context, PlatformApi* platform_api, MemoryBlock* memory)
typedef RENDERER_INIT(renderer_init_fn);

#define RENDERER_ADD_TEXTURE(name) bool name(i32 texture_id, void* data, i32 width, i32 height, i32 bytes_per_pixel)
typedef RENDERER_ADD_TEXTURE(renderer_add_texture_fn);

#define RENDERER_RENDER(name) \
    void name(ThreadContext* thread_context, bool is_multithreaded, RenderGroup* group, FrameBufferHandle handle)
typedef RENDERER_RENDER(renderer_render_fn);

#define RENDERER_BEGIN_FRAME(name) void name(void* context)
typedef RENDERER_BEGIN_FRAME(renderer_begin_frame_fn);

#define RENDERER_END_FRAME(name) void name(void* context)
typedef RENDERER_END_FRAME(renderer_end_frame_fn);

#define RENDERER_DELETE_CONTEXT(name) void name(void* context)
typedef RENDERER_DELETE_CONTEXT(renderer_delete_context_fn);

// Framebuffer
#define RENDERER_CREATE_FRAMEBUFFER(name) FrameBufferHandle name(i32 width, i32 height)
typedef RENDERER_CREATE_FRAMEBUFFER(renderer_create_framebuffer_fn);

#define RENDERER_APPLY_FRAMEBUFFER(name) \
    void name(ThreadContext* thread_context, FrameBufferHandle handle, ivec2 offset, ivec2 dims)
typedef RENDERER_APPLY_FRAMEBUFFER(renderer_apply_framebuffer_fn);

#define RENDERER_GET_COLOR(name) Color name(FrameBufferHandle handle, i32 offset_x, i32 offset_y)
typedef RENDERER_GET_COLOR(renderer_get_color_fn);
// Framebuffer end

struct RendererApi {
    renderer_init_fn* init;
    renderer_add_texture_fn* add_texture;
    renderer_render_fn* render;
    renderer_begin_frame_fn* begin_frame;
    renderer_end_frame_fn* end_frame;
    renderer_delete_context_fn* delete_context;

    renderer_create_framebuffer_fn* create_framebuffer;
    renderer_apply_framebuffer_fn* apply_framebuffer;
    renderer_get_color_fn* get_color;
};

#pragma once

#include <math/vec3.hpp>
#include <math/vec4.hpp>

#include <core/color.hpp>
#include <renderers/renderer.hpp>

#include <core/array.hpp>
#include <core/memory_arena.hpp>

auto inline face_normal(vec4 P1, vec4 P2, vec4 P3) -> vec3 {
    vec3 a = P1.xyz();
    vec3 b = P2.xyz();
    vec3 c = P3.xyz();

    vec3 ab = b - a;
    vec3 bc = c - b;

    vec3 normal = normalized(cross(ab, bc));
    return normal;
}

auto inline calculate_face_normals(Array<vec4> vertices, Array<ivec3> triangles, MemoryArena& arena) -> Array<vec3> {
    auto normals = Array<vec3>::create(triangles.count(), arena);
    for (u32 i = 0; i < triangles.count(); i++) {
        auto triangle = triangles[i];
        vec3 a = vertices[triangle.x].xyz();
        vec3 b = vertices[triangle.y].xyz();
        vec3 c = vertices[triangle.z].xyz();

        vec3 ab = b - a;
        vec3 bc = c - b;

        vec3 normal = normalized(cross(ab, bc));
        normals[i] = normal;
    }

    return normals;
}

auto inline generate_cube_mesh(TriMesh* cube, MemoryArena* arena) -> void {

    cube->vertices = Array<vec4>::create(8, arena);
    // front
    cube->vertices[0] = vec4(-1.0f, -1.0f, -1.0f, 1.0f);
    cube->vertices[1] = vec4(-1.0f, 1.0f, -1.0f, 1.0f);
    cube->vertices[2] = vec4(1.0f, 1.0f, -1.0f, 1.0f);
    cube->vertices[3] = vec4(1.0f, -1.0f, -1.0f, 1.0f);
    // back
    cube->vertices[4] = vec4(-1.0f, -1.0f, 1.0f, 1.0f);
    cube->vertices[5] = vec4(-1.0f, 1.0f, 1.0f, 1.0f);
    cube->vertices[6] = vec4(1.0f, 1.0f, 1.0f, 1.0f);
    cube->vertices[7] = vec4(1.0f, -1.0f, 1.0f, 1.0f);

    cube->triangles = Array<ivec3>::create(12, arena);
    cube->uv_indices = Array<ivec3>::create(12, arena);
    cube->triangles[0] = ivec3(0, 1, 2);
    cube->uv_indices[0] = ivec3(0, 1, 2);

    cube->triangles[1] = ivec3(0, 2, 3);
    cube->uv_indices[1] = ivec3(0, 2, 3);

    cube->triangles[2] = ivec3(4, 0, 3);
    cube->uv_indices[2] = ivec3(0, 1, 2);

    cube->triangles[3] = ivec3(4, 3, 7);
    cube->uv_indices[3] = ivec3(0, 2, 3);

    cube->triangles[4] = ivec3(5, 4, 7);
    cube->uv_indices[4] = ivec3(2, 3, 0);

    cube->triangles[5] = ivec3(5, 7, 6);
    cube->uv_indices[5] = ivec3(2, 0, 1);

    cube->triangles[6] = ivec3(1, 5, 6);
    cube->uv_indices[6] = ivec3(0, 1, 2);

    cube->triangles[7] = ivec3(1, 6, 2);
    cube->uv_indices[7] = ivec3(0, 2, 3);

    cube->triangles[8] = ivec3(4, 5, 1);
    cube->uv_indices[8] = ivec3(0, 1, 2);

    cube->triangles[9] = ivec3(4, 1, 0);
    cube->uv_indices[9] = ivec3(0, 2, 3);

    cube->triangles[10] = ivec3(2, 6, 7);
    cube->uv_indices[10] = ivec3(1, 2, 3);

    cube->triangles[11] = ivec3(2, 7, 3);
    cube->uv_indices[11] = ivec3(1, 3, 0);

    cube->uv = Array<vec2>::create(4, arena);
    cube->uv[0] = vec2(0.0f, 0.0f);
    cube->uv[1] = vec2(0.0f, 1.0f);
    cube->uv[2] = vec2(1.0f, 1.0f);
    cube->uv[3] = vec2(1.0f, 0.0f);

    cube->normals = calculate_face_normals(cube->vertices, cube->triangles, *g_transient);
}

auto inline generate_plane_mesh(TriMesh* mesh, MemoryArena* arena) -> void {
    mesh->vertices = Array<vec4>::create(4, arena);
    // front
    mesh->vertices[0] = vec4(-1.0f, 0.0f, -1.0f, 1.0f);
    mesh->vertices[1] = vec4(-1.0f, 0.0f, 1.0f, 1.0f);
    mesh->vertices[2] = vec4(1.0f, 0.0f, 1.0f, 1.0f);
    mesh->vertices[3] = vec4(1.0f, 0.0f, -1.0f, 1.0f);

    mesh->uv = Array<vec2>::create(4, arena);
    mesh->uv[0] = vec2(0.0f, 0.0f);
    mesh->uv[1] = vec2(0.0f, 1.0f);
    mesh->uv[2] = vec2(1.0f, 1.0f);
    mesh->uv[3] = vec2(1.0f, 0.0f);

    mesh->triangles = Array<ivec3>::create(2, arena);
    mesh->triangles[0] = ivec3(0, 1, 2);
    mesh->triangles[1] = ivec3(0, 2, 3);

    mesh->uv_indices = Array<ivec3>::create(2, arena);
    mesh->uv_indices[0] = ivec3(0, 1, 2);
    mesh->uv_indices[1] = ivec3(0, 2, 3);

    mesh->normals = Array<vec3>::create(1, arena);
    mesh->normals[0] = vec3(0.0f, 1.0f, 0.0f);

    mesh->normal_indices = Array<ivec3>::create(2, arena);
    mesh->normal_indices[0] = ivec3();
    mesh->normal_indices[1] = ivec3();
}

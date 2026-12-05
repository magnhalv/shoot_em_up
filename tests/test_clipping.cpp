#include "core/array.hpp"
#include "doctest.h"

#include <core/list.hpp>
#include <renderers/cpu_render_algorithms.hpp>

#include "util.hpp"

TEST_CASE_FIXTURE(SingleArenaFixture, "clip_triangles_against_z_with_one_vertex_out") {
    List<vec4> vertices = List<vec4>::create(7, arena);
    vertices.push(vec4(0.0f, 0.0f, -1.5f, 1.0f));  // a
    vertices.push(vec4(-0.5f, 0.0f, -0.5f, 1.0f)); // b
    vertices.push(vec4(0.5f, 0.0f, -0.5f, 1.0f));  // c

    Array<ivec3> indices = Array<ivec3>::create(1, arena);
    indices[0] = ivec3(0, 1, 2);

    List<ivec3> out_indices = List<ivec3>::create(3, arena);

    Array<TriangleAttribute> attrs = Array<TriangleAttribute>::create(1, arena);
    attrs[0].uv = {
        vec2(0.5f, 0.0f), // a
        vec2(0.0f, 1.0f), // b
        vec2(1.0f, 1.0f), // c
    };

    List<TriangleAttribute> out_attrs = List<TriangleAttribute>::create(2, arena);

    clip_triangle_against_plane(vertices, indices, //
        out_indices,                               //
        attrs, out_attrs,                          //
        PlaneIdx_Z, PlaneDirection_Forward);

    REQUIRE(vertices[3].x == doctest::Approx(-0.25f));
    REQUIRE(vertices[3].y == doctest::Approx(0.0f));
    REQUIRE(vertices[3].z == doctest::Approx(-1.0f));

    REQUIRE(vertices[4].x == doctest::Approx(-0.5f));
    REQUIRE(vertices[4].y == doctest::Approx(0.0f));
    REQUIRE(vertices[4].z == doctest::Approx(-0.5f));

    REQUIRE(vertices[5].x == doctest::Approx(0.5f));
    REQUIRE(vertices[5].y == doctest::Approx(0.0f));
    REQUIRE(vertices[5].z == doctest::Approx(-0.5f));

    REQUIRE(vertices[6].x == doctest::Approx(0.25f));
    REQUIRE(vertices[6].y == doctest::Approx(0.0f));
    REQUIRE(vertices[6].z == doctest::Approx(-1.0f));

    // First clipped triangle
    REQUIRE(out_attrs[0].uv[0].x == doctest::Approx(0.25f)); // ab
    REQUIRE(out_attrs[0].uv[0].y == doctest::Approx(0.5f));

    REQUIRE(out_attrs[0].uv[1].x == doctest::Approx(0.0f)); // b
    REQUIRE(out_attrs[0].uv[1].y == doctest::Approx(1.0f));

    REQUIRE(out_attrs[0].uv[2].x == doctest::Approx(1.0f)); // c
    REQUIRE(out_attrs[0].uv[2].y == doctest::Approx(1.0f));

    // Second clipped triangle
    REQUIRE(out_attrs[1].uv[0].x == doctest::Approx(0.75f)); // ac
    REQUIRE(out_attrs[1].uv[0].y == doctest::Approx(0.5f));

    REQUIRE(out_attrs[1].uv[1].x == doctest::Approx(0.25f)); // ab
    REQUIRE(out_attrs[1].uv[1].y == doctest::Approx(0.5f));

    REQUIRE(out_attrs[1].uv[2].x == doctest::Approx(1.0f)); // c
    REQUIRE(out_attrs[1].uv[2].y == doctest::Approx(1.0f));
}

TEST_CASE_FIXTURE(SingleArenaFixture, "clip_triangles_against_z_plane_with_two_vertices_out") {
    List<vec4> vertices = List<vec4>::create(6, arena);
    vertices.push(vec4(0.0f, 0.0f, -0.5f, 1.0f));  // a
    vertices.push(vec4(0.5f, 0.0f, -1.5f, 1.0f));  // b
    vertices.push(vec4(-0.5f, 0.0f, -1.5f, 1.0f)); // c

    Array<ivec3> indices = Array<ivec3>::create(1, arena);
    indices[0] = ivec3(0, 1, 2);

    List<ivec3> out_indices = List<ivec3>::create(1, arena);

    Array<TriangleAttribute> attrs = Array<TriangleAttribute>::create(1, arena);
    attrs[0].uv = {
        vec2(0.5f, 1.0f), // a
        vec2(1.0f, 0.0f), // b
        vec2(0.0f, 0.0f), // c
    };

    List<TriangleAttribute> out_attrs = List<TriangleAttribute>::create(1, arena);

    clip_triangle_against_plane(vertices, indices, //
        out_indices,                               //
        attrs, out_attrs,                          //
        PlaneIdx_Z, PlaneDirection_Forward);

    REQUIRE(vertices[3].x == doctest::Approx(0.0f));
    REQUIRE(vertices[3].y == doctest::Approx(0.0f));
    REQUIRE(vertices[3].z == doctest::Approx(-0.5f));

    REQUIRE(vertices[4].x == doctest::Approx(0.25f));
    REQUIRE(vertices[4].y == doctest::Approx(0.0f));
    REQUIRE(vertices[4].z == doctest::Approx(-1.0f));

    REQUIRE(vertices[5].x == doctest::Approx(-0.25f));
    REQUIRE(vertices[5].y == doctest::Approx(0.0f));
    REQUIRE(vertices[5].z == doctest::Approx(-1.0f));

    // First clipped triangle
    REQUIRE(out_attrs[0].uv[0].x == doctest::Approx(0.5f)); // a
    REQUIRE(out_attrs[0].uv[0].y == doctest::Approx(1.0f));

    REQUIRE(out_attrs[0].uv[1].x == doctest::Approx(0.75f)); // ab
    REQUIRE(out_attrs[0].uv[1].y == doctest::Approx(0.5f));

    REQUIRE(out_attrs[0].uv[2].x == doctest::Approx(0.25f)); // ac
    REQUIRE(out_attrs[0].uv[2].y == doctest::Approx(0.5f));
}

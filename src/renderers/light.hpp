#pragma once

#include "math/vec4.hpp"
#include <core/stack_list.hpp>

enum LightKind : i32 {
    LightKind__Point = 0,
    LightKind__Ambient,
    LightKind__Directional,
};

struct Light {
    LightKind kind;
    // s_spec and s_diff
    vec4 color;
    f32 I;
    union {
        struct {
            vec3 P;
        } point = {};

        struct {
            vec3 L;
        } directional;

        struct {
        } ambient;
    };
};

auto inline PointLight(vec4 color, vec3 P, f32 I) -> Light {
    return Light{
        .kind = LightKind__Point, //
        .color = color,           //
        .I = I,                   //
        .point = { .P = P }       //
    };
}

auto inline DirectionalLight(vec4 color, vec3 L, f32 I) -> Light {
    return Light{
        .kind = LightKind__Directional, //
        .color = color,                 //
        .I = I,                         //
        .directional = { .L = L }       //
    };
}

auto inline AmbientLight(vec4 color, f32 I) -> Light {
    return Light{
        .kind = LightKind__Ambient, //
        .color = color,             //
        .I = I,                     //
        .ambient = {}               //
    };
}

struct Material {
    // Ambient = diffuse, which we get from the texture map
    f32 gls; // gloss / shininess
    vec4 specular;
    vec4 diffuse;
    vec4 ambient;
    vec4 emission;
};

#pragma once

#include "math/vec4.hpp"
#include <core/stack_list.hpp>

enum LightKind : i32 {
    LightKind__Point = 0,
    LightKind__Ambient,
    LightKind__Directional,
    LightKind__Spot,
};

struct Light {
    LightKind kind;
    // s_spec and s_diff
    vec4 color;
    f32 d_min;
    f32 d_max;
    union {
        struct {
            vec3 P;
        } point = {};

        struct {
            vec3 L;
        } directional;

        struct {
            vec3 P;
            vec3 L;
            f32 angle;
        } spot;
        struct {
        } ambient;
    };
};

auto inline PointLight(vec4 color, vec3 P, f32 d_max) -> Light {
    return Light{
        .kind = LightKind__Point, //
        .color = color,           //
        .d_min = 3.0f,            //
        .d_max = d_max,           //
        .point = { .P = P }       //
    };
}

auto inline DirectionalLight(vec4 color, vec3 L, f32 d_max) -> Light {
    return Light{
        .kind = LightKind__Directional, //
        .color = color,                 //
        .d_min = 1.0f,                  //
        .d_max = d_max,                 //
        .directional = { .L = L }       //
    };
}

auto inline AmbientLight(vec4 color, f32 d_max) -> Light {
    return Light{
        .kind = LightKind__Ambient, //
        .color = color,             //
        .d_min = 1.0f,              //
        .d_max = d_max,             //
        .ambient = {}               //
    };
}

auto inline SpotLight(vec4 color, vec3 P, vec3 L, f32 A, f32 d_max) -> Light {
    return Light{
        .kind = LightKind__Spot,                    //
        .color = color,                             //
        .d_min = 5.0f,                              //
        .d_max = d_max,                             //
        .spot = { .P = P, .L = L, .angle = cos(A) } //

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

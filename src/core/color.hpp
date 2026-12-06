#pragma once

#include <platform/platform.hpp>

#include "math/math.hpp"
#include "math/vec4.hpp"
#include "platform/types.hpp"

/// @brief: Normalized color to u32
auto inline pack_color_8x4(vec4 color) -> u32 {
    u32 c = (round_f32_to_i32(color.a * 255.0f) << 24) //
        | (round_f32_to_i32(color.r * 255.0f) << 16)   //
        | (round_f32_to_i32(color.g * 255.0f) << 8)    //
        | (round_f32_to_i32(color.b * 255.0f));        //

    return c;
}

auto inline pack_color_8x4(u8 r, u8 g, u8 b, u8 a) -> u32 {
    return a << 24 | r << 16   | g << 8   | b << 0;
}

inline auto unpack4x8(u32 packed) -> vec4 {
    vec4 result = {
        (f32)((packed >> 24) & 0xFF), //
        (f32)((packed >> 16) & 0xFF),  //
        (f32)((packed >> 8) & 0xFF),  //
        (f32)((packed >> 0) & 0xFF)  //
    };
    return result;
}

const u32 LUT_ENTRY_COUNT = 256;
constexpr f32 srgb255_to_linear_lut[LUT_ENTRY_COUNT] = { 0.000000000f, 0.000303527f, 0.000607054f, 0.000910581f,
    0.001214108f, 0.001517635f, 0.001821162f, 0.002124689f, 0.002428216f, 0.002731743f, 0.003035270f, 0.003346536f,
    0.003676507f, 0.004024717f, 0.004391442f, 0.004776953f, 0.005181517f, 0.005605392f, 0.006048833f, 0.006512091f,
    0.006995410f, 0.007499032f, 0.008023193f, 0.008568126f, 0.009134059f, 0.009721217f, 0.010329823f, 0.010960094f,
    0.011612245f, 0.012286488f, 0.012983032f, 0.013702083f, 0.014443844f, 0.015208514f, 0.015996293f, 0.016807376f,
    0.017641954f, 0.018500220f, 0.019382361f, 0.020288563f, 0.021219010f, 0.022173885f, 0.023153366f, 0.024157632f,
    0.025186860f, 0.026241222f, 0.027320892f, 0.028426040f, 0.029556834f, 0.030713444f, 0.031896033f, 0.033104767f,
    0.034339807f, 0.035601315f, 0.036889450f, 0.038204372f, 0.039546235f, 0.040915197f, 0.042311411f, 0.043735029f,
    0.045186204f, 0.046665086f, 0.048171824f, 0.049706566f, 0.051269458f, 0.052860647f, 0.054480276f, 0.056128490f,
    0.057805430f, 0.059511238f, 0.061246054f, 0.063010018f, 0.064803267f, 0.066625939f, 0.068478170f, 0.070360096f,
    0.072271851f, 0.074213568f, 0.076185381f, 0.078187422f, 0.080219820f, 0.082282707f, 0.084376212f, 0.086500462f,
    0.088655586f, 0.090841711f, 0.093058963f, 0.095307467f, 0.097587347f, 0.099898728f, 0.102241733f, 0.104616484f,
    0.107023103f, 0.109461711f, 0.111932428f, 0.114435374f, 0.116970668f, 0.119538428f, 0.122138772f, 0.124771818f,
    0.127437680f, 0.130136477f, 0.132868322f, 0.135633330f, 0.138431615f, 0.141263291f, 0.144128471f, 0.147027266f,
    0.149959790f, 0.152926152f, 0.155926464f, 0.158960835f, 0.162029376f, 0.165132195f, 0.168269400f, 0.171441101f,
    0.174647404f, 0.177888416f, 0.181164244f, 0.184474995f, 0.187820772f, 0.191201683f, 0.194617830f, 0.198069320f,
    0.201556254f, 0.205078736f, 0.208636870f, 0.212230757f, 0.215860500f, 0.219526200f, 0.223227957f, 0.226965874f,
    0.230740049f, 0.234550582f, 0.238397574f, 0.242281122f, 0.246201327f, 0.250158285f, 0.254152094f, 0.258182853f,
    0.262250658f, 0.266355605f, 0.270497791f, 0.274677312f, 0.278894263f, 0.283148740f, 0.287440838f, 0.291770650f,
    0.296138271f, 0.300543794f, 0.304987314f, 0.309468923f, 0.313988713f, 0.318546778f, 0.323143209f, 0.327778098f,
    0.332451536f, 0.337163615f, 0.341914425f, 0.346704056f, 0.351532600f, 0.356400144f, 0.361306780f, 0.366252596f,
    0.371237680f, 0.376262123f, 0.381326011f, 0.386429434f, 0.391572478f, 0.396755231f, 0.401977780f, 0.407240212f,
    0.412542613f, 0.417885071f, 0.423267670f, 0.428690497f, 0.434153636f, 0.439657174f, 0.445201195f, 0.450785783f,
    0.456411023f, 0.462077000f, 0.467783796f, 0.473531496f, 0.479320183f, 0.485149940f, 0.491020850f, 0.496932995f,
    0.502886458f, 0.508881321f, 0.514917665f, 0.520995573f, 0.527115126f, 0.533276404f, 0.539479489f, 0.545724461f,
    0.552011402f, 0.558340390f, 0.564711506f, 0.571124829f, 0.577580440f, 0.584078418f, 0.590618841f, 0.597201788f,
    0.603827339f, 0.610495571f, 0.617206562f, 0.623960392f, 0.630757136f, 0.637596874f, 0.644479682f, 0.651405637f,
    0.658374817f, 0.665387298f, 0.672443157f, 0.679542470f, 0.686685312f, 0.693871761f, 0.701101892f, 0.708375780f,
    0.715693501f, 0.723055129f, 0.730460740f, 0.737910409f, 0.745404210f, 0.752942217f, 0.760524505f, 0.768151147f,
    0.775822218f, 0.783537792f, 0.791297940f, 0.799102738f, 0.806952258f, 0.814846572f, 0.822785754f, 0.830769877f,
    0.838799012f, 0.846873232f, 0.854992608f, 0.863157213f, 0.871367119f, 0.879622397f, 0.887923118f, 0.896269353f,
    0.904661174f, 0.913098652f, 0.921581856f, 0.930110858f, 0.938685728f, 0.947306537f, 0.955973353f, 0.964686248f,
    0.973445290f, 0.982250550f, 0.991102097f, 1.000000000f };

constexpr u32 linear1_to_srgb255_lut[LUT_ENTRY_COUNT] = { 0, 13, 22, 28, 34, 38, 42, 46, 50, 53, 56, 59, 61, 64, 66, 69,
    71, 73, 75, 77, 79, 81, 83, 85, 86, 88, 90, 92, 93, 95, 96, 98, 99, 101, 102, 104, 105, 106, 108, 109, 110, 112, 113,
    114, 115, 117, 118, 119, 120, 121, 122, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138,
    139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 148, 149, 150, 151, 152, 153, 154, 155, 155, 156, 157, 158, 159,
    159, 160, 161, 162, 163, 163, 164, 165, 166, 167, 167, 168, 169, 170, 170, 171, 172, 173, 173, 174, 175, 175, 176, 177,
    178, 178, 179, 180, 180, 181, 182, 182, 183, 184, 185, 185, 186, 187, 187, 188, 189, 189, 190, 190, 191, 192, 192, 193,
    194, 194, 195, 196, 196, 197, 197, 198, 199, 199, 200, 200, 201, 202, 202, 203, 203, 204, 205, 205, 206, 206, 207, 208,
    208, 209, 209, 210, 210, 211, 212, 212, 213, 213, 214, 214, 215, 215, 216, 216, 217, 218, 218, 219, 219, 220, 220, 221,
    221, 222, 222, 223, 223, 224, 224, 225, 226, 226, 227, 227, 228, 228, 229, 229, 230, 230, 231, 231, 232, 232, 233, 233,
    234, 234, 235, 235, 236, 236, 237, 237, 238, 238, 238, 239, 239, 240, 240, 241, 241, 242, 242, 243, 243, 244, 244, 245,
    245, 246, 246, 246, 247, 247, 248, 248, 249, 249, 250, 250, 251, 251, 251, 252, 252, 253, 253, 254, 254, 255, 255 };

inline auto srgb_to_linear1_lookup(f32 channel) -> f32 {
    Assert(channel >= 0.0f && channel <= 1.0f);
    i32 index = (i32)(channel * 255.0f);
    return srgb255_to_linear_lut[index];
}

inline auto linear1_to_srgb255_lookup(f32 linear1) -> u32 {
    Assert(linear1 >= 0.0f && linear1 <= 1.0f);
    i32 index = (i32)(linear1 * 255.0f);
    return linear1_to_srgb255_lut[index];
}

inline vec4 srgb_to_linear1(vec4 color) {
    vec4 result = {};

    result.r = srgb_to_linear1_lookup(color.r);
    result.g = srgb_to_linear1_lookup(color.g);
    result.b = srgb_to_linear1_lookup(color.b);
    result.a = color.a;

    return result;
}

inline auto unpack4x8_srgb255_to_linear1(u32 packed) -> vec4 {
    u8 r = (packed >> 16) & 0xFF;
    u8 g = (packed >> 8) & 0xFF;
    u8 b = (packed >> 0) & 0xFF;
    u8 a = (packed >> 24) & 0xFF;

    vec4 result;

    result.r = srgb255_to_linear_lut[r];
    result.g = srgb255_to_linear_lut[g];
    result.b = srgb255_to_linear_lut[b];
    result.a = (f32)a / 255.0f;
    return result;
}

inline auto linear1_to_packed8x4_srgb255(vec4 color) -> u32 {
    // NOTE: Not clamping miight be dangerous here
    color.r = clamp(color.r, 0.0f, 1.0f);
    color.g = clamp(color.g, 0.0f, 1.0f);
    color.b = clamp(color.b, 0.0f, 1.0f);
    color.a = clamp(color.a, 0.0f, 1.0f);
    u32 r_idx = (u32)(color.r * 255.0f + 0.5f);
    u32 g_idx = (u32)(color.g * 255.0f + 0.5f);
    u32 b_idx = (u32)(color.b * 255.0f + 0.5f);
    u32 a = (u32)(color.a * 255.0f + 0.5f);
    u32 result =                              //
        a << 24 |                             //
        linear1_to_srgb255_lut[r_idx] << 16 | //
        linear1_to_srgb255_lut[g_idx] << 8 |  //
        linear1_to_srgb255_lut[b_idx] << 0;

    return result;
}

inline auto color_with_intensitity(f32 I, vec4 color) -> vec4 {
   return { color.r * I, color.g * I, color.b * I, color.a};
}

global_variable const i32 Global_Color_Palette_Count = 32;
global_variable StackArray<vec4, Global_Color_Palette_Count> global_color_palette = {
    vec4(0.902f, 0.098f, 0.294f, 1.0f), // vivid red
    vec4(0.235f, 0.706f, 0.294f, 1.0f), // green
    vec4(1.000f, 0.882f, 0.098f, 1.0f), // yellow
    vec4(0.000f, 0.510f, 0.784f, 1.0f), // blue
    vec4(0.961f, 0.510f, 0.188f, 1.0f), // orange
    vec4(0.569f, 0.118f, 0.706f, 1.0f), // purple
    vec4(0.275f, 0.941f, 0.941f, 1.0f), // cyan
    vec4(0.941f, 0.196f, 0.902f, 1.0f), // magenta
    vec4(0.824f, 0.961f, 0.235f, 1.0f), // lime
    vec4(0.980f, 0.745f, 0.831f, 1.0f), // pink
    vec4(0.000f, 0.502f, 0.502f, 1.0f), // teal
    vec4(0.863f, 0.745f, 1.000f, 1.0f), // lavender
    vec4(0.667f, 0.431f, 0.157f, 1.0f), // brown
    vec4(1.000f, 0.980f, 0.784f, 1.0f), // beige
    vec4(0.502f, 0.000f, 0.000f, 1.0f), // maroon
    vec4(0.667f, 1.000f, 0.765f, 1.0f), // mint

    vec4(0.502f, 0.502f, 0.000f, 1.0f), // olive
    vec4(1.000f, 0.843f, 0.706f, 1.0f), // apricot
    vec4(0.000f, 0.000f, 0.502f, 1.0f), // navy
    vec4(1.000f, 0.882f, 0.706f, 1.0f), // peach
    vec4(0.000f, 1.000f, 0.000f, 1.0f), // bright green
    vec4(1.000f, 0.627f, 0.478f, 1.0f), // salmon
    vec4(0.000f, 1.000f, 1.000f, 1.0f), // aqua
    vec4(0.729f, 0.333f, 0.827f, 1.0f), // medium purple
    vec4(1.000f, 0.388f, 0.278f, 1.0f), // tomato
    vec4(0.604f, 0.804f, 0.196f, 1.0f), // yellow green
    vec4(0.282f, 0.239f, 0.545f, 1.0f), // slate blue
    vec4(1.000f, 0.549f, 0.000f, 1.0f), // dark orange
    vec4(0.251f, 0.878f, 0.816f, 1.0f), // turquoise
    vec4(0.780f, 0.082f, 0.522f, 1.0f), // medium violet red
    vec4(0.529f, 0.808f, 0.922f, 1.0f), // sky blue
    vec4(1.000f, 1.000f, 1.000f, 1.0f), // white
};

global_variable const vec4 EMPTY_COLOR = vec4(0.0, 0.0, 0.0, 0.0);
global_variable const vec4 WHITE = vec4(1.0, 1.0, 1.0, 1.0);
global_variable const vec4 GREY = vec4(0.5, 0.5, 0.5, 1.0);
global_variable const vec4 BLACK = vec4(0.0, 0.0, 0.0, 1.0);
global_variable const vec4 RED = vec4(1.0, 0.0, 0.0, 1.0);
global_variable const vec4 GREEN = vec4(0.0, 1.0, 0.0, 1.0);
global_variable const vec4 BLUE = vec4(0.0, 0.0, 1.0, 1.0);
global_variable const vec4 YELLOW = vec4(1.0, 1.0, 0.0, 1.0);
global_variable const vec4 LIGHT_YELLOW = vec4(1.0f, 1.0f, 224.0f/255.0f, 1.0);
global_variable const vec4 PURPLE = vec4(0.5, 0.0, 0.5, 1.0);
global_variable const vec4 CYAN = vec4(0.0, 1.0, 1.0, 1.0);
global_variable const vec4 REALLY_DARK_GREY = vec4(0.267f, 0.267f, 0.267f, 1.0f);
global_variable const vec4 DARK_GREY = vec4(0.467f, 0.467f, 0.467f, 1.0f);
global_variable const vec4 MEDIUM_GREY = vec4(0.667f, 0.667f, 0.667f, 1.0f);
global_variable const vec4 LIGHT_GREY = vec4(0.922f, 0.922f, 0.922f, 1.0f);
global_variable const vec4 MAGNETA = vec4(1.0f, 0.0f, 1.0f, 1.0f);
global_variable const vec4 STEEL = vec4(0.56f, 0.57f, 0.58f, 1.0f);
global_variable const vec4 GOLD = vec4(1.0f, 0.77f, 0.34f, 1.0f);

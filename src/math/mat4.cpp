#include "platform/platform.hpp"
#include <cmath>

#include <math/mat4.hpp>

// clang-format off

bool operator==(const mat4& a, const mat4& b) {
    for (int i = 0; i < 16; ++i) {
        if (fabsf(a.v[i] - b.v[i]) > MAT4_EPSILON) {
            return false;
        }
    }
    return true;
}

bool operator!=(const mat4& a, const mat4& b) {
    return !(a == b);
}

mat4 operator*(const mat4& m, float f) {
    return mat4(
            m.xx * f, m.xy * f, m.xz * f, m.xw * f,
            m.yx * f, m.yy * f, m.yz * f, m.yw * f,
            m.zx * f, m.zy * f, m.zz * f, m.zw * f,
            m.tx * f, m.ty * f, m.tz * f, m.tw * f
    );
}

mat4 operator+(const mat4& a, const mat4& b) {
    return mat4(
            a.xx + b.xx, a.xy + b.xy, a.xz + b.xz, a.xw + b.xw,
            a.yx + b.yx, a.yy + b.yy, a.yz + b.yz, a.yw + b.yw,
            a.zx + b.zx, a.zy + b.zy, a.zz + b.zz, a.zw + b.zw,
            a.tx + b.tx, a.ty + b.ty, a.tz + b.tz, a.tw + b.tw
    );
}

#define M4D(aRow, bCol) \
    a.v[aRow * 4 + 0] * b.v[0 * 4 + bCol] + \
    a.v[aRow * 4 + 1] * b.v[1 * 4 + bCol] + \
    a.v[aRow * 4 + 2] * b.v[2 * 4 + bCol] + \
    a.v[aRow * 4 + 3] * b.v[3 * 4 + bCol]

mat4 operator*(const mat4& a, const mat4& b) {
    return mat4(
            M4D(0, 0), M4D(0, 1), M4D(0, 2), M4D(0, 3), // Row 0
            M4D(1, 0), M4D(1, 1), M4D(1, 2), M4D(1, 3), // Row 1
            M4D(2, 0), M4D(2, 1), M4D(2, 2), M4D(2, 3), // Row 2
            M4D(3, 0), M4D(3, 1), M4D(3, 2), M4D(3, 3)  // Row 3
    );
}

#define M4V4D(mCol, x, y, z, w) \
    x * m.v[0 * 4 + mCol] + \
    y * m.v[1 * 4 + mCol] + \
    z * m.v[2 * 4 + mCol] + \
    w * m.v[3 * 4 + mCol]

vec4 operator*(const vec4 &v, const mat4& m) {
    return vec4(
            M4V4D(0, v.x, v.y, v.z, v.w),
            M4V4D(1, v.x, v.y, v.z, v.w),
            M4V4D(2, v.x, v.y, v.z, v.w),
            M4V4D(3, v.x, v.y, v.z, v.w)
    );
}

#define M4SWAP(x, y) \
    {float t = x; x = y; y = t; }

void transpose(mat4& m) {
    M4SWAP(m.yx, m.xy);
    M4SWAP(m.zx, m.xz);
    M4SWAP(m.tx, m.xw);
    M4SWAP(m.zy, m.yz);
    M4SWAP(m.ty, m.yw);
    M4SWAP(m.tz, m.zw);
}

mat4 transposed(const mat4& m) {
    return mat4(
            m.xx, m.yx, m.zx, m.tx,
            m.xy, m.yy, m.zy, m.ty,
            m.xz, m.yz, m.zz, m.tz,
            m.xw, m.yw, m.zw, m.tw
    );
}

#define M4_3X3MINOR(c0, c1, c2, r0, r1, r2) \
    (m.v[c0 * 4 + r0] * (m.v[c1 * 4 + r1] * m.v[c2 * 4 + r2] - m.v[c1 * 4 + r2] * m.v[c2 * 4 + r1]) - \
     m.v[c1 * 4 + r0] * (m.v[c0 * 4 + r1] * m.v[c2 * 4 + r2] - m.v[c0 * 4 + r2] * m.v[c2 * 4 + r1]) + \
     m.v[c2 * 4 + r0] * (m.v[c0 * 4 + r1] * m.v[c1 * 4 + r2] - m.v[c0 * 4 + r2] * m.v[c1 * 4 + r1]))

float determinant(const mat4& m) {
    return  m.v[0] * M4_3X3MINOR(1, 2, 3, 1, 2, 3)
            - m.v[4] * M4_3X3MINOR(0, 2, 3, 1, 2, 3)
            + m.v[8] * M4_3X3MINOR(0, 1, 3, 1, 2, 3)
            - m.v[12] * M4_3X3MINOR(0, 1, 2, 1, 2, 3);
}

mat4 adjugate(const mat4& m) {
    // Cofactor(M[i, j]) = Minor(M[i, j]] * pow(-1, i + j)
    mat4 cofactor;

    cofactor.v[0] = M4_3X3MINOR(1, 2, 3, 1, 2, 3);
    cofactor.v[1] = -M4_3X3MINOR(1, 2, 3, 0, 2, 3);
    cofactor.v[2] = M4_3X3MINOR(1, 2, 3, 0, 1, 3);
    cofactor.v[3] = -M4_3X3MINOR(1, 2, 3, 0, 1, 2);

    cofactor.v[4] = -M4_3X3MINOR(0, 2, 3, 1, 2, 3);
    cofactor.v[5] = M4_3X3MINOR(0, 2, 3, 0, 2, 3);
    cofactor.v[6] = -M4_3X3MINOR(0, 2, 3, 0, 1, 3);
    cofactor.v[7] = M4_3X3MINOR(0, 2, 3, 0, 1, 2);

    cofactor.v[8] = M4_3X3MINOR(0, 1, 3, 1, 2, 3);
    cofactor.v[9] = -M4_3X3MINOR(0, 1, 3, 0, 2, 3);
    cofactor.v[10] = M4_3X3MINOR(0, 1, 3, 0, 1, 3);
    cofactor.v[11] = -M4_3X3MINOR(0, 1, 3, 0, 1, 2);

    cofactor.v[12] = -M4_3X3MINOR(0, 1, 2, 1, 2, 3);
    cofactor.v[13] = M4_3X3MINOR(0, 1, 2, 0, 2, 3);
    cofactor.v[14] = -M4_3X3MINOR(0, 1, 2, 0, 1, 3);
    cofactor.v[15] = M4_3X3MINOR(0, 1, 2, 0, 1, 2);

    return transposed(cofactor);
}

mat4 inverse(const mat4& m) {
    float det = determinant(m);

    if (det == 0.0f) { // Epsilon check would need to be REALLY small
        printf("WARNING: Trying to invert a matrix with zero determinant\n");
        return mat4();
    }
    mat4 adj = adjugate(m);

    return adj * (1.0f / det);
}

void invert(mat4& m) {
    float det = determinant(m);

    if (det == 0.0f) {
        printf("WARNING: Trying to invert a matrix with zero determinant\n");
        m = mat4_identity();
        return;
    }

    m = adjugate(m) * (1.0f / det);
}

mat4 frustum(float l, float r, float b, float t, float n, float f) {
    if (l == r || t == b || n == f) {
        printf("WARNING: Trying to create invalid frustum\n");
        return mat4(); // Error
    }
    return mat4(
            (2.0f * n) / (r - l), 0, 0, 0,
            0, (2.0f * n) / (t - b), 0, 0,
            (r + l) / (r - l), (t + b) / (t - b), ((f + n)) / (f - n), 1,
            0, 0, (-2 * f * n) / (f - n), 0
    );
}

// mat4 perspective(float fov, float aspect, float znear, float zfar) {
//     float ymax = znear * tanf(fov * 3.14159265359f / 360.0f);
//     float xmax = ymax * aspect;
//
//     return frustum(-xmax, xmax, -ymax, ymax, znear, zfar);
// }

mat4 perspective(float vertical_fov_degree, float aspect_ratio, float znear, float zfar) {
    f32 fov_radians = vertical_fov_degree * (PI / 180.0f);

    f32 zoom_y = 1.0f/tanf(fov_radians/2);
    f32 zoom_x =  zoom_y / aspect_ratio;

    f32 n = znear;
    f32 f = zfar;

    return mat4(
        // clang-format off
            zoom_x,      0,                      0, 0,
                 0, zoom_y,                      0, 0,
                 0,      0,      (f + n) / (f - n), 1,
                 0,      0, (-2 * f * n) / (f - n), 0

        // clang-format on
    );
}

mat4 create_ortho(float l, float r, float b, float t, float n, float f) {
    if (l == r || t == b || n == f) {
        return mat4(); // Error
    }
    return mat4(                                                            //
        2.0f / (r - l), 0, 0, 0,                                            //
        0, 2.0f / (t - b), 0, 0,                                            //
        0, 0, -2.0f / (f - n), 0,                                           //
        -((r + l) / (r - l)), -((t + b) / (t - b)), -((f + n) / (f - n)), 1 //
    );
}

mat4 lookAt(const vec3& position, const vec3& target, const vec3& up) {
    vec3 f = normalized(target - position); // forward
    vec3 r = normalized(cross(up, f));      // Right
    if (r == vec3(0, 0, 0)) {
        return mat4_identity(); // Error
    }
    vec3 upp = normalized(cross(f, r));
    vec3 t = vec3(-dot(r, position), -dot(upp, position), -dot(f, position));

    mat4 result = mat4(         //
        r.x, r.y, r.z, 0,       //
        upp.x, upp.y, upp.z, 0, //
        f.x, f.y, f.z, 0,       //
        t.x, t.y, t.z, 1        //
    );
    return mat4(            //
        r.x, upp.x, f.x, 0, //
        r.y, upp.y, f.y, 0, //
        r.z, upp.z, f.z, 0, //
        t.x, t.y, t.z, 1    //
    );

    // return transposed(result);
    // return result;
}

auto identity() -> mat4 {
    return mat4(
        // Transpose upper 3x3 matrix to invert it
        1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0);
}

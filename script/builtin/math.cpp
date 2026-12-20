// Copyright (C) 2020-2026 Sami Väisänen
// Copyright (C) 2020-2026 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#include "config.h"

#ifndef GLM_ENABLE_EXPERIMENTAL
#  define GLM_ENABLE_EXPERIMENTAL
#endif

#include "warnpush.h"
#  include <glm/glm.hpp>
#  include <glm/gtc/matrix_transform.hpp>
#  include <glm/gtc/quaternion.hpp>
#  include <glm/gtx/matrix_decompose.hpp>
#  include <glm/gtx/matrix_transform_2d.hpp>
#include "warnpop.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "script/builtin/math.h"
#include "script/native.h"

// (the macros of the windows headers get in the way of the functions)
#undef MIN
#undef min
#undef MAX
#undef max
#undef near
#undef far

namespace script
{
namespace
{
// The functions of the library. Most of them are also instructions of the VM
// and the compiler uses the instruction, the function is the definition of what the instruction
// does (the tests compare them) and it gives the types.

template<typename T> T Sin(T x)   { return std::sin(x); }
template<typename T> T Cos(T x)   { return std::cos(x); }
template<typename T> T Tan(T x)   { return std::tan(x); }
template<typename T> T Asin(T x)  { return std::asin(x); }
template<typename T> T Acos(T x)  { return std::acos(x); }
template<typename T> T Exp(T x)   { return std::exp(x); }
template<typename T> T Log(T x)   { return std::log(x); }
template<typename T> T Sqrt(T x)  { return std::sqrt(x); }
template<typename T> T Floor(T x) { return std::floor(x); }
template<typename T> T Ceil(T x)  { return std::ceil(x); }
// (the half way cases go away from zero)
template<typename T> T Round(T x) { return std::round(x); }
template<typename T> T Abs(T x)   { return std::fabs(x); }
template<typename T> T Atan2(T y, T x) { return std::atan2(y, x); }
template<typename T> T Fmod(T x, T y)  { return std::fmod(x, y); }
template<typename T> T Pow(T x, T y)   { return std::pow(x, y); }
template<typename T> T Min(T x, T y)   { return std::min(x, y); }
template<typename T> T Max(T x, T y)   { return std::max(x, y); }

int32_t AbsInt(int32_t x)
{ return x < 0 ? static_cast<int32_t>(0u - static_cast<uint32_t>(x)) : x; }
int32_t MinInt(int32_t x, int32_t y)    { return std::min(x, y); }
int32_t MaxInt(int32_t x, int32_t y)    { return std::max(x, y); }
uint32_t AbsUnsigned(uint32_t x)        { return x; }
uint32_t MinUnsigned(uint32_t x, uint32_t y) { return std::min(x, y); }
uint32_t MaxUnsigned(uint32_t x, uint32_t y) { return std::max(x, y); }

// vectors
template<typename V> float Dot(const V& a, const V& b) { return glm::dot(a, b); }
template<typename V> float Length(const V& v)          { return glm::length(v); }
template<typename V> V Normalize(const V& v)           { return glm::normalize(v); }
glm::vec3 Cross(const glm::vec3& a, const glm::vec3& b) { return glm::cross(a, b); }
// the linear interpolation: a at t = 0 and b at t = 1 (t is not limited to 0 ... 1)
template<typename V> V Lerp(const V& a, const V& b, float t) { return glm::mix(a, b, t); }

// matrices
template<typename M> M Transpose(const M& m)   { return glm::transpose(m); }
template<typename M> M Inverse(const M& m)     { return glm::inverse(m); }
template<typename M> float Determinant(const M& m) { return glm::determinant(m); }

// The transforms. The angles are in radians, like everywhere in the language. The matrix that
// comes first is the one that the transform is applied to (m * transform), like in glm.
glm::mat4 Translate4(const glm::mat4& m, const glm::vec3& v) { return glm::translate(m, v); }
glm::mat4 Scale4(const glm::mat4& m, const glm::vec3& v)     { return glm::scale(m, v); }
glm::mat4 Rotate4(const glm::mat4& m, float angle, const glm::vec3& axis) { return glm::rotate(m, angle, axis); }
// (a 2D transform: a matrix of 3 x 3 that works on the points of the plane, (x, y, 1))
glm::mat3 Translate3(const glm::mat3& m, const glm::vec2& v) { return glm::translate(m, v); }
glm::mat3 Scale3(const glm::mat3& m, const glm::vec2& v)     { return glm::scale(m, v); }
glm::mat3 Rotate3(const glm::mat3& m, float angle)           { return glm::rotate(m, angle); }

glm::mat4 Ortho4(float left, float right, float bottom, float top)
{ return glm::ortho(left, right, bottom, top); }
glm::mat4 Ortho6(float left, float right, float bottom, float top, float z_near, float z_far)
{ return glm::ortho(left, right, bottom, top, z_near, z_far); }
glm::mat4 Perspective(float fovy, float aspect, float z_near, float z_far)
{
    // (glm asserts on this, a script must not be able to do that)
    if (aspect == 0.0f)
        RaiseError("the aspect ratio is zero");
    return glm::perspective(fovy, aspect, z_near, z_far);
}

// The parts of a transform matrix. The language has no values that have parts so this is a
// type of the host: a script has a Decomposition that it reads the fields of.
struct Decomposition {
    glm::vec3 translation {0.0f};
    glm::vec3 scaling     {1.0f};
    // the rotation as a matrix, there are no quaternions in the language
    glm::mat3 rotation    {1.0f};
    glm::vec3 skew        {0.0f};
    glm::vec4 perspective {0.0f, 0.0f, 0.0f, 1.0f};
    // false when the matrix cannot be taken apart (it's not a transform)
    bool ok = false;

    glm::vec3 GetTranslation() const { return translation; }
    glm::vec3 GetScaling() const     { return scaling; }
    glm::mat3 GetRotation() const    { return rotation; }
    glm::vec3 GetSkew() const        { return skew; }
    glm::vec4 GetPerspective() const { return perspective; }
    bool GetOk() const               { return ok; }
};

Decomposition Decompose(const glm::mat4& m)
{
    Decomposition d;
    glm::quat orientation;
    d.ok = glm::decompose(m, d.scaling, orientation, d.translation, d.skew, d.perspective);
    if (!d.ok)
        return Decomposition();
    d.rotation = glm::mat3_cast(orientation);
    return d;
}
} // namespace

void BindMathLibrary(Registry& registry)
{
    registry.BindConstant("math", "pi", 3.14159265358979323846);

    #define MATH_PAIR(name, Func, OpF, OpD)                                                   \
        registry.BindFunction<&Func<float>>("math", name, Op::OpF);                           \
        registry.BindFunction<&Func<double>>("math", name, Op::OpD)

    MATH_PAIR("sin",   Sin,   SIN_F,   SIN_D);
    MATH_PAIR("cos",   Cos,   COS_F,   COS_D);
    MATH_PAIR("tan",   Tan,   TAN_F,   TAN_D);
    MATH_PAIR("asin",  Asin,  ASIN_F,  ASIN_D);
    MATH_PAIR("acos",  Acos,  ACOS_F,  ACOS_D);
    MATH_PAIR("exp",   Exp,   EXP_F,   EXP_D);
    MATH_PAIR("log",   Log,   LOG_F,   LOG_D);
    MATH_PAIR("sqrt",  Sqrt,  SQRT_F,  SQRT_D);
    MATH_PAIR("floor", Floor, FLOOR_F, FLOOR_D);
    MATH_PAIR("ceil",  Ceil,  CEIL_F,  CEIL_D);
    MATH_PAIR("round", Round, ROUND_F, ROUND_D);
    MATH_PAIR("abs",   Abs,   ABS_F,   ABS_D);
    MATH_PAIR("atan2", Atan2, ATAN2_F, ATAN2_D);
    MATH_PAIR("fmod",  Fmod,  FMOD_F,  FMOD_D);
    MATH_PAIR("pow",   Pow,   POW_F,   POW_D);
    MATH_PAIR("min",   Min,   MIN_F,   MIN_D);
    MATH_PAIR("max",   Max,   MAX_F,   MAX_D);
    #undef MATH_PAIR

    registry.BindFunction<&AbsInt>("math", "abs", Op::ABS_I);
    registry.BindFunction<&MinInt>("math", "min", Op::MIN_I);
    registry.BindFunction<&MaxInt>("math", "max", Op::MAX_I);
    // the absolute value of an unsigned is the value
    registry.BindFunction<&AbsUnsigned>("math", "abs", Op::MOV);
    registry.BindFunction<&MinUnsigned>("math", "min", Op::MIN_U);
    registry.BindFunction<&MaxUnsigned>("math", "max", Op::MAX_U);

    registry.BindFunction<&Dot<glm::vec2>>("math", "dot", Op::DOT_V2);
    registry.BindFunction<&Dot<glm::vec3>>("math", "dot", Op::DOT_V3);
    registry.BindFunction<&Dot<glm::vec4>>("math", "dot", Op::DOT_V4);
    registry.BindFunction<&Length<glm::vec2>>("math", "length", Op::LEN_V2);
    registry.BindFunction<&Length<glm::vec3>>("math", "length", Op::LEN_V3);
    registry.BindFunction<&Length<glm::vec4>>("math", "length", Op::LEN_V4);
    registry.BindFunction<&Normalize<glm::vec2>>("math", "normalize", Op::NORM_V2);
    registry.BindFunction<&Normalize<glm::vec3>>("math", "normalize", Op::NORM_V3);
    registry.BindFunction<&Normalize<glm::vec4>>("math", "normalize", Op::NORM_V4);
    registry.BindFunction<&Cross>("math", "cross", Op::CROSS_V3);
    registry.BindFunction<&Lerp<glm::vec2>>("math", "lerp");
    registry.BindFunction<&Lerp<glm::vec3>>("math", "lerp");
    registry.BindFunction<&Lerp<glm::vec4>>("math", "lerp");

    registry.BindFunction<&Transpose<glm::mat2>>("math", "transpose", Op::M_TRANS_2);
    registry.BindFunction<&Transpose<glm::mat3>>("math", "transpose", Op::M_TRANS_3);
    registry.BindFunction<&Transpose<glm::mat4>>("math", "transpose", Op::M_TRANS_4);
    registry.BindFunction<&Inverse<glm::mat2>>("math", "inverse", Op::M_INV_2);
    registry.BindFunction<&Inverse<glm::mat3>>("math", "inverse", Op::M_INV_3);
    registry.BindFunction<&Inverse<glm::mat4>>("math", "inverse", Op::M_INV_4);
    registry.BindFunction<&Determinant<glm::mat2>>("math", "determinant", Op::M_DET_2);
    registry.BindFunction<&Determinant<glm::mat3>>("math", "determinant", Op::M_DET_3);
    registry.BindFunction<&Determinant<glm::mat4>>("math", "determinant", Op::M_DET_4);

    // making transforms
    registry.BindFunction<&Translate4>("math", "translate");
    registry.BindFunction<&Scale4>("math", "scale");
    registry.BindFunction<&Rotate4>("math", "rotate");
    registry.BindFunction<&Translate3>("math", "translate");
    registry.BindFunction<&Scale3>("math", "scale");
    registry.BindFunction<&Rotate3>("math", "rotate");
    registry.BindFunction<&Ortho4>("math", "ortho");
    registry.BindFunction<&Ortho6>("math", "ortho");
    registry.BindFunction<&Perspective>("math", "perspective");

    // taking a transform apart
    registry.BindClass<Decomposition>("Decomposition", Usage::Value, Allocation::Arena);
    registry.BindField<&Decomposition::GetTranslation>("Decomposition.translation");
    registry.BindField<&Decomposition::GetScaling>("Decomposition.scaling");
    registry.BindField<&Decomposition::GetRotation>("Decomposition.rotation");
    registry.BindField<&Decomposition::GetSkew>("Decomposition.skew");
    registry.BindField<&Decomposition::GetPerspective>("Decomposition.perspective");
    registry.BindField<&Decomposition::GetOk>("Decomposition.ok");
    registry.BindFunction<&Decompose>("math", "decompose");
}

} // namespace

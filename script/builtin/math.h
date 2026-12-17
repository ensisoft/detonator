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

#pragma once

namespace script
{
    class Registry;

    // Bind the math library to the registry. The host decides which libraries the
    // scripts have: a script can only use math.max if the host has called this.
    //
    // The library has the functions of the numbers (sin, cos, tan, asin, acos, atan2,
    // exp, log, pow, sqrt, floor, ceil, round, abs, fmod, min, max), the constant pi, the
    // functions of the vectors (dot, cross, length, normalize, lerp) and of the matrices
    // (transpose, inverse, determinant, and making transforms: translate, scale, rotate,
    // ortho, perspective). The numbers are floats or doubles (and the integers for abs,
    // min and max), the vectors and the matrices are the ones of the language. Most of the
    // functions of the numbers, the vectors and the first matrix functions are instructions
    // of the VM, the compiler uses those.
    //
    // math.decompose(m) takes a transform matrix apart: it makes a Decomposition, a class
    // with the fields translation, scaling, rotation (a mat3), skew, perspective and ok. The
    // class is bound by this too.
    void BindMathLibrary(Registry& registry);

} // namespace

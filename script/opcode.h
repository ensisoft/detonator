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

#include <cstdint>

namespace script
{
    // What an instruction operand field (a, b or c) means. This drives the
    // bytecode verifier, the assembler and the disassembler so that there is
    // exactly one description of every instruction.
    enum class Operand : uint8_t {
        // The field is not used. It must be zero.
        None,
        // A register index.
        Reg,
        // The first of 2, 3 or 4 consecutive registers. (a matrix)
        Reg2,
        Reg3,
        Reg4,
        // An index into the program's constant table.
        Const,
        // A signed 16 bit immediate value.
        Imm16,
        // A signed 32 bit immediate that occupies both b and c.
        // (the c field must be declared None).
        Imm32,
        // A vector lane index 0-3.
        Lane,
        // The index of a block of bytes in the program (Program::blobs).
        Blob,
        // A function index in the program.
        Func,
        // The index of a script variable (the script's shared state).
        Global,
        // The index of an imported function (a function of another script) in the
        // program's externals.
        External,
        // The index of a host global (an object that the host provides to the
        // scripts by a name) in the registry.
        HostGlobal,
        // A native function index in the native function registry.
        Native,
        // The first register of a window of registers used for passing
        // arguments to a callee.
        ArgBase,
        // A signed 16 bit instruction offset relative to the next instruction.
        Jump16,
        // A signed 32 bit instruction offset relative to the next instruction
        // that occupies both b and c. (the c field must be declared None).
        Jump32
    };

    // The operations of the matrices, for a matrix of S x S (S is 2, 3 or 4). A matrix is a
    // window of S registers, one for every column, and a column is a vector. All of the
    // inputs are read before the result is written so the result can overlap them.
    //   a window, b window, c window
    #define SCRIPT_MATRIX_OPCODES(X, S, WIN)                                    \
        X(M_ADD_##S,  WIN, WIN, WIN)                                            \
        X(M_SUB_##S,  WIN, WIN, WIN)                                            \
        X(M_MUL_##S,  WIN, WIN, WIN)    /* R(a) = R(b) * R(c), matrices */      \
        X(M_MULF_##S, WIN, WIN, Reg)    /* matrix * float */                    \
        X(M_DIVF_##S, WIN, WIN, Reg)    /* matrix / float */                    \
        X(M_NEG_##S,  WIN, WIN, None)                                           \
        X(M_MULV_##S, Reg, WIN, Reg)    /* R(a) = matrix R(b) * vector R(c) */  \
        X(M_TRANS_##S, WIN, WIN, None)  /* transpose */                         \
        X(M_INV_##S,  WIN, WIN, None)   /* inverse */                           \
        X(M_DET_##S,  Reg, WIN, None)   /* R(a) = determinant */                \
        X(M_DIAG_##S, WIN, Reg, None)   /* R(a) = matrix with R(b) on the diagonal */ \
        X(M_COL_##S,  Reg, WIN, Reg)    /* R(a) = column R(c) of the matrix, an error if out of range */

    // The instruction set. The VM is a typed register machine, every
    // instruction knows the types of its operands so there are no type checks
    // at run time. The compiler picks the instruction based on the static
    // types.
    //
    // X(name, a, b, c)
    //
    // Notes:
    //  - In the comments below R(x) is register x of the current frame.
    //  - A call frame's registers start at the caller's argument window, i.e.
    //    the callee's R(0) is the caller's R(window base). A callee returns
    //    its value in its own R(0), which is then the caller's R(window base).
    //  - Branch targets are relative to the instruction following the branch.
    #define SCRIPT_OPCODES(X)                                                   \
        X(NOP,      None,    None,    None)                                     \
        /* moves and constants */                                               \
        X(MOV,      Reg,     Reg,     None)    /* R(a) = R(b) */                \
        X(LOADK,    Reg,     Const,   None)    /* R(a) = K(b) */                \
        X(LOADI,    Reg,     Imm32,   None)    /* R(a) = int(imm32) */          \
        X(LOADG,    Reg,     Global,  None)    /* R(a) = G(b) */                \
        X(LOADH,    Reg,     HostGlobal, None) /* R(a) = host global b */         \
        X(STOREG,   Global,  Reg,     None)    /* G(a) = R(b) */                \
        X(STOREG_S, Global,  Reg,     None)    /* G(a) = R(b), a string is copied */ \
        /* signed integer, wraps around on overflow */                          \
        X(ADD_I,    Reg,     Reg,     Reg)                                      \
        X(SUB_I,    Reg,     Reg,     Reg)                                      \
        X(MUL_I,    Reg,     Reg,     Reg)                                      \
        X(DIV_I,    Reg,     Reg,     Reg)     /* division by zero is an error */ \
        X(MOD_I,    Reg,     Reg,     Reg)                                      \
        X(ADDI_I,   Reg,     Reg,     Imm16)   /* R(a) = R(b) + imm16 */        \
        X(NEG_I,    Reg,     Reg,     None)                                     \
        X(ABS_I,    Reg,     Reg,     None)                                     \
        X(MIN_I,    Reg,     Reg,     Reg)                                      \
        X(MAX_I,    Reg,     Reg,     Reg)                                      \
        X(MIN_U,    Reg,     Reg,     Reg)                                      \
        X(MAX_U,    Reg,     Reg,     Reg)                                      \
        /* unsigned integer */                                                  \
        X(ADD_U,    Reg,     Reg,     Reg)                                      \
        X(SUB_U,    Reg,     Reg,     Reg)                                      \
        X(MUL_U,    Reg,     Reg,     Reg)                                      \
        X(DIV_U,    Reg,     Reg,     Reg)                                      \
        X(MOD_U,    Reg,     Reg,     Reg)                                      \
        /* bitwise, the 32 bits of an int or an unsigned */                     \
        X(BAND,     Reg,     Reg,     Reg)                                      \
        X(BOR,      Reg,     Reg,     Reg)                                      \
        X(BXOR,     Reg,     Reg,     Reg)                                      \
        X(BNOT,     Reg,     Reg,     None)                                     \
        X(SHL_U,    Reg,     Reg,     Reg)     /* a count of 32 or more gives 0 */ \
        X(SHR_U,    Reg,     Reg,     Reg)     /* logical, the same count rule */ \
        /* arrays, in the memory form (see DESIGN.md). A register that holds an array holds the address of its header. */ \
        X(ARR_NEW,  Reg,     Imm16,   Imm16)   /* R(a) = a new array in the arena: b elements of c bytes, all zero */ \
        X(ARR_FILL, Reg,     Blob,    None)    /* every element of the array R(a) = the bytes of the blob b */ \
        X(ARR_GADDR, Reg,    Imm32,   None)    /* R(a) = the array at the byte offset imm32 in the storage of the script variables */ \
        X(ARR_IDX,  Reg,     Reg,     Reg)     /* R(a) = the address of the element R(c) of the array R(b), an error if out of range */ \
        X(ARR_COPY, Reg,     Reg,     None)    /* the elements of the array R(a) = the elements of the array R(b) */ \
        /* vectors: a register holds the address of the header. A new element is zero (or the blob) and its address is the result */ \
        X(VEC_NEW,  Reg,     Imm16,   Imm16)   /* R(a) = a new empty vector in the arena, elements of b bytes, room for c */ \
        X(VEC_IDX,  Reg,     Reg,     Reg)     /* R(a) = the address of the element R(c) of the vector R(b), an error if out of range */ \
        X(VEC_ADD,  Reg,     Reg,     None)    /* R(a) = the address of a new zero element at the end of the vector R(b) */ \
        X(VEC_ADD_D, Reg,    Reg,     Blob)    /* the same, the element is the bytes of the blob c */ \
        X(VEC_INSERT, Reg,   Reg,     Reg)     /* R(a) = the address of a new zero element at the index R(c) of the vector R(b) */ \
        X(VEC_REMOVE, Reg,   Reg,     None)    /* remove the element R(b) of the vector R(a), an error if out of range */ \
        X(VEC_POP,  Reg,     Reg,     None)    /* remove the last element of the vector R(b), R(a) = its address (an error if empty) */ \
        X(VEC_CLEAR, Reg,    None,    None)    /* the vector R(a) has no elements */ \
        X(VEC_COUNT, Reg,    Reg,     None)    /* R(a) = the number of elements of the vector R(b) */ \
        X(VEC_VERSION, Reg,  Reg,     None)    /* R(a) = the version of the vector R(b) */ \
        X(VEC_CHECK, Reg,    Reg,     None)    /* an error if the version of the vector R(a) is not R(b): it was changed in a loop */ \
        X(VEC_COPY, Reg,     Reg,     None)    /* the elements of the vector R(a) = the elements of the vector R(b) */ \
        /* dicts: a register holds the address of the header. The count, the version and the check of the loops are the ones of the vector. */ \
        X(DICT_NEW, Reg,     Imm16,   Imm16)   /* R(a) = a new empty dict in the arena: b = the size of an entry | the kind of the key << 14, c = where the value is in the entry */ \
        X(DICT_GET, Reg,     Reg,     Reg)     /* R(a) = the address of the value of the key R(c) of the dict R(b), an error if there is none */ \
        X(DICT_SET, Reg,     Reg,     Reg)     /* the same, a new entry with a zero value is made if there is none */ \
        X(DICT_HAS, Reg,     Reg,     Reg)     /* R(a) = does the dict R(b) have the key R(c) */ \
        X(DICT_REMOVE, Reg,  Reg,     Reg)     /* remove the key R(c) from the dict R(b), R(a) = was it there */ \
        X(DICT_CLEAR, Reg,   None,    None)    /* the dict R(a) has no entries */ \
        X(DICT_COPY, Reg,    Reg,     None)    /* the entries of the dict R(a) = the entries of the dict R(b) */ \
        X(DICT_ENTRY, Reg,   Reg,     Reg)     /* R(a) = the address of the entry R(c) of the dict R(b) (the key is there, and the value after it) */ \
        /* loads and stores in the memory form. The address is in a register and c is the offset from it in bytes. */ \
        X(LD8,      Reg,     Reg,     Imm16)   /* R(a) = bool at R(b) + c */ \
        X(LD32,     Reg,     Reg,     Imm16)   /* R(a) = int, unsigned or float */ \
        X(LD64,     Reg,     Reg,     Imm16)   /* R(a) = double */ \
        X(LDV2,     Reg,     Reg,     Imm16) \
        X(LDV3,     Reg,     Reg,     Imm16) \
        X(LDV4,     Reg,     Reg,     Imm16) \
        X(LDM2,     Reg2,    Reg,     Imm16)   /* the registers R(a).. = the columns of the matrix */ \
        X(LDM3,     Reg3,    Reg,     Imm16) \
        X(LDM4,     Reg4,    Reg,     Imm16) \
        X(ST8,      Reg,     Reg,     Imm16)   /* the bool at R(a) + c = R(b) */ \
        X(ST32,     Reg,     Reg,     Imm16) \
        X(ST64,     Reg,     Reg,     Imm16) \
        X(STV2,     Reg,     Reg,     Imm16) \
        X(STV3,     Reg,     Reg,     Imm16) \
        X(STV4,     Reg,     Reg,     Imm16) \
        X(STM2,     Reg,     Reg2,    Imm16) \
        X(STM3,     Reg,     Reg3,    Imm16) \
        X(STM4,     Reg,     Reg4,    Imm16) \
        /* float */                                                             \
        X(ADD_F,    Reg,     Reg,     Reg)                                      \
        X(SUB_F,    Reg,     Reg,     Reg)                                      \
        X(MUL_F,    Reg,     Reg,     Reg)                                      \
        X(DIV_F,    Reg,     Reg,     Reg)                                      \
        X(NEG_F,    Reg,     Reg,     None)                                     \
        X(ABS_F,    Reg,     Reg,     None)                                     \
        X(MIN_F,    Reg,     Reg,     Reg)                                      \
        X(MAX_F,    Reg,     Reg,     Reg)                                      \
        X(FLOOR_F,  Reg,     Reg,     None)                                     \
        X(CEIL_F,   Reg,     Reg,     None)                                     \
        X(ROUND_F,  Reg,     Reg,     None)    /* half way cases away from zero */ \
        X(SQRT_F,   Reg,     Reg,     None)                                     \
        X(SIN_F,    Reg,     Reg,     None)                                     \
        X(COS_F,    Reg,     Reg,     None)                                     \
        X(TAN_F,    Reg,     Reg,     None)                                     \
        X(ASIN_F,   Reg,     Reg,     None)                                     \
        X(ACOS_F,   Reg,     Reg,     None)                                     \
        X(EXP_F,    Reg,     Reg,     None)                                     \
        X(LOG_F,    Reg,     Reg,     None)                                     \
        X(ATAN2_F,  Reg,     Reg,     Reg)     /* R(a) = atan2(R(b), R(c)) */   \
        X(FMOD_F,   Reg,     Reg,     Reg)                                      \
        X(POW_F,    Reg,     Reg,     Reg)                                      \
        /* bool */                                                              \
        X(NOT,      Reg,     Reg,     None)                                     \
        /* comparisons produce a bool */                                        \
        X(EQ_I,     Reg,     Reg,     Reg)                                      \
        X(NE_I,     Reg,     Reg,     Reg)                                      \
        /* objects are equal when they are the same object (or both nil) */     \
        X(EQ_P,     Reg,     Reg,     Reg)                                      \
        X(NE_P,     Reg,     Reg,     Reg)                                      \
        /* a runtime error when R(a) is nil, the "segfault" of the scripts */    \
        X(NILCHECK, Reg,     None,    None)                                     \
        X(LT_I,     Reg,     Reg,     Reg)                                      \
        X(LE_I,     Reg,     Reg,     Reg)                                      \
        X(LT_U,     Reg,     Reg,     Reg)                                      \
        X(LE_U,     Reg,     Reg,     Reg)                                      \
        X(EQ_F,     Reg,     Reg,     Reg)                                      \
        X(NE_F,     Reg,     Reg,     Reg)                                      \
        X(LT_F,     Reg,     Reg,     Reg)                                      \
        X(LE_F,     Reg,     Reg,     Reg)                                      \
        /* double. The same as the float instructions */                       \
        X(ADD_D,    Reg,     Reg,     Reg)                                      \
        X(SUB_D,    Reg,     Reg,     Reg)                                      \
        X(MUL_D,    Reg,     Reg,     Reg)                                      \
        X(DIV_D,    Reg,     Reg,     Reg)                                      \
        X(NEG_D,    Reg,     Reg,     None)                                     \
        X(ABS_D,    Reg,     Reg,     None)                                     \
        X(MIN_D,    Reg,     Reg,     Reg)                                      \
        X(MAX_D,    Reg,     Reg,     Reg)                                      \
        X(FLOOR_D,  Reg,     Reg,     None)                                     \
        X(CEIL_D,   Reg,     Reg,     None)                                     \
        X(ROUND_D,  Reg,     Reg,     None)                                     \
        X(SQRT_D,   Reg,     Reg,     None)                                     \
        X(SIN_D,    Reg,     Reg,     None)                                     \
        X(COS_D,    Reg,     Reg,     None)                                     \
        X(TAN_D,    Reg,     Reg,     None)                                     \
        X(ASIN_D,   Reg,     Reg,     None)                                     \
        X(ACOS_D,   Reg,     Reg,     None)                                     \
        X(EXP_D,    Reg,     Reg,     None)                                     \
        X(LOG_D,    Reg,     Reg,     None)                                     \
        X(ATAN2_D,  Reg,     Reg,     Reg)                                      \
        X(FMOD_D,   Reg,     Reg,     Reg)                                      \
        X(POW_D,    Reg,     Reg,     Reg)                                      \
        X(EQ_D,     Reg,     Reg,     Reg)                                      \
        X(NE_D,     Reg,     Reg,     Reg)                                      \
        X(LT_D,     Reg,     Reg,     Reg)                                      \
        X(LE_D,     Reg,     Reg,     Reg)                                      \
        /* strings. The bytes of the results are in the memory of the VM */     \
        X(CONCAT,   Reg,     Reg,     Reg)     /* R(a) = R(b) .. R(c) */        \
        X(EQ_S,     Reg,     Reg,     Reg)                                      \
        X(NE_S,     Reg,     Reg,     Reg)                                      \
        X(LT_S,     Reg,     Reg,     Reg)                                      \
        X(LE_S,     Reg,     Reg,     Reg)                                      \
        X(LEN_S,    Reg,     Reg,     None)    /* R(a) = length of R(b) */      \
        X(TOSTR_I,  Reg,     Reg,     None)    /* R(a) = text of R(b) */        \
        X(TOSTR_U,  Reg,     Reg,     None)                                     \
        X(TOSTR_F,  Reg,     Reg,     None)                                     \
        X(TOSTR_D,  Reg,     Reg,     None)                                     \
        X(TOSTR_B,  Reg,     Reg,     None)                                     \
        /* conversions */                                                       \
        X(F2D,      Reg,     Reg,     None)                                     \
        X(D2F,      Reg,     Reg,     None)                                     \
        X(I2D,      Reg,     Reg,     None)                                     \
        X(U2D,      Reg,     Reg,     None)                                     \
        X(D2I,      Reg,     Reg,     None)    /* truncates, out of range is an error */ \
        X(I2F,      Reg,     Reg,     None)                                     \
        X(U2F,      Reg,     Reg,     None)                                     \
        X(F2I,      Reg,     Reg,     None)    /* truncates, out of range is an error */ \
        /* control flow */                                                      \
        X(JMP,      None,    Jump32,  None)                                     \
        X(JT,       Reg,     Jump32,  None)    /* jump if R(a) is true */       \
        X(JF,       Reg,     Jump32,  None)    /* jump if R(a) is false */      \
        /* compare and branch, jump if the comparison is true */                \
        X(JEQ_I,    Reg,     Reg,     Jump16)                                   \
        X(JNE_I,    Reg,     Reg,     Jump16)                                   \
        X(JLT_I,    Reg,     Reg,     Jump16)                                   \
        X(JLE_I,    Reg,     Reg,     Jump16)                                   \
        X(JLT_U,    Reg,     Reg,     Jump16)                                   \
        X(JLE_U,    Reg,     Reg,     Jump16)                                   \
        X(JEQ_F,    Reg,     Reg,     Jump16)                                   \
        X(JNE_F,    Reg,     Reg,     Jump16)                                   \
        X(JLT_F,    Reg,     Reg,     Jump16)                                   \
        X(JLE_F,    Reg,     Reg,     Jump16)                                   \
        /* jump if the comparison is false. (not the same as the opposite */   \
        /* comparison when a NaN is involved) */                                \
        X(JNLT_F,   Reg,     Reg,     Jump16)                                   \
        X(JNLE_F,   Reg,     Reg,     Jump16)                                   \
        X(JEQ_D,    Reg,     Reg,     Jump16)                                   \
        X(JNE_D,    Reg,     Reg,     Jump16)                                   \
        X(JLT_D,    Reg,     Reg,     Jump16)                                   \
        X(JLE_D,    Reg,     Reg,     Jump16)                                   \
        X(JNLT_D,   Reg,     Reg,     Jump16)                                   \
        X(JNLE_D,   Reg,     Reg,     Jump16)                                   \
        /* vectors. lane-wise arithmetic works on all 4 lanes */                \
        X(MAKE_V2,  Reg,     Reg,     Reg)     /* R(a) = vec2(R(b), R(c)) */    \
        X(MAKE_V3,  Reg,     Reg3,    None)    /* R(a) = vec3(R(b..b+2)) */     \
        X(MAKE_V4,  Reg,     Reg4,    None)    /* R(a) = vec4(R(b..b+3)) */     \
        X(ADD_V,    Reg,     Reg,     Reg)                                      \
        X(SUB_V,    Reg,     Reg,     Reg)                                      \
        X(MUL_V,    Reg,     Reg,     Reg)     /* component-wise */             \
        X(DIV_V,    Reg,     Reg,     Reg)     /* component-wise */             \
        X(MUL_VF,   Reg,     Reg,     Reg)     /* vector * scalar */            \
        X(DIV_VF,   Reg,     Reg,     Reg)     /* vector / scalar */            \
        X(NEG_V,    Reg,     Reg,     None)                                     \
        X(DOT_V2,   Reg,     Reg,     Reg)                                      \
        X(DOT_V3,   Reg,     Reg,     Reg)                                      \
        X(DOT_V4,   Reg,     Reg,     Reg)                                      \
        X(LEN_V2,   Reg,     Reg,     None)                                     \
        X(LEN_V3,   Reg,     Reg,     None)                                     \
        X(LEN_V4,   Reg,     Reg,     None)                                     \
        X(NORM_V2,  Reg,     Reg,     None)                                     \
        X(NORM_V3,  Reg,     Reg,     None)                                     \
        X(NORM_V4,  Reg,     Reg,     None)                                     \
        X(CROSS_V3, Reg,     Reg,     Reg)                                      \
        X(GET_LANE, Reg,     Reg,     Lane)    /* R(a) = R(b).lane(c) */        \
        X(SET_LANE, Reg,     Reg,     Lane)    /* R(a).lane(c) = R(b) */        \
        /* matrices */                                                         \
        SCRIPT_MATRIX_OPCODES(X, 2, Reg2)                                       \
        SCRIPT_MATRIX_OPCODES(X, 3, Reg3)                                       \
        SCRIPT_MATRIX_OPCODES(X, 4, Reg4)                                       \
        /* calls */                                                             \
        X(CALL,     ArgBase, Func,    None)    /* result in R(a) */             \
        X(CALL_NATIVE, Reg,  Native,  ArgBase) /* R(a) = native(R(c)...) */     \
        /* R(a) = the function of another script's VM, args from R(a) */         \
        X(CALL_EXT, ArgBase, External, None)                                    \
        X(RET,      Reg,     None,    None)    /* return R(a) */                \
        X(RET0,     None,    None,    None)    /* return nothing */

    enum class Op : uint16_t {
        #define SCRIPT_OP_ENUM(name, a, b, c) name,
        SCRIPT_OPCODES(SCRIPT_OP_ENUM)
        #undef SCRIPT_OP_ENUM
        NUM_OPS
    };

    struct OpInfo {
        const char* name;
        Operand a;
        Operand b;
        Operand c;
    };

    const OpInfo& GetOpInfo(Op op);

    inline bool IsValidOp(uint16_t op)
    { return op < static_cast<uint16_t>(Op::NUM_OPS); }

    // True if the instruction ends a basic block so that execution
    // cannot fall through to the next instruction.
    inline bool IsTerminator(Op op)
    { return op == Op::RET || op == Op::RET0 || op == Op::JMP; }

} // namespace

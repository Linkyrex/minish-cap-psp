#pragma once
/* PSP SDK headers define u32/s32 as long types, the engine as int types. */
#define u8 psp_u8
#define s8 psp_s8
#define u16 psp_u16
#define s16 psp_s16
#define u32 psp_u32
#define s32 psp_s32
#define u64 psp_u64
#define s64 psp_s64
#define vu8 psp_vu8
#define vs8 psp_vs8
#define vu16 psp_vu16
#define vs16 psp_vs16
#define vu32 psp_vu32
#define vs32 psp_vs32
#define vu64 psp_vu64
#define vs64 psp_vs64
#include <psptypes.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspaudio.h>
#include <pspgu.h>
#include <pspge.h>
#undef u8
#undef s8
#undef u16
#undef s16
#undef u32
#undef s32
#undef u64
#undef s64
#undef vu8
#undef vs8
#undef vu16
#undef vs16
#undef vu32
#undef vs32
#undef vu64
#undef vs64

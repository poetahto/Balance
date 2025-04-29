#ifndef TIMESPLIT_H
#define TIMESPLIT_H

#include <stdint.h>

#define U32_MAX 0xFF'FF'FF'FF

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;

typedef int8_t  s8;
typedef int16_t s16;
typedef int32_t s32;

typedef float  f32;
typedef double f64;

struct Texture;

struct Color
{
    f32 r, g, b, a;
};

struct Rect
{
    s32 width, height, x, y;
};

struct Vector2
{
    f32 x, y;
};

struct RenderPacket
{
    Color color;
    Rect src;
    Rect dest;
};

Vector2
PlatformMousePosition();

u32 
PlatformWidth();

u32 
PlatformHeight();

void
PlatformRenderSubmit(RenderPacket packet);

#endif // TIMESPLIT_H

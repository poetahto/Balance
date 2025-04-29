#include <stdint.h>

#define ARR_LEN(arr) (sizeof(arr) / sizeof(arr[0]))

#define DIGIT_MAX_COUNT 3
#define DIGIT_SOURCE_HEIGHT 16
#define DIGIT_SOURCE_WIDTH 12
#define DIGIT_DISPLAY_SCALE 3
#define DIGIT_DISPLAY_WIDTH DIGIT_SOURCE_WIDTH * DIGIT_DISPLAY_SCALE
#define DIGIT_DISPLAY_HEIGHT DIGIT_SOURCE_HEIGHT * DIGIT_DISPLAY_SCALE
#define COLOR_HOVERED Color{1, 1, 1, 1}
#define COLOR_DEFAULT Color{0.5, 0.5, 0.5, 1}

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;

typedef float f32;
typedef double f64;

enum TimerState
{
    TIMER_STATE_PAUSED,
    TIMER_STATE_INCREASING,
    TIMER_STATE_DECREASING,
};

// TODO(poe): this doesnt rlly have a purpose
struct Color
{
    f32 r, g, b, a;
};

struct Rect
{
    s32 width, height, x, y;
};

struct RenderPacket
{
    Color color;
    Rect src;
    Rect dest;
};

struct Particle
{
    float x, y;
    f32 size; 
    f32 speed;
    Color color;
};

// TODO(poe): naming here is confusing, clarify this is persistent? 
struct State
{
    TimerState timerState;
    f32 elapsed;
};

struct MouseState
{
    u32 x, y;
    bool isHeld;
};

extern MouseState
PlatformMouseState();

extern u32 
PlatformWidth();

extern u32 
PlatformHeight();

extern void
PlatformRenderSubmit(RenderPacket packet);

static f32 
Lerp(f32 a, f32 b, f32 t);

static f32
Abs(f32 value);

static u32
GetDigits(u32 value, char *buffer);

static float
RandomRange(float min, float max);

static State *sState;
static Particle sParticles[20];
static u32 sRandomSeed;
static MouseState sPrevMouseState;

void 
Start(State *state)
{
    sState = state;
    sRandomSeed = 73823; // anything besides 0 works

    for (int i = 0; i < ARR_LEN(sParticles); i++)
    {
        sParticles[i].x = RandomRange(0, (f32)PlatformWidth());
        sParticles[i].y = RandomRange(0, (f32)PlatformHeight());

        // NOTE(poe): size, speed, and color are related and proportional:
        // this is to give an illusion of depth. Should become exponentially
        // slower, and linearly fade/shrink
        float z = RandomRange(1, 8);
        float t = z / 8;
        sParticles[i].size = z;
        sParticles[i].speed = (z * z) * 0.25f;
        float tint = Lerp(0.01f, 0.2f, t);
        sParticles[i].color = {tint, tint, tint, 1};
    }
}

void 
Update(float deltaTime)
{
    float elapsed = sState->elapsed;
    TimerState timerState = sState->timerState;

    switch (timerState)
    {
        case TIMER_STATE_INCREASING: 
            {
                elapsed += deltaTime; 
                break;
            }
        case TIMER_STATE_DECREASING: 
            {
                elapsed -= deltaTime; 

                if (elapsed <= 0)
                {
                    timerState = TIMER_STATE_INCREASING;
                    elapsed = 0;
                }
                break;
            }
    }

    for (int i = 0; i < ARR_LEN(sParticles); i++) 
    {
        bool isHiddenAbove = sParticles[i].y > PlatformHeight();
        bool isHiddenBelow = sParticles[i].y < -sParticles[i].size;
        bool isHidden = isHiddenAbove || isHiddenBelow;

        if (isHidden)
        {
            if (isHiddenAbove)
            {
                sParticles[i].y = -sParticles[i].size;
            }
            else if (isHiddenBelow)
            {
                sParticles[i].y = (f32)PlatformHeight();
            }

            sParticles[i].x = RandomRange(0, (f32)PlatformWidth());
        }

        switch (timerState)
        {
            case TIMER_STATE_INCREASING:
                {
                    sParticles[i].y += sParticles[i].speed * deltaTime;
                    break;
                }
            case TIMER_STATE_DECREASING:
                {
                    sParticles[i].y -= sParticles[i].speed * deltaTime;
                    break;
                }
        }

        RenderPacket particle;
        particle.color = sParticles[i].color;
        particle.dest.width = (s32)sParticles[i].size;
        particle.dest.height = (s32)sParticles[i].size;
        particle.dest.x = (s32)sParticles[i].x;
        particle.dest.y = (s32)sParticles[i].y;

        // NOTE(poe): Sample a single white pixel for each particle.
        // See the atlas.bmp for reference
        particle.src.width = 1;
        particle.src.height = 1;
        particle.src.x = 3;
        particle.src.y = 3;

        PlatformRenderSubmit(particle);
    }

    u32 minutes = 0;
    u32 seconds = (u32)sState->elapsed;

    while (seconds >= 60)
    {
        seconds -= 60;
        minutes++;
    }

    u32 centerY = (u32)(PlatformHeight() * 0.5f);
    u32 centerX = (u32)(PlatformWidth() * 0.5f);

    char digits[DIGIT_MAX_COUNT];
    u32 digitCount = GetDigits(minutes, digits);
    u32 totalDisplayWidth = DIGIT_DISPLAY_WIDTH * digitCount;
    u32 digitStartX = centerX - (u32)(totalDisplayWidth * 0.5f);
    u32 digitStartY = centerY - (u32)(DIGIT_DISPLAY_HEIGHT * 0.5f);

    MouseState mouseState = PlatformMouseState();
    bool isMouseJustPressed = mouseState.isHeld && !sPrevMouseState.isHeld;
    sPrevMouseState = mouseState;

    bool isHoveredX = 
        mouseState.x > digitStartX && 
        mouseState.x < digitStartX + totalDisplayWidth;

    bool isHoveredY = 
        mouseState.y > digitStartY &&
        mouseState.y < digitStartY + DIGIT_DISPLAY_HEIGHT;

    bool isHovered = isHoveredX && isHoveredY;
    Color digitColor = isHovered ? COLOR_HOVERED : COLOR_DEFAULT;

    if (isHovered && isMouseJustPressed)
    {
        switch (timerState)
        {
            case TIMER_STATE_INCREASING: 
                {
                    timerState = TIMER_STATE_DECREASING;
                    break;
                }
            case TIMER_STATE_DECREASING:
                {
                    timerState = TIMER_STATE_INCREASING;
                    break;
                }
            case TIMER_STATE_PAUSED:
                {
                    timerState = TIMER_STATE_DECREASING;
                    break;
                }
        }
    }

    for (u32 i = 0; i < digitCount; i++)
    {
        RenderPacket digit;
        digit.color = digitColor;
        digit.dest.width = DIGIT_DISPLAY_WIDTH;
        digit.dest.height = DIGIT_DISPLAY_HEIGHT;
        digit.dest.x = digitStartX + (i * DIGIT_DISPLAY_WIDTH);
        digit.dest.y = digitStartY;
        digit.src.width = DIGIT_SOURCE_WIDTH;
        digit.src.height = DIGIT_SOURCE_HEIGHT;
        digit.src.x = DIGIT_SOURCE_WIDTH * digits[i];
        digit.src.y = 0;
        PlatformRenderSubmit(digit);
    }

    // Write-back updated state
    sState->elapsed = elapsed;
    sState->timerState = timerState;
}

static f32
RandomRange(f32 min, f32 max)
{
    // xorshift-32: https://en.wikipedia.org/wiki/Xorshift
    u32 x = sRandomSeed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    sRandomSeed = x;

    f32 t = (f32)x / (f32)0xFF'FF'FF'FF;
    return Lerp(min, max, t);
}

static f32
Abs(f32 value)
{
    if (value >= 0) return value;
    else return -value;
}

static f32 
Lerp(f32 a, f32 b, f32 t)
{
    return (a * (1 - t)) + (b * t);
}

static u32
GetDigits(u32 value, char *buffer)
{
    // Split the value into digits
    u32 carry = value;

    for (u8 i = 0; i < DIGIT_MAX_COUNT; i++)
    {
        u32 digit = carry;
        carry = 0;

        while (digit >= 10)
        {
            digit -= 10;
            carry++;
        }

        buffer[i] = digit;
    }

    // Calc total number of digits
    s8 length = DIGIT_MAX_COUNT;

    while (*(buffer + length - 1) == 0 && length > 1)
    {
        length--;
    }

    // Reverse digits
    for (s8 i = 0; i < length / 2; i++)
    {
        char temp = buffer[i];
        buffer[i] = buffer[length - i - 1];
        buffer[length - i - 1] = temp;
    }

    return length;
}

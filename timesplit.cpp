#include <stdint.h>

#define ARR_LEN(arr) (sizeof(arr) / sizeof(arr[0]))

#define DIGIT_MAX_COUNT 3
#define DIGIT_SOURCE_HEIGHT 16.0f
#define DIGIT_SOURCE_WIDTH 12.0f
#define DIGIT_DISPLAY_SCALE 3.0f
#define DIGIT_DISPLAY_WIDTH DIGIT_SOURCE_WIDTH * DIGIT_DISPLAY_SCALE
#define DIGIT_DISPLAY_HEIGHT DIGIT_SOURCE_HEIGHT * DIGIT_DISPLAY_SCALE
#define TINT_HOVERED 1.0f
#define TINT_DEFAULT 0.5f

enum TimerState
{
    TIMER_STATE_PAUSED,
    TIMER_STATE_INCREASING,
    TIMER_STATE_DECREASING,
};

struct Rect
{
    float width, height, x, y;
};

struct RenderPacket
{
    float tint;
    struct Rect src;
    struct Rect dest;
};

struct Particle
{
    float x, y;
    float size; 
    float speed;
    float tint;
};

// TODO(poe): naming here is confusing, clarify this is persistent? 
struct State
{
    enum TimerState timerState;
    float elapsed;
};

struct MouseState
{
    int x, y;
    bool isHeld;
};

extern struct MouseState PlatformMouseState();
extern int PlatformWidth();
extern int PlatformHeight();
extern void PlatformRenderSubmit(struct RenderPacket packet);

static float Lerp(float a, float b, float t);
static float Abs(float value);
static int GetDigits(int value, char *buffer);
static float RandomRange(float min, float max);

static struct State *sState;
static struct Particle sParticles[20];
static uint32_t sRandomSeed;
static struct MouseState sPrevMouseState;

void Start(struct State *state)
{
    sState = state;
    sRandomSeed = 73823; // anything besides 0 works

    for (int i = 0; i < ARR_LEN(sParticles); i++)
    {
        sParticles[i].x = RandomRange(0, (float)PlatformWidth());
        sParticles[i].y = RandomRange(0, (float)PlatformHeight());

        // NOTE(poe): size, speed, and tint are related and proportional:
        // this is to give an illusion of depth. Should become exponentially
        // slower, and linearly fade/shrink
        float z = RandomRange(1, 8);
        float t = z / 8;
        sParticles[i].size = z;
        sParticles[i].speed = (z * z) * 0.25f;
        sParticles[i].tint = Lerp(0.01f, 0.2f, t);
    }
}

void Update(float deltaTime)
{
    float elapsed = sState->elapsed;
    enum TimerState timerState = sState->timerState;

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
                sParticles[i].y = (float)PlatformHeight();
            }

            sParticles[i].x = RandomRange(0, (float)PlatformWidth());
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

        struct RenderPacket particle;
        particle.tint = sParticles[i].tint;
        particle.dest.width = sParticles[i].size;
        particle.dest.height = sParticles[i].size;
        particle.dest.x = sParticles[i].x;
        particle.dest.y = sParticles[i].y;

        // NOTE(poe): Sample a single white pixel for each particle.
        // See the atlas.bmp for reference
        particle.src.width = 1.0f;
        particle.src.height = 1.0f;
        particle.src.x = 3.0f;
        particle.src.y = 3.0f;

        PlatformRenderSubmit(particle);
    }

    int minutes = 0;
    int seconds = (int)sState->elapsed;

    while (seconds >= 60)
    {
        seconds -= 60;
        minutes++;
    }

    int centerY = (int)(PlatformHeight() * 0.5f);
    int centerX = (int)(PlatformWidth() * 0.5f);

    char digits[DIGIT_MAX_COUNT];
    int digitCount = GetDigits(minutes, digits);
    int totalDisplayWidth = (int)(DIGIT_DISPLAY_WIDTH * digitCount);
    int digitStartX = centerX - (int)(totalDisplayWidth * 0.5f);
    int digitStartY = centerY - (int)(DIGIT_DISPLAY_HEIGHT * 0.5f);

    struct MouseState mouseState = PlatformMouseState();
    bool isMouseJustPressed = mouseState.isHeld && !sPrevMouseState.isHeld;
    sPrevMouseState = mouseState;

    bool isHoveredX = 
        mouseState.x > digitStartX && 
        mouseState.x < digitStartX + totalDisplayWidth;

    bool isHoveredY = 
        mouseState.y > digitStartY &&
        mouseState.y < digitStartY + DIGIT_DISPLAY_HEIGHT;

    bool isHovered = isHoveredX && isHoveredY;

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

    struct RenderPacket digit;
    digit.tint = isHovered ? TINT_HOVERED : TINT_DEFAULT;
    digit.dest.width = DIGIT_DISPLAY_WIDTH;
    digit.dest.height = DIGIT_DISPLAY_HEIGHT;
    digit.dest.y = (float)digitStartY;
    digit.src.width = DIGIT_SOURCE_WIDTH;
    digit.src.height = DIGIT_SOURCE_HEIGHT;
    digit.src.y = 0;

    for (int i = 0; i < digitCount; i++)
    {
        digit.dest.x = digitStartX + (i * DIGIT_DISPLAY_WIDTH);
        digit.src.x = DIGIT_SOURCE_WIDTH * digits[i];
        PlatformRenderSubmit(digit);
    }

    // Write-back updated state
    sState->elapsed = elapsed;
    sState->timerState = timerState;
}

static float RandomRange(float min, float max)
{
    // xorshift-32: https://en.wikipedia.org/wiki/Xorshift
    uint32_t x = sRandomSeed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    sRandomSeed = x;

    float t = (float)x / (float)0xFF'FF'FF'FF;
    return Lerp(min, max, t);
}

static float Abs(float value)
{
    if (value >= 0) return value;
    else return -value;
}

static float Lerp(float a, float b, float t)
{
    return (a * (1 - t)) + (b * t);
}

static int GetDigits(int value, char *buffer)
{
    // Split the value into digits
    int carry = value;

    for (int i = 0; i < DIGIT_MAX_COUNT; i++)
    {
        int digit = carry;
        carry = 0;

        while (digit >= 10)
        {
            digit -= 10;
            carry++;
        }

        buffer[i] = digit;
    }

    // Calc total number of digits
    int length = DIGIT_MAX_COUNT;

    while (*(buffer + length - 1) == 0 && length > 1)
    {
        length--;
    }

    // Reverse digits
    for (int i = 0; i < length / 2; i++)
    {
        char temp = buffer[i];
        buffer[i] = buffer[length - i - 1];
        buffer[length - i - 1] = temp;
    }

    return length;
}

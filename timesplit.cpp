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

enum TimerStatus
{
    TIMER_STATUS_PAUSED,
    TIMER_STATUS_INCREASING,
    TIMER_STATUS_DECREASING,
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

struct PlatformState
{
    int mouseX;
    int mouseY;
    bool mouseHeld;
    int renderWidth;
    int renderHeight;
    float deltaTime;
};

struct AppState
{
    enum TimerStatus timerStatus;
    float elapsed;
};

extern void 
PlatformRenderSubmit(struct RenderPacket packet);

static float 
Lerp(float a, float b, float t);

static float 
Abs(float value);

static int 
GetDigits(int value, char *buffer);

static float 
RandomRange(float min, float max);

static bool 
DoesRectContain(struct Rect rect, float x, float y);

static struct AppState *sState;
static struct Particle sParticles[20];
static uint32_t sRandomSeed;
static bool sWasMouseHeld;

void 
Start(struct PlatformState platform, struct AppState *state)
{
    sState = state;
    sRandomSeed = 73823; // anything besides 0 works

    for (int i = 0; i < ARR_LEN(sParticles); i++)
    {
        sParticles[i].x = RandomRange(0, (float)platform.renderWidth);
        sParticles[i].y = RandomRange(0, (float)platform.renderHeight);

        // Size, speed, and tint are related and proportional:
        // this is to give an illusion of depth. Should become exponentially
        // slower, and linearly fade/shrink.
        float z = RandomRange(1, 8);
        float t = z / 8;
        sParticles[i].size = z;
        sParticles[i].speed = (z * z) * 0.25f;
        sParticles[i].tint = Lerp(0.01f, 0.2f, t);
    }
}

void 
Update(struct PlatformState platform)
{
    // Update timer state
    switch (sState->timerStatus)
    {
        case TIMER_STATUS_INCREASING: 
        {
            sState->elapsed += platform.deltaTime; 
            break;
        }
        case TIMER_STATUS_DECREASING: 
        {
            sState->elapsed -= platform.deltaTime; 

            if (sState->elapsed <= 0)
            {
                sState->timerStatus = TIMER_STATUS_INCREASING;
                sState->elapsed = 0;
            }
            break;
        }
    }

    int minutes = 0;
    int seconds = (int)sState->elapsed;

    while (seconds >= 60)
    {
        seconds -= 60;
        minutes++;
    }

    char digits[DIGIT_MAX_COUNT];
    int digitCount = GetDigits(minutes, digits);

    // Update particles
    for (int i = 0; i < ARR_LEN(sParticles); i++) 
    {
        // Wrap particles if they disappear off the edge of the window.
        bool isHiddenAbove = sParticles[i].y > platform.renderHeight;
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
                sParticles[i].y = (float)platform.renderHeight;
            }

            sParticles[i].x = RandomRange(0, (float)platform.renderWidth);
        }

        // Move the particles up or down depending on timer status
        switch (sState->timerStatus)
        {
            case TIMER_STATUS_INCREASING:
            {
                sParticles[i].y += sParticles[i].speed * platform.deltaTime;
                break;
            }
            case TIMER_STATUS_DECREASING:
            {
                sParticles[i].y -= sParticles[i].speed * platform.deltaTime;
                break;
            }
        }

        // Render particles (a single white pixel is sampled from
        // the atlas: see 'atlas.bmp' for reference)
        struct RenderPacket particle;
        particle.tint = sParticles[i].tint;
        particle.dest.width = sParticles[i].size;
        particle.dest.height = sParticles[i].size;
        particle.dest.x = sParticles[i].x;
        particle.dest.y = sParticles[i].y;
        particle.src.width = 1.0f;
        particle.src.height = 1.0f;
        particle.src.x = 3.0f;
        particle.src.y = 3.0f;
        PlatformRenderSubmit(particle);
    }

    // Compute timer display layout
    float centerY = platform.renderHeight * 0.5f;
    float centerX = platform.renderWidth * 0.5f;
    float totalDisplayWidth = DIGIT_DISPLAY_WIDTH * digitCount;

    struct Rect displayRect;
    displayRect.x = centerX - totalDisplayWidth * 0.5f;
    displayRect.y = centerY - DIGIT_DISPLAY_HEIGHT * 0.5f;
    displayRect.width = totalDisplayWidth;
    displayRect.height = DIGIT_DISPLAY_HEIGHT;

    float mouseX = (float)platform.mouseX;
    float mouseY = (float)platform.mouseY;
    bool isHovered = DoesRectContain(displayRect, mouseX, mouseY);

    // Update timer direction if the timer is clicked
    bool isMouseJustPressed = platform.mouseHeld && !sWasMouseHeld;
    sWasMouseHeld = platform.mouseHeld;

    if (isHovered && isMouseJustPressed)
    {
        bool isIncreasing = sState->timerStatus == TIMER_STATUS_INCREASING;
        bool isDecreasing = sState->timerStatus == TIMER_STATUS_DECREASING;

        if (isIncreasing || isDecreasing)
        {
            sState->timerStatus = TIMER_STATUS_PAUSED;
        }
        else
        {
            sState->timerStatus = TIMER_STATUS_DECREASING;
        }
    }

    // Render the digits
    struct RenderPacket digit;
    digit.tint = isHovered ? TINT_HOVERED : TINT_DEFAULT;
    digit.dest.width = DIGIT_DISPLAY_WIDTH;
    digit.dest.height = DIGIT_DISPLAY_HEIGHT;
    digit.dest.y = displayRect.y;
    digit.src.width = DIGIT_SOURCE_WIDTH;
    digit.src.height = DIGIT_SOURCE_HEIGHT;
    digit.src.y = 0;

    for (int i = 0; i < digitCount; i++)
    {
        digit.dest.x = displayRect.x + (i * DIGIT_DISPLAY_WIDTH);
        digit.src.x = DIGIT_SOURCE_WIDTH * digits[i];
        PlatformRenderSubmit(digit);
    }
}

static float 
RandomRange(float min, float max)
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

static float 
Abs(float value)
{
    if (value >= 0) return value;
    else return -value;
}

static float 
Lerp(float a, float b, float t)
{
    return (a * (1 - t)) + (b * t);
}

static int 
GetDigits(int value, char *buffer)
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

static bool 
DoesRectContain(struct Rect rect, float x, float y)
{
    float startX = rect.x; 
    float endX = startX + rect.width;
    bool isHoveredX = x > startX && x < endX;

    float startY = rect.y;
    float endY = startY + rect.height;
    bool isHoveredY = y > startY && y < endY;

    return isHoveredX && isHoveredY;
}

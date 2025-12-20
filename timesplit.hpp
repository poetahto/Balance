#ifndef TIMESPLIT_HPP
#define TIMESPLIT_HPP

#define ARR_LEN(arr) (sizeof(arr) / sizeof(arr[0]))

#define WINDOW_WIDTH 150
#define WINDOW_HEIGHT 100

enum TimerStatus
{
    TIMER_STATUS_PAUSED,
    TIMER_STATUS_INCREASING,
    TIMER_STATUS_DECREASING,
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
    TimerStatus timerStatus;
    float elapsed;
};

struct Rect
{
    float width, height, x, y;
};

struct RenderPacket
{
    float tint;
    Rect src;
    Rect dest;
};

struct Resource
{
    void *data;
    int length;
};

void R_Startup();
void R_Shutdown();
void R_Submit(RenderPacket packet);
void R_Present();

void *OS_GetNativeWindowHandle();
Resource OS_LoadResource(const char *name);

void Start(PlatformState platform, AppState *state);
void Update(PlatformState platform);

#endif // TIMESPLIT_HPP

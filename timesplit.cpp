#define ARR_LEN(arr) (sizeof(arr) / sizeof(arr[0]))

// TODO(poe): naming here is weird
#define MAX_DIGITS 3
#define SRC_SIZE 16
#define DST_SIZE 48
#define DST_SPACING DST_SIZE * 0.6
#define COLOR_HOVERED Color{1, 1, 1, 1}
#define COLOR_DEFAULT Color{0.5, 0.5, 0.5, 1}

enum Direction 
{ 
    DIRECTION_POSITIVE, 
    DIRECTION_NEGATIVE,
};

struct TimeString
{
    char data[MAX_DIGITS];
    int length;
    Rect rect;
};

struct Particle
{
    Vector2 position;
    f32 size; 
    f32 speed;
    Color color;
};

struct State
{
    Direction direction;
    f32 elapsed;
};

static f32 
Lerp(f32 a, f32 b, f32 t);

static f32
Abs(f32 value);

static u32
ToString(u32 value, char *buffer);

// TODO(poe): naming for this has become weird, does a lot too
static TimeString
GetElapsedMinutes();

static float
RandomRange(float min, float max);

static bool
IsRectHovered(Rect rect);

static State *sState;
static Particle sParticles[20];
static u32 sRandomSeed;

void 
Start(State *state)
{
    sState = state;
    sRandomSeed = 73823; // anything besides 0 works

    for (int i = 0; i < ARR_LEN(sParticles); i++)
    {
        sParticles[i].position.x = RandomRange(0, PlatformWidth());
        sParticles[i].position.y = RandomRange(0, PlatformHeight());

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

// TODO(poe): allow this to be handled in update w/ polling?
void
OnMouseClick()
{
    TimeString time = GetElapsedMinutes();

    if (IsRectHovered(time.rect))
    {
        switch (sState->direction)
        {
            case DIRECTION_POSITIVE: 
                sState->direction = DIRECTION_NEGATIVE;
                break;
            case DIRECTION_NEGATIVE:
                sState->direction = DIRECTION_POSITIVE;
                break;
        }
    }
}

void 
Update(float deltaTime)
{
    float elapsed = sState->elapsed;
    Direction direction = sState->direction;

    // Update elapsed
    switch (direction)
    {
        case DIRECTION_POSITIVE: elapsed += deltaTime; break;
        case DIRECTION_NEGATIVE: elapsed -= deltaTime; break;
    }

    bool isRising = false;
    isRising |= direction == DIRECTION_POSITIVE && elapsed > 0;
    isRising |= direction == DIRECTION_NEGATIVE && elapsed < 0;

    // Update particles
    for (int i = 0; i < ARR_LEN(sParticles); i++) 
    {
        if (isRising && sParticles[i].position.y > PlatformHeight())
        {
            sParticles[i].position.y = -sParticles[i].size;
            sParticles[i].position.x = RandomRange(0, PlatformWidth());
        }
        else if (!isRising && sParticles[i].position.y < -sParticles[i].size)
        {
            sParticles[i].position.y = PlatformHeight();
            sParticles[i].position.x = RandomRange(0, PlatformWidth());
        }

        float multiplier = isRising ? 1 : -1;
        float speed = sParticles[i].speed * multiplier;
        sParticles[i].position.y += deltaTime * speed;

        RenderPacket packet;
        packet.color = sParticles[i].color;
        packet.src.width = 1;
        packet.src.height = 1;
        packet.src.x = 5;
        packet.src.y = 5;
        packet.dest.width = sParticles[i].size;
        packet.dest.height = sParticles[i].size;
        packet.dest.x = sParticles[i].position.x;
        packet.dest.y = sParticles[i].position.y;
        PlatformRenderSubmit(packet);
    }

    // Update time text
    TimeString time = GetElapsedMinutes();
    Color color = IsRectHovered(time.rect) ? COLOR_HOVERED : COLOR_DEFAULT;

    for (int i = 0; i < time.length; i++)
    {
        u32 index = (u32)time.data[i] - (int)'0';
        u32 offset = i * DST_SPACING;

        RenderPacket packet;
        packet.color = color;
        packet.src.width = SRC_SIZE;
        packet.src.height = SRC_SIZE;
        packet.src.x = index * SRC_SIZE;
        packet.src.y = SRC_SIZE;
        packet.dest.width = DST_SIZE;
        packet.dest.height = DST_SIZE;
        packet.dest.x = time.rect.x + offset;
        packet.dest.y = time.rect.y;
        PlatformRenderSubmit(packet);
    }

    // Write-back updated state
    sState->elapsed = elapsed;
    sState->direction = direction;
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

    f32 t = (f32)x / (f32)U32_MAX;
    return Lerp(min, max, t);
}

static bool
IsRectHovered(Rect rect)
{
    Vector2 mousePos = PlatformMousePosition();
    bool isHoveredX = mousePos.x > rect.x && mousePos.x < rect.x + rect.width;
    bool isHoveredY = mousePos.y > rect.y && mousePos.y < rect.y + rect.height;
    bool isHovered = isHoveredX && isHoveredY;
    return isHovered;
}

static TimeString
GetElapsedMinutes()
{
    u32 minutes = 0;
    u32 seconds = Abs(sState->elapsed);

    while (seconds >= 60)
    {
        seconds -= 60;
        minutes++;
    }

    u32 centerY = (u32)(PlatformHeight() * 0.5);
    u32 centerX = (u32)(PlatformWidth() * 0.5);

    TimeString result;
    result.length = ToString(minutes, result.data);
    result.rect.width = DST_SPACING * result.length * 1.25;
    result.rect.height = DST_SIZE;
    result.rect.x = centerX - result.rect.width * 0.5f;
    result.rect.y = centerY - result.rect.height * 0.5f;
    return result;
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
ToString(u32 value, char *buffer)
{
    // Split the value into digits
    u32 carry = value;

    for (u8 i = 0; i < MAX_DIGITS; i++)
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
    s8 length = MAX_DIGITS;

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

    // Convert to ascii
    for (s8 i = 0; i < length; i++)
    {
        buffer[i] = '0' + buffer[i];
    }

    return length;
}

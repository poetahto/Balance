#include "timesplit.cpp"

#define WIN32_LEAN_AND_MEAN 

#include <Windows.h>
#include <Windowsx.h>
#include <d3d11.h>

#pragma comment(lib, "user32")
#pragma comment(lib, "kernel32")
#pragma comment(lib, "d3d11")

#define ASSERT(expr) if (!expr) *(int *)0

#define WINDOW_WIDTH 150
#define WINDOW_HEIGHT 100
#define CONFIG_FILE_NAME "config.bin"
#define MAX_RECTS 30

struct Resource
{
    void *data;
    int length;
};

struct Vertex
{
    float pos[2];
    float uv[2];
    float tint;
};

struct RenderQueue
{
    int count;
    float positions[MAX_RECTS][6][2];
    float texcoords[MAX_RECTS][6][2];
    float tints[MAX_RECTS];
};

// TODO(poe): typo? also make clear overlap/diff from "State" struct
struct PersistantConfig
{
    POINT windowPosition;
    struct State state;
};

static LRESULT 
WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

static Resource
Win32LoadResource(const char *name, const char *type);

static HWND sHwnd;
static RenderQueue sRenderQueue;
static PersistantConfig sConfig;
static int sAtlasWidth;
static int sAtlasHeight;
static bool sIsDragging;
static POINT sDragOrigin;
static POINT sWindowOrigin;
static ID3D11Device *sDevice;
static ID3D11DeviceContext *sContext;
static IDXGISwapChain *sSwapChain;
static ID3D11RenderTargetView *sBackbufferRtv;
static ID3D11Buffer *sVertexBuffer;
static bool sWindowVisible;

extern "C"
{
    void
    WinMainCRTStartup()
    {
        WinMain(GetModuleHandle(NULL), NULL, 0, 0);
        ExitProcess(0);
    }
}

BOOL 
MonitorEnumProc(HMONITOR monitor, HDC hdc, LPRECT rect, LPARAM userData)
{
    MONITORINFO info;
    info.cbSize = sizeof(MONITORINFO);
    GetMonitorInfo(monitor, &info);

    if (PtInRect(&info.rcMonitor, sConfig.windowPosition))
    {
        sWindowVisible = true;
        return FALSE;
    }

    return TRUE;
}

int
WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmdLine, int showCmd)
{
    sIsDragging = false;
    sRenderQueue.count = 0;

    // Read persistent config from disk
    {
        HANDLE file = CreateFile(
                CONFIG_FILE_NAME, 
                GENERIC_READ,           // Usage
                0,                      // Sharing
                NULL,                   // Security
                OPEN_ALWAYS,            // Creation
                FILE_ATTRIBUTE_NORMAL,  // Flags
                NULL);                  // Template

        DWORD bytesRead;
        ReadFile(file, &sConfig, sizeof(sConfig), &bytesRead, NULL);
        CloseHandle(file);

        // NOTE(poe): Since this window doesn't show up in the alt-tab or
        // task bar, it is important to ensure it is visible at all times.
        // We explicitly iterate the monitors to ensure we are on-screen.
        sWindowVisible = false;
        EnumDisplayMonitors(NULL, NULL, MonitorEnumProc, 0);

        if (!sWindowVisible)
        {
            sConfig.windowPosition.x = 0;
            sConfig.windowPosition.y = 0;
        }
    }

    // Create window
    {
        WNDCLASS wndClass = {};
        wndClass.lpfnWndProc = WndProc;
        wndClass.hCursor = LoadCursor(NULL, IDC_ARROW);
        wndClass.lpszClassName = "Time Split";
        RegisterClass(&wndClass);

        DWORD styleEx = 0;
        styleEx |= WS_EX_TOPMOST;       // Always on top
        styleEx |= WS_EX_LAYERED;       // Semi-transparent (configured later)
        styleEx |= WS_EX_TOOLWINDOW;    // No alt-tab window, hidden

        DWORD style = 0;
        style |= WS_POPUP;

        sHwnd = CreateWindowEx(
                styleEx,                 // ex style
                wndClass.lpszClassName,  // class
                "Balance",               // title
                style,                   // flags
                sConfig.windowPosition.x,// x
                sConfig.windowPosition.y,// y
                WINDOW_WIDTH,            // width
                WINDOW_HEIGHT,           // height
                NULL,                    // parent
                NULL,                    // menu
                GetModuleHandle(NULL),   // instance
                NULL);                   // param

        SetLayeredWindowAttributes(sHwnd, 0, (int)(255 * 0.9f), LWA_ALPHA);
    }

    // Setup Dx11 state
    {
        DXGI_SWAP_CHAIN_DESC scd = {};
        scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scd.BufferCount = 2;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.OutputWindow = sHwnd;
        scd.SampleDesc.Count = 1;
        scd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
        scd.Windowed = true;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_0 };
        D3D11CreateDeviceAndSwapChain(
                NULL, D3D_DRIVER_TYPE_HARDWARE, 
                NULL, D3D11_CREATE_DEVICE_DEBUG,
                featureLevels, ARR_LEN(featureLevels),
                D3D11_SDK_VERSION, 
                &scd, 
                &sSwapChain, 
                &sDevice, 
                NULL, 
                &sContext);

        ID3D11Texture2D *backbufferTex; 
        sSwapChain->GetBuffer(0, IID_PPV_ARGS(&backbufferTex));
        sDevice->CreateRenderTargetView(backbufferTex, NULL, &sBackbufferRtv);
        backbufferTex->Release();

        D3D11_VIEWPORT viewport;
        viewport.Width = WINDOW_WIDTH;
        viewport.Height = WINDOW_HEIGHT;
        viewport.MaxDepth = 1;
        viewport.MinDepth = 0;
        sContext->RSSetViewports(1, &viewport);
        
        // NOTE(poe): All renderer calls happen via lookups into a 2D atlas 
        // texture. We set up all of this state once at initialization.
        // Important binary data is stored within the executable using 
        // win32 resources
        Resource vsRes = Win32LoadResource("VertexShader", "CUSTOM");
        Resource psRes = Win32LoadResource("PixelShader", "CUSTOM");
        Resource bmpRes = Win32LoadResource("Atlas", "CUSTOM");

        // NOTE(poe): Quick and dirty BMP loading 
        // https://en.wikipedia.org/wiki/BMP_file_format#DIBs_in_memory
        char *atlasBmpData = (char *)bmpRes.data;
        int atlasPixelOffset = *(int *)(atlasBmpData + 0x0A);
        sAtlasWidth = *(int *)(atlasBmpData + 0x12);
        sAtlasHeight = *(int *)(atlasBmpData + 0x16);
        char *atlasPixels = atlasBmpData + atlasPixelOffset;

        // NOTE(poe): we just assume the BMP we load is this format. This could
        // fail (BMPs can have different formats), but this is simple
        DXGI_FORMAT atlasFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

        D3D11_TEXTURE2D_DESC atlasTexDesc = {};
        atlasTexDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        atlasTexDesc.Format = atlasFormat;
        atlasTexDesc.Width = sAtlasWidth;
        atlasTexDesc.Height = sAtlasHeight;
        atlasTexDesc.ArraySize = 1;
        atlasTexDesc.MipLevels = 1;
        atlasTexDesc.SampleDesc.Count = 1;
        atlasTexDesc.Usage = D3D11_USAGE_IMMUTABLE;
        D3D11_SUBRESOURCE_DATA atlasData = {};
        atlasData.pSysMem = atlasPixels;
        atlasData.SysMemPitch = sAtlasWidth * 4;
        ID3D11Texture2D *atlasTex;
        sDevice->CreateTexture2D(&atlasTexDesc, &atlasData, &atlasTex);
        D3D11_SHADER_RESOURCE_VIEW_DESC atlasSrvDesc = {};
        atlasSrvDesc.Format = atlasFormat;
        atlasSrvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        atlasSrvDesc.Texture2D.MipLevels = -1;
        ID3D11ShaderResourceView *atlasSrv;
        sDevice->CreateShaderResourceView(atlasTex, &atlasSrvDesc, &atlasSrv);
        atlasTex->Release();
        sContext->PSSetShaderResources(0, 1, &atlasSrv);

        D3D11_SAMPLER_DESC atlasSamplerDesc = {};
        atlasSamplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        atlasSamplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        atlasSamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        atlasSamplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        ID3D11SamplerState *atlasSampler;
        sDevice->CreateSamplerState(&atlasSamplerDesc, &atlasSampler);
        sContext->PSSetSamplers(0, 1, &atlasSampler);

        ID3D11VertexShader *atlasVs;
        sDevice->CreateVertexShader(vsRes.data, vsRes.length, NULL, &atlasVs);
        sContext->VSSetShader(atlasVs, NULL, 0);

        ID3D11PixelShader *atlasPs;
        sDevice->CreatePixelShader(psRes.data, psRes.length, NULL, &atlasPs);
        sContext->PSSetShader(atlasPs, NULL, 0);

        // NOTE(poe): Vertex buffer is updated every frame with tinted,
        // UV-shifted rects in screen space via Update code.
        int vertexBufferBytes = MAX_RECTS * sizeof(Vertex) * 6;
        D3D11_BUFFER_DESC vbd = {};
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.ByteWidth = vertexBufferBytes;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        sDevice->CreateBuffer(&vbd, NULL, &sVertexBuffer);
        UINT stride = sizeof(Vertex);
        UINT offset = 0;
        sContext->IASetVertexBuffers(0, 1, &sVertexBuffer, &stride, &offset);
        sContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        D3D11_INPUT_ELEMENT_DESC elements[] = 
        {
            {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 
                D3D11_APPEND_ALIGNED_ELEMENT},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 
                D3D11_APPEND_ALIGNED_ELEMENT},
            {"COLOR", 0, DXGI_FORMAT_R32_FLOAT, 0, 
                D3D11_APPEND_ALIGNED_ELEMENT},
        };

        ID3D11InputLayout *layout;
        sDevice->CreateInputLayout(
                elements, 3, 
                vsRes.data, vsRes.length, 
                &layout);
        sContext->IASetInputLayout(layout);
    }

    // TODO(poe): Timing is handled like a classic game, but since this 
    // is a timer app, maybe syncing the deltaTime to a 1-second interval 
    // would be more effecient. High-FPS (or even consistent time-step) 
    // not needed?
    LARGE_INTEGER tickFrequency;
    QueryPerformanceFrequency(&tickFrequency);
    LARGE_INTEGER lastTick;
    QueryPerformanceCounter(&lastTick);

    Start(&sConfig.state);
    bool isRunning = true;
    ShowWindow(sHwnd, SW_SHOW);

    while (isRunning) 
    {
        MSG msg;

        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) 
        {
            if (msg.message == WM_QUIT) 
            {
                isRunning = false;
            }

            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        LARGE_INTEGER currentTick;
        QueryPerformanceCounter(&currentTick);
        LONGLONG elapsedTicks = currentTick.QuadPart - lastTick.QuadPart;
        float deltaTime = (float)elapsedTicks / (float)tickFrequency.QuadPart;
        lastTick = currentTick;

        Update(deltaTime);

        // Render
        float clearColor[] = {0, 0, 0, 1};
        sContext->ClearRenderTargetView(sBackbufferRtv, clearColor);
        D3D11_MAPPED_SUBRESOURCE resource;
        sContext->Map(sVertexBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &resource);
        Vertex (*vertices)[6] = (Vertex(*)[6])resource.pData;

        for (int i = 0; i < sRenderQueue.count; i++)
        {
            for (int j = 0; j < 6; j++)
            {
                vertices[i][j].tint = sRenderQueue.tints[i];
                vertices[i][j].pos[0] = sRenderQueue.positions[i][j][0];
                vertices[i][j].pos[1] = sRenderQueue.positions[i][j][1];
                vertices[i][j].uv[0] = sRenderQueue.texcoords[i][j][0];
                vertices[i][j].uv[1] = sRenderQueue.texcoords[i][j][1];
            }
        }

        sContext->Unmap(sVertexBuffer, 0);
        sContext->OMSetRenderTargets(1, &sBackbufferRtv, NULL);
        sContext->Draw(sRenderQueue.count * 6, 0);
        sSwapChain->Present(1, 0);
        sRenderQueue.count = 0;
    }

    // Save persistent config to disk
    {
        HANDLE file = CreateFile(
                CONFIG_FILE_NAME, 
                GENERIC_WRITE,          // Usage
                0,                      // Sharing
                NULL,                   // Security
                OPEN_ALWAYS,            // Creation
                FILE_ATTRIBUTE_NORMAL,  // Flags
                NULL);                  // Template
        DWORD bytesRead;
        WriteFile(file, &sConfig, sizeof(sConfig), &bytesRead, NULL);
        CloseHandle(file);
    }
}

MouseState
PlatformMouseState()
{
    POINT mousePosition;
    GetCursorPos(&mousePosition);
    ScreenToClient(sHwnd, &mousePosition);

    MouseState state;
    state.x = mousePosition.x;
    state.y = mousePosition.y;
    state.isHeld = GetKeyState(VK_LBUTTON) < 0;
    return state;
}

int 
PlatformWidth()
{
    return WINDOW_WIDTH;
}

int 
PlatformHeight()
{
    return WINDOW_HEIGHT;
}

static void
ScaleRect(struct Rect *rect, float width, float height)
{
    rect->x *= width;
    rect->y *= height;
    rect->width *= width;
    rect->height *= height;
}

static void
WriteVertexRect(struct Rect rect, float buffer[6][2])
{
    float minX = rect.x;
    float minY = rect.y;
    float maxX = rect.x + rect.width;
    float maxY = rect.y + rect.height;

    buffer[0][0] = minX;
    buffer[0][1] = minY;
    buffer[1][0] = minX;
    buffer[1][1] = maxY;
    buffer[2][0] = maxX;
    buffer[2][1] = maxY;
    buffer[3][0] = maxX;
    buffer[3][1] = maxY;
    buffer[4][0] = maxX;
    buffer[4][1] = minY;
    buffer[5][0] = minX;
    buffer[5][1] = minY;
}

void
PlatformRenderSubmit(RenderPacket packet)
{
    ScaleRect(&packet.src, 1.0f / sAtlasWidth, 1.0f / sAtlasHeight);
    ScaleRect(&packet.dest, 2.0f / WINDOW_WIDTH, 2.0f / WINDOW_HEIGHT);
    packet.dest.x--;
    packet.dest.y--;
    int i = sRenderQueue.count;
    WriteVertexRect(packet.src, sRenderQueue.texcoords[i]);
    WriteVertexRect(packet.dest, sRenderQueue.positions[i]);
    sRenderQueue.tints[i] = packet.tint;
    sRenderQueue.count++;
}

static Resource
Win32LoadResource(const char *name, const char *type)
{
    HRSRC resInfo = FindResource(NULL, name, type);
    ASSERT(resInfo != NULL && "Failed to find resource");

    HGLOBAL resData = LoadResource(NULL, resInfo);
    ASSERT(resData != NULL && "Failed to load resource");

    void *resPtr = LockResource(resData);
    ASSERT(resPtr != NULL && "Failed to lock resource");

    Resource resource;
    resource.data = resPtr;
    resource.length = SizeofResource(NULL, resInfo);
    return resource;
}

static LRESULT 
WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) 
{
    switch (message) 
    {
        // TODO(poe): context menu with state controls, quit
        
        case WM_DESTROY: 
        {
            PostQuitMessage(0);
            break;
        }
        case WM_LBUTTONDOWN:
        {
            sIsDragging = true;
            SetCapture(window);

            RECT rect;
            GetWindowRect(window, &rect);
            sWindowOrigin.x = rect.left;
            sWindowOrigin.y = rect.top;

            sDragOrigin.x = GET_X_LPARAM(lParam);
            sDragOrigin.y = GET_Y_LPARAM(lParam);
            ClientToScreen(window, &sDragOrigin);
            break;
        }
        case WM_LBUTTONUP:
        {
            sIsDragging = false;
            ReleaseCapture();
            break;
        }
        case WM_MOUSEMOVE:
        {
            if (sIsDragging)
            {
                POINT dragPos;
                dragPos.x = (int)(short)LOWORD(lParam);
                dragPos.y = (int)(short)HIWORD(lParam);
                ClientToScreen(window, &dragPos);

                int offsetX = dragPos.x - sDragOrigin.x;
                int offsetY = dragPos.y - sDragOrigin.y;
                int posX = sWindowOrigin.x + offsetX;
                int posY = sWindowOrigin.y + offsetY;

                MoveWindow(
                        window, 
                        posX, posY, 
                        WINDOW_WIDTH, WINDOW_HEIGHT, 
                        TRUE);
            }

            break;
        }
        case WM_KEYDOWN:
        {
            if (wParam == VK_ESCAPE)
            {
                PostQuitMessage(0);
            }

            break;
        }
        case WM_MOVE:
        {
            RECT rect;
            GetWindowRect(window, &rect);
            sConfig.windowPosition.x = rect.left;
            sConfig.windowPosition.y = rect.top;
        }
        default: 
        {
            return DefWindowProc(window, message, wParam, lParam);
        }
    }

    return 0;
}

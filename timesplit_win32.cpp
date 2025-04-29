#include "timesplit.h"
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
#define MAX_VERTICES 30

struct Texture
{
    ID3D11ShaderResourceView *srv;
};

struct Resource
{
    void *data;
    int length;
};

struct Vertex
{
    Vector2 pos;
    Vector2 uv;
    Color color;
};

struct PersistantConfig
{
    int windowX;
    int windowY;
    State state;
};

// NOTE(poe): In order to make the executable truely portable, binary data
// is packed within the executable using the Win32 resource system.
// See file "timesplit.rc"
static Resource
Win32LoadResource(const char *name, const char *type);

static LRESULT 
WndProc(HWND window, u32 message, WPARAM wParam, LPARAM lParam);

static void
Win32Start();

static void *
Win32Alloc(u32 size);

static void
Win32Free(void *buffer);

static void *
Win32Realloc(void *buffer, u32 size);

static HWND sHwnd;
static RenderPacket *sRenderQueue;
static u32 sRenderQueueCount;
static u32 sRenderQueueCapacity;
static Vertex *sStagingVertexBuffer; // TODO(poe): is this really needed?
static u32 sVertexBufferCapacity;
static PersistantConfig sConfig;
static Vector2 sAtlasSize;
static bool sIsDragging;
static POINT sDragOrigin;
static POINT sWindowOrigin;
static int sClientWidth;
static int sClientHeight;

static ID3D11Device *sDevice;
static ID3D11DeviceContext *sContext;
static IDXGISwapChain *sSwapChain;
static ID3D11RenderTargetView *sBackbufferRtv;
static ID3D11Buffer *sVertexBuffer;

extern "C"
{
    void
    WinMainCRTStartup()
    {
        WinMain(GetModuleHandle(NULL), NULL, 0, 0);
        ExitProcess(0);
    }
}

int
WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmdLine, int showCmd)
{
    sIsDragging = false;

    // TODO(poe): read config as plaintext
    // Read persistent config from disk
    {
        // Reasonable window defaults
        sConfig.windowX = CW_USEDEFAULT;
        sConfig.windowY = CW_USEDEFAULT;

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
                sConfig.windowX,         // x
                sConfig.windowY,         // y
                WINDOW_WIDTH,            // width
                WINDOW_HEIGHT,           // height
                NULL,                    // parent
                NULL,                    // menu
                GetModuleHandle(NULL),   // instance
                NULL);                   // param

        SetLayeredWindowAttributes(sHwnd, 0, (int)(255 * 0.9f), LWA_ALPHA);

        RECT rect;
        GetClientRect(sHwnd, &rect);
        sClientWidth = rect.right - rect.left;
        sClientHeight = rect.bottom - rect.top;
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
        viewport.Width = sClientWidth;
        viewport.Height = sClientHeight;
        viewport.MaxDepth = 1;
        viewport.MinDepth = 0;
        sContext->RSSetViewports(1, &viewport);
        
        // NOTE(poe): All renderer calls happen via lookups into a 2D atlas 
        // texture. We set up all of this state once at initialization.
        // Important binary data is stored within the executable using 
        // win32 resources
        Resource vsRes = Win32LoadResource("ShaderVs", "CUSTOM");
        Resource psRes = Win32LoadResource("ShaderPs", "CUSTOM");
        Resource bmpRes = Win32LoadResource("Atlas", "CUSTOM");

        // TODO(poe): could cut a lot of filesize down by compressing the atlas: would be really simple,
        // RLE would do well
        // NOTE(poe): Quick and dirty BMP loading 
        // https://en.wikipedia.org/wiki/BMP_file_format#DIBs_in_memory
        char *atlasBmpData = (char *)bmpRes.data;
        int atlasPixelOffset = *(int *)(atlasBmpData + 0x0A);
        int atlasWidth = *(int *)(atlasBmpData + 0x12);
        int atlasHeight = *(int *)(atlasBmpData + 0x16);
        char *atlasPixels = atlasBmpData + atlasPixelOffset;
        sAtlasSize = {(float)atlasWidth, (float)atlasHeight};

        // NOTE(poe): we just assume the BMP we load is this format. This could
        // fail (BMPs can have different formats), but this is simple
        DXGI_FORMAT atlasFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

        D3D11_TEXTURE2D_DESC atlasTexDesc = {};
        atlasTexDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        atlasTexDesc.Format = atlasFormat;
        atlasTexDesc.Width = atlasWidth;
        atlasTexDesc.Height = atlasHeight;
        atlasTexDesc.ArraySize = 1;
        atlasTexDesc.MipLevels = 1;
        atlasTexDesc.SampleDesc.Count = 1;
        atlasTexDesc.Usage = D3D11_USAGE_IMMUTABLE;
        D3D11_SUBRESOURCE_DATA atlasData = {};
        atlasData.pSysMem = atlasPixels;
        atlasData.SysMemPitch = atlasWidth * 4;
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
        sVertexBufferCapacity = MAX_VERTICES;
        int vertexBufferBytes = sVertexBufferCapacity * sizeof(Vertex) * 6;
        D3D11_BUFFER_DESC vbd = {};
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.ByteWidth = vertexBufferBytes;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        sDevice->CreateBuffer(&vbd, NULL, &sVertexBuffer);
        sStagingVertexBuffer = (Vertex *)Win32Alloc(vertexBufferBytes);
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
            {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 
                D3D11_APPEND_ALIGNED_ELEMENT},
        };

        ID3D11InputLayout *layout;
        sDevice->CreateInputLayout(
                elements, 3, 
                vsRes.data, vsRes.length, 
                &layout);
        sContext->IASetInputLayout(layout);
    }

    // NOTE(poe): This is where pending render requests are stored 
    // until rendering actually begins
    sRenderQueueCapacity = MAX_VERTICES;
    sRenderQueueCount = 0;
    int renderQueueBytes = sizeof(RenderPacket) * sRenderQueueCapacity;
    sRenderQueue = (RenderPacket *)Win32Alloc(renderQueueBytes);

    // TODO(poe): Timing is handled like a classic game, but since this 
    // is a timer app, maybe syncing the deltaTime to a 1-second interval 
    // would be more effecient. High-FPS (or even consistent time-step) 
    // not needed?
    LARGE_INTEGER countsPerSecond;
    QueryPerformanceFrequency(&countsPerSecond);
    LARGE_INTEGER lastCount;
    QueryPerformanceCounter(&lastCount);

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

        LARGE_INTEGER currentCount;
        QueryPerformanceCounter(&currentCount);
        LONGLONG elapsedCounts = currentCount.QuadPart - lastCount.QuadPart;
        f32 deltaTime = (f32)elapsedCounts / (f32)countsPerSecond.QuadPart;
        lastCount = currentCount;

        Update(deltaTime);

        // Render
        f32 clearColor[] = {0, 0, 0, 1};
        sContext->ClearRenderTargetView(sBackbufferRtv, clearColor);

        for (int i = 0; i < sRenderQueueCount; i++)
        {
            Vector2 min, max;
            RenderPacket packet = sRenderQueue[i];
            int vi = i * 6;

            for (int j = 0; j < 6; j++)
            {
                sStagingVertexBuffer[vi + j].color = packet.color;
            }

            min = {
                (float)packet.src.x / sAtlasSize.x, 
                (float)packet.src.y / sAtlasSize.y,
            };

            max = {
                min.x + (float)packet.src.width / sAtlasSize.x, 
                min.y + (float)packet.src.height / sAtlasSize.y,
            };

            sStagingVertexBuffer[vi + 0].uv = {min.x, min.y};
            sStagingVertexBuffer[vi + 1].uv = {min.x, max.y};
            sStagingVertexBuffer[vi + 2].uv = {max.x, max.y};
            sStagingVertexBuffer[vi + 3].uv = {max.x, max.y};
            sStagingVertexBuffer[vi + 4].uv = {max.x, min.y};
            sStagingVertexBuffer[vi + 5].uv = {min.x, min.y};

            min = {
                (float)packet.dest.x / sClientWidth * 2 - 1, 
                (float)packet.dest.y / sClientHeight * 2 - 1,
            };

            max = {
                min.x + (float)packet.dest.width / sClientWidth * 2, 
                min.y + (float)packet.dest.height / sClientHeight * 2,
            };

            sStagingVertexBuffer[vi + 0].pos = {min.x, min.y};
            sStagingVertexBuffer[vi + 1].pos = {min.x, max.y};
            sStagingVertexBuffer[vi + 2].pos = {max.x, max.y};
            sStagingVertexBuffer[vi + 3].pos = {max.x, max.y};
            sStagingVertexBuffer[vi + 4].pos = {max.x, min.y};
            sStagingVertexBuffer[vi + 5].pos = {min.x, min.y};
        }

        D3D11_MAPPED_SUBRESOURCE resource;
        sContext->Map(sVertexBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &resource);
        int vertexBufferSize = sizeof(Vertex) * sRenderQueueCount * 6;
        memcpy(resource.pData, sStagingVertexBuffer, vertexBufferSize);
        sContext->Unmap(sVertexBuffer, 0);
        sContext->OMSetRenderTargets(1, &sBackbufferRtv, NULL);
        sContext->Draw(sRenderQueueCount * 6, 0);
        sSwapChain->Present(1, 0);
        sRenderQueueCount = 0;
    }

    // TODO(poe): save config as plaintext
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

Vector2
PlatformMousePosition()
{
    POINT mousePosition;
    GetCursorPos(&mousePosition);
    ScreenToClient(sHwnd, &mousePosition);
    return {(float)mousePosition.x, (float)mousePosition.y};
}

u32 
PlatformWidth()
{
    return sClientWidth;
}

u32 
PlatformHeight()
{
    return sClientHeight;
}

void
PlatformRenderSubmit(RenderPacket packet)
{
    if (sRenderQueueCount + 1 > sRenderQueueCapacity)
    {
        sRenderQueueCapacity *= 2;
        int size = sizeof(RenderPacket) * sRenderQueueCapacity;
        sRenderQueue = (RenderPacket *)Win32Realloc(sRenderQueue, size);
    }

    sRenderQueue[sRenderQueueCount] = packet;
    sRenderQueueCount++;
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
WndProc(HWND window, u32 message, WPARAM wParam, LPARAM lParam) 
{
    switch (message) 
    {
        case WM_DESTROY: 
        {
            PostQuitMessage(0);
            break;
        }
        case WM_LBUTTONDOWN:
        {
            sIsDragging = true;
            RECT rect;
            GetWindowRect(window, &rect);
            sWindowOrigin.x = rect.left;
            sWindowOrigin.y = rect.top;
            SetCapture(window);
            sDragOrigin.x = GET_X_LPARAM(lParam);
            sDragOrigin.y = GET_Y_LPARAM(lParam);
            ClientToScreen(window, &sDragOrigin);
            OnMouseClick();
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
            bool justPressed = (lParam & (1 << 30)) == 0;

            if (justPressed && wParam == VK_ESCAPE)
            {
                PostQuitMessage(0);
            }

            if (justPressed && wParam == VK_BACK)
            {
                // TODO(poe): context menu with start, pause, reset controls would be cool
                sConfig.state.elapsed = 0;
                sConfig.state.direction = DIRECTION_POSITIVE;
            }

            break;
        }
        case WM_MOVE:
        {
            RECT rect;
            GetWindowRect(window, &rect);
            sConfig.windowX = rect.left;
            sConfig.windowY = rect.top;
        }
        default: 
        {
            return DefWindowProc(window, message, wParam, lParam);
        }
    }

    return 0;
}

static void *
Win32Alloc(u32 bytes)
{
    HANDLE heap = GetProcessHeap();
    return HeapAlloc(heap, HEAP_ZERO_MEMORY, bytes);
}

static void *
Win32Realloc(void *buffer, u32 size)
{
    HANDLE heap = GetProcessHeap();
    return HeapReAlloc(heap, HEAP_ZERO_MEMORY, buffer, size);
}

static void
Win32Free(void *buffer)
{
    HANDLE heap = GetProcessHeap();
    HeapFree(heap, 0, buffer);
}

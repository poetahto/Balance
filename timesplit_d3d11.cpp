#include "timesplit.hpp"
#include <d3d11.h>

#pragma comment(lib, "d3d11")

#define MAX_RECTS 30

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

static RenderQueue sRenderQueue;
static int sAtlasWidth;
static int sAtlasHeight;
static ID3D11DeviceContext *sContext;
static IDXGISwapChain *sSwapChain;
static ID3D11RenderTargetView *sBackbufferRtv;
static ID3D11Buffer *sVertexBuffer;

static void ScaleRect(Rect *rect, float width, float height)
{
    rect->x *= width;
    rect->y *= height;
    rect->width *= width;
    rect->height *= height;
}

static void WriteVertexRect(Rect rect, float buffer[6][2])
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

void R_Startup()
{
    sRenderQueue.count = 0;

    // Setup Dx11 state
    {
        UINT flags = 0;

#ifndef NDEBUG
        flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

        ID3D11Device *device;
        DXGI_SWAP_CHAIN_DESC scd = {};
        scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scd.BufferCount = 2;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.OutputWindow = (HWND)OS_GetNativeWindowHandle();
        scd.SampleDesc.Count = 1;
        scd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
        scd.Windowed = true;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        D3D_FEATURE_LEVEL featureLevels[] = {D3D_FEATURE_LEVEL_11_0};
        D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, featureLevels,
                                      ARR_LEN(featureLevels), D3D11_SDK_VERSION, &scd, &sSwapChain, &device, NULL,
                                      &sContext);

        ID3D11Texture2D *backbufferTex;
        sSwapChain->GetBuffer(0, IID_PPV_ARGS(&backbufferTex));
        device->CreateRenderTargetView(backbufferTex, NULL, &sBackbufferRtv);
        backbufferTex->Release();

        D3D11_VIEWPORT viewport;
        viewport.Width = WINDOW_WIDTH;
        viewport.Height = WINDOW_HEIGHT;
        viewport.MaxDepth = 1;
        viewport.MinDepth = 0;
        sContext->RSSetViewports(1, &viewport);

        // Render packets lookup into a 2D atlas texture, stored as a BMP.
        // Important binary data is stored within the executable
        // using win32 resources.
        Resource bmpRes = OS_LoadResource("Atlas");
        Resource vsRes = OS_LoadResource("VertexShader");
        Resource psRes = OS_LoadResource("PixelShader");

        // Quick and dirty BMP loading.
        // https://en.wikipedia.org/wiki/BMP_file_format#DIBs_in_memory
        char *atlasBmpData = (char *)bmpRes.data;
        int atlasPixelOffset = *(int *)(atlasBmpData + 0x0A);
        sAtlasWidth = *(int *)(atlasBmpData + 0x12);
        sAtlasHeight = *(int *)(atlasBmpData + 0x16);
        char *atlasPixels = atlasBmpData + atlasPixelOffset;

        // We just assume the BMP matches this format. This could fail
        // (BMPs can have different formats), but this is simple and works.
        DXGI_FORMAT atlasFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

        ID3D11ShaderResourceView *atlasSrv;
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
        device->CreateTexture2D(&atlasTexDesc, &atlasData, &atlasTex);
        D3D11_SHADER_RESOURCE_VIEW_DESC atlasSrvDesc = {};
        atlasSrvDesc.Format = atlasFormat;
        atlasSrvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        atlasSrvDesc.Texture2D.MipLevels = -1;
        device->CreateShaderResourceView(atlasTex, &atlasSrvDesc, &atlasSrv);
        atlasTex->Release();
        sContext->PSSetShaderResources(0, 1, &atlasSrv);

        ID3D11SamplerState *atlasSampler;
        D3D11_SAMPLER_DESC atlasSamplerDesc = {};
        atlasSamplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        atlasSamplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        atlasSamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        atlasSamplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        device->CreateSamplerState(&atlasSamplerDesc, &atlasSampler);
        sContext->PSSetSamplers(0, 1, &atlasSampler);

        ID3D11VertexShader *atlasVs;
        device->CreateVertexShader(vsRes.data, vsRes.length, NULL, &atlasVs);
        sContext->VSSetShader(atlasVs, NULL, 0);

        ID3D11PixelShader *atlasPs;
        device->CreatePixelShader(psRes.data, psRes.length, NULL, &atlasPs);
        sContext->PSSetShader(atlasPs, NULL, 0);

        // Vertex buffer is updated every frame with tinted,
        // UV-shifted rects in screen space.
        D3D11_BUFFER_DESC vbd = {};
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.ByteWidth = MAX_RECTS * sizeof(Vertex) * 6;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        device->CreateBuffer(&vbd, NULL, &sVertexBuffer);
        UINT stride = sizeof(Vertex);
        UINT offset = 0;
        sContext->IASetVertexBuffers(0, 1, &sVertexBuffer, &stride, &offset);
        sContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        D3D11_INPUT_ELEMENT_DESC elements[3] = {};
        elements[0].SemanticName = "POSITION";
        elements[0].Format = DXGI_FORMAT_R32G32_FLOAT;
        elements[1].SemanticName = "TEXCOORD";
        elements[1].Format = DXGI_FORMAT_R32G32_FLOAT;
        elements[2].SemanticName = "COLOR";
        elements[2].Format = DXGI_FORMAT_R32_FLOAT;

        for (int i = 0; i < ARR_LEN(elements); i++)
        {
            elements[i].AlignedByteOffset = D3D11_APPEND_ALIGNED_ELEMENT;
        }

        ID3D11InputLayout *layout;
        device->CreateInputLayout(elements, 3, vsRes.data, vsRes.length, &layout);
        sContext->IASetInputLayout(layout);
    }
}

void R_Shutdown()
{
}

void R_Submit(RenderPacket packet)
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

void R_Present()
{
    float clearColor[] = {0, 0, 0, 1};
    sContext->ClearRenderTargetView(sBackbufferRtv, clearColor);
    D3D11_MAPPED_SUBRESOURCE resource;
    sContext->Map(sVertexBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &resource);
    Vertex(*vertices)[6] = (Vertex(*)[6])resource.pData;

    for (int i = 0; i < sRenderQueue.count; i++)
    {
        // Each rect has 2 triangles (and 6 vertices).
        // We interleave the vertex attributes, despite it
        // being stored in separate streams.

        // TODO(poe): Experiment with passing the vertex attribute
        // data to the shader in a non-interleaved format, for science.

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

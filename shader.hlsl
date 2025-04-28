struct Attributes
{
    float2 pos : POSITION;
    float2 uv : TEXCOORD;
    float4 color : COLOR;
};

struct Varyings
{
    float4 clipPos : SV_POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD;
};

Texture2D atlas : register(t0);
SamplerState atlasSampler : register(s0);

Varyings VSMain(Attributes input)
{
    Varyings output;
    output.clipPos = float4(input.pos, 0, 1);
    output.color = input.color;
    output.uv = input.uv;
    return output;
}

float4 PSMain(Varyings input) : SV_TARGET
{
    float4 atlasColor = atlas.Sample(atlasSampler, input.uv);

    if (atlasColor.a < 0.5)
    {
        discard;
    }

    return atlasColor * input.color;
}

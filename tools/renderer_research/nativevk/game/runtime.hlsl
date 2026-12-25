// The two R4 effects whose geometry comes with the frame (ABI 14): runtime
// wallmarks into the G-buffer albedo (effects_wallmark.s with stub_default_ma,
// effects_wallmark_blood.ps) and bullet tracers over the final image. Both take
// level_particles::Vertex; its colour is D3DCOLOR, so BGRA in memory.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
Texture2D<float4> image : register(t0);
Texture2D<float4> position : register(t1); // tracers: G-buffer position, view depth in z
Texture2D<uint> objectId : register(t1);   // wallmarks
SamplerState imageSampler : register(s0);

struct Push
{
    row_major float4x4 viewProjection;
    float4 extra; // wallmarks: blood x, y; tracers: the view matrix's depth column
};
[[vk::push_constant]] Push push;

struct Varying
{
    float4 position : SV_Position;
    float4 colour : COLOR0;
    float2 uv : TEXCOORD0;
    float depth : TEXCOORD1;
};

Varying VSMain(float3 at : POSITION, float4 colour : COLOR0, float2 uv : TEXCOORD0)
{
    Varying result;
    result.position = mul(float4(at, 1.0f), push.viewProjection);
    result.colour = colour.bgra;
    result.uv = uv;
    result.depth = dot(float4(at, 1.0f), push.extra);
    return result;
}

// R4's stencil >= 1: geometry pixels only.
void geometryOnly(float4 at)
{
    if (objectId.Load(int3(at.xy, 0)) == 0)
        discard;
}

float4 MultiplyPS(Varying input) : SV_Target0
{
    geometryOnly(input.position);
    float4 result = image.Sample(imageSampler, input.uv);
    result.a *= 1.0f - input.colour.a;
    result.rgb = lerp(input.colour.rgb, result.rgb, result.a);
    clip(result.a - 1e-7f);
    return result;
}

float4 BloodPS(Varying input) : SV_Target0
{
    geometryOnly(input.position);
    float4 result = image.Sample(imageSampler, input.uv);
    result.rgb *= push.extra.x;
    result.a = saturate(result.a * 1.7f - 0.7f) * push.extra.y;
    result.a *= 1.0f - input.colour.a;
    return result;
}

// R4's tracer shader: tex * col.bgra of the D3DCOLOR, the true colour, which
// VSMain already gives.
float4 TracerPS(Varying input) : SV_Target0
{
    float behind = position.Load(int3(input.position.xy, 0)).z;
    if (behind < 0.01f)
        behind = 100000.0f;
    clip(behind - input.depth - 0.1f);
    return image.Sample(imageSampler, input.uv) * input.colour;
}

// The cigarette tip (models_light_red.ps and _low.ps): a flat colour. Drawn with
// the emissive vertex shaders; the pipeline writes RGB only.
float4 TipRedPS() : SV_Target
{
    return float4(1.0f, 0.0f, 0.0f, 1.0f) * 2.0f;
}

float4 TipLowPS() : SV_Target
{
    return float4(1.0f, 1.0f, 1.0f, 1.0f) * 2.0f;
}

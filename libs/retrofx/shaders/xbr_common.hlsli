// What the later passes of xBR share: the game's own picture beside the one the pass before made. MIT.
#include "common.hlsli"

[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
Texture2D u_original : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
SamplerState u_original_sampler : register(s1, space2);

float3 original_at(float2 uv) {
    return u_original.SampleLevel(u_original_sampler, uv, 0).rgb;
}

// All four channels: the passes hand each other numbers, not only colours.
float4 data_at(float2 uv) {
    return u_texture.SampleLevel(u_sampler, uv, 0);
}

static const float3 kLuma = float3(48.0 * 0.299, 48.0 * 0.587, 48.0 * 0.114);

float luma(float3 c) {
    return dot(c, kLuma);
}

float4 luma4(float3 a, float3 b, float3 c, float3 d) {
    return float4(luma(a), luma(b), luma(c), luma(d));
}

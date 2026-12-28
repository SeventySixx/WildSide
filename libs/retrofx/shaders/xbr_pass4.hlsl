// xBR level 4, pass 4: the four quarters' lines are drawn at the size shown.
// Ported to HLSL for retrofx from libretro slang-shaders (edge-smoothing/xbr, xbr-mlv4-multipass).
//
// Hyllian's xBR MultiLevel4 Shader - Pass4
//
// Copyright (C) 2011-2015 Hyllian - sergiogdb@gmail.com
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
#include "xbr_common.hlsli"

float c_df(float3 c1, float3 c2) {
    float3 d = abs(c1 - c2);
    return d.r + d.g + d.b;
}

// The colour a quarter's line points to: its place is packed in six bits.
float3 pixel_of(float info, float2 uv) {
    float3 ax, ay;
    float whole;
    ay.z = round(modf(info / 1.9999, whole)); info = whole;
    ay.y = round(modf(info / 1.9999, whole)); info = whole;
    ay.x = round(modf(info / 1.9999, whole)); info = whole;
    ax.z = round(modf(info / 1.9999, whole)); info = whole;
    ax.y = round(modf(info / 1.9999, whole)); info = whole;
    ax.x = round(info);
    const float3 bin = float3(4.0, 2.0, 1.0);
    return original_at(uv + float2(dot(ax, bin) - 1.9999, dot(ay, bin) - 1.9999) / native_size);
}

float4 main(PSInput input) : SV_Target {
    float2 fp = frac(input.v_uv * native_size) - 0.5;  // place within the pixel
    float2 corner = floor(input.v_uv * native_size) / native_size;
    float2 texel = 1.0 / native_size;
    float scale_factor = output_size.x / native_size.x;

    float4 ulparam = round(data_at(corner + float2(0.25, 0.25) * texel) * 128.0 - 64.0);
    float4 urparam = round(data_at(corner + float2(0.75, 0.25) * texel) * 128.0 - 64.0);
    float4 dlparam = round(data_at(corner + float2(0.25, 0.75) * texel) * 128.0 - 64.0);
    float4 drparam = round(data_at(corner + float2(0.75, 0.75) * texel) * 128.0 - 64.0);

    float3 E = original_at(input.v_uv);
    float3 PX = pixel_of(ulparam.w, input.v_uv);
    float3 PY = pixel_of(urparam.w, input.v_uv);
    float3 PZ = pixel_of(dlparam.w, input.v_uv);
    float3 PW = pixel_of(drparam.w, input.v_uv);

    float3 fp1 = float3(fp, -1.0);
    float4 inc = float4(abs(ulparam.x / ulparam.y), abs(urparam.x / urparam.y), abs(dlparam.x / dlparam.y),
                        abs(drparam.x / drparam.y));
    float4 level = max(inc, 1.0 / inc);

    float4 fx;
    fx.x = saturate(dot(fp1, ulparam.xyz) * scale_factor / (8.0 * level.x) + 0.5);
    fx.y = saturate(dot(fp1, urparam.xyz) * scale_factor / (8.0 * level.y) + 0.5);
    fx.z = saturate(dot(fp1, dlparam.xyz) * scale_factor / (8.0 * level.z) + 0.5);
    fx.w = saturate(dot(fp1, drparam.xyz) * scale_factor / (8.0 * level.w) + 0.5);

    float3 c2 = lerp(E, PY, fx.y);
    float3 c3 = lerp(E, PZ, fx.z);
    float3 c4 = lerp(E, PW, fx.w);
    float3 color = lerp(E, PX, fx.x);
    color = c_df(c2, E) > c_df(color, E) ? c2 : color;
    color = c_df(c3, E) > c_df(color, E) ? c3 : color;
    color = c_df(c4, E) > c_df(color, E) ? c4 : color;
    return float4(color, 1.0);
}

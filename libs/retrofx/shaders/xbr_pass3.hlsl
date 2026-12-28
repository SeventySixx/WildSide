// xBR level 4, pass 3: the line of the edge through each quarter of a pixel, and whose colour lies beyond.
// Ported to HLSL for retrofx from libretro slang-shaders (edge-smoothing/xbr, xbr-mlv4-multipass).
//
// Hyllian's xBR MultiLevel4 Shader - Pass3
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

// Bx, Ay, C
static const float3 lines[13] = {
    float3(4, 4, 4),  float3(4, 4, 3),  float3(4, 4, 2),  float3(8, 4, 2),  float3(4, 8, 2),
    float3(12, 4, 2), float3(4, 12, 2), float3(16, 4, 2), float3(4, 16, 2),
    float3(12, 4, 6), float3(4, 12, 6), float3(16, 4, 6), float3(4, 16, 6)};

float df(float A, float B) {
    return abs(A - B);
}

float4 main(PSInput input) : SV_Target {
    float4 t1 = float4(1.0 / native_size.x, 0.0, 0.0, 1.0 / native_size.y);
	float px;

	float2 pos = frac(input.v_uv * native_size)-float2(0.5, 0.5); // pos = pixel position
	float2 dir = sign(pos); // dir = pixel direction

	float2 g1 = dir*( saturate(-dir.y*dir.x)*t1.zw + saturate( dir.y*dir.x)*t1.xy);
	float2 g2 = dir*( saturate( dir.y*dir.x)*t1.zw + saturate(-dir.y*dir.x)*t1.xy);

	float3 E   = original_at(input.v_uv);
	float3 F   = original_at(input.v_uv + g1);
	float3 H   = original_at(input.v_uv + g2);
	float3 I   = original_at(input.v_uv + g1+g2);
	float3 F4  = original_at(input.v_uv + 2.0*g1);
	float3 H5  = original_at(input.v_uv + 2.0*g2);

	float e = luma(E);
	float f = luma(F);
	float h = luma(H);
	float i = luma(I);
	float f4= luma(F4);
	float h5= luma(H5);

	float4 icomp    = round(saturate(float4(dir.x + dir.y, dir.x - dir.y, -dir.x - dir.y, -dir.x + dir.y))); // choose info component

	float  infoE    = round(255.0 * dot(data_at(input.v_uv), icomp)); // retrieve 1st pass info
	float  infoF    = round(255.0 * dot(data_at(input.v_uv + g1), icomp)); // 1st pass info from neighbor r
	float  infoH    = round(255.0 * dot(data_at(input.v_uv + g2), icomp)); // 1st pass info from neighbor d

	float4 lparam;
	float2 addr;

	if (infoF == 8.0)
	{
		lparam.xyz = lines[12];
		px = float(df(f,f4) <= df(f,i));
		addr.x = 2.*px + saturate(1.0-px);
		addr.y = saturate(1.0-px);
	}
	else if (infoH == 7.0)
	{
		lparam.xyz = lines[11];
		px = float(df(h,h5) <= df(h,i));
		addr.x = saturate(1.0-px);
		addr.y = 2.*px + saturate(1.0-px);
	}
	else if (infoF == 6.0)
	{
		lparam.xyz = lines[10];
		px = float(df(f,f4) <= df(f,i));
		addr.x = 2.*px + saturate(1.0-px);
		addr.y = saturate(1.0-px);
	}
	else if (infoH == 5.0)
	{
		lparam.xyz = lines[9];
		px = float(df(h,h5) <= df(h,i));
		addr.x = saturate(1.0-px);
		addr.y = 2.*px + saturate(1.0-px);
	}
	else
	{
		px = float(df(e,f) <= df(e,h));
		addr.x = px;
		addr.y = saturate(1.0-px);

		lparam.xyz = (infoE == 8.0) ? lines[8] : ((infoE == 7.0) ? lines[7] : ((infoE == 6.0) ? lines[6] : ((infoE == 5.0) ? lines[5] : ((infoE == 4.0) ? lines[4] : ((infoE == 3.0) ? lines[3] : ((infoE == 2.0) ? lines[2] : ((infoE == 1.0) ? lines[1] : lines[0])))))));
	}

	bool inv = (dir.x*dir.y) < 0.0 ? true : false;

	// Rotate address from relative to absolute.
	addr = addr*dir.yx;
	addr = inv ? addr.yx : addr;

	// Rotate straight line equation from relative to absolute.
	lparam.xy = lparam.xy*dir.yx;
	lparam.xy = inv ? lparam.yx : lparam.xy;

	addr.x+=2.0;
	addr.y+=2.0;

	lparam.w = addr.x*8.0 + addr.y;

    return saturate((lparam + 64.0) / 128.0);
}

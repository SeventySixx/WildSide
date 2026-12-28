// xBR level 4, pass 2: an edge that would leave a jagged line is made a shorter one.
// Ported to HLSL for retrofx from libretro slang-shaders (edge-smoothing/xbr, xbr-mlv4-multipass).
//
// Hyllian's xBR MultiLevel4 Shader - Pass2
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

bool4 rd(float4 A, float4 B, float4 C, float4 D) {
    return (abs(C - D) / (abs(A - B) + 0.000000001)) > 2.0;
}

bool4 id(float4 A, float4 B, float4 C, float4 D) {
    return abs(C - D) > abs(A - B);
}

#define T(x, y) (input.v_uv + float2((x), (y)) / source_size)

float4 main(PSInput input) : SV_Target {
	float4 PA = data_at(T(-1, -1));
	float4 PB = data_at(T(0, -1));
	float4 PC = data_at(T(1, -1));

	float4 PD = data_at(T(-1, 0));
	float4 PE = data_at(T(0, 0));
	float4 PF = data_at(T(1, 0));

	float4 PG = data_at(T(-1, 1));
	float4 PH = data_at(T(0, 1));
	float4 PI = data_at(T(1, 1));
	
	float3 A1 = original_at(T(-1, -2));
	float3 B1 = original_at(T(0, -2));
	float3 C1 = original_at(T(1, -2));

	float3 A = original_at(T(-1, -1));
	float3 B = original_at(T(0, -1));
	float3 C = original_at(T(1, -1));

	float3 D = original_at(T(-1, 0));
	float3 E = original_at(T(0, 0));
	float3 F = original_at(T(1, 0));

	float3 G = original_at(T(-1, 1));
	float3 H = original_at(T(0, 1));
	float3 I = original_at(T(1, 1));

	float3 G5 = original_at(T(-1, 2));
	float3 H5 = original_at(T(0, 2));
	float3 I5 = original_at(T(1, 2));

	float3 A0 = original_at(T(-2, -1));
	float3 D0 = original_at(T(-2, 0));
	float3 G0 = original_at(T(-2, 1));

	float3 C4 = original_at(T(2, -1));
	float3 F4 = original_at(T(2, 0));
	float3 I4 = original_at(T(2, 1));
	
	float4 b = luma4(B, D, H, F);
	float4 c = luma4(C, A, G, I);
	float4 e = luma4(E, E, E, E);
	float4 d = b.yzwx;
	float4 f = b.wxyz;
	float4 g = c.zwxy;
	float4 h = b.zwxy;
	float4 i = c.wxyz;

	float4 i4 = luma4(I4, C1, A0, G5);
	float4 i5 = luma4(I5, C4, A1, G0);
	float4 h5 = luma4(H5, F4, B1, D0);
	float4 f4 = h5.yzwx;

	float4 pe = round(PE * 255.0);
	float4 pf = round(PF * 255.0);
	float4 ph = round(PH * 255.0);
	float4 pb = round(PB * 255.0);
	float4 pd = round(PD * 255.0);

	float4 f2 = float4(pf.z, pb.w, pd.x, ph.y);
	float4 h2 = float4(ph.z, pf.w, pb.x, pd.y);
	float4 f1 = float4(pf.y, pb.z, pd.w, ph.x);
	float4 h3 = float4(ph.w, pf.x, pb.y, pd.z);

	bool4 nbrs;	
//	bool4 nbrs = ((pe.yzwx > 1.0) || (pe.wxyz > 1.0)) ? bool4(true) : bool4(false);
	nbrs.x =     ((pe.y    > 1.0) || (pe.w    > 1.0));
	nbrs.y =     ((pe.z    > 1.0) || (pe.x    > 1.0));
	nbrs.z =     ((pe.w    > 1.0) || (pe.y    > 1.0));
	nbrs.w =     ((pe.x    > 1.0) || (pe.z    > 1.0));

	bool4 jag1;	
//	bool4 jag1 = ((f2   > 1.0) || (h2   > 1.0)) ? bool4(true) : bool4(false);
	jag1.x =     ((f2.x > 1.0) || (h2.x > 1.0));
	jag1.y =     ((f2.y > 1.0) || (h2.y > 1.0));
	jag1.z =     ((f2.z > 1.0) || (h2.z > 1.0));
	jag1.w =     ((f2.w > 1.0) || (h2.w > 1.0));

	bool4 jag2;	
//	bool4 jag2 = ((f2   > 2.0) || (h2   > 2.0)) ? bool4(true) : bool4(false);
	jag2.x =     ((f2.x > 2.0) || (h2.x > 2.0));
	jag2.y =     ((f2.y > 2.0) || (h2.y > 2.0));
	jag2.z =     ((f2.z > 2.0) || (h2.z > 2.0));
	jag2.w =     ((f2.w > 2.0) || (h2.w > 2.0));

	bool4 jag3;	
//	bool4 jag3 = ((f2   > 4.0) || (h2   > 4.0)) ? bool4(true) : bool4(false);
	jag3.x =     ((f2.x > 4.0) || (h2.x > 4.0));
	jag3.y =     ((f2.y > 4.0) || (h2.y > 4.0));
	jag3.z =     ((f2.z > 4.0) || (h2.z > 4.0));
	jag3.w =     ((f2.w > 4.0) || (h2.w > 4.0));
	
//	pe =   (pe   == 7.0 || pe   == 8.0) ? ((jag3  ) ? pe   : (pe   - float(2.0))) : pe;
	pe.x = (pe.x == 7.0 || pe.x == 8.0) ? ((jag3.x) ? pe.x : (pe.x - float(2.0))) : pe.x;
	pe.y = (pe.y == 7.0 || pe.y == 8.0) ? ((jag3.y) ? pe.y : (pe.y - float(2.0))) : pe.y;
	pe.z = (pe.z == 7.0 || pe.z == 8.0) ? ((jag3.z) ? pe.z : (pe.z - float(2.0))) : pe.z;
	pe.w = (pe.w == 7.0 || pe.w == 8.0) ? ((jag3.w) ? pe.w : (pe.w - float(2.0))) : pe.w;
	
//	pe =   (pe   == 5.0 || pe   == 6.0) ? ((jag2  ) ? pe   : (pe   - float(2.0))) : pe;
	pe.x = (pe.x == 5.0 || pe.x == 6.0) ? ((jag2.x) ? pe.x : (pe.x - float(2.0))) : pe.x;
	pe.y = (pe.y == 5.0 || pe.y == 6.0) ? ((jag2.y) ? pe.y : (pe.y - float(2.0))) : pe.y;
	pe.z = (pe.z == 5.0 || pe.z == 6.0) ? ((jag2.z) ? pe.z : (pe.z - float(2.0))) : pe.z;
	pe.w = (pe.w == 5.0 || pe.w == 6.0) ? ((jag2.w) ? pe.w : (pe.w - float(2.0))) : pe.w;

	bool4 jag91;	
//	bool4 jag91 = ((id(h,i,e,h)   || id(i4,i,f4,i4)  ) && (f2   > 1.0) && (f1   > 1.0));
	jag91.x =     ((id(h,i,e,h).x || id(i4,i,f4,i4).x) && (f2.x > 1.0) && (f1.x > 1.0));
	jag91.y =     ((id(h,i,e,h).y || id(i4,i,f4,i4).y) && (f2.y > 1.0) && (f1.y > 1.0));
	jag91.z =     ((id(h,i,e,h).z || id(i4,i,f4,i4).z) && (f2.z > 1.0) && (f1.z > 1.0));
	jag91.w =     ((id(h,i,e,h).w || id(i4,i,f4,i4).w) && (f2.w > 1.0) && (f1.w > 1.0));

	bool4 jag92;
//	bool4 jag92 = ((id(f,i,e,f)   || id(i5,i,h5,i5)  ) && (h2   > 1.0) && (h3   > 1.0));
	jag92.x =     ((id(f,i,e,f).x || id(i5,i,h5,i5).x) && (h2.x > 1.0) && (h3.x > 1.0));
	jag92.y =     ((id(f,i,e,f).y || id(i5,i,h5,i5).y) && (h2.y > 1.0) && (h3.y > 1.0));
	jag92.z =     ((id(f,i,e,f).z || id(i5,i,h5,i5).z) && (h2.z > 1.0) && (h3.z > 1.0));
	jag92.w =     ((id(f,i,e,f).w || id(i5,i,h5,i5).w) && (h2.w > 1.0) && (h3.w > 1.0));
	
	bool4 jag93 = ( rd(h,g,e,g));
	bool4 jag94 = ( rd(f,c,e,c));

	bool4 jag9;
//	bool4 jag9  = (!(jag91   && jag93   || jag92   && jag94  ));
	jag9.x =      (!(jag91.x && jag93.x || jag92.x && jag94.x));
	jag9.y =      (!(jag91.y && jag93.y || jag92.y && jag94.y));
	jag9.z =      (!(jag91.z && jag93.z || jag92.z && jag94.z));
	jag9.w =      (!(jag91.w && jag93.w || jag92.w && jag94.w));

//	pe   = ((pe   == 0.0) || (!nbrs   || jag1  ) && jag9  ) ? pe   : float4(1.0);
	pe.x = ((pe.x == 0.0) || (!nbrs.x || jag1.x) && jag9.x) ? pe.x :  float(1.0);
	pe.y = ((pe.y == 0.0) || (!nbrs.y || jag1.y) && jag9.y) ? pe.y :  float(1.0);
	pe.z = ((pe.z == 0.0) || (!nbrs.z || jag1.z) && jag9.z) ? pe.z :  float(1.0);
	pe.w = ((pe.w == 0.0) || (!nbrs.w || jag1.w) && jag9.w) ? pe.w :  float(1.0);
	
	return pe / 255.0;
}

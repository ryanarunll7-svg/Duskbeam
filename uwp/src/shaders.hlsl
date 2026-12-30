// Compiled by fxc during the build (see CMakeLists.txt), so the app does not need D3DCompiler on the console.
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

V vs_main(uint id : SV_VertexID)
{
	V o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}

Texture2D<float> luma : register(t0);
Texture2D<float2> chroma : register(t1);
SamplerState smp : register(s0);
cbuffer Colors : register(b0) // filled by Renderer::set_colors
{
	float y_scale, y_offset, c_offset, unused;
	float red_v, green_v, green_u, blue_u;
};

float4 ps_main(V i) : SV_Target
{
	float y = y_scale * (luma.Sample(smp, i.uv) - y_offset);
	float2 c = chroma.Sample(smp, i.uv) - c_offset;
	return float4(y + red_v * c.y, y - green_u * c.x - green_v * c.y, y + blue_u * c.x, 1);
}

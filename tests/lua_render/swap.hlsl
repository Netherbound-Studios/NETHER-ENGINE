// lua_render test: swaps red and blue, adds params[0]
float4 effect(float2 uv, float4 color, float2 pixel) {
    float4 c = tex(uv) * color;
    return float4(c.b, c.g, c.r, c.a) + params[0];
}

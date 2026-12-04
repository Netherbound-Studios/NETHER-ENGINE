// Sprite batch fragment shader.
// SDL_GPU rules: fragment textures/samplers live in space2, cbuffers in space3.

Texture2D<float4> sprite_texture : register(t0, space2);
SamplerState      sprite_sampler : register(s0, space2);

struct Input {
    [[vk::location(0)]] float2 uv    : TEXCOORD0;
    [[vk::location(1)]] float4 color : TEXCOORD1;
};

float4 main(Input input) : SV_Target0 {
    return sprite_texture.Sample(sprite_sampler, input.uv) * input.color;
}

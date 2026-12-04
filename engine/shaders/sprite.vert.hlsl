// Sprite batch vertex shader.
// SDL_GPU rules: vertex cbuffers live in space1. Vertex inputs use TEXCOORD<n>
// semantics matching their vk::location (SDL's D3D12 backend assumes this).

cbuffer Uniforms : register(b0, space1) {
    column_major float4x4 view_proj;
};

struct Input {
    [[vk::location(0)]] float2 position : TEXCOORD0;
    [[vk::location(1)]] float2 uv       : TEXCOORD1;
    [[vk::location(2)]] float4 color    : TEXCOORD2;
};

struct Output {
    [[vk::location(0)]] float2 uv       : TEXCOORD0;
    [[vk::location(1)]] float4 color    : TEXCOORD1;
    float4                     position : SV_Position;
};

Output main(Input input) {
    Output output;
    output.position = mul(view_proj, float4(input.position, 0.0, 1.0));
    output.uv       = input.uv;
    output.color    = input.color;
    return output;
}

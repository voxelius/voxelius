#version 330 core
#pragma variant 0 FOG_MODEL

in vec2 vs_TexCoord;
in float vs_Shade;
in float vs_SkyLight;
in float vs_BlockLight;
in vec3 vs_ViewPos;

out vec4 frag_Target;

uniform sampler2D u_SkinTexture;
uniform vec3 u_FogColor;
uniform vec3 u_SkyColor;
uniform vec3 u_BlockColor;
uniform float u_Ambient;
uniform float u_ViewDistance;

void main(void)
{
    vec4 albedo = texture(u_SkinTexture, vs_TexCoord);

    // A skin keeps holes where it is transparent; blending comes with the overlay pass
    if(albedo.a < 0.5) {
        discard;
    }

    vec3 light = max(vec3(u_Ambient), max(u_SkyColor * vs_SkyLight, u_BlockColor * vs_BlockLight));
    vec3 shaded = albedo.rgb * vs_Shade * light;

    frag_Target.rgb = shaded;
    frag_Target.a = albedo.a;

#if FOG_MODEL == 1
    float dist = length(vs_ViewPos);
    frag_Target.rgb = mix(frag_Target.rgb, u_FogColor, clamp(dist / u_ViewDistance, 0.0, 1.0));
#elif FOG_MODEL == 2
    float dist = length(vs_ViewPos);
    float fogd = 2.0 / u_ViewDistance * dist;
    frag_Target.rgb = mix(frag_Target.rgb, u_FogColor, 1.0 - clamp(exp2(fogd * fogd * -1.442695), 0.0, 1.0));
#endif

    frag_Target.rgb *= frag_Target.a;
}

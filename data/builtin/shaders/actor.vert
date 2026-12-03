#version 330 core

layout(location = 0) in vec3 vert_Position;
layout(location = 1) in vec3 vert_Normal;
layout(location = 2) in vec2 vert_TexCoord;
layout(location = 3) in float vert_Shade;
layout(location = 4) in float vert_SkyLight;
layout(location = 5) in float vert_BlockLight;

out vec2 vs_TexCoord;
out float vs_Shade;
out float vs_SkyLight;
out float vs_BlockLight;
out vec3 vs_ViewPos;

uniform mat4 u_ViewProjection;
uniform vec3 u_CameraLocal;

void main(void)
{
    gl_Position = u_ViewProjection * vec4(vert_Position, 1.0);

    vs_ViewPos = vert_Position - u_CameraLocal;
    vs_TexCoord = vert_TexCoord;
    vs_Shade = vert_Shade;
    vs_SkyLight = vert_SkyLight;
    vs_BlockLight = vert_BlockLight;
}

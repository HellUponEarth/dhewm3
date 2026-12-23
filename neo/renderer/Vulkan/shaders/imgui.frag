#version 460
// Code Modification - Vulkan Renderer: Dear ImGui (textures come from the bindless table).
#extension GL_EXT_nonuniform_qualifier : require

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

layout( push_constant ) uniform ImGuiParms {
	vec4	scaleTranslate;
	ivec4	texInfo;
} pc;

layout( location = 0 ) in vec2 inUV;
layout( location = 1 ) in vec4 inColor;
layout( location = 0 ) out vec4 outColor;

void main() {
	outColor = inColor * texture( sampler2D( textures2D[pc.texInfo.x], samplers[pc.texInfo.y] ), inUV );
}
// End of Code Modification - Vulkan Renderer

#version 460
// Code Modification - Vulkan Renderer: writes the cluster / triangle ID of the visibility buffer.
#extension GL_EXT_mesh_shader : require

layout( location = 0 ) perprimitiveEXT flat in uint inId;
layout( location = 0 ) out uint outId;

void main() {
	outId = inId;
}
// End of Code Modification - Vulkan Renderer

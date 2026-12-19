#version 460
// Code Modification - Vulkan Renderer Stage 5: the lit image into the view's area of the window
// framebuffer (nearest texel until the temporal upscaler of stage 9). Pixels with no visibility buffer
// surface are left alone for the forward passes (sky, translucent and GUI surfaces). Mode 1
// (r_vkShowLighting 1) shows the SSDO visibility instead.
#extension GL_EXT_samplerless_texture_functions : require

layout( set = 0, binding = 0 ) uniform texture2D litImage;
layout( set = 0, binding = 1 ) uniform texture2D ssdo;

layout( push_constant ) uniform CompositeParms {
	ivec4	viewport;		// x, y, width, height of the view in the window framebuffer (top down)
	ivec2	renderSize;		// of the lit image contents (dynamic resolution)
	uint	mode;			// 0 lit image, 1 SSDO visibility
	uint	pad;
} parms;

layout( location = 0 ) out vec4 outColor;

void main() {
	vec2 f = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( f, vec2( 0.0 ) ) ) || any( greaterThanEqual( f, vec2( 1.0 ) ) ) ) {
		discard;
	}
	ivec2 p = ivec2( f * vec2( parms.renderSize ) );
	vec4 lit = texelFetch( litImage, p, 0 );
	if ( lit.a <= 0.0 ) {
		discard;
	}
	vec3 c = lit.rgb;
	if ( parms.mode == 1u ) {
		ivec2 halfSize = ( parms.renderSize + 1 ) / 2;
		c = vec3( texelFetch( ssdo, min( p / 2, halfSize - 1 ), 0 ).a );
	}
	// the window framebuffer is 8 bit until the HDR post chain (stage 9): clamp like the GL path did
	outColor = vec4( clamp( c, 0.0, 1.0 ), 1.0 );
}
// End of Code Modification - Vulkan Renderer Stage 5

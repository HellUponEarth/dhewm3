// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reuse of whole light paths between pixels and frames (r_vkPTReuse): every pixel finds one path of indirect light, and
// picks the best of its own, last frame's and its neighbors' in proportion to the light they bring. This file holds the
// reservoirs and the two ways to give a path to another pixel. pt_reuse_trace.comp finds and keeps them over time,
// pt_reuse_spatial.comp shares them on screen.
//
// Adapted from Lumen by Yunus Can Cakir, MIT license below (not Epic's Lumen):
//   https://github.com/yuphin/Lumen
//   commit 6a0d35d8d6d48479d4030e4ba87ae06da95d91d4, src/shaders/integrators/restir/
//   gris/gris_commons.glsl: ReservoirMerge() (combine_reservoir), Reconnectable() (is_rough, min_vertex_distance_ratio),
//     the split into replayed and reconnected paths (advance_paths)
//   gi/spatial_reuse.rgen: the Jacobian of a reconnection, and asking the neighbors whether they see the chosen path
// The methods are published: ReSTIR GI (Ouyang et al. 2021), Generalized Resampled Importance Sampling (Lin et al. 2022).
// Different here: our surfaces, rays and radiance cache; hits scatter diffusely only, so the light of a hit is the same
// from everywhere and a path needs no more than its first hit.
//
// MIT License
//
// Copyright (c) 2022 Yunus Can Cakir
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// Needs everything pt_trace.comp includes, and pt_path.glsl.

const uint REUSE_REPLAY		= 1u;	// pt.reuse.x: smooth reflections and near hits are shared too (ReSTIR PT)
const uint REUSE_ASK		= 2u;	// neighbors are asked with rays whether they see the chosen path
const uint REUSE_SPATIAL	= 4u;
const uint REUSE_TEMPORAL	= 8u;
const uint REUSE_MIS		= 16u;	// last frame's path and this frame's are weighted by what each frame could find (MergeLastFrame)
const uint REUSE_COMPACT		= 64u;	// pt_reuse_spatial.comp: cells that trace paths are done in a pass of their own
const uint REUSE_MIS_RAYS	= 32u;	// and rays ask what last frame could find: one more a pixel

const uint PATH_LIGHT		= 1u;	// the path brings light: without this only the sample count means something
const uint PATH_SPECULAR	= 2u;	// it left the surface as a reflection
const uint PATH_REPLAY		= 4u;	// belongs to its random numbers, else to its hit
const uint PATH_SEEN		= 8u;	// this pixel's own ray ended at the hit this frame
const uint PATH_SCREEN		= 16u;	// a monitor in a reflection: the radiance cache holds the far brighter light it gives the room

const float PATH_TOLERANCE	= 0.02;	// share of its length that a ray may miss a hit by

// 32 bytes
struct PackedPath {
	vec4	hitWeight;	// xyz: hit, w: contribution weight
	uvec4	data;		// normal, radiance red green, radiance blue | samples << 16 | flags << 24, seed
};

struct Path {
	vec3	hit;
	vec3	normal;
	vec3	radiance;	// that leaves the hit
	float	weight;		// reconnected: per solid angle at the surface; replayed: per random number
	float	samples;
	uint	flags;
	uint	seed;
};

// a path as a surface sees it
struct Shifted {
	vec3	light;		// diffuse: divided by the diffuse albedo
	float	target;		// luminance on screen, what the reservoirs choose by
	float	jacobian;
	bool	specular;
};

/*
====================
PackPath
====================
*/
PackedPath PackPath( Path path ) {
	PackedPath o;
	o.hitWeight = vec4( path.hit, path.weight );
	o.data.x = packSnorm2x16( OctEncode( path.normal ) );
	o.data.y = packHalf2x16( path.radiance.rg );
	o.data.z = packHalf2x16( vec2( path.radiance.b, 0.0 ) ) | ( uint( clamp( path.samples, 0.0, 255.0 ) ) << 16u ) | ( path.flags << 24u );
	o.data.w = path.seed;
	return o;
}

/*
====================
UnpackPath
====================
*/
Path UnpackPath( PackedPath i ) {
	Path path;
	path.hit = i.hitWeight.xyz;
	path.weight = i.hitWeight.w;
	path.normal = OctDecode( unpackSnorm2x16( i.data.x ) );
	path.radiance = vec3( unpackHalf2x16( i.data.y ), unpackHalf2x16( i.data.z & 0xffffu ).x );
	path.samples = float( ( i.data.z >> 16u ) & 0xffu );
	path.flags = i.data.z >> 24u;
	path.seed = i.data.w;
	return path;
}

/*
====================
PathOrigin
====================
*/
vec3 PathOrigin( PTSurface s ) {
	return s.p + ( s.n + s.v ) * ( lc.shadow.x + lc.shadow.y * s.w );
}

/*
====================
SpecularShare
====================
*/
float SpecularShare( PTSurface s, vec3 f0 ) {
	float pd = Luminance( DiffuseAlbedo( s ) );
	float ps = Luminance( f0 );
	return ( pd + ps ) > 0.0 ? clamp( ps / ( pd + ps ), 0.1, 0.9 ) : 0.5;
}

/*
====================
TargetOfLight
====================
*/
float TargetOfLight( PTSurface s, vec3 light, bool specular ) {
	float t = Luminance( specular ? light : light * max( DiffuseAlbedo( s ), vec3( 0.01 ) ) );
	return Broken( vec3( t ) ) ? 0.0 : t;
}

/*
====================
LobeDensity

	How likely a ray of one lobe of the surface goes into dir, per solid angle
====================
*/
float LobeDensity( PTSurface s, bool specular, vec3 dir ) {
	float nl = dot( s.n, dir );
	if ( nl <= 0.0 ) {
		return 0.0;
	}
	if ( !specular ) {
		return nl / PBR_PI;
	}
	float nv = dot( s.n, s.v );
	if ( nv <= 0.0 ) {
		return 0.0;
	}
	float alpha = max( s.roughness * s.roughness, 0.002 );
	float a2 = alpha * alpha;
	float nh = clamp( dot( s.n, normalize( s.v + dir ) ), 0.0, 1.0 );
	float d = nh * nh * ( a2 - 1.0 ) + 1.0;
	return a2 / ( PBR_PI * d * d ) * SmithG1( nv, a2 ) / ( 4.0 * nv );
}

/*
====================
LobeLight

	What a surface sends to the eye of light from dir, and how likely its own rays go there. Both per solid angle, with the
	choice of the lobe in the probability.
====================
*/
vec3 LobeLight( PTSurface s, bool specular, vec3 dir, out float pdf ) {
	vec3 f0 = SpecularF0( s );
	float share = SpecularShare( s, f0 );
	float density = LobeDensity( s, specular, dir );
	pdf = 0.0;
	if ( density <= 0.0 ) {
		return vec3( 0.0 );
	}
	if ( !specular ) {
		pdf = ( 1.0 - share ) * density;
		return vec3( density * BounceLift( s.albedo ) );
	}
	float alpha = max( s.roughness * s.roughness, 0.002 );
	vec3 fresnel = s.pbr || s.wet ? PBR_F_Schlick( f0, clamp( dot( s.v, normalize( s.v + dir ) ), 0.0, 1.0 ) ) : f0;
	pdf = share * density;
	return fresnel * ( density * SmithG1( dot( s.n, dir ), alpha * alpha ) );
}

/*
====================
Reconnectable

	A hit can serve another surface when that one scatters widely and isn't right next to it: otherwise the light changes
	too much between the two. PAIR_FOOTPRINT asks it of the area that one of the surface's rays stands for at the hit, measured
	in the area a pixel covers on the surface, so that no distance has to be tuned for a level (Lin, Kettunen and Wyman 2026,
	"ReSTIR PT Enhanced", section 4). Our hits scatter diffusely, so the paper's second footprint, the one seen from the hit,
	never applies. Without the flag: a least roughness and a least distance.
====================
*/
bool Reconnectable( PTSurface s, bool specular, vec3 dir, float dist, vec3 hitNormal ) {
	if ( specular && s.roughness < pt.reuse2.x ) {
		return false;
	}
	if ( ( pt.pair.x & PAIR_FOOTPRINT ) == 0u ) {
		return dist >= pt.reuse2.y;
	}
	float footprint = dist * dist / max( LobeDensity( s, specular, dir ) * abs( dot( hitNormal, dir ) ), 1e-6 );
	float pixel = 4.0 * PBR_PI * s.w * s.w / max( dot( s.n, s.v ), 0.05 );
	return footprint >= pt.pair2.x * pixel;
}

/*
====================
SampleLobe

	The lobe and the direction that a path's random numbers give at a surface
====================
*/
void SampleLobe( PTSurface s, inout uint state, out bool specular, out vec3 dir ) {
	specular = Rand( state ) < SpecularShare( s, SpecularF0( s ) );
	vec2 u = vec2( Rand( state ), Rand( state ) );
	if ( !specular ) {
		dir = CosineDirection( s.n, u );
		return;
	}
	vec3 t, b;
	Basis( s.n, t, b );
	float alpha = max( s.roughness * s.roughness, 0.002 );
	vec3 h = SampleGGXVNDF( vec3( dot( s.v, t ), dot( s.v, b ), dot( s.v, s.n ) ), alpha, alpha, u.x, u.y );
	dir = reflect( -s.v, t * h.x + b * h.y + s.n * h.z );
}

/*
====================
OwnPath

	The light of a path that is already in the surface's own reservoir
====================
*/
Shifted OwnPath( PTSurface s, vec3 origin, Path path ) {
	Shifted own;
	own.jacobian = 1.0;
	own.specular = ( path.flags & PATH_SPECULAR ) != 0u;
	float pdf;
	if ( ( path.flags & PATH_REPLAY ) != 0u ) {
		uint state = path.seed;
		bool specular;
		vec3 dir;
		SampleLobe( s, state, specular, dir );
		vec3 lobe = LobeLight( s, specular, dir, pdf );
		own.light = pdf > 0.0 ? lobe / pdf * path.radiance : vec3( 0.0 );
	} else {
		own.light = LobeLight( s, own.specular, normalize( path.hit - origin ), pdf ) * path.radiance;
	}
	own.target = TargetOfLight( s, own.light, own.specular );
	return own;
}

/*
====================
TracePath

	The path that a seed gives at a surface, traced
====================
*/
bool TracePath( PTSurface s, vec3 origin, uint seed, out Path path, out Shifted found ) {
	path.hit = vec3( 0.0 );
	path.normal = s.n;
	path.radiance = vec3( 0.0 );
	path.weight = 0.0;
	path.samples = 1.0;
	path.flags = 0u;
	path.seed = seed;
	found.light = vec3( 0.0 );
	found.target = 0.0;
	found.jacobian = 1.0;

	uint state = seed;
	vec3 dir;
	SampleLobe( s, state, found.specular, dir );
	float pdf;
	vec3 lobe = LobeLight( s, found.specular, dir, pdf );
	SceneHit hit;
	giRayCone = LobeCone( s, found.specular );
	bool arrived = pdf > 0.0 && TraceScene( origin, dir, pt.params2.x, hit );
	giRayCone = -1.0;	// the next bounces are diffuse
	if ( !arrived ) {
		return false;
	}
	float scale = LobeScale( hit, found.specular );
	path.radiance = ClampRadiance( HitRadiance( hit, dir, found.specular, int( pt.params.y ) - 1, state ) * scale );
	if ( Broken( path.radiance ) ) {
		path.radiance = vec3( 0.0 );
	}
	path.hit = hit.position;
	path.normal = hit.normal;
	path.flags = PATH_SEEN | ( found.specular ? PATH_SPECULAR : 0u ) | ( scale != 1.0 ? PATH_SCREEN : 0u );
	if ( Reconnectable( s, found.specular, dir, hit.t, hit.normal ) ) {
		found.light = lobe * path.radiance;
		path.weight = 1.0 / pdf;
	} else {
		found.light = lobe / pdf * path.radiance;
		path.weight = 1.0;
		path.flags |= PATH_REPLAY;
	}
	found.target = TargetOfLight( s, found.light, found.specular );
	if ( found.target <= 0.0 ) {
		return false;
	}
	path.flags |= PATH_LIGHT;
	return true;
}

/*
====================
ReconnectPath

	The path's hit seen from another surface; nobody has asked yet whether something is in between
====================
*/
bool ReconnectPath( PTSurface s, vec3 origin, Path path, vec3 pathOrigin, out Shifted shifted ) {
	shifted.light = vec3( 0.0 );
	shifted.target = 0.0;
	shifted.jacobian = 0.0;
	shifted.specular = ( path.flags & PATH_SPECULAR ) != 0u;
	vec3 to = path.hit - origin;
	vec3 from = path.hit - pathOrigin;
	float dist = length( to );
	float pathDist = length( from );
	if ( dist <= 0.0 || pathDist <= 0.0 ) {
		return false;
	}
	to /= dist;
	if ( !Reconnectable( s, shifted.specular, to, dist, path.normal ) ) {
		return false;
	}
	float facing = -dot( path.normal, to );
	float pathFacing = -dot( path.normal, from ) / pathDist;
	if ( facing <= 0.0 || pathFacing <= 0.0 ) {
		return false;
	}
	shifted.jacobian = ( facing * pathDist * pathDist ) / ( pathFacing * dist * dist );
	float pdf;
	shifted.light = LobeLight( s, shifted.specular, to, pdf ) * path.radiance;
	shifted.target = TargetOfLight( s, shifted.light, shifted.specular );
	return shifted.target > 0.0 && !Broken( vec3( shifted.jacobian ) );
}

/*
====================
ShiftPath

	A path given to a surface; replayed ones are traced and take over what they find there
====================
*/
bool ShiftPath( PTSurface s, vec3 origin, inout Path path, vec3 pathOrigin, out Shifted shifted ) {
	if ( ( path.flags & PATH_REPLAY ) == 0u ) {
		return ReconnectPath( s, origin, path, pathOrigin, shifted );
	}
	shifted.light = vec3( 0.0 );
	shifted.target = 0.0;
	shifted.jacobian = 0.0;
	shifted.specular = false;
	if ( ( pt.reuse.x & REUSE_REPLAY ) == 0u ) {
		return false;
	}
	Path here;
	// a seed whose path could be reconnected here belongs to the other kind: taking it too would count its light twice
	if ( !TracePath( s, origin, path.seed, here, shifted ) || ( here.flags & PATH_REPLAY ) == 0u ) {
		shifted.target = 0.0;
		return false;
	}
	here.weight = path.weight;
	here.samples = path.samples;
	path = here;
	return true;
}

/*
====================
ReservoirMerge

	Weighted reservoir sampling: true when the new path takes the place of the chosen one. samples is its confidence.
====================
*/
bool ReservoirMerge( inout float weightSum, Shifted shifted, float weight, float samples, inout uint state ) {
	float w = samples * shifted.target * shifted.jacobian * weight;
	return !Broken( vec3( w ) ) && ReservoirAdd( weightSum, w, state );
}

/*
====================
PathArrives

	Does a ray from origin end at the hit? Asks for the surface as well as for a free way: what was hit may have left.
====================
*/
bool PathArrives( vec3 origin, vec3 hit ) {
	vec3 d = hit - origin;
	float dist = length( d );
	float slack = max( dist * PATH_TOLERANCE, 1.0 );
	rayQueryEXT q;
	rayQueryInitializeEXT( q, tlas, RT_CLOSEST_HIT_FLAGS, gc.cacheParams3.z | giMoreMask, origin, 0.0, d / max( dist, 1e-3 ), dist + slack );
	while ( rayQueryProceedEXT( q ) ) {
		if ( rayQueryGetIntersectionTypeEXT( q, false ) == gl_RayQueryCandidateIntersectionTriangleEXT && CandidateBlocks( q ) ) {
			rayQueryConfirmIntersectionEXT( q );
		}
	}
	return rayQueryGetIntersectionTypeEXT( q, true ) != gl_RayQueryCommittedIntersectionNoneEXT
		&& rayQueryGetIntersectionTEXT( q, true ) >= dist - slack;
}

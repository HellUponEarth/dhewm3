# shaders

Made by tools/api/api.py, see [README](README.md).

## neo/renderer/Vulkan/shaders/alpha_test.glsl (ours)

- shader function `bool AlphaTestPasses( float alpha, float reference, float lod, vec2 uv, vec2 dx, vec2 dy )` lod: textureQueryLod().y, dx and dy: the texture coordinates' screen space derivatives
- shader function `bool HairPasses( float alpha, float reference, float lod )` Dots would make hair look like felt. Its strips lie over each other in many layers, so nothing vanishes when the strands of one run together: the reference only sinks a little, which makes up for the thin ones
- shader function `float AlphaHash( vec2 p )`

## neo/renderer/Vulkan/shaders/bc_compress.comp (ours)

- shader function `uint Pack565( vec3 c )`
- shader function `uvec2 EncodeAlpha( float alphas[16] )` BC3 alpha block (8 level mode: a0 > a1)
- shader function `uvec2 EncodeColor( vec3 texels[16] )` BC1 color block (4 color mode: c0 > c1): endpoints word and 2 bit indices
- shader function `vec3 Unpack565( uint v )`

## neo/renderer/Vulkan/shaders/cluster_cull.comp (ours)

- shader function `bool FineEnough( vec4 sphere, float error, const vec4 rows[3], float scale )` True while a version of a piece is off by no more than the allowed pixels. The error is seen from the nearest point of the sphere, and the sphere and error of a coarser version always contain those of the finer ones, so every cluster of a piece comes to the same answer and exactly one version is drawn, without cracks.
- shader function `void Append( uint instanceIndex, uint cluster, bool alpha )`

## neo/renderer/Vulkan/shaders/common.glsl (ours)

- shader function `vec4 Tex2D( ivec4 info, vec2 uv )`

## neo/renderer/Vulkan/shaders/decal.frag (ours)

- shader function `vec4 SampleStage( uint code, const vec4 rows[2], vec2 st )`

## neo/renderer/Vulkan/shaders/decal_blend.glsl (ours)

- shader function `DecalLayer MakeDecalLayer( DecalTexels d, uint join )`
- shader function `vec3 AddLight( vec3 a, vec3 b )` Two colors of the G-buffer that are lit together. The lighting adds up squares (ToLinear() of lighting_common.glsl): the plain sum of a letter and a wall of the same brightness would show four times the light of either, a glowing sign.
- shader function `vec3 ReorientNormal( vec3 below, vec3 detail )` Reoriented Normal Mapping: turns the small slopes of the decal so that they stand on the slopes of the surface below, instead of replacing them (Barre-Brisebois and Hill, "Blending in Detail"). Both in tangent space.
- shader function `void ApplyDecalLayer( DecalLayer layer, uint join, float deepen, float body, inout DecalSurface surface )` deepen: 1: most that piled-up decals darken; 2: largest optical depth; 0 = off body: 2: brightness of thin blood's own red, 0 = clear liquid
- shader function `void SoakSurface( float amount, vec3 depth, float body, inout DecalSurface surface )` Blood that has gone into cloth or skin: it dyes what is there and lies on nothing, so the weave, its relief and its dull finish stay. depth: the liquid's optical depths, which tell red from green blood.

## neo/renderer/Vulkan/shaders/decal_surface.glsl (ours)

- shader function `bool DecalOnSurface( vec4 fragCoord, vec3 world, vec3 normal )`
- shader function `float DepthToW( float depth )` View distance (clip w) of a depth buffer value

## neo/renderer/Vulkan/shaders/decals_apply.comp (ours)

- shader function `bool DecalReaches( DecalVolume v, vec3 center, vec3 extent )` false: no point of the box is inside the decal
- shader function `float UnsortableFloat( uint u )`
- shader function `int TakeLast( inout uint bits[8] )` Takes the highest bit out of the set, -1 = it is empty
- shader function `uint SortableFloat( float f )` Uints that sort like the floats
- shader function `vec3 RestVertex( uint index )`

## neo/renderer/Vulkan/shaders/decals_common.glsl (ours)

- shader function `float DecalHash( vec2 p )`
- shader function `float DecalNoise( vec2 p )`
- shader function `float DecalShape( DecalVolume v, vec2 st, vec3 p, out vec2 slope )` Blood on clothes has no picture: a trail grows while the drop at its end runs, and a stretched picture would show it. The same goes for patches and pools, which get larger as a wound bleeds. soaked: how much blood is in the cloth. bead and pool: the thickness, slope gets the sides. p: the point, as in DecalColor()
- shader function `float DecalSliceStart( uint slice, DecalConstants dc )` Where a slice begins
- shader function `uint DecalSlice( float w, DecalConstants dc )`
- shader function `vec3 DecalPosition( vec2 ndc, float w, DecalConstants dc )`
- shader function `vec4 DecalColor( DecalVolume v, vec4 start, vec4 end, int stayTime, int fadeTime, vec3 p, float facing, float angleFade, int time, out vec2 st )` How much of a decal is left at p: near the ends of its box, with time and on surfaces that turn away from it. facing: the surface's normal and the direction the decal came from, 1 = head on. st is outside of 0..1 where there is none.

## neo/renderer/Vulkan/shaders/decals_cull.comp (ours)

- shader function `bool Separates( vec3 corners[8] )` Is one of the box's sides between it and all of the corners?
- shader function `void AddPair( uint block, uint decal )`
- shader function `void CullToView( uint decal, vec3 extents )`
- shader function `void CullToWorld( uint decal, vec3 extents )`

## neo/renderer/Vulkan/shaders/decals_level.comp (ours)

- shader function `vec2 TexCoordAt( vec2 pixel, vec3 eye, LevelDecal d )` Texture coordinates where the line of sight through a pixel meets the decal
- shader function `vec3 PositionAt( vec2 ndc, float w )`
- shader function `void AddDecal( uint number, vec2 center, vec3 eye, inout DecalSurface surface )` One decal on top of what is there

## neo/renderer/Vulkan/shaders/decals_rays.glsl (ours)

- shader function `void DecalsAtHit( uint instanceIndex, uvec3 vi, vec3 p0, vec3 p1, vec3 p2, vec3 w, vec3 worldPosition, float width, inout vec3 albedo, inout vec3 emissive )` Albedo and emissive: linear. p0 - p2: the triangle in the space of its entity, w: barycentrics, width: of the ray in units, &lt; 0: the ray stands for a whole cone, take a blurred color

## neo/renderer/Vulkan/shaders/decals_sort.comp (ours)

- shader function `uint Order( uint i )`
- shader function `void SiftDown( uint i, uint count )`

## neo/renderer/Vulkan/shaders/ember_sim.comp (ours)

- shader function `vec3 EmberPosition( vec3 spawn, Motion m, float age, float life )` Where an ember of this motion is at an age: a rise that slows as it cools, a drift that carries it away and a swirl that grows with its age

## neo/renderer/Vulkan/shaders/fluid_collide.comp (ours)

- shader function `bool CollideBox( vec3 e, vec3 f, inout vec3 t, out vec3 n )`
- shader function `bool CollideMesh( uvec2 mesh, vec3 from, inout vec3 to, out vec3 n, inout bool kill )` Moves to so that the way from -> to stays in front of the mesh, at least RADIUS away from it
- shader function `bool InBounds( vec3 p, uint c )`
- shader function `vec3 ClosestOnTri( vec3 p, vec3 a, vec3 b, vec3 c )` "from Real-Time Collision Detection by Christer Ericson, published by Morgan Kaufmann Publishers, (c) 2005 Elsevier Inc", section 5.1.5
- shader function `vec3 RotateOut( vec3 p, vec4 axis[3] )`
- shader function `vec3 ToLocal( vec3 p, vec4 origin, vec4 axis[3] )`
- shader function `vec3 TriNormal( Tri t )`
- shader function `void Gather( uvec2 mesh, vec3 p0, vec3 p1 )` TriMesh::Gather: triangles a drop on its way could touch from their front. grid: first cell, cells - 1

## neo/renderer/Vulkan/shaders/fluid_common.glsl (ours)

- shader function `bool InView( ivec3 region, float size )`
- shader function `float Random01( uint seed )` 0 to 1, like HashFloat() with a fresh seed
- shader function `ivec3 BrickRegion( ivec3 b )`
- shader function `uint BrickKey( ivec3 b )` Unique within 2048 x 2048 x 1024 bricks, far more than the view distance
- shader function `uint FindRegion( uint key )` NONE = there are too many
- shader function `uint GridBucket( ivec3 c )`
- shader function `uint GridStart( uint bucket )`
- shader function `uint HashCell( ivec3 c )`
- shader function `uint HashVertex( vec3 p )`
- shader function `uint Mix( uint h )`
- shader function `uint RegionKey( ivec3 region, bool lone )` 9 bits per axis are enough for a level of +-16384 units, regions further apart than that are never both in view
- shader function `vec3 SafeNormal( vec3 v )`
- shader function `void BlobShape( vec3 shape, bool contact, out vec3 axis, out float k, out float reach, out float width )`
- shader function `void BrickRange( Drop d, out ivec3 b0, out ivec3 b1 )` Bricks the blob of a drop reaches: brick b works out the nodes 8b-1 .. 8b+8.

## neo/renderer/Vulkan/shaders/fluid_emit.comp (ours)

- shader function `uvec2 MeshStart( uint place )`
- shader function `void Ball( uint i )` Sim::AddDrop: the ball of a single drop, stretched along its flight
- shader function `void WriteIndex( uint at, uint index )`
- shader function `void WriteVertex( uint at, vec3 p, vec3 n )`

## neo/renderer/Vulkan/shaders/fluid_mesh.comp (ours)

- shader function `bool IsBuried( uint cell )`
- shader function `uint CellAt( ivec3 c )`
- shader function `uint NodeAt( ivec3 n )`
- shader function `uint VertexNumber( uint cell )`
- shader function `vec3 CellNormal( float f[8], vec3 pos )` Slope of the field at a point of a cell, from the cell's corners
- shader function `vec3 CellVertex( uint cell )` in cells, from the brick's first node
- shader function `void CellFields( ivec3 c, out float f[8] )`
- shader function `void QuadCells( uint quad, out uint q[4], out bool flip, out bool crossed )` The four cells around the edge that begins at a node; counter clockwise around the axis

## neo/renderer/Vulkan/shaders/fluid_pressure.comp (ours)

- shader function `float Pressure( float density, uint flags )`

## neo/renderer/Vulkan/shaders/fluid_scan.comp (ours)

- shader function `void Scan()` part[] becomes the sums before each entry, whole all of it

## neo/renderer/Vulkan/shaders/fluid_shown.comp (ours)

- shader function `uint AddBrick( uint key, ivec3 coord )`
- shader function `uint FindBrick( uint key )`

## neo/renderer/Vulkan/shaders/fog_common.glsl (ours)

- shader function `float FroxelSliceCoord( float w )` Slice coordinate of a view distance, 0..1 across the grid (texture coordinate)
- shader function `float FroxelSliceDistance( float slice )` View distance of a slice coordinate (0 at near, fogGrid.z at far)
- shader function `float PhaseHG4Pi( float cosTheta, float g )` Henyey-Greenstein phase function times 4 pi: 1 for isotropic fog, so a fog of density d lit by a light of color c scatters d * c, the same units as a surface lit by that light

## neo/renderer/Vulkan/shaders/fog_inject.comp (ours)

- shader function `bool FroxelHidden( uvec3 f )` Is the froxel behind everything the view shows around it? Indoors most of the grid is: it reaches 4096 units far, and the next wall is a few hundred away. Lighting them all, with their shadow rays, was the most expensive step of the frame in the halls of Recycling.
- shader function `float Dust( vec3 p )` How thick the dust is at p, in shares of what the weather brings; it blows by in gusts
- shader function `float FroxelDice( uvec3 f )` 0 to 1, another number for every froxel, and one that fills the range evenly from frame to frame
- shader function `float ShaftVisibility( uvec3 f, vec3 target, uint mask )` How much of a light with shafts gets to a froxel. A blade's shadow is about as wide as a froxel, so a single ray made its edge a staircase: four, one in each quarter of the froxel. They move on every frame by a sequence that fills the quarter evenly (R3), the history adds them up; plain random numbers left blotches.
- shader function `vec4 FroxelHistory( vec3 p )` Last frame's froxel at a world position, less than 0 in a: there is none

## neo/renderer/Vulkan/shaders/forward_interaction.frag (ours)

- shader function `vec3 ObjectToWorldVector( vec3 v )`
- shader function `vec3 SafeNormalize( vec3 v )`
- shader function `vec4 Sample( uint code, vec2 uv )`

## neo/renderer/Vulkan/shaders/fsr_mask.comp (ours)

- shader function `vec3 Tone( vec3 c )`

## neo/renderer/Vulkan/shaders/gas_advect.comp (ours)

- shader function `Medium FetchMedium( ivec3 cell )`
- shader function `Medium SampleMedium( vec3 p )` The same as GasSample of the three textures, but looks the bricks up once
- shader function `Medium SampleOpen( vec3 p )` Trilinear, but only from cells that p's own cell can reach: no smoke through a thin wall
- shader function `float Face( int a, int i )`
- shader function `int Index( ivec3 l )`
- shader function `vec3 Backtrace( vec3 p, vec3 v, float scale )` Where the gas at p was one step ago, in cells; never further than a block, so it stays among the blocks around
- shader function `vec3 StopAtWalls( vec3 p, vec3 target )` The walk from the cell center p to target, stopped in front of the first blocked face
- shader function `vec3 VelocityAtCenter( int me )`
- shader function `vec3 VelocityAtFace( int me, int f )` In the middle of the cell's lower face on axis f
- shader function `void ShareVelocity( ivec3 firstCell, int i )`

## neo/renderer/Vulkan/shaders/gas_common.glsl (ours)

- shader function `float GasPuffWeight( GasPuff puff, vec3 world )` Weight of a puff at a cell: 1 at its center, 0 at its radius; the volume integral is 0.957 r^3
- shader function `ivec3 GasBrick( uint slot )`
- shader function `uint GasBitsAt( int level, ivec3 cell )`
- shader function `uint GasCellBits( uint slot, ivec3 local )`
- shader function `uint GasPage( int level, ivec3 block )`
- shader function `uint GasPageIndex( int level, ivec3 block )`
- shader function `vec3 GasSwirl( vec3 p, float time )` Smooth, divergence free swirl (three turned ABC flows): what makes smoke curl and fire weave below the size of a cell's own motion
- shader function `vec4 GasSample( texture3D atlas, sampler linearClamp, int level, vec3 p )` Trilinear sample of a brick atlas at a cell coordinate (cell centers at .5), 0 where there is no block. Inside a brick the texture unit filters; only samples between two bricks take eight fetches

## neo/renderer/Vulkan/shaders/gas_light.comp (ours)

- shader function `float ExtinctionAt( vec3 world, int l )`
- shader function `float SmokeShadow( vec3 p, vec3 dir, float dist )` How much light the smoke lets through on its first 100 units towards the light: further away it hardly matters

## neo/renderer/Vulkan/shaders/gas_march.comp (ours)

- shader function `vec3 FireColor( float heat )`

## neo/renderer/Vulkan/shaders/gas_pressure.comp (ours)

- shader function `int Index( ivec3 l )`

## neo/renderer/Vulkan/shaders/gas_shade.comp (ours)

- shader function `bool Cell( ivec3 cell, out vec4 density, out float heat )`
- shader function `vec3 LightAt( ivec3 cell )` Samples without smoke hardly count: they may lie behind a wall, and dark specks would show in front of a bright sky

## neo/renderer/Vulkan/shaders/gas_sprites.comp (ours)

- shader function `vec3 Slide( int level, vec3 from, vec3 to )` Goes from one point to another one axis at a time, and leaves out the axes that a wall is across

## neo/renderer/Vulkan/shaders/gas_view.glsl (ours)

- shader function `float GasBlockExit( vec3 p, vec3 invDir, ivec3 block, float blockSize )` Distance along dir (world units) to where the ray leaves the block
- shader function `vec3 GasShadedUV( uint slot, ivec3 block, vec3 cells )`

## neo/renderer/Vulkan/shaders/ggx_vndf.glsl

- shader function `of this software and associated documentation files(the "Software")`

## neo/renderer/Vulkan/shaders/gi_common.glsl (ours)

- shader function `bool NearChangedLight( vec3 p )` A light near p was switched, flickers or moves
- shader function `bool VolumeProbeRests( uint cascade, ivec3 coord, ivec4 state )` A volume probe that knows its place well sits out this update (r_vkGIVolumeShare): neighbors take turns, those inside walls come up four times less often. The trace and the update pass ask the same with the same state
- shader function `int LightGridCell( vec3 p )` Cell index of a world position in the finest cascade that holds it, -1 outside the grid
- shader function `ivec2 ProbeTileOrigin( uint slot )` Top left texel of a probe's tile (border included) in the atlases
- shader function `uint GridWorldCount( uint cell )` Where the light grid keeps a cell's number of lights of the surroundings
- shader function `uint ProbeSlot( uint cascade, ivec3 coord )` Storage slot of a probe (toroidal: probes keep their data while the volume scrolls with the camera)
- shader function `vec2 ProbeAtlasUV( uint slot, vec3 dir, vec2 atlasSize )`
- shader function `vec3 ProbeOffset( uint cascade, int stateBits )`
- shader function `vec3 ProbePosition( uint cascade, ivec3 coord )`
- shader function `vec3 SampleIrradianceVolumes( vec3 p, vec3 n, vec3 viewDir )` Irradiance (cosine weighted average radiance) arriving at p around the normal n; DDGI's weighting: trilinear, a smooth backface term and a Chebyshev visibility test against the probe's distances the fog and the particles add light in display values and define GI_VOLUMES_FOR_DISPLAY; everybody else gets linear light
- shader function `vec3 SphericalFibonacci( uint i, uint n )`
- shader function `void CacheCell( vec3 p, vec3 n, out uint key, out uint bucket, out float size )` Cell of a world position: size doubles with every doubling of the distance past cacheParams2.y; the normal's dominant axis is part of the key, so the two sides of a thin wall don't share an entry
- shader function `void CacheKey( ivec3 q, uint kind, out uint key, out uint bucket )` Where the entry of cell q is looked for. kind: the level and the side the surface faces, or whatever else has entries of its own.

## neo/renderer/Vulkan/shaders/gi_denoise.comp (ours)

- shader function `vec3 SamplePosition( ivec2 g, float w )` Where a gather sample is (the pixel gi_fast.comp traced from this frame)

## neo/renderer/Vulkan/shaders/gi_probe_trace.comp (ours)

- shader function `vec3 ProbeRayDirection( uint i )`

## neo/renderer/Vulkan/shaders/gi_probe_update.comp (ours)

- shader function `ivec2 InteriorTexel( ivec2 t )` Interior texel (1..8) a border texel copies (the octahedral map continues mirrored across its edges)

## neo/renderer/Vulkan/shaders/gi_reference.comp (ours)

- shader function `float Random()`

## neo/renderer/Vulkan/shaders/gi_resolve.comp (ours)

- shader function `bool SameSurface( vec4 ps, vec4 s )`

## neo/renderer/Vulkan/shaders/gi_trace.glsl (ours)

- shader function `bool ScreenGlowsAt( vec3 origin, vec3 dir, float t )` Is there a monitor's picture where a screen space ray ended? The G-buffer and the lit image hold the dark glass under it, the picture is drawn at the end of the frame: such a ray has to go on in the world. Costs one ray of a few units per screen space hit, only while there are monitors around.
- shader function `bool TraceScene( vec3 origin, vec3 dir, float tMax, out SceneHit hit )`
- shader function `bool TraceSceneSurface( vec3 origin, vec3 dir, float tMax, out SceneHit hit, out SceneHitSource source )` TraceScene in two halves. This one finds the place and the normal of the hit, all that the radiance cache needs to find its light; SceneHitTextures() adds albedo and emissive.
- shader function `uint CacheFindOrInsert( vec3 p, vec3 n, vec3 albedo, vec3 emissive )`
- shader function `uint CacheFindOrInsertKey( uint key, uint bucket, float size, vec3 p, vec3 n, vec3 albedo, vec3 emissive, uint mirrored )` The cache entry of a surface sample: found, inserted (the bucket's free or least recently used slot), or ~0u when the bucket changed under us. The entry is marked used this frame and put on the shading list when it has no radiance yet or its radiance is older than cacheParams.w frames. the search by key, shared with the entries of the glass rays
- shader function `uint CacheFindReady( vec3 p, vec3 n )` The entry of a surface sample if it has light that isn't due for a refresh, ~0u otherwise. CacheFindOrInsert() would return the same one and not look at the colors it was given, so with r_vkGILateTextures nobody has to fetch them. In a due cell the first ray of the frame brings them, the others find it requested.
- shader function `uint CacheForHit( SceneHitSource source, vec3 dir, inout SceneHit hit )` The cache entry of a ray's hit; its textures are read only when the entry needs them
- shader function `uint CacheNeighbor( uint index, vec3 p, vec3 n, vec2 random )` An entry near p that has light, or index when there is none: a random step of up to half a cell blends the cells into each other over the frames instead of showing them as squares
- shader function `uint PackAlbedo( vec3 c )` Stored in display values: 8 bits of a linear color would lose the dark ones
- shader function `vec2 SceneVertexST( bool dynamicPool, uint v )`
- shader function `vec3 CacheRadiance( uint index, out bool shaded )` Radiance leaving a hit towards the ray: the cache's when it has been shaded, else its emissive only
- shader function `vec3 CacheRadianceSharp( uint index, SceneHit hit, out bool shaded )` The same light on the texture as it is at the hit: an entry holds one color for its whole cell, which is what bounce light needs, but in a mirror the pattern of the wall was missing
- shader function `vec3 CosineDirection( vec3 n, vec2 u )` Cosine weighted direction around n from two uniform numbers
- shader function `vec3 SceneVertexPosition( bool dynamicPool, uint v )`
- shader function `vec3 UnpackAlbedo( uint c )`
- shader function `void SceneHitTextures( SceneHitSource source, vec3 dir, inout SceneHit hit )`

## neo/renderer/Vulkan/shaders/glass_reflect.frag (ours)

- shader function `bool GlassCacheRead( uint key, uint bucket, out vec3 light )` The light in a cell that some glass ray has asked for; false when there is none yet
- shader function `bool TraceGlass( vec3 origin, vec3 dir, float tMax, float viewDistance, out GlassHit hit )` The closest hit with its textures at the level that the pixel's cone covers
- shader function `uint QuadLane()` With GLASS_SHARED the four pixels of a 2x2 block split the rays between them and tell each other what they found, so a pane needs a quarter of the rays. Dirt, refraction and the picture behind the glass stay at full resolution. Helper pixels at the pane's border trace their share too, or a block would miss it. Quad operations only work where all four pixels go: these calls belong to the top ...
- shader function `vec3 ArrivingLight( vec3 p, vec3 n, vec3 toEye )`
- shader function `vec3 MirrorImage( vec3 pane, vec3 n, vec3 toEye, float viewDistance )` What the pane mirrors in one direction
- shader function `vec3 PaneShine( vec3 through, vec3 mirrored )` The mirror image as it goes onto the picture. A window brings what is behind it along; for other panes the lit image has it, without the smoke and glass in between.
- shader function `vec3 ScreenRadiance( vec3 p, out float coverage )` This frame's lit image at a world position; coverage falls to 0 at the edges of the screen and is 0 where something else is in front
- shader function `vec4 QuadSum( vec4 v )`

## neo/renderer/Vulkan/shaders/glass_reflect.vert (ours)

- shader function `vec3 ToWorld( vec3 v )`

## neo/renderer/Vulkan/shaders/glass_window.glsl (ours)

- shader function `float Fbm( vec2 p, vec2 frequency, int octaves, float pixel, uint seed )` Octaves smaller than a pixel turn into their average, or dirt far away would flicker
- shader function `float FrameDistance( vec3 origin, vec3 dir, float maxDistance )` Distance from a point of the pane to the frame in one direction, maxDistance when there is none
- shader function `float Hash2( ivec2 p, uint seed )`
- shader function `float ValueNoise( vec2 p, uint seed )`
- shader function `vec2 SceneNdc( vec3 p )`
- shader function `vec3 WindowBody( vec3 pane, vec3 n, vec3 toEye, float viewDistance, float nv, bool share, out float gloss )` gloss: how much of the mirror image the dirt and the frost leave
- shader function `vec4 BehindAt( vec2 pixel, float paneDepth )` The copied picture at a framebuffer position; w is 0 where something stands in front of the pane

## neo/renderer/Vulkan/shaders/glow_quad.glsl (ours)

- shader function `float Random( inout uint state )`
- shader function `uint Hash( uint x )`
- shader function `void WriteCapsule( uint firstVertex, vec3 head, vec3 tail, float halfWidth, vec3 camera, vec3 cameraRight, vec3 cameraUp, vec4 color )` A capsule from tail to head, halfWidth wide, turned to face the camera around its axis; the capsule image (vk_embers.cpp) has its round ends in the first and last eighth of t, so the quad reaches halfWidth past both ends. A streak shorter than its width becomes a round dot facing the camera (camera right / up).
- shader function `void WriteVertex( uint vertex, vec3 position, vec2 st, uint color )`

## neo/renderer/Vulkan/shaders/gtao.glsl (ours)

- shader function `float FastAcos( float x )` Acos with an error below 0.0003 rad, for the horizon angles
- shader function `float ScreenVisibility( ivec2 half_, ivec2 pixel, float w, vec3 p, vec3 n )` w: view distance of the pixel, p: its world position, n: its normal. 1 = open

## neo/renderer/Vulkan/shaders/hair_surface.glsl (ours)

- shader function `float HAIR_Along( float width, float theta )` How much light arrives at this angle along the strand
- shader function `float HAIR_Fresnel( float cosTheta )`
- shader function `vec3 HAIR_DirectLight( vec3 strand, vec3 n, vec3 l, vec3 v, vec3 albedo, float roughness, float which, float specularScale )` strand: from root to tip; which: 0..1, a number of the strand's own that keeps the highlights from being one smooth band

## neo/renderer/Vulkan/shaders/half.glsl (ours)

- shader function `half3 DecodeNormal( half2 e )`
- shader function `half3 OctDecode( half2 e )`

## neo/renderer/Vulkan/shaders/halfres_composite.frag (ours)

- shader function `float ViewDistance( float d )` The stored depth is (z_ndc + 1) / 2 of the Doom projection (see stage.frag)

## neo/renderer/Vulkan/shaders/hdr_common.glsl (ours)

- shader function `vec3 HdrEncode( vec3 nits, float mode )`

## neo/renderer/Vulkan/shaders/hzb.glsl (ours)

- shader function `bool OccludedByHZB( vec3 center, vec3 extents )` Hierarchical depth occlusion test. The HZB holds the farthest depth of each texel's footprint (mip 0 = 2x2 pixels of the rendered area). A world space box is occluded when its nearest point is behind the farthest depth of every texel it covers.

## neo/renderer/Vulkan/shaders/light_cull.comp (ours)

- shader function `bool TileOutside( Light l, ivec2 tileMin, float z0, float z1 )` Is a part of the tile between two view distances on the outer side of one of the light volume's planes? The same volume as LightContains(), which every pixel asks, so no pixel loses a light.
- shader function `uint DepthSlice( float z, float zMin, float zMax )`

## neo/renderer/Vulkan/shaders/light_eval.glsl (ours)

- shader function `vec3 BestLightingAt( vec3 p, vec3 n, uint maxShadowed, float pick )`
- shader function `vec3 DiffuseLightingAt( vec3 p, vec3 n, uint maxShadowed )` Sum of light * N.L (ambient lights: light) at a surface sample; the first maxShadowed directional lights of the cell trace a shadow ray, the rest count as unshadowed
- shader function `vec3 LightColorAt( Light l, vec3 p )` The light's color at p from its projection and falloff images, 0 outside its volume in display values, for the fog and the particles; the sums below are linear
- shader function `vec3 MirroredLightingAt( vec3 p, vec3 n, uint maxShadowed )` The same for a place that only glass rays see: the view's lights and the lights that don't reach into the view, shadowed by everything around it
- shader function `vec3 OneLightAt( Light l, vec3 p, vec3 n, uint maxShadowed, uint shadowMask, inout uint traced )` The body of the loop below, shared with MirroredLightingAt light * N.L of one light (ambient lights: light); traced counts the shadow rays

## neo/renderer/Vulkan/shaders/light_grid.comp (ours)

- shader function `bool Overlaps( vec3 amin, vec3 amax, vec3 bmin, vec3 bmax )`

## neo/renderer/Vulkan/shaders/lighting.comp (ours)

- shader function `LightMemory RememberedLight( Light l )`
- shader function `Lit LightPixel( ivec2 pixel, uint numPixels )` Lit
- shader function `float GIPlaneDistance( ivec2 q, vec4 s, vec3 p, int scale )` How far a point is from the plane of a gather sample. gi_fast.comp traced from another pixel of the block every frame.
- shader function `float RememberedShare( uint slot )` The share of a light's rays that got through in this tile, half of them where nothing is known
- shader function `float TraceLight( Light l, vec3 p, vec3 rayOrigin, float noise, inout float penumbra )` A shadow ray towards the light's disc, see LightPixel() every lamp has its own disc (l.origin.w), it was the same one for all + penumbra: the width of the half shadow here in world units
- shader function `ivec2 LastTile( ivec2 center )` Where the tile was last frame. Its own movement is unknown; the neighbours and the checks cover that.
- shader function `vec3 AOMultiBounce( float visibility, vec3 albedo )` Jimenez et al. 2016: light bouncing inside the occluded crease gives back some of what the visibility takes away, more for bright albedos (their cubic fit), so occlusion doesn't grey out light surfaces
- shader function `vec3 GIIrradiance( ivec2 pixel, float w, vec3 n )` Cosine weighted average of the incoming radiance (E / pi) at a pixel: a joint bilateral upsample of the four nearest gather pixels (bilinear weights times view distance and normal similarity), then the SH for the normal. The coefficients already carry Y0 and Y1 (gi_gather.comp): E / pi = Y0 * c0 + 2 / 3 * Y1 * c1 . n
- shader function `void ReadShadowMemory( ivec2 tile, uint word )` One word of the masks, 32 lights
- shader function `void ReservoirAdd( vec4 color, uint light, float sum, inout float pick, inout vec4 pickedColor, inout uint pickedLight )` The budget: with more shadowed lights on a pixel than lc.shadow.w rays, the brightest ones (all but one ray) are traced as always. The last ray goes to one of the others, picked at random by brightness and weighted up by how unlikely the pick was, so the average over the frames TAA blends is the same light as with every ray. A pixel with no more lights than rays is lit exactly as before. ...
- shader function `void WriteShadowMemory( uint word )`
- shader function `void WriteShares( uint word )`

## neo/renderer/Vulkan/shaders/lighting_common.glsl (ours)

- shader function `bool Broken( vec3 v )`
- shader function `bool Broken( vec4 v )` Infinite or not a number. Everything that averages over time has to ask: one such value stays in an average for good, the blurs hand it to its neighbors, and walls turn white or black patch by patch. By the bits, as compilers may assume that isnan() is never true.
- shader function `bool CastsShadows( Light l )` Lamps that id marked "noshadows" cast shadows in the direct light as well.
- shader function `bool LightContains( Light l, vec4 p4 )` The light images are clamped, so a light whose images aren't black at their edges has a color at any distance. The light tiles and the light grid only list a light near its volume: without this test, whatever shares a tile or cell with the volume gets that light and its neighbors don't, which showed as bright 16 pixel steps on the far wall around everything standing in front of it.
- shader function `float InterleavedGradientNoise( vec2 pixel, uint frame )` Interleaved gradient noise (Jimenez 2014): per pixel rotation of sample patterns
- shader function `float LampOverlap( float shown, vec3 sum )` How many times the light of the linear sum the old sum shows: 1 for one lamp, 2 for two equal ones. id's levels were lit with sums of display values, where two equal lamps show twice as bright as one; as amounts of light they show 1.4 times as bright. Rooms with many lamps came out a fifth darker than the level designers left them. This gives most of that back (lc.penumbra.w, r_vkLampOverlap), ...
- shader function `float LampRadius( Light l, vec3 p )` The light's radius as a surface at p sees it. A lamp mostly hangs a few units off a wall or ceiling: seen from close up its disc must not reach into them, or their backs would shadow it.
- shader function `float OverlapGain( float overlap, float arrived, float possible )` Arrived, possible: the light with and without the shadows
- shader function `float ToLinear( float c )`
- shader function `vec2 PixelToNdc( ivec2 pixel )`
- shader function `vec3 ReconstructPosition( vec2 ndc, float w )` Clip x = row0 . p + w0.x, clip y = row1 . p + w0.y, clip w = row3 . p + w0.z: solved for p
- shader function `vec3 ShadowRayEnd( Light l, vec3 from, vec3 lamp )` Where a shadow ray towards a lamp ends. id put the "noshadows" lamps into their fixtures and grates, as nothing blocked them, so those rays stop short of the lamp. The sun's volume has all that can stand in its way; without an end at its border the ray would cross the whole level.
- shader function `vec3 ToDisplay( vec3 c )`
- shader function `vec3 ToLinear( vec3 c )` Doom 3 multiplied and added the values of its textures and lights as they are stored, which is the gamma encoded scale of a monitor. A product survives that, a sum doesn't: two lamps of 0.5 gave 1.0, four times the light, so rooms with several lights burned out and surfaces fell off to black too early. The lighting passes convert each texture and light color where they read it, add up amounts ...

## neo/renderer/Vulkan/shaders/material_common.glsl (ours)

- shader function `Barycentrics ComputeBarycentrics( vec4 clip0, vec4 clip1, vec4 clip2, vec2 ndc, vec2 pixelToNdc )` clip: the three clip space vertexes; ndc: the pixel center; pixelToNdc: d(ndc) per pixel in x and y (y is negative: pixel rows go down, clip space y goes up). Barycentrics are linear in screen space when divided by w, so the 1/w weighted screen space barycentrics are interpolated and divided by the interpolated 1/w, for the pixel and for its right and lower neighbors.
- shader function `Vertex LoadVertex( bool dynamicPool, uint vertexIndex )`
- shader function `uvec3 TriangleVertexes( Cluster cluster, Geometry geo, uint tri )` The three vertexes (pool indexes) of triangle tri of a visibility buffer cluster entry
- shader function `vec2 TransformGradient( const vec4 rows[2], vec2 d )` TransformST for the difference between two coordinates
- shader function `vec3 SafeNormalize( vec3 v )`
- shader function `vec3 TransformVector( const vec4 rows[3], vec3 v )`
- shader function `vec4 SampleStage( uint code, const vec4 rows[2], vec2 st, vec2 dx, vec2 dy )`
- shader function `vec4 SampleTexture( uint code, vec2 uv, vec2 dx, vec2 dy )`
- shader function `void StreamFeedbackWrite( uint slot, vec2 dx, vec2 dy )`

## neo/renderer/Vulkan/shaders/material_detail.comp (ours)

- shader function `float Step( uint a, uint b, float luma )`

## neo/renderer/Vulkan/shaders/material_eval.glsl (ours)

- shader function `GBufferTexel EvaluateMaterial( uint id, ivec2 pixel, vec2 rate )`
- shader function `float BlendCoverage( float w, float hLayer, float hBase, float contrast )` Painted weight -> coverage: the layer's bright (high) texels appear first and the edge gets sharper with the contrast; weight 0 is always 0 and weight 1 always 1
- shader function `float BlendHeight( vec3 c )`
- shader function `float SkinTone( vec3 c )`
- shader function `float WetHash( vec2 p )`
- shader function `float WetNoise( vec2 p )`
- shader function `vec2 MotionVector( uint id, ivec2 pixel, out float viewDepth )`
- shader function `vec2 PixelToNdc( ivec2 pixel )` Pixel center in NDC (clip y up, rows go down)
- shader function `vec2 WetMask( vec3 world, vec3 face, float floorAmount, float wallAmount, float grooves )` x: standing water, y: damp
- shader function `vec3 PreviousPosition( uint index )` MotionVector Motion of a pixel's surface point: where it was on screen last frame (object and camera motion) also returns the point's clip w (view distance) A mesh that is posed, blown by the wind or simulated has last frame's positions of its vertexes in the motion history: the point was where the same barycentrics put it between those.
- shader function `vec4 ApplyBlendLayers( Surface surf, vec3 world, vec2 st, vec2 stdx, vec2 stdy, inout vec3 n, inout vec4 diffuse, inout vec4 specular )` The layers and wetness painted at a world position; returns the weights for the debug tint
- shader function `void BlendLayer( Surface surf, uint layer, vec2 st, vec2 stdx, vec2 stdy, float w, inout vec3 n, inout vec4 diffuse, inout vec4 specular )`

## neo/renderer/Vulkan/shaders/material_tiles.glsl (ours)

- shader function `uint MaterialType( Surface s )`
- shader function `uint PackTile( uvec2 tile, uvec2 rate )` List entry: tile x | tile y &lt;&lt; 12 | ( rate x - 1 ) &lt;&lt; 24 | ( rate y - 1 ) &lt;&lt; 25
- shader function `void UnpackTile( uint entry, out uvec2 tile, out uvec2 rate )`

## neo/renderer/Vulkan/shaders/math.glsl (ours)

- shader function `float Luminance( vec3 c )` Of a linear color
- shader function `uint PcgHash( uint v )` A random number for v, the same one every time
- shader function `vec2 EncodeNormal( vec3 n )` For the G-buffer, from 0 to 1
- shader function `vec2 OctEncode( vec3 n )` From -1 to 1
- shader function `vec3 DecodeNormal( vec2 e )`
- shader function `vec3 DecodeNormalMap( vec4 texel )` Doom 3 normal maps keep x in alpha (RXGB), see interaction.vfp
- shader function `vec3 OctDecode( vec2 e )`
- shader function `vec3 OctUnfold( vec2 e )` The point on the octahedron, not normalized
- shader function `void Basis( vec3 n, out vec3 t, out vec3 b )` Two directions that stand at right angles on n and on each other

## neo/renderer/Vulkan/shaders/micromap_bake.comp (ours)

- shader function `vec2 TexCoord( uint index )`

## neo/renderer/Vulkan/shaders/particle_collide.comp (ours)

- shader function `vec3 Bounce( vec3 velocity, vec3 normal )`
- shader function `vec3 Fly( vec3 position, vec3 velocity, vec3 normal, float remaining, vec3 accel, float lift )` Flies a bounced particle on for the given time (see FlyWith in particle_trace.glsl, shared with the GPU sparks)
- shader function `vec3 ModelOffset( ParticleSurface s, vec3 w )` A world space offset in the particle model's space
- shader function `void MoveVertex( uint vertex, vec3 offset )`

## neo/renderer/Vulkan/shaders/particle_trace.glsl (ours)

- shader function `bool TraceSolid( vec3 origin, vec3 dir, float tMax, out float tHit, out vec3 normal )` Closest front facing hit on the solid scene between origin and origin + dir * tMax: distance and the geometric normal facing the ray. Back faces of one sided surfaces are passed through, so particles that start inside a model or behind a wall don't stick to it.
- shader function `vec3 BounceWith( vec3 velocity, vec3 normal, float bounce, float friction )` A bounce: the speed into the surface is reversed and scaled by bounce, the speed along it loses friction
- shader function `vec3 FlyWith( vec3 position, vec3 velocity, vec3 normal, float remaining, vec3 accel, float lift, uint steps, uint maxBounces, float bounce, float friction, float restSpeedBase )` Flies a bounced particle on for the given time under its gravity in steps, bouncing again up to maxBounces (the first bounce counts); a particle too slow to leave the surface rests on it

## neo/renderer/Vulkan/shaders/pbr_brdf.glsl (ours)

- shader function `float PBR_D_GGX( float NdotH, float a2 )`
- shader function `float PBR_V_SmithGGXCorrelated( float NdotV, float NdotL, float a2 )`
- shader function `vec3 PBR_DirectLight( vec3 N, vec3 L, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale )`
- shader function `vec3 PBR_F_Schlick( vec3 f0, float VdotH )`
- shader function `vec3 PBR_SurfaceParms( vec3 orm, vec2 overrides )`

## neo/renderer/Vulkan/shaders/pose_clusters.comp (ours)

- shader function `vec3 Position( uint firstVertex, uint entry )`
- shader function `vec3 TriangleNormal( uint firstVertex, Meshlet m, uint t )` Of the side that is drawn (clockwise); zero for a triangle without area

## neo/renderer/Vulkan/shaders/post_bloom_down.comp (ours)

- shader function `vec3 Fetch( vec2 uv )`

## neo/renderer/Vulkan/shaders/post_bloom_up.comp (ours)

- shader function `vec3 Fetch( vec2 uv )`

## neo/renderer/Vulkan/shaders/post_common.glsl (ours)

- shader function `float PostNoise( vec2 pixel, float frame )` Interleaved gradient noise (Jimenez 2014)
- shader function `ivec2 RenderPixel( vec2 u )` Render resolution pixel of an output uv of the view (the scene is in the corner at render resolution)
- shader function `vec3 RGBToYCoCg( vec3 c )`
- shader function `vec3 YCoCgToRGB( vec3 c )`

## neo/renderer/Vulkan/shaders/post_dof_blur.comp (ours)

- shader function `float HighlightWeight( vec3 c )`

## neo/renderer/Vulkan/shaders/post_dof_common.glsl (ours)

- shader function `float CircleOfConfusion( ivec2 r )`
- shader function `float FocusDistance()`

## neo/renderer/Vulkan/shaders/post_edgeaa.comp (ours)

- shader function `float FetchLuma( ivec2 p )`
- shader function `float Luma( vec3 c )` Perceptual luma of the display referred image
- shader function `float SampleLuma( vec2 pos )`
- shader function `vec3 FetchColor( ivec2 p )`
- shader function `vec3 SampleColor( vec2 pos )` Bilinear sample at an output pixel position (pixel centers at .5), kept inside the view's area

## neo/renderer/Vulkan/shaders/post_final.frag (ours)

- shader function `vec3 Fetch( ivec2 p )`

## neo/renderer/Vulkan/shaders/post_motionblur.comp (ours)

- shader function `float Depth( ivec2 r )`
- shader function `vec2 PixelMotion( ivec2 r )` Motion of the surface at output uv u, in output pixels for the shutter

## neo/renderer/Vulkan/shaders/post_scene.glsl (ours)

- shader function `bool IsWeaponPixel( uint id )`

## neo/renderer/Vulkan/shaders/post_taa.comp (ours)

- shader function `vec3 SampleHistory( vec2 pos )`
- shader function `vec3 SceneSample( ivec2 p )`

## neo/renderer/Vulkan/shaders/post_tonemap.comp (ours)

- shader function `vec3 ACESFilm( vec3 x )`
- shader function `vec3 DoomRollOff( vec3 c, float knee )` Unchanged below the knee, an exponential shoulder above it that approaches 1 (on the brightest channel, so hues keep their ratios)
- shader function `vec3 SampleImage( vec2 uv )`

## neo/renderer/Vulkan/shaders/pt_atrous.comp (ours)

- shader function `vec2 FilteredVariance( ivec2 pixel, ivec2 size )` 3x3 Gaussian of the variance around the pixel

## neo/renderer/Vulkan/shaders/pt_common.glsl (ours)

- shader function `bool CellLights( vec3 p, out uint base, out uint count )` The lights of the world light grid cell around p: first list index and count
- shader function `bool EvalLight( Light l, PTSurface s, out vec3 total, out vec3 diffuse )` Light l at the surface without shadow: total, its diffuse part, and false when it adds nothing
- shader function `bool ReservoirAdd( inout float weightSum, float w, inout uint state )` Weighted reservoir sampling: add a candidate of weight w
- shader function `float Rand( inout uint state )`
- shader function `float TargetOf( Light l, PTSurface s )` The target function of the reservoirs: the luminance of the unshadowed contribution
- shader function `uint LightKey( Light l )`
- shader function `uint RngSeed( ivec2 pixel, uint frame, uint pass )` Random numbers: one PCG step per draw
- shader function `vec3 DiffuseAlbedo( PTSurface s )` The share of light the surface scatters diffusely: what the diffuse signal is divided by for denoising
- shader function `vec3 SpecularF0( PTSurface s )` The specular reflectance at normal incidence (indirect specular, GGX)

## neo/renderer/Vulkan/shaders/pt_denoise_common.glsl (ours)

- shader function `Guide LoadGuide( ivec2 pixel )`

## neo/renderer/Vulkan/shaders/pt_gbuffer.glsl (ours)

- shader function `PTSurface LoadSurface( ivec2 pixel )`
- shader function `bool HasSurface( ivec2 pixel )`

## neo/renderer/Vulkan/shaders/pt_path.glsl (ours)

- shader function `bool MonitorCell( uint index )` A wall that shares its cache cell with a monitor finds the monitor's light in it, which is far too bright for a reflection. Nothing else glows brighter than white.
- shader function `float LobeCone( PTSurface s, bool specular )` How much of a texture a ray sees at its hit, for giRayCone: a pixel, widened by the roughness, in a reflection
- shader function `float LobeScale( SceneHit h, bool specular )` The light a hit sends into a diffuse or a specular ray. Monitors light the room with many times the light of their picture (SCREEN_LIGHT in GlassReflections.cpp); a reflection takes that back, like reflect_trace.comp, and shows the picture itself.
- shader function `float SmithG1( float nx, float a2 )`
- shader function `vec3 ClampRadiance( vec3 c )`
- shader function `vec3 HitDirect( SceneHit h, inout uint state )` One light of the cell at a hit, diffuse, with its shadow ray (next event estimation)
- shader function `vec3 HitRadiance( SceneHit h, vec3 dir, bool reflection, int bouncesLeft, inout uint state )` Radiance leaving a hit towards the ray; bouncesLeft more diffuse bounces follow it. A reflection needs its light on the texture at the hit: the cache has one color for a whole cell, which showed as colored squares on smooth metal.
- shader function `void ReservoirLight( ivec2 pixel, PTSurface s, vec3 origin, vec3 albedoD, inout uint state, out vec3 diffuse, out vec3 specular )` The direct light of the pixel's reservoir, with its shadow ray: diffuse divided by the diffuse albedo, and specular

## neo/renderer/Vulkan/shaders/pt_restir.comp (ours)

- shader function `bool SameSurface( vec4 g, PTSurface s )` Last frame's surface at a pixel is the same surface: close view distance and normal

## neo/renderer/Vulkan/shaders/pt_reuse_common.glsl (ours)

- shader function `PackedPath PackPath( Path path )`
- shader function `Path UnpackPath( PackedPath i )`
- shader function `Shifted OwnPath( PTSurface s, vec3 origin, Path path )` The light of a path that is already in the surface's own reservoir
- shader function `bool PathArrives( vec3 origin, vec3 hit )` Does a ray from origin end at the hit? Asks for the surface as well as for a free way: what was hit may have left.
- shader function `bool ReconnectPath( PTSurface s, vec3 origin, Path path, vec3 pathOrigin, out Shifted shifted )` The path's hit seen from another surface; nobody has asked yet whether something is in between
- shader function `bool Reconnectable( PTSurface s, bool specular, float dist )` A hit can serve another surface when that one scatters widely and isn't right next to it: otherwise the light changes too much between the two.
- shader function `bool ReservoirMerge( inout float weightSum, Shifted shifted, float weight, float samples, inout uint state )` Weighted reservoir sampling: true when the new path takes the place of the chosen one. samples is its confidence.
- shader function `bool ShiftPath( PTSurface s, vec3 origin, inout Path path, vec3 pathOrigin, out Shifted shifted )` A path given to a surface; replayed ones are traced and take over what they find there
- shader function `bool TracePath( PTSurface s, vec3 origin, uint seed, out Path path, out Shifted found )` The path that a seed gives at a surface, traced
- shader function `float SpecularShare( PTSurface s, vec3 f0 )`
- shader function `float TargetOfLight( PTSurface s, vec3 light, bool specular )`
- shader function `vec3 LobeLight( PTSurface s, bool specular, vec3 dir, out float pdf )` What a surface sends to the eye of light from dir, and how likely its own rays go there. Both per solid angle, with the choice of the lobe in the probability.
- shader function `vec3 PathOrigin( PTSurface s )`
- shader function `void SampleLobe( PTSurface s, inout uint state, out bool specular, out vec3 dir )` The lobe and the direction that a path's random numbers give at a surface

## neo/renderer/Vulkan/shaders/pt_reuse_spatial.comp (ours)

- shader function `bool Neighbor( ivec2 pixel, PTSurface s, inout uint state, out ivec2 q )` A random pixel around this one that shows a similar surface
- shader function `uint PixelIndex( ivec2 pixel )`

## neo/renderer/Vulkan/shaders/pt_reuse_trace.comp (ours)

- shader function `bool PreviousPath( ivec2 pixel, ivec2 size, PTSurface s, out Path path, out vec3 origin )` Last frame's path of the same surface
- shader function `vec3 PrevOrigin( ivec2 pixel, vec4 g )` Where last frame's paths of a pixel started
- shader function `void RefreshRadiance( inout Path path )` The light that leaves a hit now, when the radiance cache knows the place

## neo/renderer/Vulkan/shaders/reflect_common.glsl (ours)

- shader function `uint ProbeGridSlot( ivec3 cell )` Toroidal slot of a cell (a cell keeps its slot while the grid follows the camera)
- shader function `vec3 CubeDirection( uint face, vec2 texel, float size )` Direction through texel ( x, y ) of a cube face, Vulkan's face order and orientation
- shader function `vec3 EnvironmentBRDF( vec3 f0, float roughness, float nv )` Karis' analytic fit of the split sum environment BRDF (Unreal Engine 4 mobile)
- shader function `vec3 ImportanceSampleGGX( vec2 u, vec3 n, float roughness )`
- shader function `vec3 KeepShine( vec3 surface, vec3 added, vec4 shine )` What to add to a surface so that the added light is still there after the contrast

## neo/renderer/Vulkan/shaders/reflect_probe_filter.comp (ours)

- shader function `vec2 Hammersley( uint i, uint n )`

## neo/renderer/Vulkan/shaders/reflect_probes.glsl (ours)

- shader function `bool SampleProbes( vec3 p, vec3 n, vec3 v, vec3 dir, float roughness, out vec3 color )` Probes around p (trilinear, DDGI style weights), rescaled to the GI at p; false without a valid probe

## neo/renderer/Vulkan/shaders/reflect_resolve.comp (ours)

- shader function `bool SameSurface( vec4 ps, vec4 s )`
- shader function `half1 GuideWeight( vec4 center, vec4 other )`

## neo/renderer/Vulkan/shaders/reflect_trace.comp (ours)

- shader function `bool TraceScreen( vec3 origin, vec3 dir, float jitter, out vec3 color, out float fade, out float dist )` Screen space march: true with the lit color and an edge fade when the ray meets the depth buffer
- shader function `ivec2 NdcToPixel( vec2 ndc )`
- shader function `vec3 GatheredRadiance( ivec2 pixel, vec3 dir, float roughness )` What a rough surface reflects, from the pixel's gathered light: its spherical harmonics towards dir
- shader function `vec3 VisibleNormal( vec2 u, vec3 n, vec3 v, float roughness )` Half vector of the normals that the eye can see (ggx_vndf.glsl): no rays wasted on facets that face away, which is where grazing reflections got their noise from

## neo/renderer/Vulkan/shaders/remaster_glass.frag (ours)

- shader function `vec3 SceneAt( vec2 uv )`

## neo/renderer/Vulkan/shaders/rt_shadow.glsl (ours)

- shader function `bool CandidateBlocks( rayQueryEXT q )` Alpha test of a candidate hit on a perforated caster, like the visibility buffer's alpha tested pass
- shader function `float SpecularTable( float x )` Doom 3's specular table (R_SpecularTableImage): what the ARB2 interaction program reads for N.H
- shader function `float TraceShadow( vec3 origin, vec3 target )`
- shader function `float TraceShadowBlocker( vec3 origin, vec3 target, uint mask, out float blocker )` 1 lit, 0 in shadow + the instance mask of the casters (ShadowMaskOfLight) + blocker: how far along the way to the target the blocker is, 0..1. Any blocker (the ray ends at the first one it finds), which is close enough for the width of a penumbra
- shader function `float TraceShadowMask( vec3 origin, vec3 target, uint mask )`
- shader function `uint ShadowMaskOfLight( uint lightFlags )`
- shader function `vec4 SampleLod( uint code, vec2 uv, float lod )`

## neo/renderer/Vulkan/shaders/rtao.comp (ours)

- shader function `bool RayGetsAway( vec3 origin, vec3 dir, float reach )` true: nothing within reach

## neo/renderer/Vulkan/shaders/scene.glsl (ours)

- shader function `vec2 TransformST( const vec4 rows[2], vec2 st )` A stage's texture matrix applied to texture coordinates
- shader function `vec3 TransformPoint( const vec4 rows[3], vec3 p )`
- shader function `void TransformBounds( const vec4 rows[3], vec3 bmin, vec3 bmax, out vec3 center, out vec3 extents )` World space box of an object space box (Arvo: center moves with the matrix, extents with |matrix|)

## neo/renderer/Vulkan/shaders/scene_geometry.glsl (ours)

- shader function `float VertexFloat( bool dynamicPool, uint index )`
- shader function `uint GeometryIndex( bool dynamicPool, uint index )`

## neo/renderer/Vulkan/shaders/shadow_filter.comp (ours)

- shader function `vec2 Spiral( int i, int count, float turn )`
- shader function `void Finish( ivec2 pixel, vec4 share )`

## neo/renderer/Vulkan/shaders/skin.comp (ours)

- shader function `vec2 TexCoord( SkinJob job, uint v )`
- shader function `vec3 Position( SkinJob job, uint v )`
- shader function `vec3 SafeNormalize( vec3 v )`
- shader function `void SumTriangles( SkinJob job, uint v, inout vec3 n, inout vec3 t0, inout vec3 t1 )` The triangles around vertex v; tangents only when asked for

## neo/renderer/Vulkan/shaders/sky_common.glsl (ours)

- shader function `vec2 SkyMapUV( vec3 dir )` Where the map for the rays has a direction
- shader function `vec3 SkyAir( SkyState s, vec3 dir )` The haze itself: bright along the horizon, brightest under the sun
- shader function `vec3 SkyDisc( SkyState s, vec3 dir )` The sun is smaller there than here
- shader function `vec3 SkyLight( SkyState s, vec3 dir )`
- shader function `vec4 SkyClouds( SkyState s, vec3 dir, vec3 air )` Veils of dust high above: a = how much of the sky behind them is left
- shader function `vec4 SkyLand( SkyState s, vec3 dir, vec3 horizon )` The landscape at the horizon and the base on it, seen through the haze: a = what is left of the sky behind it
- shader function `vec4 SkyNoise( SkyState s, vec2 uv )`
- shader function `vec4 SkyWall( SkyState s, vec3 dir )` The storm comes as a wall of dust that rises over the horizon until there is nothing else: a = what is left behind it

## neo/renderer/Vulkan/shaders/sky_land.comp (ours)

- shader function `float Building( vec2 p, out uint which )` Height of the building at a place, 0 = none. Boxes, and chimneys whose tops are far above the rest.
- shader function `float Ground( vec2 p )`
- shader function `float Noise( vec2 p )` Value noise, -1 to 1
- shader function `float Random( uvec2 p )`
- shader function `float Ridges( vec2 p )` 0 to 1, sharp at the top, as wind and slides leave a slope
- shader function `float SunOn( vec2 p, float h )` 1 = nothing between this place and the sun

## neo/renderer/Vulkan/shaders/sp_common.glsl (ours)

- shader function `float SP_PixelSize( float w )` World size of a pixel at view distance w
- shader function `float SP_SolidAngle( vec2 texel )`
- shader function `float SP_Weight( vec3 probePos, vec3 probeNormal, vec3 p, vec3 n, float footprint )` How well a probe stands for a surface sample: both on one plane, facing the same way
- shader function `ivec2 SP_Atlas( uint probe )` Top left texel of a probe's map in the atlases; adaptive probes follow in the rows below the tiles
- shader function `uint SP_Index( ivec2 tile )`
- shader function `vec3 SP_Direction( vec2 texel )` The direction through a point of the map, and the solid angle of a texel there
- shader function `vec3 SP_Normal( uint packed )`

## neo/renderer/Vulkan/shaders/sp_geometry.glsl (ours)

- shader function `bool SP_Surface( ivec2 px, out vec3 p, out vec3 n, out float w )` The surface under a pixel. The G-buffer's normal is the bumped one; a probe on a bump would look into the wall, so probes use the normal of the depth buffer's surface where that is clear. Needs viewDepth, ids and gNormal.

## neo/renderer/Vulkan/shaders/sp_near.glsl (ours)

- shader function `float Rand( ivec2 g, uint salt )`
- shader function `void NearLight( ivec2 at, vec3 p, vec3 n, float w, uint probe, inout vec4 r, inout vec4 g, inout vec4 b )` P, n, w: the pixel's surface; probe: one of those blended into r, g, b, picked by its share

## neo/renderer/Vulkan/shaders/sp_rays.glsl (ours)

- shader function `bool ScreenRay( vec3 origin, vec3 dir, float reach, out vec4 result, out float change, out float start )` The part of a ray that the depth buffer can answer. rgb: radiance, a: distance; false: go on in the world from start. reach: how far to walk, gc.spParams2.x at most is what the depth buffer is good for
- shader function `bool TraceScreen( vec3 origin, vec3 dir, float tMax, out float t, out ivec2 px )` Walks the nearest depth pyramid. True: the ray hits what pixel px shows, at distance t. False: nothing is in the way up to t, what follows isn't known (behind something, off screen, end of the walk).
- shader function `vec2 ToPixels( vec4 clip )`
- shader function `vec3 EntryRadiance( uint index, vec3 p, vec3 n, vec3 albedo, vec3 emissive, vec3 dir, out float change )` The light a ray brings from a cache entry, or from its surface while the entry has none
- shader function `vec4 WorldRay( vec3 origin, vec3 dir, float start, float reach, out uint kind, out float change )` The rest of it, up to reach. kind: RAY_WORLD or RAY_MISS

## neo/renderer/Vulkan/shaders/sp_trace.glsl (ours)

- shader function `float Random( uint a, uint b )`
- shader function `uvec4 PackRay( vec4 result, float change, uint kind, uint place )` A finished ray between the stages: radiance and change as halves, distance, how it ended | its place in rayOf &lt;&lt; 8. A pending one: direction, start, nothing, RAY_PENDING | its place &lt;&lt; 8
- shader function `vec3 RayOrigin( ScreenProbe probe )`
- shader function `void FindOldProbes( ScreenProbe probe, vec3 n )` The probes of the last frame that sat on this probe's surface

## neo/renderer/Vulkan/shaders/spark_sim.comp (ours)

- shader function `vec3 ConeDirection( vec3 dir, float cone, inout uint state )` A direction within the cone of half angle cone around dir, uniform over the cone's cap
- shader function `vec3 SparkPosition( vec3 origin, vec3 velocity, vec3 accel, float age, uint steps, uint maxBounces )` Where the spark is at an age: the free flight until it hits something, then the bounces (FlyWith counts the first hit as its first bounce)

## neo/renderer/Vulkan/shaders/sss.comp (ours)

- shader function `vec2 Mask( ivec2 p )`

## neo/renderer/Vulkan/shaders/tangent_frame.glsl

- shader function `of this software and associated documentation files(the "Software")`

## neo/renderer/Vulkan/shaders/vertex_format.glsl (ours)

- shader function `float PackDirection( vec3 v )`
- shader function `vec3 InputDirection( vec3 v )`
- shader function `vec3 UnpackDirection( float word )`
- shader function `vec3 UnpackDirection( vec2 e )` Both at -1: a vector without a length (meshes with broken texture coordinates have such tangents)

## neo/renderer/Vulkan/shaders/visbuffer_common.glsl (ours)

- shader function `bool BoxInFrustum( vec3 center, vec3 extents )` A world space box against the frustum planes (normals point out)
- shader function `float InstanceScale( const vec4 rows[3] )` World space box of a sphere under an instance transform (uniform scale assumed by the radius)

## neo/renderer/Vulkan/shaders/visdebug.frag (ours)

- shader function `vec3 HashColor( uint x )`

## neo/renderer/Vulkan/shaders/vt_sample.glsl (ours)

- shader function `vec2 VtPhysical( uint base, uint pagesLog2, vec2 uv, uint level )` Physical cache coordinates of uv at a level of the page table
- shader function `vec4 VtFetch( uint code, vec2 p0, vec2 p1, float blend )`
- shader function `void ApplyVirtualTexture( uint vtBase, uint vtInfo, vec4 diffuseColor, vec4 specularColor, ivec2 pixel, vec2 uv, vec2 dx, vec2 dy, inout vec4 diffuse, inout vec4 specular, inout vec3 local, inout vec4 orm, inout bool haveOrm )` Replaces the layers the virtual texture has; uv and its gradients are in the diffuse stage's space

## neo/renderer/Vulkan/shaders/wet_surface.glsl (ours)

- shader function `vec3 WET_DirectLight( vec3 n, vec3 l, vec3 v, vec3 albedo, vec3 f0, float roughness, float specularScale )`

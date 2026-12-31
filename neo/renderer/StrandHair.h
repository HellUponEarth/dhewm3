// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __STRANDHAIR_H__
#define __STRANDHAIR_H__

/*
===============================================================================

	Strand hair: every hair of a head is a curve of its own, after Tafuri, "Strand-based Hair Rendering in Frostbite",
	SIGGRAPH 2019 (Advances in Real-Time Rendering in Games).

	The file <head>.strands lies beside <head>.md5mesh and holds groups of strands (scalp, beard, brows), each with a material.
	A strand is a fixed number of points. A tenth or so of the strands are guides: only they are moved, as points held
	together by constraints, on the processor (idStrandSim). Every other strand follows its guide at the distance it was
	combed at. The graphics card turns the points into ribbons that face the viewer (Vulkan/vk_strands.cpp,
	shaders/strand_ribbons.comp), which are then drawn, lit and traced like every other surface of the scene. Their material
	has the keyword "strandHair" and says what colour the hair is (shaders/hair_color.glsl, hair_strands.glsl).

	The layered strips of Hair.h stay: they are the hair of a head farther away than r_strandHairDistance, of a head
	without a .strands file, and with r_strandHair 0. A group names the strip materials it stands in for.

	Cost of a head of 20,000 strands of 8 points: 3 MB on the graphics card once, 11 MB of vertexes per view that shows it,
	280,000 triangles to draw and to refit for the rays, a tenth of a millisecond of the processor for its guides. Farther
	away the first strands of the file stand for all of them, each one wider. Nothing runs for heads without such a file.

	Needs <atomic>, <memory> and <vector>, which have to come before the idlib headers.

===============================================================================
*/

const int STRAND_FILE_VERSION	= 1;
const int STRAND_MIN_POINTS		= 2;
const int STRAND_MAX_POINTS		= 32;

// the head and the shoulders as far as hair is concerned
class idRenderModelStatic;
class idRenderEntityLocal;
struct srfTriangles_s;

struct strandSphere_t {
	int							joint;
	idVec3						center;			// in the space of the joint
	float						radius;
};

// What a group is like when nothing moves it, the same for every head with this model. Shared with the back end, which
// keeps the words on the graphics card: see strand_ribbons.comp for what they hold.
struct strandGroup_t {
	const idMaterial *			shader;
	idList<const idMaterial *>	replaces;		// strip hair (Hair.h) that is left out while these strands are shown
	int							pointsPerStrand;
	int							numGuides;
	int							numStrands;		// in the file. The first ones stand for all of them when fewer are drawn
	float						width;			// of a strand at its root, units
	float						tipWidth;		// share of that at its tip
	float						stiffness[2];	// how much of the way back to its combed place a point goes in 1/60 s: root, tip
	float						damping;		// share of its speed a point loses in 1/60 s
	float						gravity;		// 1 = as heavy as it is
	idVec3						center;			// the middle of the head in the space of centerJoint: hair points away from it
	int							centerJoint;
	std::vector<strandSphere_t>	spheres;
	std::vector<int>			joints;			// of the model, the ones this group hangs on
	std::vector<int>			guideJoints;	// index in joints, per guide
	std::vector<idVec3>			guidePoints;	// combed, in the space of the guide's joint: numGuides * pointsPerStrand
	std::vector<float>			guideLengths;	// from the point before, the same count
	idBounds					jointBounds;	// of all points, each in the space of its joint, and of the largest offset

	uint32_t					id;				// never used again for another group
	std::vector<uint32_t>		words;			// for the graphics card
	std::vector<uint32_t>		indexes;		// the ribbons of all strands, two triangles a segment
	uint32_t					guideOffset, strandOffset, pointOffset;		// in words

	// owned by vk_strands.cpp (back end)
	uint32_t					poolFirst, poolCount;
	uint32_t					indexFirst, indexCount;
	std::atomic<uint32_t>		generation;		// of the pool that has it, 0 = not uploaded

								strandGroup_t();
								~strandGroup_t();	// gives the pool ranges back
private:
								strandGroup_t( const strandGroup_t & );
	void						operator=( const strandGroup_t & );
};

/*
===============================================================================

	idStrandHair

	The strands of one model, read from its file

===============================================================================
*/

class idStrandHair {
public:
	std::vector<std::shared_ptr<strandGroup_t> >	groups;

	// NULL without a file, or with one that doesn't fit the joints of the model
	static idStrandHair *		Load( const char *modelName, const idList<idMD5Joint> &joints );
	int							Memory( void ) const;

private:
	static bool					ReadGroup( idFile *file, const char *fileName, const idList<int> &jointFor, strandGroup_t &group );
	static void					Pack( strandGroup_t &group, const std::vector<int> &strandGuides, const std::vector<float> &strandRoots,
									const std::vector<idVec4> &strandPoints );
};

/*
===============================================================================

	idStrandSim

	The guides of one head in the world. A point keeps the speed it has, falls, is drawn back to the place it was combed
	to, keeps its distance to the point before it and stays out of the head. Where guides crowd they slow each other
	down and push apart, which is worked out on a coarse grid around the head and not guide against guide.

===============================================================================
*/

class idStrandSim {
public:
								idStrandSim( void );

	// One frame. Returns false once the hair lies still, until something moves the head again.
	bool						Advance( const idStrandHair &hair, const renderEntity_t &ent, int time );
	// the guides of a group as the graphics card wants them: in the space of the entity, four floats a point
	void						GuidePoints( const idStrandHair &hair, int group, const renderEntity_t &ent, std::vector<float> &points ) const;
	bool						IsFor( const idStrandHair &hair ) const { return madeFor == &hair; }

private:
	struct group_t {
		std::vector<idVec3>		points;			// world
		std::vector<idVec3>		last;			// where they were a step ago
		std::vector<idVec3>		combed;			// where the head wants them now
	};
	std::vector<group_t>		groups;
	const idStrandHair *		madeFor;
	int							lastTime;
	float						unspent;		// seconds not yet stepped
	int							stillFrames;
	idVec3						lastOrigin;

	// the grid
	std::vector<idVec4>			cells;			// summed speed and count of points
	std::vector<idVec4>			restCells;		// count of points when combed, in w

	void						Reset( const idStrandHair &hair, const renderEntity_t &ent );
	void						Comb( const strandGroup_t &group, const renderEntity_t &ent, std::vector<idVec3> &combed ) const;
	float						Step( const strandGroup_t &group, group_t &state, const renderEntity_t &ent, float seconds );
	void						Crowd( const strandGroup_t &group, group_t &state, float seconds );
};

// what a strand surface of a snapshot was made with (srfTriangles_t::strands). The back end reads it.
struct strandPose_t {
	std::shared_ptr<strandGroup_t>	group;
	std::vector<float>			guides;			// idStrandSim::GuidePoints
	std::vector<float>			joints;			// of group->joints, three rows of four each, in the space of the entity
	int							numStrands;		// drawn, the first ones of the group
	float						widthScale;		// each stands for this many
	int							frame;			// tr.frameCount it was made in
};

// for tr_light.cpp: true if the hair of this entity must come, go or move, its snapshot is out of date then
bool	R_Strands_Update( idRenderEntityLocal *def );
// for the next InstantiateDynamicModel(): the entity's guides, NULL = no strands on this one
void	R_Strands_Show( const idRenderEntityLocal *def );
const idRenderEntityLocal *R_Strands_Shown( void );
// adds the strand surfaces of a head to its snapshot, or takes them away. firstId: after the ids of the model's meshes
void	R_Strands_AddSurfaces( idRenderModelStatic *snapshot, const idStrandHair *hair, const renderEntity_t *ent, int firstId );
// true if this strip hair is left out because strands stand in for it
bool	R_Strands_Replace( const idStrandHair *hair, const idMaterial *stripShader );
void	R_Strands_FreePose( srfTriangles_t *tri );
void	R_Strands_FreeSim( idRenderEntityLocal *def );

// vk_strands.cpp: 0 = the graphics card can't make ribbons, otherwise changes when its pool was made anew
#ifdef D3_VULKAN
uint32_t	VK_Strands_Generation( void );
void		VK_Strands_FreeGroup( strandGroup_t *group );
#else	// dedicated server
inline uint32_t VK_Strands_Generation( void ) { return 0; }
inline void VK_Strands_FreeGroup( strandGroup_t * ) {}
#endif

#endif /* !__STRANDHAIR_H__ */

/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

// Code Modification - Jolt Physics: the engine side of idPhysicsService (framework/PhysicsService.h) on top
// of Jolt Physics 5.7 (MIT, libs/JoltPhysics). One Jolt PhysicsSystem per engine; the game resets it on map
// load and steps it once per game frame. Units: the interface is in game units (inches), Jolt works in
// meters, so every position, length and velocity is scaled by UNITS_TO_METERS on the way in and back.
//
// Jolt's headers come first: like NVRHI they include the C++ library, and idlib's Str.h #defines strcmp and
// friends (see the MSVC note in docs/VulkanRenderer.md). With JOLT_SERVICE_STANDALONE the file builds without
// the engine (headless test outside the repository).

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/PhysicsMaterial.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/ConeConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <thread>
#include <memory>
#include <vector>
#include <unordered_map>

// before idlib's headers, which #define vsnprintf away in favor of idStr::vsnPrintf
static void Phys_VFormat( char *buf, size_t size, const char *fmt, va_list ap ) { vsnprintf( buf, size, fmt, ap ); }

#ifdef JOLT_SERVICE_STANDALONE
#include "PhysicsService.h"
static void Phys_Printf( const char *fmt, ... ) { va_list ap; va_start( ap, fmt ); vprintf( fmt, ap ); va_end( ap ); }
static int Phys_NumThreads( void ) { return std::max( 1, std::min( 8, (int)std::thread::hardware_concurrency() - 1 ) ); }
#else
#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/JobSystem.h"
#include "framework/PhysicsService.h"
static void Phys_Printf( const char *fmt, ... ) {
	char buf[1024];
	va_list ap; va_start( ap, fmt ); Phys_VFormat( buf, sizeof( buf ), fmt, ap ); va_end( ap );
	common->Printf( "%s", buf );
}
// Jolt runs its own worker pool: its jobs form a graph that spawns jobs and waits on barriers, which the
// engine's job lists (fixed batches, submit then wait) can't express. It uses as many threads as the engine's
// pool; the step runs while the game thread waits on it, so the two pools are rarely busy at once.
static int Phys_NumThreads( void ) { return std::max( 1, std::min( 8, jobSystem ? jobSystem->GetNumWorkers() : 1 ) ); }
#endif

namespace {

const float UNITS_TO_METERS = 0.0254f;
const float METERS_TO_UNITS = 1.0f / UNITS_TO_METERS;
const int MAX_BODIES = 65536;
const int MAX_BODY_PAIRS = 65536;
const int MAX_CONTACT_CONSTRAINTS = 16384;
const int MAX_QUEUED_CONTACTS = 8192;
const int HANDLE_INDEX_BITS = 20;
const int HANDLE_INDEX_MASK = ( 1 << HANDLE_INDEX_BITS ) - 1;

// ---- layers ----
namespace BroadPhase {
	const JPH::BroadPhaseLayer NON_MOVING( 0 );
	const JPH::BroadPhaseLayer MOVING( 1 );
	const unsigned NUM = 2;
}

// which object layers touch: static world vs everything that moves except proxies (they are moved by the
// game, which already keeps them out of the world); debris doesn't hit debris (cheap gibs and shells)
static bool LayersCollide( int a, int b ) {
	static const bool table[PHYS_NUM_LAYERS][PHYS_NUM_LAYERS] = {
		//				static	moving	debris	proxy
		/* static */	{ false, true,	true,	false },
		/* moving */	{ true,	true,	true,	true },
		/* debris */	{ true,	true,	false,	true },
		/* proxy */		{ false, true,	true,	false },
	};
	return a >= 0 && b >= 0 && a < PHYS_NUM_LAYERS && b < PHYS_NUM_LAYERS && table[a][b];
}

class ObjectPairFilter : public JPH::ObjectLayerPairFilter {
public:
	bool ShouldCollide( JPH::ObjectLayer a, JPH::ObjectLayer b ) const override { return LayersCollide( a, b ); }
};

class BroadPhaseLayers : public JPH::BroadPhaseLayerInterface {
public:
	unsigned GetNumBroadPhaseLayers() const override { return BroadPhase::NUM; }
	JPH::BroadPhaseLayer GetBroadPhaseLayer( JPH::ObjectLayer layer ) const override {
		return layer == PHYS_LAYER_STATIC ? BroadPhase::NON_MOVING : BroadPhase::MOVING;
	}
#if defined( JPH_EXTERNAL_PROFILE ) || defined( JPH_PROFILE_ENABLED )
	const char *GetBroadPhaseLayerName( JPH::BroadPhaseLayer layer ) const override { return layer == BroadPhase::NON_MOVING ? "static" : "moving"; }
#endif
};

class ObjectVsBroadPhase : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
	bool ShouldCollide( JPH::ObjectLayer layer, JPH::BroadPhaseLayer bp ) const override {
		if ( bp == BroadPhase::NON_MOVING ) {
			return LayersCollide( layer, PHYS_LAYER_STATIC );
		}
		return true;
	}
};

class LayerMaskFilter : public JPH::ObjectLayerFilter {
public:
	explicit LayerMaskFilter( int mask ) : mask( mask ) {}
	bool ShouldCollide( JPH::ObjectLayer layer ) const override { return layer < 31 && ( mask & ( 1 << layer ) ) != 0; }
	int mask;
};

// one plain Jolt material per game material; the service maps it back. Not a subclass: Jolt is built
// without RTTI (its default), and a subclass compiled with RTTI in the engine would need Jolt's type info.
typedef std::unordered_map<const JPH::PhysicsMaterial *, const idMaterial *> materialBackMap_t;

// ---- conversions ----
static JPH::Vec3 ToJoltVec( const float v[3] ) { return JPH::Vec3( v[0], v[1], v[2] ) * UNITS_TO_METERS; }
static JPH::RVec3 ToJoltPos( const float v[3] ) { return JPH::RVec3( v[0], v[1], v[2] ) * UNITS_TO_METERS; }
static void FromJolt( JPH::Vec3Arg v, float out[3] ) { out[0] = v.GetX() * METERS_TO_UNITS; out[1] = v.GetY() * METERS_TO_UNITS; out[2] = v.GetZ() * METERS_TO_UNITS; }
static void FromJoltPos( JPH::RVec3Arg v, float out[3] ) { out[0] = (float)v.GetX() * METERS_TO_UNITS; out[1] = (float)v.GetY() * METERS_TO_UNITS; out[2] = (float)v.GetZ() * METERS_TO_UNITS; }

// Doom's axis rows are the body's local axes in world space: the columns of the rotation matrix
static JPH::Quat ToJoltRot( const float a[9] ) {
	JPH::Mat44 m( JPH::Vec4( a[0], a[1], a[2], 0 ), JPH::Vec4( a[3], a[4], a[5], 0 ), JPH::Vec4( a[6], a[7], a[8], 0 ), JPH::Vec4( 0, 0, 0, 1 ) );
	JPH::Quat q = m.GetQuaternion();
	return q.LengthSq() > 1e-12f ? q.Normalized() : JPH::Quat::sIdentity();
}
static void FromJoltRot( JPH::QuatArg q, float a[9] ) {
	JPH::Mat44 m = JPH::Mat44::sRotation( q );
	for ( int i = 0; i < 3; i++ ) {
		JPH::Vec3 c = m.GetColumn3( i );
		a[i * 3 + 0] = c.GetX(); a[i * 3 + 1] = c.GetY(); a[i * 3 + 2] = c.GetZ();
	}
}

static bool Finite3( const float v[3] ) { return std::isfinite( v[0] ) && std::isfinite( v[1] ) && std::isfinite( v[2] ); }

static void JoltTrace( const char *fmt, ... ) {
	char buf[1024];
	va_list ap; va_start( ap, fmt ); Phys_VFormat( buf, sizeof( buf ), fmt, ap ); va_end( ap );
	Phys_Printf( "Jolt: %s\n", buf );
}

#ifdef JPH_ENABLE_ASSERTS
static bool JoltAssert( const char *expr, const char *msg, const char *file, JPH::uint line ) {
	Phys_Printf( "Jolt assert: %s %s (%s:%u)\n", expr, msg ? msg : "", file, line );
	return false;
}
#endif

class JoltPhysicsService : public idPhysicsService, public JPH::ContactListener {
public:
	JoltPhysicsService();
	~JoltPhysicsService() override;

	int				GetVersion( void ) const override { return PHYSICS_SERVICE_VERSION; }
	void			ResetWorld( const float gravity[3] ) override;
	int				CreateBody( const physBodyDesc_t &desc ) override;
	void			DestroyBody( int body ) override;
	void			SetBodyEnabled( int body, bool enabled ) override;
	bool			GetBodyState( int body, physBodyState_t &state ) const override;
	void			SetBodyTransform( int body, const float origin[3], const float axis[9], bool wake ) override;
	void			MoveKinematic( int body, const float origin[3], const float axis[9], float seconds ) override;
	void			SetBodyVelocity( int body, const float linear[3], const float angular[3] ) override;
	void			AddImpulse( int body, const float point[3], const float impulse[3] ) override;
	void			AddAngularImpulse( int body, const float impulse[3] ) override;
	void			WakeBody( int body ) override;
	void			SleepBody( int body ) override;
	void			SetBodyGravityFactor( int body, float factor ) override;
	void			SetBodyReportsContacts( int body, bool report ) override;
	int				CreateConstraint( const physConstraintDesc_t &desc ) override;
	void			DestroyConstraint( int constraint ) override;
	void			Step( float seconds, int subSteps ) override;
	int				GetContacts( physContact_t *contacts, int maxContacts ) override;
	bool			CastRay( const float start[3], const float end[3], int layerMask, int ignoreBody, physRayResult_t &result ) const override;
	int				GetNumBodies( void ) const override { return (int)system->GetNumBodies(); }
	int				GetNumActiveBodies( void ) const override { return (int)system->GetNumActiveBodies( JPH::EBodyType::RigidBody ); }

	// JPH::ContactListener, called from the worker threads during Step
	void			OnContactAdded( const JPH::Body &b1, const JPH::Body &b2, const JPH::ContactManifold &manifold, JPH::ContactSettings &settings ) override;

private:
	struct BodySlot {
		JPH::BodyID			id;
		int					generation = 0;
		int					userData = 0;
		bool				used = false;
		bool				enabled = true;
		bool				reports = false;
	};
	struct ConstraintSlot {
		JPH::Ref<JPH::Constraint> constraint;
		int					generation = 0;
		int					bodyA = 0, bodyB = 0;
		bool				used = false;
	};

	BodySlot *				Slot( int handle );
	const BodySlot *		Slot( int handle ) const;
	int						HandleOfBody( const JPH::Body &b ) const { return (int)b.GetUserData(); }
	JPH::RefConst<JPH::Shape> BuildShape( const physBodyDesc_t &desc );
	// only read during Step (contact callbacks) and between steps, only written between steps
	const idMaterial *		MaterialOf( const JPH::PhysicsMaterial *m ) const {
		auto it = m ? materialBack.find( m ) : materialBack.end();
		return it != materialBack.end() ? it->second : nullptr;
	}
	const JPH::PhysicsMaterial *Material( const idMaterial *m );
	void					RemoveConstraintsOf( int body );

	JPH::TempAllocatorImpl *		tempAllocator = nullptr;
	JPH::JobSystemThreadPool *		jobs = nullptr;
	BroadPhaseLayers				bpLayers;
	ObjectVsBroadPhase				objVsBp;
	ObjectPairFilter				objPairs;
	// recreated by ResetWorld: a fresh system per map gives the same simulation for the same calls (Jolt is
	// only deterministic from an identical start, and a reused broad phase keeps the last map's tree)
	std::unique_ptr<JPH::PhysicsSystem> system;
	void					CreateSystem( const float gravity[3] );

	std::vector<BodySlot>			bodies;
	std::vector<int>				freeBodies;
	std::vector<ConstraintSlot>		constraints;
	std::vector<int>				freeConstraints;
	std::unordered_map<const idMaterial *, JPH::Ref<JPH::PhysicsMaterial>> materials;
	materialBackMap_t				materialBack;
	bool							optimizeBroadPhase = false;

	std::mutex						contactLock;
	std::vector<physContact_t>		contactQueue;
	int								droppedContacts = 0;
};

JoltPhysicsService::JoltPhysicsService() {
	JPH::RegisterDefaultAllocator();
	JPH::Trace = JoltTrace;
	JPH_IF_ENABLE_ASSERTS( JPH::AssertFailed = JoltAssert; )
	JPH::Factory::sInstance = new JPH::Factory();
	JPH::RegisterTypes();

	tempAllocator = new JPH::TempAllocatorImpl( 32 * 1024 * 1024 );
	int threads = Phys_NumThreads();
	jobs = new JPH::JobSystemThreadPool( JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, threads );
	float g[3] = { 0, 0, 0 };
	CreateSystem( g );
	Phys_Printf( "Jolt Physics %d.%d.%d: %d worker threads\n", JPH_VERSION_MAJOR, JPH_VERSION_MINOR, JPH_VERSION_PATCH, threads );
}

void JoltPhysicsService::CreateSystem( const float gravity[3] ) {
	system.reset( new JPH::PhysicsSystem() );
	system->Init( MAX_BODIES, 0, MAX_BODY_PAIRS, MAX_CONTACT_CONSTRAINTS, bpLayers, objVsBp, objPairs );
	JPH::PhysicsSettings settings;
	// Jolt's default 2 cm of allowed penetration is most of an inch: props would visibly sink into floors
	settings.mPenetrationSlop = 0.004f;
	system->SetPhysicsSettings( settings );
	system->SetContactListener( this );
	system->SetGravity( ToJoltVec( gravity ) );
}

JoltPhysicsService::~JoltPhysicsService() {
	float g[3] = { 0, 0, 0 };
	ResetWorld( g );
	system->SetContactListener( nullptr );
	system.reset();
	materials.clear();
	materialBack.clear();
	delete jobs;
	delete tempAllocator;
	JPH::UnregisterTypes();
	delete JPH::Factory::sInstance;
	JPH::Factory::sInstance = nullptr;
}

JoltPhysicsService::BodySlot *JoltPhysicsService::Slot( int handle ) {
	int index = ( handle & HANDLE_INDEX_MASK ) - 1;
	if ( handle <= 0 || index < 0 || index >= (int)bodies.size() ) {
		return nullptr;
	}
	BodySlot &s = bodies[index];
	return ( s.used && s.generation == ( handle >> HANDLE_INDEX_BITS ) ) ? &s : nullptr;
}

const JoltPhysicsService::BodySlot *JoltPhysicsService::Slot( int handle ) const {
	return const_cast<JoltPhysicsService *>( this )->Slot( handle );
}

const JPH::PhysicsMaterial *JoltPhysicsService::Material( const idMaterial *m ) {
	if ( m == nullptr ) {
		return nullptr;
	}
	JPH::Ref<JPH::PhysicsMaterial> &r = materials[m];
	if ( r == nullptr ) {
		r = new JPH::PhysicsMaterial();
		materialBack[r.GetPtr()] = m;
	}
	return r.GetPtr();
}

void JoltPhysicsService::ResetWorld( const float gravity[3] ) {
	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	for ( ConstraintSlot &c : constraints ) {
		if ( c.used ) {
			system->RemoveConstraint( c.constraint );
		}
	}
	// the slots stay with their generations, so a handle from the last map can't name a new body
	freeConstraints.clear();
	for ( size_t i = 0; i < constraints.size(); i++ ) {
		constraints[i].constraint = nullptr;
		constraints[i].used = false;
		freeConstraints.push_back( (int)( constraints.size() - 1 - i ) );
	}
	freeBodies.clear();
	for ( size_t i = 0; i < bodies.size(); i++ ) {
		BodySlot &s = bodies[i];
		if ( s.used ) {
			if ( s.enabled ) {
				bi.RemoveBody( s.id );
			}
			bi.DestroyBody( s.id );
		}
		s.used = false;
		s.id = JPH::BodyID();
	}
	for ( size_t i = bodies.size(); i > 0; i-- ) {
		freeBodies.push_back( (int)( i - 1 ) );
	}
	{
		std::lock_guard<std::mutex> lock( contactLock );
		contactQueue.clear();
	}
	CreateSystem( gravity );
	optimizeBroadPhase = false;
}

JPH::RefConst<JPH::Shape> JoltPhysicsService::BuildShape( const physBodyDesc_t &d ) {
	const JPH::PhysicsMaterial *mat0 = d.numMaterials > 0 && d.materials ? Material( d.materials[0] ) : nullptr;
	JPH::Vec3 half( fabsf( d.halfExtents[0] ), fabsf( d.halfExtents[1] ), fabsf( d.halfExtents[2] ) );
	half *= UNITS_TO_METERS;
	const float minSize = 0.002f;	// 2 mm: Jolt needs real volume
	JPH::Ref<JPH::ShapeSettings> settings;
	switch ( d.shape ) {
		case PHYS_SHAPE_BOX: {
			half = JPH::Vec3::sMax( half, JPH::Vec3::sReplicate( minSize ) );
			float radius = std::min( JPH::cDefaultConvexRadius, 0.5f * half.ReduceMin() );
			JPH::BoxShapeSettings *s = new JPH::BoxShapeSettings( half, radius, mat0 );
			if ( d.mass <= 0.0f && d.density > 0.0f ) s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			settings = s;
			break;
		}
		case PHYS_SHAPE_SPHERE: {
			JPH::SphereShapeSettings *s = new JPH::SphereShapeSettings( std::max( half.GetX(), minSize ), mat0 );
			if ( d.mass <= 0.0f && d.density > 0.0f ) s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			settings = s;
			break;
		}
		case PHYS_SHAPE_CAPSULE:
		case PHYS_SHAPE_CYLINDER: {
			float radius = std::max( half.GetX(), minSize ), halfHeight = std::max( half.GetZ(), minSize );
			JPH::ConvexShapeSettings *inner;
			if ( d.shape == PHYS_SHAPE_CAPSULE ) {
				inner = new JPH::CapsuleShapeSettings( halfHeight, radius, mat0 );
			} else {
				inner = new JPH::CylinderShapeSettings( halfHeight, radius, std::min( JPH::cDefaultConvexRadius, 0.5f * std::min( radius, halfHeight ) ), mat0 );
			}
			if ( d.mass <= 0.0f && d.density > 0.0f ) inner->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			// Jolt's capsules and cylinders run along y; the interface's run along local z
			settings = new JPH::RotatedTranslatedShapeSettings( JPH::Vec3::sZero(), JPH::Quat::sRotation( JPH::Vec3::sAxisX(), 0.5f * JPH::JPH_PI ), inner );
			break;
		}
		case PHYS_SHAPE_CONVEX: {
			if ( d.points == nullptr || d.numPoints < 4 ) {
				Phys_Printf( "physics: convex body needs at least 4 points\n" );
				return nullptr;
			}
			JPH::Array<JPH::Vec3> pts;
			pts.reserve( d.numPoints );
			for ( int i = 0; i < d.numPoints; i++ ) {
				pts.push_back( ToJoltVec( d.points + i * 3 ) );
			}
			JPH::ConvexHullShapeSettings *s = new JPH::ConvexHullShapeSettings( pts, JPH::cDefaultConvexRadius, mat0 );
			if ( d.mass <= 0.0f && d.density > 0.0f ) s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			settings = s;
			break;
		}
		case PHYS_SHAPE_MESH: {
			if ( d.motion == PHYS_MOTION_DYNAMIC ) {
				Phys_Printf( "physics: a triangle mesh can't be a dynamic body (use a convex shape)\n" );
				return nullptr;
			}
			if ( d.points == nullptr || d.indexes == nullptr || d.numPoints < 3 || d.numTriangles < 1 ) {
				Phys_Printf( "physics: mesh body without triangles\n" );
				return nullptr;
			}
			JPH::VertexList verts;
			verts.reserve( d.numPoints );
			for ( int i = 0; i < d.numPoints; i++ ) {
				verts.push_back( JPH::Float3( d.points[i * 3] * UNITS_TO_METERS, d.points[i * 3 + 1] * UNITS_TO_METERS, d.points[i * 3 + 2] * UNITS_TO_METERS ) );
			}
			JPH::IndexedTriangleList tris;
			tris.reserve( d.numTriangles );
			for ( int i = 0; i < d.numTriangles; i++ ) {
				const int *t = d.indexes + i * 3;
				if ( t[0] < 0 || t[1] < 0 || t[2] < 0 || t[0] >= d.numPoints || t[1] >= d.numPoints || t[2] >= d.numPoints ) {
					Phys_Printf( "physics: mesh index out of range\n" );
					return nullptr;
				}
				int m = d.triangleMaterials ? d.triangleMaterials[i] : 0;
				if ( m < 0 || m >= std::max( d.numMaterials, 1 ) ) {
					m = 0;
				}
				// Doom 3 fronts are clockwise, Jolt's counter clockwise
				tris.push_back( JPH::IndexedTriangle( t[0], t[2], t[1], m ) );
			}
			JPH::PhysicsMaterialList mats;
			for ( int i = 0; i < d.numMaterials && d.materials; i++ ) {
				mats.push_back( Material( d.materials[i] ) );
			}
			JPH::MeshShapeSettings *s = new JPH::MeshShapeSettings( std::move( verts ), std::move( tris ), std::move( mats ) );
			settings = s;
			break;
		}
		default:
			Phys_Printf( "physics: unknown shape %d\n", d.shape );
			return nullptr;
	}
	JPH::ShapeSettings::ShapeResult result = settings->Create();
	if ( result.HasError() ) {
		Phys_Printf( "physics: shape not created: %s\n", result.GetError().c_str() );
		return nullptr;
	}
	return result.Get();
}

int JoltPhysicsService::CreateBody( const physBodyDesc_t &d ) {
	if ( d.layer < 0 || d.layer >= PHYS_NUM_LAYERS || d.motion < PHYS_MOTION_STATIC || d.motion > PHYS_MOTION_DYNAMIC ) {
		Phys_Printf( "physics: body with bad layer %d or motion %d\n", d.layer, d.motion );
		return 0;
	}
	if ( !Finite3( d.origin ) || !Finite3( d.axis ) || !Finite3( d.axis + 3 ) || !Finite3( d.axis + 6 ) ) {
		Phys_Printf( "physics: body with a non finite transform\n" );
		return 0;
	}
	JPH::RefConst<JPH::Shape> shape = BuildShape( d );
	if ( shape == nullptr ) {
		return 0;
	}
	static const JPH::EMotionType motions[3] = { JPH::EMotionType::Static, JPH::EMotionType::Kinematic, JPH::EMotionType::Dynamic };
	JPH::BodyCreationSettings bcs( shape, ToJoltPos( d.origin ), ToJoltRot( d.axis ), motions[d.motion], (JPH::ObjectLayer)d.layer );
	bcs.mFriction = d.friction;
	bcs.mRestitution = d.restitution;
	bcs.mLinearDamping = d.linearDamping;
	bcs.mAngularDamping = d.angularDamping;
	bcs.mGravityFactor = d.gravityFactor;
	bcs.mMotionQuality = d.continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
	// static and kinematic world pieces may become movable later (func_static turned into a mover)
	bcs.mAllowDynamicOrKinematic = d.motion != PHYS_MOTION_DYNAMIC;
	if ( d.motion == PHYS_MOTION_DYNAMIC ) {
		if ( d.mass > 0.0f ) {
			bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
			bcs.mMassPropertiesOverride.mMass = d.mass;
		}
		if ( Finite3( d.linearVelocity ) ) bcs.mLinearVelocity = ToJoltVec( d.linearVelocity );
		if ( Finite3( d.angularVelocity ) ) bcs.mAngularVelocity = JPH::Vec3( d.angularVelocity[0], d.angularVelocity[1], d.angularVelocity[2] );
	}

	int index;
	if ( !freeBodies.empty() ) {
		index = freeBodies.back();
		freeBodies.pop_back();
	} else {
		if ( (int)bodies.size() >= HANDLE_INDEX_MASK ) {
			Phys_Printf( "physics: out of body handles\n" );
			return 0;
		}
		index = (int)bodies.size();
		bodies.emplace_back();
	}
	BodySlot &s = bodies[index];
	s.generation = ( s.generation + 1 ) & 0x3ff;
	int handle = ( s.generation << HANDLE_INDEX_BITS ) | ( index + 1 );
	bcs.mUserData = (JPH::uint64)handle;

	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	bool awake = d.motion != PHYS_MOTION_STATIC && d.startAwake;
	JPH::BodyID id = bi.CreateAndAddBody( bcs, awake ? JPH::EActivation::Activate : JPH::EActivation::DontActivate );
	if ( id.IsInvalid() ) {
		Phys_Printf( "physics: out of bodies (%d)\n", MAX_BODIES );
		freeBodies.push_back( index );
		return 0;
	}
	s.id = id;
	s.used = true;
	s.enabled = true;
	s.reports = false;
	s.userData = d.userData;
	if ( d.motion == PHYS_MOTION_STATIC ) {
		optimizeBroadPhase = true;
	}
	return handle;
}

void JoltPhysicsService::RemoveConstraintsOf( int body ) {
	for ( size_t i = 0; i < constraints.size(); i++ ) {
		ConstraintSlot &c = constraints[i];
		if ( c.used && ( c.bodyA == body || c.bodyB == body ) ) {
			system->RemoveConstraint( c.constraint );
			c.constraint = nullptr;
			c.used = false;
			freeConstraints.push_back( (int)i );
		}
	}
}

void JoltPhysicsService::DestroyBody( int body ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr ) {
		return;
	}
	RemoveConstraintsOf( body );
	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	if ( s->enabled ) {
		bi.RemoveBody( s->id );
	}
	bi.DestroyBody( s->id );
	s->used = false;
	s->id = JPH::BodyID();
	freeBodies.push_back( ( body & HANDLE_INDEX_MASK ) - 1 );
}

void JoltPhysicsService::SetBodyEnabled( int body, bool enabled ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr || s->enabled == enabled ) {
		return;
	}
	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	// constraints must not act on a body that left the world
	for ( ConstraintSlot &c : constraints ) {
		if ( c.used && ( c.bodyA == body || c.bodyB == body ) ) {
			const BodySlot *a = Slot( c.bodyA ), *b = Slot( c.bodyB );
			bool on = enabled && ( a == nullptr || a == s || a->enabled ) && ( b == nullptr || b == s || b->enabled );
			c.constraint->SetEnabled( on );
		}
	}
	if ( enabled ) {
		bi.AddBody( s->id, JPH::EActivation::Activate );
	} else {
		bi.RemoveBody( s->id );
	}
	s->enabled = enabled;
}

bool JoltPhysicsService::GetBodyState( int body, physBodyState_t &st ) const {
	const BodySlot *s = Slot( body );
	if ( s == nullptr ) {
		return false;
	}
	const JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	JPH::RVec3 pos;
	JPH::Quat rot;
	bi.GetPositionAndRotation( s->id, pos, rot );
	FromJoltPos( pos, st.origin );
	FromJoltRot( rot, st.axis );
	FromJolt( bi.GetLinearVelocity( s->id ), st.linearVelocity );
	JPH::Vec3 w = bi.GetAngularVelocity( s->id );
	st.angularVelocity[0] = w.GetX(); st.angularVelocity[1] = w.GetY(); st.angularVelocity[2] = w.GetZ();
	st.awake = s->enabled && bi.IsActive( s->id );
	return true;
}

void JoltPhysicsService::SetBodyTransform( int body, const float origin[3], const float axis[9], bool wake ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr || !Finite3( origin ) ) {
		return;
	}
	system->GetBodyInterfaceNoLock().SetPositionAndRotation( s->id, ToJoltPos( origin ), ToJoltRot( axis ), wake && s->enabled ? JPH::EActivation::Activate : JPH::EActivation::DontActivate );
	if ( system->GetBodyInterfaceNoLock().GetMotionType( s->id ) == JPH::EMotionType::Static ) {
		optimizeBroadPhase = true;
	}
}

void JoltPhysicsService::MoveKinematic( int body, const float origin[3], const float axis[9], float seconds ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr || !s->enabled || !Finite3( origin ) || seconds <= 0.0f ) {
		return;
	}
	system->GetBodyInterfaceNoLock().MoveKinematic( s->id, ToJoltPos( origin ), ToJoltRot( axis ), seconds );
}

void JoltPhysicsService::SetBodyVelocity( int body, const float linear[3], const float angular[3] ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr || !Finite3( linear ) || !Finite3( angular ) ) {
		return;
	}
	system->GetBodyInterfaceNoLock().SetLinearAndAngularVelocity( s->id, ToJoltVec( linear ), JPH::Vec3( angular[0], angular[1], angular[2] ) );
	if ( s->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( s->id );
	}
}

void JoltPhysicsService::AddImpulse( int body, const float point[3], const float impulse[3] ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr || !s->enabled || !Finite3( point ) || !Finite3( impulse ) ) {
		return;
	}
	// impulse = mass * velocity: velocity in units per second
	system->GetBodyInterfaceNoLock().AddImpulse( s->id, ToJoltVec( impulse ), ToJoltPos( point ) );
}

void JoltPhysicsService::AddAngularImpulse( int body, const float impulse[3] ) {
	BodySlot *s = Slot( body );
	if ( s == nullptr || !s->enabled || !Finite3( impulse ) ) {
		return;
	}
	// angular impulse = mass * length * velocity: two lengths to scale
	system->GetBodyInterfaceNoLock().AddAngularImpulse( s->id, ToJoltVec( impulse ) * UNITS_TO_METERS );
}

void JoltPhysicsService::WakeBody( int body ) {
	BodySlot *s = Slot( body );
	if ( s != nullptr && s->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( s->id );
	}
}

void JoltPhysicsService::SleepBody( int body ) {
	BodySlot *s = Slot( body );
	if ( s != nullptr && s->enabled ) {
		system->GetBodyInterfaceNoLock().DeactivateBody( s->id );
	}
}

void JoltPhysicsService::SetBodyGravityFactor( int body, float factor ) {
	BodySlot *s = Slot( body );
	if ( s != nullptr ) {
		system->GetBodyInterfaceNoLock().SetGravityFactor( s->id, factor );
	}
}

void JoltPhysicsService::SetBodyReportsContacts( int body, bool report ) {
	BodySlot *s = Slot( body );
	if ( s != nullptr ) {
		s->reports = report;
	}
}

int JoltPhysicsService::CreateConstraint( const physConstraintDesc_t &d ) {
	BodySlot *a = Slot( d.bodyA ), *b = Slot( d.bodyB );
	if ( b == nullptr || ( d.bodyA != 0 && a == nullptr ) || a == b ) {
		Phys_Printf( "physics: constraint needs a valid second body and a different first body or the world\n" );
		return 0;
	}
	const JPH::BodyLockInterfaceNoLock &locks = system->GetBodyLockInterfaceNoLock();
	JPH::Body *bodyA = a ? locks.TryGetBody( a->id ) : &JPH::Body::sFixedToWorld;
	JPH::Body *bodyB = locks.TryGetBody( b->id );
	if ( bodyA == nullptr || bodyB == nullptr ) {
		return 0;
	}
	JPH::RVec3 anchor = ToJoltPos( d.anchor );
	JPH::Vec3 axis( d.axis[0], d.axis[1], d.axis[2] ), normal( d.normal[0], d.normal[1], d.normal[2] );
	if ( axis.LengthSq() < 1e-6f ) axis = JPH::Vec3::sAxisZ();
	axis = axis.Normalized();
	normal = normal - axis * normal.Dot( axis );
	if ( normal.LengthSq() < 1e-6f ) normal = axis.GetNormalizedPerpendicular();
	normal = normal.Normalized();
	bool limited = d.limits[0] != 0.0f || d.limits[1] != 0.0f;

	JPH::Ref<JPH::TwoBodyConstraintSettings> settings;
	switch ( d.type ) {
		case PHYS_CONSTRAINT_FIXED: {
			JPH::FixedConstraintSettings *s = new JPH::FixedConstraintSettings();
			s->mAutoDetectPoint = true;
			settings = s;
			break;
		}
		case PHYS_CONSTRAINT_POINT: {
			JPH::PointConstraintSettings *s = new JPH::PointConstraintSettings();
			s->mPoint1 = s->mPoint2 = anchor;
			settings = s;
			break;
		}
		case PHYS_CONSTRAINT_HINGE: {
			JPH::HingeConstraintSettings *s = new JPH::HingeConstraintSettings();
			s->mPoint1 = s->mPoint2 = anchor;
			s->mHingeAxis1 = s->mHingeAxis2 = axis;
			s->mNormalAxis1 = s->mNormalAxis2 = normal;
			if ( limited ) { s->mLimitsMin = d.limits[0]; s->mLimitsMax = d.limits[1]; }
			s->mMaxFrictionTorque = d.friction;
			settings = s;
			break;
		}
		case PHYS_CONSTRAINT_SLIDER: {
			JPH::SliderConstraintSettings *s = new JPH::SliderConstraintSettings();
			s->mAutoDetectPoint = false;
			s->mPoint1 = s->mPoint2 = anchor;
			s->SetSliderAxis( axis );
			if ( limited ) { s->mLimitsMin = d.limits[0] * UNITS_TO_METERS; s->mLimitsMax = d.limits[1] * UNITS_TO_METERS; }
			s->mMaxFrictionForce = d.friction;
			settings = s;
			break;
		}
		case PHYS_CONSTRAINT_CONE: {
			JPH::ConeConstraintSettings *s = new JPH::ConeConstraintSettings();
			s->mPoint1 = s->mPoint2 = anchor;
			s->mTwistAxis1 = s->mTwistAxis2 = axis;
			s->mHalfConeAngle = d.limits[1] > 0.0f ? d.limits[1] : JPH::JPH_PI;
			settings = s;
			break;
		}
		case PHYS_CONSTRAINT_SWINGTWIST: {
			JPH::SwingTwistConstraintSettings *s = new JPH::SwingTwistConstraintSettings();
			s->mPosition1 = s->mPosition2 = anchor;
			s->mTwistAxis1 = s->mTwistAxis2 = axis;
			s->mPlaneAxis1 = s->mPlaneAxis2 = normal;
			s->mTwistMinAngle = d.limits[0];
			s->mTwistMaxAngle = d.limits[1];
			s->mNormalHalfConeAngle = d.limits[2];
			s->mPlaneHalfConeAngle = d.limits[3];
			s->mMaxFrictionTorque = d.friction;
			settings = s;
			break;
		}
		default:
			Phys_Printf( "physics: unknown constraint type %d\n", d.type );
			return 0;
	}
	JPH::Ref<JPH::Constraint> c = settings->Create( *bodyA, *bodyB );
	if ( c == nullptr ) {
		return 0;
	}
	system->AddConstraint( c );
	if ( ( a && !a->enabled ) || !b->enabled ) {
		c->SetEnabled( false );
	}
	int index;
	if ( !freeConstraints.empty() ) {
		index = freeConstraints.back();
		freeConstraints.pop_back();
	} else {
		index = (int)constraints.size();
		constraints.emplace_back();
	}
	ConstraintSlot &cs = constraints[index];
	cs.generation = ( cs.generation + 1 ) & 0x3ff;
	cs.constraint = c;
	cs.bodyA = d.bodyA;
	cs.bodyB = d.bodyB;
	cs.used = true;
	if ( a ) system->GetBodyInterfaceNoLock().ActivateBody( a->id );
	system->GetBodyInterfaceNoLock().ActivateBody( b->id );
	return ( cs.generation << HANDLE_INDEX_BITS ) | ( index + 1 );
}

void JoltPhysicsService::DestroyConstraint( int handle ) {
	int index = ( handle & HANDLE_INDEX_MASK ) - 1;
	if ( handle <= 0 || index < 0 || index >= (int)constraints.size() ) {
		return;
	}
	ConstraintSlot &c = constraints[index];
	if ( !c.used || c.generation != ( handle >> HANDLE_INDEX_BITS ) ) {
		return;
	}
	system->RemoveConstraint( c.constraint );
	c.constraint = nullptr;
	c.used = false;
	freeConstraints.push_back( index );
}

void JoltPhysicsService::Step( float seconds, int subSteps ) {
	if ( !( seconds > 0.0f ) ) {
		return;
	}
	// a hitch must not explode the simulation: at most a tenth of a second per call
	seconds = std::min( seconds, 0.1f );
	subSteps = std::max( 1, std::min( subSteps, 8 ) );
	if ( optimizeBroadPhase ) {
		system->OptimizeBroadPhase();
		optimizeBroadPhase = false;
	}
	JPH::EPhysicsUpdateError err = system->Update( seconds, subSteps, tempAllocator, jobs );
	if ( err != JPH::EPhysicsUpdateError::None ) {
		Phys_Printf( "physics: step overflowed (error bits %u): raise the body pair or contact limits\n", (unsigned)err );
	}
}

void JoltPhysicsService::OnContactAdded( const JPH::Body &b1, const JPH::Body &b2, const JPH::ContactManifold &m, JPH::ContactSettings & ) {
	int h1 = HandleOfBody( b1 ), h2 = HandleOfBody( b2 );
	const BodySlot *s1 = Slot( h1 ), *s2 = Slot( h2 );
	bool r1 = s1 && s1->reports, r2 = s2 && s2->reports;
	if ( ( !r1 && !r2 ) || m.mRelativeContactPointsOn1.empty() ) {
		return;
	}
	JPH::RVec3 p = m.GetWorldSpaceContactPointOn1( 0 );
	JPH::Vec3 n = m.mWorldSpaceNormal;	// from body 1 to body 2
	float speed = ( b1.GetPointVelocity( p ) - b2.GetPointVelocity( p ) ).Dot( n ) * METERS_TO_UNITS;
	physContact_t c[2];
	int count = 0;
	if ( r1 ) {
		physContact_t &e = c[count++];
		e.body = h1; e.otherBody = h2;
		e.userData = s1->userData; e.otherUserData = s2 ? s2->userData : 0;
		FromJoltPos( p, e.point );
		e.normal[0] = -n.GetX(); e.normal[1] = -n.GetY(); e.normal[2] = -n.GetZ();
		e.speed = std::max( speed, 0.0f );
		e.otherMaterial = MaterialOf( b2.GetShape()->GetMaterial( m.mSubShapeID2 ) );
	}
	if ( r2 ) {
		physContact_t &e = c[count++];
		e.body = h2; e.otherBody = h1;
		e.userData = s2->userData; e.otherUserData = s1 ? s1->userData : 0;
		FromJoltPos( p, e.point );
		e.normal[0] = n.GetX(); e.normal[1] = n.GetY(); e.normal[2] = n.GetZ();
		e.speed = std::max( speed, 0.0f );
		e.otherMaterial = MaterialOf( b1.GetShape()->GetMaterial( m.mSubShapeID1 ) );
	}
	std::lock_guard<std::mutex> lock( contactLock );
	for ( int i = 0; i < count; i++ ) {
		if ( (int)contactQueue.size() < MAX_QUEUED_CONTACTS ) {
			contactQueue.push_back( c[i] );
		} else {
			droppedContacts++;
		}
	}
}

int JoltPhysicsService::GetContacts( physContact_t *out, int maxContacts ) {
	std::lock_guard<std::mutex> lock( contactLock );
	int n = std::min( (int)contactQueue.size(), std::max( maxContacts, 0 ) );
	for ( int i = 0; i < n; i++ ) {
		out[i] = contactQueue[i];
	}
	contactQueue.clear();
	if ( droppedContacts > 0 ) {
		Phys_Printf( "physics: %d contacts dropped (more than %d in one step)\n", droppedContacts, MAX_QUEUED_CONTACTS );
		droppedContacts = 0;
	}
	return n;
}

bool JoltPhysicsService::CastRay( const float start[3], const float end[3], int layerMask, int ignoreBody, physRayResult_t &result ) const {
	result.body = 0;
	result.fraction = 1.0f;
	result.userData = 0;
	result.material = nullptr;
	if ( !Finite3( start ) || !Finite3( end ) ) {
		return false;
	}
	result.point[0] = end[0]; result.point[1] = end[1]; result.point[2] = end[2];
	result.normal[0] = result.normal[1] = result.normal[2] = 0.0f;
	JPH::RRayCast ray( ToJoltPos( start ), ToJoltVec( end ) - ToJoltVec( start ) );
	const BodySlot *ignore = Slot( ignoreBody );
	JPH::IgnoreSingleBodyFilter bodyFilter( ignore ? ignore->id : JPH::BodyID() );
	LayerMaskFilter layers( layerMask );
	// the short CastRay hits the back of mesh triangles; Doom 3 world surfaces are one sided
	JPH::RayCastSettings settings;
	settings.SetBackFaceMode( JPH::EBackFaceMode::IgnoreBackFaces );
	settings.mTreatConvexAsSolid = true;
	JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
	system->GetNarrowPhaseQuery().CastRay( ray, settings, collector, JPH::BroadPhaseLayerFilter(), layers, bodyFilter );
	if ( !collector.HadHit() ) {
		return false;
	}
	const JPH::RayCastResult &hit = collector.mHit;
	JPH::BodyLockRead lock( system->GetBodyLockInterface(), hit.mBodyID );
	if ( !lock.Succeeded() ) {
		return false;
	}
	const JPH::Body &body = lock.GetBody();
	JPH::RVec3 p = ray.GetPointOnRay( hit.mFraction );
	JPH::Vec3 n = body.GetWorldSpaceSurfaceNormal( hit.mSubShapeID2, p );
	result.body = HandleOfBody( body );
	const BodySlot *s = Slot( result.body );
	result.userData = s ? s->userData : 0;
	result.fraction = hit.mFraction;
	FromJoltPos( p, result.point );
	result.normal[0] = n.GetX(); result.normal[1] = n.GetY(); result.normal[2] = n.GetZ();
	result.material = MaterialOf( body.GetShape()->GetMaterial( hit.mSubShapeID2 ) );
	return true;
}

JoltPhysicsService *s_service = nullptr;

} // anonymous namespace

// created on first use, so engines that never load a map with physics pay nothing
idPhysicsService *Physics_GetService( void ) {
	if ( s_service == nullptr ) {
		s_service = new JoltPhysicsService();
	}
	return s_service;
}

void Physics_ShutdownService( void ) {
	delete s_service;
	s_service = nullptr;
}

// End of Code Modification - Jolt Physics

/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// the engine side of idPhysicsService (framework/PhysicsService.h) on top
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
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>

#include <algorithm>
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
/*
====================
Phys_Printf
====================
*/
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

/*
====================
LayersCollide

	Which object layers touch: static world vs everything that moves except proxies (they are moved by the
	game, which already keeps them out of the world); debris doesn't hit debris (cheap gibs and shells)
====================
*/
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

/*
===============================================================================

	idJoltObjectPairFilter

	Which two bodies can hit each other, see LayersCollide.

===============================================================================
*/

class idJoltObjectPairFilter : public JPH::ObjectLayerPairFilter {
public:
	bool ShouldCollide( JPH::ObjectLayer a, JPH::ObjectLayer b ) const override { return LayersCollide( a, b ); }
};

/*
===============================================================================

	idJoltBroadPhaseLayers

	Sorts the layers of the game into the two trees Jolt searches: what never moves and what
	does.

===============================================================================
*/

class idJoltBroadPhaseLayers : public JPH::BroadPhaseLayerInterface {
public:
	unsigned				GetNumBroadPhaseLayers() const override { return BroadPhase::NUM; }
	JPH::BroadPhaseLayer	GetBroadPhaseLayer( JPH::ObjectLayer layer ) const override {
		return layer == PHYS_LAYER_STATIC ? BroadPhase::NON_MOVING : BroadPhase::MOVING;
	}
#if defined( JPH_EXTERNAL_PROFILE ) || defined( JPH_PROFILE_ENABLED )
	const char *GetBroadPhaseLayerName( JPH::BroadPhaseLayer layer ) const override { return layer == BroadPhase::NON_MOVING ? "static" : "moving"; }
#endif
};

/*
===============================================================================

	idJoltObjectVsBroadPhase

	Whether a body has to look through one of those trees at all.

===============================================================================
*/

class idJoltObjectVsBroadPhase : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
	bool ShouldCollide( JPH::ObjectLayer layer, JPH::BroadPhaseLayer bp ) const override {
		if ( bp == BroadPhase::NON_MOVING ) {
			return LayersCollide( layer, PHYS_LAYER_STATIC );
		}
		return true;
	}
};

/*
===============================================================================

	idJoltLayerMaskFilter

	Limits a query to the layers whose bits are set in the mask.

===============================================================================
*/

class idJoltLayerMaskFilter : public JPH::ObjectLayerFilter {
public:
	int			mask;

	explicit	idJoltLayerMaskFilter( int mask ) : mask( mask ) {}
	bool		ShouldCollide( JPH::ObjectLayer layer ) const override { return layer < 31 && ( mask & ( 1 << layer ) ) != 0; }
};

// one plain Jolt material per game material; the service maps it back. Not a subclass: Jolt is built
// without RTTI (its default), and a subclass compiled with RTTI in the engine would need Jolt's type info.
typedef std::unordered_map<const JPH::PhysicsMaterial *, const idMaterial *> materialBackMap_t;

// ---- conversions ----
static JPH::Vec3 ToJoltVec( const float v[3] ) { return JPH::Vec3( v[0], v[1], v[2] ) * UNITS_TO_METERS; }
static JPH::RVec3 ToJoltPos( const float v[3] ) { return JPH::RVec3( v[0], v[1], v[2] ) * UNITS_TO_METERS; }
static void FromJolt( JPH::Vec3Arg v, float out[3] ) { out[0] = v.GetX() * METERS_TO_UNITS; out[1] = v.GetY() * METERS_TO_UNITS; out[2] = v.GetZ() * METERS_TO_UNITS; }
static void FromJoltPos( JPH::RVec3Arg v, float out[3] ) { out[0] = (float)v.GetX() * METERS_TO_UNITS; out[1] = (float)v.GetY() * METERS_TO_UNITS; out[2] = (float)v.GetZ() * METERS_TO_UNITS; }

/*
====================
ToJoltRot

	Doom's axis rows are the body's local axes in world space: the columns of the rotation matrix
====================
*/
static JPH::Quat ToJoltRot( const float a[9] ) {
	const JPH::Mat44 m( JPH::Vec4( a[0], a[1], a[2], 0 ), JPH::Vec4( a[3], a[4], a[5], 0 ), JPH::Vec4( a[6], a[7], a[8], 0 ), JPH::Vec4( 0, 0, 0, 1 ) );
	const JPH::Quat q = m.GetQuaternion();
	return q.LengthSq() > 1e-12f ? q.Normalized() : JPH::Quat::sIdentity();
}

/*
====================
FromJoltRot
====================
*/
static void FromJoltRot( JPH::QuatArg q, float a[9] ) {
	const JPH::Mat44 m = JPH::Mat44::sRotation( q );
	for ( int i = 0; i < 3; i++ ) {
		const JPH::Vec3 c = m.GetColumn3( i );
		a[i * 3 + 0] = c.GetX(); a[i * 3 + 1] = c.GetY(); a[i * 3 + 2] = c.GetZ();
	}
}

static bool Finite3( const float v[3] ) { return std::isfinite( v[0] ) && std::isfinite( v[1] ) && std::isfinite( v[2] ); }

/*
====================
JoltTrace
====================
*/
static void JoltTrace( const char *fmt, ... ) {
	char buf[1024];
	va_list ap; va_start( ap, fmt ); Phys_VFormat( buf, sizeof( buf ), fmt, ap ); va_end( ap );
	Phys_Printf( "Jolt: %s\n", buf );
}

#ifdef JPH_ENABLE_ASSERTS
/*
====================
JoltAssert
====================
*/
static bool JoltAssert( const char *expr, const char *msg, const char *file, JPH::uint line ) {
	Phys_Printf( "Jolt assert: %s %s (%s:%u)\n", expr, msg ? msg : "", file, line );
	return false;
}
#endif

/*
===============================================================================

	idPhysicsServiceJolt

	SimShapeFilter rather than Jolt's GroupFilter: that one has its code in the library, which is built without
	RTTI, so a class derived from it here would not link.

===============================================================================
*/

class idPhysicsServiceJolt : public idPhysicsService, public JPH::ContactListener, public JPH::SimShapeFilter {
public:
								idPhysicsServiceJolt();
								~idPhysicsServiceJolt() override;

	int							GetVersion( void ) const override { return PHYSICS_SERVICE_VERSION; }
	void						ResetWorld( const float gravity[3] ) override;
	int							CreateBody( const physBodyDesc_t &desc ) override;
	void						DestroyBody( int body ) override;
	void						SetBodyEnabled( int body, bool enabled ) override;
	bool						GetBodyState( int body, physBodyState_t &state ) const override;
	void						SetBodyTransform( int body, const float origin[3], const float axis[9], bool wake ) override;
	void						MoveKinematic( int body, const float origin[3], const float axis[9], float seconds ) override;
	void						SetBodyVelocity( int body, const float linear[3], const float angular[3] ) override;
	void						AddImpulse( int body, const float point[3], const float impulse[3] ) override;
	void						AddAngularImpulse( int body, const float impulse[3] ) override;
	void						WakeBody( int body ) override;
	void						SleepBody( int body ) override;
	void						SetBodyGravityFactor( int body, float factor ) override;
	void						SetBodyReportsContacts( int body, bool report ) override;
	int							CreateConstraint( const physConstraintDesc_t &desc ) override;
	void						DestroyConstraint( int constraint ) override;
	void						Step( float seconds, int subSteps ) override;
	int							GetContacts( physContact_t *contacts, int maxContacts ) override;
	bool						CastRay( const float start[3], const float end[3], int layerMask, int ignoreBody, physRayResult_t &result ) const override;
	int							GetNumBodies( void ) const override { return (int)system->GetNumBodies(); }
	int							GetNumActiveBodies( void ) const override { return (int)system->GetNumActiveBodies( JPH::EBodyType::RigidBody ); }
	void						SetBodyFilter( int body, int group, int contents, int clipMask, bool selfCollision ) override;
	void						SetBodyMass( int body, float mass, const float inertia[9] ) override;
	void						SetBodyFriction( int body, float friction ) override;
	void						SetBodyGravity( int body, const float *gravity ) override;
	void						SetWorldGravity( const float gravity[3] ) override { system->SetGravity( ToJoltVec( gravity ) ); }
	int							CreateJoint( const physJointDesc_t &desc ) override;
	void						SetJointFriction( int joint, float friction ) override;
	bool						IsJointBroken( int joint ) const override;
	int							CreateVehicle( const physVehicleDesc_t &desc ) override;
	void						DestroyVehicle( int vehicle ) override;
	void						SetVehicleInput( int vehicle, float drive, float steer, float brake, float handBrake ) override;
	bool						GetWheelState( int vehicle, int wheel, physWheelState_t &state ) const override;

	// JPH::SimShapeFilter, called from the worker threads during Step
	bool						ShouldCollide( const JPH::Body &b1, const JPH::Shape *, const JPH::SubShapeID &, const JPH::Body &b2, const JPH::Shape *, const JPH::SubShapeID & ) const override;

	// JPH::ContactListener, called from the worker threads during Step
	void						OnContactAdded( const JPH::Body &b1, const JPH::Body &b2, const JPH::ContactManifold &manifold, JPH::ContactSettings &settings ) override;

private:
	struct bodySlot_t {
		JPH::BodyID			id;
		int					generation = 0;
		int					userData = 0;
		bool				used = false;
		bool				enabled = true;
		bool				reports = false;
		bool				filtered = false;		// SetBodyFilter
		bool				selfCollision = false;
		int					group = 0, contents = 0, clipMask = 0;
		bool				ownGravity = false;		// SetBodyGravity
		float				gravityFactor = 1.0f;	// with the world's gravity
		JPH::Vec3			gravity = JPH::Vec3::sZero();
	};
	struct constraintSlot_t {
		JPH::Ref<JPH::Constraint>	constraint;
		int							generation = 0;
		int							bodyA = 0, bodyB = 0;
		bool						used = false;
		bool						joint = false;		// made by CreateJoint
		bool						separates = false;	// its two bodies don't collide
		bool						broken = false;
		float						friction = 0.0f;	// torque per force, meters
		float						breakForce = 0.0f;	// newtons
	};
	// Jolt casts the wheels apart from the collision of the hull, so they need the filter of the bodies, too
	class wheelFilter_t : public JPH::BodyFilter {
	public:
									wheelFilter_t( const idPhysicsServiceJolt &s, int hullBody, int mask ) : service( s ), hull( hullBody ), wheelMask( mask ) {}
		bool						ShouldCollideLocked( const JPH::Body &ground ) const override { return service.WheelRollsOn( ground, hull, wheelMask ); }
	private:
		const idPhysicsServiceJolt &	service;
		int							hull;
		int							wheelMask;
	};
	struct vehicleSlot_t {
		JPH::Ref<JPH::VehicleConstraint>	constraint;
		std::unique_ptr<wheelFilter_t>		filter;
		int									generation = 0;
		int									body = 0;
		bool								used = false;
	};

	JPH::TempAllocatorImpl *	tempAllocator = nullptr;
	JPH::JobSystemThreadPool *	jobs = nullptr;
	idJoltBroadPhaseLayers		bpLayers;
	idJoltObjectVsBroadPhase	objVsBp;
	idJoltObjectPairFilter		objPairs;
	// recreated by ResetWorld: a fresh system per map gives the same simulation for the same calls (Jolt is
	// only deterministic from an identical start, and a reused broad phase keeps the last map's tree)
	std::unique_ptr<JPH::PhysicsSystem>	system;

	std::vector<bodySlot_t>		bodies;
	std::vector<int>			freeBodies;
	std::vector<constraintSlot_t>	constraints;
	std::vector<int>			freeConstraints;
	std::vector<vehicleSlot_t>	vehicles;
	std::unordered_map<JPH::uint64, int>	separated;	// PairKey -> number of joints
	std::vector<int>			gravityBodies;		// handles of the bodies with their own gravity
	std::unordered_map<const idMaterial *, JPH::Ref<JPH::PhysicsMaterial>>	materials;
	materialBackMap_t			materialBack;
	std::vector<const idMaterial *>	meshMaterials;	// MeshShape::GetTriangleUserData - 1 -> material
	bool						optimizeBroadPhase = false;

	std::mutex					contactLock;
	std::vector<physContact_t>	contactQueue;
	int							droppedContacts = 0;

	int							SlotIndex( int handle ) const;
	bodySlot_t *				Slot( int handle );
	const bodySlot_t *			Slot( int handle ) const;
	int							HandleOfBody( const JPH::Body &b ) const { return (int)b.GetUserData(); }
	JPH::RefConst<JPH::Shape>	BuildShape( const physBodyDesc_t &desc );
	// only read during Step (contact callbacks) and between steps, only written between steps
	const idMaterial *			MaterialOf( const JPH::PhysicsMaterial *m ) const {
		auto it = m ? materialBack.find( m ) : materialBack.end();
		return it != materialBack.end() ? it->second : nullptr;
	}
	// of the surface that was touched
	const idMaterial *			MaterialAt( const JPH::Shape *shape, const JPH::SubShapeID &id ) const;
	const JPH::PhysicsMaterial *	Material( const idMaterial *m );
	void						RemoveConstraintsOf( int body );
	void						FreeConstraint( int index );
	int							StoreConstraint( JPH::Constraint *c, int bodyA, int bodyB );
	const constraintSlot_t *	FindConstraint( int handle ) const;
	bool						BodiesCollide( int h1, int h2 ) const;
	bool						WheelRollsOn( const JPH::Body &ground, int hull, int wheelMask ) const;
	const vehicleSlot_t *		FindVehicle( int handle ) const;
	void						FreeVehicle( int index );
	// bodies that are joined and don't collide, by their two slot indexes
	static JPH::uint64			PairKey( int bodyA, int bodyB ) {
		JPH::uint64 a = (JPH::uint64)( bodyA & HANDLE_INDEX_MASK ), b = (JPH::uint64)( bodyB & HANDLE_INDEX_MASK );
		return a < b ? ( a << 32 ) | b : ( b << 32 ) | a;
	}
	void						Separate( int index, bool on );
	void						ApplyBodyGravity( float seconds );
	void						UpdateJointLoads( float seconds );
	void						CreateSystem( const float gravity[3] );
};

/*
====================
idPhysicsServiceJolt::idPhysicsServiceJolt
====================
*/
idPhysicsServiceJolt::idPhysicsServiceJolt() {
	JPH::RegisterDefaultAllocator();
	JPH::Trace = JoltTrace;
	JPH_IF_ENABLE_ASSERTS( JPH::AssertFailed = JoltAssert; )
	JPH::Factory::sInstance = new JPH::Factory();
	JPH::RegisterTypes();

	tempAllocator = new JPH::TempAllocatorImpl( 32 * 1024 * 1024 );
	const int threads = Phys_NumThreads();
	jobs = new JPH::JobSystemThreadPool( JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, threads );
	float g[3] = { 0, 0, 0 };
	CreateSystem( g );
	Phys_Printf( "Jolt Physics %d.%d.%d: %d worker threads\n", JPH_VERSION_MAJOR, JPH_VERSION_MINOR, JPH_VERSION_PATCH, threads );
}

/*
====================
idPhysicsServiceJolt::CreateSystem
====================
*/
void idPhysicsServiceJolt::CreateSystem( const float gravity[3] ) {
	system.reset( new JPH::PhysicsSystem() );
	system->Init( MAX_BODIES, 0, MAX_BODY_PAIRS, MAX_CONTACT_CONSTRAINTS, bpLayers, objVsBp, objPairs );
	JPH::PhysicsSettings settings;
	// Jolt's default 2 cm of allowed penetration is most of an inch: props would visibly sink into floors
	settings.mPenetrationSlop = 0.004f;
	system->SetPhysicsSettings( settings );
	system->SetContactListener( this );
	system->SetSimShapeFilter( this );
	system->SetGravity( ToJoltVec( gravity ) );
}

/*
====================
idPhysicsServiceJolt::~idPhysicsServiceJolt
====================
*/
idPhysicsServiceJolt::~idPhysicsServiceJolt() {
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

/*
====================
idPhysicsServiceJolt::SlotIndex

	-1 = the handle is not, or no longer, that of a body
====================
*/
int idPhysicsServiceJolt::SlotIndex( int handle ) const {
	const int index = ( handle & HANDLE_INDEX_MASK ) - 1;
	if ( handle <= 0 || index < 0 || index >= (int)bodies.size() ) {
		return -1;
	}
	return ( bodies[index].used && bodies[index].generation == ( handle >> HANDLE_INDEX_BITS ) ) ? index : -1;
}

/*
====================
idPhysicsServiceJolt::Slot
====================
*/
idPhysicsServiceJolt::bodySlot_t *idPhysicsServiceJolt::Slot( int handle ) {
	const int index = SlotIndex( handle );
	return index >= 0 ? &bodies[index] : nullptr;
}

/*
====================
idPhysicsServiceJolt::Slot
====================
*/
const idPhysicsServiceJolt::bodySlot_t *idPhysicsServiceJolt::Slot( int handle ) const {
	const int index = SlotIndex( handle );
	return index >= 0 ? &bodies[index] : nullptr;
}

/*
====================
idPhysicsServiceJolt::Material
====================
*/
const JPH::PhysicsMaterial *idPhysicsServiceJolt::Material( const idMaterial *m ) {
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

/*
====================
idPhysicsServiceJolt::MaterialAt
====================
*/
const idMaterial *idPhysicsServiceJolt::MaterialAt( const JPH::Shape *shape, const JPH::SubShapeID &id ) const {
	if ( shape->GetSubType() == JPH::EShapeSubType::Mesh ) {
		const uint32_t m = static_cast<const JPH::MeshShape *>( shape )->GetTriangleUserData( id );
		if ( m > 0 && m <= meshMaterials.size() ) {
			return meshMaterials[m - 1];
		}
	}
	return MaterialOf( shape->GetMaterial( id ) );
}

/*
====================
idPhysicsServiceJolt::ResetWorld
====================
*/
void idPhysicsServiceJolt::ResetWorld( const float gravity[3] ) {
	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	for ( size_t i = 0; i < vehicles.size(); i++ ) {
		FreeVehicle( (int)i );
	}
	separated.clear();
	gravityBodies.clear();
	for ( const constraintSlot_t &c : constraints ) {
		if ( c.used && !c.broken ) {
			system->RemoveConstraint( c.constraint );
		}
	}
	// the slots stay with their generations, so a handle from the last map can't name a new body
	freeConstraints.clear();
	for ( size_t i = 0; i < constraints.size(); i++ ) {
		constraints[i].constraint = nullptr;
		constraints[i].used = constraints[i].joint = constraints[i].separates = constraints[i].broken = false;
		constraints[i].friction = constraints[i].breakForce = 0.0f;
		freeConstraints.push_back( (int)( constraints.size() - 1 - i ) );
	}
	freeBodies.clear();
	for ( size_t i = 0; i < bodies.size(); i++ ) {
		bodySlot_t &s = bodies[i];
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
	meshMaterials.clear();
	CreateSystem( gravity );
	optimizeBroadPhase = false;
}

/*
====================
idPhysicsServiceJolt::BuildShape
====================
*/
JPH::RefConst<JPH::Shape> idPhysicsServiceJolt::BuildShape( const physBodyDesc_t &d ) {
	const JPH::PhysicsMaterial *mat0 = d.numMaterials > 0 && d.materials ? Material( d.materials[0] ) : nullptr;
	JPH::Vec3 half( fabsf( d.halfExtents[0] ), fabsf( d.halfExtents[1] ), fabsf( d.halfExtents[2] ) );
	half *= UNITS_TO_METERS;
	const float minSize = 0.002f;	// 2 mm: Jolt needs real volume
	JPH::Ref<JPH::ShapeSettings> settings;
	switch ( d.shape ) {
		case PHYS_SHAPE_BOX: {
			half = JPH::Vec3::sMax( half, JPH::Vec3::sReplicate( minSize ) );
			const float radius = std::min( JPH::cDefaultConvexRadius, 0.5f * half.ReduceMin() );
			JPH::BoxShapeSettings *s = new JPH::BoxShapeSettings( half, radius, mat0 );
			if ( d.mass <= 0.0f && d.density > 0.0f ) {
				s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			}
			settings = s;
			break;
		}
		case PHYS_SHAPE_SPHERE: {
			JPH::SphereShapeSettings *s = new JPH::SphereShapeSettings( std::max( half.GetX(), minSize ), mat0 );
			if ( d.mass <= 0.0f && d.density > 0.0f ) {
				s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			}
			settings = s;
			break;
		}
		case PHYS_SHAPE_CAPSULE:
		case PHYS_SHAPE_CYLINDER: {
			const float radius = std::max( half.GetX(), minSize ), halfHeight = std::max( half.GetZ(), minSize );
			JPH::ConvexShapeSettings *inner;
			if ( d.shape == PHYS_SHAPE_CAPSULE ) {
				inner = new JPH::CapsuleShapeSettings( halfHeight, radius, mat0 );
			} else {
				inner = new JPH::CylinderShapeSettings( halfHeight, radius, std::min( JPH::cDefaultConvexRadius, 0.5f * std::min( radius, halfHeight ) ), mat0 );
			}
			if ( d.mass <= 0.0f && d.density > 0.0f ) {
				inner->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			}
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
			// Jolt's default rounds the corners off by over an inch: they would sink into the floor
			JPH::ConvexHullShapeSettings *s = new JPH::ConvexHullShapeSettings( pts, 0.01f, mat0 );
			if ( d.mass <= 0.0f && d.density > 0.0f ) {
				s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
			}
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
			// Jolt's own materials end at 32 per mesh, a level has hundreds: these go through the triangles' user data
			const bool manyMaterials = d.materials && d.numMaterials > 32;
			std::vector<uint32_t> known;
			for ( int i = 0; manyMaterials && i < d.numMaterials; i++ ) {
				const auto it = std::find( meshMaterials.begin(), meshMaterials.end(), d.materials[i] );
				known.push_back( (uint32_t)( it - meshMaterials.begin() ) + 1 );
				if ( it == meshMaterials.end() ) {
					meshMaterials.push_back( d.materials[i] );
				}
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
				tris.push_back( JPH::IndexedTriangle( t[0], t[2], t[1], manyMaterials ? 0 : m, manyMaterials ? known[m] : 0 ) );
			}
			JPH::PhysicsMaterialList mats;
			for ( int i = 0; i < d.numMaterials && d.materials && !manyMaterials; i++ ) {
				mats.push_back( Material( d.materials[i] ) );
			}
			JPH::MeshShapeSettings *s = new JPH::MeshShapeSettings( std::move( verts ), std::move( tris ), std::move( mats ) );
			s->mPerTriangleUserData = manyMaterials;
			settings = s;
			break;
		}
		default:
			Phys_Printf( "physics: unknown shape %d\n", d.shape );
			return nullptr;
	}
	JPH::ShapeSettings::ShapeResult result = settings->Create();
	if ( result.HasError() && d.shape == PHYS_SHAPE_CONVEX ) {
		// coins, sheets of paper and the like are too small for Jolt's hull: their box does
		JPH::AABox box;
		for ( int i = 0; i < d.numPoints; i++ ) {
			box.Encapsulate( ToJoltVec( d.points + i * 3 ) );
		}
		half = JPH::Vec3::sMax( box.GetExtent(), JPH::Vec3::sReplicate( minSize ) );
		JPH::BoxShapeSettings *s = new JPH::BoxShapeSettings( half, std::min( JPH::cDefaultConvexRadius, 0.5f * half.ReduceMin() ), mat0 );
		if ( d.mass <= 0.0f && d.density > 0.0f ) {
			s->SetDensity( d.density / ( UNITS_TO_METERS * UNITS_TO_METERS * UNITS_TO_METERS ) );
		}
		settings = new JPH::RotatedTranslatedShapeSettings( box.GetCenter(), JPH::Quat::sIdentity(), s );
		result = settings->Create();
	}
	if ( result.HasError() ) {
		Phys_Printf( "physics: shape not created: %s\n", result.GetError().c_str() );
		return nullptr;
	}
	return result.Get();
}

/*
====================
idPhysicsServiceJolt::CreateBody
====================
*/
int idPhysicsServiceJolt::CreateBody( const physBodyDesc_t &d ) {
	if ( d.layer < 0 || d.layer >= PHYS_NUM_LAYERS || d.motion < PHYS_MOTION_STATIC || d.motion > PHYS_MOTION_DYNAMIC ) {
		Phys_Printf( "physics: body with bad layer %d or motion %d\n", d.layer, d.motion );
		return 0;
	}
	if ( !Finite3( d.origin ) || !Finite3( d.axis ) || !Finite3( d.axis + 3 ) || !Finite3( d.axis + 6 ) ) {
		Phys_Printf( "physics: body with a non finite transform\n" );
		return 0;
	}
	const JPH::RefConst<JPH::Shape> shape = BuildShape( d );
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
		if ( Finite3( d.linearVelocity ) ) {
			bcs.mLinearVelocity = ToJoltVec( d.linearVelocity );
		}
		if ( Finite3( d.angularVelocity ) ) {
			bcs.mAngularVelocity = JPH::Vec3( d.angularVelocity[0], d.angularVelocity[1], d.angularVelocity[2] );
		}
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
	bodySlot_t &s = bodies[index];
	s.generation = ( s.generation + 1 ) & 0x3ff;
	const int handle = ( s.generation << HANDLE_INDEX_BITS ) | ( index + 1 );
	bcs.mUserData = (JPH::uint64)handle;

	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	const bool awake = d.motion != PHYS_MOTION_STATIC && d.startAwake;
	const JPH::BodyID id = bi.CreateAndAddBody( bcs, awake ? JPH::EActivation::Activate : JPH::EActivation::DontActivate );
	if ( id.IsInvalid() ) {
		Phys_Printf( "physics: out of bodies (%d)\n", MAX_BODIES );
		freeBodies.push_back( index );
		return 0;
	}
	s.id = id;
	s.used = true;
	s.enabled = true;
	s.reports = false;
	s.filtered = false;
	s.ownGravity = false;
	s.gravityFactor = d.gravityFactor;
	s.userData = d.userData;
	if ( d.motion == PHYS_MOTION_STATIC ) {
		optimizeBroadPhase = true;
	}
	return handle;
}

/*
====================
idPhysicsServiceJolt::Separate
====================
*/
void idPhysicsServiceJolt::Separate( int index, bool on ) {
	constraintSlot_t &c = constraints[index];
	if ( c.separates == on || c.bodyA == 0 || c.bodyB == 0 ) {
		return;
	}
	c.separates = on;
	int &count = separated[PairKey( c.bodyA, c.bodyB )];
	count += on ? 1 : -1;
	if ( count <= 0 ) {
		separated.erase( PairKey( c.bodyA, c.bodyB ) );
	}
	// Jolt keeps the answer for pairs that don't move against each other
	for ( const int handle : { c.bodyA, c.bodyB } ) {
		const bodySlot_t *s = Slot( handle );
		if ( s ) {
			system->GetBodyInterfaceNoLock().InvalidateContactCache( s->id );
		}
	}
}

/*
====================
idPhysicsServiceJolt::FreeConstraint
====================
*/
void idPhysicsServiceJolt::FreeConstraint( int index ) {
	Separate( index, false );
	constraintSlot_t &c = constraints[index];
	if ( !c.broken ) {
		system->RemoveConstraint( c.constraint );
	}
	c.constraint = nullptr;
	c.used = c.joint = c.broken = false;
	c.friction = c.breakForce = 0.0f;
	freeConstraints.push_back( index );
}

/*
====================
idPhysicsServiceJolt::RemoveConstraintsOf
====================
*/
void idPhysicsServiceJolt::RemoveConstraintsOf( int body ) {
	for ( size_t i = 0; i < vehicles.size(); i++ ) {
		if ( vehicles[i].used && vehicles[i].body == body ) {
			FreeVehicle( (int)i );
		}
	}
	for ( size_t i = 0; i < constraints.size(); i++ ) {
		if ( constraints[i].used && ( constraints[i].bodyA == body || constraints[i].bodyB == body ) ) {
			FreeConstraint( (int)i );
		}
	}
}

/*
====================
idPhysicsServiceJolt::DestroyBody
====================
*/
void idPhysicsServiceJolt::DestroyBody( int body ) {
	bodySlot_t *s = Slot( body );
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

/*
====================
idPhysicsServiceJolt::SetBodyEnabled
====================
*/
void idPhysicsServiceJolt::SetBodyEnabled( int body, bool enabled ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || s->enabled == enabled ) {
		return;
	}
	JPH::BodyInterface &bi = system->GetBodyInterfaceNoLock();
	// constraints must not act on a body that left the world
	for ( const constraintSlot_t &c : constraints ) {
		if ( c.used && !c.broken && ( c.bodyA == body || c.bodyB == body ) ) {
			const bodySlot_t *a = Slot( c.bodyA ), *b = Slot( c.bodyB );
			const bool on = enabled && ( a == nullptr || a == s || a->enabled ) && ( b == nullptr || b == s || b->enabled );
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

/*
====================
idPhysicsServiceJolt::GetBodyState
====================
*/
bool idPhysicsServiceJolt::GetBodyState( int body, physBodyState_t &st ) const {
	const bodySlot_t *s = Slot( body );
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
	const JPH::Vec3 w = bi.GetAngularVelocity( s->id );
	st.angularVelocity[0] = w.GetX(); st.angularVelocity[1] = w.GetY(); st.angularVelocity[2] = w.GetZ();
	st.awake = s->enabled && bi.IsActive( s->id );
	return true;
}

/*
====================
idPhysicsServiceJolt::SetBodyTransform
====================
*/
void idPhysicsServiceJolt::SetBodyTransform( int body, const float origin[3], const float axis[9], bool wake ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || !Finite3( origin ) ) {
		return;
	}
	system->GetBodyInterfaceNoLock().SetPositionAndRotation( s->id, ToJoltPos( origin ), ToJoltRot( axis ), wake && s->enabled ? JPH::EActivation::Activate : JPH::EActivation::DontActivate );
	if ( system->GetBodyInterfaceNoLock().GetMotionType( s->id ) == JPH::EMotionType::Static ) {
		optimizeBroadPhase = true;
	}
}

/*
====================
idPhysicsServiceJolt::MoveKinematic
====================
*/
void idPhysicsServiceJolt::MoveKinematic( int body, const float origin[3], const float axis[9], float seconds ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || !s->enabled || !Finite3( origin ) || seconds <= 0.0f ) {
		return;
	}
	system->GetBodyInterfaceNoLock().MoveKinematic( s->id, ToJoltPos( origin ), ToJoltRot( axis ), seconds );
}

/*
====================
idPhysicsServiceJolt::SetBodyVelocity
====================
*/
void idPhysicsServiceJolt::SetBodyVelocity( int body, const float linear[3], const float angular[3] ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || !Finite3( linear ) || !Finite3( angular ) ) {
		return;
	}
	system->GetBodyInterfaceNoLock().SetLinearAndAngularVelocity( s->id, ToJoltVec( linear ), JPH::Vec3( angular[0], angular[1], angular[2] ) );
	if ( s->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( s->id );
	}
}

/*
====================
idPhysicsServiceJolt::AddImpulse
====================
*/
void idPhysicsServiceJolt::AddImpulse( int body, const float point[3], const float impulse[3] ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || !s->enabled || !Finite3( point ) || !Finite3( impulse ) ) {
		return;
	}
	// impulse = mass * velocity: velocity in units per second
	system->GetBodyInterfaceNoLock().AddImpulse( s->id, ToJoltVec( impulse ), ToJoltPos( point ) );
}

/*
====================
idPhysicsServiceJolt::AddAngularImpulse
====================
*/
void idPhysicsServiceJolt::AddAngularImpulse( int body, const float impulse[3] ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || !s->enabled || !Finite3( impulse ) ) {
		return;
	}
	// angular impulse = mass * length * velocity: two lengths to scale
	system->GetBodyInterfaceNoLock().AddAngularImpulse( s->id, ToJoltVec( impulse ) * UNITS_TO_METERS );
}

/*
====================
idPhysicsServiceJolt::WakeBody
====================
*/
void idPhysicsServiceJolt::WakeBody( int body ) {
	bodySlot_t *s = Slot( body );
	if ( s != nullptr && s->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( s->id );
	}
}

/*
====================
idPhysicsServiceJolt::SleepBody
====================
*/
void idPhysicsServiceJolt::SleepBody( int body ) {
	bodySlot_t *s = Slot( body );
	if ( s != nullptr && s->enabled ) {
		system->GetBodyInterfaceNoLock().DeactivateBody( s->id );
	}
}

/*
====================
idPhysicsServiceJolt::SetBodyGravityFactor
====================
*/
void idPhysicsServiceJolt::SetBodyGravityFactor( int body, float factor ) {
	bodySlot_t *s = Slot( body );
	if ( s != nullptr ) {
		s->gravityFactor = factor;
		if ( !s->ownGravity ) {
			system->GetBodyInterfaceNoLock().SetGravityFactor( s->id, factor );
		}
	}
}

/*
====================
idPhysicsServiceJolt::SetBodyReportsContacts
====================
*/
void idPhysicsServiceJolt::SetBodyReportsContacts( int body, bool report ) {
	bodySlot_t *s = Slot( body );
	if ( s != nullptr ) {
		s->reports = report;
	}
}

/*
====================
idPhysicsServiceJolt::CreateConstraint
====================
*/
int idPhysicsServiceJolt::CreateConstraint( const physConstraintDesc_t &d ) {
	bodySlot_t *a = Slot( d.bodyA ), *b = Slot( d.bodyB );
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
	if ( axis.LengthSq() < 1e-6f ) {
		axis = JPH::Vec3::sAxisZ();
	}
	axis = axis.Normalized();
	normal = normal - axis * normal.Dot( axis );
	if ( normal.LengthSq() < 1e-6f ) {
		normal = axis.GetNormalizedPerpendicular();
	}
	normal = normal.Normalized();
	const bool limited = d.limits[0] != 0.0f || d.limits[1] != 0.0f;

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
	const JPH::Ref<JPH::Constraint> c = settings->Create( *bodyA, *bodyB );
	if ( c == nullptr ) {
		return 0;
	}
	const int handle = StoreConstraint( c, d.bodyA, d.bodyB );
	if ( a && a->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( a->id );
	}
	if ( b->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( b->id );
	}
	return handle;
}

/*
====================
idPhysicsServiceJolt::StoreConstraint
====================
*/
int idPhysicsServiceJolt::StoreConstraint( JPH::Constraint *c, int bodyA, int bodyB ) {
	const bodySlot_t *a = Slot( bodyA ), *b = Slot( bodyB );
	// Chains of a dozen joints under a pile of others come apart visibly with Jolt's 10 and 2. Only bodies that
	// touch such a chain pay for it, and only while they move.
	c->SetNumVelocityStepsOverride( 20 );
	c->SetNumPositionStepsOverride( 8 );
	system->AddConstraint( c );
	if ( ( a && !a->enabled ) || ( b && !b->enabled ) ) {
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
	constraintSlot_t &cs = constraints[index];
	cs.generation = ( cs.generation + 1 ) & 0x3ff;
	cs.constraint = c;
	cs.bodyA = bodyA;
	cs.bodyB = bodyB;
	cs.used = true;
	return ( cs.generation << HANDLE_INDEX_BITS ) | ( index + 1 );
}

/*
====================
idPhysicsServiceJolt::FindConstraint
====================
*/
const idPhysicsServiceJolt::constraintSlot_t *idPhysicsServiceJolt::FindConstraint( int handle ) const {
	const int index = ( handle & HANDLE_INDEX_MASK ) - 1;
	if ( handle <= 0 || index < 0 || index >= (int)constraints.size() ) {
		return nullptr;
	}
	const constraintSlot_t &c = constraints[index];
	return ( c.used && c.generation == ( handle >> HANDLE_INDEX_BITS ) ) ? &c : nullptr;
}

/*
====================
idPhysicsServiceJolt::DestroyConstraint
====================
*/
void idPhysicsServiceJolt::DestroyConstraint( int handle ) {
	if ( FindConstraint( handle ) != nullptr ) {
		FreeConstraint( ( handle & HANDLE_INDEX_MASK ) - 1 );
	}
}

// ---- version 2: filters, joints with local frames, own gravity, vehicles ----

/*
====================
idPhysicsServiceJolt::ShouldCollide
====================
*/
bool idPhysicsServiceJolt::ShouldCollide( const JPH::Body &b1, const JPH::Shape *, const JPH::SubShapeID &, const JPH::Body &b2, const JPH::Shape *, const JPH::SubShapeID & ) const {
	return BodiesCollide( HandleOfBody( b1 ), HandleOfBody( b2 ) );
}

/*
====================
idPhysicsServiceJolt::BodiesCollide

	What SetBodyFilter and SeparateBodies say about two bodies
====================
*/
bool idPhysicsServiceJolt::BodiesCollide( int h1, int h2 ) const {
	const bodySlot_t *s1 = Slot( h1 ), *s2 = Slot( h2 );
	if ( s1 == nullptr || s2 == nullptr ) {
		return true;
	}
	if ( !separated.empty() && separated.find( PairKey( h1, h2 ) ) != separated.end() ) {
		return false;
	}
	if ( !s1->filtered || !s2->filtered ) {
		return true;
	}
	if ( s1->group > 0 && s1->group == s2->group ) {
		return s1->selfCollision && s2->selfCollision;
	}
	return ( s1->contents & s2->clipMask ) != 0 || ( s2->contents & s1->clipMask ) != 0;
}

/*
====================
idPhysicsServiceJolt::SetBodyFilter
====================
*/
void idPhysicsServiceJolt::SetBodyFilter( int body, int group, int contents, int clipMask, bool selfCollision ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || ( s->filtered && s->group == group && s->contents == contents && s->clipMask == clipMask && s->selfCollision == selfCollision ) ) {
		return;
	}
	s->filtered = true;
	s->group = group;
	s->contents = contents;
	s->clipMask = clipMask;
	s->selfCollision = selfCollision;
	system->GetBodyInterfaceNoLock().InvalidateContactCache( s->id );
}

/*
====================
idPhysicsServiceJolt::SetBodyMass
====================
*/
void idPhysicsServiceJolt::SetBodyMass( int body, float mass, const float inertia[9] ) {
	const bodySlot_t *s = Slot( body );
	JPH::Body *b = s ? system->GetBodyLockInterfaceNoLock().TryGetBody( s->id ) : nullptr;
	if ( b == nullptr || !b->IsDynamic() || !( mass > 0.0f ) || !Finite3( inertia ) || !Finite3( inertia + 3 ) || !Finite3( inertia + 6 ) ) {
		return;
	}
	const float scale = UNITS_TO_METERS * UNITS_TO_METERS;
	JPH::MassProperties mp;
	mp.mMass = mass;
	mp.mInertia = JPH::Mat44( JPH::Vec4( inertia[0], inertia[1], inertia[2], 0 ) * scale, JPH::Vec4( inertia[3], inertia[4], inertia[5], 0 ) * scale,
							  JPH::Vec4( inertia[6], inertia[7], inertia[8], 0 ) * scale, JPH::Vec4( 0, 0, 0, 1 ) );
	b->GetMotionProperties()->SetMassProperties( JPH::EAllowedDOFs::All, mp );
}

/*
====================
idPhysicsServiceJolt::SetBodyFriction
====================
*/
void idPhysicsServiceJolt::SetBodyFriction( int body, float friction ) {
	const bodySlot_t *s = Slot( body );
	if ( s != nullptr && friction >= 0.0f ) {
		system->GetBodyInterfaceNoLock().SetFriction( s->id, friction );
	}
}

/*
====================
idPhysicsServiceJolt::SetBodyGravity
====================
*/
void idPhysicsServiceJolt::SetBodyGravity( int body, const float *gravity ) {
	bodySlot_t *s = Slot( body );
	if ( s == nullptr || ( gravity && !Finite3( gravity ) ) ) {
		return;
	}
	if ( ( gravity != nullptr ) != s->ownGravity ) {
		s->ownGravity = gravity != nullptr;
		if ( s->ownGravity ) {
			gravityBodies.push_back( body );
		} else {
			gravityBodies.erase( std::remove( gravityBodies.begin(), gravityBodies.end(), body ), gravityBodies.end() );
		}
		system->GetBodyInterfaceNoLock().SetGravityFactor( s->id, s->ownGravity ? 0.0f : s->gravityFactor );
	}
	if ( gravity ) {
		s->gravity = ToJoltVec( gravity );
	}
	for ( const vehicleSlot_t &v : vehicles ) {
		if ( v.used && v.body == body ) {
			if ( gravity ) {
				v.constraint->OverrideGravity( s->gravity );
			} else {
				v.constraint->ResetGravityOverride();
			}
		}
	}
	if ( s->enabled ) {
		system->GetBodyInterfaceNoLock().ActivateBody( s->id );
	}
}

/*
====================
idPhysicsServiceJolt::ApplyBodyGravity
====================
*/
void idPhysicsServiceJolt::ApplyBodyGravity( float seconds ) {
	const JPH::BodyLockInterfaceNoLock &locks = system->GetBodyLockInterfaceNoLock();
	for ( size_t i = 0; i < gravityBodies.size(); ) {
		const bodySlot_t *s = Slot( gravityBodies[i] );
		if ( s == nullptr ) {
			gravityBodies[i] = gravityBodies.back();
			gravityBodies.pop_back();
			continue;
		}
		JPH::Body *b = locks.TryGetBody( s->id );
		// a vehicle applies its own
		bool vehicle = false;
		for ( const vehicleSlot_t &v : vehicles ) {
			vehicle |= v.used && v.body == gravityBodies[i];
		}
		if ( b && b->IsDynamic() && b->IsActive() && !vehicle ) {
			b->SetLinearVelocityClamped( b->GetLinearVelocity() + s->gravity * seconds );
		}
		i++;
	}
}

/*
====================
idPhysicsServiceJolt::CreateJoint
====================
*/
int idPhysicsServiceJolt::CreateJoint( const physJointDesc_t &in ) {
	// a DLL built against an older, shorter struct leaves the rest at its default
	physJointDesc_t d;
	d.Init( PHYS_JOINT_FIXED, 0, 0 );
	if ( in.size <= 0 || in.size > (int)sizeof( d ) ) {
		Phys_Printf( "physics: joint description of an unknown size\n" );
		return 0;
	}
	memcpy( &d, &in, in.size );
	const bodySlot_t *child = Slot( d.bodyA ), *parent = Slot( d.bodyB );
	if ( child == nullptr || ( d.bodyB != 0 && parent == nullptr ) || child == parent ) {
		Phys_Printf( "physics: a joint needs a body and a different second body or the world\n" );
		return 0;
	}
	const JPH::BodyLockInterfaceNoLock &locks = system->GetBodyLockInterfaceNoLock();
	JPH::Body *childBody = locks.TryGetBody( child->id );
	JPH::Body *parentBody = parent ? locks.TryGetBody( parent->id ) : &JPH::Body::sFixedToWorld;
	if ( childBody == nullptr || parentBody == nullptr || !Finite3( d.anchorA ) || !Finite3( d.anchorB ) ) {
		return 0;
	}
	// Jolt's body 1 is the parent: its frame holds the limits. Points are relative to the centers of mass.
	const JPH::RVec3 p1 = ToJoltPos( d.anchorB ) - ( parent ? parentBody->GetShape()->GetCenterOfMass() : JPH::Vec3::sZero() );
	const JPH::RVec3 p2 = ToJoltPos( d.anchorA ) - childBody->GetShape()->GetCenterOfMass();
	JPH::Vec3 axis1, axis2, normal1, normal2;
	const auto frame = []( const float a[3], const float n[3], JPH::Vec3 &axis, JPH::Vec3 &normal ) {
		axis = JPH::Vec3( a[0], a[1], a[2] ).NormalizedOr( JPH::Vec3::sAxisX() );
		normal = JPH::Vec3( n[0], n[1], n[2] );
		normal = ( normal - axis * normal.Dot( axis ) ).NormalizedOr( axis.GetNormalizedPerpendicular() );
	};
	frame( d.axisB, d.normalB, axis1, normal1 );
	frame( d.axisA, d.normalA, axis2, normal2 );
	const bool limited = d.limits[0] <= d.limits[1];
	const float pi = JPH::JPH_PI;

	JPH::Ref<JPH::TwoBodyConstraintSettings> settings;
	switch ( d.type ) {
		case PHYS_JOINT_FIXED: {
			JPH::FixedConstraintSettings *s = new JPH::FixedConstraintSettings();
			s->mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
			s->mPoint1 = p1; s->mAxisX1 = axis1; s->mAxisY1 = normal1;
			s->mPoint2 = p2; s->mAxisX2 = axis2; s->mAxisY2 = normal2;
			settings = s;
			break;
		}
		case PHYS_JOINT_SWINGTWIST: {
			JPH::SwingTwistConstraintSettings *s = new JPH::SwingTwistConstraintSettings();
			s->mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
			s->mPosition1 = p1; s->mTwistAxis1 = axis1; s->mPlaneAxis1 = normal1;
			s->mPosition2 = p2; s->mTwistAxis2 = axis2; s->mPlaneAxis2 = normal2;
			s->mSwingType = d.pyramid ? JPH::ESwingType::Pyramid : JPH::ESwingType::Cone;
			// Jolt names them after the plane they lie in, not after the axis they turn around
			s->mNormalHalfConeAngle = JPH::Clamp( d.swingNormal, 0.0f, pi );
			s->mPlaneHalfConeAngle = JPH::Clamp( d.swingSide, 0.0f, pi );
			s->mTwistMinAngle = limited ? JPH::Clamp( d.limits[0], -pi, pi ) : -pi;
			s->mTwistMaxAngle = limited ? JPH::Clamp( d.limits[1], -pi, pi ) : pi;
			settings = s;
			break;
		}
		case PHYS_JOINT_HINGE: {
			JPH::HingeConstraintSettings *s = new JPH::HingeConstraintSettings();
			s->mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
			s->mPoint1 = p1; s->mHingeAxis1 = axis1; s->mNormalAxis1 = normal1;
			s->mPoint2 = p2; s->mHingeAxis2 = axis2; s->mNormalAxis2 = normal2;
			if ( limited ) {
				s->mLimitsMin = JPH::Clamp( d.limits[0], -pi, 0.0f );
				s->mLimitsMax = JPH::Clamp( d.limits[1], 0.0f, pi );
			}
			settings = s;
			break;
		}
		case PHYS_JOINT_SLIDER: {
			JPH::SliderConstraintSettings *s = new JPH::SliderConstraintSettings();
			s->mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
			s->mPoint1 = p1; s->mSliderAxis1 = axis1; s->mNormalAxis1 = normal1;
			s->mPoint2 = p2; s->mSliderAxis2 = axis2; s->mNormalAxis2 = normal2;
			if ( limited ) {
				s->mLimitsMin = std::min( d.limits[0], 0.0f ) * UNITS_TO_METERS;
				s->mLimitsMax = std::max( d.limits[1], 0.0f ) * UNITS_TO_METERS;
			}
			settings = s;
			break;
		}
		case PHYS_JOINT_DISTANCE: {
			if ( !limited ) {
				Phys_Printf( "physics: a distance joint needs its limits\n" );
				return 0;
			}
			JPH::DistanceConstraintSettings *s = new JPH::DistanceConstraintSettings();
			s->mSpace = JPH::EConstraintSpace::LocalToBodyCOM;
			s->mPoint1 = p1;
			s->mPoint2 = p2;
			s->mMinDistance = std::max( d.limits[0], 0.0f ) * UNITS_TO_METERS;
			s->mMaxDistance = std::max( d.limits[1], 0.0f ) * UNITS_TO_METERS;
			settings = s;
			break;
		}
		default:
			Phys_Printf( "physics: unknown joint type %d\n", d.type );
			return 0;
	}
	const int handle = StoreConstraint( settings->Create( *parentBody, *childBody ), d.bodyA, d.bodyB );
	const int index = ( handle & HANDLE_INDEX_MASK ) - 1;
	constraintSlot_t &c = constraints[index];
	c.joint = true;
	c.friction = std::max( d.friction, 0.0f ) * UNITS_TO_METERS;
	c.breakForce = std::max( d.breakForce, 0.0f ) * UNITS_TO_METERS;
	if ( !d.collide ) {
		Separate( index, true );
	}
	return handle;
}

/*
====================
idPhysicsServiceJolt::SetJointFriction
====================
*/
void idPhysicsServiceJolt::SetJointFriction( int joint, float friction ) {
	const constraintSlot_t *c = FindConstraint( joint );
	if ( c != nullptr && c->joint ) {
		constraints[ c - constraints.data() ].friction = std::max( friction, 0.0f ) * UNITS_TO_METERS;
	}
}

/*
====================
idPhysicsServiceJolt::IsJointBroken
====================
*/
bool idPhysicsServiceJolt::IsJointBroken( int joint ) const {
	const constraintSlot_t *c = FindConstraint( joint );
	return c != nullptr && c->broken;
}

/*
====================
idPhysicsServiceJolt::UpdateJointLoads

	The friction of a joint grows with the force it carries, as in Doom's articulated figures; Jolt wants a
	torque, so each step uses the force of the one before. The same force decides whether the joint breaks.
====================
*/
void idPhysicsServiceJolt::UpdateJointLoads( float seconds ) {
	for ( size_t i = 0; i < constraints.size(); i++ ) {
		constraintSlot_t &c = constraints[i];
		if ( !c.used || !c.joint || c.broken || !c.constraint->IsActive() ) {
			continue;
		}
		float force = 0.0f;
		switch ( c.constraint->GetSubType() ) {
			case JPH::EConstraintSubType::SwingTwist: {
				JPH::SwingTwistConstraint *j = static_cast<JPH::SwingTwistConstraint *>( c.constraint.GetPtr() );
				force = j->GetTotalLambdaPosition().Length() / seconds;
				j->SetMaxFrictionTorque( c.friction * force );
				break;
			}
			case JPH::EConstraintSubType::Hinge: {
				JPH::HingeConstraint *j = static_cast<JPH::HingeConstraint *>( c.constraint.GetPtr() );
				force = j->GetTotalLambdaPosition().Length() / seconds;
				j->SetMaxFrictionTorque( c.friction * force );
				break;
			}
			case JPH::EConstraintSubType::Fixed:
				force = static_cast<JPH::FixedConstraint *>( c.constraint.GetPtr() )->GetTotalLambdaPosition().Length() / seconds;
				break;
			case JPH::EConstraintSubType::Slider: {
				JPH::Vector<2> l = static_cast<JPH::SliderConstraint *>( c.constraint.GetPtr() )->GetTotalLambdaPosition();
				force = sqrtf( l[0] * l[0] + l[1] * l[1] ) / seconds;
				break;
			}
			case JPH::EConstraintSubType::Distance:
				force = fabsf( static_cast<JPH::DistanceConstraint *>( c.constraint.GetPtr() )->GetTotalLambdaPosition() ) / seconds;
				break;
			default:
				break;
		}
		if ( c.breakForce > 0.0f && force > c.breakForce ) {
			Separate( (int)i, false );
			system->RemoveConstraint( c.constraint );
			c.broken = true;
		}
	}
}

/*
====================
idPhysicsServiceJolt::FindVehicle
====================
*/
const idPhysicsServiceJolt::vehicleSlot_t *idPhysicsServiceJolt::FindVehicle( int handle ) const {
	const int index = ( handle & HANDLE_INDEX_MASK ) - 1;
	if ( handle <= 0 || index < 0 || index >= (int)vehicles.size() ) {
		return nullptr;
	}
	const vehicleSlot_t &v = vehicles[index];
	return ( v.used && v.generation == ( handle >> HANDLE_INDEX_BITS ) ) ? &v : nullptr;
}

/*
====================
idPhysicsServiceJolt::FreeVehicle
====================
*/
void idPhysicsServiceJolt::FreeVehicle( int index ) {
	vehicleSlot_t &v = vehicles[index];
	if ( v.used ) {
		system->RemoveStepListener( v.constraint );
		system->RemoveConstraint( v.constraint );
		v.constraint = nullptr;
		v.filter = nullptr;
		v.used = false;
	}
}

/*
====================
idPhysicsServiceJolt::WheelRollsOn
====================
*/
bool idPhysicsServiceJolt::WheelRollsOn( const JPH::Body &ground, int hull, int wheelMask ) const {
	const int handle = HandleOfBody( ground );
	const bodySlot_t *g = Slot( handle ), *h = Slot( hull );
	if ( handle == hull || ground.IsSensor() ) {
		return false;
	}
	if ( wheelMask != 0 && g != nullptr && g->filtered ) {
		return ( g->contents & wheelMask ) != 0 && ( h == nullptr || h->group <= 0 || g->group != h->group );
	}
	return BodiesCollide( hull, handle );
}

/*
====================
idPhysicsServiceJolt::CreateVehicle
====================
*/
int idPhysicsServiceJolt::CreateVehicle( const physVehicleDesc_t &given ) {
	physVehicleDesc_t d;
	d.Init( 0 );
	if ( given.size >= (int)offsetof( physVehicleDesc_t, gearRatio ) && given.size <= (int)sizeof( d ) ) {
		memcpy( &d, &given, given.size );
	}
	const bodySlot_t *s = Slot( d.body );
	JPH::Body *body = s ? system->GetBodyLockInterfaceNoLock().TryGetBody( s->id ) : nullptr;
	if ( body == nullptr || !body->IsDynamic() || d.wheels == nullptr || d.numWheels < 1 || d.numWheels > PHYS_MAX_WHEELS ) {
		Phys_Printf( "physics: a vehicle needs a dynamic body and 1 to %d wheels\n", PHYS_MAX_WHEELS );
		return 0;
	}
	const float torque = UNITS_TO_METERS * UNITS_TO_METERS;
	JPH::VehicleConstraintSettings vs;
	vs.mUp = JPH::Vec3( d.up[0], d.up[1], d.up[2] ).NormalizedOr( JPH::Vec3::sAxisZ() );
	vs.mForward = JPH::Vec3( d.forward[0], d.forward[1], d.forward[2] );
	vs.mForward = ( vs.mForward - vs.mUp * vs.mForward.Dot( vs.mUp ) ).NormalizedOr( vs.mUp.GetNormalizedPerpendicular() );
	if ( d.maxTilt > 0.0f ) {
		vs.mMaxPitchRollAngle = std::min( d.maxTilt, JPH::JPH_PI );
	}
	JPH::WheeledVehicleControllerSettings *controller = new JPH::WheeledVehicleControllerSettings();
	vs.mController = controller;
	controller->mEngine.mMaxTorque = std::max( d.engineTorque, 0.0f ) * torque;
	controller->mEngine.mMaxRPM = std::max( d.maxRPM, controller->mEngine.mMinRPM + 1.0f );
	controller->mTransmission.mGearRatios = { PHYS_FIRST_GEAR, 1.78f, 1.3f, 1.0f, PHYS_LAST_GEAR };
	if ( d.gearRatio > 0.0f ) {
		// Through the gears the car feels the engine's own inertia many times over. In first gear it is as heavy as a
		// tenth of the car: with Jolt's fixed value a low gear would hardly speed up a light car at all.
		const float lever = std::max( d.wheels[0].radius, 0.5f ) * UNITS_TO_METERS / ( PHYS_FIRST_GEAR * d.gearRatio );
		controller->mEngine.mInertia = 0.1f / body->GetMotionProperties()->GetInverseMass() * lever * lever;
		// Jolt's gear changes are those of a truck, the driver feels them as a stutter
		controller->mTransmission.mSwitchTime = 0.15f;
		controller->mTransmission.mClutchReleaseTime = 0.1f;
	}
	std::vector<int> driven;
	for ( int i = 0; i < d.numWheels; i++ ) {
		const physWheelDesc_t &w = d.wheels[i];
		JPH::WheelSettingsWV *ws = new JPH::WheelSettingsWV();
		ws->mPosition = ToJoltVec( w.position );
		ws->mSuspensionDirection = -vs.mUp;
		ws->mSteeringAxis = vs.mUp;
		ws->mWheelUp = vs.mUp;
		ws->mWheelForward = vs.mForward;
		ws->mSuspensionMinLength = std::max( w.suspensionMin, 0.0f ) * UNITS_TO_METERS;
		ws->mSuspensionMaxLength = std::max( ws->mSuspensionMinLength, w.suspensionMax * UNITS_TO_METERS );
		ws->mSuspensionSpring.mFrequency = w.suspensionFrequency > 0.0f ? w.suspensionFrequency : 1.5f;
		ws->mSuspensionSpring.mDamping = std::max( w.suspensionDamping, 0.0f );
		ws->mRadius = std::max( w.radius, 0.5f ) * UNITS_TO_METERS;
		ws->mWidth = std::max( w.width, 0.5f ) * UNITS_TO_METERS;
		ws->mMaxSteerAngle = std::max( w.maxSteerAngle, 0.0f );
		ws->mMaxBrakeTorque = std::max( w.brakeTorque, 0.0f ) * torque;
		ws->mMaxHandBrakeTorque = std::max( w.handBrakeTorque, 0.0f ) * torque;
		// a wheel as heavy as a fiftieth of the hull
		ws->mInertia = 0.5f * 0.02f / body->GetMotionProperties()->GetInverseMass() * ws->mRadius * ws->mRadius;
		for ( JPH::LinearCurve *curve : { &ws->mLongitudinalFriction, &ws->mLateralFriction } ) {
			for ( JPH::LinearCurve::Point &p : curve->mPoints ) {
				p.mY *= w.grip > 0.0f ? w.grip : 1.0f;
			}
		}
		vs.mWheels.push_back( ws );
		if ( w.driven ) {
			driven.push_back( i );
		}
	}
	for ( size_t i = 0; i < driven.size(); i += 2 ) {
		JPH::VehicleDifferentialSettings diff;
		diff.mLeftWheel = driven[i];
		diff.mRightWheel = i + 1 < driven.size() ? driven[i + 1] : -1;
		if ( d.gearRatio > 0.0f ) {
			diff.mDifferentialRatio = d.gearRatio;
		}
		diff.mEngineTorqueRatio = 1.0f / (float)( ( driven.size() + 1 ) / 2 );
		controller->mDifferentials.push_back( diff );
	}

	size_t index = 0;
	while ( index < vehicles.size() && vehicles[index].used ) {
		index++;
	}
	if ( index == vehicles.size() ) {
		vehicles.emplace_back();
	}
	vehicleSlot_t &v = vehicles[index];
	v.generation = ( v.generation + 1 ) & 0x3ff;
	v.body = d.body;
	v.used = true;
	v.constraint = new JPH::VehicleConstraint( *body, vs );
	v.filter = std::make_unique<wheelFilter_t>( *this, d.body, d.wheelMask );
	JPH::VehicleCollisionTester *tester = new JPH::VehicleCollisionTesterCastCylinder( body->GetObjectLayer() );
	tester->SetBodyFilter( v.filter.get() );
	v.constraint->SetVehicleCollisionTester( tester );
	if ( s->ownGravity ) {
		v.constraint->OverrideGravity( s->gravity );
	}
	system->AddConstraint( v.constraint );
	system->AddStepListener( v.constraint );
	return ( v.generation << HANDLE_INDEX_BITS ) | (int)( index + 1 );
}

/*
====================
idPhysicsServiceJolt::DestroyVehicle
====================
*/
void idPhysicsServiceJolt::DestroyVehicle( int vehicle ) {
	if ( FindVehicle( vehicle ) != nullptr ) {
		FreeVehicle( ( vehicle & HANDLE_INDEX_MASK ) - 1 );
	}
}

/*
====================
idPhysicsServiceJolt::SetVehicleInput
====================
*/
void idPhysicsServiceJolt::SetVehicleInput( int vehicle, float drive, float steer, float brake, float handBrake ) {
	const vehicleSlot_t *v = FindVehicle( vehicle );
	if ( v == nullptr ) {
		return;
	}
	JPH::WheeledVehicleController *c = static_cast<JPH::WheeledVehicleController *>( v->constraint->GetController() );
	c->SetDriverInput( JPH::Clamp( drive, -1.0f, 1.0f ), JPH::Clamp( steer, -1.0f, 1.0f ), JPH::Clamp( brake, 0.0f, 1.0f ), JPH::Clamp( handBrake, 0.0f, 1.0f ) );
	if ( drive != 0.0f || steer != 0.0f ) {
		WakeBody( v->body );
	}
}

/*
====================
idPhysicsServiceJolt::GetWheelState
====================
*/
bool idPhysicsServiceJolt::GetWheelState( int vehicle, int wheel, physWheelState_t &st ) const {
	const vehicleSlot_t *v = FindVehicle( vehicle );
	if ( v == nullptr || wheel < 0 || wheel >= (int)v->constraint->GetWheels().size() ) {
		return false;
	}
	const JPH::Wheel *w = v->constraint->GetWheel( wheel );
	// the wheel model as Doom's vehicles have it: x forward, y left, z up
	JPH::RMat44 m = v->constraint->GetWheelWorldTransform( wheel, -JPH::Vec3::sAxisY(), JPH::Vec3::sAxisZ() );
	FromJoltPos( m.GetTranslation(), st.origin );
	for ( int i = 0; i < 3; i++ ) {
		const JPH::Vec3 c = m.GetColumn3( i );
		st.axis[i * 3 + 0] = c.GetX(); st.axis[i * 3 + 1] = c.GetY(); st.axis[i * 3 + 2] = c.GetZ();
	}
	st.speed = w->GetAngularVelocity();
	st.onGround = w->HasContact();
	st.groundMaterial = nullptr;
	if ( st.onGround ) {
		const JPH::Body *ground = system->GetBodyLockInterfaceNoLock().TryGetBody( w->GetContactBodyID() );
		if ( ground ) {
			st.groundMaterial = MaterialAt( ground->GetShape(), w->GetContactSubShapeID() );
		}
	}
	return true;
}

/*
====================
idPhysicsServiceJolt::Step
====================
*/
void idPhysicsServiceJolt::Step( float seconds, int subSteps ) {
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
	ApplyBodyGravity( seconds );
	const JPH::EPhysicsUpdateError err = system->Update( seconds, subSteps, tempAllocator, jobs );
	if ( err != JPH::EPhysicsUpdateError::None ) {
		Phys_Printf( "physics: step overflowed (error bits %u): raise the body pair or contact limits\n", (unsigned)err );
	}
	UpdateJointLoads( seconds / (float)subSteps );
}

/*
====================
idPhysicsServiceJolt::OnContactAdded
====================
*/
void idPhysicsServiceJolt::OnContactAdded( const JPH::Body &b1, const JPH::Body &b2, const JPH::ContactManifold &m, JPH::ContactSettings & ) {
	const int h1 = HandleOfBody( b1 ), h2 = HandleOfBody( b2 );
	const bodySlot_t *s1 = Slot( h1 ), *s2 = Slot( h2 );
	const bool r1 = s1 && s1->reports, r2 = s2 && s2->reports;
	if ( ( !r1 && !r2 ) || m.mRelativeContactPointsOn1.empty() ) {
		return;
	}
	JPH::RVec3 p = m.GetWorldSpaceContactPointOn1( 0 );
	const JPH::Vec3 n = m.mWorldSpaceNormal;	// from body 1 to body 2
	const float speed = ( b1.GetPointVelocity( p ) - b2.GetPointVelocity( p ) ).Dot( n ) * METERS_TO_UNITS;
	physContact_t c[2];
	int count = 0;
	if ( r1 ) {
		physContact_t &e = c[count++];
		e.body = h1; e.otherBody = h2;
		e.userData = s1->userData; e.otherUserData = s2 ? s2->userData : 0;
		FromJoltPos( p, e.point );
		e.normal[0] = -n.GetX(); e.normal[1] = -n.GetY(); e.normal[2] = -n.GetZ();
		e.speed = std::max( speed, 0.0f );
		e.otherMaterial = MaterialAt( b2.GetShape(), m.mSubShapeID2 );
	}
	if ( r2 ) {
		physContact_t &e = c[count++];
		e.body = h2; e.otherBody = h1;
		e.userData = s2->userData; e.otherUserData = s1 ? s1->userData : 0;
		FromJoltPos( p, e.point );
		e.normal[0] = n.GetX(); e.normal[1] = n.GetY(); e.normal[2] = n.GetZ();
		e.speed = std::max( speed, 0.0f );
		e.otherMaterial = MaterialAt( b1.GetShape(), m.mSubShapeID1 );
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

/*
====================
idPhysicsServiceJolt::GetContacts
====================
*/
int idPhysicsServiceJolt::GetContacts( physContact_t *out, int maxContacts ) {
	std::lock_guard<std::mutex> lock( contactLock );
	const int n = std::min( (int)contactQueue.size(), std::max( maxContacts, 0 ) );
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

/*
====================
idPhysicsServiceJolt::CastRay
====================
*/
bool idPhysicsServiceJolt::CastRay( const float start[3], const float end[3], int layerMask, int ignoreBody, physRayResult_t &result ) const {
	result.body = 0;
	result.fraction = 1.0f;
	result.userData = 0;
	result.material = nullptr;
	if ( !Finite3( start ) || !Finite3( end ) ) {
		return false;
	}
	result.point[0] = end[0]; result.point[1] = end[1]; result.point[2] = end[2];
	result.normal[0] = result.normal[1] = result.normal[2] = 0.0f;
	const JPH::RRayCast ray( ToJoltPos( start ), ToJoltVec( end ) - ToJoltVec( start ) );
	const bodySlot_t *ignore = Slot( ignoreBody );
	const JPH::IgnoreSingleBodyFilter bodyFilter( ignore ? ignore->id : JPH::BodyID() );
	const idJoltLayerMaskFilter layers( layerMask );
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
	const JPH::BodyLockRead lock( system->GetBodyLockInterface(), hit.mBodyID );
	if ( !lock.Succeeded() ) {
		return false;
	}
	const JPH::Body &body = lock.GetBody();
	JPH::RVec3 p = ray.GetPointOnRay( hit.mFraction );
	const JPH::Vec3 n = body.GetWorldSpaceSurfaceNormal( hit.mSubShapeID2, p );
	result.body = HandleOfBody( body );
	const bodySlot_t *s = Slot( result.body );
	result.userData = s ? s->userData : 0;
	result.fraction = hit.mFraction;
	FromJoltPos( p, result.point );
	result.normal[0] = n.GetX(); result.normal[1] = n.GetY(); result.normal[2] = n.GetZ();
	result.material = MaterialAt( body.GetShape(), hit.mSubShapeID2 );
	return true;
}

idPhysicsServiceJolt *physicsServiceJolt = nullptr;

} // anonymous namespace

/*
====================
Physics_GetService

	Created on first use, so engines that never load a map with physics pay nothing
====================
*/
idPhysicsService *Physics_GetService( void ) {
	if ( physicsServiceJolt == nullptr ) {
		physicsServiceJolt = new idPhysicsServiceJolt();
	}
	return physicsServiceJolt;
}

/*
====================
Physics_ShutdownService
====================
*/
void Physics_ShutdownService( void ) {
	delete physicsServiceJolt;
	physicsServiceJolt = nullptr;
}


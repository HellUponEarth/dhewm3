#!/usr/bin/env python3
"""Writes the pack with the drivable vehicles and their test level.

    python3 tools/d3r/vehicles.py <folder>

Everything in it is ours. The Mars rover itself is the one of the player's own game
(models/md5/cinematics/commoutside/rover.md5mesh, or whatever a mod puts in its place), here are only a pose with
straight wheels, the entityDef and the physics. docs/Vehicles.md explains the keys. The map needs "dmap test/vehicles"
after a change of its geometry; lights and entities don't.
"""
import math
import os
import random
import sys

# ---- the rover: where its joints are when it stands straight, in units, x forward, y left ----

BODY = ((0, 0, 1), (1, 0, 0), (0, 1, 0))  # its axes as columns
TURN = math.radians(25)  # the wheels were modelled turned by this much
WHEEL = ((0, math.cos(TURN), -math.sin(TURN)), (1, 0, 0), (0, -math.sin(TURN), -math.cos(TURN)))
FRONT, REAR, SIDE, AXLE = 45.82, -50.48, 30.0, 23.27
JOINTS = [
    # name, parent, position, axes
    ("origin", -1, (0, 0, 0), ((1, 0, 0), (0, 0, -1), (0, 1, 0))),
    ("Body", 0, (0, 0, 27.7), BODY),
    ("LftFrontAxle", 1, (FRONT, 0, AXLE), BODY),
    ("LftFrontWheel", 2, (FRONT, SIDE, AXLE), WHEEL),
    ("LftRearAxle", 1, (REAR, 0, AXLE), BODY),
    ("LftRearWheel", 4, (REAR, SIDE, AXLE), WHEEL),
    ("RearRTaxel", 1, (REAR, 0, AXLE), BODY),
    ("RtRearWheel", 6, (REAR, -SIDE, AXLE), WHEEL),
    ("RtFrontAxle", 1, (FRONT, 0, AXLE), BODY),
    ("RtFrontWheel", 8, (FRONT, -SIDE, AXLE), WHEEL),
]


def transposed_times(a, b):
    return tuple(tuple(sum(a[k][i] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def quaternion(m):
    """x, y, z of the unit quaternion with a negative w, as md5 files leave w out"""
    candidates = [
        (1 + m[0][0] - m[1][1] - m[2][2], m[1][0] + m[0][1], m[0][2] + m[2][0], m[2][1] - m[1][2]),
        (m[1][0] + m[0][1], 1 - m[0][0] + m[1][1] - m[2][2], m[2][1] + m[1][2], m[0][2] - m[2][0]),
        (m[0][2] + m[2][0], m[2][1] + m[1][2], 1 - m[0][0] - m[1][1] + m[2][2], m[1][0] - m[0][1]),
        (m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1], 1 + m[0][0] + m[1][1] + m[2][2]),
    ]
    q = max(candidates, key=lambda c: sum(v * v for v in c))
    length = math.sqrt(sum(v * v for v in q)) * (-1 if q[3] > 0 else 1)
    return tuple(v / length for v in q[:3])


def pose():
    base, hierarchy = [], []
    for name, parent, position, axes in JOINTS:
        if parent >= 0:
            _, _, origin, parent_axes = JOINTS[parent]
            offset = [position[i] - origin[i] for i in range(3)]
            position = tuple(sum(parent_axes[k][i] * offset[k] for k in range(3)) for i in range(3))
            axes = transposed_times(parent_axes, axes)
        hierarchy.append('\t"%s"\t%d 0 0' % (name, parent))
        base.append("\t( %.6f %.6f %.6f ) ( %.8f %.8f %.8f )" % (tuple(position) + quaternion(axes)))
    return """MD5Version 10
commandline ""

numFrames 1
numJoints %d
frameRate 24
numAnimatedComponents 0

hierarchy {
%s
}

bounds {
	( -100 -68 -12 ) ( 92 68 108 )
}

baseframe {
%s
}

frame 0 {
}
""" % (len(JOINTS), "\n".join(hierarchy), "\n".join(base))


DEF = """// Drivable vehicles, see docs/Vehicles.md for all keys

model vehicle_rover {
	mesh					models/md5/cinematics/commoutside/rover.md5mesh
	anim af_pose			models/md5/vehicles/rover/af_pose.md5anim
}

entityDef vehicle_rover {
	"editor_color"			"1 .5 0"
	"editor_mins"			"-97 -64 0"
	"editor_maxs"			"89 64 104"
	"editor_usage"			"The Mars rover. Look at it and press attack to drive."
	"editor_rotatable"		"1"

	"spawnclass"			"idAFEntity_VehicleSimple"
	"model"					"vehicle_rover"
	"articulatedFigure"		"vehicle_rover"

	"drivable"				"1"
	"eyesOffset"			"52 0 78"
	"exitSize"				"97 64 0"
	"chaseDistance"			"300"
	"chaseHeight"			"70"

	// speeds in units per second, a running marine makes 220
	"topSpeed"				"800"
	"acceleration"			"340"
	"brakes"				"620"
	"steerAngle"			"32"
	"steerSpeed"			"2.2"
	"grip"					"1.1"
	"maxTilt"				"48"

	"wheelJointFrontLeft"	"LftFrontWheel"
	"wheelJointFrontRight"	"RtFrontWheel"
	"wheelJointRearLeft"	"LftRearWheel"
	"wheelJointRearRight"	"RtRearWheel"
	"wheelRadius"			"23"
	"wheelWidth"			"30"
	"wheelInset"			"17"
	"suspensionUp"			"16"
	"suspensionDown"		"12"
	"springFrequency"		"1.5"
	"springDamping"			"0.55"
	// only without Jolt
	"suspensionKCompress"	"1800"
	"suspensionDamping"		"400"
	"tireFriction"			"3000000"

	"def_headlight1"		"vehicle_rover_headlight"
	"headlight1"			"92 28 46"
	"def_headlight2"		"vehicle_rover_headlight"
	"headlight2"			"92 -28 46"

	"driverDamage"			"0.4"
	"def_run_over"			"damage_vehicle"
	"runOverSpeed"			"300"
	"smoke_vehicle_dust"	"vehicle_dust.prt"

	"snd_engine"			"caverns2_generator"
	"engineVolumeIdle"		"-14"
	"engineVolume"			"-3"
}

entityDef vehicle_rover_headlight {
	"inherit"				"light"
	"texture"				"lights/headlights"
	"_color"				"0.95 0.9 0.8"
	"light_target"			"1100 0 -90"
	"light_right"			"0 -330 0"
	"light_up"				"0 0 230"
	"light_start"			"24 0 -2"
	"light_end"				"1100 0 -90"
}

entityDef damage_vehicle {
	"damage"				"110"
	"knockback"				"180"
	"kickDir"				"1 0 0"
	"gib"					"1"
}
"""

PARTICLES = """particle vehicle_dust {
	{
		count				5
		material			textures/particles/dust
		time				1.600
		cycles				1.000
		bunching			0.300
		distribution		rect 10.000 10.000 2.000
		direction			cone 40.000
		orientation			view
		speed				 "34.000"  to "10.000"
		size				 "12.000"  to "52.000"
		aspect				 "1.000"
		rotation				 "40.000"  to "70.000"
		randomDistribution	1
		fadeIn				0.080
		fadeOut				0.700
		color 				0.340 0.240 0.180 0.300
		fadeColor 			0.000 0.000 0.000 0.000
		offset 				0.000 0.000 4.000
		gravity 			world -6.000
	}
}
"""

FIGURE = """articulatedFigure vehicle_rover {

settings {
	model "vehicle_rover"
	skin ""
	friction 0.0005, 0.0005, 0.3, 0
	suspendSpeed 20, 30, 40, 60
	noMoveTime 1
	noMoveTranslation 4
	noMoveRotation 4
	maxMoveTime -1
	totalMass -1
	contents solid
	clipMask solid, body, corpse
	selfCollision 0
}

// The box ends below the cabin: the middle of the box is the middle of its weight, and one that sits any higher tips
// over in curves.
body "hull" {
	joint "origin"
	mod orientation
	model box( ( -90, -44, -27 ), ( 90, 44, 27 ) )
	origin ( -4, 0, 49 )
	density 0.0018
	friction 0.0005, 0.0005, 0.3
	contents solid
	clipMask solid, body, corpse
	selfCollision 0
	containedJoints "*origin"
}

}
"""

# ---- the test level: a bowl of sand and rock on Mars ----

HALF = 3072
STEP = 128
SKY = 1536
SAND, ROCK, METAL, SKYBOX, CAULK = ("textures/rock/skysandnew", "textures/rock/sharprock", "textures/base_floor/a_diafloor_1_fin",
                                    "textures/skies/desert", "textures/common/caulk")


def smooth(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def ground(x, y):
    """height of the terrain"""
    edge = max(abs(x), abs(y))
    out = smooth((math.hypot(x, y) - 700) / 600)
    z = out * (34 * math.sin(x / 310.0 + 0.6) * math.cos(y / 260.0) + 12 * math.sin((x + 2 * y) / 170.0))
    z += 300 * smooth(1.25 - math.hypot(x + 1500, y - 1350) / 900)  # a hill with a round top
    z -= 110 * smooth(1.2 - math.hypot(x - 1500, y - 1500) / 700)  # a crater
    z += 700 * smooth((edge - 2350) / 700) + 60 * smooth((edge - 2250) / 300) * math.sin(x / 90.0) * math.sin(y / 110.0)
    return z


class Map:
    def __init__(self):
        self.brushes, self.entities = [], []

    def brush(self, planes):
        lines = ["{", "brushDef3", "{"]
        for (n, point), material in planes:
            length = math.sqrt(sum(v * v for v in n))
            n = [v / length for v in n]
            d = -sum(a * b for a, b in zip(n, point))
            lines.append('( %.6f %.6f %.6f %.4f ) ( ( 0.0078125 0 0 ) ( 0 0.0078125 0 ) ) "%s" 0 0 0' % (*n, d, material))
        self.brushes.append("\n".join(lines + ["}", "}"]))

    def box(self, lo, hi, material, bottom=CAULK):
        self.brush([(((1, 0, 0), hi), material), (((-1, 0, 0), lo), material), (((0, 1, 0), hi), material),
                    (((0, -1, 0), lo), material), (((0, 0, 1), hi), material), (((0, 0, -1), lo), bottom)])

    def ramp(self, x, y, z, length, width, height, material):
        """rises towards +x"""
        lo, hi = (x, y - width / 2, z), (x + length, y + width / 2, z + height)
        self.brush([(((1, 0, 0), hi), material), (((0, 1, 0), hi), material), (((0, -1, 0), lo), material),
                    (((-height, 0, length), lo), material), (((0, 0, -1), lo), material)])

    def terrain(self):
        cells = 16
        for px in range(-HALF, HALF, cells * STEP):
            for py in range(-HALF, HALF, cells * STEP):
                rows = []
                for i in range(cells + 1):
                    row = []
                    for j in range(cells + 1):
                        x, y = px + i * STEP, py + j * STEP
                        row.append("( %d %d %.2f %.4f %.4f )" % (x, y, ground(x, y), x / 384.0, y / 384.0))
                    rows.append("( " + " ".join(row) + " )")
                material = SAND
                self.brushes.append('{\npatchDef3\n{\n"%s"\n( %d %d 2 2 0 0 0 )\n(\n%s\n)\n}\n}' % (
                    material, cells + 1, cells + 1, "\n".join(rows)))

    def entity(self, classname, **keys):
        self.entities.append({"classname": classname, "name": "%s_%d" % (classname, len(self.entities) + 1),
                              **{k: str(v) for k, v in keys.items()}})

    def standing(self, classname, x, y, up=1, **keys):
        self.entity(classname, origin="%d %d %.1f" % (x, y, ground(x, y) + up), **keys)

    def text(self):
        out = ["Version 2", "// entity 0", "{", '"classname" "worldspawn"', '"name" "world"', '"spawnflags" "0"']
        for i, b in enumerate(self.brushes):
            out += ["// primitive %d" % i, b]
        out.append("}")
        for i, e in enumerate(self.entities):
            out += ["// entity %d" % (i + 1), "{"] + ['"%s" "%s"' % kv for kv in e.items()] + ["}"]
        return "\n".join(out) + "\n"


def level():
    m = Map()
    rnd = random.Random(5)
    low, wall = -400, 32
    for axis in (0, 1):
        for side in (-1, 1):
            lo, hi = [-HALF - wall] * 2 + [low], [HALF + wall] * 2 + [SKY]
            lo[axis], hi[axis] = sorted((side * HALF, side * (HALF + wall)))
            m.box(lo, hi, SKYBOX, SKYBOX)
    m.box((-HALF, -HALF, SKY), (HALF, HALF, SKY + wall), SKYBOX, SKYBOX)
    m.box((-HALF, -HALF, low - wall), (HALF, HALF, low), CAULK)
    m.terrain()

    # a jump, a bank of bumps and two gates
    m.ramp(700, -500, ground(900, -500) - 40, 420, 320, 150, METAL)
    for i in range(7):
        x = -420 - i * 110
        m.ramp(x, -620, -20, 40, 360, 30, METAL)
        m.box((x + 40, -800, -20), (x + 60, -440, 10), METAL)
    for y in (-200, 200):
        m.box((-1500, y - 28, -80), (-1444, y + 28, 260), ROCK)
    m.box((-1500, -228, 260), (-1444, 228, 316), ROCK)

    m.entity("info_player_start", origin="-40 -190 9", angle="70")
    m.entity("vehicle_rover", origin="0 0 6", angle="0")
    for i in range(10):
        a = i * 1.1
        m.standing(rnd.choice(("moveable_barrel1", "moveable_barrel2")), 1250 + 60 * math.cos(a) * (1 + i % 3), 250 + 60 * math.sin(a) * (1 + i % 3))
    for row in range(4):
        for i in range(4 - row):
            m.entity("moveable_metalbox1", origin="%d %d %.1f" % (650, 640 + i * 44 + row * 22, ground(650, 700) + 2 + row * 36))
    for i in range(8):
        m.standing("moveable_cone", -300 + i * 200, 420 if i % 2 else 330)
    for i, kind in enumerate(("monster_zombie_maint", "monster_zombie_maint_bald", "monster_zombie_labcoat", "monster_zombie_maint", "monster_zombie_labcoat", "monster_imp")):
        m.standing(kind, 1900 + 70 * (i % 3), -150 + 110 * i, angle="180")

    m.entity("light", origin="0 0 700", light_radius="4600 4600 1700", light_center="2300 1500 1500", parallel="1",
             texture="lights/squarelight1", _color="0.78 0.47 0.30")
    m.entity("light", origin="0 0 700", light_radius="4600 4600 1700", texture="lights/ambientlight", _color="0.05 0.035 0.03", noshadows="1")
    return m.text()


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    files = {
        "def/vehicles.def": DEF,
        "af/vehicle_rover.af": FIGURE,
        "particles/vehicles.prt": PARTICLES,
        "models/md5/vehicles/rover/af_pose.md5anim": pose(),
        "maps/test/vehicles.map": level(),
    }
    for name, text in files.items():
        path = os.path.join(sys.argv[1], name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", newline="\n") as f:
            f.write(text)


if __name__ == "__main__":
    main()

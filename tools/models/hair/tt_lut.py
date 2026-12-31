# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the table STRAND_TT in neo/renderer/Vulkan/shaders/hair_strands.glsl.

	tt_lut.py            prints the table, paste it over the one in the shader

Light that goes straight through a hair leaves it in a lobe around the far side. How wide that lobe is depends on how
rough the hair is around its axis and on how steeply the light runs along it, and working it out means adding up the light
of every path across the width of the hair. Tafuri, "Strand-based Hair Rendering in Frostbite" (SIGGRAPH 2019) does that
ahead of time and keeps a Gaussian for every roughness and angle. This is the same: the sum is the one of Chiang et al.,
"A Practical and Controllable Hair and Fur Model for Production Path Tracing" (2016), with the logistic lobe of that paper
and d'Eon's change of the refraction for light that runs along the hair. Written from the formulas in the papers.

Each entry is ( peak, sharpness ) of  peak * exp( -sharpness * x * x ),  x the angle to the far side. The sharpness is the
one that lets the lobe hold all the light, so no hair gets brighter or darker by the fit.
"""
import math

ETA = 1.55
SIZE = 8				# both ways; the shader has the same number
ROUGH = (0.05, 1.0)		# around the axis, first and last column
COS = (0.05, 1.0)		# cosine of the angle along the hair, first and last row

def logistic(x, s):
	"""the lobe of Chiang et al., cut off at half a turn and holding all of its light"""
	x = abs(x)
	e = math.exp(-x/s)
	whole = 1.0/(1.0+math.exp(-math.pi/s)) - 1.0/(1.0+math.exp(math.pi/s))
	return e/(s*(1.0+e)**2)/whole

def lobe(rough, cos_theta, x, steps=400):
	"""how much of the light leaves at the angle x to the far side"""
	s = 0.626657*(0.265*rough + 1.194*rough**2 + 5.372*rough**22)
	sin_theta = math.sqrt(max(1.0-cos_theta*cos_theta, 0.0))
	eta = math.sqrt(ETA*ETA - sin_theta*sin_theta)/cos_theta
	total = 0.0
	for i in range(steps):
		h = -1.0 + (i+0.5)*2.0/steps
		# the far side is half a turn away, the path leaves this far from it
		off = 2.0*math.asin(max(-1.0, min(1.0, h/eta))) - 2.0*math.asin(h)
		d = x - off
		while d > math.pi: d -= 2.0*math.pi
		while d < -math.pi: d += 2.0*math.pi
		total += logistic(d, s)
	return total/steps

def sharpness(peak):
	"""of the Gaussian with this peak that holds all the light within half a turn"""
	if peak <= 1.0/(2.0*math.pi):
		return 0.0
	held = lambda b: peak*math.sqrt(math.pi/b)*math.erf(math.pi*math.sqrt(b))
	lo, hi = 1e-6, 1e6
	for _ in range(80):
		mid = math.sqrt(lo*hi)
		if held(mid) > 1.0: lo = mid
		else: hi = mid
	return math.sqrt(lo*hi)

def table():
	rows = []
	for j in range(SIZE):
		cos_theta = COS[0] + (COS[1]-COS[0])*j/(SIZE-1)
		row = []
		for i in range(SIZE):
			rough = ROUGH[0] + (ROUGH[1]-ROUGH[0])*i/(SIZE-1)
			# the middle of the lobe is a little flat and noisy for smooth hair: the mean over a narrow band
			band = [lobe(rough, cos_theta, x*0.01) for x in range(-3, 4)]
			peak = sum(band)/len(band)
			row.append((peak, sharpness(peak)))
		rows.append(row)
	return rows

if __name__ == '__main__':
	print('// made by tools/models/hair/tt_lut.py: ( peak, sharpness ), across: roughness %.2f..%.2f, down: cosine %.2f..%.2f' % (ROUGH+COS))
	print('const vec2 STRAND_TT[%d] = vec2[](' % (SIZE*SIZE))
	rows = table()
	for j, row in enumerate(rows):
		print('\t' + ', '.join('vec2( %.4f, %.4f )' % e for e in row) + (',' if j < SIZE-1 else ''))
	print(');')

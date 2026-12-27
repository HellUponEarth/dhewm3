#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws the pictures of the blood that gets carried around, and packs them for the game.

    python3 tracks.py OUT.pk4 [--preview PICTURE.png]

Boot prints and claw prints in four stages from soaked to nearly dry, smears of what drags itself along the floor, and
the splashes on the player's gun and hands. The game code that uses them is neo/game/BloodTracks.cpp; without the pack it
leaves no tracks.

Everything here is made up from noise and simple shapes, so the pack holds nothing of the game's own files. Needs numpy,
scipy and pillow. Copy the pack to DOOM 3/base, next to zz_d3remaster_gore.pk4.

Each picture is a height map of the blood, 1 = 2 mm. Out of it come the two images a liquid decal wants: how thick the
blood is (rgb) and how much of the surface it covers (alpha), and the normal map. The look of the blood itself, the dark
mirroring red, is not decided here: the renderer gives it to every material with decalTransmittance, so tracks always
match the pools they come from.
"""
import argparse
import io
import zipfile

import numpy as np
from PIL import Image
from scipy import ndimage

DIR = 'textures/d3remaster/gore/tracks/'
STAGES = 4


def noise(rng, shape, scale, stretch=1.0):
	"""smooth noise, 0..1 with an even spread; stretch > 1 draws it out along the picture's height"""
	n = ndimage.gaussian_filter(rng.standard_normal(shape), (scale * stretch, scale), mode='wrap')
	order = n.ravel().argsort().argsort().reshape(shape)
	return order / (n.size - 1.0)


def step(x, a, b):
	t = np.clip((x - a) / (b - a), 0, 1)
	return t * t * (3 - 2 * t)


def grid(w, h):
	"""x across from -0.5 to 0.5, y down from 0 (toe, or the way ahead) to 1"""
	y, x = np.mgrid[0:h, 0:w]
	return (x + 0.5) / w - 0.5, (y + 0.5) / h


def wear(rng, shape, height, stage):
	"""Takes blood off a print: a foot that is running dry only leaves it where the pressure was, in patches."""
	if stage == 0:
		return height * (0.75 + 0.25 * noise(rng, shape, 9))
	keep = (0.86, 0.6, 0.36)[stage - 1]
	patches = 0.65 * noise(rng, shape, 16) + 0.35 * noise(rng, shape, 3)
	return height * step(patches, 1.0 - keep - 0.12, 1.0 - keep + 0.12) * (0.75, 0.5, 0.34)[stage - 1]


def boot(rng, stage, w=256, h=512):
	"""the sole of a left boot"""
	x, y = grid(w, h)
	inner = x + 0.03 * np.sin(y * np.pi)							# a foot is bent a little
	width = np.interp(y, [0.03, 0.07, 0.15, 0.28, 0.40, 0.55, 0.66, 0.80, 0.91, 0.96],
		[0.0, 0.15, 0.27, 0.325, 0.30, 0.215, 0.22, 0.255, 0.18, 0.0])
	edge = width - np.abs(inner)
	sole = step(edge, 0.0, 0.02)
	gap = step(np.abs(y - 0.615), 0.016, 0.028)						# between the sole and the heel
	# lugs: bars that point ahead in the middle, blocks along the rim
	bars = np.abs(((y * 13.0 + np.abs(inner) * 3.4) % 1.0) - 0.5)
	lugs = step(bars, 0.10, 0.17) * step(np.abs(inner), 0.012, 0.028)
	rim = step(np.abs(((y * 15.0) % 1.0) - 0.5), 0.07, 0.13)
	tread = np.where(edge < 0.075, rim, lugs * step(edge, 0.075, 0.09))
	film = (0.34, 0.12, 0.0, 0.0)[stage] * noise(rng, x.shape, 6)	# squeezed into the grooves
	height = sole * np.maximum(tread * gap, film)
	height = ndimage.gaussian_filter(height, 1.6)
	height = wear(rng, x.shape, height, stage)
	if stage == 0:
		height = np.maximum(height, 0.8 * spatter(rng, w, h, 14, 0.010, lambda: (rng.uniform(-0.42, 0.42), rng.uniform(0.02, 0.5))))
	return height


def claw(rng, stage, w=256, h=512):
	"""three toes with claws and the ball of the foot"""
	x, y = grid(w, h)
	field = np.zeros_like(x)

	def pad(cx, cy, rx, ry, turn=0.0):
		c, s = np.cos(turn), np.sin(turn)
		dx, dy = x - cx, (y - cy) * h / w
		return np.exp(-(((dx * c + dy * s) / rx) ** 2 + ((-dx * s + dy * c) / ry) ** 2) * 1.2)

	field += 1.0 * pad(0.0, 0.62, 0.21, 0.26)
	field += 0.7 * pad(0.02, 0.84, 0.11, 0.18)
	for cx, cy, turn in ((-0.27, 0.36, -0.42), (0.0, 0.27, 0.0), (0.27, 0.36, 0.42)):
		field += pad(cx * 0.86, cy + 0.02, 0.085, 0.22, turn)
		field += 0.95 * pad(cx * 1.28, cy - 0.155, 0.032, 0.13, turn)
	field += 0.16 * (noise(rng, x.shape, 7) - 0.5)
	height = step(field, 0.38, 0.62) * (0.55 + 0.45 * noise(rng, x.shape, 5, 2.0))
	return wear(rng, x.shape, height, stage)


def smear(rng, thin, w=256, h=512):
	"""A body was dragged over the floor. Ends softly at both ends, because the pieces of a long smear overlap."""
	x, y = grid(w, h)
	x = x + 0.10 * (noise(rng, x.shape, 45, 2.5) - 0.5) + 0.012 * (noise(rng, x.shape, 8, 4.0) - 0.5)
	fine, broad = noise(rng, x.shape, 1.6, 26.0), noise(rng, x.shape, 10, 12.0)
	streaks = 0.45 * fine + 0.55 * broad
	dry = 0.60 if thin else 0.20
	# drier towards the sides: the weight lies in the middle
	covered = step(streaks + 0.55 * (0.45 - np.abs(x) * 2.0), dry, dry + 0.20) * step(0.47 - np.abs(x), 0.0, 0.08)
	height = covered * ((0.22 if thin else 0.40) + 0.5 * broad * (0.4 if thin else 1.0))
	# each streak begins and ends at a place of its own
	starts, stops = noise(rng, (1, w), 4)[0], noise(rng, (1, w), 4)[0]
	ends = step(y - 0.26 * starts, 0.01, 0.16) * step(1.0 - y - 0.26 * stops, 0.01, 0.16)
	return height * step(ends - 0.35 * (1.0 - fine), 0.0, 0.5)


def spatter(rng, w, h, count, size, place, long=0.0):
	"""drops that hit a surface, some of them at an angle"""
	x, y = grid(w, h)
	aspect = h / w
	out = np.zeros_like(x)
	for _ in range(count):
		cx, cy = place()
		r = size * rng.uniform(0.35, 1.0) ** 1.6
		turn = rng.uniform(0, 2 * np.pi)
		c, s = np.cos(turn), np.sin(turn)
		dx, dy = x - cx, (y - cy) * aspect
		a, b = dx * c + dy * s, -dx * s + dy * c
		stretch = 1.0 + long * rng.uniform(0, 1)
		d = np.sqrt((a / (r * stretch)) ** 2 + (b / r) ** 2)
		out = np.maximum(out, step(1.0 - d, -0.12, 0.35))
	return out


def splash(rng, kind, w=256, h=256):
	"""blood on the gun: 0 and 1 one big drop with its spray, 2 fine spray, 3 a drop that ran down"""
	x, y = grid(w, h)
	y0 = 0.5 if kind != 3 else 0.24

	def around(spread):
		def place():
			r, a = min(abs(rng.normal(0, spread)), 0.44), rng.uniform(0, 2 * np.pi)
			return r * np.cos(a), min(max(y0 + r * np.sin(a), 0.05), 0.95)
		return place

	if kind == 2:
		return spatter(rng, w, h, 75, 0.028, around(0.20), 1.5)
	out = 0.9 * spatter(rng, w, h, 26, 0.026, around(0.24), 2.0)
	a = np.arctan2(y - y0, x)
	r = np.hypot(x, y - y0)
	arms = sum(rng.uniform(0.3, 1.0) * np.cos(k * a + rng.uniform(0, 6.3)) for k in (3, 5, 8, 11)) / 4.0
	out = np.maximum(out, step(0.13 * (1.0 + 0.55 * arms) - r, -0.012, 0.02))
	if kind == 3:
		for cx, end, wide in ((-0.05, 0.93, 0.021), (0.055, 0.68, 0.016)):
			way = cx + 0.014 * np.sin(y * 17.0 + cx * 90.0)
			run = step(wide * (0.75 + 0.6 * step(y, end - 0.12, end - 0.02)) - np.abs(x - way), -0.006, 0.008)
			out = np.maximum(out, run * (y > y0) * step(end - y, 0.0, 0.03))
	return out * (0.7 + 0.3 * noise(rng, x.shape, 10))


def images(height, strength):
	"""thickness + coverage, and the normal map (green down, as the engine reads it)"""
	height = np.clip(height, 0, 1)
	for edge in (height[0], height[-1], height[:, 0], height[:, -1]):
		edge[:] = 0													# clamped: a line at the rim would show
	cover = step(height, 0.03, 0.30)
	rgba = np.dstack([height] * 3 + [cover])
	smooth = ndimage.gaussian_filter(height, 1.2)
	dy, dx = np.gradient(smooth)
	n = np.dstack([-dx * strength, -dy * strength, np.ones_like(dx)])
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	return (rgba * 255 + 0.5).astype(np.uint8), ((n * 0.5 + 0.5) * 255 + 0.5).astype(np.uint8)


def material(name, picture, green, roughness, info):
	return '\n'.join([
		'd3remaster/gore/%stracks/%s' % ('green/' if green else '', name), '{',
		'\tqer_editorimage %s%s_d.tga' % (DIR, picture),
		'\tnonsolid', '\tnoimpact', '\tDECAL_MACRO', '\tnoShadows',
		'\tdecalInfo %s ( 1 1 1 1 ) ( 0 0 0 0 )' % info,
		'\tpbrParms %g 0' % roughness,
		'\tdecalTransmittance %s 1.0' % ('0.005 0.644 0.003' if green else '0.644 0.003 0.005'),
		'\tdecalThickness 2.0',
		'\t{', '\t\tblend diffusemap', '\t\tmap %s%s_d.tga clamp' % (DIR, picture), '\t\tvertexColor', '\t}',
		'\t{', '\t\tblend bumpmap', '\t\tmap %s%s_n.tga clamp' % (DIR, picture), '\t}',
		'\t{', '\t\tblend specularmap', '\t\tmap _white', '\t\tred 0.022', '\t\tgreen 0.022', '\t\tblue 0.022', '\t}',
		'}', ''])


def main():
	parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
	parser.add_argument('out')
	parser.add_argument('--preview')
	args = parser.parse_args()

	FLOOR, GUN = '600 10', '45 15'		# seconds it stays, seconds it takes to go
	pictures = []						# name, height map, roughness, times
	for i in range(STAGES):
		pictures.append(('boot%d' % (i + 1), boot(np.random.default_rng(10 + i), i), 0.10, FLOOR))
	for i in range(STAGES):
		pictures.append(('claw%d' % (i + 1), claw(np.random.default_rng(20 + i), i), 0.10, FLOOR))
	for i in range(3):
		pictures.append(('smear%d' % (i + 1), smear(np.random.default_rng(30 + i), False), 0.10, FLOOR))
	for i in range(2):
		pictures.append(('smear_thin%d' % (i + 1), smear(np.random.default_rng(40 + i), True), 0.12, FLOOR))
	for i in range(4):
		pictures.append(('gun%d' % (i + 1), splash(np.random.default_rng(50 + i), i), 0.06, GUN))

	text = ['// Blood that is carried around: prints, smears, splashes on the gun. Made by tools/d3r/tracks.py, our own art:',
		'// CC BY-NC-SA 4.0. The colors are the ones of zz_d3remaster_gore.mtr.', '']
	with zipfile.ZipFile(args.out, 'w', zipfile.ZIP_DEFLATED) as pack:
		def add(name, data):
			info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))		# the same input gives the same file
			info.compress_type = zipfile.ZIP_DEFLATED
			pack.writestr(info, data)

		sheet = []
		for name, height, roughness, info in pictures:
			rgba, normal = images(height, 6.0)
			for suffix, pixels in (('_d', rgba), ('_n', normal)):
				data = io.BytesIO()
				Image.fromarray(pixels).save(data, 'TGA')
				add(DIR + name + suffix + '.tga', data.getvalue())
			for green in (False, True):
				text.append(material(name, name, green, roughness, info))
			sheet.append(rgba)
		add('materials/zz_d3remaster_tracks.mtr', '\n'.join(text))

	if args.preview:
		out = Image.new('RGB', (len(sheet) * 136, 264), (88, 84, 78))
		for i, rgba in enumerate(sheet):
			picture = Image.fromarray(rgba)
			color = np.array(picture).astype(float)
			dark = np.dstack([70 - 40 * color[..., 0] / 255, *[3 + 0 * color[..., 0]] * 2, color[..., 3]]).astype(np.uint8)
			picture = Image.fromarray(dark).resize((128, 128 * rgba.shape[0] // rgba.shape[1]), Image.LANCZOS)
			out.paste(picture, (i * 136 + 4, 4), picture)
		out.save(args.preview)


if __name__ == '__main__':
	main()

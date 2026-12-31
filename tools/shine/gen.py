#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""gen.py DIR: a test room for brushed metal, lacquer and cloth (DIR/base/...). Room x 0..640, y -240..240, z 0..200.
Six balls on plates in a row, in pairs of the same material without and with its kind of shine:
steel | brushed steel | red paint | lacquered red paint | blue cloth without sheen | blue cloth."""
import math, os, struct, sys
D = sys.argv[1] + '/base/'
for d in ( 'maps', 'materials', 'textures', 'shine', 'guis' ): os.makedirs( D + d, exist_ok=True )

def cross( a, b ): return ( a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] )
def sub( a, b ): return tuple( a[i] - b[i] for i in range( 3 ) )
def dot( a, b ): return sum( a[i] * b[i] for i in range( 3 ) )

def clockwise( v, tris ):
	"""Doom 3's front side is clockwise: turn the triangles that aren't, seen against their normal"""
	idx = []
	for a, b, c in tris:
		n = v[a][5:8]
		idx += [ a, c, b ] if dot( cross( sub( v[b][:3], v[a][:3] ), sub( v[c][:3], v[a][:3] ) ), n ) > 0 else [ a, b, c ]
	return idx

def quad( ps, n, st ):
	"""four corners in order, one normal, texture coordinates"""
	v = [ tuple( p ) + tuple( t ) + tuple( n ) for p, t in zip( ps, st ) ]
	return v, clockwise( v, [ ( 0, 1, 2 ), ( 0, 2, 3 ) ] )

def ball( c, r, rings=24, segs=48 ):
	"""s runs around the ball, so brushing along s is that of a ball turned on a lathe"""
	v = []; tris = []
	for i in range( rings + 1 ):
		a = math.pi * i / rings
		for j in range( segs + 1 ):
			b = 2 * math.pi * j / segs
			n = ( math.sin( a ) * math.cos( b ), math.sin( a ) * math.sin( b ), math.cos( a ) )
			v.append( ( c[0] + r * n[0], c[1] + r * n[1], c[2] + r * n[2], 4.0 * j / segs, 2.0 * i / rings ) + n )
	for i in range( rings ):
		for j in range( segs ):
			p = i * ( segs + 1 ) + j
			if i > 0: tris.append( ( p, p + 1, p + segs + 2 ) )
			if i < rings - 1: tris.append( ( p, p + segs + 2, p + segs + 1 ) )
	return v, clockwise( v, tris )

def plate( c, w ):
	"""lies flat, tilted a little towards the camera at x = 0; s runs along y"""
	x0, x1, y0, y1, z0, z1 = c[0] - w, c[0] + w, c[1] - w, c[1] + w, c[2], c[2] + 10
	n = ( -10.0, 0.0, 2.0 * w ); l = math.sqrt( dot( n, n ) ); n = tuple( k / l for k in n )
	return quad( [ ( x0, y0, z0 ), ( x0, y1, z0 ), ( x1, y1, z1 ), ( x1, y0, z1 ) ], n, [ ( 0, 0 ), ( 1, 0 ), ( 1, 1 ), ( 0, 1 ) ] )

def surface( material, parts ):
	v = []; idx = []
	for pv, pi in parts:
		idx += [ i + len( v ) for i in pi ]; v += pv
	s = '{ "%s" %d %d\n' % ( material, len( v ), len( idx ) )
	s += ''.join( '( %g %g %g %g %g %g %g %g )\n' % p for p in v )
	return s + ' '.join( map( str, idx ) ) + '\n}\n'

X, Y, Z = 640, 240, 200
def room( which ):
	P = [ ( x, y, z ) for z in ( 0, Z ) for y in ( -Y, Y ) for x in ( 0, X ) ]
	F = [ ( ( 0, 1, 3, 2 ), ( 0, 0, 1 ) ), ( ( 4, 5, 7, 6 ), ( 0, 0, -1 ) ), ( ( 0, 1, 5, 4 ), ( 0, 1, 0 ) ),
		( ( 2, 3, 7, 6 ), ( 0, -1, 0 ) ), ( ( 0, 2, 6, 4 ), ( 1, 0, 0 ) ), ( ( 1, 3, 7, 5 ), ( -1, 0, 0 ) ) ]
	out = []
	for k in which:
		f, n = F[k]; ps = [ P[i] for i in f ]
		out.append( quad( ps, n, [ [ p[i] / 64.0 for i in range( 3 ) if n[i] == 0 ] for p in ps ] ) )
	return out

KINDS = ( 'steel', 'steel_brushed', 'paint', 'paint_lacquer', 'weave', 'weave_cloth' )
o = 'mapProcFile003\n'
o += 'model { "_area0" %d\n' % ( 2 + len( KINDS ) ) + surface( 'test/floor', room( ( 0, ) ) ) + surface( 'test/wall', room( ( 1, 2, 3, 4, 5 ) ) )
for i, k in enumerate( KINDS ):
	y = -175 + 70 * i
	o += surface( 'test/' + k, [ ball( ( 300, y, 62 ), 26 ), plate( ( 240, y, 20 ), 26 ) ] )
o += '}\ninterAreaPortals { 1 0 }\n'
o += 'nodes { 6\n( 1 0 0 0 ) 1 0\n( -1 0 0 %d ) 2 0\n( 0 1 0 %d ) 3 0\n( 0 -1 0 %d ) 4 0\n( 0 0 1 0 ) 5 0\n( 0 0 -1 %d ) -1 0\n}\n' % ( X, Y, Y, Z )
open( D + 'maps/t.proc', 'w' ).write( o )
open( D + 'maps/t.map', 'w' ).write( 'Version 2\n{\n"classname" "worldspawn"\n}\n' )
open( D + 'default.cfg', 'w' ).write( '\n' )
# the session draws its message box while a level loads, whether there is one or not
open( D + 'guis/msg.gui', 'w' ).write( 'windowDef Desktop {\n\trect 0, 0, 640, 480\n}\n' )

def tga( n, f, s=64, alpha=False ):
	d = bytearray( struct.pack( '<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, s, s, 24, 0x20 ) )
	for y in range( s ):
		for x in range( s ): r, g, b = f( x, y ); d += bytes( ( b, g, r ) )
	open( D + 'textures/' + n + '.tga', 'wb' ).write( d )
tga( 'wall', lambda x, y: ( 90, 85, 80 ) if ( x // 32 + y // 32 ) & 1 else ( 70, 68, 66 ) )
tga( 'floor', lambda x, y: ( 60, 60, 64 ) if ( x // 32 + y // 32 ) & 1 else ( 46, 46, 50 ) )
tga( 'flat', lambda x, y: ( 128, 128, 255 ) )
tga( 'spec', lambda x, y: ( 40, 40, 40 ) )
tga( 'steel', lambda x, y: ( 150, 152, 156 ) )
tga( 'red', lambda x, y: ( 140, 22, 18 ) )
tga( 'blue', lambda x, y: ( 28, 44, 96 ) )
# occlusion, roughness, metalness: the left half is the material, the right half shows what a map takes away:
# rusted steel (rough, no metal), paint chipped to the metal, a metal buckle on the cloth
tga( 'orm_steel', lambda x, y: ( 255, 90, 255 ) if x < 48 else ( 255, 240, 0 ) )
tga( 'orm_paint', lambda x, y: ( 255, 150, 0 ) if x < 48 else ( 255, 100, 255 ) )
tga( 'orm_weave', lambda x, y: ( 255, 215, 0 ) if x < 48 else ( 255, 90, 255 ) )
m = ''
def mat( name, tex, extra ):
	return 'test/%s\n{\n\tbumpmap textures/flat.tga\n\tdiffusemap textures/%s.tga\n\tspecularmap textures/spec.tga\n\t%s\n}\n' % ( name, tex, extra )
m += mat( 'wall', 'wall', 'pbrParms 0.85 0' ) + mat( 'floor', 'floor', 'pbrParms 0.7 0' )
BRUSH = os.environ.get( 'BRUSH', 'shine brushed 1 0' )
m += mat( 'steel', 'steel', 'pbrMap textures/orm_steel.tga\n\tshine none' ) + mat( 'steel_brushed', 'steel', 'pbrMap textures/orm_steel.tga\n\t' + BRUSH )
m += mat( 'paint', 'red', 'pbrMap textures/orm_paint.tga\n\tshine none' ) + mat( 'paint_lacquer', 'red', 'pbrMap textures/orm_paint.tga\n\tshine lacquer 1 0.1' )
# the last one has no keyword: the list in shine/test.txt names it
m += mat( 'weave', 'blue', 'pbrMap textures/orm_weave.tga\n\tshine none' ) + mat( 'weave_cloth', 'blue', 'pbrMap textures/orm_weave.tga' )
m += '_default\n{\n\t{\n\t\tblend blend\n\t\tmap _white\n\t}\n}\n_white\n{\n\t{\n\t\tblend blend\n\t\tmap _white\n\t}\n}\n'
for l in ( 'defaultPointLight', 'test_plain' ):
	m += 'lights/%s\n{\n\t{\n\t\tforceHighQuality\n\t\tmap _white\n\t\tcolored\n\t\tzeroClamp\n\t}\n}\n' % l
open( D + 'materials/t.mtr', 'w' ).write( m )
open( D + 'shine/test.txt', 'w' ).write( '// kind, material name, numbers\ncloth "test/*_cloth" %s\n' % os.environ.get( 'CLOTH', '0.6 0.5' ) )

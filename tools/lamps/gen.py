#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""gen.py DIR: a test room for lamp shapes and profiles (DIR/base/...). Room x 0..640, y -240..240, z 0..200."""
import os, struct, sys
D = sys.argv[1] + '/base/'
for d in ( 'maps', 'materials', 'textures', 'lamps' ): os.makedirs( D + d, exist_ok=True )

def box( lo, hi, inward=False, scale=64.0 ):
	"""24 vertexes ( x y z s t nx ny nz ) and 36 indexes of a box; Doom 3's front side is clockwise"""
	P = [ ( x, y, z ) for z in ( lo[2], hi[2] ) for y in ( lo[1], hi[1] ) for x in ( lo[0], hi[0] ) ]
	F = [ ( ( 0, 1, 3, 2 ), ( 0, 0, -1 ) ), ( ( 4, 5, 7, 6 ), ( 0, 0, 1 ) ), ( ( 0, 1, 5, 4 ), ( 0, -1, 0 ) ),
		( ( 2, 3, 7, 6 ), ( 0, 1, 0 ) ), ( ( 0, 2, 6, 4 ), ( -1, 0, 0 ) ), ( ( 1, 3, 7, 5 ), ( 1, 0, 0 ) ) ]
	v = []; idx = []
	for k, ( f, n ) in enumerate( F ):
		if inward: n = tuple( -c for c in n )
		ps = [ P[i] for i in f ]
		e1 = [ ps[1][i] - ps[0][i] for i in range( 3 ) ]; e2 = [ ps[2][i] - ps[0][i] for i in range( 3 ) ]
		c = ( e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] )
		ccw = sum( c[i] * n[i] for i in range( 3 ) ) > 0
		for p in ps:
			st = [ p[i] / scale for i in range( 3 ) if n[i] == 0 ]
			v.append( p + tuple( st ) + n )
		b = 4 * k
		idx += [ b, b + 2, b + 1, b, b + 3, b + 2 ] if ccw else [ b, b + 1, b + 2, b, b + 2, b + 3 ]
	return v, idx

def surface( material, boxes ):
	v = []; idx = []
	for bv, bi in boxes:
		idx += [ i + len( v ) for i in bi ]; v += bv
	s = '{ "%s" %d %d\n' % ( material, len( v ), len( idx ) )
	s += ''.join( '( %g %g %g %g %g %g %g %g )\n' % p for p in v )
	return s + ' '.join( map( str, idx ) ) + '\n}\n'

def faces( lo, hi, which ):
	"""the inward box, only the faces whose normal index is in which"""
	v, idx = box( lo, hi, True )
	ov = []; oi = []
	for k in range( 6 ):
		if k in which:
			oi += [ i - 4 * k + len( ov ) for i in idx[6 * k:6 * k + 6] ]; ov += v[4 * k:4 * k + 4]
	return ov, oi

X, Y, Z = 640, 240, 200
room = ( 0, -Y, 0 ), ( X, Y, Z )
posts = [ box( ( x - 2, y - 2, 0 ), ( x + 2, y + 2, h ) ) for x, y, h in ( ( 200, -60, 110 ), ( 200, 60, 110 ), ( 360, 90, 140 ), ( 470, -150, 90 ) ) ]
posts.append( box( ( 300, -90, 60 ), ( 304, -10, 64 ) ) )		# a bar across
posts += [ box( ( 300, -92, 0 ), ( 304, -88, 64 ) ), box( ( 300, -12, 0 ), ( 304, -8, 64 ) ) ]
o = 'mapProcFile003\n'
o += 'model { "_area0" 3\n' + surface( 'test/floor', [ faces( *room, ( 0, ) ) ] ) + surface( 'test/wall', [ faces( *room, ( 1, 2, 3, 4, 5 ) ) ] ) + surface( 'test/post', posts ) + '}\n'
# the lamps: a housing and the glass in it
o += 'model { "lamp_tube" 2\n' + surface( 'test/housing', [ box( ( -4, -30, 1 ), ( 4, 30, 4 ) ) ] ) + surface( 'test/glow', [ box( ( -1.5, -28, -2 ), ( 1.5, 28, 1 ) ) ] ) + '}\n'
o += 'model { "lamp_panel" 2\n' + surface( 'test/housing', [ box( ( -22, -16, 0 ), ( 22, 16, 0.5 ) ) ] ) + surface( 'test/glow', [ box( ( -20, -14, -0.5 ), ( 20, 14, 0 ) ) ] ) + '}\n'
o += 'model { "lamp_bulb" 2\n' + surface( 'test/housing', [ box( ( -5, -1, -5 ), ( 5, 0, 5 ) ) ] ) + surface( 'test/glow', [ box( ( -3, 0, -3 ), ( 3, 6, 3 ) ) ] ) + '}\n'
o += 'interAreaPortals { 1 0 }\n'
# the room as a tree of its six walls: in front of all of them is area 0, behind any is solid
o += 'nodes { 6\n( 1 0 0 0 ) 1 0\n( -1 0 0 %d ) 2 0\n( 0 1 0 %d ) 3 0\n( 0 -1 0 %d ) 4 0\n( 0 0 1 0 ) 5 0\n( 0 0 -1 %d ) -1 0\n}\n' % ( X, Y, Y, Z )
open( D + 'maps/t.proc', 'w' ).write( o )
open( D + 'maps/t.map', 'w' ).write( 'Version 2\n{\n"classname" "worldspawn"\n}\n' )
open( D + 'default.cfg', 'w' ).write( '\n' )

def tga( n, f, s=64 ):
	d = bytearray( struct.pack( '<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, s, s, 24, 0x20 ) )
	for y in range( s ):
		for x in range( s ): r, g, b = f( x, y ); d += bytes( ( b, g, r ) )
	open( D + 'textures/' + n + '.tga', 'wb' ).write( d )
tga( 'wall', lambda x, y: ( 150, 140, 130 ) if ( x // 32 + y // 32 ) & 1 else ( 120, 115, 110 ) )
tga( 'floor', lambda x, y: ( 70, 70, 75 ) if ( x // 32 + y // 32 ) & 1 else ( 55, 55, 60 ) )
tga( 'flat', lambda x, y: ( 128, 128, 255 ) )
tga( 'spec', lambda x, y: ( 40, 40, 40 ) )
tga( 'white', lambda x, y: ( 255, 250, 235 ) )
tga( 'grey', lambda x, y: ( 60, 60, 60 ) )
ROUGH = os.environ.get( 'FLOOR_ROUGH', '0.2' ); METAL = os.environ.get( 'FLOOR_METAL', '0' )
m = ''
for name, tex, extra in ( ( 'wall', 'wall', 'pbrParms 0.8 0' ), ( 'floor', 'floor', 'pbrParms %s %s' % ( ROUGH, METAL ) ), ( 'post', 'grey', 'pbrParms 0.6 0' ), ( 'housing', 'grey', 'pbrParms 0.5 1' ) ):
	m += 'test/%s\n{\n\tbumpmap textures/flat.tga\n\tdiffusemap textures/%s.tga\n\tspecularmap textures/spec.tga\n\t%s\n}\n' % ( name, tex, extra )
m += 'test/glow\n{\n\tnoShadows\n\tbumpmap textures/flat.tga\n\tdiffusemap textures/grey.tga\n\t{\n\t\tblend add\n\t\tmap textures/white.tga\n\t}\n}\n'
m += '_default\n{\n\t{\n\t\tblend blend\n\t\tmap _white\n\t}\n}\n_white\n{\n\t{\n\t\tblend blend\n\t\tmap _white\n\t}\n}\n'
for l in ( 'defaultPointLight', 'test_plain', 'test_fluorescent', 'test_named' ):
	m += 'lights/%s\n{\n\t{\n\t\tforceHighQuality\n\t\tmap _white\n\t\tcolored\n\t\tzeroClamp\n\t}\n}\n' % l
open( D + 'materials/t.mtr', 'w' ).write( m )
# a lamp named by hand, and a measured profile: a narrow cone, written as an IES file
import math
va = list( range( 0, 91, 5 ) )
ies = 'IESNA:LM-63-2002\n[TEST] made by gen.py, not a product\nTILT=NONE\n1 1000 1 %d 1 1 2 0 0 0\n1 1 10\n' % len( va )
ies += ' '.join( map( str, va ) ) + '\n0\n' + ' '.join( '%.1f' % ( 1000 * math.exp( -( a / 22.0 ) ** 2 ) ) for a in va ) + '\n'
open( D + 'lamps/cone.ies', 'w' ).write( ies )
open( D + 'lamps/test.txt', 'w' ).write( 'lights/test_named {\n\tshape tube 80 2\n\talong x\n\tprofile lamps/cone.ies\n}\n' )

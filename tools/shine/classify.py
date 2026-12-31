#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Sorts the PBR materials of a mod into brushed metal, lacquer and cloth for a shine list (docs/SurfaceShine.md).

Nothing in the game is changed: it reads the packs and writes into --out.

  classify.py scan --materials pbr-materials.txt --packs <mod folder> [--files <folder of loose .tga>] --out DIR
      measures every picture set (colour + occlusion/roughness/metal [+ normal map]) and writes
          DIR/features.csv                     one line per picture set
          DIR/<kind>.txt                       the candidates of a kind, numbered, best first
          DIR/sheets/<kind>_NNN.jpg            20 candidates a sheet: the colour, and a full size cut of the normal map
  classify.py emit --out DIR --name d3r
      reads DIR/keep_<kind>.txt (the numbers a person or Claude kept after looking at the sheets, any separators,
      "12-20" for a range, for brushed "12:90" to set the angle) and writes DIR/<name>.txt, the list for shine/.

pbr-materials.txt: tab separated lines "pack, material, colour picture, ORM picture, normal map" (.tga names as the
materials write them). Pictures are looked for in every .pk4 of --packs, as written or as imagecache/<name>.dds,
then under --files. Needs numpy, scipy and Pillow.

What decides (a candidate is only a candidate, the sheets are there to throw out the wrong ones):
  brushed   mostly metal, and its fine detail runs one way along the picture's s or t in most of the metal
  lacquer   mostly not metal and smooth to satin there (roughness 0.15 to 0.5), or a name of glazed, enamelled or
            varnished things; never skin, flesh or stone
  cloth     hardly any metal, rough, and a name of clothes or woven things
"""
import argparse, csv, io, math, os, re, sys, zipfile
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

Image.MAX_IMAGE_PIXELS = None
SIZE = 1024			# pictures are measured at this size at most
BLOCK = 64

NEVER = ( 'particles/', 'decals', 'blood', 'gore', 'gibs', 'hair', '/skies', 'sfx', 'lights/', 'guis/', 'wipes', 'fonts', 'flesh', 'skin',
	'guts', 'intestine', 'organ', 'tongue', 'eye', 'teeth', 'head', 'face', 'glass', 'water', 'liquid', 'fire', 'smoke', 'spectrum' )
CLOTH_WORDS = ( 'cloth', 'fabric', 'labcoat', 'jumpsuit', 'uniform', 'carpet', 'curtain', 'coat', 'shirt', 'pants', 'fatigue', 'suit',
	'marine', 'soldier', 'maint', 'tshirt', 'sci', 'body', 'torso', 'legs', 'arm', 'flag', 'banner', 'tarp', 'canvas', 'bed', 'mattress',
	'pillow', 'blanket', 'couch', 'sofa', 'chair', 'seat', 'cushion', 'sandbag', 'bag', 'backpack', 'strap', 'rag', 'towel', 'zombie' )
CLOTH_NOT = ( 'hazmat', 'armor', 'armour', 'helmet', 'bot', 'boney', 'skeleton', 'chairleg', 'rock', 'stone' )
LACQUER_WORDS = ( 'tile', 'washroom', 'toilet', 'sink', 'urinal', 'ceramic', 'porcelain', 'enamel', 'lacquer', 'varnish', 'gloss', 'helmet',
	'barrel', 'wood', 'desk', 'table', 'vehicle', 'buggy', 'car', 'truck', 'crate', 'locker', 'cabinet', 'extinguisher', 'hazmat', 'plastic',
	'paint', 'sign', 'canister', 'tank', 'drum', 'mug', 'cup', 'bottle', 'phone', 'keyboard', 'monitor', 'computer', 'console' )
LACQUER_NOT = ( 'rock', 'stone', 'cave', 'hell', 'dirt', 'rust', 'concrete', 'sand', 'bone', 'monster' )
BRUSHED_NOT = ( 'rock', 'stone', 'cave', 'hell', 'rust', 'grate', 'grill', 'mesh', 'vent' )

def has( name, words ):
	return any( w in name for w in words )

class Pictures:
	"""Finds a picture by the name a material gives it"""
	def __init__( self, packs, files ):
		self.where = {}
		self.zips = {}
		self.files = files
		for root in packs:
			for f in sorted( os.listdir( root ) ):
				if not f.lower().endswith( '.pk4' ): continue
				path = os.path.join( root, f )
				try:
					z = zipfile.ZipFile( path )
				except Exception as e:
					print( 'skipped', path, e ); continue
				self.zips[path] = z
				for n in z.namelist():
					low = n.lower()
					if low.endswith( ( '.tga', '.dds', '.png', '.jpg' ) ):
						self.where[low] = ( path, n )	# later packs win, as in the game
	def load( self, name ):
		if not name or name.startswith( '_' ) or '(' in name: return None
		stem = re.sub( r'\.(tga|dds|png|jpg)$', '', name.lower().replace( '\\', '/' ) )
		for cand in ( 'imagecache/' + stem + '.dds', stem + '.tga', stem + '.png', stem + '.jpg', 'dds/' + stem + '.dds' ):
			if cand in self.where:
				path, n = self.where[cand]
				try:
					return Image.open( io.BytesIO( self.zips[path].read( n ) ) )
				except Exception as e:
					print( 'unreadable', n, e )
		for root in self.files:
			for cand in ( stem, stem[4:] if stem.startswith( 'd3r/' ) else stem ):
				for ext in ( '.tga', '.png' ):
					p = os.path.join( root, cand.replace( '/', os.sep ) + ext )
					if os.path.exists( p ):
						try: return Image.open( p )
						except Exception as e: print( 'unreadable', p, e )
		return None

def small( im, mode, size=SIZE ):
	im = im.convert( mode )
	if max( im.size ) > size:
		s = size / max( im.size )
		im = im.resize( ( max( 1, round( im.width * s ) ), max( 1, round( im.height * s ) ) ), Image.BOX )
	return im

def grain( detail, metal ):
	"""How much of the metal has fine detail that runs one way, and which way (0 = along s, 90 = along t).
	detail: a few float pictures of the same size. Returns share, angle, how sure the direction is."""
	h, w = metal.shape
	jxx = np.zeros( ( h, w ) ); jyy = np.zeros( ( h, w ) ); jxy = np.zeros( ( h, w ) ); a1 = np.zeros( ( h, w ) )
	for d in detail:
		fine = d - ndimage.gaussian_filter( d, 3.0, mode='wrap' )
		gx = ndimage.sobel( fine, axis=1, mode='wrap' ); gy = ndimage.sobel( fine, axis=0, mode='wrap' )
		jxx += gx * gx; jyy += gy * gy; jxy += gx * gy; a1 += np.hypot( gx, gy )
	a1 /= len( detail )
	by, bx = h // BLOCK, w // BLOCK
	if by < 2 or bx < 2: return 0.0, 0.0, 0.0
	def blocks( a ): return a[:by * BLOCK, :bx * BLOCK].reshape( by, BLOCK, bx, BLOCK ).mean( axis=( 1, 3 ) )
	xx, yy, xy, m1, mt = blocks( jxx ), blocks( jyy ), blocks( jxy ), blocks( a1 ), blocks( metal )
	energy = xx + yy
	coherence = np.sqrt( ( xx - yy ) ** 2 + 4 * xy * xy ) / np.maximum( energy, 1e-12 )
	# the gradient runs across the lines; lines along s have their gradient along t
	across = 0.5 * np.degrees( np.arctan2( 2 * xy, xx - yy ) )		# -90..90, 0 = gradient along s
	dense = m1 * m1 * len( detail ) / np.maximum( energy, 1e-12 )		# 1: everywhere, small: a few sharp edges
	isMetal = mt > 0.7
	if isMetal.sum() < 4: return 0.0, 0.0, 0.0
	floor = max( 1e-7, 0.05 * np.median( energy[isMetal] ) )
	best = ( 0.0, 0.0 )
	for angle, test in ( ( 0.0, np.abs( np.abs( across ) - 90.0 ) < 12.0 ), ( 90.0, np.abs( across ) < 12.0 ) ):
		good = isMetal & test & ( coherence > 0.45 ) & ( dense > 0.3 ) & ( energy > floor )
		share = good.sum() / isMetal.sum()
		if share > best[0]: best = ( share, angle )
	strength = float( np.median( coherence[isMetal] ) )
	return float( best[0] ), best[1], strength

def measure( pics, diffuse, orm, bump ):
	o = pics.load( orm )
	if o is None: return None
	o = np.asarray( small( o, 'RGB' ), dtype=np.float32 ) / 255.0
	rough, metalMap = o[..., 1], o[..., 2]
	metal = metalMap > 0.5
	f = { 'w': o.shape[1], 'h': o.shape[0], 'metal': float( metal.mean() ) }
	f['rough_metal'] = float( np.median( rough[metal] ) ) if metal.any() else -1.0
	f['rough_rest'] = float( np.median( rough[~metal] ) ) if ( ~metal ).any() else -1.0
	f['satin'] = float( ( ( rough > 0.15 ) & ( rough < 0.5 ) & ~metal ).mean() )
	f['matte'] = float( ( ( rough > 0.6 ) & ~metal ).mean() )
	detail = [ rough ]
	n = pics.load( bump )
	if n is not None:
		n = np.asarray( small( n, 'RGBA' ).resize( ( o.shape[1], o.shape[0] ), Image.BOX ), dtype=np.float32 ) / 255.0
		# DXT5 normal maps keep x in alpha
		nx = n[..., 3] if n[..., 3].std() > 0.004 and n[..., 0].std() < 0.004 else n[..., 0]
		detail += [ nx, n[..., 1] ]
	f['grain'], f['angle'], f['oneway'] = grain( detail, metal.astype( np.float32 ) ) if f['metal'] > 0.3 else ( 0.0, 0.0, 0.0 )
	d = pics.load( diffuse )
	f['colour'] = f['alpha'] = -1.0
	if d is not None:
		d = np.asarray( small( d, 'RGBA', 256 ), dtype=np.float32 ) / 255.0
		mx, mn = d[..., :3].max( axis=2 ), d[..., :3].min( axis=2 )
		f['colour'] = float( np.median( ( mx - mn ) / np.maximum( mx, 0.02 ) ) )
		f['alpha'] = float( d[..., 3].mean() )
	return f

def scan( args ):
	pics = Pictures( args.packs, args.files or [] )
	sets = {}		# picture set -> names
	for line in open( args.materials, encoding='utf-8-sig' ):
		p = line.rstrip( '\r\n' ).split( '\t' )
		if len( p ) < 5 or not p[3]: continue
		sets.setdefault( ( p[2].lower(), p[3].lower(), p[4].lower() ), [] ).append( p[1] )
	os.makedirs( os.path.join( args.out, 'sheets' ), exist_ok=True )
	rows = []
	for i, ( key, names ) in enumerate( sorted( sets.items() ) ):
		if i % 200 == 0: print( i, 'of', len( sets ), flush=True )
		names = sorted( set( names ) )
		low = ' '.join( names ).lower()
		try:
			f = measure( pics, *key )
		except Exception as e:
			print( 'failed', key, e ); f = None
		if f is None: continue
		f.update( diffuse=key[0], orm=key[1], bump=key[2], names=names, low=low )
		rows.append( f )
	cols = ( 'metal', 'rough_metal', 'rough_rest', 'satin', 'matte', 'grain', 'angle', 'oneway', 'colour', 'alpha', 'w', 'h' )
	with open( os.path.join( args.out, 'features.csv' ), 'w', newline='', encoding='utf-8' ) as fh:
		w = csv.writer( fh ); w.writerow( ( 'diffuse', 'orm', 'bump' ) + cols + ( 'materials', ) )
		for f in rows: w.writerow( [ f['diffuse'], f['orm'], f['bump'] ] + [ '%.3f' % f[c] for c in cols ] + [ ' '.join( f['names'] ) ] )
	usable = [ f for f in rows if not has( f['low'], NEVER ) and ( f['alpha'] < 0 or f['alpha'] > 0.6 ) ]
	kinds = {
		'brushed': sorted( ( f for f in usable if f['metal'] > 0.5 and f['rough_metal'] < 0.7 and f['grain'] > 0.3 and not has( f['low'], BRUSHED_NOT ) ),
			key=lambda f: -f['grain'] )[:args.most],
		'lacquer': sorted( ( f for f in usable if f['metal'] < 0.5 and not has( f['low'], LACQUER_NOT )
				and ( f['satin'] > 0.6 or ( has( f['low'], LACQUER_WORDS ) and f['satin'] > 0.3 ) ) ),
			key=lambda f: ( not has( f['low'], LACQUER_WORDS ), -f['satin'] ) )[:args.most],
		'cloth': sorted( ( f for f in usable if f['metal'] < 0.25 and f['matte'] > 0.3 and has( f['low'], CLOTH_WORDS ) and not has( f['low'], CLOTH_NOT ) ),
			key=lambda f: -f['matte'] )[:args.most],
	}
	for kind, found in kinds.items():
		with open( os.path.join( args.out, kind + '.txt' ), 'w', encoding='utf-8' ) as fh:
			for i, f in enumerate( found ):
				fh.write( '%d\t%.0f\t%s\t%s\t%s\t%s\n' % ( i, f['angle'], f['diffuse'], f['orm'], f['bump'], ' '.join( f['names'] ) ) )
		for s in range( 0, len( found ), 20 ):
			sheet = Image.new( 'RGB', ( 5 * 404, 4 * 226 ), ( 20, 20, 20 ) ); draw = ImageDraw.Draw( sheet )
			for k, f in enumerate( found[s:s + 20] ):
				x, y = ( k % 5 ) * 404, ( k // 5 ) * 226
				d = pics.load( f['diffuse'] )
				if d is not None: sheet.paste( d.convert( 'RGB' ).resize( ( 200, 200 ), Image.BOX ), ( x, y ) )
				n = pics.load( f['bump'] ) if kind == 'brushed' else pics.load( f['orm'] )
				if n is not None:
					n = n.convert( 'RGB' )
					if kind == 'brushed':	# a cut at full size from the middle: the grain is what counts
						cx, cy = n.width // 2, n.height // 2; r = min( 100, cx, cy )
						n = n.crop( ( cx - r, cy - r, cx + r, cy + r ) )
					sheet.paste( n.resize( ( 200, 200 ), Image.BOX ), ( x + 202, y ) )
				draw.text( ( x + 2, y + 202 ), '%d  %s' % ( s + k, f['names'][0][-58:] ), fill=( 255, 255, 255 ) )
				draw.text( ( x + 2, y + 213 ), 'metal %.2f rough %.2f/%.2f grain %.2f @%d' % ( f['metal'], f['rough_metal'], f['rough_rest'], f['grain'], f['angle'] ), fill=( 160, 160, 160 ) )
			sheet.save( os.path.join( args.out, 'sheets', '%s_%03d.jpg' % ( kind, s // 20 ) ), quality=88 )
		print( kind, len( found ), 'candidates' )
	print( len( rows ), 'picture sets measured of', len( sets ) )

def emit( args ):
	out = [ '// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: LICENSE.txt in mods/d3remaster',
		'// SPDX-License-Identifier: CC-BY-NC-SA-4.0',
		'// Which D3R materials are brushed metal, lacquer or cloth (docs/SurfaceShine.md).',
		'// Made by tools/shine/classify.py from the materials\' own pictures and checked by eye; doubtful ones are left out.',
		'// kind, material name, numbers' ]
	seen = set()
	for kind in ( 'cloth', 'brushed', 'lacquer' ):
		keep = os.path.join( args.out, 'keep_%s.txt' % kind )
		if not os.path.exists( keep ): continue
		found = {}
		for line in open( os.path.join( args.out, kind + '.txt' ), encoding='utf-8' ):
			p = line.rstrip( '\n' ).split( '\t' ); found[int( p[0] )] = ( p[1], p[5].split( ' ' ) )
		picked = {}
		for tok in re.findall( r'\d+(?:-\d+)?(?::\d+)?', open( keep ).read() ):
			angle = None
			if ':' in tok: tok, angle = tok.split( ':' )
			a, _, b = tok.partition( '-' )
			for i in range( int( a ), int( b or a ) + 1 ): picked[i] = angle
		out += [ '', '// ' + kind ]
		for i in sorted( picked ):
			if i not in found: continue
			angle = picked[i] or found[i][0]
			for name in found[i][1]:
				if name in seen: continue
				seen.add( name )
				out.append( '%s\t"%s"%s' % ( kind, name, '\t0.7 %s' % angle if kind == 'brushed' and angle != '0' else '' ) )
	path = os.path.join( args.out, args.name + '.txt' )
	open( path, 'w', encoding='utf-8', newline='\n' ).write( '\n'.join( out ) + '\n' )
	print( path, len( seen ), 'materials' )

ap = argparse.ArgumentParser( description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter )
sub = ap.add_subparsers( dest='cmd', required=True )
s = sub.add_parser( 'scan' ); s.add_argument( '--materials', required=True ); s.add_argument( '--packs', action='append', required=True )
s.add_argument( '--files', action='append' ); s.add_argument( '--out', required=True ); s.add_argument( '--most', type=int, default=400 )
e = sub.add_parser( 'emit' ); e.add_argument( '--out', required=True ); e.add_argument( '--name', default='d3r' )
a = ap.parse_args()
scan( a ) if a.cmd == 'scan' else emit( a )

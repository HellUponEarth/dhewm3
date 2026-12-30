#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Makes one copy of the game code out of neo/game (Doom 3) and neo/d3xp (Resurrection of Evil).

id guarded most of what the expansion added with #ifdef _D3XP and #ifdef CTF, and only d3xp.dll is compiled with those
two. So the expansion's file is the trunk, and every line the two games still disagree on gets the same guard. Reading the
result with _D3XP gives the expansion's file, reading it without gives Doom 3's.

	onecopy.py list  [--root neo]            what is left to decide, file by file
	onecopy.py merge [--root neo] [--out D]  write the one copy into D, or over neo/game, removing neo/d3xp
	onecopy.py check --root NEW --old OLD    the one copy against the two it came from
	onecopy.py original [--root neo]         id's own two folders instead, for the main branch: see docs/OneGameCopy.md

decisions.txt holds the places where a guard would be silly, because one text does for both games. Start there to change
how a place is merged. A place nobody decided on is guarded, which never changes what either game does.
"""
import argparse, difflib, os, re, shutil, subprocess, sys

GUARD = re.compile( r'^\s*#\s*(ifdef|ifndef)\s+(_D3XP|CTF)\b' )
ANY_IF = re.compile( r'^\s*#\s*if' )
ELSE = re.compile( r'^\s*#\s*else\b' )
ELIF = re.compile( r'^\s*#\s*elif\b' )
ENDIF = re.compile( r'^\s*#\s*endif\b' )

# where the expansion says it another way: its text, the same in Doom 3, and what both games get
RULES = [
	( re.compile( r'gameLocal\.slow\.time\b' ), 'gameLocal.time', 'gameLocal.SlowTime()' ),
	( re.compile( r'gameLocal\.fast\.time\b' ), 'gameLocal.time', 'gameLocal.FastTime()' ),
	( re.compile( r'(EmitSmoke\(.*), timeGroup\b' ), r'\1', r'\1, TimeGroup()' ),
	( re.compile( r', !timeGroup\b' ), '', ', !TimeGroup()' ),
	( re.compile( r'\(!((?:gameLocal\.mpGame\.)?IsGametypeTeamBased\(\))\)' ), 'gameLocal.gameType != GAME_TDM', r'!\1' ),
	( re.compile( r'!((?:gameLocal\.mpGame\.)?IsGametypeTeamBased\(\))' ), 'gameLocal.gameType != GAME_TDM', r'!\1' ),
	( re.compile( r'((?:gameLocal\.mpGame\.)?IsGametypeTeamBased\(\))' ), 'gameLocal.gameType == GAME_TDM', r'\1' ),
]

# id's notes to whoever would merge the two one day
NOTE = re.compile( r'\s*(/\* ?(_D3XP|CTF) ?\*/|// ?_D3XP$)' )

# what the rules need in Doom 3: ( file, the line before it, text )
ADD = [
	( 'Game_local.h', re.compile( r'^\s*idGameLocal\(\);' ), '''
	// Resurrection of Evil runs two clocks: slow stops in hell time, fast doesn't. Doom 3 has one.
#ifdef _D3XP
	int						SlowTime( void ) const { return slow.time; }
	int						FastTime( void ) const { return fast.time; }
#else
	int						SlowTime( void ) const { return time; }
	int						FastTime( void ) const { return time; }
#endif''' ),
	( 'Entity.h', re.compile( r'^\s*(virtual\s+)?~idEntity\(' ), '''
	// the clock this entity lives by, see idGameLocal::SlowTime
#ifdef _D3XP
	int						TimeGroup( void ) const { return timeGroup; }
#else
	int						TimeGroup( void ) const { return 0; }
#endif''' ),
]

BOTH, D3XP, BASE = 'both', 'd3xp', 'base'


def Read( path ):
	with open( path, encoding='latin-1', newline='' ) as f:
		return f.read().replace( '\r\n', '\n' ).split( '\n' )


def Key( line ):
	"""a line without the white space, which the two copies often disagree on"""
	return re.sub( r'\s+', '', line )


def Code( lines ):
	"""the text without comments and white space"""
	text = '\n'.join( lines )
	text = re.sub( r'"(?:\\.|[^"\\\n])*"|/\*.*?\*/|//[^\n]*', lambda m: m.group( 0 ) if m.group( 0 )[0] == '"' else ' ', text, flags=re.S )
	return re.sub( r'\s+', '', text )


def Scan( lines ):
	"""
	( line, who compiles it, is it one of our guards, does it start inside a block comment ) for every line; a directive
	inside a comment is only a comment
	"""
	stack, out, comment = [], [], False

	def Who():
		sides = [ s for s in stack if s != BOTH ]
		if D3XP in sides and BASE in sides:
			return None
		return sides[0] if sides else BOTH

	for line in lines:
		guard, inside = False, comment
		if not comment:
			m = GUARD.match( line )
			if m:
				stack.append( D3XP if m.group( 1 ) == 'ifdef' else BASE )
				guard = True
			elif ANY_IF.match( line ):
				stack.append( BOTH )
			elif ELSE.match( line ) and stack[-1] != BOTH:
				stack[-1] = BASE if stack[-1] == D3XP else D3XP
				guard = True
			elif ELIF.match( line ) and stack[-1] != BOTH:
				raise ValueError( 'an #elif on _D3XP' )
			elif ENDIF.match( line ):
				guard = stack.pop() != BOTH
		out.append( ( line, Who(), guard, inside ) )
		# strings and line comments can't open a block comment
		bare = re.sub( r'"(?:\\.|[^"\\])*"', '', line )
		while True:
			if comment:
				end = bare.find( '*/' )
				if end < 0:
					break
				bare, comment = bare[end + 2:], False
			else:
				start, slashes = bare.find( '/*' ), bare.find( '//' )
				if start < 0 or 0 <= slashes < start:
					break
				bare, comment = bare[start + 2:], True
	if stack:
		raise ValueError( 'an #if without its #endif' )
	return out


def View( lines, who ):
	"""what one of the two games sees"""
	return [ line for line, side, guard, inside in Scan( lines ) if not guard and side in ( BOTH, who ) ]


def Decisions( path ):
	"""( file, game's lines, d3xp's lines ) -> the lines both games take"""
	table, part, block = {}, None, None
	if not os.path.exists( path ):
		return table

	def Close():
		if block:
			for name in block['file'].split():
				table[ name, Strip( block['game'] ), Strip( block['d3xp'] ) ] = block['one']

	for line in Read( path ):
		if line.startswith( '==== ' ):
			Close()
			block, part = { 'file': line[5:], 'game': [], 'd3xp': [], 'one': [] }, None
		elif line in ( '<<<< game', '|||| d3xp', '>>>> one' ):
			part = line[5:]
		elif block and part and line != '~~~~':
			block[part].append( line )
		elif line == '~~~~':
			part = None
	Close()
	return table


def Strip( lines ):
	return tuple( Key( line ) for line in lines if line.strip() )


def ByRule( game, d3xp ):
	"""the same lines but for the names in RULES"""
	plain, both = '\n'.join( d3xp ), '\n'.join( d3xp )
	for pattern, was, now in RULES:
		plain = pattern.sub( was, plain )
	if Code( plain.split( '\n' ) ) != Code( game ):
		return None
	# one rule must not see what another one wrote
	for i, ( pattern, was, now ) in enumerate( RULES ):
		if pattern.search( both ):
			both = pattern.sub( now, both )
			if 'Gametype' in now:
				break
	return [ NOTE.sub( '', line ) for line in both.split( '\n' ) ]


def Clean( lines ):
	"""drops the code id commented out together with its guard, which no reader of guards can follow"""
	text = re.sub( r'\n/\*#ifdef (_D3XP|CTF)\n.*?\*/(?=\n)', '', '\n'.join( lines ), flags=re.S )
	return text.split( '\n' )


def Pieces( scanned ):
	"""where each line starts that isn't the rest of a block comment, and the end"""
	return [ i for i, ( line, side, guard, inside ) in enumerate( scanned ) if not inside ] + [ len( scanned ) ]


def Merge( name, game, d3xp, decisions, report ):
	"""one text for both games"""
	trunk = Scan( d3xp )
	seen = [ i for i, ( line, side, guard, inside ) in enumerate( trunk ) if not guard and side in ( BOTH, BASE ) ]
	# a block comment is one piece: a guard halfway in it would be part of the comment
	theirs_at = Pieces( [ trunk[i] for i in seen ] )
	ours_at = Pieces( Scan( game ) )
	sm = difflib.SequenceMatcher( None,
		[ tuple( Key( trunk[i][0] ) for i in seen[a:b] ) for a, b in zip( theirs_at, theirs_at[1:] ) ],
		[ tuple( Key( line ) for line in game[a:b] ) for a, b in zip( ours_at, ours_at[1:] ) ], autojunk=False )

	replace, drop, before = {}, {}, {}		# by line of the trunk
	for op, a0, a1, b0, b1 in sm.get_opcodes():
		if op == 'equal':
			continue
		a0, a1, b0, b1 = theirs_at[a0], theirs_at[a1], ours_at[b0], ours_at[b1]
		theirs, ours = seen[a0:a1], game[b0:b1] if any( line.strip() for line in game[b0:b1] ) else []
		texts = [ trunk[i][0] for i in theirs ]
		if not any( t.strip() for t in texts + ours ):
			continue
		solid = not theirs or theirs[-1] - theirs[0] == len( theirs ) - 1
		plain = solid and all( trunk[i][1] == BOTH for i in theirs )
		at = theirs[0] if theirs else ( seen[a0 - 1] + 1 if a0 else 0 )
		one, how = None, None
		if ( name, Strip( ours ), Strip( texts ) ) in decisions:
			one, how = decisions[ name, Strip( ours ), Strip( texts ) ], 'decided'
		elif plain:
			one, how = ByRule( ours, texts ), 'rule'
			if one is None and Code( ours ) == Code( texts ):
				one, how = ( ours if len( ours ) >= len( texts ) else texts ), 'comment'
		if one is not None and ours == [] and Strip( one ) == Strip( texts ):
			# the expansion's lines as they are, with the guards between them
			report.append( ( name, how, ours, texts ) )
			continue
		if one is not None and theirs and not plain:
			raise ValueError( '%s: a decision across a guard: %s' % ( name, texts[0] ) )
		if one is not None:
			for i in theirs:
				drop[i] = True
			before.setdefault( at, [] ).append( ( BOTH, one ) )
		else:
			how = 'guard'
			for i in theirs:
				# only white space is not worth a guard
				drop[i] = D3XP if trunk[i][1] == BOTH and any( t.strip() for t in texts ) else True
			if ours:
				# after the expansion's lines, so that they read as #ifdef, #else
				where = theirs[-1] + 1 if theirs else at
				side = trunk[ where - 1 ][1] if where else BOTH
				if where and trunk[ where - 1 ][2] and not theirs:
					side = trunk[ where - 1 ][1]
				before.setdefault( where, [] ).append( ( BOTH if side == BASE else BASE, ours ) )
		report.append( ( name, how, ours, texts ) )

	# lay it out: ( who, line, is it one of id's own guards )
	out = []
	for i in range( len( trunk ) + 1 ):
		for side, lines in before.get( i, [] ):
			out += [ ( side, line ) for line in lines ]
		if i == len( trunk ):
			break
		if i not in drop:
			out.append( ( BOTH, trunk[i][0] ) )
		elif drop[i] == D3XP:
			out.append( ( D3XP, trunk[i][0] ) )

	text, side = [], BOTH
	for who, line in out:
		if who != side:
			if side == BOTH:
				text.append( '#ifdef _D3XP' if who == D3XP else '#ifndef _D3XP' )
			elif who == BOTH:
				text.append( '#endif' )
			elif side == D3XP:
				text.append( '#else' )
			else:
				text += [ '#endif', '#ifdef _D3XP' ]
			side = who
		text.append( line )
	if side != BOTH:
		text.append( '#endif' )
	return text


PAIRS = [	# the two ways to write one thing for each game; the last alternative keeps any other directive out of a side
	re.compile( r'(?m)^#ifndef _D3XP[ \t]*\n(?P<game>(?:(?!\s*#).*\n)+)#endif[ \t]*\n\s*#ifdef _D3XP[ \t]*\n(?P<d3xp>(?:(?!\s*#).*\n)+)\s*#endif.*\n' ),
	re.compile( r'(?m)^\s*#ifdef _D3XP[ \t]*\n(?P<d3xp>(?:(?!\s*#).*\n)+)\s*#endif.*\n\s*#ifndef _D3XP[ \t]*\n(?P<game>(?:(?!\s*#).*\n)+)#endif[ \t]*\n' ),
	re.compile( r'(?m)^\s*#ifdef _D3XP[ \t]*\n(?P<d3xp>(?:(?!\s*#).*\n)+)\s*#else.*\n(?P<game>(?:(?!\s*#).*\n)+)\s*#endif.*\n' ),
]


def Fold( text ):
	"""takes the guards off where both sides are the same, the expansion having guarded what Doom 3 got later, and joins the rest"""
	def One( m ):
		game, d3xp = m.group( 'game' ), m.group( 'd3xp' )
		# a handle that isn't there is -1
		if Code( [ game ] ) == Code( [ d3xp ] ).replace( 'Handle>=0', 'Handle!=-1' ):
			return game
		return '#ifdef _D3XP\n' + d3xp + '#else\n' + game + '#endif\n'

	for pattern in PAIRS:
		text = pattern.sub( One, text )
	return text


def Files( folder ):
	found = []
	for path, folders, names in os.walk( folder ):
		found += [ os.path.relpath( os.path.join( path, n ), folder ).replace( os.sep, '/' ) for n in names ]
	return sorted( found )


def All( root, decisions ):
	"""every file of the one copy, and how each place was settled"""
	game, d3xp = os.path.join( root, 'game' ), os.path.join( root, 'd3xp' )
	one, report = {}, []
	for name in sorted( set( Files( game ) ) | set( Files( d3xp ) ) ):
		mine, theirs = os.path.join( game, name ), os.path.join( d3xp, name )
		if not os.path.exists( theirs ):
			one[name] = Read( mine )
		elif not os.path.exists( mine ):
			one[name] = Read( theirs )
		else:
			a, b = Read( mine ), Clean( Read( theirs ) )
			one[name] = a if a == b else Fold( '\n'.join( Merge( name, View( a, BASE ), b, decisions, report ) ) ).split( '\n' )
	for name, after, text in ADD:
		at = [ i for i, line in enumerate( one[name] ) if after.match( line ) ]
		if len( at ) != 1:
			raise ValueError( '%s: %d places for SlowTime or TimeGroup' % ( name, len( at ) ) )
		one[name][at[0] + 1:at[0] + 1] = text.split( '\n' )
	return one, report


def Build( root ):
	"""
	moves the lists of game files out of CMakeLists.txt into GameSources.cmake, the expansion being Doom 3's list and two
	files more. The main branch keeps id's own two folders: it has its own GameSources.cmake, and takes over everything else.
	"""
	path = os.path.join( root, 'CMakeLists.txt' )
	text = '\n'.join( Read( path ) )
	start = text.index( '# game code that is ours and the same for Doom 3' )
	middle = text.index( 'set(src_d3xp\n' )
	last = 'add_globbed_headers(src_d3xp "d3xp")\n'
	end = text.index( last ) + len( last )
	more = [ f for f in Files( os.path.join( root, 'd3xp' ) ) if f.endswith( '.cpp' ) and not os.path.exists( os.path.join( root, 'game', f ) ) ]

	lists = '''# The files of the two game libraries. There is one copy of the game code: neo/game is compiled into base with GAME_DLL,
# and into d3xp (Resurrection of Evil) with GAME_DLL, _D3XP and CTF. What only one of them has is guarded with _D3XP.
# A branch with other game code replaces this file and the folders it names, and nothing else.

set(dirs_game "${CMAKE_SOURCE_DIR}/game" "${CMAKE_SOURCE_DIR}/game_shared")
set(dirs_d3xp ${dirs_game})

''' + text[start:middle] + '# order matters: it is the order in which events and classes are registered\nset(src_d3xp\n\t${src_game}\n'
	lists += ''.join( '\tgame/%s\n' % f for f in more ) + ')\n'
	was = [ line.strip().replace( 'd3xp/', 'game/' ) for line in text[middle:end].split( '\n' )[1:] if '.cpp' in line ]
	base = [ line.strip() for line in text[start:middle].split( 'set(src_game\n' )[1].split( '\n' ) if '.cpp' in line ]
	if was != base + [ 'game/' + f for f in more ]:
		raise ValueError( 'the two lists of files differ' )

	text = text[:start] + 'include(GameSources.cmake)\n' + text[end:]
	for name in ( 'game', 'd3xp' ):
		text = text.replace( '"${CMAKE_SOURCE_DIR}/%s" "${CMAKE_SOURCE_DIR}/game_shared"' % name, '${dirs_%s}' % name )
	Write( path, text.split( '\n' ) )
	Write( os.path.join( root, 'GameSources.cmake' ), lists.split( '\n' ) )


ORIGINAL = '505c5c85'		# the last commit of dhewm3 before anything of ours


def Original( root ):
	"""the game code as id and dhewm3 wrote it, in a tree that has the one copy"""
	def Git( *args ):
		return subprocess.run( [ 'git', '-C', root ] + list( args ), check=True, capture_output=True, encoding='latin-1' ).stdout

	for folder in ( 'game', 'd3xp', 'game_shared' ):
		shutil.rmtree( os.path.join( root, folder ), ignore_errors=True )
	Git( 'checkout', ORIGINAL, '--', 'game', 'd3xp' )
	text = Git( 'show', ORIGINAL + ':./CMakeLists.txt' )
	last = 'add_globbed_headers(src_d3xp "d3xp")\n'
	lists = text[ text.index( 'set(src_game\n' ) : text.index( last ) + len( last ) ]
	Write( os.path.join( root, 'GameSources.cmake' ), ( '''# The files of the two game libraries: the original game code, which has one folder for Doom 3 and one for the expansion.

set(dirs_game "${CMAKE_SOURCE_DIR}/game")
set(dirs_d3xp "${CMAKE_SOURCE_DIR}/d3xp")

''' + lists ).split( '\n' ) )


def Write( path, lines ):
	os.makedirs( os.path.dirname( path ), exist_ok=True )
	with open( path, 'w', encoding='latin-1', newline='\n' ) as f:
		f.write( '\n'.join( lines ) )


def Plain( lines, who ):
	"""what one game compiles, line by line, without comments, white space and the names in RULES"""
	text = '\n'.join( View( lines, who ) )
	text = re.sub( r'"(?:\\.|[^"\\\n])*"|/\*.*?\*/|//[^\n]*', lambda m: m.group( 0 ) if m.group( 0 )[0] == '"' else '\n' * m.group( 0 ).count( '\n' ), text, flags=re.S )
	if who == BASE:
		text = re.sub( r'gameLocal\.(Slow|Fast)Time\(\)', 'gameLocal.time', text )
		text = re.sub( r', !?TimeGroup\(\)', '', text )
		for pattern, was, now in RULES[4:]:
			text = pattern.sub( was, text )
	else:
		text = re.sub( r'gameLocal\.(Slow|Fast)Time\(\)', lambda m: 'gameLocal.%s.time' % m.group( 1 ).lower(), text )
		text = re.sub( r'\bTimeGroup\(\)', 'timeGroup', text )
		text = re.sub( r'\(!((?:gameLocal\.mpGame\.)?IsGametypeTeamBased\(\))\)', r'!\1', text )
	return [ Key( line ) for line in text.split( '\n' ) if line.strip() ]


def Compare( name, old, new ):
	for line in difflib.unified_diff( old, new, name, name, lineterm='', n=0 ):
		print( line )


def Main():
	ap = argparse.ArgumentParser( description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter )
	ap.add_argument( 'what', choices=[ 'list', 'merge', 'check', 'original' ] )
	ap.add_argument( '--root', default='neo' )
	ap.add_argument( '--old', help='the tree with both copies' )
	ap.add_argument( '--out' )
	ap.add_argument( '--decisions', default=os.path.join( os.path.dirname( os.path.abspath( __file__ ) ), 'decisions.txt' ) )
	args = ap.parse_args()

	if args.what == 'check':
		# what is left are the decisions: read them
		for name in Files( os.path.join( args.root, 'game' ) ):
			one = Read( os.path.join( args.root, 'game', name ) )
			for folder, who in ( ( 'game', BASE ), ( 'd3xp', D3XP ) ):
				old = os.path.join( args.old, folder, name )
				if os.path.exists( old ):
					Compare( folder + '/' + name, Plain( Read( old ), who ), Plain( one, who ) )
		return

	if args.what == 'original':
		Original( args.root )
		return

	one, report = All( args.root, Decisions( args.decisions ) )
	if args.what == 'list':
		for name, how, ours, texts in report:
			if how == 'guard':
				print( '==== %s\n<<<< game' % name, *ours, '|||| d3xp', *texts, '>>>> one\n~~~~', sep='\n' )
	else:
		out = args.out or os.path.join( args.root, 'game' )
		if not args.out:
			Build( args.root )
		for name in one:
			Write( os.path.join( out, name ), one[name] )
		if not args.out:
			shutil.rmtree( os.path.join( args.root, 'd3xp' ) )
	count = {}
	for name, how, ours, texts in report:
		count[how] = count.get( how, 0 ) + 1
	print( '%d files, places: %s' % ( len( one ), count ), file=sys.stderr )


if __name__ == '__main__':
	Main()

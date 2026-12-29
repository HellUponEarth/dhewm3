#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""
The list of everything the code has: classes, functions, methods, variables, constants, console variables, commands
and shader functions, with what they are for. It is made from the source, so nobody has to keep it up to date by hand.

	api.py find slide floor          what is there already? Look here before writing anything new. Every word has to
	                                 occur somewhere in the name or the description, in any order. Needs only Python.
	api.py make                      writes docs/API again; after every merge
	api.py dups                      functions that do nearly the same as another one, and names that exist twice

"make" and "dups" read the code with libclang ( pip install libclang ) and need a compile database:

	cmake -S neo -B <dir> -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DDEDICATED=ON -DBASE=ON -DD3XP=ON
	api.py make --build <dir>

"--page <folder>" also writes a page for the browser with everything in it and a search box.
topics.txt holds the words that mean the same, add to it when a search misses something.

A conflict in docs/API is never merged by hand: take either side and run "make".
"""

import argparse, collections, html, json, multiprocessing, os, pickle, re, shlex, shutil, subprocess, sys

ROOT = os.path.dirname( os.path.dirname( os.path.dirname( os.path.abspath( __file__ ) ) ) ) + '/'
OUT = ROOT + 'docs/API/'
HERE = ROOT + 'tools/api/'
SKIP = re.compile( r'/libs/imgui/|/miniz|/stb_|neo/(libs|curl|openal|TypeInfo|MayaImport)/|vk_shaders\.cpp$|/build|sys/win32/rc/' )
SHADERS = 'neo/renderer/Vulkan/shaders/'

KINDS = [ 'class', 'struct', 'enum', 'typedef', 'function', 'method', 'variable', 'member', 'constant', 'macro', 'cvar', 'command', 'shader function' ]

# ------------------------------------------------------------------------------------------------------------------
# descriptions

BLOCK = re.compile( r'/\*(.*?)\*/\s*$', re.S )

def Clean( text ):
	"""one line without comment characters and rulers"""
	lines = []
	for line in text.split( '\n' ):
		line = re.sub( r'^\s*(//+|\*+(?!/))?\s?', '', line ).strip()
		if re.fullmatch( r'[=\-*/#~_]{4,}', line ):
			continue
		lines.append( line )
	return re.sub( r'\s+', ' ', ' '.join( lines ) ).strip()

def Describe( lines, first, last, name ):
	"""the comment that belongs to the lines first..last (from 1): above them, or behind the last one"""
	text = ''
	i = first - 2
	while i >= 0 and re.match( r'\s*(template\b.*|#.*)?$', lines[i] ) and first - i < 4:
		i -= 1
	if i >= 0 and lines[i].rstrip().endswith( '*/' ):
		end = i
		while i > 0 and '/*' not in lines[i]:
			i -= 1
		text = '\n'.join( lines[i:end + 1] ).replace( '/*', '' ).replace( '*/', '' )
	elif i == first - 2:
		while i >= 0 and re.match( r'\s*//', lines[i] ):
			i -= 1
		text = '\n'.join( lines[i + 1:first - 1] )
	text = Clean( text )
	if 'GNU General Public License' in text or 'SPDX' in text:
		text = ''
	# the block over a function starts with its name
	text = re.sub( r'^(\w+(<\w*>)?::)*~?%s(\s*\(\s*\))?(?=\s|$)\s*' % re.escape( name.replace( '~', '' ) ), '', text )
	behind = re.search( r'[;,{}]?[^"]*?//\s*(.*)$', lines[last - 1] ) if last <= len( lines ) else None
	if behind and not re.match( r'\s*//', lines[last - 1] ):
		text = ( text + ' ' + behind.group( 1 ) ).strip()
	text = re.sub( r'(End of )?Code Modification - ([^:]*)(: )?', lambda m: '' if m.group( 1 ) or m.group( 3 ) else m.group( 2 ), text ).strip()
	return text if len( text ) < 400 else text[:397].rsplit( ' ', 1 )[0] + ' ...'

# ------------------------------------------------------------------------------------------------------------------
# C++, with libclang

def Jobs( build ):
	jobs, seen = [], set()
	for entry in json.load( open( build + '/compile_commands.json' ) ):
		path = os.path.normpath( os.path.join( entry['directory'], entry['file'] ) )
		if not path.startswith( ROOT ) or SKIP.search( path[len( ROOT ):] ) or path in seen:
			continue
		seen.add( path )
		args = shlex.split( entry['command'] )[1:]
		if '-o' in args:
			at = args.index( '-o' )
			del args[at:at + 2]
		args = [ a for a in args if a not in ( '-c', path, entry['file'] ) ]
		jobs.append( ( path, args, entry['directory'] ) )
	return jobs

def Join( type, name ):
	return type + ( '' if type.endswith( ( '*', '&' ) ) else ' ' ) + name if name else type

claimed = set()			# headers this process has read already
sources = {}

def Source( path ):
	if path not in sources:
		sources[path] = open( path, encoding = 'latin1' ).read()
	return sources[path]

def Resource():
	try:
		return [ '-resource-dir', subprocess.run( [ 'clang', '-print-resource-dir' ], capture_output = True, text = True ).stdout.strip() ]
	except OSError:
		return []

def Read( job ):
	from clang import cindex
	K = cindex.CursorKind
	path, args, directory = job
	os.chdir( directory )
	tu = cindex.Index.create().parse( path, args = args + Resource() + [ '-Wno-everything', '-ferror-limit=0' ] )
	bad = [ str( d ) for d in tu.diagnostics if d.severity >= 3 ][:2]
	functions = ( K.FUNCTION_DECL, K.CXX_METHOD, K.CONSTRUCTOR, K.DESTRUCTOR, K.FUNCTION_TEMPLATE, K.CONVERSION_FUNCTION )
	records = { K.CLASS_DECL: 'class', K.CLASS_TEMPLATE: 'class', K.STRUCT_DECL: 'struct', K.UNION_DECL: 'struct' }
	items, here = [], set()

	def Add( kind, cursor, scope, text, extra = '' ):
		file = cursor.location.file.name if cursor.location.file else ''
		if not file.startswith( ROOT ):		# a system header inside of extern "C"
			return
		lines = Source( file ).split( '\n' )
		start, end = cursor.extent.start.line, cursor.extent.end.line
		isBody = kind in ( 'class', 'struct', 'enum', 'function', 'method' ) and cursor.is_definition()
		text = re.sub( r'(?:(struct|union|enum) )?\(unnamed (struct|union|enum) at [^)]*\)', r'\2', text )
		item = dict( kind = kind, name = cursor.spelling, scope = scope, text = text, file = file[len( ROOT ):], line = cursor.location.line,
			usr = cursor.get_usr(), what = Describe( lines, start, start if isBody else end, cursor.spelling ), body = '' )
		if extra:
			item['what'] = extra
		if isBody and kind in ( 'function', 'method' ):
			item['body'] = Source( file ).encode( 'latin1' )[cursor.extent.start.offset:cursor.extent.end.offset].decode( 'latin1' )
		items.append( item )

	def Walk( parent, scope, top ):
		for c in parent.get_children():
			if top:
				if c.location.file is None:
					continue
				file = c.location.file.name
				if not file.startswith( ROOT ) or SKIP.search( file[len( ROOT ):] ) or file in claimed:
					continue
				# an .inl gives other functions for every set of macros, a header is only read once
				if not file.endswith( '.inl' ):
					here.add( file )
			kind = c.kind
			if kind in ( K.NAMESPACE, K.LINKAGE_SPEC, K.UNEXPOSED_DECL ):
				Walk( c, scope + c.spelling + '::' if kind == K.NAMESPACE and c.spelling else scope, False )
			elif kind in records and c.is_definition():
				named = c.spelling and '(' not in c.spelling
				if named:
					bases = [ b.type.spelling for b in c.get_children() if b.kind == K.CXX_BASE_SPECIFIER ]
					Add( records[kind], c, scope, records[kind] + ' ' + scope + c.spelling + ( ' : ' + ', '.join( bases ) if bases else '' ) )
				Walk( c, scope + c.spelling + '::' if named else scope, False )
			elif kind == K.ENUM_DECL and c.is_definition():
				if c.spelling and '(' not in c.spelling:
					Add( 'enum', c, scope, 'enum ' + scope + c.spelling )
				for e in c.get_children():
					if e.kind == K.ENUM_CONSTANT_DECL:
						Add( 'constant', e, scope, '%s%s = %d' % ( scope, e.spelling, e.enum_value ) )
			elif kind in ( K.TYPEDEF_DECL, K.TYPE_ALIAS_DECL ):
				under = c.underlying_typedef_type.spelling
				if not re.match( r'(struct |enum |union )?\(?(unnamed|anonymous)', under ):
					Add( 'typedef', c, scope, 'typedef ' + Join( under, scope + c.spelling ) )
				else:
					Add( 'struct' if 'enum' not in under else 'enum', c, scope, 'typedef ' + scope + c.spelling )
			elif kind in functions:
				if c.spelling.startswith( 'operator' ) and scope == '' and not c.is_definition():
					continue
				args = [ Join( a.type.spelling, a.spelling ) for a in c.get_arguments() ] if kind != K.FUNCTION_TEMPLATE else \
					[ Join( a.type.spelling, a.spelling ) for a in c.get_children() if a.kind == K.PARM_DECL ]
				owner = scope
				up = c.semantic_parent
				if not owner and up is not None and up.kind in records:
					names = []
					while up is not None and ( up.kind in records or up.kind == K.NAMESPACE ):
						names.insert( 0, up.spelling )
						up = up.semantic_parent
					owner = '::'.join( names ) + '::'
				text = owner + c.spelling + ( '( ' + ', '.join( args ) + ' )' if args else '( void )' )
				if kind not in ( K.CONSTRUCTOR, K.DESTRUCTOR ):
					text = Join( c.result_type.spelling, text )
				if kind == K.CXX_METHOD:
					text = ( 'virtual ' if c.is_virtual_method() else 'static ' if c.is_static_method() else '' ) + text + ( ' const' if c.is_const_method() else '' )
				elif c.storage_class == cindex.StorageClass.STATIC:
					text = 'static ' + text
				Add( 'method' if owner else 'function', c, owner, text )
			elif kind == K.FIELD_DECL and c.spelling:
				Add( 'member', c, scope, Join( c.type.spelling, scope + c.spelling ) )
			elif kind == K.VAR_DECL:
				# static members have a definition too, which says nothing new
				if c.semantic_parent.kind in records and not scope:
					continue
				source = Source( c.location.file.name ).encode( 'latin1' )[c.extent.start.offset:c.extent.end.offset].decode( 'latin1' )
				strings = re.findall( r'"((?:[^"\\]|\\.)*)"', source )
				if c.type.spelling == 'idCVar' and strings:
					Add( 'cvar', c, scope, '%s "%s"' % ( strings[0], strings[1] if len( strings ) > 1 else '' ), Clean( ''.join( strings[2:] ) ) )
					if items and items[-1]['usr'] == c.get_usr():
						items[-1]['name'] = strings[0]
				else:
					Add( 'constant' if c.type.is_const_qualified() else 'variable', c, scope,
						( 'static ' if c.storage_class == cindex.StorageClass.STATIC else '' ) + Join( c.type.spelling, scope + c.spelling ) )
	Walk( tu.cursor, '', True )
	claimed.update( f for f in here if f != path )
	return path, bad, items

# ------------------------------------------------------------------------------------------------------------------
# what libclang doesn't see: macros, console commands, shaders, and code for other systems than this one

FUNCTION = re.compile( r'^(?!(?:else|if|for|while|switch|return|typedef|struct|class|enum|layout|#|/|\s))([\w:<>*&\[\] \t]+?[\s*&])((?:\w+::)*~?\w+)[ \t]*(\([^;{}]*?\))[^;{}]*\{', re.M )

def ReadText( file, isCompiled ):
	items = []
	source = Source( ROOT + file )
	lines = source.split( '\n' )
	def Add( kind, name, scope, text, at, what = None, body = '' ):
		line = source.count( '\n', 0, at ) + 1
		items.append( dict( kind = kind, name = name, scope = scope, text = re.sub( r'\s+', ' ', text ), file = file, line = line, usr = '%s:%s:%s' % ( file, kind, text ),
			what = Describe( lines, line, line, name ) if what is None else what, body = body ) )
	shader = file.startswith( SHADERS )
	if not shader:
		for m in re.finditer( r'^[ \t]*#[ \t]*define[ \t]+(\w+)(\([^)]*\))?[ \t]+\S', source, re.M ):
			Add( 'macro', m.group( 1 ), '', '#define ' + m.group( 1 ) + ( m.group( 2 ) or '' ), m.start() )
		for m in re.finditer( r'AddCommand\(\s*"([^"]+)"\s*,\s*([\w:]+)\s*,[^"]*?"((?:[^"\\]|\\.)*)"', source ):
			Add( 'command', m.group( 1 ), '', m.group( 1 ) + ' = ' + m.group( 2 ), m.start(), m.group( 3 ) )
	if shader or not isCompiled:
		for m in FUNCTION.finditer( source ):
			depth, end = 0, m.end() - 1
			while end < len( source ):
				depth += ( source[end] == '{' ) - ( source[end] == '}' )
				end += 1
				if depth == 0:
					break
			scope, _, name = m.group( 2 ).rpartition( '::' )
			if name in ( 'main', 'if', 'for', 'while', 'switch' ):
				continue
			kind = 'shader function' if shader else 'method' if scope else 'function'
			Add( kind, name, scope + '::' if scope else '', m.group( 1 ).strip() + ' ' + m.group( 2 ) + m.group( 3 ), m.start( 1 ), body = source[m.start():end] )
	return items

def Collect( build ):
	jobs = Jobs( build )
	items = {}
	compiled = set()
	with multiprocessing.Pool() as pool:
		for path, bad, found in pool.imap_unordered( Read, jobs, 1 ):
			if bad:
				print( 'not read completely:', path[len( ROOT ):], bad, file = sys.stderr )
			compiled.add( path[len( ROOT ):] )
			for item in found:
				compiled.add( item['file'] )
				Merge( items, item )
	files = subprocess.run( [ 'git', 'ls-files', '--cached', '--others', '--exclude-standard', 'neo' ], cwd = ROOT, capture_output = True, text = True ).stdout.split( '\n' )
	for file in files:
		if SKIP.search( file ) or not ( re.search( r'\.(cpp|h|c|mm)$', file ) or re.search( r'shaders/\w+\.(glsl|comp|frag|vert|mesh|task)$', file ) ):
			continue
		if not os.path.exists( ROOT + file ):
			continue
		for item in ReadText( file, file in compiled ):
			Merge( items, item )
	return list( items.values() )

def Merge( items, item ):
	"""a declaration and its definition are one thing, and so are the copies of id's code in game and d3xp"""
	item['files'] = [ item['file'] ]
	key = item['usr'].replace( 'neo/d3xp/', 'neo/game/' )
	old = items.get( key )
	if old is None:
		items[key] = item
		return
	for file in item['files']:
		if file not in old['files']:
			old['files'].append( file )
	if len( item['what'] ) > len( old['what'] ) and item['what'] not in old['what']:
		old['what'] = item['what']
	if ( item['text'].startswith( 'virtual' ) or item['text'].startswith( 'static' ) ) and not old['text'].startswith( ( 'virtual', 'static' ) ):
		old['text'] = item['text']
	if item['body'] and ( not old['body'] or ( old['file'].startswith( 'neo/d3xp' ) and not item['file'].startswith( 'neo/d3xp' ) ) ):
		old['body'], old['file'], old['line'] = item['body'], item['file'], item['line']
	elif not old['body'] and old['file'].startswith( 'neo/d3xp' ) and not item['file'].startswith( 'neo/d3xp' ):
		old['file'], old['line'] = item['file'], item['line']

# ------------------------------------------------------------------------------------------------------------------
# output

def IsOurs( file ):
	return 'Dhewm3Enhanced contributors' in Source( ROOT + file )[:1500]

def Area( file ):
	folder = os.path.dirname( file[4:] )
	if file.startswith( SHADERS ):
		return 'shaders'
	return folder.replace( '/', '-' ) or 'neo'

def Order( item ):
	return ( item['file'], item['scope'] + ( item['name'] + '::' if item['kind'] in ( 'class', 'struct' ) else '' ),
		KINDS.index( item['kind'] ), item['text'] )

def Write( items ):
	os.makedirs( OUT, exist_ok = True )
	for name in os.listdir( OUT ):
		if name.endswith( '.md' ):
			os.remove( OUT + name )
	areas = collections.defaultdict( list )
	for item in items:
		areas[Area( item['file'] )].append( item )
	index = [ '# Everything the code has', '',
		'Look here before you write a class or a function: `python3 tools/api/api.py find <words>` searches names and descriptions.',
		'Made from the source by `tools/api/api.py make`, so change the comment in the code, not these files. After a merge run it again.', '',
		'- What is the same in `game` and `d3xp` is listed once, under `game`.',
		'- Variables inside of functions are left out.',
		'- Code for Windows and macOS only is read more simply: functions and methods, no members.',
		'- "ours" after a file name: written for this project. The other files are id Software\'s or dhewm3\'s, some with changes of ours.', '',
		'| List | ' + ' | '.join( k + 's' if not k.endswith( 's' ) else k + 'es' for k in KINDS ) + ' |', '| --- |' + ' ---: |' * len( KINDS ) ]
	total = collections.Counter()
	for area in sorted( areas ):
		found = sorted( areas[area], key = Order )
		count = collections.Counter( i['kind'] for i in found )
		total += count
		index.append( '| [%s](%s.md) | ' % ( area, area ) + ' | '.join( str( count[k] or '' ) for k in KINDS ) + ' |' )
		out = [ '# ' + area, '', 'Made by tools/api/api.py, see [README](README.md).' ]
		file = None
		for item in found:
			if item['file'] != file:
				file = item['file']
				out += [ '', '## ' + file + ( ' (ours)' if IsOurs( file ) else '' ), '' ]
			line = '- %s `%s`' % ( item['kind'], item['text'].replace( '`', "'" ) )
			if item['what']:
				line += ' ' + item['what'].replace( '<', '&lt;' )
			out.append( line )
		open( OUT + area + '.md', 'w', encoding = 'utf-8', newline = '\n' ).write( '\n'.join( out ) + '\n' )
	index += [ '| **All** | ' + ' | '.join( str( total[k] ) for k in KINDS ) + ' |', '' ]
	open( OUT + 'README.md', 'w', encoding = 'utf-8', newline = '\n' ).write( '\n'.join( index ) )
	print( sum( total.values() ), dict( total ) )

def WritePage( items, path ):
	"""index.html and its data, to be served together"""
	os.makedirs( path, exist_ok = True )
	files = sorted( set( i['file'] for i in items ) )
	number = { f: n for n, f in enumerate( files ) }
	rows = [ [ KINDS.index( i['kind'] ), i['text'], i['what'], number[i['file']], i['line'] ] for i in sorted( items, key = Order ) ]
	commit = subprocess.run( [ 'git', 'rev-parse', 'HEAD' ], cwd = ROOT, capture_output = True, text = True ).stdout.strip()
	head = json.dumps( dict( commit = commit, kinds = KINDS, topics = Topics(), files = [ [ f, int( IsOurs( f ) ) ] for f in files ] ) )
	with open( path + '/api.json', 'w', encoding = 'utf-8' ) as out:
		out.write( '[\n' + ',\n'.join( [ head ] + [ json.dumps( r, separators = ( ',', ':' ), ensure_ascii = False ) for r in rows ] ) + '\n]\n' )
	shutil.copyfile( HERE + 'page.html', path + '/index.html' )

# ------------------------------------------------------------------------------------------------------------------
# find

def Topics():
	return [ line.split() for line in open( HERE + 'topics.txt', encoding = 'utf-8' ) if line.strip() and line[0] != '#' ]

def Find( words, limit ):
	"""
	Every word has to be in the name, the description or the file name, itself or one that means the same.
	The word itself counts more, and so does a name.
	"""
	words = [ w.lower() for w in words ]
	same = [ set( sum( ( t for t in Topics() if w in t ), [] ) ) - { w } for w in words ]
	hits = []
	for name in sorted( os.listdir( OUT ) ):
		if not name.endswith( '.md' ) or name == 'README.md':
			continue
		file = ''
		for line in open( OUT + name, encoding = 'utf-8' ):
			if line.startswith( '## ' ):
				file = line[3:].strip()
			elif line.startswith( '- ' ):
				low = line.lower()
				code = low.split( '`' )[1]
				low += file.lower()
				score = 0
				for w, others in zip( words, same ):
					if w in low:
						score += 6 if w in code else 4
					elif any( o in low for o in others ):
						score += 2 if any( o in code for o in others ) else 1
					else:
						break
				else:
					# a class is what to extend, so those first
					score += 6 if line.startswith( '- class' ) else line.startswith( ( '- function', '- method', '- shader' ) )
					hits.append( ( -score, len( code ), file, line[2:].strip() ) )
	hits.sort()
	for _, _, file, line in hits[:limit]:
		print( line + '\n\t' + file )
	print( '%d found%s' % ( len( hits ), ', the first %d shown' % limit if len( hits ) > limit else '' ) )

# ------------------------------------------------------------------------------------------------------------------
# dups

TOKEN = re.compile( r'"(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\'|[A-Za-z_]\w*|\d[\w.]*|->|::|[-+*/=<>!&|]=|&&|\|\||\S' )
KEYWORDS = set( 'if else for while do switch case return break continue const float int bool void static'.split() )
WINDOW = 7

def Shape( body ):
	"""the body as short runs of tokens, without the names of things"""
	at = body.find( '{' )
	body = re.sub( r'//[^\n]*|/\*.*?\*/', ' ', body[at:], flags = re.S )
	tokens = TOKEN.findall( body )
	plain = []
	for i, t in enumerate( tokens ):
		if re.match( r'[A-Za-z_]', t ) and t not in KEYWORDS:
			plain.append( t if i + 1 < len( tokens ) and tokens[i + 1] == '(' else 'x' )
		elif t[0].isdigit():
			plain.append( '1' )
		else:
			plain.append( t )
	return len( tokens ), set( hash( tuple( plain[i:i + WINDOW] ) ) for i in range( len( plain ) - WINDOW + 1 ) )

def Dups( items, minTokens, minShare, everything ):
	functions = []
	for item in items:
		if not item['body']:
			continue
		num, shape = Shape( item['body'] )
		if num >= minTokens and shape:
			functions.append( ( item, num, shape, IsOurs( item['file'] ) ) )
	where = collections.defaultdict( list )
	for i, f in enumerate( functions ):
		for s in f[2]:
			where[s].append( i )
	common = collections.Counter()
	for list_ in where.values():
		if 2 <= len( list_ ) <= 40:
			for a in range( len( list_ ) ):
				for b in range( a + 1, len( list_ ) ):
					common[( list_[a], list_[b] )] += 1
	pairs = []
	for ( a, b ), n in common.items():
		fa, fb = functions[a], functions[b]
		if not everything and not fa[3] and not fb[3]:
			continue
		share = n / min( len( fa[2] ), len( fb[2] ) )
		if share >= minShare and max( fa[1], fb[1] ) < 4 * min( fa[1], fb[1] ):
			pairs.append( ( share * min( fa[1], fb[1] ), share, fa, fb ) )
	pairs.sort( key = lambda p: -p[0] )
	print( '# Functions with nearly the same body' )
	for _, share, fa, fb in pairs:
		print( '%3d %% of %4d tokens  %s%s (%s:%d)  =  %s%s (%s:%d)' % ( share * 100, min( fa[1], fb[1] ), fa[0]['scope'], fa[0]['name'], fa[0]['file'][4:], fa[0]['line'],
			fb[0]['scope'], fb[0]['name'], fb[0]['file'][4:], fb[0]['line'] ) )
	print( '\n# Names that exist more than once' )
	names = collections.defaultdict( set )
	for item in items:
		if item['kind'] in ( 'function', 'class', 'struct', 'shader function' ) and not item['scope']:
			names[( item['kind'] == 'shader function', item['name'].lower() )].add( item['file'] )
	for ( _, name ), files in sorted( names.items() ):
		if len( files ) > 1 and ( everything or any( IsOurs( f ) for f in files ) ):
			print( name + ': ' + ', '.join( sorted( f[4:] for f in files ) ) )

# ------------------------------------------------------------------------------------------------------------------

def Main():
	parser = argparse.ArgumentParser( description = __doc__, formatter_class = argparse.RawDescriptionHelpFormatter )
	parser.add_argument( 'what', choices = [ 'find', 'make', 'dups' ] )
	parser.add_argument( 'words', nargs = '*' )
	parser.add_argument( '--build', default = ROOT + 'build', help = 'folder with compile_commands.json' )
	parser.add_argument( '--page', help = 'make: also write a page for the browser into this folder' )
	parser.add_argument( '--limit', type = int, default = 40, help = 'find: how many to show' )
	parser.add_argument( '--tokens', type = int, default = 45, help = 'dups: shorter functions are left out' )
	parser.add_argument( '--share', type = float, default = 0.55, help = 'dups: how much of the shorter one has to be the same' )
	parser.add_argument( '--all', action = 'store_true', help = 'dups: also where both are id\'s' )
	parser.add_argument( '--cache', help = 'keep what was read from the code in this file, for trying things out' )
	args = parser.parse_args()
	if args.what == 'find':
		Find( args.words, args.limit )
		return
	if args.cache and os.path.exists( args.cache ):
		items = pickle.load( open( args.cache, 'rb' ) )
	else:
		items = Collect( os.path.abspath( args.build ) )
		if args.cache:
			pickle.dump( items, open( args.cache, 'wb' ) )
	if args.what == 'make':
		Write( items )
		if args.page:
			WritePage( items, args.page )
	else:
		Dups( items, args.tokens, args.share, args.all )

if __name__ == '__main__':
	Main()

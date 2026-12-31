/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Studio's material editor: create new materials and change existing ones, with a live preview
// rendered by the engine. The material's source text is what gets edited: the Form view turns it into
// fields (keywords, flags, stages with their images and options), the Text view shows it as written.
// The preview parses the text into a private material, so nothing in the map changes until Save,
// which writes the definition into its .mtr file (new materials go to studio_materialFile).

#include "framework/Common.h"

#if !defined( IMGUI_DISABLE ) && !defined( ID_DEDICATED )

#define IMGUI_DEFINE_MATH_OPERATORS
#include "framework/studio/StudioLocal.h"

#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "framework/FileSystem.h"
#include "renderer/tr_local.h"
#include "renderer/ModelManager.h"
#include "sys/sys_imgui.h"
#include "libs/imgui/imgui_internal.h"

static idCVar studio_materialFile( "studio_materialFile", "materials/studio_materials.mtr", CVAR_SYSTEM | CVAR_ARCHIVE,
	"Studio editor: the .mtr file the material editor writes new materials to" );

// the preview parses the edited text into this material, so the real one stays as saved until Save
static const char *MATED_PREVIEW_NAME = "_studio_material_preview";
static const char *MATED_PREVIEW_FILE = "materials/_studio_material_preview.mtr";
static const char *MATED_IMPLICIT_FILE = "<implicit file>";
static const int MATED_UNDO_STEPS = 100;

enum matEdShape_t {
	MATED_SPHERE,
	MATED_CUBE,
	MATED_PLANE,
	MATED_SHAPE_COUNT
};

enum matEdKeywordType_t {
	KW_FLAG,		// a bare keyword: present or not
	KW_VALUE,		// keyword followed by a value
	KW_IMAGE,		// keyword followed by an image (with the image browser)
	KW_TEXT			// keyword followed by a quoted text
};

struct matEdKeyword_t {
	const char *		name;
	matEdKeywordType_t	type;
	const char *		help;
};

// the material keywords the Form view shows as fields; everything else is kept in "Other keywords"
static const matEdKeyword_t matKeywords[] = {
	{ "description",		KW_TEXT,	"Text the editors show for this material" },
	{ "qer_editorimage",	KW_IMAGE,	"Image the material browser shows (else the first stage's image)" },
	{ "pbrMap",				KW_IMAGE,	"Packed PBR texture: red = ambient occlusion, green = roughness, blue = metalness (r_pbr 1)" },
	{ "pbrParms",			KW_VALUE,	"Roughness and metalness used without a PBR map, for example: 0.5 0" },
	{ "displacementMap",	KW_IMAGE,	"Height map that map brushes and patches get real 3D geometry from" },
	{ "displacementParms",	KW_VALUE,	"Displacement scale and bias, for example: 4 0.5" },
	{ "twoSided",			KW_FLAG,	"Draw both sides of every face" },
	{ "translucent",		KW_FLAG,	"Blended over what is behind it; casts no shadows" },
	{ "noShadows",			KW_FLAG,	"Casts no shadows" },
	{ "noSelfShadow",		KW_FLAG,	"Doesn't shadow itself" },
	{ "forceShadows",		KW_FLAG,	"Casts shadows even when translucent" },
	{ "forceOpaque",		KW_FLAG,	"Treated as opaque even with blended stages" },
	{ "nonsolid",			KW_FLAG,	"Players, monsters and objects pass through it" },
	{ "noimpact",			KW_FLAG,	"Shots leave no marks on it" },
	{ "playerclip",			KW_FLAG,	"Blocks only players" },
	{ "monsterclip",		KW_FLAG,	"Blocks only monsters" },
	{ "ladder",				KW_FLAG,	"Players can climb it" },
	{ "polygonOffset",		KW_FLAG,	"Drawn slightly in front of the surface it lies on (decals)" },
	{ "noFog",				KW_FLAG,	"Fog lights don't fog it" },
	{ "unsmoothedTangents",	KW_FLAG,	"Faceted bump mapping, for hard edged models" },
	{ "subsurface",			KW_FLAG,	"Skin-like subsurface scattering (r_sss 1)" },
};
static const int NUM_MAT_KEYWORDS = sizeof( matKeywords ) / sizeof( matKeywords[0] );

static const char *matSurfaceTypes[] = { "metal", "stone", "flesh", "wood", "cardboard", "liquid", "glass", "plastic", "ricochet" };
static const int NUM_MAT_SURFACE_TYPES = sizeof( matSurfaceTypes ) / sizeof( matSurfaceTypes[0] );

static const char *matSortValues[] = { "subview", "opaque", "decal", "far", "medium", "close", "almostNearest", "nearest", "postProcess", "portalSky" };
static const int NUM_MAT_SORT_VALUES = sizeof( matSortValues ) / sizeof( matSortValues[0] );

struct matEdBlend_t {
	const char *		label;
	const char *		value;		// NULL = typed in by hand
};

static const matEdBlend_t matBlends[] = {
	{ "Diffuse (lit colour)",	"diffusemap" },
	{ "Bump (normal map)",		"bumpmap" },
	{ "Specular (lit shine)",	"specularmap" },
	{ "Add (glow)",				"add" },
	{ "Blend (alpha)",			"blend" },
	{ "Filter (multiply)",		"filter" },
	{ "Modulate",				"modulate" },
	{ "None (depth only)",		"none" },
	{ "Opaque (no blend)",		"" },
	{ "Custom GL blend",		NULL },
};
static const int NUM_MAT_BLENDS = sizeof( matBlends ) / sizeof( matBlends[0] );

struct matEdSnippet_t {
	const char *		label;
	const char *		line;
};

static const matEdSnippet_t matStageSnippets[] = {
	{ "Alpha test (cut out)",		"alphaTest 0.5" },
	{ "Vertex colour",				"vertexColor" },
	{ "Inverse vertex colour",		"inverseVertexColor" },
	{ "Colour",						"color 1, 1, 1, 1" },
	{ "Brightness",					"rgb 1" },
	{ "Opacity",					"alpha 1" },
	{ "Pulse with time",			"rgb 0.5 + 0.5 * sintable[ time * 0.5 ]" },
	{ "Scroll",						"scroll time * 0.1, 0" },
	{ "Scale",						"scale 2, 2" },
	{ "Centre scale",				"centerScale 1, 1" },
	{ "Rotate",						"rotate time * 0.1" },
	{ "Clamp (no tiling)",			"clamp" },
	{ "Zero clamp",					"zeroclamp" },
	{ "High quality (no compression)", "highquality" },
	{ "Write colour only",			"maskAlpha" },
	{ "Don't write depth",			"maskDepth" },
	{ "Only when parm7 is on",		"if ( parm7 > 0 )" },
};
static const int NUM_MAT_STAGE_SNIPPETS = sizeof( matStageSnippets ) / sizeof( matStageSnippets[0] );

static const matEdSnippet_t matGlobalSnippets[] = {
	{ "Sprite (faces the camera)",	"deform sprite" },
	{ "Tube (turns around its length)", "deform tube" },
	{ "Flare",						"deform flare 16" },
	{ "Wobble",						"deform turbulent sinTable 0.03 time * 0.1 10" },
	{ "Grass sway",					"sway 2 0.5 64" },
	{ "Decal fade",					"decalInfo 10 30 ( 1 1 1 1 ) ( 0 0 0 0 )" },
	{ "GUI surface",				"guiSurf guis/test.gui" },
	{ "Light falloff image",		"lightFalloffImage makeintensity( lights/squarelight1a )" },
	{ "Fog light",					"fogLight" },
	{ "Blend light",				"blendLight" },
	{ "Ambient light",				"ambientLight" },
	{ "Mirror",						"mirror" },
	{ "Subsurface strength",		"subsurfaceParms 0.6 1" },
	{ "Discrete (decal surfaces)",	"discrete" },
};
static const int NUM_MAT_GLOBAL_SNIPPETS = sizeof( matGlobalSnippets ) / sizeof( matGlobalSnippets[0] );

struct matEdTemplate_t {
	const char *		label;
	const char *		body;
};

// built in images only (_white, _flat, _black), so every template renders before an image is picked
static const matEdTemplate_t matTemplates[] = {
	{ "Lit surface",	"\tdiffusemap\t_white\n\tbumpmap\t\t_flat\n\tspecularmap\t_black\n" },
	{ "Lit + glow",		"\tdiffusemap\t_white\n\tbumpmap\t\t_flat\n\tspecularmap\t_black\n\t{\n\t\tblend\tadd\n\t\tmap\t\t_black\n\t}\n" },
	{ "Cut out (grates, fences)", "\tnoShadows\n\ttwoSided\n\t{\n\t\tblend\tdiffusemap\n\t\tmap\t\t_white\n\t\talphaTest\t0.5\n\t}\n\tbumpmap\t\t_flat\n" },
	{ "Glass",			"\ttranslucent\n\tnoShadows\n\ttwoSided\n\t{\n\t\tblend\tblend\n\t\tmap\t\t_white\n\t\talpha\t0.25\n\t}\n" },
	{ "Unlit glow",		"\ttranslucent\n\tnoShadows\n\t{\n\t\tblend\tadd\n\t\tmap\t\t_white\n\t}\n" },
	{ "Decal",			"\tpolygonOffset\t1\n\tdiscrete\n\tnoShadows\n\tnonsolid\n\tnoimpact\n\tsort\tdecal\n\t{\n\t\tblend\tblend\n\t\tmap\t\t_white\n\t\tvertexColor\n\t}\n" },
	{ "Empty",			"" },
};
static const int NUM_MAT_TEMPLATES = sizeof( matTemplates ) / sizeof( matTemplates[0] );

// one stage of the Form view
struct matEdStage_t {
	bool				compact;	// written as "diffusemap image" instead of a { } block
	idStr				blend;
	idStr				map;
	idStr				options;	// every other line of the stage, as typed
};

enum matEdPending_t {
	PENDING_NONE,
	PENDING_OPEN,
	PENDING_TEMPLATE,
	PENDING_COPY
};

/*
===============================================================================

	idStudioMaterialEditor

	The material editor's window, see the top of this file.

===============================================================================
*/

class idStudioMaterialEditor {
public:
	bool				open;
	bool				focused;

	idStr				name;			// what Save writes it as
	idStr				loadedName;		// the material this text came from ("" = new)
	idStr				body;			// the definition between its outer braces: the edited source
	idStr				savedBody;

	// Form view, parsed from body whenever body changes outside the form
	bool				formStale;
	idStrList			keywords;		// lines the form shows as fields
	idStr				otherKeywords;	// every other material level line, as typed
	idList<matEdStage_t>	stages;
	int					selectedStage;
	int					view;			// 0 form, 1 text

	// undo: whole texts, one step per finished edit
	idStr				snapshot;
	bool				editedSinceSnapshot;
	idStrList			undo;
	idStrList			redo;

	// preview
	idStudioPreview		preview;
	idRenderModel *		shapes[ MATED_SHAPE_COUNT ];
	idRenderModel *		previewModel;	// the shape the preview entity shows
	float				shapeTiles[ MATED_SHAPE_COUNT ];
	int					shape;
	float				tiles;
	bool				previewStale;
	bool				previewFailed;

	// popups
	bool				openRequest;
	bool				imageRequest;
	bool				discardRequest;
	bool				overwriteRequest;
	matEdPending_t		pending;
	idStr				pendingName;
	int					pendingTemplate;
	char				openFilter[128];
	idList<int>			openList;
	int					openListCount;
	idStr				openListFilter;
	char				imageFilter[128];
	idStrList			imageFiles;
	idList<int>			imageList;
	idStr				imageListFilter;
	idStr				imageHovered;
	int					imageTarget;	// stage index, or -1 for imageKeyword
	idStr				imageKeyword;

						idStudioMaterialEditor( void );
};

static idStudioMaterialEditor *me = NULL;

/*
====================
idStudioMaterialEditor::idStudioMaterialEditor
====================
*/
idStudioMaterialEditor::idStudioMaterialEditor( void ) : preview( "_studioMaterialPreview" ) {
	open = focused = false;
	formStale = true;
	selectedStage = 0;
	view = 0;
	editedSinceSnapshot = false;
	for ( int i = 0; i < MATED_SHAPE_COUNT; i++ ) {
		shapes[i] = NULL;
		shapeTiles[i] = 0.0f;
	}
	previewModel = NULL;
	shape = MATED_SPHERE;
	tiles = 1.0f;
	previewStale = true;
	previewFailed = false;
	openRequest = imageRequest = discardRequest = overwriteRequest = false;
	pending = PENDING_NONE;
	pendingTemplate = 0;
	openFilter[0] = imageFilter[0] = '\0';
	openListCount = -1;
	imageTarget = -1;
}

/*
===============================================================================

	Text <-> form

===============================================================================
*/

/*
====================
TrimText
====================
*/
static idStr TrimText( const char *s ) {
	int start = 0;
	int end = idStr::Length( s );
	while ( start < end && (unsigned char)s[start] <= ' ' ) {
		start++;
	}
	while ( end > start && (unsigned char)s[end - 1] <= ' ' ) {
		end--;
	}
	idStr out;
	out.Append( s + start, end - start );
	return out;
}

/*
====================
SplitFirstWord

	Splits "keyword  rest of line" into its first word and the trimmed rest
====================
*/
static void SplitFirstWord( const idStr &line, idStr &word, idStr &rest ) {
	int i = 0;
	while ( i < line.Length() && (unsigned char)line[i] > ' ' ) {
		i++;
	}
	word = line.Left( i );
	rest = TrimText( line.c_str() + i );
}

/*
====================
IsShorthandStage
====================
*/
static bool IsShorthandStage( const char *word ) {
	return !idStr::Icmp( word, "diffusemap" ) || !idStr::Icmp( word, "bumpmap" ) || !idStr::Icmp( word, "specularmap" );
}

/*
====================
KeywordIndex
====================
*/
static int KeywordIndex( const char *word ) {
	for ( int i = 0; i < NUM_MAT_KEYWORDS; i++ ) {
		if ( !idStr::Icmp( word, matKeywords[i].name ) ) {
			return i;
		}
	}
	return -1;
}

/*
====================
SurfaceTypeIndex
====================
*/
static int SurfaceTypeIndex( const char *word ) {
	for ( int i = 0; i < NUM_MAT_SURFACE_TYPES; i++ ) {
		if ( !idStr::Icmp( word, matSurfaceTypes[i] ) ) {
			return i;
		}
	}
	return -1;
}

/*
====================
IsFormKeyword

	A material level line the form shows as a field
====================
*/
static bool IsFormKeyword( const idStr &line ) {
	idStr word, rest;
	SplitFirstWord( line, word, rest );
	return KeywordIndex( word ) >= 0 || SurfaceTypeIndex( word ) >= 0 || !word.Icmp( "sort" );
}

/*
===============================================================================

	idStudioMaterialParser

	Splits material text into statements by line and by braces, outside comments and quotes, the
	way the material parser reads it for every material written one statement per line. A line that
	holds several statements stays together as one option line, so nothing is lost either way.

===============================================================================
*/

class idStudioMaterialParser {
public:
	idStrList *				keywords;
	idStr *					otherKeywords;
	idList<matEdStage_t> *	stages;
	int						depth;
	int						stage;

	void					Statement( const idStr &raw );
	void					Open( void );
	void					Close( void );
	void					Parse( const char *text );
};

/*
====================
SingleValue

	True when the rest of a blend or map line is its value alone, not more statements on the same line
	("blend add map x" stays an option line): GL_ factors and image programs may contain spaces
====================
*/
static bool SingleValue( const idStr &rest, bool isBlend ) {
	if ( isBlend ? idStr::FindText( rest, "gl_", false ) >= 0 : rest.Find( '(' ) >= 0 ) {
		return true;
	}
	for ( int i = 0; i < rest.Length(); i++ ) {
		if ( (unsigned char)rest[i] <= ' ' ) {
			return false;
		}
	}
	return true;
}

/*
====================
idStudioMaterialParser::Statement
====================
*/
void idStudioMaterialParser::Statement( const idStr &raw ) {
	const idStr line = TrimText( raw );
	if ( !line.Length() ) {
		return;
	}
	idStr word, rest;
	SplitFirstWord( line, word, rest );
	if ( depth == 0 ) {
		if ( IsShorthandStage( word ) ) {
			matEdStage_t &s = stages->Alloc();
			s.compact = true;
			s.blend = word;
			s.map = rest;
		} else if ( IsFormKeyword( line ) ) {
			keywords->Append( line );
		} else {
			*otherKeywords += line;
			*otherKeywords += "\n";
		}
		return;
	}
	matEdStage_t &s = (*stages)[ stage ];
	if ( depth == 1 && !word.Icmp( "blend" ) && !s.blend.Length() && rest.Length() && SingleValue( rest, true ) ) {
		s.blend = rest;
	} else if ( depth == 1 && !word.Icmp( "map" ) && !s.map.Length() && rest.Length() && SingleValue( rest, false ) ) {
		s.map = rest;
	} else {
		s.options += line;
		s.options += "\n";
	}
}

/*
====================
idStudioMaterialParser::Open
====================
*/
void idStudioMaterialParser::Open( void ) {
	depth++;
	if ( depth == 1 ) {
		matEdStage_t &s = stages->Alloc();
		s.compact = false;
		stage = stages->Num() - 1;
	} else {
		(*stages)[ stage ].options += "{\n";
	}
}

/*
====================
idStudioMaterialParser::Close
====================
*/
void idStudioMaterialParser::Close( void ) {
	if ( depth >= 2 ) {
		(*stages)[ stage ].options += "}\n";
	}
	if ( depth > 0 ) {
		depth--;
	}
}

/*
====================
idStudioMaterialParser::Parse
====================
*/
void idStudioMaterialParser::Parse( const char *text ) {
	keywords->Clear();
	otherKeywords->Clear();
	stages->Clear();
	depth = 0;
	stage = -1;
	idStr seg;
	bool blockComment = false;
	for ( const char *p = text; ; p++ ) {
		const char c = *p;
		if ( blockComment ) {
			if ( !c ) {
				break;
			}
			if ( c == '*' && p[1] == '/' ) {
				blockComment = false;
				p++;
			}
			continue;
		}
		if ( !c || c == '\n' ) {
			Statement( seg );
			seg.Clear();
			if ( !c ) {
				break;
			}
			continue;
		}
		if ( c == '"' ) {
			// quoted text is copied as it is, braces and slashes included
			seg += c;
			for ( p++; *p && *p != '"' && *p != '\n'; p++ ) {
				seg += *p;
			}
			if ( *p == '"' ) {
				seg += '"';
			} else {
				p--;
			}
			continue;
		}
		if ( c == '/' && p[1] == '/' ) {
			while ( p[1] && p[1] != '\n' ) {
				p++;
			}
			continue;
		}
		if ( c == '/' && p[1] == '*' ) {
			blockComment = true;
			p++;
			continue;
		}
		if ( c == '{' || c == '}' ) {
			Statement( seg );
			seg.Clear();
			if ( c == '{' ) {
				Open();
			} else {
				Close();
			}
			continue;
		}
		if ( c == '\r' ) {
			continue;
		}
		seg += c;
	}
}

/*
====================
AppendLines
====================
*/
static void AppendLines( idStr &out, const char *text, const char *indent ) {
	idStr line;
	for ( const char *p = text; ; p++ ) {
		if ( !*p || *p == '\n' ) {
			const idStr t = TrimText( line );
			if ( t.Length() ) {
				out += indent;
				out += t;
				out += "\n";
			}
			line.Clear();
			if ( !*p ) {
				break;
			}
			continue;
		}
		line += *p;
	}
}

/*
====================
StageCanBeCompact
====================
*/
static bool StageCanBeCompact( const matEdStage_t &s ) {
	return IsShorthandStage( s.blend ) && s.map.Length() && !TrimText( s.options ).Length();
}

/*
====================
WriteBody
====================
*/
static idStr WriteBody( void ) {
	idStr out;
	for ( int i = 0; i < me->keywords.Num(); i++ ) {
		AppendLines( out, me->keywords[i], "\t" );
	}
	AppendLines( out, me->otherKeywords, "\t" );
	for ( int i = 0; i < me->stages.Num(); i++ ) {
		const matEdStage_t &s = me->stages[i];
		if ( s.compact && StageCanBeCompact( s ) ) {
			out += "\t";
			out += s.blend;
			out += "\t";
			out += s.map;
			out += "\n";
			continue;
		}
		out += "\t{\n";
		if ( s.blend.Length() ) {
			out += "\t\tblend\t";
			out += s.blend;
			out += "\n";
		}
		if ( s.map.Length() ) {
			out += "\t\tmap\t\t";
			out += s.map;
			out += "\n";
		}
		AppendLines( out, s.options, "\t\t" );
		out += "\t}\n";
	}
	return out;
}

/*
====================
ParseForm
====================
*/
static void ParseForm( void ) {
	idStudioMaterialParser parser;
	parser.keywords = &me->keywords;
	parser.otherKeywords = &me->otherKeywords;
	parser.stages = &me->stages;
	parser.Parse( me->body );
	me->selectedStage = idMath::ClampInt( 0, Max( me->stages.Num() - 1, 0 ), me->selectedStage );
	me->formStale = false;
}

/*
===============================================================================

	Editing, undo, loading and saving

===============================================================================
*/

/*
====================
TextEdited
====================
*/
static void TextEdited( void ) {
	me->editedSinceSnapshot = true;
	me->previewStale = true;
}

/*
====================
FormEdited
====================
*/
static void FormEdited( void ) {
	me->body = WriteBody();
	TextEdited();
}

/*
====================
CommitUndo

	One undo step per finished edit: a dragged slider or a typed word is one step
====================
*/
static void CommitUndo( bool force ) {
	if ( !me->editedSinceSnapshot || ( !force && ImGui::IsAnyItemActive() ) ) {
		return;
	}
	if ( me->snapshot != me->body ) {
		me->undo.Append( me->snapshot );
		if ( me->undo.Num() > MATED_UNDO_STEPS ) {
			me->undo.RemoveIndex( 0 );
		}
		me->redo.Clear();
	}
	me->snapshot = me->body;
	me->editedSinceSnapshot = false;
}

/*
====================
UndoRedo
====================
*/
static void UndoRedo( bool isRedo ) {
	CommitUndo( true );
	idStrList &from = isRedo ? me->redo : me->undo;
	idStrList &to = isRedo ? me->undo : me->redo;
	if ( !from.Num() ) {
		return;
	}
	to.Append( me->body );
	me->body = from[ from.Num() - 1 ];
	from.RemoveIndex( from.Num() - 1 );
	me->snapshot = me->body;
	me->formStale = true;
	me->previewStale = true;
	ImGui::ClearActiveID();	// a focused text field would otherwise write its old text back
}

/*
====================
ResetText
====================
*/
static void ResetText( const char *name, const char *loadedName, const char *body ) {
	me->name = name;
	me->loadedName = loadedName;
	me->body = body;
	me->savedBody = body;
	me->snapshot = body;
	me->editedSinceSnapshot = false;
	me->undo.Clear();
	me->redo.Clear();
	me->formStale = true;
	me->previewStale = true;
	me->selectedStage = 0;
	ImGui::ClearActiveID();
}

/*
====================
IsModified
====================
*/
static bool IsModified( void ) {
	return me->body != me->savedBody || me->name != me->loadedName;
}

/*
====================
MaterialBody

	The text between the outer braces of a material's definition
====================
*/
static bool MaterialBody( const idMaterial *mat, idStr &body ) {
	const int length = mat->GetTextLength();
	char *text = (char *)Mem_Alloc( length + 1 );
	mat->GetText( text );
	const idStr source = text;
	Mem_Free( text );
	const int open = source.Find( '{' );
	const int close = source.Last( '}' );
	if ( open < 0 || close <= open ) {
		return false;
	}
	body = source.Mid( open + 1, close - open - 1 );
	// drop the blank line the definition's own braces leave, keep everything else as written
	body.StripLeading( '\r' );
	body.StripLeading( '\n' );
	return true;
}

/*
====================
NewMaterialName
====================
*/
static idStr NewMaterialName( void ) {
	for ( int i = 1; ; i++ ) {
		const char *n = va( "textures/studio/material_%d", i );
		if ( !declManager->FindMaterial( n, false ) ) {
			return n;
		}
	}
}

/*
====================
LoadMaterial
====================
*/
static bool LoadMaterial( const char *materialName ) {
	const idMaterial *mat = declManager->FindMaterial( materialName, false );
	if ( !mat ) {
		Studio_Message( true, "there is no material %s", materialName );
		return false;
	}
	idStr body;
	if ( !MaterialBody( mat, body ) ) {
		Studio_Message( true, "couldn't read the definition of %s", mat->GetName() );
		return false;
	}
	// an image used as a material without a definition: editing it makes a real definition
	const bool implicit = !idStr::Icmp( mat->GetFileName(), MATED_IMPLICIT_FILE );
	ResetText( mat->GetName(), implicit ? "" : mat->GetName(), body );
	if ( implicit ) {
		me->savedBody.Clear();
	}
	return true;
}

/*
====================
NewFromTemplate
====================
*/
static void NewFromTemplate( int index ) {
	ResetText( NewMaterialName(), "", matTemplates[ idMath::ClampInt( 0, NUM_MAT_TEMPLATES - 1, index ) ].body );
	me->savedBody = "\x01";	// never saved: counts as modified
}

/*
====================
CopyOfPicked
====================
*/
static void CopyOfPicked( void ) {
	const char *picked = Studio_PickedMaterial();
	if ( !LoadMaterial( picked ) ) {
		return;
	}
	me->name = NewMaterialName();
	me->loadedName.Clear();
	me->savedBody = "\x01";
}

/*
====================
CleanName
====================
*/
static idStr CleanName( const char *in ) {
	idStr n = TrimText( in );
	n.BackSlashesToSlashes();
	n.Replace( " ", "_" );
	n.ToLower();
	return n;
}

/*
====================
SaveMaterial

	Writes the definition into the material's own file, or into studio_materialFile for a new one,
	then reparses the real material so the map and the browser show the saved version at once.
====================
*/
static bool SaveMaterial( bool overwriteConfirmed ) {
	const idStr name = CleanName( me->name );
	if ( !name.Length() || name[0] == '_' || name.Find( '"' ) >= 0 || name.Find( '{' ) >= 0 ) {
		Studio_Message( true, "give the material a name like textures/mylevel/wall" );
		return false;
	}
	const idMaterial *existing = declManager->FindMaterial( name, false );
	if ( existing && !idStr::Icmp( existing->GetFileName(), MATED_IMPLICIT_FILE ) ) {
		Studio_Message( true, "%s is already used as an image without a definition: pick another name", name.c_str() );
		return false;
	}
	if ( existing && name.Icmp( me->loadedName ) && !overwriteConfirmed ) {
		me->overwriteRequest = true;	// asks first, then saves again
		return false;
	}
	const idStr fileName = existing ? existing->GetFileName() : studio_materialFile.GetString();

	idStr text = name;
	text += "\n{\n";
	text += me->body;
	if ( me->body.Length() && me->body[ me->body.Length() - 1 ] != '\n' ) {
		text += "\n";
	}
	text += "}";

	idDecl *decl = declManager->CreateNewDecl( DECL_MATERIAL, name, fileName );
	decl->SetText( text );
	if ( !decl->ReplaceSourceFileText() ) {
		Studio_Message( true, "couldn't write %s (see the console)", fileName.c_str() );
		return false;
	}
	decl->Invalidate();				// parse the new text on its next use
	declManager->FindMaterial( name );	// ...which is now, before the renderer draws it again
	me->name = name;
	me->loadedName = name;
	me->savedBody = me->body;
	Studio_MaterialsChanged();
	Studio_Message( false, "saved %s to %s", name.c_str(), fileName.c_str() );
	return true;
}

/*
===============================================================================

	Preview

===============================================================================
*/

/*
====================
AddPreviewTri
====================
*/
static void AddPreviewTri( idList<idDrawVert> &verts, idList<glIndex_t> &indexes, int a, int b, int c, const idVec3 &outward ) {
	const idVec3 n = ( verts[b].xyz - verts[a].xyz ).Cross( verts[c].xyz - verts[a].xyz );
	if ( n.LengthSqr() < 1e-6f ) {
		return;	// the sphere's poles
	}
	// the renderer's front faces wind clockwise seen from the front (as dmap writes brush faces)
	if ( n * outward > 0.0f ) {
		idSwap( b, c );
	}
	indexes.Append( a );
	indexes.Append( b );
	indexes.Append( c );
}

/*
====================
AddPreviewVert
====================
*/
static int AddPreviewVert( idList<idDrawVert> &verts, const idVec3 &xyz, const idVec3 &normal, float s, float t ) {
	idDrawVert &v = verts.Alloc();
	v.Clear();
	v.xyz = xyz;
	v.normal = normal;
	v.st.Set( s, t );
	v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
	return verts.Num() - 1;
}

/*
====================
BuildPreviewShape
====================
*/
static idRenderModel *BuildPreviewShape( int shape, float tiles ) {
	idList<idDrawVert> verts;
	idList<glIndex_t> indexes;
	const float r = 32.0f;
	if ( shape == MATED_SPHERE ) {
		const int rings = 24;
		const int segs = 48;
		for ( int i = 0; i <= rings; i++ ) {
			const float theta = idMath::PI * i / rings;
			for ( int j = 0; j <= segs; j++ ) {
				const float phi = idMath::TWO_PI * j / segs;
				const idVec3 n( idMath::Sin( theta ) * idMath::Cos( phi ), idMath::Sin( theta ) * idMath::Sin( phi ), idMath::Cos( theta ) );
				// twice around, so a texture keeps its proportions on the sphere
				AddPreviewVert( verts, n * r, n, 2.0f * tiles * j / segs, tiles * i / rings );
			}
		}
		for ( int i = 0; i < rings; i++ ) {
			for ( int j = 0; j < segs; j++ ) {
				const int a = i * ( segs + 1 ) + j;
				const int b = a + 1;
				const int c = a + segs + 1;
				const int d = c + 1;
				const idVec3 out = verts[a].xyz + verts[d].xyz;
				AddPreviewTri( verts, indexes, a, b, d, out );
				AddPreviewTri( verts, indexes, a, d, c, out );
			}
		}
	} else if ( shape == MATED_CUBE ) {
		const float h = r * 0.8f;
		for ( int axis = 0; axis < 3; axis++ ) {
			for ( int sign = -1; sign <= 1; sign += 2 ) {
				idVec3 n( 0, 0, 0 );
				n[axis] = (float)sign;
				const int u = ( axis + 1 ) % 3;
				const int v = ( axis + 2 ) % 3;
				int corner[4];
				for ( int k = 0; k < 4; k++ ) {
					const float cu = ( k == 1 || k == 2 ) ? 1.0f : -1.0f;
					const float cv = ( k >= 2 ) ? 1.0f : -1.0f;
					idVec3 p = n * h;
					p[u] = cu * h;
					p[v] = cv * h;
					corner[k] = AddPreviewVert( verts, p, n, ( cu * 0.5f + 0.5f ) * tiles, ( 0.5f - cv * 0.5f ) * tiles );
				}
				AddPreviewTri( verts, indexes, corner[0], corner[1], corner[2], n );
				AddPreviewTri( verts, indexes, corner[0], corner[2], corner[3], n );
			}
		}
	} else {
		// a square facing -X, the way the camera looks at it from the start
		const idVec3 n( -1.0f, 0.0f, 0.0f );
		int corner[4];
		for ( int k = 0; k < 4; k++ ) {
			const float y = ( k == 1 || k == 2 ) ? -r : r;
			const float z = ( k >= 2 ) ? -r : r;
			// s grows to the right of the screen (-Y), t downwards (-Z)
			corner[k] = AddPreviewVert( verts, idVec3( 0.0f, y, z ), n, ( r - y ) / ( 2.0f * r ) * tiles, ( r - z ) / ( 2.0f * r ) * tiles );
		}
		AddPreviewTri( verts, indexes, corner[0], corner[1], corner[2], n );
		AddPreviewTri( verts, indexes, corner[0], corner[2], corner[3], n );
	}

	idRenderModel *model = renderModelManager->AllocModel();
	model->InitEmpty( va( "_studio_material_shape_%d", shape ) );
	srfTriangles_t *tri = model->AllocSurfaceTriangles( verts.Num(), indexes.Num() );
	tri->numVerts = verts.Num();
	tri->numIndexes = indexes.Num();
	memcpy( tri->verts, verts.Ptr(), verts.Num() * sizeof( idDrawVert ) );
	memcpy( tri->indexes, indexes.Ptr(), indexes.Num() * sizeof( glIndex_t ) );
	tri->generateNormals = false;	// the normals above are exact; tangents are derived from them
	modelSurface_t surf;
	surf.id = 0;
	surf.shader = declManager->FindMaterial( "_default" );
	surf.geometry = tri;
	model->AddSurface( surf );
	model->FinishSurfaces();
	return model;
}

/*
====================
FreePreviewShapes
====================
*/
static void FreePreviewShapes( void ) {
	for ( int i = 0; i < MATED_SHAPE_COUNT; i++ ) {
		if ( me->shapes[i] ) {
			renderModelManager->FreeModel( me->shapes[i] );
			me->shapes[i] = NULL;
		}
	}
}

/*
====================
UpdatePreview

	The preview entity is only rebuilt when the shape, its tiling or the parsed text changed
====================
*/
static void UpdatePreview( bool reframe ) {
	bool changed = reframe;
	idRenderModel *&model = me->shapes[ me->shape ];
	if ( model && me->shapeTiles[ me->shape ] != me->tiles ) {
		if ( me->previewModel == model ) {
			me->preview.DropModel();	// the entity goes before its model does
			me->previewModel = NULL;
		}
		renderModelManager->FreeModel( model );
		model = NULL;
	}
	if ( !model ) {
		model = BuildPreviewShape( me->shape, me->tiles );
		me->shapeTiles[ me->shape ] = me->tiles;
	}
	if ( me->previewStale ) {
		idStr text = MATED_PREVIEW_NAME;
		text += "\n{\n";
		text += me->body;
		text += "\n}";
		idDecl *decl = declManager->CreateNewDecl( DECL_MATERIAL, MATED_PREVIEW_NAME, MATED_PREVIEW_FILE );
		decl->SetText( text );
		decl->Invalidate();
		const idMaterial *mat = declManager->FindMaterial( MATED_PREVIEW_NAME );	// parsed again right away
		me->previewFailed = !mat || mat->GetState() == DS_DEFAULTED;
		me->previewStale = false;
		changed = true;
	}
	if ( changed || me->previewModel != model ) {
		me->preview.SetModel( model, declManager->FindMaterial( MATED_PREVIEW_NAME ), reframe || me->previewModel == NULL );
		me->previewModel = model;
	}
}

/*
===============================================================================

	UI

===============================================================================
*/

/*
====================
ImageThumbnail
====================
*/
static idImage *ImageThumbnail( const char *imageName, textureDepth_t depth ) {
	if ( !imageName || !imageName[0] || strchr( imageName, '(' ) ) {
		return NULL;	// image programs: the material builds those itself
	}
	idImage *img = globalImages->ImageFromFile( imageName, TF_DEFAULT, true, TR_REPEAT, depth );
	if ( !img || img == globalImages->defaultImage || img->type != TT_2D ) {
		return NULL;
	}
	if ( img->texnum == idImage::TEXTURE_NOT_LOADED ) {
		img->Bind();
	}
	return img->texnum == idImage::TEXTURE_NOT_LOADED ? NULL : img;
}

/*
====================
DrawThumbnail
====================
*/
static void DrawThumbnail( const char *imageName, textureDepth_t depth, float size ) {
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy( ImVec2( size, size ) );
	ImDrawList *dl = ImGui::GetWindowDrawList();
	idImage *img = ImageThumbnail( imageName, depth );
	if ( img ) {
		dl->AddImage( ImTextureRef( (ImTextureID)img->texnum ), pos, pos + ImVec2( size, size ) );
	} else {
		dl->AddRectFilled( pos, pos + ImVec2( size, size ), IM_COL32( 50, 52, 58, 255 ) );
	}
	dl->AddRect( pos, pos + ImVec2( size, size ), IM_COL32( 90, 92, 100, 255 ) );
}

/*
====================
RequestImage
====================
*/
static void RequestImage( int stage, const char *keyword ) {
	me->imageTarget = stage;
	me->imageKeyword = keyword ? keyword : "";
	me->imageRequest = true;
}

/*
====================
FindKeywordLine
====================
*/
static int FindKeywordLine( const char *keyword ) {
	for ( int i = 0; i < me->keywords.Num(); i++ ) {
		idStr word, rest;
		SplitFirstWord( me->keywords[i], word, rest );
		if ( !word.Icmp( keyword ) ) {
			return i;
		}
	}
	return -1;
}

/*
====================
KeywordValue
====================
*/
static idStr KeywordValue( const char *keyword, bool &present ) {
	const int i = FindKeywordLine( keyword );
	present = i >= 0;
	if ( !present ) {
		return "";
	}
	idStr word, rest;
	SplitFirstWord( me->keywords[i], word, rest );
	return rest;
}

/*
====================
SetKeyword

	Value NULL takes the keyword out, "" leaves it bare
====================
*/
static void SetKeyword( const char *keyword, const char *value ) {
	const int i = FindKeywordLine( keyword );
	if ( !value ) {
		if ( i >= 0 ) {
			me->keywords.RemoveIndex( i );
		}
		return;
	}
	const idStr line = value[0] ? idStr( keyword ) + " " + value : idStr( keyword );
	if ( i >= 0 ) {
		me->keywords[i] = line;
	} else {
		me->keywords.Append( line );
	}
}

/*
====================
Unquote
====================
*/
static idStr Unquote( const idStr &s ) {
	idStr t = s;
	if ( t.Length() >= 2 && t[0] == '"' && t[ t.Length() - 1 ] == '"' ) {
		t = t.Mid( 1, t.Length() - 2 );
	}
	return t;
}

/*
====================
SnippetMenu
====================
*/
static bool SnippetMenu( const char *label, const matEdSnippet_t *snippets, int count, idStr &target ) {
	bool added = false;
	if ( ImGui::Button( label ) ) {
		ImGui::OpenPopup( label );
	}
	if ( ImGui::BeginPopup( label ) ) {
		for ( int i = 0; i < count; i++ ) {
			if ( ImGui::MenuItem( snippets[i].label, snippets[i].line ) ) {
				if ( target.Length() && target[ target.Length() - 1 ] != '\n' ) {
					target += "\n";
				}
				target += snippets[i].line;
				target += "\n";
				added = true;
			}
		}
		ImGui::EndPopup();
	}
	return added;
}

/*
====================
DrawKeywords
====================
*/
static void DrawKeywords( void ) {
	bool changed = false;
	const float labelW = 140.0f;

	// surface type: a bare keyword out of a list
	int surface = -1;
	int surfaceLine = -1;
	for ( int i = 0; i < me->keywords.Num() && surface < 0; i++ ) {
		idStr word, rest;
		SplitFirstWord( me->keywords[i], word, rest );
		surface = SurfaceTypeIndex( word );
		surfaceLine = surface >= 0 ? i : -1;
	}
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( "Surface" );
	ImGui::SameLine( labelW );
	ImGui::SetNextItemWidth( 160.0f );
	if ( ImGui::BeginCombo( "##surface", surface >= 0 ? matSurfaceTypes[ surface ] : "(none)" ) ) {
		if ( ImGui::Selectable( "(none)", surface < 0 ) && surfaceLine >= 0 ) {
			me->keywords.RemoveIndex( surfaceLine );
			changed = true;
		}
		for ( int i = 0; i < NUM_MAT_SURFACE_TYPES; i++ ) {
			if ( ImGui::Selectable( matSurfaceTypes[i], surface == i ) && surface != i ) {
				if ( surfaceLine >= 0 ) {
					me->keywords[ surfaceLine ] = matSurfaceTypes[i];
				} else {
					me->keywords.Append( matSurfaceTypes[i] );
				}
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Footstep and impact sounds and effects" );
	}

	// sort
	bool present;
	const idStr sort = KeywordValue( "sort", present );
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( "Sort" );
	ImGui::SameLine( labelW );
	ImGui::SetNextItemWidth( 160.0f );
	if ( ImGui::BeginCombo( "##sort", present ? sort.c_str() : "(automatic)" ) ) {
		if ( ImGui::Selectable( "(automatic)", !present ) && present ) {
			SetKeyword( "sort", NULL );
			changed = true;
		}
		for ( int i = 0; i < NUM_MAT_SORT_VALUES; i++ ) {
			if ( ImGui::Selectable( matSortValues[i], present && !sort.Icmp( matSortValues[i] ) ) ) {
				SetKeyword( "sort", matSortValues[i] );
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Drawing order of blended materials" );
	}

	// value and image keywords
	for ( int k = 0; k < NUM_MAT_KEYWORDS; k++ ) {
		const matEdKeyword_t &kw = matKeywords[k];
		if ( kw.type == KW_FLAG ) {
			continue;
		}
		ImGui::PushID( k );
		idStr value = KeywordValue( kw.name, present );
		if ( kw.type == KW_TEXT ) {
			value = Unquote( value );
		}
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( kw.name );
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "%s", kw.help );
		}
		ImGui::SameLine( labelW );
		const float browseW = kw.type == KW_IMAGE ? 70.0f : 0.0f;
		ImGui::SetNextItemWidth( Max( ImGui::GetContentRegionAvail().x - browseW, 80.0f ) );
		if ( Studio_InputString( "##value", value ) ) {
			value = TrimText( value );
			if ( !value.Length() ) {
				SetKeyword( kw.name, NULL );
			} else if ( kw.type == KW_TEXT ) {
				value.Replace( "\"", "'" );
				SetKeyword( kw.name, va( "\"%s\"", value.c_str() ) );
			} else {
				SetKeyword( kw.name, value );
			}
			changed = true;
		}
		if ( kw.type == KW_IMAGE ) {
			ImGui::SameLine();
			if ( ImGui::Button( "Browse" ) ) {
				RequestImage( -1, kw.name );
			}
		}
		ImGui::PopID();
	}

	// flags, three to a row
	ImGui::Spacing();
	int column = 0;
	for ( int k = 0; k < NUM_MAT_KEYWORDS; k++ ) {
		const matEdKeyword_t &kw = matKeywords[k];
		if ( kw.type != KW_FLAG ) {
			continue;
		}
		if ( column % 3 ) {
			ImGui::SameLine( ( column % 3 ) * 170.0f + ImGui::GetStyle().WindowPadding.x );
		}
		column++;
		bool on = FindKeywordLine( kw.name ) >= 0;
		if ( ImGui::Checkbox( kw.name, &on ) ) {
			SetKeyword( kw.name, on ? "" : NULL );
			changed = true;
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "%s", kw.help );
		}
	}

	ImGui::Spacing();
	ImGui::TextUnformatted( "Other keywords" );
	ImGui::SameLine();
	if ( SnippetMenu( "Add...##global", matGlobalSnippets, NUM_MAT_GLOBAL_SNIPPETS, me->otherKeywords ) ) {
		changed = true;
	}
	if ( Studio_InputString( "##other", me->otherKeywords, true, ImGui::GetTextLineHeight() * 5.0f, ImGuiInputTextFlags_AllowTabInput ) ) {
		changed = true;
	}
	if ( changed ) {
		FormEdited();
	}
}

/*
====================
BlendIndex
====================
*/
static int BlendIndex( const idStr &blend ) {
	for ( int i = 0; i < NUM_MAT_BLENDS; i++ ) {
		if ( matBlends[i].value && !blend.Icmp( matBlends[i].value ) ) {
			return i;
		}
	}
	return NUM_MAT_BLENDS - 1;	// custom
}

/*
====================
StageDepth
====================
*/
static textureDepth_t StageDepth( const matEdStage_t &s ) {
	if ( !s.blend.Icmp( "bumpmap" ) ) {
		return TD_BUMP;
	}
	if ( !s.blend.Icmp( "specularmap" ) ) {
		return TD_SPECULAR;
	}
	if ( !s.blend.Icmp( "diffusemap" ) ) {
		return TD_DIFFUSE;
	}
	return TD_DEFAULT;
}

/*
====================
AddStage
====================
*/
static void AddStage( const char *blend, const char *map ) {
	matEdStage_t &s = me->stages.Alloc();
	s.blend = blend;
	s.map = map;
	s.compact = IsShorthandStage( blend );
	me->selectedStage = me->stages.Num() - 1;
}

/*
====================
DrawStages
====================
*/
static void DrawStages( void ) {
	bool changed = false;

	// the stage list
	ImGui::BeginChild( "##stagelist", ImVec2( 0, ImGui::GetTextLineHeightWithSpacing() * Min( Max( me->stages.Num(), 2 ), 6 ) + 8.0f ), ImGuiChildFlags_Borders );
	for ( int i = 0; i < me->stages.Num(); i++ ) {
		const matEdStage_t &s = me->stages[i];
		const int b = BlendIndex( s.blend );
		ImGui::PushID( i );
		const char *kind = matBlends[b].value ? matBlends[b].label : s.blend.c_str();
		if ( ImGui::Selectable( va( "%d  %s", i + 1, kind ), me->selectedStage == i ) ) {
			me->selectedStage = i;
		}
		ImGui::SameLine( 220.0f );
		ImGui::TextDisabled( "%s", s.map.Length() ? s.map.c_str() : "(no image)" );
		ImGui::PopID();
	}
	if ( !me->stages.Num() ) {
		ImGui::TextDisabled( "No stages: add one below" );
	}
	ImGui::EndChild();

	if ( ImGui::Button( "Add stage" ) ) {
		ImGui::OpenPopup( "##addstage" );
	}
	if ( ImGui::BeginPopup( "##addstage" ) ) {
		if ( ImGui::MenuItem( "Diffuse map" ) ) { AddStage( "diffusemap", "_white" ); changed = true; }
		if ( ImGui::MenuItem( "Bump map" ) ) { AddStage( "bumpmap", "_flat" ); changed = true; }
		if ( ImGui::MenuItem( "Specular map" ) ) { AddStage( "specularmap", "_black" ); changed = true; }
		if ( ImGui::MenuItem( "Glow (add)" ) ) { AddStage( "add", "_white" ); changed = true; }
		if ( ImGui::MenuItem( "Alpha blended layer" ) ) { AddStage( "blend", "_white" ); changed = true; }
		if ( ImGui::MenuItem( "Empty stage" ) ) { AddStage( "", "" ); changed = true; }
		ImGui::EndPopup();
	}
	const bool valid = me->selectedStage >= 0 && me->selectedStage < me->stages.Num();
	ImGui::BeginDisabled( !valid );
	ImGui::SameLine();
	if ( ImGui::Button( "Duplicate" ) ) {
		const matEdStage_t copy = me->stages[ me->selectedStage ];
		me->stages.Insert( copy, me->selectedStage + 1 );
		me->selectedStage++;
		changed = true;
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Remove" ) ) {
		me->stages.RemoveIndex( me->selectedStage );
		me->selectedStage = Max( 0, Min( me->selectedStage, me->stages.Num() - 1 ) );
		changed = true;
	}
	ImGui::SameLine();
	if ( ImGui::ArrowButton( "##up", ImGuiDir_Up ) && valid && me->selectedStage > 0 ) {
		idSwap( me->stages[ me->selectedStage ], me->stages[ me->selectedStage - 1 ] );
		me->selectedStage--;
		changed = true;
	}
	ImGui::SameLine();
	if ( ImGui::ArrowButton( "##down", ImGuiDir_Down ) && valid && me->selectedStage < me->stages.Num() - 1 ) {
		idSwap( me->stages[ me->selectedStage ], me->stages[ me->selectedStage + 1 ] );
		me->selectedStage++;
		changed = true;
	}
	ImGui::EndDisabled();

	if ( valid && me->selectedStage < me->stages.Num() ) {
		matEdStage_t &s = me->stages[ me->selectedStage ];
		ImGui::Separator();
		ImGui::PushID( me->selectedStage );
		const float labelW = 80.0f;

		// thumbnail on the left, fields on the right
		DrawThumbnail( s.map, StageDepth( s ), 96.0f );
		ImGui::SameLine();
		ImGui::BeginGroup();

		const int b = BlendIndex( s.blend );
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( "Type" );
		ImGui::SameLine( labelW + 104.0f );
		ImGui::SetNextItemWidth( 190.0f );
		if ( ImGui::BeginCombo( "##blend", matBlends[b].label ) ) {
			for ( int i = 0; i < NUM_MAT_BLENDS; i++ ) {
				if ( ImGui::Selectable( matBlends[i].label, b == i ) && b != i ) {
					s.blend = matBlends[i].value ? matBlends[i].value : "GL_ONE GL_ONE";
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		if ( b == NUM_MAT_BLENDS - 1 ) {
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 220.0f );
			if ( Studio_InputString( "##customblend", s.blend ) ) {
				changed = true;
			}
			if ( ImGui::IsItemHovered() ) {
				ImGui::SetTooltip( "Source and destination factor, for example: GL_DST_COLOR GL_ZERO" );
			}
		}
		if ( IsShorthandStage( s.blend ) ) {
			ImGui::SameLine();
			ImGui::BeginDisabled( !StageCanBeCompact( s ) );
			if ( ImGui::Checkbox( "One line", &s.compact ) ) {
				changed = true;
			}
			ImGui::EndDisabled();
			if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) ) {
				ImGui::SetTooltip( "Write it as \"%s <image>\" (only without options)", s.blend.c_str() );
			}
		}

		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( "Image" );
		ImGui::SameLine( labelW + 104.0f );
		ImGui::SetNextItemWidth( Max( ImGui::GetContentRegionAvail().x - 70.0f, 80.0f ) );
		if ( Studio_InputString( "##map", s.map ) ) {
			changed = true;
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "An image path, or an image program such as\naddnormals( textures/x_local, heightmap( textures/x_h, 4 ) )" );
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Browse" ) ) {
			RequestImage( me->selectedStage, NULL );
		}
		ImGui::EndGroup();

		ImGui::TextUnformatted( "Options" );
		ImGui::SameLine();
		if ( SnippetMenu( "Add...##stage", matStageSnippets, NUM_MAT_STAGE_SNIPPETS, s.options ) ) {
			s.compact = false;
			changed = true;
		}
		if ( Studio_InputString( "##options", s.options, true, ImGui::GetTextLineHeight() * 6.0f, ImGuiInputTextFlags_AllowTabInput ) ) {
			if ( TrimText( s.options ).Length() ) {
				s.compact = false;
			}
			changed = true;
		}
		ImGui::PopID();
	}
	if ( changed ) {
		FormEdited();
	}
}

/*
====================
RefreshOpenList
====================
*/
static void RefreshOpenList( void ) {
	const int count = declManager->GetNumDecls( DECL_MATERIAL );
	if ( count == me->openListCount && me->openListFilter == me->openFilter ) {
		return;
	}
	me->openListCount = count;
	me->openListFilter = me->openFilter;
	me->openList.Clear();
	for ( int i = 0; i < count; i++ ) {
		const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
		if ( !decl || decl->GetName()[0] == '_' ) {
			continue;
		}
		if ( me->openFilter[0] && idStr::FindText( decl->GetName(), me->openFilter, false ) < 0 ) {
			continue;
		}
		me->openList.Append( i );
	}
}

/*
====================
RefreshImageFiles
====================
*/
static void RefreshImageFiles( void ) {
	if ( me->imageFiles.Num() ) {
		return;
	}
	// images are named without their extension, the way materials refer to them
	static const char *folders[] = { "textures", "models", "lights", "particles", "gfx" };
	static const char *exts[] = { ".tga", ".png", ".jpg" };
	idHashIndex hash;
	for ( int f = 0; f < 5; f++ ) {
		for ( int e = 0; e < 3; e++ ) {
			idFileList *files = fileSystem->ListFilesTree( folders[f], exts[e], true );
			for ( int i = 0; i < files->GetNumFiles(); i++ ) {
				idStr n = files->GetFile( i );
				n.StripFileExtension();
				const int key = hash.GenerateKey( n, false );
				bool dup = false;
				for ( int j = hash.First( key ); j >= 0; j = hash.Next( j ) ) {
					if ( !me->imageFiles[j].Icmp( n ) ) {
						dup = true;
						break;
					}
				}
				if ( !dup ) {
					hash.Add( key, me->imageFiles.Append( n ) );
				}
			}
			fileSystem->FreeFileList( files );
		}
	}
	me->imageFiles.Sort();
	me->imageListFilter = "\x01";	// rebuild the filtered list
}

/*
====================
PickImage
====================
*/
static void PickImage( const char *image ) {
	if ( me->imageTarget >= 0 && me->imageTarget < me->stages.Num() ) {
		me->stages[ me->imageTarget ].map = image;
	} else if ( me->imageKeyword.Length() ) {
		SetKeyword( me->imageKeyword, image );
	}
	FormEdited();
}

/*
====================
DrawImagePopup
====================
*/
static void DrawImagePopup( void ) {
	if ( me->imageRequest ) {
		me->imageRequest = false;
		ImGui::OpenPopup( "Pick an image##mated" );
	}
	ImGui::SetNextWindowSize( ImVec2( 760.0f, 520.0f ), ImGuiCond_Appearing );
	if ( !ImGui::BeginPopupModal( "Pick an image##mated", NULL ) ) {
		return;
	}
	RefreshImageFiles();
	ImGui::SetNextItemWidth( 320.0f );
	if ( ImGui::IsWindowAppearing() ) {
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::InputTextWithHint( "##imgfilter", "Filter", me->imageFilter, sizeof( me->imageFilter ) );
	ImGui::SameLine();
	if ( ImGui::Button( "Rescan" ) ) {
		me->imageFiles.Clear();
		RefreshImageFiles();
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "%d images", me->imageFiles.Num() );
	if ( me->imageListFilter != me->imageFilter ) {
		me->imageListFilter = me->imageFilter;
		me->imageList.Clear();
		for ( int i = 0; i < me->imageFiles.Num(); i++ ) {
			if ( !me->imageFilter[0] || idStr::FindText( me->imageFiles[i], me->imageFilter, false ) >= 0 ) {
				me->imageList.Append( i );
			}
		}
	}
	const float previewSize = 256.0f;
	ImGui::BeginChild( "##imglist", ImVec2( ImGui::GetContentRegionAvail().x - previewSize - 12.0f, -ImGui::GetFrameHeightWithSpacing() ), ImGuiChildFlags_Borders );
	ImGuiListClipper clipper;
	clipper.Begin( me->imageList.Num() );
	bool picked = false;
	while ( clipper.Step() ) {
		for ( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ ) {
			const char *n = me->imageFiles[ me->imageList[ row ] ];
			ImGui::PushID( row );
			if ( ImGui::Selectable( n, !me->imageHovered.Icmp( n ), ImGuiSelectableFlags_AllowDoubleClick ) ) {
				me->imageHovered = n;
				if ( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					picked = true;
				}
			}
			ImGui::PopID();
		}
	}
	clipper.End();
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginGroup();
	// only the chosen image is loaded, never the whole list
	DrawThumbnail( me->imageHovered, TD_DEFAULT, previewSize );
	ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + previewSize );
	ImGui::TextUnformatted( me->imageHovered.c_str() );
	ImGui::PopTextWrapPos();
	ImGui::EndGroup();
	ImGui::BeginDisabled( !me->imageHovered.Length() );
	if ( ImGui::Button( "Use image" ) ) {
		picked = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
		ImGui::CloseCurrentPopup();
	}
	if ( picked && me->imageHovered.Length() ) {
		PickImage( me->imageHovered );
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

/*
====================
RunPending
====================
*/
static void RunPending( void ) {
	switch ( me->pending ) {
		case PENDING_OPEN:		LoadMaterial( me->pendingName ); break;
		case PENDING_TEMPLATE:	NewFromTemplate( me->pendingTemplate ); break;
		case PENDING_COPY:		CopyOfPicked(); break;
		default: break;
	}
	me->pending = PENDING_NONE;
}

/*
====================
Request

	Replaces the text now, or after "discard changes?" when there are unsaved edits
====================
*/
static void Request( matEdPending_t what, const char *name, int templateIndex ) {
	me->pending = what;
	me->pendingName = name ? name : "";
	me->pendingTemplate = templateIndex;
	if ( IsModified() ) {
		me->discardRequest = true;
	} else {
		RunPending();
	}
}

/*
====================
DrawPopups
====================
*/
static void DrawPopups( void ) {
	if ( me->openRequest ) {
		me->openRequest = false;
		ImGui::OpenPopup( "Open material##mated" );
	}
	ImGui::SetNextWindowSize( ImVec2( 560.0f, 480.0f ), ImGuiCond_Appearing );
	if ( ImGui::BeginPopupModal( "Open material##mated", NULL ) ) {
		if ( ImGui::IsWindowAppearing() ) {
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##openfilter", "Filter materials", me->openFilter, sizeof( me->openFilter ) );
		RefreshOpenList();
		ImGui::BeginChild( "##openlist", ImVec2( 0, -ImGui::GetFrameHeightWithSpacing() ), ImGuiChildFlags_Borders );
		ImGuiListClipper clipper;
		clipper.Begin( me->openList.Num() );
		while ( clipper.Step() ) {
			for ( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ ) {
				const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, me->openList[ row ], false );
				if ( !decl ) {
					continue;
				}
				ImGui::PushID( row );
				if ( ImGui::Selectable( decl->GetName(), false, ImGuiSelectableFlags_AllowDoubleClick ) && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					Request( PENDING_OPEN, decl->GetName(), 0 );
					ImGui::CloseCurrentPopup();
				}
				ImGui::PopID();
			}
		}
		clipper.End();
		ImGui::EndChild();
		ImGui::TextDisabled( "Double-click a material to open it" );
		ImGui::SameLine( ImGui::GetContentRegionAvail().x - 60.0f );
		if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	if ( me->discardRequest ) {
		me->discardRequest = false;
		ImGui::OpenPopup( "Discard changes?##mated" );
	}
	if ( ImGui::BeginPopupModal( "Discard changes?##mated", NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::Text( "%s has changes that aren't saved.", me->name.c_str() );
		if ( ImGui::Button( "Save first" ) ) {
			if ( SaveMaterial( false ) ) {
				RunPending();
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Discard" ) ) {
			RunPending();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
			me->pending = PENDING_NONE;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	if ( me->overwriteRequest ) {
		me->overwriteRequest = false;
		ImGui::OpenPopup( "Replace material?##mated" );
	}
	if ( ImGui::BeginPopupModal( "Replace material?##mated", NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		const idStr name = CleanName( me->name );
		const idMaterial *existing = declManager->FindMaterial( name, false );
		ImGui::Text( "%s already exists in %s.", name.c_str(), existing ? existing->GetFileName() : "?" );
		ImGui::TextUnformatted( "Replace its definition with this one?" );
		if ( ImGui::Button( "Replace" ) ) {
			SaveMaterial( true );
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	DrawImagePopup();
}

/*
====================
DrawToolbarRow
====================
*/
static void DrawToolbarRow( void ) {
	if ( ImGui::Button( "New" ) ) {
		ImGui::OpenPopup( "##newmat" );
	}
	if ( ImGui::BeginPopup( "##newmat" ) ) {
		for ( int i = 0; i < NUM_MAT_TEMPLATES; i++ ) {
			if ( ImGui::MenuItem( matTemplates[i].label ) ) {
				Request( PENDING_TEMPLATE, NULL, i );
			}
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "Copy of the picked material", Studio_PickedMaterial() ) ) {
			Request( PENDING_COPY, NULL, 0 );
		}
		ImGui::EndPopup();
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Open..." ) ) {
		me->openRequest = true;
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Open picked" ) ) {
		Request( PENDING_OPEN, Studio_PickedMaterial(), 0 );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Opens the material picked in the Materials tab: %s", Studio_PickedMaterial() );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Save" ) ) {
		SaveMaterial( false );
	}
	if ( ImGui::IsItemHovered() ) {
		const idMaterial *existing = declManager->FindMaterial( CleanName( me->name ), false );
		ImGui::SetTooltip( "Writes it to %s\n(Ctrl+S while this window is focused)", existing ? existing->GetFileName() : studio_materialFile.GetString() );
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( !me->undo.Num() && !me->editedSinceSnapshot );
	if ( ImGui::Button( "Undo" ) ) {
		UndoRedo( false );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !me->redo.Num() );
	if ( ImGui::Button( "Redo" ) ) {
		UndoRedo( true );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !me->loadedName.Length() || !IsModified() );
	if ( ImGui::Button( "Revert" ) ) {
		LoadMaterial( me->loadedName );
	}
	ImGui::EndDisabled();

	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( "Name" );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( Max( ImGui::GetContentRegionAvail().x - 160.0f, 120.0f ) );
	Studio_InputString( "##name", me->name );
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Save writes the material under this name; a new name makes a new material" );
	}
	ImGui::SameLine();
	if ( IsModified() ) {
		ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.3f, 1.0f ), "not saved" );
	} else {
		ImGui::TextDisabled( "saved" );
	}
}

/*
====================
DrawPreviewPanel
====================
*/
static void DrawPreviewPanel( float width ) {
	ImGui::BeginGroup();
	bool reframe = false;
	static const char *shapeNames[ MATED_SHAPE_COUNT ] = { "Sphere", "Cube", "Plane" };
	for ( int i = 0; i < MATED_SHAPE_COUNT; i++ ) {
		if ( i ) {
			ImGui::SameLine();
		}
		if ( ImGui::RadioButton( shapeNames[i], me->shape == i ) && me->shape != i ) {
			me->shape = i;
			reframe = true;
			if ( i == MATED_PLANE ) {
				me->preview.yaw = 0.0f;
				me->preview.pitch = 0.0f;
			} else {
				me->preview.yaw = 45.0f;
				me->preview.pitch = 20.0f;
			}
		}
	}
	UpdatePreview( reframe );
	me->preview.DrawWidget( width, "no preview" );
	if ( me->previewFailed ) {
		ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + width );
		ImGui::TextColored( ImVec4( 1.0f, 0.45f, 0.4f, 1.0f ), "The definition doesn't parse: the console says why." );
		ImGui::PopTextWrapPos();
	}
	ImGui::SetNextItemWidth( width * 0.6f );
	ImGui::SliderFloat( "Tiling", &me->tiles, 0.25f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic );
	ImGui::SetNextItemWidth( width * 0.6f );
	ImGui::ColorEdit3( "Light", me->preview.lightColor.ToFloatPtr(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR );
	ImGui::SameLine();
	if ( ImGui::SmallButton( "Restart time" ) ) {
		me->preview.Restart();
	}
	ImGui::Spacing();
	const bool saved = me->loadedName.Length() && !IsModified();
	ImGui::BeginDisabled( !saved );
	if ( ImGui::Button( "Apply to selection" ) ) {
		Studio_ApplyMaterialToSelection( me->loadedName );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Pick for new brushes" ) ) {
		Studio_SetPickedMaterial( me->loadedName );
	}
	ImGui::EndDisabled();
	if ( !saved ) {
		ImGui::TextDisabled( "Save first to use it in the map" );
	}
	ImGui::EndGroup();
}

/*
===============================================================================

	Entry points

===============================================================================
*/

/*
====================
EnsureEditor
====================
*/
static void EnsureEditor( void ) {
	if ( !me ) {
		me = new idStudioMaterialEditor;
		NewFromTemplate( 0 );
	}
}

/*
====================
StudioMaterialEditor_Open
====================
*/
void StudioMaterialEditor_Open( const char *materialName ) {
	EnsureEditor();
	me->open = true;
	// opening the material that is already being edited keeps its unsaved edits
	if ( materialName && materialName[0] && ( me->loadedName.Icmp( materialName ) || !IsModified() ) ) {
		Request( PENDING_OPEN, materialName, 0 );
	}
	ImGui::SetWindowFocus( "Material Editor##studio" );
}

/*
====================
StudioMaterialEditor_IsOpen
====================
*/
bool StudioMaterialEditor_IsOpen( void ) {
	return me && me->open;
}

/*
====================
StudioMaterialEditor_HasFocus
====================
*/
bool StudioMaterialEditor_HasFocus( void ) {
	return me && me->open && me->focused;
}

/*
====================
StudioMaterialEditor_Draw
====================
*/
void StudioMaterialEditor_Draw( void ) {
	if ( !me || !me->open ) {
		if ( me ) {
			me->focused = false;
		}
		return;
	}
	CommitUndo( false );
	ImGui::SetNextWindowSize( ImVec2( 940.0f, 640.0f ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowPos( ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2( 0.5f, 0.5f ) );
	if ( !ImGui::Begin( "Material Editor##studio", &me->open, ImGuiWindowFlags_NoCollapse ) ) {
		me->focused = false;
		ImGui::End();
		return;
	}
	me->focused = ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows );
	if ( me->focused && !ImGui::IsPopupOpen( "", ImGuiPopupFlags_AnyPopupId ) && ImGui::GetIO().KeyCtrl ) {
		if ( ImGui::IsKeyPressed( ImGuiKey_Z, false ) ) {
			UndoRedo( ImGui::GetIO().KeyShift );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_Y, false ) ) {
			UndoRedo( true );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_S, false ) ) {
			SaveMaterial( false );
		}
	}

	DrawToolbarRow();
	ImGui::Separator();

	const float previewW = 280.0f;
	ImGui::BeginChild( "##matform", ImVec2( Max( ImGui::GetContentRegionAvail().x - previewW - 12.0f, 200.0f ), 0 ) );
	if ( ImGui::BeginTabBar( "##matviews" ) ) {
		if ( ImGui::BeginTabItem( "Form" ) ) {
			if ( me->view != 0 ) {
				me->view = 0;
				me->formStale = true;
			}
			if ( me->formStale ) {
				ParseForm();
			}
			ImGui::BeginChild( "##formscroll" );
			if ( ImGui::CollapsingHeader( "Material", ImGuiTreeNodeFlags_DefaultOpen ) ) {
				DrawKeywords();
			}
			if ( ImGui::CollapsingHeader( "Stages", ImGuiTreeNodeFlags_DefaultOpen ) ) {
				DrawStages();
			}
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		if ( ImGui::BeginTabItem( "Text" ) ) {
			me->view = 1;
			ImGui::TextDisabled( "The definition between the braces of %s. Form edits rewrite it without comments.", me->name.c_str() );
			if ( Studio_InputString( "##body", me->body, true, -FLT_MIN, ImGuiInputTextFlags_AllowTabInput ) ) {
				me->formStale = true;
				TextEdited();
			}
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	ImGui::EndChild();
	ImGui::SameLine();
	DrawPreviewPanel( previewW - 16.0f );

	DrawPopups();
	ImGui::End();
}

/*
====================
StudioMaterialEditor_RenderPreview
====================
*/
void StudioMaterialEditor_RenderPreview( void ) {
	if ( me && me->open ) {
		me->preview.Render();
	}
}

/*
====================
StudioMaterialEditor_ReleasePreview
====================
*/
void StudioMaterialEditor_ReleasePreview( void ) {
	if ( me ) {
		me->preview.Free();
		me->focused = false;
		me->previewStale = true;	// the preview material is parsed again on return
	}
}

/*
====================
StudioMaterialEditor_Shutdown
====================
*/
void StudioMaterialEditor_Shutdown( void ) {
	if ( !me ) {
		return;
	}
	me->preview.Free();
	me->preview.DropModel();
	me->previewModel = NULL;
	FreePreviewShapes();
	delete me;
	me = NULL;
}

#endif // ImGui available

/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
#include "tr_local.h"
#include "../renderercommon/tr_worldlist.h"

#ifdef USE_VBO

#define MAX_VBO_STAGES MAX_SHADER_STAGES

#define MIN_IBO_RUN 320

typedef struct vbo_item_s {
	int			index_offset;
	int			soft_offset;
	int			num_indexes;
	int			num_vertexes;
} vbo_item_t;

typedef struct ibo_item_s {
	int offset;
	int length;
} ibo_item_t;

typedef struct vbo_s {
	byte *vbo_buffer;
	int vbo_offset;
	int vbo_size;

	byte *ibo_buffer;
	int ibo_offset;
	int ibo_size;

	glIndex_t *soft_buffer;
	uint32_t soft_buffer_indexes;

	ibo_item_t *ibo_items;
	int ibo_items_count;

	vbo_item_t *items;

	uint32_t *queue;
	int first_word;
	int last_word;

	short fogFPindex;
	short fogVPindex[2];

} vbo_t;

static vbo_t world_vbo;

GLuint VBO_world_data;
GLuint VBO_world_indexes;
void VBO_Cleanup( void );

static const char *genATestFP( int function )
{
	switch ( function )
	{
		case GLS_ATEST_GT_0:
			return
				"MOV t.x, -base.a; \n"
				"SLT t.x, t.x, 0.0; \n"
				"SUB t.x, t.x, 0.5; \n"
				"KIL t.x;\n ";
		case GLS_ATEST_LT_80:
			return
				"SGE t.x, base.a, 0.5; \n" 
				"MOV t.x, -t.x; \n"
				"KIL t.x;\n ";
		case GLS_ATEST_GE_80:
			return
				"SGE t.x, base.a, 0.5; \n"
				"SUB t.x, t.x, {0.5}; \n"
				"KIL t.x;\n";
		default:
			return "";
	}
}

enum {
	VP_FOG_NONE,
	VP_FOG_EYE_IN,
	VP_FOG_EYE_OUT,
};

enum {
	FP_FOG_NONE,
	FP_FOG_BLEND,
	FP_FOG_ONLY
};

static const char *BuildVP( int multitexture, int fogmode, int texgen )
{
	static char buf[2048], b[256];
	const char *tex0;
	const char *tex1;

	strcpy( buf,
	"!!ARBvp1.0 \n"
	"OPTION ARB_position_invariant; \n" );

	switch ( fogmode ) {
		default:
		case VP_FOG_NONE:
			break;
		case VP_FOG_EYE_IN:
			strcat( buf, fogInVPCode ); break;
		case VP_FOG_EYE_OUT:
			strcat( buf, fogOutVPCode ); break;
	}

	if ( texgen ) {

		strcat( buf,
		"TEMP viewer, d; \n"

		"SUB viewer, program.local[0], vertex.position;\n"

		"DP3 viewer.w, viewer, viewer; \n"
		"RSQ viewer.w, viewer.w; \n"
		"MUL viewer.xyz, viewer.w, viewer; \n"

		"DP3 d, vertex.normal, viewer; \n"

		"MUL d, d, 2.0; \n"
		"MAD d, vertex.normal, d, -viewer; \n"

		"PARAM m = { 0.0, 0.5, -0.5, 0.0 }; \n"
		"MAD d, d, m, 0.5; \n" );
		if ( texgen & 1 )
			tex0 = "d.yzwx";
		else
			tex0 = "vertex.texcoord[0]";
		if ( texgen & 2 )
			tex1 = "d.yzwx";
		else
			tex1 = "vertex.texcoord[1]";
	} else {
		tex0 = "vertex.texcoord[0]";
		tex1 = "vertex.texcoord[1]";
	}

	switch ( multitexture ) {
		case GL_ADD:
		case GL_MODULATE:
			sprintf( b,
				"MOV result.texcoord[0], %s; \n"
				"MOV result.texcoord[1], %s; \n",
				tex0, tex1 );
			break;
		case GL_REPLACE:
			sprintf( b, "MOV result.texcoord[1], %s; \n", tex1 );
			break;
		default:
			sprintf( b, "MOV result.texcoord[0], %s; \n", tex0 );
			break;
	}

	strcat( buf, b );

	strcat( buf,
	"MOV result.color, vertex.color; \n"
	"END \n" );

	return buf;
}

const char *BuildFP( int multitexture, int alphatest, int fogMode )
{
	static char buf[1024];

	strcpy( buf, "!!ARBfp1.0 \n"
	"OPTION ARB_precision_hint_fastest; \n"
	"TEMP base; \n" );

	if ( fogMode == FP_FOG_ONLY ) {
		strcat( buf, "TEX base, fragment.texcoord[4], texture[2], 2D; \n" );
		strcat( buf, "MUL result.color, base, program.local[0]; \n" );
		strcat( buf, "END \n" );
		return buf;
	}

	if ( alphatest || multitexture == GL_ADD  || multitexture == GL_MODULATE ) {
		strcat( buf, "TEMP t; \n" );
	}

	switch ( multitexture ) {
		case 0:
			strcat( buf, "TEX base, fragment.texcoord[0], texture[0], 2D; \n" );
			break;
		case GL_ADD:
			strcat( buf, "TEX base, fragment.texcoord[0], texture[0], 2D; \n" );
			strcat( buf, "TEX t,    fragment.texcoord[1], texture[1], 2D; \n"
			"ADD base, base, t; \n" );
			break;
		case GL_MODULATE:
			strcat( buf, "TEX base, fragment.texcoord[0], texture[0], 2D; \n" );
			strcat( buf, "TEX t,    fragment.texcoord[1], texture[1], 2D; \n" );
			strcat( buf, "MUL base, base, t; \n" );
			break;
		case GL_REPLACE:
			strcat( buf, "TEX base, fragment.texcoord[1], texture[1], 2D; \n" );
			break;
		default:
			ri.Error( ERR_DROP, "Invalid multitexture mode %04x", multitexture );
			break;
	}

	if ( fogMode == FP_FOG_BLEND ) {
		strcat( buf, "MUL base, base, fragment.color; \n" );
		strcat( buf, genATestFP( alphatest ) );
		strcat( buf, "TEMP fog; \n"
		"TEX fog, fragment.texcoord[4], texture[2], 2D; \n"
		"MUL fog, fog, program.local[0]; \n"
		"LRP_SAT result.color, fog.a, fog, base; \n"
		"END \n" );
	} else {
		if ( alphatest ) {
			strcat( buf, "MUL base, base, fragment.color; \n" );
			strcat( buf, genATestFP( alphatest ) );
			strcat( buf,
			"MOV result.color, base; \n"
			"END \n" );
		} else {
			strcat( buf,
			"MUL result.color, base, fragment.color; \n"
			"END \n" );
		}
	}

	return buf;
}

static GLuint vbo_vp[4*4*4+1];

static GLuint vbo_fp[4*4*4+1];

static int getVPindex( int multitexture, int fogmode, int texgen )
{
	int index;

	switch ( multitexture )
	{
		default:			index = 0; break;
		case GL_ADD:		index = 1; break;
		case GL_MODULATE:	index = 2; break;
		case GL_REPLACE:	index = 3; break;
	}

	index <<= 2;
	index |= texgen & 3;

	index <<= 2;
	index |= fogmode & 3;

	return index + 1;
}

static int getFPindex( int multitexture, int atest, int fogmode )
{
	int index;

	switch( multitexture )
	{
		default:			index = 0; break;
		case GL_ADD:		index = 1; break;
		case GL_MODULATE:	index = 2; break;
		case GL_REPLACE:	index = 3; break;
	}

	index <<= 2;
	switch ( atest )
	{
		case GLS_ATEST_GT_0:  index |= 1; break;
		case GLS_ATEST_LT_80: index |= 2; break;
		case GLS_ATEST_GE_80: index |= 3; break;
		default: break;
	}

	index <<= 2;
	index |= fogmode & 3;

	return index + 1;
}

static qboolean isStaticRGBgen( colorGen_t cgen )
{
	switch ( cgen )
	{
		case CGEN_BAD:
		case CGEN_IDENTITY_LIGHTING:
		case CGEN_IDENTITY:
		case CGEN_ENTITY:
		case CGEN_ONE_MINUS_ENTITY:
		case CGEN_EXACT_VERTEX:
		case CGEN_VERTEX:
		case CGEN_ONE_MINUS_VERTEX:
		case CGEN_LIGHTING_DIFFUSE:
		case CGEN_CONST:
			return qtrue;
		default: 
			return qfalse;
	}
}

static qboolean isStaticTCmod( const textureBundle_t *bundle )
{
	int i;

	for ( i = 0; i < bundle->numTexMods; i++ ) {
		switch ( bundle->texMods[i].type ) {
		case TMOD_NONE:
		case TMOD_SCALE:
		case TMOD_TRANSFORM:
		case TMOD_OFFSET:
		case TMOD_SCALE_OFFSET:
		case TMOD_OFFSET_SCALE:
			break;
		default:
			return qfalse;
		}
	}

	return qtrue;
}

static qboolean isStaticTCgen( shaderStage_t *stage, int bundle )
{
	switch ( stage->bundle[bundle].tcGen )
	{
		case TCGEN_BAD:
		case TCGEN_IDENTITY:
		case TCGEN_LIGHTMAP:
		case TCGEN_TEXTURE:
			return qtrue;
		case TCGEN_ENVIRONMENT_MAPPED:
			if ( bundle == 0 && stage->bundle[bundle].numTexMods == 0 ) {
				stage->tessFlags |= TESS_ENV0 << bundle;
				stage->tessFlags &= ~( TESS_ST0 << bundle );
				return qtrue;
			} else {
				stage->tessFlags |= TESS_ST0 << bundle;
				stage->tessFlags &= ~( TESS_ENV0 << bundle );
				return qfalse;
			}
		case TCGEN_VECTOR:
			return qtrue;
		default:
			return qfalse;
	}
}

static qboolean isStaticAgen( alphaGen_t agen )
{
	switch ( agen )
	{
		case AGEN_IDENTITY:
		case AGEN_SKIP:
		case AGEN_ENTITY:
		case AGEN_ONE_MINUS_ENTITY:
		case AGEN_VERTEX:
		case AGEN_ONE_MINUS_VERTEX:
		case AGEN_CONST:
			return qtrue;
		default: 
			return qfalse;
	}
}

static void CompileVertexProgram( int VPindex, int mtx, int fogMode, int texgen )
{
	if ( vbo_vp[ VPindex ] == 0 )
	{
		qglGenProgramsARB( 1, &vbo_vp[ VPindex ] );
		ARB_CompileProgram( Vertex, BuildVP( mtx, fogMode, texgen ), vbo_vp[ VPindex ] );
	}
}

static void CompileFragmentProgram( int FPindex, int mtx, int atestBits, int fogMode )
{
	if ( vbo_fp[ FPindex ] == 0 )
	{
		qglGenProgramsARB( 1, &vbo_fp[ FPindex ] );
		ARB_CompileProgram( Fragment, BuildFP( mtx, atestBits, fogMode ), vbo_fp[ FPindex ] );
	}
}

static qboolean isStaticShader( shader_t *shader )
{
	shaderStage_t* stage;
	int i, svarsSize, mtx;
	GLbitfield atestBits;

	if ( shader->isStaticShader )
		return qtrue;

	if ( shader->isSky || shader->remappedShader )
		return qfalse;

	if ( shader->numDeforms || shader->numUnfoggedPasses > MAX_VBO_STAGES )
		return qfalse;

	svarsSize = 0;

	for ( i = 0; i < shader->numUnfoggedPasses; i++ )
	{
		stage = shader->stages[ i ];
		if ( !stage || !stage->active )
			break;
		if ( stage->depthFragment )
			return qfalse;
		if ( stage->adjustColorsForFog != ACFF_NONE )
			return qfalse;
		if ( !isStaticTCmod( &stage->bundle[0] ) || !isStaticTCmod( &stage->bundle[1] ) )
			return qfalse;
		if ( !isStaticRGBgen( stage->rgbGen ) )
			return qfalse;
		if ( !isStaticTCgen( stage, 0 ) )
			return qfalse;
		if ( !isStaticTCgen( stage, 1 ) )
			return qfalse;
		if ( !isStaticAgen( stage->alphaGen ) )
			return qfalse;
		svarsSize += sizeof( tess.svars.colors[0] );
		if ( stage->tessFlags & TESS_ST0 )
			svarsSize += sizeof( tess.svars.texcoords[0][0] );
		if ( stage->tessFlags & TESS_ST1 )
			svarsSize += sizeof( tess.svars.texcoords[1][0] );
	}

	if ( i == 0 )
		return qfalse;

	shader->isStaticShader = qtrue;

	shader->svarsSize = svarsSize;
	shader->iboOffset = -1;
	shader->vboOffset = -1;
	shader->curIndexes = 0;
	shader->curVertexes = 0;
	shader->numIndexes = 0;
	shader->numVertexes = 0;

	for ( i = 0; i < shader->numUnfoggedPasses; i++ )
	{
		int texgen;
		stage = shader->stages[ i ];
		if ( !stage || !stage->active )
			break;

		mtx = stage->mtEnv;
		atestBits = stage->stateBits & GLS_ATEST_BITS;
		texgen = 0;
		if ( stage->tessFlags & TESS_ENV0 ) {
			texgen |= 1;
		}
		if ( stage->tessFlags & TESS_ENV1 ) {
			texgen |= 2;
		}

		if ( texgen || shader->numUnfoggedPasses == 1 ) {
			stage->vboVPindex[1] = getVPindex( mtx, VP_FOG_EYE_IN, texgen );
			stage->vboVPindex[2] = getVPindex( mtx, VP_FOG_EYE_OUT, texgen );
			stage->vboFPindex[1] = getFPindex( mtx, atestBits, FP_FOG_BLEND );
			CompileVertexProgram( stage->vboVPindex[1], mtx, VP_FOG_EYE_IN, texgen );
			CompileVertexProgram( stage->vboVPindex[2], mtx, VP_FOG_EYE_OUT, texgen );
			CompileFragmentProgram( stage->vboFPindex[1], mtx, atestBits, FP_FOG_BLEND );
			if ( texgen ) {
				stage->vboVPindex[0] = getVPindex( mtx, VP_FOG_NONE, texgen );
				stage->vboFPindex[0] = getFPindex( mtx, atestBits, FP_FOG_NONE );
				CompileVertexProgram( stage->vboVPindex[0], mtx, VP_FOG_NONE, texgen );
				CompileFragmentProgram( stage->vboFPindex[0], mtx, atestBits, FP_FOG_NONE );
			}
		}
	}

	world_vbo.fogVPindex[0] = getVPindex( 0, VP_FOG_EYE_IN, 0 );
	world_vbo.fogVPindex[1] = getVPindex( 0, VP_FOG_EYE_OUT, 0 );

	world_vbo.fogFPindex = getFPindex( 0, 0, FP_FOG_ONLY );

	CompileVertexProgram( world_vbo.fogVPindex[0], 0, VP_FOG_EYE_IN, 0 );
	CompileVertexProgram( world_vbo.fogVPindex[1], 0, VP_FOG_EYE_OUT, 0 );

	CompileFragmentProgram( world_vbo.fogFPindex, 0 , 0 , FP_FOG_ONLY );

	return qtrue;
}

static void VBO_AddGeometry( vbo_t *vbo, vbo_item_t *vi, shaderCommands_t *input )
{
	uint32_t size, offs;
	int i;

	if ( input->shader->iboOffset == -1 || input->shader->vboOffset == -1 ) {

		input->shader->iboOffset = vbo->ibo_offset;
		vbo->ibo_offset += input->shader->numIndexes * sizeof( input->indexes[0] );

		input->shader->vboOffset = vbo->vbo_offset;
		vbo->vbo_offset += input->shader->numVertexes * ( sizeof( input->xyz[0] ) + sizeof( input->normal[0] ) + input->shader->svarsSize );

		input->shader->normalOffset = input->shader->vboOffset + input->shader->numVertexes * sizeof( input->xyz[0] );

		offs = input->shader->normalOffset + input->shader->numVertexes * sizeof( input->normal[0] );

		for ( i = 0; i < MAX_VBO_STAGES; i++ )
		{
			shaderStage_t *pStage = input->xstages[ i ];
			if ( !pStage )
				break;
			pStage->color_offset = offs; offs += input->shader->numVertexes * sizeof( tess.svars.colors[0] );
			if ( pStage->tessFlags & TESS_ST0 )
			{
				pStage->tex_offset[0] = offs; offs += input->shader->numVertexes * sizeof( tess.svars.texcoords[0][0] );
			}
			if ( pStage->tessFlags & TESS_ST1 )
			{
				pStage->tex_offset[1] = offs; offs += input->shader->numVertexes * sizeof( tess.svars.texcoords[1][0] );
			}
		}

		input->shader->curVertexes = 0;
		input->shader->curIndexes = 0;
	}

	for ( i = 0; i < input->numIndexes; i++ )
		input->indexes[ i ] += input->shader->curVertexes;

	if ( vi->index_offset == -1 )
	{
		vi->index_offset = input->shader->curIndexes;
		vi->soft_offset = input->shader->iboOffset + input->shader->curIndexes * sizeof( input->indexes[0] );
	}

	size = input->numIndexes * sizeof( input->indexes[ 0 ] );
	offs = input->shader->iboOffset + input->shader->curIndexes * sizeof( input->indexes[0] );
	if ( offs + size > vbo->ibo_size ) {
		ri.Error( ERR_DROP, "Index0 overflow" );
	}
	memcpy( vbo->ibo_buffer + offs, input->indexes, size );

	offs = input->shader->vboOffset + input->shader->curVertexes * sizeof( input->xyz[0] );
	size = input->numVertexes * sizeof( input->xyz[ 0 ] );
	if ( offs + size > vbo->vbo_size ) {
		ri.Error( ERR_DROP, "Vertex overflow" );
	}
	memcpy( vbo->vbo_buffer + offs, input->xyz, size );

	offs = input->shader->normalOffset + input->shader->curVertexes * sizeof( input->normal[0] );
	size = input->numVertexes * sizeof( input->normal[ 0 ] );
	if ( offs + size > vbo->vbo_size ) {
		ri.Error( ERR_DROP, "Normals overflow" );
	}
	memcpy( vbo->vbo_buffer + offs, input->normal, size );

	vi->num_indexes += input->numIndexes;
	vi->num_vertexes += input->numVertexes;
}

static void VBO_AddStageColors( vbo_t *vbo, int stage, const shaderCommands_t *input )
{
	const int offs = input->xstages[ stage ]->color_offset + input->shader->curVertexes * sizeof( input->svars.colors[0] );
	const int size = input->numVertexes * sizeof( input->svars.colors[ 0 ] );

	memcpy( vbo->vbo_buffer + offs, input->svars.colors, size );
}

static void VBO_AddStageTxCoords( vbo_t *vbo, int stage, const shaderCommands_t *input, int unit )
{
	const int offs = input->xstages[ stage ]->tex_offset[ unit ] + input->shader->curVertexes * sizeof( input->svars.texcoords[unit][0] );
	const int size = input->numVertexes * sizeof( input->svars.texcoords[unit][0] );

	memcpy( vbo->vbo_buffer + offs, input->svars.texcoordPtr[ unit ], size );
}

void VBO_PushData( int itemIndex, shaderCommands_t *input )
{
	const shaderStage_t *pStage;
	vbo_t *vbo = &world_vbo;
	vbo_item_t *vi = vbo->items + itemIndex;
	int i;

	VBO_AddGeometry( vbo, vi, input );

	for ( i = 0; i < MAX_VBO_STAGES; i++ )
	{
		pStage = input->xstages[ i ];
		if ( !pStage )
			break;
		R_ComputeColors( pStage );
		VBO_AddStageColors( vbo, i, input );
		if ( pStage->tessFlags & TESS_ST0 )
		{
			R_ComputeTexCoords( 0, &pStage->bundle[0] );
			VBO_AddStageTxCoords( vbo, i, input, 0 );
		}
		if ( pStage->tessFlags & TESS_ST1 )
		{
			R_ComputeTexCoords( 1, &pStage->bundle[1] );
			VBO_AddStageTxCoords( vbo, i, input, 1 );
		}
	}

	input->shader->curVertexes += input->numVertexes;
	input->shader->curIndexes += input->numIndexes;

}

static GLuint curr_index_bind = 0;
static GLuint curr_vertex_bind = 0;

int VBO_Active( void )
{
	return curr_vertex_bind;
}

static qboolean VBO_BindData( void )
{
	if ( curr_vertex_bind )
		return qfalse;

	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, VBO_world_data ); 
	curr_vertex_bind = VBO_world_data;
	return qtrue;
}

static void VBO_BindIndex( qboolean enable )
{
	if ( !enable )
	{
		if ( curr_index_bind )
		{
			qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
			curr_index_bind = 0;
		}
	}
	else
	{
		if ( !curr_index_bind )
		{
			qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, VBO_world_indexes );
			curr_index_bind = VBO_world_indexes;
		}
	}
}

void VBO_UnBind( void )
{
	if ( curr_index_bind )
	{
		qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
		curr_index_bind = 0;
	}

	if ( curr_vertex_bind )
	{
		qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
		curr_vertex_bind = 0;
	}

	tess.vboIndex = 0;
}

static void initItem( vbo_item_t *item )
{
	item->num_vertexes = 0;
	item->num_indexes = 0;

	item->index_offset = -1;
	item->soft_offset = -1;
}

void VBO_MarkSurfaces( const world_t *world )
{
	int i;

	if ( !qglBindBufferARB || !r_vbo->integer )
		return;

	if ( !qglGenProgramsARB ) {
		ri.Printf( PRINT_WARNING, "... ARB shaders required for VBO\n" );
		return;
	}

	if ( glConfig.numTextureUnits < 3 ) {
		ri.Printf( PRINT_WARNING, "... not enough texture units for VBO\n" );
		return;
	}

	VBO_Cleanup();

	for ( i = 0; i < world->numsurfaces; i++ ) {
		const msurface_t *surf = &world->surfaces[ i ];
		int *item = World_SurfaceItem( surf );

		if ( item ) {
			*item = isStaticShader( surf->shader );
		}
	}
}

void R_BuildWorldVBO( const world_t *world )
{
	const worldList_t *list = world->list;
	vbo_t *vbo = &world_vbo;
	int ibo_size;
	int vbo_size;
	int numVertexes;
	int numIndexes;
	int i;
	GLenum err;

	int numStaticSurfaces = 0;
	int numStaticIndexes = 0;
	int numStaticVertexes = 0;

	vbo_size = 0;
	tess.numIndexes = 0;
	tess.numVertexes = 0;

	for ( i = 1; i < list->numSlots; i++ ) {
		const msurface_t *surf = list->surfaces[ i ];
		const int *item = World_SurfaceItem( surf );

		if ( !item || !*item )
			continue;

		World_SurfaceSize( surf, &numVertexes, &numIndexes );
		numStaticSurfaces++;
		numStaticVertexes += numVertexes;
		numStaticIndexes += numIndexes;

		vbo_size += numVertexes * (surf->shader->svarsSize + sizeof( tess.xyz[0] ) + sizeof( tess.normal[0] ) );
		surf->shader->numVertexes += numVertexes;
		surf->shader->numIndexes += numIndexes;
	}

	if ( numStaticSurfaces == 0 ) {
		return;
	}

	vbo_size = PAD( vbo_size, 32 );

	ibo_size = numStaticIndexes * sizeof( tess.indexes[0] );
	ibo_size = PAD( ibo_size, 32 );

	vbo->items = ri.Hunk_Alloc( list->numSlots * sizeof( vbo_item_t ), h_low );
	vbo->queue = ri.Hunk_Alloc( list->numWords * sizeof( vbo->queue[0] ), h_low );
	vbo->first_word = list->numWords;
	vbo->last_word = -1;

	ri.Printf( PRINT_ALL, "...found %i VBO surfaces (%i vertexes, %i indexes)\n",
		numStaticSurfaces, numStaticVertexes, numStaticIndexes );

	vbo->vbo_buffer = ri.Hunk_AllocateTempMemory( vbo_size );
	vbo->vbo_offset = 0;
	vbo->vbo_size = vbo_size;

	vbo->ibo_buffer = ri.Hunk_Alloc( ibo_size, h_low );
	vbo->ibo_offset = 0;
	vbo->ibo_size = ibo_size;

	vbo->soft_buffer = ri.Hunk_Alloc( ibo_size, h_low );
	vbo->soft_buffer_indexes = 0;

	vbo->ibo_items = ri.Hunk_Alloc( ( (numStaticIndexes / MIN_IBO_RUN) + 1 ) * sizeof( ibo_item_t ), h_low );
	vbo->ibo_items_count = 0;

	Com_Memset( &backEnd.viewParms, 0, sizeof( backEnd.viewParms ) );
	backEnd.currentEntity = &tr.worldEntity;

	for ( i = 1; i < list->numSlots; i++ )
	{
		const msurface_t *surf = list->surfaces[ i ];
		const int *item = World_SurfaceItem( surf );
		vbo_item_t *vi = vbo->items + i;

		if ( !item || !*item )
			continue;

		initItem( vi );
		World_SurfaceSize( surf, &numVertexes, &numIndexes );
		RB_BeginSurface( surf->shader, 0 );
		tess.allowVBO = qfalse;
#ifdef USE_TESS_NEEDS_NORMAL
		tess.needsNormal = qtrue;
#endif
#ifdef USE_TESS_NEEDS_ST2
		tess.needsST2 = qtrue;
#endif
		rb_surfaceTable[ *surf->data ]( surf->data );
		VBO_PushData( i, &tess );

		if ( vi->num_vertexes != numVertexes || vi->num_indexes != numIndexes ) {
			ri.Error( ERR_DROP, "Unexpected surface vertexes/indexes count" );
		}
		tess.numIndexes = 0;
		tess.numVertexes = 0;
	}

	qglGetError();

	if ( !VBO_world_data ) {
		qglGenBuffersARB( 1, &VBO_world_data );
		if ( ( err = qglGetError() ) != GL_NO_ERROR )
			goto __fail;
	}

	if ( VBO_world_data ) {
		VBO_BindData();
		qglBufferDataARB( GL_ARRAY_BUFFER_ARB, vbo->vbo_size, vbo->vbo_buffer, GL_STATIC_DRAW_ARB );
		if ( ( err = qglGetError() ) != GL_NO_ERROR )
			goto __fail;
	}

	if ( !VBO_world_indexes ) {
		qglGenBuffersARB( 1, &VBO_world_indexes );
		if ( ( err = qglGetError() ) != GL_NO_ERROR )
			goto __fail;
	}

	if ( VBO_world_indexes ) {
		VBO_BindIndex( qtrue );
		qglBufferDataARB( GL_ELEMENT_ARRAY_BUFFER_ARB, vbo->ibo_size, vbo->ibo_buffer, GL_STATIC_DRAW_ARB );
		if ( ( err = qglGetError() ) != GL_NO_ERROR )
			goto __fail;
	}

	VBO_UnBind();
	ri.Hunk_FreeTempMemory( vbo->vbo_buffer );
	vbo->vbo_buffer = NULL;
	return;

__fail:

	if ( err == GL_OUT_OF_MEMORY )
		ri.Printf( PRINT_WARNING, "%s: out of memory\n", __func__ );
	else
		ri.Printf( PRINT_ERROR, "%s: error %i\n", __func__, err );

	for ( i = 1; i < list->numSlots; i++ ) {
		int *item = World_SurfaceItem( list->surfaces[ i ] );

		if ( item ) {
			*item = 0;
		}
	}
	for ( i = 0; i < list->numRuns; i++ ) {
		list->runs[ i ].inVBO = qfalse;
	}

	VBO_UnBind();

	ri.Hunk_FreeTempMemory( vbo->vbo_buffer );
	vbo->vbo_buffer = NULL;

	VBO_Cleanup();
}

void VBO_Cleanup( void )
{
	int i;
	if ( qglGenBuffersARB )
	{
		VBO_UnBind();
		if ( VBO_world_data )
		{
			qglDeleteBuffersARB( 1, &VBO_world_data );
			VBO_world_data = 0;
		}
		if ( VBO_world_indexes )
		{
			qglDeleteBuffersARB( 1, &VBO_world_indexes );
			VBO_world_indexes = 0;
		}
	}

	for ( i = 0; i < ARRAY_LEN( vbo_vp ); i++ )
	{
		if ( vbo_vp[i] )
		{
			qglDeleteProgramsARB( 1, vbo_vp + i );
		}
	}
	memset( vbo_vp, 0, sizeof( vbo_vp ) );

	for ( i = 0; i < ARRAY_LEN( vbo_fp ); i++ )
	{
		if ( vbo_fp[i] )
		{
			qglDeleteProgramsARB( 1, vbo_fp + i );
		}
	}
	memset( vbo_fp, 0, sizeof( vbo_fp ) );

	memset( &world_vbo, 0, sizeof( world_vbo ) );

	for ( i = 0; i < tr.numShaders; i++ )
	{
		tr.shaders[ i ]->isStaticShader = qfalse;
		tr.shaders[ i ]->iboOffset = -1;
		tr.shaders[ i ]->vboOffset = -1;
	}
}

void VBO_QueueItem( int itemIndex )
{
	vbo_t *vbo = &world_vbo;
	const int word = itemIndex >> 5;

	vbo->queue[ word ] |= 1u << ( itemIndex & 31 );
	vbo->first_word = MIN( vbo->first_word, word );
	vbo->last_word = MAX( vbo->last_word, word );
}

void VBO_QueueRun( const srfWorldRun_t *run )
{
	vbo_t *vbo = &world_vbo;
	const int last = run->first + run->count - 1;
	int w;

	for ( w = run->first >> 5; w <= last >> 5; w++ ) {
		vbo->queue[ w ] |= World_Word( run->view->visible, w, run->first, last ) & ~run->view->lit[ w ];
	}
	vbo->first_word = MIN( vbo->first_word, run->first >> 5 );
	vbo->last_word = MAX( vbo->last_word, last >> 5 );
}

void VBO_ClearQueue( void )
{
	vbo_t *vbo = &world_vbo;
	int w;

	for ( w = vbo->first_word; w <= vbo->last_word; w++ ) {
		vbo->queue[ w ] = 0;
	}
	vbo->first_word = tr.world->list->numWords;
	vbo->last_word = -1;
}

void VBO_Flush( void )
{
	if ( tess.vboIndex )
	{
		RB_EndSurface();
		tess.vboIndex = 0;
		RB_BeginSurface( tess.shader, tess.fogNum );
	}
	VBO_UnBind();
}

static void VBO_AddRange( int first, int end )
{
	vbo_t *vbo = &world_vbo;
	const vbo_item_t *from = vbo->items + first;
	const vbo_item_t *to = vbo->items + end - 1;
	const int length = to->index_offset + to->num_indexes - from->index_offset;

	if ( length >= MIN_IBO_RUN ) {
		ibo_item_t *it = vbo->ibo_items + vbo->ibo_items_count++;

		it->offset = from->soft_offset;
		it->length = length;
	} else {
		memcpy( &vbo->soft_buffer[ vbo->soft_buffer_indexes ], vbo->ibo_buffer + from->soft_offset, length * sizeof( glIndex_t ) );
		vbo->soft_buffer_indexes += length;
	}
}

static void VBO_RenderIBOItems( void )
{
	const vbo_t *vbo = &world_vbo;
	int i;

	if ( vbo->ibo_items_count )
	{
		VBO_BindIndex( qtrue );
		for ( i = 0; i < vbo->ibo_items_count; i++ )
		{
			qglDrawElements( GL_TRIANGLES, vbo->ibo_items[ i ].length, GL_INDEX_TYPE, (const GLvoid *)(intptr_t) vbo->ibo_items[ i ].offset );
			backEnd.timer.indexes += vbo->ibo_items[ i ].length;
		}
		backEnd.timer.draws += vbo->ibo_items_count;
	}
}

static void VBO_RenderSoftItems( void )
{
	const vbo_t *vbo = &world_vbo;

	if ( vbo->soft_buffer_indexes )
	{
		VBO_BindIndex( qfalse );
		qglDrawElements( GL_TRIANGLES, vbo->soft_buffer_indexes, GL_INDEX_TYPE, vbo->soft_buffer );
		backEnd.timer.draws++;
		backEnd.timer.indexes += vbo->soft_buffer_indexes;
	}
}

static void VBO_RenderIndexes( void )
{
	if ( curr_index_bind )
	{
		VBO_RenderIBOItems();
		VBO_RenderSoftItems();
	}
	else
	{
		VBO_RenderSoftItems();
		VBO_RenderIBOItems();
	}
}

static void VBO_PrepareQueues( void )
{
	vbo_t *vbo = &world_vbo;
	uint32_t carry = 0;
	int first = -1;
	int w;

	vbo->soft_buffer_indexes = 0;
	vbo->ibo_items_count = 0;

	for ( w = vbo->first_word; w <= vbo->last_word; w++ )
	{
		const uint32_t bits = vbo->queue[ w ];
		uint32_t edges = bits ^ ( bits << 1 | carry );

		carry = bits >> 31;
		for ( ; edges; edges &= edges - 1 ) {
			const int slot = w * 32 + World_FirstBit( edges );

			if ( first < 0 ) {
				first = slot;
			} else {
				VBO_AddRange( first, slot );
				first = -1;
			}
		}
	}
	if ( first >= 0 ) {
		VBO_AddRange( first, w * 32 );
	}
}

static const fogProgramParms_t *VBO_SetupFog( int VPindex, int FPindex, GLuint *pvp, GLuint *pfp )
{
	const fogProgramParms_t *fparm;
	GLuint vp, fp;

	GL_BindTexture( 2, tr.fogImage->texnum );
	GL_SelectTexture( 0 );

	fparm = RB_CalcFogProgramParms();
	if ( fparm->eyeOutside )
		vp = vbo_vp[ VPindex + 1 ];
	else
		vp = vbo_vp[ VPindex + 0 ];

	fp = vbo_fp[ FPindex ];

	ARB_ProgramEnableExt( vp, fp );

	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 2, fparm->fogDistanceVector );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 3, fparm->fogDepthVector );
	qglProgramLocalParameter4fARB( GL_VERTEX_PROGRAM_ARB, 4, fparm->eyeT, 0.0f, 0.0f, 0.0f );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, fparm->fogColor );

	*pvp = vp;
	*pfp = fp;

	return fparm;
}

static void RB_IterateStagesVBO( const shaderCommands_t *input )
{
	const shaderStage_t *pStage;
	const fogProgramParms_t *fparm;
	int i;
	GLbitfield stateBits, normalMask;
	qboolean fogPass;
	GLuint vp, fp;

	fogPass = ( tess.fogNum && tess.shader->fogPass );

	if ( fogPass && tess.shader->numUnfoggedPasses == 1 ) {
		pStage = input->xstages[ 0 ];
		fparm = VBO_SetupFog( pStage->vboVPindex[1], pStage->vboFPindex[1], &vp, &fp ); 
	} else {
		fparm = NULL;
		vp = fp = 0;
	}

	VBO_PrepareQueues();

	VBO_BindData();

	qglVertexPointer( 3, GL_FLOAT, 16, (const GLvoid *)(intptr_t)tess.shader->vboOffset );

	for ( i = 0; i < MAX_VBO_STAGES; i++ ) {
		if ( !input->xstages[i] )
			break;

		pStage = input->xstages[i];

		stateBits = pStage->stateBits;

		if ( fparm == NULL ) {
			vp = vbo_vp[ pStage->vboVPindex[0] ];
			fp = vbo_fp[ pStage->vboFPindex[0] ];
			ARB_ProgramEnableExt( vp, fp );
		}

		if ( fp ) {
			stateBits &= ~GLS_ATEST_BITS;
		}

		GL_State( stateBits );

		if ( pStage->tessFlags & ( TESS_ENV0 | TESS_ENV1 ) ) {
			qglProgramLocalParameter4fARB( GL_VERTEX_PROGRAM_ARB, 0,
				backEnd.or.viewOrigin[0],
				backEnd.or.viewOrigin[1],
				backEnd.or.viewOrigin[2],
				0.0 );
			normalMask = CLS_NORMAL_ARRAY;
		} else {
			normalMask = 0;
		}

		if ( pStage->tessFlags & TESS_ENV0 ) {
			GL_ClientState( 0, normalMask | CLS_COLOR_ARRAY );
		} else {
			GL_ClientState( 0, normalMask | CLS_TEXCOORD_ARRAY | CLS_COLOR_ARRAY );
			qglTexCoordPointer( 2, GL_FLOAT, 0, (const GLvoid *)(intptr_t)pStage->tex_offset[0] );
		}

		if ( normalMask ) {
			qglNormalPointer( GL_FLOAT, 16, (const GLvoid *)(intptr_t)tess.shader->normalOffset );
		}

		qglColorPointer( 4, GL_UNSIGNED_BYTE, 0, (const GLvoid *)(intptr_t)pStage->color_offset );

		GL_SelectTexture( 0 );
		R_BindAnimatedImage( &pStage->bundle[0] );

		if ( pStage->mtEnv ) {
			if ( fp == 0 ) {
				GL_ClientState( 1, CLS_TEXCOORD_ARRAY );
				qglTexCoordPointer( 2, GL_FLOAT, 0, (const GLvoid *)(intptr_t)pStage->tex_offset[1] );
				GL_SelectTexture( 1 );
				qglEnable( GL_TEXTURE_2D );
				R_BindAnimatedImage( &pStage->bundle[1] );
				if ( fparm == NULL ) {
					if ( r_lightmap->integer )
						GL_TexEnv( GL_REPLACE );
					else
						GL_TexEnv( pStage->mtEnv );
				}
				VBO_RenderIndexes();
				qglDisable( GL_TEXTURE_2D );
				GL_SelectTexture( 0 );
			} else {
				if ( pStage->tessFlags & TESS_ENV1 ) {
					GL_ClientState( 1, CLS_NONE );
				} else {
					GL_ClientState( 1, CLS_TEXCOORD_ARRAY );
					qglTexCoordPointer( 2, GL_FLOAT, 0, (const GLvoid *)(intptr_t)pStage->tex_offset[1] );
				}
				GL_SelectTexture( 1 );
				R_BindAnimatedImage( &pStage->bundle[1] );
				VBO_RenderIndexes();
				GL_SelectTexture( 0 );
			}
		} else {
			GL_ClientState( 1, CLS_NONE );
			VBO_RenderIndexes();
		}
	}

	GL_ClientState( 1, CLS_NONE );

	if ( fogPass && fparm == NULL ) {

		GL_ClientState( 0, CLS_NONE );

		VBO_SetupFog( world_vbo.fogVPindex[0], world_vbo.fogFPindex, &vp, &fp );

		if ( tess.shader->fogPass == FP_EQUAL ) {
			GL_State( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHFUNC_EQUAL );
		} else {
			GL_State( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA );
		}

		VBO_RenderIndexes();
	}

	ARB_ProgramEnableExt( 0, 0 );

	if ( r_showtris->integer ) {

		if ( r_showtris->integer == 1 && backEnd.drawConsole )
			return;

		ARB_ProgramEnableExt( 0, 0 );

		GL_ClientState( 0, CLS_NONE );

		GL_SelectTexture( 0 );
		qglDisable( GL_TEXTURE_2D );

		GL_State( GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE );
		qglDepthRange( 0, 0 );

		qglColor4f( 0.25f, 1.0f, 0.25f, 1.0f );
		VBO_RenderIBOItems();

		qglColor4f( 0.25f, 1.0f, 0.55f, 1.0f );
		VBO_RenderSoftItems();

		qglDepthRange( 0, 1 );

		qglEnable( GL_TEXTURE_2D );
	}

	if ( r_speeds->integer == 1 ) {
		int indexes = 0, vertexes = 0;
		uint32_t bits;
		int w;

		for ( w = world_vbo.first_word; w <= world_vbo.last_word; w++ ) {
			for ( bits = world_vbo.queue[ w ]; bits; bits &= bits - 1 ) {
				const vbo_item_t *vi = &world_vbo.items[ w * 32 + World_FirstBit( bits ) ];

				indexes += vi->num_indexes;
				vertexes += vi->num_vertexes;
			}
		}
		backEnd.pc.c_totalIndexes += indexes;
		backEnd.pc.c_indexes += indexes;
		backEnd.pc.c_vertexes += vertexes;
		backEnd.pc.c_shaders++;
	}
}

void RB_StageIteratorVBO( void )
{
	const shaderCommands_t *input;
	shader_t		*shader;

	input = &tess;
	shader = input->shader;

	GL_Cull( shader->cullType );

	if ( shader->polygonOffset )
	{
		qglEnable( GL_POLYGON_OFFSET_FILL );
		qglPolygonOffset( r_offsetFactor->value, r_offsetUnits->value );
	}

	RB_IterateStagesVBO( input );

	if ( shader->polygonOffset ) 
	{
		qglDisable( GL_POLYGON_OFFSET_FILL );
	}

	tess.vboIndex = 0;
	VBO_ClearQueue();
}

#endif

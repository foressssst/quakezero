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
#include "vk.h"
#include "vk_occluders.h"

#ifdef USE_VBO

#define MAX_VBO_STAGES MAX_SHADER_STAGES

#define MIN_IBO_RUN 320

typedef struct vbo_item_s {
	int			index_offset;
	int			soft_offset;
	int			num_indexes;
	int			num_vertexes;
} vbo_item_t;

typedef struct ibo_ranges_s {
	VkMultiDrawIndexedInfoEXT *items;
	int count;
	uint32_t soft_indexes;
	uint32_t soft_offset;
} ibo_ranges_t;

enum { RANGES_ALL, RANGES_LIGHT, RANGES_COUNT };

typedef struct vbo_s {
	byte *vbo_buffer;
	int vbo_offset;
	int vbo_size;

	byte *ibo_buffer;
	int ibo_offset;
	int ibo_size;

	ibo_ranges_t ranges[RANGES_COUNT];
	const ibo_ranges_t *drawn;

	vbo_item_t *items;

	uint32_t *queue;
	uint32_t *lit;
	int first_word;
	int last_word;

	occluders_t occluders;
} vbo_t;

static vbo_t world_vbo;

void VBO_Cleanup( void );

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

static qboolean isStaticTCgen( const shaderStage_t *stage, int bundle )
{
	switch ( stage->bundle[bundle].tcGen )
	{
		case TCGEN_BAD:
		case TCGEN_IDENTITY:
		case TCGEN_LIGHTMAP:
		case TCGEN_TEXTURE:
		case TCGEN_VECTOR:
			return qtrue;
		case TCGEN_ENVIRONMENT_MAPPED:
			if ( bundle == 0 && (stage->tessFlags & TESS_ENV) )
				return qtrue;
			else
				return qfalse;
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

static qboolean isStaticShader( shader_t *shader )
{
	const shaderStage_t* stage;
	int i, b, svarsSize;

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
		for ( b = 0; b < NUM_TEXTURE_BUNDLES; b++ ) {
			if ( !isStaticTCmod( &stage->bundle[b] ) )
				return qfalse;
			if ( !isStaticTCgen( stage, b ) )
				return qfalse;
			if ( stage->bundle[b].adjustColorsForFog != ACFF_NONE )
				return qfalse;
			if ( !isStaticRGBgen( stage->bundle[b].rgbGen ) )
				return qfalse;
			if ( !isStaticAgen( stage->bundle[b].alphaGen ) )
				return qfalse;
		}
		if ( stage->tessFlags & TESS_RGBA0 )
			svarsSize += sizeof( color4ub_t );
		if ( stage->tessFlags & TESS_RGBA1 )
			svarsSize += sizeof( color4ub_t );
		if ( stage->tessFlags & TESS_RGBA2 )
			svarsSize += sizeof( color4ub_t );
		if ( stage->tessFlags & TESS_ST0 )
			svarsSize += sizeof( vec2_t );
		if ( stage->tessFlags & TESS_ST1 )
			svarsSize += sizeof( vec2_t );
		if ( stage->tessFlags & TESS_ST2 )
			svarsSize += sizeof( vec2_t );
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

	return qtrue;
}

static void VBO_AddGeometry( vbo_t *vbo, vbo_item_t *vi, shaderCommands_t *input )
{
	uint32_t size, offs;
	uint32_t offs_st[NUM_TEXTURE_BUNDLES];
	uint32_t offs_cl[NUM_TEXTURE_BUNDLES];
	int i;

	offs_st[0] = offs_st[1] = offs_st[2] = 0;
	offs_cl[0] = offs_cl[1] = offs_cl[2] = 0;

	if ( input->shader->iboOffset == -1 || input->shader->vboOffset == -1 ) {

		input->shader->iboOffset = vbo->vbo_offset;
		vbo->vbo_offset += input->shader->numIndexes * sizeof( input->indexes[0] );

		input->shader->vboOffset = vbo->vbo_offset;
		vbo->vbo_offset += input->shader->numVertexes * ( sizeof( input->xyz[0] ) + sizeof( input->normal[0] ) + input->shader->svarsSize );

		input->shader->normalOffset = input->shader->vboOffset + input->shader->numVertexes * sizeof( input->xyz[0] );

		offs = input->shader->normalOffset + input->shader->numVertexes * sizeof( input->normal[0] );

		for ( i = 0; i < MAX_VBO_STAGES; i++ )
		{
			shaderStage_t *pStage = input->xstages[ i ];
			if ( !pStage )
				break;

			if ( pStage->tessFlags & TESS_RGBA0 ) {
				offs_cl[0] = offs;
				pStage->rgb_offset[0] = offs; offs += input->shader->numVertexes * sizeof( color4ub_t );
			} else {
				pStage->rgb_offset[0] = offs_cl[0];
			}

			if ( pStage->tessFlags & TESS_RGBA1 ) {
				offs_cl[1] = offs;
				pStage->rgb_offset[1] = offs; offs += input->shader->numVertexes * sizeof( color4ub_t );
			} else {
				pStage->rgb_offset[1] = offs_cl[1];
			}

			if ( pStage->tessFlags & TESS_RGBA2 ) {
				offs_cl[2] = offs;
				pStage->rgb_offset[2] = offs; offs += input->shader->numVertexes * sizeof( color4ub_t );
			} else {
				pStage->rgb_offset[2] = offs_cl[2];
			}

			if ( pStage->tessFlags & TESS_ST0 )	{
				offs_st[0] = offs;
				pStage->tex_offset[0] = offs; offs += input->shader->numVertexes * sizeof( vec2_t );
			} else {
				pStage->tex_offset[0] = offs_st[0];
			}
			if ( pStage->tessFlags & TESS_ST1 ) {
				offs_st[1] = offs;
				pStage->tex_offset[1] = offs; offs += input->shader->numVertexes * sizeof( vec2_t );
			} else {
				pStage->tex_offset[1] = offs_st[1];
			}
			if ( pStage->tessFlags & TESS_ST2 ) {
				offs_st[2] = offs;
				pStage->tex_offset[2] = offs; offs += input->shader->numVertexes * sizeof( vec2_t );
			} else {
				pStage->tex_offset[2] = offs_st[2];
			}
		}

		input->shader->curVertexes = 0;
		input->shader->curIndexes = 0;
	}

	for ( i = 0; i < input->numIndexes; i++ )
		input->indexes[ i ] += input->shader->curVertexes;

	if ( vi->index_offset == -1 )
	{
		vi->index_offset = input->shader->iboOffset / sizeof( input->indexes[0] ) + input->shader->curIndexes;
		vi->soft_offset = vbo->ibo_offset;
	}

	offs = input->shader->iboOffset + input->shader->curIndexes * sizeof( input->indexes[0] );
	size = input->numIndexes * sizeof( input->indexes[ 0 ] );
	if ( offs + size > vbo->vbo_size ) {
		ri.Error( ERR_DROP, "Index0 overflow" );
	}
	memcpy( vbo->vbo_buffer + offs, input->indexes, size );

	if ( vbo->ibo_offset + size > vbo->ibo_size ) {
		ri.Error( ERR_DROP, "Index1 overflow" );
	}
	memcpy( vbo->ibo_buffer + vbo->ibo_offset, input->indexes, size );
	vbo->ibo_offset += size;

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

static void VBO_AddStageColors( vbo_t *vbo, const int stage, const shaderCommands_t *input, const int bundle )
{
	const int offs = input->xstages[ stage ]->rgb_offset[ bundle ] + input->shader->curVertexes * sizeof( color4ub_t );
	const int size = input->numVertexes * sizeof( color4ub_t );

	memcpy( vbo->vbo_buffer + offs, input->svars.colors[bundle], size );
}

static void VBO_AddStageTxCoords( vbo_t *vbo, const int stage, const shaderCommands_t *input, const int bundle )
{
	const int offs = input->xstages[ stage ]->tex_offset[ bundle ] + input->shader->curVertexes * sizeof( vec2_t );
	const int size = input->numVertexes * sizeof( vec2_t );

	memcpy( vbo->vbo_buffer + offs, input->svars.texcoordPtr[ bundle ], size );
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

		if ( pStage->tessFlags & TESS_RGBA0 )
		{
			R_ComputeColors( 0, tess.svars.colors[0], pStage );
			VBO_AddStageColors( vbo, i, input, 0 );
		}
		if ( pStage->tessFlags & TESS_RGBA1 )
		{
			R_ComputeColors( 1, tess.svars.colors[1], pStage );
			VBO_AddStageColors( vbo, i, input, 1 );
		}
		if ( pStage->tessFlags & TESS_RGBA2 )
		{
			R_ComputeColors( 2, tess.svars.colors[2], pStage );
			VBO_AddStageColors( vbo, i, input, 2 );
		}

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
		if ( pStage->tessFlags & TESS_ST2 )
		{
			R_ComputeTexCoords( 2, &pStage->bundle[2] );
			VBO_AddStageTxCoords( vbo, i, input, 2 );
		}
	}

	input->shader->curVertexes += input->numVertexes;
	input->shader->curIndexes += input->numIndexes;

}

void VBO_UnBind( void )
{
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

	if ( !r_vbo->integer )
		return;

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

void VBO_DrawOccluders( const worldView_t *view )
{
	const occluders_t *occluders = &world_vbo.occluders;
	int count;

	if ( !occluders->numIndexes ) {
		return;
	}
	count = World_OccluderRanges( occluders, view->visible, tr.world->list->numWords );
	if ( count ) {
		vk_begin_occluders( occluders->vertexOffset );
		vk_draw_ranges( occluders->ranges, count );
	}
}

void R_BuildWorldVBO( const world_t *world )
{
	const worldList_t *list = world->list;
	vbo_t *vbo = &world_vbo;
	int occluders_size;
	int ibo_size;
	int vbo_size;
	int numVertexes;
	int numIndexes;
	int i;

	int numStaticSurfaces = 0;
	int numStaticIndexes = 0;
	int numStaticVertexes = 0;

	if ( !r_vbo->integer || glConfig.numTextureUnits < 3 )
		return;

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
		ri.Printf( PRINT_ALL, "...no static surfaces for VBO\n" );
		return;
	}

	vbo_size = PAD( vbo_size, 32 );

	ibo_size = numStaticIndexes * sizeof( tess.indexes[0] );
	ibo_size = PAD( ibo_size, 32 );

	vbo->items = ri.Hunk_Alloc( list->numSlots * sizeof( vbo_item_t ), h_low );
	vbo->queue = ri.Hunk_Alloc( list->numWords * sizeof( vbo->queue[0] ), h_low );
	vbo->lit = ri.Hunk_Alloc( list->numWords * sizeof( vbo->lit[0] ), h_low );
	vbo->first_word = list->numWords;
	vbo->last_word = -1;

	ri.Printf( PRINT_ALL, "...found %i VBO surfaces (%i vertexes, %i indexes)\n",
		numStaticSurfaces, numStaticVertexes, numStaticIndexes );

	vbo_size += ibo_size;
	occluders_size = World_FindOccluders( list, &vbo->occluders );
	vbo_size += occluders_size;
	vbo->vbo_buffer = ri.Hunk_AllocateTempMemory( vbo_size );
	vbo->vbo_offset = 0;
	vbo->vbo_size = vbo_size;

	vbo->ibo_buffer = ri.Hunk_Alloc( ibo_size, h_low );
	vbo->ibo_offset = 0;
	vbo->ibo_size = ibo_size;

	for ( i = 0; i < RANGES_COUNT; i++ ) {
		vbo->ranges[i].items = ri.Hunk_Alloc( ( (numStaticIndexes / MIN_IBO_RUN) + 1 ) * sizeof( vbo->ranges[i].items[0] ), h_low );
	}
	vbo->drawn = &vbo->ranges[RANGES_ALL];

	Com_Memset( &backEnd.viewParms, 0, sizeof( backEnd.viewParms ) );
	backEnd.currentEntity = &tr.worldEntity;
	if ( occluders_size ) {
		World_WriteOccluders( list, &vbo->occluders, vbo->vbo_buffer, vbo_size - occluders_size );
	}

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

	vk_alloc_vbo( vbo->vbo_buffer, vbo->vbo_size );

	ri.Hunk_FreeTempMemory( vbo->vbo_buffer );
	vbo->vbo_buffer = NULL;
}

void VBO_Cleanup( void )
{
	int i;

	memset( &world_vbo, 0, sizeof( world_vbo ) );

	for ( i = 0; i < tr.numShaders; i++ )
	{
		tr.shaders[ i ]->isStaticShader = qfalse;
		tr.shaders[ i ]->iboOffset = -1;
		tr.shaders[ i ]->vboOffset = -1;
	}
}

void VBO_QueueItem( int itemIndex, int dlightBits )
{
	vbo_t *vbo = &world_vbo;
	const int word = itemIndex >> 5;

	vbo->queue[ word ] |= 1u << ( itemIndex & 31 );
	if ( dlightBits ) {
		vbo->lit[ word ] |= 1u << ( itemIndex & 31 );
		tess.dlightBits |= dlightBits;
	}
	vbo->first_word = MIN( vbo->first_word, word );
	vbo->last_word = MAX( vbo->last_word, word );
}

void VBO_QueueRun( const srfWorldRun_t *run )
{
	vbo_t *vbo = &world_vbo;
	const int last = run->first + run->count - 1;
	int w;

	for ( w = run->first >> 5; w <= last >> 5; w++ ) {
		vbo->queue[ w ] |= World_Word( run->view->visible, w, run->first, last );
	}
	if ( run->view->hasLit ) {
		for ( w = run->first >> 5; w <= last >> 5; w++ ) {
			const uint32_t lit = World_Word( run->view->lit, w, run->first, last );

			if ( lit ) {
				vbo->lit[ w ] |= lit;
				tess.dlightBits |= run->view->runLights[ run->run ];
			}
		}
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
		vbo->lit[ w ] = 0;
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
}

static void VBO_AddRange( ibo_ranges_t *ranges, int first, int end )
{
	const vbo_t *vbo = &world_vbo;
	const vbo_item_t *from = vbo->items + first;
	const vbo_item_t *to = vbo->items + end - 1;
	const int length = to->index_offset + to->num_indexes - from->index_offset;

	if ( length >= MIN_IBO_RUN ) {
		VkMultiDrawIndexedInfoEXT *it = ranges->items + ranges->count++;

		it->firstIndex = from->index_offset;
		it->indexCount = length;
	} else {
		const uint32_t offset = vk_tess_index( length, vbo->ibo_buffer + from->soft_offset );

		if ( ranges->soft_indexes == 0 ) {
			ranges->soft_offset = offset;
		}
		ranges->soft_indexes += length;
	}
}

static void VBO_BuildRanges( ibo_ranges_t *ranges, const worldLight_t *light )
{
	const vbo_t *vbo = &world_vbo;
	uint32_t carry = 0;
	int first = -1;
	int w;

	ranges->count = 0;
	ranges->soft_indexes = 0;
	ranges->soft_offset = 0;

	for ( w = vbo->first_word; w <= vbo->last_word; w++ )
	{
		uint32_t bits = light ? vbo->lit[ w ] : vbo->queue[ w ];
		uint32_t edges;

		if ( light && bits ) {
			bits = World_WordLit( tr.world->list->boxes, w, bits, light );
		}
		edges = bits ^ ( bits << 1 | carry );
		carry = bits >> 31;

		for ( ; edges; edges &= edges - 1 ) {
			const int slot = w * 32 + World_FirstBit( edges );

			if ( first < 0 ) {
				first = slot;
			} else {
				VBO_AddRange( ranges, first, slot );
				first = -1;
			}
		}
	}
	if ( first >= 0 ) {
		VBO_AddRange( ranges, first, w * 32 );
	}
}

void VBO_RenderIBOItems( void )
{
	const ibo_ranges_t *ranges = world_vbo.drawn;

	if ( ranges->count )
	{
		vk_bind_index_buffer( vk.vbo.vertex_buffer );
		vk_draw_ranges( ranges->items, ranges->count );
	}

	if ( ranges->soft_indexes )
	{
		vk_bind_index_buffer( vk.cmd->vertex_buffer );
		vk_draw_indexed( ranges->soft_indexes, ranges->soft_offset / sizeof( tess.indexes[0] ) );
	}
}

void VBO_PrepareQueues( void )
{
	vbo_t *vbo = &world_vbo;

	VBO_BuildRanges( &vbo->ranges[RANGES_ALL], NULL );
	vbo->drawn = &vbo->ranges[RANGES_ALL];
}

qboolean VBO_SelectLight( const vec3_t origin, float radius )
{
	vbo_t *vbo = &world_vbo;
	ibo_ranges_t *ranges = &vbo->ranges[RANGES_LIGHT];
	worldLight_t light;

	World_SetLight( &light, origin, origin, radius );
	VBO_BuildRanges( ranges, &light );
	vbo->drawn = ranges;

	return ranges->count || ranges->soft_indexes;
}

void VBO_SelectAll( void )
{
	world_vbo.drawn = &world_vbo.ranges[RANGES_ALL];
}

#endif

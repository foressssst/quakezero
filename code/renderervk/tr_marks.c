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
#include "../qcommon/boxgroup.h"
#include "../renderercommon/tr_simd.h"

#define MAX_VERTS_ON_POLY		64

#define MARKER_OFFSET			0

#define	SIDE_FRONT	0
#define	SIDE_BACK	1
#define	SIDE_ON		2
static void R_ChopPolyBehindPlane( int numInPoints, vec3_t inPoints[MAX_VERTS_ON_POLY],
								int *numOutPoints, vec3_t outPoints[MAX_VERTS_ON_POLY],
							vec3_t normal, vec_t dist, vec_t epsilon) {
	float		dists[MAX_VERTS_ON_POLY+4];
	int			sides[MAX_VERTS_ON_POLY+4];
	int			counts[3];
	float		dot;
	int			i, j;
	float		*p1, *p2, *clip;
	float		d;

	if ( numInPoints >= MAX_VERTS_ON_POLY - 2 ) {
		*numOutPoints = 0;
		return;
	}

	counts[0] = counts[1] = counts[2] = 0;
	dists[0] = 0.0;
	sides[0] = 0;

	for ( i = 0 ; i < numInPoints ; i++ ) {
		dot = DotProduct( inPoints[i], normal );
		dot -= dist;
		dists[i] = dot;
		if ( dot > epsilon ) {
			sides[i] = SIDE_FRONT;
		} else if ( dot < -epsilon ) {
			sides[i] = SIDE_BACK;
		} else {
			sides[i] = SIDE_ON;
		}
		counts[sides[i]]++;
	}
	sides[i] = sides[0];
	dists[i] = dists[0];

	*numOutPoints = 0;

	if ( !counts[0] ) {
		return;
	}
	if ( !counts[1] ) {
		*numOutPoints = numInPoints;
		Com_Memcpy( outPoints, inPoints, numInPoints * sizeof(vec3_t) );
		return;
	}

	for ( i = 0 ; i < numInPoints ; i++ ) {
		p1 = inPoints[i];
		clip = outPoints[ *numOutPoints ];

		if ( sides[i] == SIDE_ON ) {
			VectorCopy( p1, clip );
			(*numOutPoints)++;
			continue;
		}

		if ( sides[i] == SIDE_FRONT ) {
			VectorCopy( p1, clip );
			(*numOutPoints)++;
			clip = outPoints[ *numOutPoints ];
		}

		if ( sides[i+1] == SIDE_ON || sides[i+1] == sides[i] ) {
			continue;
		}

		p2 = inPoints[ (i+1) % numInPoints ];

		d = dists[i] - dists[i+1];
		if ( d == 0 ) {
			dot = 0;
		} else {
			dot = dists[i] / d;
		}

		for (j=0 ; j<3 ; j++) {
			clip[j] = p1[j] + dot * ( p2[j] - p1[j] );
		}

		(*numOutPoints)++;
	}
}

static qboolean R_MarkableBounds( const msurface_t *surf, vec3_t mins, vec3_t maxs ) {
	const srfSurfaceFace_t *face;
	int i;

	if ( ( surf->shader->surfaceFlags & ( SURF_NOIMPACT | SURF_NOMARKS ) )
		|| ( surf->shader->contentFlags & ( CONTENTS_LAVA | CONTENTS_SLIME | CONTENTS_WATER | CONTENTS_FOG ) ) ) {
		return qfalse;
	}
	switch ( *surf->data ) {
	case SF_FACE:
		face = (const srfSurfaceFace_t *)surf->data;
		ClearBounds( mins, maxs );
		for ( i = 0 ; i < face->numPoints ; i++ ) {
			AddPointToBounds( face->points[i], mins, maxs );
		}
		return qtrue;
	case SF_GRID:
		VectorCopy( ((const srfGridMesh_t *)surf->data)->meshBounds[0], mins );
		VectorCopy( ((const srfGridMesh_t *)surf->data)->meshBounds[1], maxs );
		return qtrue;
	case SF_TRIANGLES:
		VectorCopy( ((const srfTriangles_t *)surf->data)->bounds[0], mins );
		VectorCopy( ((const srfTriangles_t *)surf->data)->bounds[1], maxs );
		return qtrue;
	default:
		return qfalse;
	}
}

static void R_ClearMarkCells( void );

void R_BuildMarkBoxes( world_t *world ) {
	mnode_t	*leaf;
	vec3_t	mins, maxs;
	int		i, n;

	R_ClearMarkCells();

	for ( n = world->numDecisionNodes ; n < world->numnodes ; n++ ) {
		leaf = &world->nodes[n];
		if ( leaf->nummarksurfaces <= 0 ) {
			continue;
		}
		leaf->markBoxes = ri.Hunk_Alloc( PAD( leaf->nummarksurfaces, BOX_GROUP_SIZE ) / BOX_GROUP_SIZE * sizeof( boxGroup_t ), h_low );
		for ( i = 0 ; i < PAD( leaf->nummarksurfaces, BOX_GROUP_SIZE ) ; i++ ) {
			if ( i < leaf->nummarksurfaces && R_MarkableBounds( leaf->firstmarksurface[i], mins, maxs ) ) {
				BoxGroup_Set( leaf->markBoxes, i, mins, maxs );
			} else {
				BoxGroup_SetEmpty( leaf->markBoxes, i );
			}
		}
	}
}

typedef struct {
	vec3_t	mins, maxs;
	vec3_t	dir;
	boxQuery_t	box;
	surfaceType_t	**list;
	int		listSize;
	int		listLength;
} markQuery_t;

static void R_BoxSurfaces_r( const mnode_t *node, markQuery_t *q ) {
	msurface_t	*surf;
	unsigned	mask;
	int			i, k, s;

	while ( node->contents == CONTENTS_NODE ) {
		s = BoxOnPlaneSide( q->mins, q->maxs, node->plane );
		if (s == 1) {
			node = node->children[0];
		} else if (s == 2) {
			node = node->children[1];
		} else {
			R_BoxSurfaces_r( node->children[0], q );
			node = node->children[1];
		}
	}

	for ( i = 0 ; i < node->nummarksurfaces ; i += BOX_GROUP_SIZE ) {
		mask = BoxGroup_Overlap( &node->markBoxes[ i / BOX_GROUP_SIZE ], &q->box );
		for ( k = 0 ; mask ; k++, mask >>= 1 ) {
			if ( !( mask & 1 ) ) {
				continue;
			}
			surf = node->firstmarksurface[ i + k ];
			if ( surf->viewCount == tr.viewCount ) {
				continue;
			}
			surf->viewCount = tr.viewCount;
			if ( *surf->data == SF_FACE ) {
				srfSurfaceFace_t *face = (srfSurfaceFace_t *)surf->data;

				if ( BoxOnPlaneSide( q->mins, q->maxs, &face->plane ) != 3 || DotProduct( face->plane.normal, q->dir ) > -0.5 ) {
					continue;
				}
			}
			if ( q->listLength >= q->listSize ) {
				return;
			}
			q->list[ q->listLength++ ] = surf->data;
		}
	}
}

#define MARK_CUT_EPSILON		0.5f
#define MARK_CUT_MARGIN			0.1f

typedef struct {
	int			numPlanes;
	vec3_t		*normals;
	float		*dists;
	vec4_t		soa[( MAX_VERTS_ON_POLY + 2 + 3 ) / 4][4];
	int			maxPoints;
	float		*pointBuffer;
	int			maxFragments;
	markFragment_t	*fragmentBuffer;
	int			numPoints;
	int			numFragments;
} markClip_t;

static void R_SetupMarkClip( markClip_t *clip ) {
	int i, k;

	for ( i = 0 ; i < PAD( clip->numPlanes, 4 ) ; i++ ) {
		k = MIN( i, clip->numPlanes - 1 );
		clip->soa[i >> 2][0][i & 3] = clip->normals[k][0];
		clip->soa[i >> 2][1][i & 3] = clip->normals[k][1];
		clip->soa[i >> 2][2][i & 3] = clip->normals[k][2];
		clip->soa[i >> 2][3][i & 3] = clip->dists[k];
	}
}

static qboolean R_PlanesThatCut( const markClip_t *clip, const float *a, const float *b, const float *c, byte *cuts, int *numCuts ) {
	const float *points[3];
	int i, j, front, back;
	float d;

	points[0] = a;
	points[1] = b;
	points[2] = c;
	*numCuts = 0;
#if defined( USE_SIMD ) && !defined( __aarch64__ ) && !defined( _M_ARM64 )
	for ( i = 0 ; i < clip->numPlanes ; i += 4 ) {
		const __m128 x = _mm_loadu_ps( clip->soa[i >> 2][0] ), y = _mm_loadu_ps( clip->soa[i >> 2][1] );
		const __m128 z = _mm_loadu_ps( clip->soa[i >> 2][2] ), w = _mm_loadu_ps( clip->soa[i >> 2][3] );
		__m128 low, high, dots;

		dots = _mm_sub_ps( _mm_add_ps( _mm_add_ps( _mm_mul_ps( x, _mm_set1_ps( a[0] ) ), _mm_mul_ps( y, _mm_set1_ps( a[1] ) ) ), _mm_mul_ps( z, _mm_set1_ps( a[2] ) ) ), w );
		low = high = dots;
		dots = _mm_sub_ps( _mm_add_ps( _mm_add_ps( _mm_mul_ps( x, _mm_set1_ps( b[0] ) ), _mm_mul_ps( y, _mm_set1_ps( b[1] ) ) ), _mm_mul_ps( z, _mm_set1_ps( b[2] ) ) ), w );
		low = _mm_min_ps( low, dots );
		high = _mm_max_ps( high, dots );
		dots = _mm_sub_ps( _mm_add_ps( _mm_add_ps( _mm_mul_ps( x, _mm_set1_ps( c[0] ) ), _mm_mul_ps( y, _mm_set1_ps( c[1] ) ) ), _mm_mul_ps( z, _mm_set1_ps( c[2] ) ) ), w );
		low = _mm_min_ps( low, dots );
		high = _mm_max_ps( high, dots );
		if ( _mm_movemask_ps( _mm_cmplt_ps( high, _mm_set1_ps( MARK_CUT_EPSILON - MARK_CUT_MARGIN ) ) ) ) {
			return qfalse;
		}
		front = _mm_movemask_ps( _mm_cmpgt_ps( low, _mm_set1_ps( MARK_CUT_EPSILON + MARK_CUT_MARGIN ) ) );
		for ( j = i ; j < i + 4 && j < clip->numPlanes ; j++, front >>= 1 ) {
			if ( !( front & 1 ) ) {
				cuts[( *numCuts )++] = j;
			}
		}
	}
	(void)points;
	(void)back;
	(void)d;
#else
	for ( i = 0 ; i < clip->numPlanes ; i++ ) {
		front = back = 0;
		for ( j = 0 ; j < 3 ; j++ ) {
			d = DotProduct( points[j], clip->normals[i] ) - clip->dists[i];
			front += d > MARK_CUT_EPSILON + MARK_CUT_MARGIN;
			back += d < MARK_CUT_EPSILON - MARK_CUT_MARGIN;
		}
		if ( back == 3 ) {
			return qfalse;
		}
		if ( front != 3 ) {
			cuts[( *numCuts )++] = i;
		}
	}
#endif
	return qtrue;
}

static void R_AddMarkFragment( markClip_t *clip, const float *a, const float *b, const float *c ) {
	vec3_t	clipPoints[2][MAX_VERTS_ON_POLY];
	byte	cuts[MAX_VERTS_ON_POLY + 2];
	int		numCuts, numClipPoints, pingPong, i;
	markFragment_t	*mf;

	if ( !R_PlanesThatCut( clip, a, b, c, cuts, &numCuts ) ) {
		return;
	}

	VectorCopy( a, clipPoints[0][0] );
	VectorCopy( b, clipPoints[0][1] );
	VectorCopy( c, clipPoints[0][2] );
	numClipPoints = 3;
	pingPong = 0;

	for ( i = 0 ; i < numCuts ; i++ ) {
		R_ChopPolyBehindPlane( numClipPoints, clipPoints[pingPong],
						   &numClipPoints, clipPoints[!pingPong],
							clip->normals[cuts[i]], clip->dists[cuts[i]], MARK_CUT_EPSILON );
		pingPong ^= 1;
		if ( numClipPoints == 0 ) {
			return;
		}
	}

	if ( numClipPoints + clip->numPoints > clip->maxPoints ) {
		return;
	}

	mf = clip->fragmentBuffer + clip->numFragments;
	mf->firstPoint = clip->numPoints;
	mf->numPoints = numClipPoints;
	Com_Memcpy( clip->pointBuffer + clip->numPoints * 3, clipPoints[pingPong], numClipPoints * sizeof(vec3_t) );

	clip->numPoints += numClipPoints;
	clip->numFragments++;
}

#define MARK_CELL			64
#define MARK_MARGIN			48
#define MARK_SETS			512
#define MARK_WAYS			4
#define MARK_ARENA			( 4 * 1024 * 1024 )
#define MARK_USES			2
#define MARK_BUILDS			2
#define MARK_NODES			256
#define MARK_LEAFS			64
#define MARK_SURFACES		512
#define MARK_TRIANGLES		4096
#define MARK_NOTHING		( -1 - MARK_LEAFS )

typedef struct {
	const cplane_t	*plane;
	int			children[2];
} markNode_t;

typedef struct {
	uint64_t	leafs;
	const cplane_t	*plane;
	qboolean	soup;
	int			firstTriangle;
	int			numTriangles;
} markSurface_t;

typedef struct {
	const float	*points[3];
	vec3_t		normal;
	float		facing;
} markTriangle_t;

typedef struct {
	int			key[3];
	int			uses;
	int			lastUsed;
	qboolean	built;
	qboolean	usable;
	int			root;
	int			numSurfaces;
	markNode_t	*nodes;
	markSurface_t	*surfaces;
	markTriangle_t	*triangles;
	boxGroup_t	*surfaceBoxes;
	boxGroup_t	*triangleBoxes;
} markCell_t;

typedef struct {
	vec3_t		mins, maxs;
	vec4_t		low, high;
	boxQuery_t	box;
	qboolean	full;
	int			numNodes, numLeafs, numSurfaces, numTriangles;
	markNode_t	nodes[MARK_NODES];
	markSurface_t	surfaces[MARK_SURFACES];
	const msurface_t	*source[MARK_SURFACES];
	markTriangle_t	triangles[MARK_TRIANGLES];
	short		found[MARK_SURFACES * 2];
} markBuild_t;

static struct {
	byte		*arena;
	int			used;
	int			frame;
	int			builds;
	markCell_t	cells[MARK_SETS][MARK_WAYS];
} markCache;

static markBuild_t markBuild;

static void R_ClearMarkCells( void ) {
	Com_Memset( &markCache, 0, sizeof( markCache ) );
	markCache.arena = ri.Hunk_Alloc( MARK_ARENA, h_low );
}

static void R_AddCellSurface( markBuild_t *build, const msurface_t *surf, int leaf ) {
	unsigned at = (unsigned)( ( (size_t)surf / sizeof( *surf ) ) * 2654435761u >> 16 );
	markSurface_t *out;

	for ( ;; at++ ) {
		at %= ARRAY_LEN( build->found );
		if ( build->found[at] < 0 ) {
			break;
		}
		if ( build->source[build->found[at]] == surf ) {
			build->surfaces[build->found[at]].leafs |= (uint64_t)1 << leaf;
			return;
		}
	}
	if ( build->numSurfaces == MARK_SURFACES ) {
		build->full = qtrue;
		return;
	}
	build->found[at] = build->numSurfaces;
	build->source[build->numSurfaces] = surf;
	out = &build->surfaces[build->numSurfaces++];
	out->leafs = (uint64_t)1 << leaf;
	out->plane = *surf->data == SF_FACE ? &( (const srfSurfaceFace_t *)surf->data )->plane : NULL;
	out->soup = *surf->data == SF_TRIANGLES;
}

static int R_AddCellNode_r( markBuild_t *build, const mnode_t *node, int depth ) {
	unsigned	mask;
	int			i, k, s;

	while ( node->contents == CONTENTS_NODE ) {
		s = BoxOnPlaneSide( build->mins, build->maxs, node->plane );
		if ( s == 1 ) {
			node = node->children[0];
		} else if ( s == 2 ) {
			node = node->children[1];
		} else {
			if ( build->numNodes == MARK_NODES || depth == MARK_LEAFS ) {
				build->full = qtrue;
				return MARK_NOTHING;
			}
			i = build->numNodes++;
			build->nodes[i].plane = node->plane;
			build->nodes[i].children[0] = R_AddCellNode_r( build, node->children[0], depth + 1 );
			build->nodes[i].children[1] = R_AddCellNode_r( build, node->children[1], depth + 1 );
			return i;
		}
	}

	if ( node->nummarksurfaces <= 0 ) {
		return MARK_NOTHING;
	}
	if ( build->numLeafs == MARK_LEAFS ) {
		build->full = qtrue;
		return MARK_NOTHING;
	}
	for ( i = 0 ; i < node->nummarksurfaces ; i += BOX_GROUP_SIZE ) {
		mask = BoxGroup_Overlap( &node->markBoxes[ i / BOX_GROUP_SIZE ], &build->box );
		for ( k = 0 ; mask ; k++, mask >>= 1 ) {
			if ( mask & 1 ) {
				R_AddCellSurface( build, node->firstmarksurface[ i + k ], build->numLeafs );
			}
		}
	}
	return -1 - build->numLeafs++;
}

static void R_AddCellTriangle( markBuild_t *build, const float *a, const float *b, const float *c, const vec3_t normal, float facing ) {
	markTriangle_t *out;

	if ( R_TriangleOutsideBox( a, b, c, build->low, build->high ) ) {
		return;
	}
	if ( build->numTriangles == MARK_TRIANGLES ) {
		build->full = qtrue;
		return;
	}
	out = &build->triangles[build->numTriangles++];
	out->points[0] = a;
	out->points[1] = b;
	out->points[2] = c;
	VectorCopy( normal, out->normal );
	out->facing = facing;
}

static void R_AddGridTriangle( markBuild_t *build, const drawVert_t *a, const drawVert_t *b, const drawVert_t *c, float facing ) {
	vec3_t v1, v2, normal;

	VectorSubtract( a->xyz, b->xyz, v1 );
	VectorSubtract( c->xyz, b->xyz, v2 );
	CrossProduct( v1, v2, normal );
	VectorNormalizeFast( normal );
	R_AddCellTriangle( build, a->xyz, b->xyz, c->xyz, normal, facing );
}

static void R_AddCellTriangles( markBuild_t *build, const msurface_t *surf, markSurface_t *out ) {
	int k, m, n;

	out->firstTriangle = build->numTriangles;
	if ( *surf->data == SF_GRID ) {
		const srfGridMesh_t *grid = (const srfGridMesh_t *)surf->data;

		for ( m = 0 ; m < grid->height - 1 ; m++ ) {
			for ( n = 0 ; n < grid->width - 1 ; n++ ) {
				const drawVert_t *dv = grid->verts + m * grid->width + n;

				R_AddGridTriangle( build, &dv[0], &dv[grid->width], &dv[1], -0.1f );
				R_AddGridTriangle( build, &dv[1], &dv[grid->width], &dv[grid->width + 1], -0.05f );
			}
		}
	} else if ( *surf->data == SF_FACE ) {
		const srfSurfaceFace_t *face = (const srfSurfaceFace_t *)surf->data;
		const int *indexes = (const int *)( (const byte *)face + face->ofsIndices );

		for ( k = 0 ; k < face->numIndices ; k += 3 ) {
			R_AddCellTriangle( build, face->points[indexes[k]], face->points[indexes[k+1]], face->points[indexes[k+2]], face->plane.normal, 0.0f );
		}
	} else {
		const srfTriangles_t *tri = (const srfTriangles_t *)surf->data;

		for ( k = 0 ; k < tri->numIndexes ; k += 3 ) {
			R_AddCellTriangle( build, tri->verts[tri->indexes[k]].xyz, tri->verts[tri->indexes[k+1]].xyz, tri->verts[tri->indexes[k+2]].xyz, vec3_origin, 0.0f );
		}
	}
	out->numTriangles = build->numTriangles - out->firstTriangle;
	while ( ( build->numTriangles & ( BOX_GROUP_SIZE - 1 ) ) && build->numTriangles < MARK_TRIANGLES ) {
		build->triangles[build->numTriangles++].points[0] = NULL;
	}
}

static void *R_MarkArena( int size ) {
	void *out = markCache.arena + markCache.used;

	markCache.used += PAD( size, 16 );
	return out;
}

static void R_BuildMarkCell( markCell_t *cell, const int key[3] ) {
	markBuild_t	*build = &markBuild;
	const markTriangle_t *t;
	vec3_t		mins, maxs;
	int			i, j, size, root;

	for ( i = 0 ; i < 3 ; i++ ) {
		build->mins[i] = key[i] * MARK_CELL - MARK_MARGIN;
		build->maxs[i] = ( key[i] + 1 ) * MARK_CELL + MARK_MARGIN;
		build->low[i] = build->mins[i] - 1.0f;
		build->high[i] = build->maxs[i] + 1.0f;
	}
	build->low[3] = build->high[3] = 0.0f;
	BoxGroup_Query( &build->box, build->low, build->high );
	build->full = qfalse;
	build->numNodes = build->numLeafs = build->numSurfaces = build->numTriangles = 0;
	Com_Memset( build->found, -1, sizeof( build->found ) );

	root = R_AddCellNode_r( build, tr.world->nodes, 0 );
	for ( i = 0 ; i < build->numSurfaces && !build->full ; i++ ) {
		R_AddCellTriangles( build, build->source[i], &build->surfaces[i] );
	}

	size = PAD( build->numNodes * sizeof( markNode_t ), 16 ) + PAD( build->numSurfaces * sizeof( markSurface_t ), 16 ) +
		PAD( build->numTriangles * sizeof( markTriangle_t ), 16 ) +
		PAD( ( build->numSurfaces + BOX_GROUP_SIZE - 1 ) / BOX_GROUP_SIZE * sizeof( boxGroup_t ), 16 ) +
		PAD( ( build->numTriangles + BOX_GROUP_SIZE - 1 ) / BOX_GROUP_SIZE * sizeof( boxGroup_t ), 16 );
	if ( markCache.used + size > MARK_ARENA ) {
		Com_Memset( markCache.cells, 0, sizeof( markCache.cells ) );
		markCache.used = 0;
	}
	Com_Memset( cell, 0, sizeof( *cell ) );
	VectorCopy( key, cell->key );
	cell->uses = MARK_USES;
	cell->lastUsed = tr.frameCount;
	cell->built = qtrue;
	cell->root = root;
	cell->usable = !build->full && size <= MARK_ARENA;
	if ( !cell->usable ) {
		return;
	}

	cell->numSurfaces = build->numSurfaces;
	cell->nodes = R_MarkArena( build->numNodes * sizeof( markNode_t ) );
	cell->surfaces = R_MarkArena( build->numSurfaces * sizeof( markSurface_t ) );
	cell->triangles = R_MarkArena( build->numTriangles * sizeof( markTriangle_t ) );
	cell->surfaceBoxes = R_MarkArena( ( build->numSurfaces + BOX_GROUP_SIZE - 1 ) / BOX_GROUP_SIZE * sizeof( boxGroup_t ) );
	cell->triangleBoxes = R_MarkArena( ( build->numTriangles + BOX_GROUP_SIZE - 1 ) / BOX_GROUP_SIZE * sizeof( boxGroup_t ) );
	Com_Memcpy( cell->nodes, build->nodes, build->numNodes * sizeof( markNode_t ) );
	Com_Memcpy( cell->surfaces, build->surfaces, build->numSurfaces * sizeof( markSurface_t ) );
	Com_Memcpy( cell->triangles, build->triangles, build->numTriangles * sizeof( markTriangle_t ) );
	for ( i = 0 ; i < PAD( build->numSurfaces, BOX_GROUP_SIZE ) ; i++ ) {
		if ( i < build->numSurfaces && R_MarkableBounds( build->source[i], mins, maxs ) ) {
			BoxGroup_Set( cell->surfaceBoxes, i, mins, maxs );
		} else {
			BoxGroup_SetEmpty( cell->surfaceBoxes, i );
		}
	}
	for ( i = 0 ; i < PAD( build->numTriangles, BOX_GROUP_SIZE ) ; i++ ) {
		t = &build->triangles[i];
		if ( i < build->numTriangles && t->points[0] ) {
			for ( j = 0 ; j < 3 ; j++ ) {
				mins[j] = MIN( MIN( t->points[0][j], t->points[1][j] ), t->points[2][j] );
				maxs[j] = MAX( MAX( t->points[0][j], t->points[1][j] ), t->points[2][j] );
			}
			BoxGroup_Set( cell->triangleBoxes, i, mins, maxs );
		} else {
			BoxGroup_SetEmpty( cell->triangleBoxes, i );
		}
	}
}

static const markCell_t *R_FindMarkCell( const vec3_t mins, const vec3_t maxs, const vec3_t low, const vec3_t high ) {
	markCell_t *set, *cell;
	int key[3], i;
	float base;

	if ( !markCache.arena ) {
		return NULL;
	}
	for ( i = 0 ; i < 3 ; i++ ) {
		key[i] = (int)floorf( ( mins[i] + maxs[i] ) * ( 0.5f / MARK_CELL ) );
		base = key[i] * MARK_CELL;
		if ( !( MIN( mins[i], low[i] ) >= base - MARK_MARGIN && MAX( maxs[i], high[i] ) <= base + MARK_CELL + MARK_MARGIN ) ) {
			return NULL;
		}
	}
	set = cell = markCache.cells[ ( (unsigned)key[0] * 73856093u ^ (unsigned)key[1] * 19349663u ^ (unsigned)key[2] * 83492791u ) % MARK_SETS ];
	for ( i = 0 ; i < MARK_WAYS ; i++ ) {
		if ( set[i].uses && set[i].key[0] == key[0] && set[i].key[1] == key[1] && set[i].key[2] == key[2] ) {
			cell = &set[i];
			break;
		}
		if ( set[i].lastUsed < cell->lastUsed ) {
			cell = &set[i];
		}
	}
	if ( i == MARK_WAYS ) {
		Com_Memset( cell, 0, sizeof( *cell ) );
		VectorCopy( key, cell->key );
	}
	cell->lastUsed = tr.frameCount;
	if ( !cell->built ) {
		if ( markCache.frame != tr.frameCount ) {
			markCache.frame = tr.frameCount;
			markCache.builds = 0;
		}
		if ( cell->uses < MARK_USES || markCache.builds == MARK_BUILDS ) {
			cell->uses++;
			return NULL;
		}
		markCache.builds++;
		R_BuildMarkCell( cell, key );
	}
	return cell->usable ? cell : NULL;
}

static uint64_t R_TouchedLeafs( const markCell_t *cell, vec3_t mins, vec3_t maxs ) {
	int			stack[MARK_LEAFS];
	int			depth = 0, n = cell->root, s;
	uint64_t	leafs = 0;

	for ( ;; ) {
		if ( n < 0 ) {
			if ( n != MARK_NOTHING ) {
				leafs |= (uint64_t)1 << ( -1 - n );
			}
			if ( !depth ) {
				return leafs;
			}
			n = stack[--depth];
			continue;
		}
		s = BoxOnPlaneSide( mins, maxs, (cplane_t *)cell->nodes[n].plane );
		if ( s == 1 ) {
			n = cell->nodes[n].children[0];
		} else if ( s == 2 ) {
			n = cell->nodes[n].children[1];
		} else {
			stack[depth++] = cell->nodes[n].children[1];
			n = cell->nodes[n].children[0];
		}
	}
}

static void R_MarkCellFragments( const markCell_t *cell, markQuery_t *q, const vec4_t low, const vec4_t high, markClip_t *clip ) {
	const uint64_t	touched = R_TouchedLeafs( cell, q->mins, q->maxs );
	const markSurface_t	*surf;
	const markTriangle_t	*t;
	unsigned	mask, hits;
	int			i, j, k, n;

	for ( i = 0 ; i < cell->numSurfaces ; i += BOX_GROUP_SIZE ) {
		mask = BoxGroup_Overlap( &cell->surfaceBoxes[ i / BOX_GROUP_SIZE ], &q->box );
		for ( k = 0 ; mask ; k++, mask >>= 1 ) {
			if ( !( mask & 1 ) ) {
				continue;
			}
			surf = &cell->surfaces[ i + k ];
			if ( !( surf->leafs & touched ) || ( surf->soup && !r_marksOnTriangleMeshes->integer ) ) {
				continue;
			}
			if ( surf->plane && ( DotProduct( surf->plane->normal, q->dir ) > -0.5 || BoxOnPlaneSide( q->mins, q->maxs, (cplane_t *)surf->plane ) != 3 ) ) {
				continue;
			}
			for ( n = 0 ; n < surf->numTriangles ; n += BOX_GROUP_SIZE ) {
				hits = BoxGroup_Overlap( &cell->triangleBoxes[ ( surf->firstTriangle + n ) / BOX_GROUP_SIZE ], &q->box );
				for ( j = 0 ; hits ; j++, hits >>= 1 ) {
					if ( !( hits & 1 ) ) {
						continue;
					}
					t = &cell->triangles[ surf->firstTriangle + n + j ];
					if ( t->facing < 0.0f && !( DotProduct( t->normal, q->dir ) < t->facing ) ) {
						continue;
					}
					if ( R_TriangleOutsideBox( t->points[0], t->points[1], t->points[2], low, high ) ) {
						continue;
					}
					R_AddMarkFragment( clip, t->points[0], t->points[1], t->points[2] );
					if ( clip->numFragments == clip->maxFragments ) {
						return;
					}
				}
			}
		}
	}
}

static ID_INLINE void R_GrowBounds( const vec3_t v, vec3_t mins, vec3_t maxs ) {
	int i;

	for ( i = 0 ; i < 3 ; i++ ) {
		mins[i] = v[i] < mins[i] ? v[i] : mins[i];
		maxs[i] = v[i] > maxs[i] ? v[i] : maxs[i];
	}
}

int R_MarkFragments( int numPoints, const vec3_t *points, const vec3_t projection,
				   int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer ) {
	int				numsurfaces, numPlanes;
	int				i, k, m, n;
	surfaceType_t	*surfaces[64];
	vec3_t			mins, maxs;
	vec3_t			normals[MAX_VERTS_ON_POLY+2];
	float			dists[MAX_VERTS_ON_POLY+2];
	const markCell_t	*cell;
	markClip_t		clip;
	srfGridMesh_t	*cv;
	drawVert_t		*dv;
	vec3_t			normal;
	vec3_t			projectionDir;
	vec3_t			v1, v2;
	vec4_t			low, high;
	markQuery_t		query;
	int				*indexes;

	if (numPoints <= 0) {
		return 0;
	}

	VectorNormalize2( projection, projectionDir );
	ClearBounds( mins, maxs );
	for ( i = 0 ; i < numPoints ; i++ ) {
		vec3_t	temp;

		R_GrowBounds( points[i], mins, maxs );
		VectorAdd( points[i], projection, temp );
		R_GrowBounds( temp, mins, maxs );
		VectorMA( points[i], -20, projectionDir, temp );
		R_GrowBounds( temp, mins, maxs );
	}

	if (numPoints > MAX_VERTS_ON_POLY) numPoints = MAX_VERTS_ON_POLY;
	ClearBounds( low, high );
	for ( i = 0 ; i < numPoints ; i++ ) {
		vec3_t	temp;

		VectorMA( points[i], 20, projectionDir, temp );
		R_GrowBounds( temp, low, high );
		VectorMA( points[i], -32, projectionDir, temp );
		R_GrowBounds( temp, low, high );
	}
	for ( i = 0 ; i < 3 ; i++ ) {
		low[i] -= 1.0f;
		high[i] += 1.0f;
	}
	low[3] = high[3] = 0.0f;
	for ( i = 0 ; i < numPoints ; i++ ) {
		VectorSubtract(points[(i+1)%numPoints], points[i], v1);
		VectorAdd(points[i], projection, v2);
		VectorSubtract(points[i], v2, v2);
		CrossProduct(v1, v2, normals[i]);
		VectorNormalizeFast(normals[i]);
		dists[i] = DotProduct(normals[i], points[i]);
	}
	VectorCopy(projectionDir, normals[numPoints]);
	dists[numPoints] = DotProduct(normals[numPoints], points[0]) - 32;
	VectorCopy(projectionDir, normals[numPoints+1]);
	VectorInverse(normals[numPoints+1]);
	dists[numPoints+1] = DotProduct(normals[numPoints+1], points[0]) - 20;
	numPlanes = numPoints + 2;

	VectorCopy( mins, query.mins );
	VectorCopy( maxs, query.maxs );
	VectorCopy( projectionDir, query.dir );
	BoxGroup_Query( &query.box, low, high );

	clip.numPlanes = numPlanes;
	clip.normals = normals;
	clip.dists = dists;
	clip.maxPoints = maxPoints;
	clip.pointBuffer = pointBuffer;
	clip.maxFragments = maxFragments;
	clip.fragmentBuffer = fragmentBuffer;
	clip.numPoints = 0;
	clip.numFragments = 0;
	R_SetupMarkClip( &clip );

	cell = R_FindMarkCell( mins, maxs, low, high );
	if ( cell ) {
		R_MarkCellFragments( cell, &query, low, high, &clip );
		return clip.numFragments;
	}

	tr.viewCount++;
	query.list = surfaces;
	query.listSize = ARRAY_LEN( surfaces );
	query.listLength = 0;
	R_BoxSurfaces_r( tr.world->nodes, &query );
	numsurfaces = query.listLength;

	for ( i = 0 ; i < numsurfaces ; i++ ) {

		if (*surfaces[i] == SF_GRID) {

			cv = (srfGridMesh_t *) surfaces[i];
			for ( m = 0 ; m < cv->height - 1 ; m++ ) {
				for ( n = 0 ; n < cv->width - 1 ; n++ ) {

					dv = cv->verts + m * cv->width + n;
					if ( R_TriangleOutsideBox( dv[0].xyz, dv[cv->width].xyz, dv[1].xyz, low, high ) &&
						R_TriangleOutsideBox( dv[1].xyz, dv[cv->width].xyz, dv[cv->width+1].xyz, low, high ) ) {
						continue;
					}

					VectorSubtract(dv[0].xyz, dv[cv->width].xyz, v1);
					VectorSubtract(dv[1].xyz, dv[cv->width].xyz, v2);
					CrossProduct(v1, v2, normal);
					VectorNormalizeFast(normal);
					if (DotProduct(normal, projectionDir) < -0.1) {
						R_AddMarkFragment( &clip, dv[0].xyz, dv[cv->width].xyz, dv[1].xyz );
						if ( clip.numFragments == maxFragments ) {
							return clip.numFragments;
						}
					}

					VectorSubtract(dv[1].xyz, dv[cv->width].xyz, v1);
					VectorSubtract(dv[cv->width+1].xyz, dv[cv->width].xyz, v2);
					CrossProduct(v1, v2, normal);
					VectorNormalizeFast(normal);
					if (DotProduct(normal, projectionDir) < -0.05) {
						R_AddMarkFragment( &clip, dv[1].xyz, dv[cv->width].xyz, dv[cv->width+1].xyz );
						if ( clip.numFragments == maxFragments ) {
							return clip.numFragments;
						}
					}
				}
			}
		}
		else if (*surfaces[i] == SF_FACE) {

			srfSurfaceFace_t *surf = ( srfSurfaceFace_t * ) surfaces[i];

			if (DotProduct(surf->plane.normal, projectionDir) > -0.5) {
				continue;
			}

			indexes = (int *)( (byte *)surf + surf->ofsIndices );
			for ( k = 0 ; k < surf->numIndices ; k += 3 ) {
				if ( R_TriangleOutsideBox( surf->points[indexes[k]], surf->points[indexes[k+1]], surf->points[indexes[k+2]], low, high ) ) {
					continue;
				}
				R_AddMarkFragment( &clip, surf->points[indexes[k]], surf->points[indexes[k+1]], surf->points[indexes[k+2]] );
				if ( clip.numFragments == maxFragments ) {
					return clip.numFragments;
				}
			}
		}
		else if(*surfaces[i] == SF_TRIANGLES && r_marksOnTriangleMeshes->integer) {

			srfTriangles_t *surf = (srfTriangles_t *) surfaces[i];

			for (k = 0; k < surf->numIndexes; k += 3)
			{
				if ( R_TriangleOutsideBox( surf->verts[surf->indexes[k]].xyz, surf->verts[surf->indexes[k+1]].xyz, surf->verts[surf->indexes[k+2]].xyz, low, high ) ) {
					continue;
				}
				R_AddMarkFragment( &clip, surf->verts[surf->indexes[k]].xyz, surf->verts[surf->indexes[k+1]].xyz, surf->verts[surf->indexes[k+2]].xyz );
				if ( clip.numFragments == maxFragments ) {
					return clip.numFragments;
				}
			}
		}
	}
	return clip.numFragments;
}

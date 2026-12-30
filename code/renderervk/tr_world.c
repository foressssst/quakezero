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

static qboolean	R_CullTriSurf( srfTriangles_t *cv ) {
	int 	boxCull;

	boxCull = R_CullLocalBox( cv->bounds );

	if ( boxCull == CULL_OUT ) {
		return qtrue;
	}
	return qfalse;
}

static qboolean	R_CullGrid( srfGridMesh_t *cv ) {
	int 	boxCull;
	int 	sphereCull;

	if ( r_nocurves->integer ) {
		return qtrue;
	}

	if ( tr.currentEntityNum != REFENTITYNUM_WORLD ) {
		sphereCull = R_CullLocalPointAndRadius( cv->localOrigin, cv->meshRadius );
	} else {
		sphereCull = R_CullPointAndRadius( cv->localOrigin, cv->meshRadius );
	}

	if ( sphereCull == CULL_OUT )
	{
		tr.pc.c_sphere_cull_patch_out++;
		return qtrue;
	}
	else if ( sphereCull == CULL_CLIP )
	{
		tr.pc.c_sphere_cull_patch_clip++;

		boxCull = R_CullLocalBox( cv->meshBounds );

		if ( boxCull == CULL_OUT ) 
		{
			tr.pc.c_box_cull_patch_out++;
			return qtrue;
		}
		else if ( boxCull == CULL_IN )
		{
			tr.pc.c_box_cull_patch_in++;
		}
		else
		{
			tr.pc.c_box_cull_patch_clip++;
		}
	}
	else
	{
		tr.pc.c_sphere_cull_patch_in++;
	}

	return qfalse;
}

static qboolean	R_CullSurface( const surfaceType_t *surface, shader_t *shader ) {
	srfSurfaceFace_t *sface;
	float			d;

	if ( r_nocull->integer ) {
		return qfalse;
	}

	if ( *surface == SF_GRID ) {
		return R_CullGrid( (srfGridMesh_t *)surface );
	}

	if ( *surface == SF_TRIANGLES ) {
		return R_CullTriSurf( (srfTriangles_t *)surface );
	}

	if ( *surface != SF_FACE ) {
		return qfalse;
	}

	if ( shader->cullType == CT_TWO_SIDED ) {
		return qfalse;
	}

	if ( !r_facePlaneCull->integer ) {
		return qfalse;
	}

	sface = ( srfSurfaceFace_t * ) surface;
	d = DotProduct (tr.or.viewOrigin, sface->plane.normal);

	if ( shader->cullType == CT_FRONT_SIDED ) {
		if ( d < sface->plane.dist - 8 ) {
			return qtrue;
		}
	} else {
		if ( d > sface->plane.dist + 8 ) {
			return qtrue;
		}
	}

	return qfalse;
}

#ifdef USE_PMLIGHT
qboolean R_LightCullBounds( const dlight_t* dl, const vec3_t mins, const vec3_t maxs )
{
	if ( dl->linear ) {
		if (dl->transformed[0] - dl->radius > maxs[0] && dl->transformed2[0] - dl->radius > maxs[0] )
			return qtrue;
		if (dl->transformed[0] + dl->radius < mins[0] && dl->transformed2[0] + dl->radius < mins[0] )
			return qtrue;

		if (dl->transformed[1] - dl->radius > maxs[1] && dl->transformed2[1] - dl->radius > maxs[1] )
			return qtrue;
		if (dl->transformed[1] + dl->radius < mins[1] && dl->transformed2[1] + dl->radius < mins[1] )
			return qtrue;

		if (dl->transformed[2] - dl->radius > maxs[2] && dl->transformed2[2] - dl->radius > maxs[2] )
			return qtrue;
		if (dl->transformed[2] + dl->radius < mins[2] && dl->transformed2[2] + dl->radius < mins[2] )
			return qtrue;

		return qfalse;
	}

	if (dl->transformed[0] - dl->radius > maxs[0])
		return qtrue;
	if (dl->transformed[0] + dl->radius < mins[0])
		return qtrue;

	if (dl->transformed[1] - dl->radius > maxs[1])
		return qtrue;
	if (dl->transformed[1] + dl->radius < mins[1])
		return qtrue;

	if (dl->transformed[2] - dl->radius > maxs[2])
		return qtrue;
	if (dl->transformed[2] + dl->radius < mins[2])
		return qtrue;

	return qfalse;
}

static qboolean R_LightCullFace( const srfSurfaceFace_t* face, const dlight_t* dl )
{
	float d = DotProduct( dl->transformed, face->plane.normal ) - face->plane.dist;
	if ( dl->linear )
	{
		float d2 = DotProduct( dl->transformed2, face->plane.normal ) - face->plane.dist;
		if ( (d < -dl->radius) && (d2 < -dl->radius) )
			return qtrue;
		if ( (d > dl->radius) && (d2 > dl->radius) ) 
			return qtrue;
	} 
	else 
	{
		if ( (d < -dl->radius) || (d > dl->radius) )
			return qtrue;
	}

	return qfalse;
}

static qboolean R_LightCullSurface( const surfaceType_t* surface, const dlight_t* dl )
{
	switch (*surface) {
	case SF_FACE:
		return R_LightCullFace( (const srfSurfaceFace_t*)surface, dl );
	case SF_GRID: {
		const srfGridMesh_t* grid = (const srfGridMesh_t*)surface;
		return R_LightCullBounds( dl, grid->meshBounds[0], grid->meshBounds[1] );
		}
	case SF_TRIANGLES: {
		const srfTriangles_t* tris = (const srfTriangles_t*)surface;
		return R_LightCullBounds( dl, tris->bounds[0], tris->bounds[1] );
		}
	default:
		return qfalse;
	};
}
#endif

#ifdef USE_LEGACY_DLIGHTS
static int R_DlightFace( srfSurfaceFace_t *face, int dlightBits ) {
	float		d;
	int			i;
	const dlight_t	*dl;

	for ( i = 0; i < tr.refdef.num_dlights; i++ ) {
		if ( ! ( dlightBits & ( 1 << i ) ) ) {
			continue;
		}
		dl = &tr.refdef.dlights[i];
		d = DotProduct( dl->transformed, face->plane.normal ) - face->plane.dist;
		if ( d < -dl->radius || d > dl->radius ) {
			dlightBits &= ~( 1 << i );
		}
	}

	if ( !dlightBits ) {
		tr.pc.c_dlightSurfacesCulled++;
	}

	face->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
}

static int R_DlightGrid( srfGridMesh_t *grid, int dlightBits ) {
	int			i;
	const dlight_t	*dl;

	for ( i = 0 ; i < tr.refdef.num_dlights ; i++ ) {
		if ( ! ( dlightBits & ( 1 << i ) ) ) {
			continue;
		}
		dl = &tr.refdef.dlights[i];
		if ( dl->transformed[0] - dl->radius > grid->meshBounds[1][0]
			|| dl->transformed[0] + dl->radius < grid->meshBounds[0][0]
			|| dl->transformed[1] - dl->radius > grid->meshBounds[1][1]
			|| dl->transformed[1] + dl->radius < grid->meshBounds[0][1]
			|| dl->transformed[2] - dl->radius > grid->meshBounds[1][2]
			|| dl->transformed[2] + dl->radius < grid->meshBounds[0][2] ) {
			dlightBits &= ~( 1 << i );
		}
	}

	if ( !dlightBits ) {
		tr.pc.c_dlightSurfacesCulled++;
	}

	grid->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
}

static int R_DlightTrisurf( srfTriangles_t *surf, int dlightBits ) {
	surf->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
}

static int R_DlightSurface( msurface_t *surf, int dlightBits ) {
	if ( *surf->data == SF_FACE ) {
		dlightBits = R_DlightFace( (srfSurfaceFace_t *)surf->data, dlightBits );
	} else if ( *surf->data == SF_GRID ) {
		dlightBits = R_DlightGrid( (srfGridMesh_t *)surf->data, dlightBits );
	} else if ( *surf->data == SF_TRIANGLES ) {
		dlightBits = R_DlightTrisurf( (srfTriangles_t *)surf->data, dlightBits );
	} else {
		dlightBits = 0;
	}

	if ( dlightBits ) {
		tr.pc.c_dlightSurfaces++;
	}

	return dlightBits;
}
#endif

#ifdef USE_LEGACY_DLIGHTS
static qboolean R_SurfaceInVBO( const msurface_t *surf ) {
	const int *item = World_SurfaceItem( surf );

	return item && *item && !surf->shader->remappedShader;
}
#endif

static void R_AddWorldSurface( msurface_t *surf, int dlightBits ) {
	if ( surf->viewCount == tr.viewCount ) {
		return;
	}

	surf->viewCount = tr.viewCount;

	if ( R_CullSurface( surf->data, surf->shader ) ) {
		return;
	}

#ifdef USE_PMLIGHT
#ifdef USE_LEGACY_DLIGHTS
	if ( r_dlightMode->integer ) 
#endif
	{
		surf->vcVisible = tr.viewCount;
		R_AddDrawSurf( surf->data, surf->shader, surf->fogIndex, 0 );
		return;
	}
#endif

#ifdef USE_LEGACY_DLIGHTS
	dlightBits = R_DlightSurface( surf, dlightBits );

	R_AddDrawSurf( surf->data, surf->shader, surf->fogIndex, ( dlightBits && !R_SurfaceInVBO( surf ) ) ? 1 : 0 );
#endif
}

#ifdef USE_PMLIGHT
static void R_AddLitSurface( msurface_t *surf, const dlight_t *light )
{

	if ( surf->vcVisible != tr.viewCount ) {
		return;
	}

	if ( surf->shader->lightingStage < 0 ) {
		return;
	}

	if ( surf->lightCount == tr.lightCount )
		return;

	surf->lightCount = tr.lightCount;

	if ( R_LightCullSurface( surf->data, light ) ) {
		tr.pc.c_lit_culls++;
		return;
	}

	R_AddLitSurf( surf->data, surf->shader, surf->fogIndex );
}

static void R_LightWorldSurfaces( const worldList_t *list, const uint32_t *visible, const dlight_t *dl ) {
	worldLight_t light;
	uint32_t bits;
	int w;

	World_SetLight( &light, dl->origin, dl->linear ? dl->origin2 : dl->origin, dl->radius );

	for ( w = 0; w < list->numWords; w++ ) {
		if ( !visible[w] ) {
			continue;
		}
		for ( bits = World_WordLit( list->boxes, w, visible[w], &light ); bits; bits &= bits - 1 ) {
			const msurface_t *surf = list->surfaces[ w * 32 + World_FirstBit( bits ) ];

			if ( surf->shader->lightingStage < 0 ) {
				continue;
			}
			if ( R_LightCullSurface( surf->data, dl ) ) {
				tr.pc.c_lit_culls++;
				continue;
			}
			R_AddLitSurf( surf->data, surf->shader, surf->fogIndex );
		}
	}
}
#endif

void R_AddBrushModelSurfaces ( trRefEntity_t *ent ) {
	bmodel_t	*bmodel;
	int			clip;
	const model_t		*pModel;
	int			i;

	pModel = R_GetModelByHandle( ent->e.hModel );

	bmodel = pModel->bmodel;

	clip = R_CullLocalBox( bmodel->bounds );
	if ( clip == CULL_OUT ) {
		return;
	}

#ifdef USE_PMLIGHT
#ifdef USE_LEGACY_DLIGHTS
	if ( r_dlightMode->integer ) 
#endif
	{
		dlight_t *dl;
		int s;

		for ( s = 0; s < bmodel->numSurfaces; s++ ) {
			R_AddWorldSurface( bmodel->firstSurface + s, 0 );
		}

		R_SetupEntityLighting( &tr.refdef, ent );

		R_TransformDlights( tr.viewParms.num_dlights, tr.viewParms.dlights, &tr.or );

		for ( i = 0; i < tr.viewParms.num_dlights; i++ ) {
			dl = &tr.viewParms.dlights[i];
			if ( !R_LightCullBounds( dl, bmodel->bounds[0], bmodel->bounds[1] ) ) {
				tr.lightCount++;
				tr.light = dl;
				for ( s = 0; s < bmodel->numSurfaces; s++ ) {
					R_AddLitSurface( bmodel->firstSurface + s, dl );
				}
			}
		}
		return;
	}
#endif

#ifdef USE_LEGACY_DLIGHTS
	R_SetupEntityLighting( &tr.refdef, ent );
	R_DlightBmodel( bmodel );

	for ( i = 0 ; i < bmodel->numSurfaces ; i++ ) {
		R_AddWorldSurface( bmodel->firstSurface + i, tr.currentEntity->needDlights );
	}
#endif
}

static mnode_t *R_PointInLeaf( const vec3_t p ) {
	mnode_t		*node;
	float		d;
	const cplane_t	*plane;

	if ( !tr.world ) {
		ri.Error (ERR_DROP, "R_PointInLeaf: bad model");
	}

	node = tr.world->nodes;
	while( 1 ) {
		if (node->contents != CONTENTS_NODE ) {
			break;
		}
		plane = node->plane;
		d = DotProduct (p,plane->normal) - plane->dist;
		if (d > 0) {
			node = node->children[0];
		} else {
			node = node->children[1];
		}
	}

	return node;
}

static const byte *R_ClusterPVS (int cluster) {
	if ( !tr.world->vis || cluster < 0 || cluster >= tr.world->numClusters ) {
		return tr.world->novis;
	}

	return tr.world->vis + cluster * tr.world->clusterBytes;
}

qboolean R_inPVS( const vec3_t p1, const vec3_t p2 ) {
	const mnode_t *leaf;
	const byte	*vis;

	leaf = R_PointInLeaf( p1 );
	if ( leaf->cluster < 0 )
		return qfalse;
	vis = ri.CM_ClusterPVS( leaf->cluster );
	leaf = R_PointInLeaf( p2 );
	if ( leaf->cluster < 0 )
		return qfalse;

	if ( !(vis[leaf->cluster>>3] & (1<<(leaf->cluster&7))) ) {
		return qfalse;
	}
	return qtrue;
}

static void R_MarkLeaves( worldList_t *list ) {
	const mnode_t *leaf;

	if ( r_lockpvs->integer && list->set ) {
		return;
	}

	leaf = R_PointInLeaf( tr.viewParms.pvsOrigin );

	if ( r_showcluster->modified || ( r_showcluster->integer && leaf->cluster != tr.viewCluster ) ) {
		r_showcluster->modified = qfalse;
		if ( r_showcluster->integer ) {
			ri.Printf( PRINT_ALL, "cluster:%i  area:%i\n", leaf->cluster, leaf->area );
		}
	}

	tr.viewCluster = leaf->cluster;
	World_UseSet( list, tr.world, r_novis->integer ? -1 : leaf->cluster, R_ClusterPVS( leaf->cluster ), tr.refdef.areamask );
}

static void R_HideCurves( const worldList_t *list, uint32_t *visible ) {
	uint32_t bits;
	int w;

	for ( w = 0; w < list->numWords; w++ ) {
		for ( bits = visible[w]; bits; bits &= bits - 1 ) {
			const int bit = World_FirstBit( bits );

			if ( *list->surfaces[ w * 32 + bit ]->data == SF_GRID ) {
				visible[w] &= ~( 1u << bit );
			}
		}
	}
}

static void R_AddRunSurfaces( const worldList_t *list, const worldRun_t *run, const worldView_t *view ) {
	const int last = run->first + run->count - 1;
	uint32_t bits;
	int w;

	for ( w = run->first >> 5; w <= last >> 5; w++ ) {
		for ( bits = World_Word( view->visible, w, run->first, last ); bits; bits &= bits - 1 ) {
			const int bit = World_FirstBit( bits );
			surfaceType_t *surface = list->surfaces[ w * 32 + bit ]->data;
			int lit = 0;

#ifdef USE_LEGACY_DLIGHTS
			const int dlightBits = view->lit[w] & ( 1u << bit ) ? view->runLights[ run - list->runs ] : 0;

			if ( *surface == SF_FACE ) {
				( (srfSurfaceFace_t *)surface )->dlightBits[ tr.smpFrame ] = dlightBits;
			} else if ( *surface == SF_GRID ) {
				( (srfGridMesh_t *)surface )->dlightBits[ tr.smpFrame ] = dlightBits;
			} else if ( *surface == SF_TRIANGLES ) {
				( (srfTriangles_t *)surface )->dlightBits[ tr.smpFrame ] = dlightBits;
			}
			lit = dlightBits ? 1 : 0;
#endif
			R_AddDrawSurf( surface, run->shader, run->fogIndex, lit );
		}
	}
}

static qboolean R_AddWorldRuns( const worldList_t *list, const worldView_t *view ) {
	qboolean remapped = qfalse;
	int i, w;

	for ( i = 0; i < list->numRuns; i++ ) {
		const worldRun_t *run = &list->runs[i];
		const int last = run->first + run->count - 1;

		for ( w = run->first >> 5; w <= last >> 5; w++ ) {
			if ( World_Word( view->visible, w, run->first, last ) ) {
				break;
			}
		}
		if ( w > last >> 5 ) {
			continue;
		}

		if ( view->runs && run->inVBO && run->shader->sort > SS_PORTAL && !run->shader->remappedShader ) {
			R_AddDrawSurf( &view->runs[i].surfaceType, run->shader, run->fogIndex, 0 );
		} else {
			R_AddRunSurfaces( list, run, view );
			remapped = remapped || run->shader->remappedShader;
		}
	}
	return remapped;
}

static void R_AddAdvertisements( unsigned int dlightBits ) {
	int i, j, k;

	for ( i = 0; i < tr.world->numAdSurfaces; i++ ) {
		const adSurface_t *ad = &tr.world->adSurfaces[i];
		msurface_t *surf = ad->bmodel->firstSurface;
		vec3_t delta;

		if ( !R_inPVS( tr.viewParms.or.origin, ad->center ) ) {
			continue;
		}
		if ( surf->viewCount == tr.viewCount ) {
			continue;
		}

		VectorSubtract( tr.viewParms.or.origin, ad->center, delta );
		if ( DotProduct( ad->normal, delta ) < 0.0f ) {
			continue;
		}

		if ( !r_nocull->integer ) {
			for ( j = 0; j < 4; j++ ) {
				const cplane_t *frust = &tr.viewParms.frustum[j];

				for ( k = 0; k < 4; k++ ) {
					if ( DotProduct( ad->rect[k], frust->normal ) > frust->dist ) {
						break;
					}
				}
				if ( k == 4 ) {
					break;
				}
			}
			if ( j < 4 ) {
				surf->viewCount = tr.viewCount;
				continue;
			}
		}

		R_AddWorldSurface( surf, dlightBits );
	}
}

#ifdef USE_PMLIGHT
static void R_LightAdvertisements( const dlight_t *dl ) {
	int i;

	for ( i = 0; i < tr.world->numAdSurfaces; i++ ) {
		const bmodel_t *bmodel = tr.world->adSurfaces[i].bmodel;

		if ( !R_LightCullBounds( dl, bmodel->bounds[0], bmodel->bounds[1] ) ) {
			R_AddLitSurface( bmodel->firstSurface, dl );
		}
	}
}
#endif

void R_AddWorldSurfaces( void ) {
	worldList_t *list;
	worldView_t *view;
	worldPlane_t planes[4], leafPlanes[4];
	int numPlanes = 0;
	int i;

	if ( !r_drawworld->integer ) {
		return;
	}

	if ( tr.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}

	tr.currentEntityNum = REFENTITYNUM_WORLD;
	tr.shiftedEntityNum = tr.currentEntityNum << QSORT_REFENTITYNUM_SHIFT;

	list = tr.world->list;
	view = &list->views[ tr.smpFrame ][ MIN( tr.worldViews, WORLD_VIEWS ) ];
	tr.worldViews++;

	R_MarkLeaves( list );

	if ( !r_nocull->integer ) {
		for ( ; numPlanes < 4; numPlanes++ ) {
			const cplane_t *frust = &tr.viewParms.frustum[numPlanes];

			World_SetPlane( &leafPlanes[numPlanes], frust->normal, frust->dist );
			World_SetPlane( &planes[numPlanes], frust->normal, frust->dist - 1.0f );
		}
	}

	ClearBounds( tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
	tr.pc.c_leafs += World_CullLeafs( list, view->leafs, leafPlanes, numPlanes, tr.viewParms.visBounds );

	World_Cull( list, view->visible, planes, numPlanes, numPlanes && r_facePlaneCull->integer ? tr.or.viewOrigin : NULL );
	World_CullLoose( list, view );
	if ( r_nocurves->integer ) {
		R_HideCurves( list, view->visible );
	}

	if ( tr.refdef.num_dlights > MAX_DLIGHTS ) {
		tr.refdef.num_dlights = MAX_DLIGHTS;
	}

#ifdef USE_LEGACY_DLIGHTS
	R_TransformDlights( tr.refdef.num_dlights, tr.refdef.dlights, &tr.viewParms.world );
#ifdef USE_PMLIGHT
	World_LightView( list, tr.world, view, tr.refdef.dlights, r_dlightMode->integer ? 0 : tr.refdef.num_dlights, tr.or.viewOrigin );
#else
	World_LightView( list, tr.world, view, tr.refdef.dlights, tr.refdef.num_dlights, tr.or.viewOrigin );
#endif
#endif

	if ( !R_AddWorldRuns( list, view ) && view->runs && tr.viewParms.portalView == PV_NONE ) {
		tr.viewParms.worldView = view;
	}

	if ( !( tr.refdef.rdflags & RDF_HYPERSPACE ) ) {
		R_AddAdvertisements( ( 1ULL << tr.refdef.num_dlights ) - 1 );
	}

#ifdef USE_PMLIGHT
#ifdef USE_LEGACY_DLIGHTS
	if ( !r_dlightMode->integer )
		return;
#endif

	R_TransformDlights( tr.viewParms.num_dlights, tr.viewParms.dlights, &tr.viewParms.world );
	for ( i = 0; i < tr.viewParms.num_dlights; i++ ) 
	{
		dlight_t *dl = &tr.viewParms.dlights[i];

		dl->head = dl->tail = NULL;
		if ( R_CullDlight( dl ) == CULL_OUT ) {
			tr.pc.c_light_cull_out++;
			continue;
		}
		tr.pc.c_light_cull_in++;
		tr.lightCount++;
		tr.light = dl;
		R_LightWorldSurfaces( list, view->visible, dl );
		R_LightAdvertisements( dl );
	}
#endif
}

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

#ifndef TR_WORLDLIST_H
#define TR_WORLDLIST_H

#include "tr_simd.h"

#ifdef _MSC_VER
#include <intrin.h>
#endif

#define WORLD_LANES 8
#define WORLD_SETS 16
#define WORLD_VIEWS 8
#define WORLD_FAR 1000000.0f

typedef struct {
    float bounds[2][3][WORLD_LANES];
} worldBoxes_t;

typedef struct {
    float normal[3][WORLD_LANES];
    float dist[WORLD_LANES];
} worldFaces_t;

typedef struct {
    shader_t* shader;
    int fogIndex;
    int first;
    int count;
    qboolean inVBO;
} worldRun_t;

typedef struct srfWorldRun_s {
    surfaceType_t surfaceType;
    int run;
    int first;
    int count;
    const struct worldView_s* view;
} srfWorldRun_t;

typedef struct {
    int cluster;
    int lastUsed;
    byte areamask[MAX_MAP_AREA_BYTES];
    uint32_t* surfaces;
    uint32_t* leafs;
} worldSet_t;

typedef struct worldView_s {
    uint32_t* visible;
    uint32_t* leafs;
    srfWorldRun_t* runs;
    qboolean hasLit;
    uint32_t* lit;
    int* runLights;
} worldView_t;

typedef struct {
    int leaf;
    int lights;
} worldLitLeaf_t;

typedef struct worldList_s {
    int numSlots;
    int numWords;
    msurface_t** surfaces;
    worldBoxes_t* boxes;
    worldFaces_t* faces;

    int numLoose;
    int* loose;

    int numRuns;
    worldRun_t* runs;
    int* slotRun;

    int numLeafs;
    int numLeafWords;
    const mnode_t* leafs;
    worldBoxes_t* leafBoxes;
    int* markSlots;
    int* slotLeafs;
    int* firstSlotLeaf;
    worldLitLeaf_t* litLeafs;

    int time;
    const worldSet_t* set;
    worldSet_t sets[WORLD_SETS];
    worldView_t views[SMP_FRAMES][WORLD_VIEWS + 1];
} worldList_t;

typedef struct {
    int side[3];
#ifdef USE_SIMD
    simd4f_t normal[3];
    simd4f_t dist;
#else
    float normal[3];
    float dist;
#endif
} worldPlane_t;

typedef struct {
#ifdef USE_SIMD
    simd4f_t mins[3];
    simd4f_t maxs[3];
#else
    float mins[3];
    float maxs[3];
#endif
} worldLight_t;

static ID_INLINE int World_FirstBit(uint32_t bits) {
#ifdef _MSC_VER
    unsigned long bit;

    _BitScanForward(&bit, bits);
    return (int)bit;
#else
    return __builtin_ctz(bits);
#endif
}

static ID_INLINE uint32_t World_Word(const uint32_t* words, int word, int first, int last) {
    uint32_t bits = words[word];

    if (word == first >> 5) {
        bits &= 0xffffffffu << (first & 31);
    }
    if (word == last >> 5) {
        bits &= 0xffffffffu >> (31 - (last & 31));
    }
    return bits;
}

static ID_INLINE void World_SetPlane(worldPlane_t* plane, const vec3_t normal, float dist) {
    int i;

    for (i = 0; i < 3; i++) {
        plane->side[i] = normal[i] >= 0.0f ? 1 : 0;
#ifdef USE_SIMD
        plane->normal[i] = S4_Set1(normal[i]);
#else
        plane->normal[i] = normal[i];
#endif
    }
#ifdef USE_SIMD
    plane->dist = S4_Set1(dist);
#else
    plane->dist = dist;
#endif
}

static ID_INLINE void World_SetLight(worldLight_t* light, const vec3_t from, const vec3_t to, float radius) {
    int i;

    for (i = 0; i < 3; i++) {
        const float mins = MIN(from[i], to[i]) - radius;
        const float maxs = MAX(from[i], to[i]) + radius;

#ifdef USE_SIMD
        light->mins[i] = S4_Set1(mins);
        light->maxs[i] = S4_Set1(maxs);
#else
        light->mins[i] = mins;
        light->maxs[i] = maxs;
#endif
    }
}

static ID_INLINE unsigned World_BoxesInside(const worldBoxes_t* boxes, const worldPlane_t* planes, int count) {
    unsigned outside = 0;
    int i, k;

#ifdef USE_SIMD
    for (k = 0; k < WORLD_LANES; k += 4) {
        simd4f_t out = S4_Set1(0.0f);

        for (i = 0; i < count; i++) {
            const worldPlane_t* p = &planes[i];
            const simd4f_t dist = S4_Dot3(S4_Load(&boxes->bounds[p->side[0]][0][k]),
                                          S4_Load(&boxes->bounds[p->side[1]][1][k]),
                                          S4_Load(&boxes->bounds[p->side[2]][2][k]),
                                          p->normal[0],
                                          p->normal[1],
                                          p->normal[2]);

            out = S4_OrFloat(out, S4_Sub(dist, p->dist));
        }
        outside |= S4_SignBits(out) << k;
    }
#else
    for (i = 0; i < count; i++) {
        const worldPlane_t* p = &planes[i];

        for (k = 0; k < WORLD_LANES; k++) {
            const float dist = boxes->bounds[p->side[0]][0][k] * p->normal[0] +
                               boxes->bounds[p->side[1]][1][k] * p->normal[1] +
                               boxes->bounds[p->side[2]][2][k] * p->normal[2];

            outside |= (dist < p->dist) << k;
        }
    }
#endif
    return ~outside & 255;
}

static ID_INLINE unsigned World_FacesToward(const worldFaces_t* faces, const vec3_t origin) {
    unsigned away = 0;
    int k;

#ifdef USE_SIMD
    const simd4f_t x = S4_Set1(origin[0]);
    const simd4f_t y = S4_Set1(origin[1]);
    const simd4f_t z = S4_Set1(origin[2]);

    for (k = 0; k < WORLD_LANES; k += 4) {
        const simd4f_t dist = S4_Dot3(
            S4_Load(&faces->normal[0][k]), S4_Load(&faces->normal[1][k]), S4_Load(&faces->normal[2][k]), x, y, z);

        away |= S4_SignBits(S4_Sub(dist, S4_Load(&faces->dist[k]))) << k;
    }
#else
    for (k = 0; k < WORLD_LANES; k++) {
        const float dist =
            faces->normal[0][k] * origin[0] + faces->normal[1][k] * origin[1] + faces->normal[2][k] * origin[2];

        away |= (dist < faces->dist[k]) << k;
    }
#endif
    return ~away & 255;
}

static ID_INLINE unsigned World_BoxesLit(const worldBoxes_t* boxes, const worldLight_t* light) {
    unsigned outside = 0;
    int i, k;

#ifdef USE_SIMD
    for (k = 0; k < WORLD_LANES; k += 4) {
        simd4f_t out = S4_Set1(0.0f);

        for (i = 0; i < 3; i++) {
            out = S4_OrFloat(out, S4_Sub(light->maxs[i], S4_Load(&boxes->bounds[0][i][k])));
            out = S4_OrFloat(out, S4_Sub(S4_Load(&boxes->bounds[1][i][k]), light->mins[i]));
        }
        outside |= S4_SignBits(out) << k;
    }
#else
    for (i = 0; i < 3; i++) {
        for (k = 0; k < WORLD_LANES; k++) {
            outside |= (light->maxs[i] < boxes->bounds[0][i][k] || boxes->bounds[1][i][k] < light->mins[i]) << k;
        }
    }
#endif
    return ~outside & 255;
}

static ID_INLINE uint32_t World_WordLit(const worldBoxes_t* boxes, int word, uint32_t bits, const worldLight_t* light) {
    uint32_t lit = 0;
    int i;

    for (i = 0; i < 32; i += WORLD_LANES) {
        if ((bits >> i) & 255) {
            lit |= World_BoxesLit(&boxes[(word * 32 + i) / WORLD_LANES], light) << i;
        }
    }
    return bits & lit;
}

static ID_INLINE void World_Cull(const worldList_t* list, uint32_t* visible, const worldPlane_t* planes, int numPlanes,
                                 const float* faceOrigin) {
    int w, i;

    for (w = 0; w < list->numWords; w++) {
        const uint32_t bits = list->set->surfaces[w];
        uint32_t seen = 0;

        for (i = 0; i < 32 && bits >> i; i += WORLD_LANES) {
            const int group = (w * 32 + i) / WORLD_LANES;
            unsigned lanes = (bits >> i) & 255;

            if (lanes && numPlanes) {
                lanes &= World_BoxesInside(&list->boxes[group], planes, numPlanes);
            }
            if (lanes && faceOrigin) {
                lanes &= World_FacesToward(&list->faces[group], faceOrigin);
            }
            seen |= (uint32_t)lanes << i;
        }
        visible[w] = seen;
    }
}

static ID_INLINE int World_CullLeafs(const worldList_t* list, uint32_t* visible, const worldPlane_t* planes, int numPlanes,
                                     vec3_t bounds[2]) {
    int w, i, k, count = 0;

    for (w = 0; w < list->numLeafWords; w++) {
        const uint32_t bits = list->set->leafs[w];
        uint32_t seen = 0;

        for (i = 0; i < 32 && bits >> i; i += WORLD_LANES) {
            const int group = (w * 32 + i) / WORLD_LANES;
            unsigned lanes = (bits >> i) & 255;

            if (lanes && numPlanes) {
                lanes &= World_BoxesInside(&list->leafBoxes[group], planes, numPlanes);
            }
            seen |= (uint32_t)lanes << i;
            for (; lanes; lanes &= lanes - 1) {
                const mnode_t* leaf = &list->leafs[group * WORLD_LANES + World_FirstBit(lanes)];

                for (k = 0; k < 3; k++) {
                    bounds[0][k] = MIN(bounds[0][k], leaf->mins[k]);
                    bounds[1][k] = MAX(bounds[1][k], leaf->maxs[k]);
                }
                count++;
            }
        }
        visible[w] = seen;
    }
    return count;
}

static ID_INLINE int World_LightLeafs(const worldView_t* view, const mnode_t* node, const dlight_t* dlights, int count,
                                      int lights, const mnode_t* leafs, worldLitLeaf_t* lit) {
    int i, leaf, found = 0;

    while (node->contents == CONTENTS_NODE) {
        int side[2] = {0, 0};

        for (i = 0; i < count; i++) {
            if (lights & (1U << i)) {
                const float dist = DotProduct(dlights[i].origin, node->plane->normal) - node->plane->dist;

                if (dist > -dlights[i].radius) {
                    side[0] |= 1U << i;
                }
                if (dist < dlights[i].radius) {
                    side[1] |= 1U << i;
                }
            }
        }
        if (side[0]) {
            found += World_LightLeafs(view, node->children[0], dlights, count, side[0], leafs, lit + found);
        }
        if (!side[1]) {
            return found;
        }
        lights = side[1];
        node = node->children[1];
    }

    leaf = (int)(node - leafs);
    if (view->leafs[leaf >> 5] & (1u << (leaf & 31))) {
        lit[found].leaf = leaf;
        lit[found].lights = lights;
        found++;
    }
    return found;
}

static ID_INLINE int World_FirstLeaf(const worldList_t* list, const worldView_t* view, int slot) {
    int i;

    for (i = list->firstSlotLeaf[slot]; i < list->firstSlotLeaf[slot + 1]; i++) {
        const int leaf = list->slotLeafs[i];

        if (view->leafs[leaf >> 5] & (1u << (leaf & 31))) {
            return leaf;
        }
    }
    return -1;
}

static ID_INLINE void World_CullLoose(const worldList_t* list, worldView_t* view) {
    int i;

    for (i = 0; i < list->numLoose; i++) {
        const int slot = list->loose[i];
        const uint32_t bit = 1u << (slot & 31);

        if ((view->visible[slot >> 5] & bit) && World_FirstLeaf(list, view, slot) < 0) {
            view->visible[slot >> 5] &= ~bit;
        }
    }
}

static ID_INLINE qboolean World_FaceToward(const worldList_t* list, int slot, const vec3_t origin) {
    const worldFaces_t* faces = &list->faces[slot / WORLD_LANES];
    const int lane = slot % WORLD_LANES;

    return *list->surfaces[slot]->data == SF_FACE &&
           faces->normal[0][lane] * origin[0] + faces->normal[1][lane] * origin[1] + faces->normal[2][lane] * origin[2] >=
               faces->dist[lane];
}

static ID_INLINE int World_SurfaceLights(const surfaceType_t* surface, const dlight_t* dlights, int count, int lights) {
    int i, k;

    if (*surface == SF_FACE) {
        const cplane_t* plane = &((const srfSurfaceFace_t*)surface)->plane;

        for (i = 0; i < count; i++) {
            const float dist = DotProduct(dlights[i].origin, plane->normal) - plane->dist;

            if (dist < -dlights[i].radius || dist > dlights[i].radius) {
                lights &= ~(1U << i);
            }
        }
        return lights;
    }
    if (*surface == SF_GRID) {
        const srfGridMesh_t* grid = (const srfGridMesh_t*)surface;

        for (i = 0; i < count; i++) {
            for (k = 0; k < 3; k++) {
                if (dlights[i].origin[k] - dlights[i].radius > grid->meshBounds[1][k] ||
                    dlights[i].origin[k] + dlights[i].radius < grid->meshBounds[0][k]) {
                    lights &= ~(1U << i);
                }
            }
        }
        return lights;
    }
    return *surface == SF_TRIANGLES ? lights : 0;
}

static ID_INLINE void World_LightView(const worldList_t* list, const world_t* world, worldView_t* view,
                                      const dlight_t* dlights, int count, const vec3_t origin) {
    int i, k, found;

    if (view->hasLit) {
        Com_Memset(view->lit, 0, list->numWords * sizeof(view->lit[0]));
        Com_Memset(view->runLights, 0, list->numRuns * sizeof(view->runLights[0]));
        view->hasLit = qfalse;
    }
    if (!count) {
        return;
    }

    found = World_LightLeafs(view, world->nodes, dlights, count, (int)((1ULL << count) - 1), list->leafs, list->litLeafs);
    for (i = 0; i < found; i++) {
        const mnode_t* leaf = &list->leafs[list->litLeafs[i].leaf];
        const int* slots = &list->markSlots[leaf->firstmarksurface - world->marksurfaces];

        for (k = 0; k < leaf->nummarksurfaces; k++) {
            const int slot = slots[k];
            const uint32_t seen = view->visible[slot >> 5] & (1u << (slot & 31));
            int lights;

            if (!slot || (!seen && !World_FaceToward(list, slot, origin)) ||
                World_FirstLeaf(list, view, slot) != list->litLeafs[i].leaf) {
                continue;
            }
            lights = World_SurfaceLights(list->surfaces[slot]->data, dlights, count, list->litLeafs[i].lights);
            if (lights) {
                view->lit[slot >> 5] |= seen;
                view->runLights[list->slotRun[slot]] |= lights;
                view->hasLit = qtrue;
            }
        }
    }
}

static ID_INLINE qboolean World_LeafInTree(const world_t* world, const mnode_t* leaf) {
    return leaf->parent || leaf == world->nodes ? qtrue : qfalse;
}

static ID_INLINE void World_FillSet(const worldList_t* list, worldSet_t* set, const world_t* world, const byte* vis) {
    int i, k;

    Com_Memset(set->surfaces, 0, list->numWords * sizeof(set->surfaces[0]));
    Com_Memset(set->leafs, 0, list->numLeafWords * sizeof(set->leafs[0]));

    for (i = 0; i < list->numLeafs; i++) {
        const mnode_t* leaf = &list->leafs[i];
        const int* slots;

        if (!World_LeafInTree(world, leaf)) {
            continue;
        }
        if (set->cluster >= 0) {
            if (leaf->cluster < 0 || leaf->cluster >= world->numClusters ||
                !(vis[leaf->cluster >> 3] & (1 << (leaf->cluster & 7)))) {
                continue;
            }
            if (leaf->area >= 0 && (set->areamask[leaf->area >> 3] & (1 << (leaf->area & 7)))) {
                continue;
            }
        }
        set->leafs[i >> 5] |= 1u << (i & 31);

        slots = &list->markSlots[leaf->firstmarksurface - world->marksurfaces];
        for (k = 0; k < leaf->nummarksurfaces; k++) {
            set->surfaces[slots[k] >> 5] |= 1u << (slots[k] & 31);
        }
    }
    set->surfaces[0] &= ~1u;
}

static ID_INLINE void World_UseSet(worldList_t* list, const world_t* world, int cluster, const byte* vis,
                                   const byte* areamask) {
    worldSet_t* oldest = &list->sets[0];
    int i;

    list->time++;
    for (i = 0; i < WORLD_SETS; i++) {
        worldSet_t* set = &list->sets[i];

        if (set->lastUsed && set->cluster == cluster && !memcmp(set->areamask, areamask, MAX_MAP_AREA_BYTES)) {
            set->lastUsed = list->time;
            list->set = set;
            return;
        }
        if (set->lastUsed < oldest->lastUsed) {
            oldest = set;
        }
    }

    oldest->cluster = cluster;
    oldest->lastUsed = list->time;
    Com_Memcpy(oldest->areamask, areamask, MAX_MAP_AREA_BYTES);
    World_FillSet(list, oldest, world, vis);
    list->set = oldest;
}

static ID_INLINE int* World_SurfaceItem(const msurface_t* surf) {
#ifdef USE_VBO
    switch (*surf->data) {
    case SF_FACE:
        return &((srfSurfaceFace_t*)surf->data)->vboItemIndex;
    case SF_TRIANGLES:
        return &((srfTriangles_t*)surf->data)->vboItemIndex;
#ifdef USE_VBO_GRID
    case SF_GRID:
        return &((srfGridMesh_t*)surf->data)->vboItemIndex;
#endif
    default:
        break;
    }
#endif
    return NULL;
}

static ID_INLINE void World_SurfaceBounds(const msurface_t* surf, vec3_t mins, vec3_t maxs) {
    int i;

    if (*surf->data == SF_FACE) {
        const srfSurfaceFace_t* face = (const srfSurfaceFace_t*)surf->data;

        ClearBounds(mins, maxs);
        for (i = 0; i < face->numPoints; i++) {
            AddPointToBounds(face->points[i], mins, maxs);
        }
    } else if (*surf->data == SF_GRID) {
        const srfGridMesh_t* grid = (const srfGridMesh_t*)surf->data;

        VectorCopy(grid->meshBounds[0], mins);
        VectorCopy(grid->meshBounds[1], maxs);
    } else if (*surf->data == SF_TRIANGLES) {
        const srfTriangles_t* tris = (const srfTriangles_t*)surf->data;

        VectorCopy(tris->bounds[0], mins);
        VectorCopy(tris->bounds[1], maxs);
    } else {
        VectorSet(mins, -WORLD_FAR, -WORLD_FAR, -WORLD_FAR);
        VectorSet(maxs, WORLD_FAR, WORLD_FAR, WORLD_FAR);
    }
}

static ID_INLINE qboolean World_IsLoose(const msurface_t* surf) {
    return *surf->data == SF_FACE && (surf->shader->isSky || surf->shader->numDeforms) ? qtrue : qfalse;
}

static ID_INLINE void World_SetBox(worldBoxes_t* boxes, int slot, const vec3_t mins, const vec3_t maxs) {
    worldBoxes_t* group = &boxes[slot / WORLD_LANES];
    const int lane = slot % WORLD_LANES;
    int i;

    for (i = 0; i < 3; i++) {
        group->bounds[0][i][lane] = mins[i];
        group->bounds[1][i][lane] = maxs[i];
    }
}

static ID_INLINE void World_SetFace(worldFaces_t* faces, int slot, const msurface_t* surf) {
    worldFaces_t* group = &faces[slot / WORLD_LANES];
    const int lane = slot % WORLD_LANES;
    int i;

    group->dist[lane] = -1.0f;
    if (*surf->data == SF_FACE && surf->shader->cullType != CT_TWO_SIDED) {
        const cplane_t* plane = &((const srfSurfaceFace_t*)surf->data)->plane;
        const float sign = surf->shader->cullType == CT_FRONT_SIDED ? 1.0f : -1.0f;

        for (i = 0; i < 3; i++) {
            group->normal[i][lane] = plane->normal[i] * sign;
        }
        group->dist[lane] = plane->dist * sign - 8.0f;
    }
}

typedef struct {
    uint64_t key;
    int surface;
} worldOrder_t;

#define WORLD_ORDER_BITS 24
#define WORLD_KEY_VBO ((uint64_t)1 << WORLD_ORDER_BITS)
#define WORLD_KEY_FOG_SHIFT (WORLD_ORDER_BITS + 1)
#define WORLD_KEY_SHADER_SHIFT (WORLD_KEY_FOG_SHIFT + 9)
#define WORLD_KEY_MODEL ((uint64_t)1 << 60)

static ID_INLINE int QDECL World_CompareOrder(const void* a, const void* b) {
    const uint64_t left = ((const worldOrder_t*)a)->key;
    const uint64_t right = ((const worldOrder_t*)b)->key;

    return left < right ? -1 : left > right ? 1 : 0;
}

static ID_INLINE int World_Order(const world_t* world, int* firstMark, worldOrder_t* order) {
    int i, k, count = 0;

    for (i = 0; i < world->numsurfaces; i++) {
        firstMark[i] = -1;
    }
    for (i = world->numnodes - 1; i >= world->numDecisionNodes; i--) {
        const mnode_t* leaf = &world->nodes[i];

        if (!World_LeafInTree(world, leaf)) {
            continue;
        }
        for (k = 0; k < leaf->nummarksurfaces; k++) {
            const int mark = (int)(leaf->firstmarksurface - world->marksurfaces) + k;
            int* first = &firstMark[world->marksurfaces[mark] - world->surfaces];

            if (*first < 0 || *first > mark) {
                *first = mark;
            }
        }
    }
    for (i = 0; i < world->numAdSurfaces; i++) {
        firstMark[world->adSurfaces[i].bmodel->firstSurface - world->surfaces] = -1;
    }

    for (i = 0; i < world->numsurfaces; i++) {
        const msurface_t* surf = &world->surfaces[i];
        const int* item = World_SurfaceItem(surf);
        const qboolean inVBO = item && *item;
        uint64_t key;

        if (*surf->data == SF_SKIP || *surf->data == SF_BAD) {
            firstMark[i] = -1;
        }
        if (firstMark[i] < 0 && !inVBO) {
            continue;
        }

        key = (uint64_t)surf->shader->sortedIndex << WORLD_KEY_SHADER_SHIFT | (uint64_t)(surf->fogIndex & 511) << WORLD_KEY_FOG_SHIFT;
        if (inVBO) {
            key |= WORLD_KEY_VBO;
        }
        if (firstMark[i] < 0) {
            key |= WORLD_KEY_MODEL | i;
        } else {
            key |= firstMark[i];
        }
        order[count].key = key;
        order[count].surface = i;
        count++;
    }

    qsort(order, count, sizeof(order[0]), World_CompareOrder);
    return count;
}

static ID_INLINE void World_BuildRuns(worldList_t* list, const worldOrder_t* order, int count) {
    worldRun_t* run = NULL;
    uint64_t kind = 0;
    int i, pass;

    for (pass = 0; pass < 2; pass++) {
        list->numRuns = 0;
        for (i = 0; i < count && !(order[i].key & WORLD_KEY_MODEL); i++) {
            if (!list->numRuns || order[i].key >> WORLD_ORDER_BITS != kind) {
                kind = order[i].key >> WORLD_ORDER_BITS;
                if (pass) {
                    run = &list->runs[list->numRuns];
                    run->shader = list->surfaces[i + 1]->shader;
                    run->fogIndex = list->surfaces[i + 1]->fogIndex;
                    run->first = i + 1;
                    run->inVBO = (order[i].key & WORLD_KEY_VBO) != 0;
                }
                list->numRuns++;
            }
            if (pass) {
                run->count++;
                list->slotRun[i + 1] = list->numRuns - 1;
            }
        }
        if (!pass) {
            list->runs = ri.Hunk_Alloc((list->numRuns + 1) * sizeof(list->runs[0]), h_low);
            list->slotRun = ri.Hunk_Alloc(list->numSlots * sizeof(list->slotRun[0]), h_low);
        }
    }
}

static ID_INLINE void World_BuildViews(worldList_t* list, surfaceType_t type) {
    int f, v, i;

    for (f = 0; f < SMP_FRAMES; f++) {
        for (v = 0; v <= WORLD_VIEWS; v++) {
            worldView_t* view = &list->views[f][v];

            view->visible = ri.Hunk_Alloc(list->numWords * sizeof(view->visible[0]), h_low);
            view->leafs = ri.Hunk_Alloc((list->numLeafWords + 1) * sizeof(view->leafs[0]), h_low);
            view->lit = ri.Hunk_Alloc(list->numWords * sizeof(view->lit[0]), h_low);
            view->runLights = ri.Hunk_Alloc((list->numRuns + 1) * sizeof(view->runLights[0]), h_low);
            if (v == WORLD_VIEWS) {
                continue;
            }
            view->runs = ri.Hunk_Alloc((list->numRuns + 1) * sizeof(view->runs[0]), h_low);
            for (i = 0; i < list->numRuns; i++) {
                view->runs[i].surfaceType = type;
                view->runs[i].run = i;
                view->runs[i].first = list->runs[i].first;
                view->runs[i].count = list->runs[i].count;
                view->runs[i].view = view;
            }
        }
    }
}

static ID_INLINE void World_BuildLeafs(worldList_t* list, const world_t* world, const int* slotOf) {
    vec3_t mins, maxs;
    int i;

    list->leafs = world->nodes + world->numDecisionNodes;
    list->numLeafs = world->numnodes - world->numDecisionNodes;
    list->numLeafWords = PAD(list->numLeafs, 32) / 32;
    list->leafBoxes = ri.Hunk_Alloc((list->numLeafWords * 32 / WORLD_LANES + 1) * sizeof(worldBoxes_t), h_low);
    for (i = 0; i < list->numLeafs; i++) {
        VectorCopy(list->leafs[i].mins, mins);
        VectorCopy(list->leafs[i].maxs, maxs);
        World_SetBox(list->leafBoxes, i, mins, maxs);
    }

    list->litLeafs = ri.Hunk_Alloc((list->numLeafs + 1) * sizeof(list->litLeafs[0]), h_low);

    list->markSlots = ri.Hunk_Alloc((world->nummarksurfaces + 1) * sizeof(int), h_low);
    for (i = 0; i < world->nummarksurfaces; i++) {
        list->markSlots[i] = slotOf[world->marksurfaces[i] - world->surfaces];
    }
}

static ID_INLINE void World_BuildSlotLeafs(worldList_t* list, const world_t* world) {
    int* next;
    int i, k, total = 0;

    list->firstSlotLeaf = ri.Hunk_Alloc((list->numSlots + 2) * sizeof(int), h_low);
    next = list->firstSlotLeaf + 1;
    for (i = 0; i < list->numLeafs; i++) {
        const int* slots = &list->markSlots[list->leafs[i].firstmarksurface - world->marksurfaces];

        for (k = 0; k < list->leafs[i].nummarksurfaces; k++) {
            next[slots[k]]++;
            total++;
        }
    }
    for (i = 0, k = 0; i < list->numSlots; i++) {
        const int count = next[i];

        next[i] = k;
        k += count;
    }

    list->slotLeafs = ri.Hunk_Alloc((total + 1) * sizeof(int), h_low);
    for (i = 0; i < list->numLeafs; i++) {
        const int* slots = &list->markSlots[list->leafs[i].firstmarksurface - world->marksurfaces];

        for (k = 0; k < list->leafs[i].nummarksurfaces; k++) {
            list->slotLeafs[next[slots[k]]++] = i;
        }
    }
}

static ID_INLINE worldList_t* World_BuildList(const world_t* world, surfaceType_t type) {
    worldList_t* list = ri.Hunk_Alloc(sizeof(*list), h_low);
    int* firstMark = ri.Hunk_AllocateTempMemory((world->numsurfaces + 1) * sizeof(int));
    worldOrder_t* order = ri.Hunk_AllocateTempMemory((world->numsurfaces + 1) * sizeof(*order));
    const int count = World_Order(world, firstMark, order);
    vec3_t mins, maxs;
    int i;

    list->numSlots = count + 1;
    list->numWords = PAD(list->numSlots, 32) / 32;
    list->surfaces = ri.Hunk_Alloc(list->numSlots * sizeof(list->surfaces[0]), h_low);
    list->boxes = ri.Hunk_Alloc(list->numWords * 32 / WORLD_LANES * sizeof(worldBoxes_t), h_low);
    list->faces = ri.Hunk_Alloc(list->numWords * 32 / WORLD_LANES * sizeof(worldFaces_t), h_low);
    for (i = 0; i < count; i++) {
        list->numLoose += World_IsLoose(&world->surfaces[order[i].surface]);
    }
    list->loose = ri.Hunk_Alloc((list->numLoose + 1) * sizeof(int), h_low);
    list->numLoose = 0;

    for (i = 0; i < world->numsurfaces; i++) {
        firstMark[i] = 0;
    }
    for (i = 0; i < count; i++) {
        msurface_t* surf = &world->surfaces[order[i].surface];
        int* item = World_SurfaceItem(surf);

        list->surfaces[i + 1] = surf;
        World_SurfaceBounds(surf, mins, maxs);
        if (World_IsLoose(surf)) {
            VectorSet(mins, -WORLD_FAR, -WORLD_FAR, -WORLD_FAR);
            VectorSet(maxs, WORLD_FAR, WORLD_FAR, WORLD_FAR);
            list->loose[list->numLoose++] = i + 1;
        }
        World_SetBox(list->boxes, i + 1, mins, maxs);
        World_SetFace(list->faces, i + 1, surf);
        if (item) {
            *item = (order[i].key & WORLD_KEY_VBO) ? i + 1 : 0;
        }
        if (!(order[i].key & WORLD_KEY_MODEL)) {
            firstMark[order[i].surface] = i + 1;
        }
    }

    World_BuildRuns(list, order, count);
    World_BuildLeafs(list, world, firstMark);
    World_BuildSlotLeafs(list, world);
    World_BuildViews(list, type);

    ri.Hunk_FreeTempMemory(order);
    ri.Hunk_FreeTempMemory(firstMark);

    for (i = 0; i < WORLD_SETS; i++) {
        list->sets[i].surfaces = ri.Hunk_Alloc(list->numWords * sizeof(uint32_t), h_low);
        list->sets[i].leafs = ri.Hunk_Alloc((list->numLeafWords + 1) * sizeof(uint32_t), h_low);
    }
    return list;
}

static ID_INLINE void World_SurfaceSize(const msurface_t* surf, int* numVertexes, int* numIndexes) {
    const srfSurfaceFace_t* face = (const srfSurfaceFace_t*)surf->data;
    const srfTriangles_t* tris = (const srfTriangles_t*)surf->data;
#ifdef USE_VBO_GRID
    srfGridMesh_t* grid = (srfGridMesh_t*)surf->data;

    if (grid->surfaceType == SF_GRID) {
        RB_SurfaceGridEstimate(grid, &grid->vboExpectVertices, &grid->vboExpectIndices);
        *numVertexes = grid->vboExpectVertices;
        *numIndexes = grid->vboExpectIndices;
        return;
    }
#endif
    if (face->surfaceType == SF_FACE) {
        *numVertexes = face->numPoints;
        *numIndexes = face->numIndices;
    } else {
        *numVertexes = tris->numVerts;
        *numIndexes = tris->numIndexes;
    }
}

#endif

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

#ifndef VK_OCCLUDERS_H
#define VK_OCCLUDERS_H

#include "../renderercommon/tr_worldlist.h"

typedef struct {
    uint32_t* slots;
    int* firstIndex;
    VkMultiDrawIndexedInfoEXT* ranges;
    int numVertexes;
    int numIndexes;
    uint32_t vertexOffset;
} occluders_t;

static ID_INLINE qboolean World_IsOccluder(const msurface_t* surf) {
    const uint32_t bits = GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS | GLS_ATEST_BITS | GLS_DEPTHTEST_DISABLE |
                          GLS_DEPTHFUNC_EQUAL | GLS_DEPTHMASK_TRUE;
    const shader_t* shader = surf->shader;
    const int* item = World_SurfaceItem(surf);

    if (!item || (*surf->data == SF_GRID && !*item) || shader->numDeforms || shader->polygonOffset) {
        return qfalse;
    }
    if (shader->cullType != CT_FRONT_SIDED || shader->sort <= SS_ENVIRONMENT || !shader->stages[0]) {
        return qfalse;
    }
    return (shader->stages[0]->stateBits & bits) == GLS_DEPTHMASK_TRUE ? qtrue : qfalse;
}

static ID_INLINE int World_FindOccluders(const worldList_t* list, occluders_t* occluders) {
    const int numSlots = list->numWords * 32;
    int numVertexes, numIndexes;
    int i;

    Com_Memset(occluders, 0, sizeof(*occluders));
    occluders->slots = ri.Hunk_Alloc(list->numWords * sizeof(occluders->slots[0]), h_low);

    for (i = 1; i < list->numSlots; i++) {
        if (World_IsOccluder(list->surfaces[i])) {
            World_SurfaceSize(list->surfaces[i], &numVertexes, &numIndexes);
            if (numVertexes > SHADER_MAX_VERTEXES || numIndexes > SHADER_MAX_INDEXES) {
                continue;
            }
            occluders->slots[i >> 5] |= 1u << (i & 31);
            occluders->numVertexes += numVertexes;
            occluders->numIndexes += numIndexes;
        }
    }
    if (occluders->numIndexes) {
        occluders->firstIndex = ri.Hunk_Alloc((numSlots + 1) * sizeof(occluders->firstIndex[0]), h_low);
        occluders->ranges = ri.Hunk_Alloc((numSlots / 2 + 1) * sizeof(occluders->ranges[0]), h_low);
    }
    return occluders->numVertexes * sizeof(vec3_t) + occluders->numIndexes * sizeof(uint32_t);
}

static ID_INLINE void World_WriteOccluders(const worldList_t* list, occluders_t* occluders, byte* buffer, uint32_t offset) {
    vec3_t* vertexes = (vec3_t*)(buffer + offset);
    uint32_t* indexes = (uint32_t*)(vertexes + occluders->numVertexes);
    const int base = (int)((offset + occluders->numVertexes * sizeof(vec3_t)) / sizeof(indexes[0]));
    int numVertexes = 0, numIndexes = 0;
    int i, n;

    occluders->vertexOffset = offset;

    for (i = 0; i < list->numWords * 32; i++) {
        occluders->firstIndex[i] = base + numIndexes;
        if (!(occluders->slots[i >> 5] & (1u << (i & 31)))) {
            continue;
        }
        RB_BeginSurface(list->surfaces[i]->shader, 0);
        tess.allowVBO = qfalse;
        rb_surfaceTable[*list->surfaces[i]->data](list->surfaces[i]->data);
        for (n = 0; n < tess.numVertexes; n++) {
            VectorCopy(tess.xyz[n], vertexes[numVertexes + n]);
        }
        for (n = 0; n < tess.numIndexes; n++) {
            indexes[numIndexes + n] = numVertexes + tess.indexes[n];
        }
        numVertexes += tess.numVertexes;
        numIndexes += tess.numIndexes;
        tess.numIndexes = 0;
        tess.numVertexes = 0;
    }
    occluders->firstIndex[i] = base + numIndexes;

    if (numVertexes != occluders->numVertexes || numIndexes != occluders->numIndexes) {
        ri.Error(ERR_DROP, "Unexpected occluder vertexes/indexes count");
    }
}

static ID_INLINE int World_OccluderRanges(const occluders_t* occluders, const uint32_t* visible, int numWords) {
    const int* firstIndex = occluders->firstIndex;
    uint32_t carry = 0;
    int numRanges = 0;
    int start = -1;
    int w;

    for (w = 0; w <= numWords; w++) {
        const uint32_t bits = w < numWords ? visible[w] | ~occluders->slots[w] : 0;
        uint32_t edges = bits ^ (bits << 1 | carry);

        carry = bits >> 31;
        for (; edges; edges &= edges - 1) {
            const int index = firstIndex[MIN(w * 32 + World_FirstBit(edges), numWords * 32)];

            if (start < 0) {
                start = index;
                continue;
            }
            if (index > start) {
                occluders->ranges[numRanges].firstIndex = start;
                occluders->ranges[numRanges++].indexCount = index - start;
            }
            start = -1;
        }
    }
    return numRanges;
}

#endif

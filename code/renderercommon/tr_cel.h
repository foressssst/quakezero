#ifndef TR_CEL_H
#define TR_CEL_H

// Used by the GL1 and Vulkan backends after the surface sort is decoded.

static int RB_CelTag( int entityNum, int mask ) {
	int group = 1;
	if ( mask == 7 )
		return CEL_STENCIL_BIT;
	if ( entityNum != REFENTITYNUM_WORLD ) {
		const refEntity_t *ent = &backEnd.refdef.entities[entityNum].e;
		if ( ent->renderfx & RF_PLAYER_MODEL )
			group = 4;
		else if ( ent->reType != RT_MODEL || R_GetModelByHandle( ent->hModel )->type != MOD_BRUSH )
			group = 2;
	}
	return (mask & group) ? CEL_STENCIL_BIT : 0;
}

#endif

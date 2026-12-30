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

#ifndef TR_LATETURN_H
#define TR_LATETURN_H

#define LATE_TURN_PITCH_MAX 87.8f

static qboolean R_LateTurnAxis( const lateTurn_t *mark, const vec3_t in[3], vec3_t out[3] ) {
	const float tilt = RAD2DEG( -asin( Com_Clamp( -1.0f, 1.0f, in[0][2] ) ) );
	const float heading = atan2( in[0][1], in[0][0] );
	const vec3_t up = { 0.0f, 0.0f, 1.0f };
	const vec3_t left = { -sin( heading ), cos( heading ), 0.0f };
	float yaw, pitch;
	vec3_t lean;
	int i;

	ri.LateTurnRead( mark, &yaw, &pitch );
	yaw = Com_Clamp( -mark->guard, mark->guard, yaw );
	pitch = Com_Clamp( -mark->guard, mark->guard, pitch );
	if ( pitch > 0.0f ) {
		pitch = MAX( 0.0f, MIN( pitch, LATE_TURN_PITCH_MAX - tilt ) );
	} else {
		pitch = MIN( 0.0f, MAX( pitch, -LATE_TURN_PITCH_MAX - tilt ) );
	}
	if ( yaw == 0.0f && pitch == 0.0f ) {
		return qfalse;
	}

	for ( i = 0; i < 3; i++ ) {
		RotatePointAroundVector( lean, left, in[i], pitch );
		RotatePointAroundVector( out[i], up, lean, yaw );
	}
	return qtrue;
}

#endif

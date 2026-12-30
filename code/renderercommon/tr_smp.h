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

#ifndef TR_SMP_H
#define TR_SMP_H

#define SMP_SLACK_US 60
#define SMP_EARLIER 0.05f
#define SMP_LATER 0.01f
#define SMP_AVERAGE 0.03125f

static Q_ATOMIC int64_t smpWakeTime;
static Q_ATOMIC int64_t smpDoneTime;
static Q_ATOMIC qboolean smpTurns;
static int64_t smpFrontTime;
static float smpDelay;
static float smpBusyAvg;
static float smpBlockedAvg;

static void R_SmpFrameDone( int64_t start, int64_t end, int blocked ) {
	smpBlockedAvg += ( blocked - smpBlockedAvg ) * SMP_AVERAGE;
	smpBusyAvg += ( (int)( end - start ) - blocked - smpBusyAvg ) * SMP_AVERAGE;

	if ( smpBlockedAvg > smpBusyAvg * 1.2f ) {
		smpTurns = qtrue;
	} else if ( smpBlockedAvg < smpBusyAvg * 0.8f ) {
		smpTurns = qfalse;
	}
	smpDoneTime = end;
}

void R_SmpInputWait( void ) {
	const int64_t wake = smpWakeTime;
	const int64_t end = wake + (int64_t)smpDelay;
	int64_t now;

	if ( smpDoneTime >= wake ) {
		return;
	}
	if ( smpTurns ) {
		R_WaitRenderThread();
		return;
	}
	now = ri.Microseconds();
	if ( end - now > 1500 && ri.SleepMicroseconds ) {
		ri.SleepMicroseconds( end - now - 1000 );
	}
	while ( smpDoneTime < wake && ri.Microseconds() < end ) {
	}
}

static void R_SmpAdjustDelay( int64_t front ) {
	const float period = (float)MIN( front - smpFrontTime, 50000 );

	smpFrontTime = front;
	if ( smpDoneTime - front > SMP_SLACK_US ) {
		smpDelay += period * SMP_LATER;
	} else {
		smpDelay -= period * SMP_EARLIER;
	}
	smpDelay = Com_Clamp( 0.0f, period, smpDelay );
}

#endif

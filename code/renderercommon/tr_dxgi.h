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

#ifndef TR_DXGI_H
#define TR_DXGI_H

#ifdef _WIN32

#define DXGI_TEXTURES 3
#define DXGI_LUID_SIZE 8

typedef enum {
	DXGI_PIXELS_BGRA8,
	DXGI_PIXELS_RGBA8,
	DXGI_PIXELS_RGB10A2
} dxgiPixels_t;

typedef struct {
	void *window;
	const byte *luid;
	dxgiPixels_t pixels;
	int width;
	int height;
	int interval;
	int queuedFrames;
	qboolean threaded;
	qboolean direct;
} dxgiSetup_t;

qboolean DXGI_ScreenOnOtherGPU( void *window, const byte *luid );
qboolean DXGI_Open( const dxgiSetup_t *setup );
qboolean DXGI_Attach( const dxgiSetup_t *setup );
const char *DXGI_Error( void );
void DXGI_SetError( const char *error );
void *DXGI_TextureHandle( int index );
void *DXGI_DrawnHandle( void );
void *DXGI_CopiedHandle( void );
qboolean DXGI_Present( int texture, uint64_t value );
qboolean DXGI_Busy( void );
void DXGI_Drain( void );
void DXGI_ReleaseBuffers( void );
void DXGI_Close( void );

void *GLimp_WindowHandle( void );
void GLimp_WindowFlipped( void );
qboolean GLimp_FlipAllowed( void );
qboolean GLimp_FlipFailed( void );

extern cvar_t *r_dxgiPresent;

#endif

#endif

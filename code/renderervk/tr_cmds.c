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
#include "../renderercommon/tr_smp.h"

#include <setjmp.h>

static void R_PerformanceCounters( void ) {
	if ( !r_speeds->integer ) {
		Com_Memset( &tr.pc, 0, sizeof( tr.pc ) );
		Com_Memset( &backEnd.pc, 0, sizeof( backEnd.pc ) );
		return;
	}

	if (r_speeds->integer == 1) {
		ri.Printf (PRINT_ALL, "%i/%i shaders/surfs %i leafs %i verts %i/%i tris %.2f mtex\n",
			backEnd.pc.c_shaders, backEnd.pc.c_surfaces, tr.pc.c_leafs, backEnd.pc.c_vertexes, 
			backEnd.pc.c_indexes/3, backEnd.pc.c_totalIndexes/3, R_SumOfUsedImages()/1000000.0); 
	} else if (r_speeds->integer == 2) {
		ri.Printf (PRINT_ALL, "(patch) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
			tr.pc.c_sphere_cull_patch_in, tr.pc.c_sphere_cull_patch_clip, tr.pc.c_sphere_cull_patch_out, 
			tr.pc.c_box_cull_patch_in, tr.pc.c_box_cull_patch_clip, tr.pc.c_box_cull_patch_out );
		ri.Printf (PRINT_ALL, "(md3) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
			tr.pc.c_sphere_cull_md3_in, tr.pc.c_sphere_cull_md3_clip, tr.pc.c_sphere_cull_md3_out, 
			tr.pc.c_box_cull_md3_in, tr.pc.c_box_cull_md3_clip, tr.pc.c_box_cull_md3_out );
	} else if (r_speeds->integer == 3) {
		ri.Printf (PRINT_ALL, "viewcluster: %i\n", tr.viewCluster );
	} else if (r_speeds->integer == 4) {
		if ( backEnd.pc.c_dlightVertexes ) {
			ri.Printf (PRINT_ALL, "dlight srf:%i  culled:%i  verts:%i  tris:%i\n", 
				tr.pc.c_dlightSurfaces, tr.pc.c_dlightSurfacesCulled,
				backEnd.pc.c_dlightVertexes, backEnd.pc.c_dlightIndexes / 3 );
		}
	} 
	else if (r_speeds->integer == 5 )
	{
		ri.Printf( PRINT_ALL, "zFar: %.0f\n", tr.viewParms.zFar );
	}
	else if (r_speeds->integer == 6 )
	{
		ri.Printf( PRINT_ALL, "flare adds:%i tests:%i renders:%i\n", 
			backEnd.pc.c_flareAdds, backEnd.pc.c_flareTests, backEnd.pc.c_flareRenders );
	}

	Com_Memset( &tr.pc, 0, sizeof( tr.pc ) );
	Com_Memset( &backEnd.pc, 0, sizeof( backEnd.pc ) );
}

static void (QDECL *smpPrintf)( int printLevel, const char *fmt, ... );
static void (QDECL *smpError)( int errorLevel, const char *fmt, ... ) __attribute__ ((noreturn, format (printf, 2, 3)));
static jmp_buf smpAbort;
static void (*smpCvarSet)( const char *name, const char *value );
static void (*smpExecuteText)( int exec_when, const char *text );
static void *(*smpMalloc)( int bytes );
static void (*smpFree)( void *buf );

#define SMP_CVAR -1
#define SMP_COMMAND -2

static char smpQueue[16384];
static int smpQueueLen;
static int smpErrorLevel;
static char smpErrorText[MAXPRINTMSG];
static int smpBackEndMsec;

static void R_SmpQueue( int kind, const char *text, const char *value ) {
	const int textLen = (int)strlen( text ) + 1;
	const int valueLen = (int)strlen( value ) + 1;
	char *to = smpQueue + smpQueueLen;

	if ( smpQueueLen + (int)sizeof( int ) + textLen + valueLen > (int)sizeof( smpQueue ) ) {
		return;
	}
	Com_Memcpy( to, &kind, sizeof( int ) );
	Com_Memcpy( to + sizeof( int ), text, textLen );
	Com_Memcpy( to + sizeof( int ) + textLen, value, valueLen );
	smpQueueLen += (int)sizeof( int ) + textLen + valueLen;
}

static void R_SmpCvarSet( const char *name, const char *value ) {
	if ( GLimp_IsRenderThread() ) {
		R_SmpQueue( SMP_CVAR, name, value );
	} else {
		smpCvarSet( name, value );
	}
}

static void R_SmpExecuteText( int exec_when, const char *text ) {
	if ( GLimp_IsRenderThread() ) {
		R_SmpQueue( SMP_COMMAND, text, "" );
	} else {
		smpExecuteText( exec_when, text );
	}
}

static void *R_SmpMalloc( int bytes ) {
	return GLimp_IsRenderThread() ? malloc( bytes ) : smpMalloc( bytes );
}

static void R_SmpFree( void *buf ) {
	if ( GLimp_IsRenderThread() ) {
		free( buf );
	} else {
		smpFree( buf );
	}
}

static void QDECL R_SmpPrintf( int printLevel, const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list argptr;

	va_start( argptr, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );

	if ( !GLimp_IsRenderThread() ) {
		smpPrintf( printLevel, "%s", text );
		return;
	}

	R_SmpQueue( printLevel, text, "" );
}

static void QDECL R_SmpError( int errorLevel, const char *fmt, ... ) __attribute__ ((noreturn, format (printf, 2, 3)));
static void QDECL R_SmpError( int errorLevel, const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list argptr;

	va_start( argptr, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );

	if ( !GLimp_IsRenderThread() ) {
		smpError( errorLevel, "%s", text );
	}

	if ( smpErrorLevel < 0 ) {
		smpErrorLevel = errorLevel;
		Q_strncpyz( smpErrorText, text, sizeof( smpErrorText ) );
	}
	longjmp( smpAbort, 1 );
}

static void R_SmpFlush( void ) {
	int pos = 0;

	while ( pos < smpQueueLen ) {
		const char *text = smpQueue + pos + sizeof( int );
		const char *value = text + strlen( text ) + 1;
		int kind;

		Com_Memcpy( &kind, smpQueue + pos, sizeof( int ) );
		if ( kind == SMP_CVAR ) {
			smpCvarSet( text, value );
		} else if ( kind == SMP_COMMAND ) {
			smpExecuteText( EXEC_APPEND, text );
		} else {
			smpPrintf( kind, "%s", text );
		}
		pos = (int)( value - smpQueue ) + (int)strlen( value ) + 1;
	}
	smpQueueLen = 0;
}

static void R_SmpRaise( void ) {
	int level;

	if ( smpErrorLevel < 0 ) {
		return;
	}
	level = smpErrorLevel;
	smpErrorLevel = -1;
	smpError( level, "%s", smpErrorText );
}

static volatile int rbWorkUs;
static refFrameStats_t frameStats;

static void R_LatchFrameStats( int frontWaitUs ) {
	frameStats.gpuUs = vk.timer.gpuUs;
	frameStats.latencyUs = vk.timer.latencyUs;
	frameStats.turnUs = vk.timer.turnUs;
	frameStats.gpuWaitUs = vk.timer.waitUs;
	frameStats.acquireUs = vk.timer.acquireUs;
	frameStats.submitUs = vk.timer.submitUs;
	frameStats.presentUs = vk.timer.presentUs;
	frameStats.backUs = rbWorkUs;
	frameStats.frontWaitUs = frontWaitUs;
	frameStats.draws = vk.timer.draws;
	frameStats.triangles = vk.timer.indexes / 3;
}

void RE_FrameStats( refFrameStats_t *stats ) {
	if ( !stats ) {
		tr.frameStatsWanted = qfalse;
		return;
	}
	tr.frameStatsWanted = qtrue;
	*stats = frameStats;
}

static void RB_RenderThread( void ) {
	const backEndData_t *data;
	int64_t start, end;

	if ( setjmp( smpAbort ) ) {
		vk_release_swapchain();
	}

	while ( ( data = GLimp_RendererSleep() ) != NULL ) {
		start = ri.Microseconds();
		RB_ExecuteRenderCommands( data );
		end = ri.Microseconds();
		rbWorkUs = (int)( end - start );
		R_SmpFrameDone( start, end, vk.timer.waitUs + vk.timer.acquireUs + vk.timer.submitUs + vk.timer.presentUs );
	}
}

void R_InitCommandBuffers( void ) {
	glConfig.smpActive = qfalse;

	if ( !r_smp->integer || !backEndDatas[1] ) {
		return;
	}

	ri.Printf( PRINT_ALL, "Trying SMP acceleration...\n" );

	smpQueueLen = 0;
	smpErrorLevel = -1;

	if ( !GLimp_SpawnRenderThread( RB_RenderThread ) ) {
		ri.Printf( PRINT_ALL, "...failed.\n" );
		return;
	}

	ri.Printf( PRINT_ALL, "...succeeded.\n" );

	smpPrintf = ri.Printf;
	smpError = ri.Error;
	smpCvarSet = ri.Cvar_Set;
	smpExecuteText = ri.Cmd_ExecuteText;
	smpMalloc = ri.Malloc;
	smpFree = ri.Free;
	ri.Printf = R_SmpPrintf;
	ri.Error = R_SmpError;
	ri.Cvar_Set = R_SmpCvarSet;
	ri.Cmd_ExecuteText = R_SmpExecuteText;
	ri.Malloc = R_SmpMalloc;
	ri.Free = R_SmpFree;

	glConfig.smpActive = qtrue;
}

void R_ShutdownCommandBuffers( void ) {
	if ( !glConfig.smpActive ) {
		return;
	}

	GLimp_ShutdownRenderThread();

	glConfig.smpActive = qfalse;

	R_SmpFlush();
	if ( smpErrorLevel >= 0 ) {
		smpPrintf( PRINT_WARNING, "%s\n", smpErrorText );
		smpErrorLevel = -1;
	}

	ri.Printf = smpPrintf;
	ri.Error = smpError;
	ri.Cvar_Set = smpCvarSet;
	ri.Cmd_ExecuteText = smpExecuteText;
	ri.Malloc = smpMalloc;
	ri.Free = smpFree;
}

void R_SyncRenderThread( void ) {
	if ( !glConfig.smpActive || GLimp_IsRenderThread() ) {
		return;
	}
	GLimp_FrontEndAcquire();
	R_SmpFlush();
}

void R_WaitRenderThread( void ) {
	R_SyncRenderThread();
}

static void R_IssueRenderCommands( void ) {
	renderCommandList_t	*cmdList;
	qboolean screenshot;
	int64_t start;

	cmdList = &backEndData->commands;

	*(int *)(cmdList->cmds + cmdList->used) = RC_END_OF_LIST;

	cmdList->used = 0;

	backEndData->smpFrame = tr.smpFrame;
	backEndData->frameCount = tr.frameCount;
	backEndData->frameSceneNum = tr.frameSceneNum;
	backEndData->frameHasWorld = tr.frameHasWorld;

	vk_low_latency_front_done();

	if ( glConfig.smpActive ) {
		start = ri.Microseconds();
		if ( GLimp_FrontEndSleep() ) {
			if ( r_showSmp->integer ) {
				ri.Printf( PRINT_ALL, "R" );
			}
		} else if ( r_showSmp->integer ) {
			ri.Printf( PRINT_ALL, "." );
		}

		R_SyncRenderThread();
		R_SmpAdjustDelay( start );
		R_LatchFrameStats( (int)( ri.Microseconds() - start ) );
		R_SmpRaise();

		smpBackEndMsec = backEnd.pc.msec;
		R_PerformanceCounters();
	}

	screenshot = backEnd.screenshotMask ? qtrue : qfalse;

	if ( !screenshot ) {
		if ( RI_CL_IsMinimized() )
			return;
		if ( backEnd.throttle )
			return;
	} else {
#ifdef USE_VULKAN
		if ( RI_CL_IsMinimized() && !RE_CanMinimize() ) {
			backEnd.screenshotMask = 0;
			return;
		}
#endif
	}

#ifdef USE_VULKAN
	if ( !vk_swapchain_ready() ) {
		return;
	}
#endif

	if ( !r_skipBackEnd->integer ) {
		R_Font_QueueUpload();
		vk_low_latency_hand_over();
		if ( glConfig.smpActive ) {
			smpWakeTime = ri.Microseconds();
			GLimp_WakeRenderer( backEndData );
			if ( screenshot ) {
				R_WaitRenderThread();
			}
		} else {
			start = ri.Microseconds();
			RB_ExecuteRenderCommands( backEndData );
			rbWorkUs = (int)( ri.Microseconds() - start );
			R_LatchFrameStats( 0 );
		}
	}
}

static void *R_GetCommandBufferReserved( int bytes, int reservedBytes ) {
	renderCommandList_t	*cmdList;

	cmdList = &backEndData->commands;
	bytes = PAD(bytes, sizeof(void *));

	if ( cmdList->used + bytes + sizeof( int ) + reservedBytes > MAX_RENDER_COMMANDS ) {
		if ( bytes > MAX_RENDER_COMMANDS - sizeof( int ) ) {
			ri.Error( ERR_FATAL, "R_GetCommandBuffer: bad size %i", bytes );
		}
		return NULL;
	}

	cmdList->used += bytes;

	return cmdList->cmds + cmdList->used - bytes;
}

void *R_GetCommandBuffer( int bytes ) {
#ifdef USE_VULKAN
	tr.lastRenderCommand = RC_END_OF_LIST;
#endif
	return R_GetCommandBufferReserved( bytes, PAD( sizeof( swapBuffersCommand_t ), sizeof(void *) ) );
}

void R_AddDrawSurfCmd( drawSurf_t *drawSurfs, int numDrawSurfs ) {
	drawSurfsCommand_t	*cmd;

	cmd = R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_DRAW_SURFS;

	cmd->drawSurfs = drawSurfs;
	cmd->numDrawSurfs = numDrawSurfs;

	cmd->refdef = tr.refdef;
	cmd->viewParms = tr.viewParms;

#ifdef USE_VULKAN
	tr.numDrawSurfCmds++;
	if ( tr.drawSurfCmd == NULL ) {
		tr.drawSurfCmd = cmd;
	}
#endif
}

void RE_SetColor( const float *rgba ) {
	setColorCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}
	cmd = R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_SET_COLOR;
	if ( !rgba ) {
		rgba = colorWhite;
	}

	cmd->color[0] = rgba[0];
	cmd->color[1] = rgba[1];
	cmd->color[2] = rgba[2];
	cmd->color[3] = rgba[3];

	Vector4Copy( rgba, g_fontColor2D );
}

void RE_StretchPic( float x, float y, float w, float h,
					float s1, float t1, float s2, float t2, qhandle_t hShader ) {
	stretchPicCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}
	cmd = R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_STRETCH_PIC;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
}

void RE_DrawTriangles2D( int numVerts, const polyVert_t *verts, qhandle_t hShader ) {
	drawTris2DCommand_t	*cmd;

	if ( !tr.registered || !verts ) {
		return;
	}
	if ( numVerts > 3 * 1024 ) {
		numVerts = 3 * 1024;
	}
	numVerts -= numVerts % 3;
	if ( numVerts <= 0 ) {
		return;
	}
	cmd = R_GetCommandBuffer( sizeof( *cmd ) + numVerts * sizeof( polyVert_t ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_DRAW_TRIS_2D;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->numVerts = numVerts;
	Com_Memcpy( cmd + 1, verts, numVerts * sizeof( polyVert_t ) );
}

#define MODE_RED_CYAN	1
#define MODE_RED_BLUE	2
#define MODE_RED_GREEN	3
#define MODE_GREEN_MAGENTA 4
#define MODE_MAX	MODE_GREEN_MAGENTA

#ifndef USE_VULKAN
static void R_SetColorMode(GLboolean *rgba, stereoFrame_t stereoFrame, int colormode)
{
	rgba[0] = rgba[1] = rgba[2] = rgba[3] = GL_TRUE;

	if(colormode > MODE_MAX)
	{
		if(stereoFrame == STEREO_LEFT)
			stereoFrame = STEREO_RIGHT;
		else if(stereoFrame == STEREO_RIGHT)
			stereoFrame = STEREO_LEFT;

		colormode -= MODE_MAX;
	}

	if(colormode == MODE_GREEN_MAGENTA)
	{
		if(stereoFrame == STEREO_LEFT)
			rgba[0] = rgba[2] = GL_FALSE;
		else if(stereoFrame == STEREO_RIGHT)
			rgba[1] = GL_FALSE;
	}
	else
	{
		if(stereoFrame == STEREO_LEFT)
			rgba[1] = rgba[2] = GL_FALSE;
		else if(stereoFrame == STEREO_RIGHT)
		{
			rgba[0] = GL_FALSE;

			if(colormode == MODE_RED_BLUE)
				rgba[1] = GL_FALSE;
			else if(colormode == MODE_RED_GREEN)
				rgba[2] = GL_FALSE;
		}
	}
}
#endif

void RE_BeginFrame( stereoFrame_t stereoFrame ) {
	drawBufferCommand_t *cmd;

	R_SidePump();

	if ( !tr.registered ) {
		return;
	}

	tr.frameCount++;
	tr.frameSceneNum = 0;

	if ( ( cmd = R_GetCommandBuffer( sizeof( *cmd ) ) ) == NULL )
		return;

	cmd->commandId = RC_DRAW_BUFFER;

#ifdef USE_VULKAN
	tr.lastRenderCommand = RC_DRAW_BUFFER;
#endif

	if ( glConfig.stereoEnabled ) {
		if ( stereoFrame == STEREO_LEFT ) {
			cmd->buffer = (int)GL_BACK_LEFT;
		} else if ( stereoFrame == STEREO_RIGHT ) {
			cmd->buffer = (int)GL_BACK_RIGHT;
		} else {
			ri.Error( ERR_FATAL, "RE_BeginFrame: Stereo is enabled, but stereoFrame was %i", stereoFrame );
		}
	} else {
		if ( stereoFrame == STEREO_LEFT ) {
			ri.Printf( PRINT_WARNING, "Vulkan does not support r_anaglyphMode\n" );
			ri.Cvar_Set( "r_anaglyphMode", "0" );
		}

#ifdef USE_VULKAN
		cmd->buffer = 0;
#else
		if ( !Q_stricmp( r_drawBuffer->string, "GL_FRONT" ) )
			cmd->buffer = (int)GL_FRONT;
		else
			cmd->buffer = (int)GL_BACK;
#endif
	}

#ifndef USE_BUFFER_CLEAR
#ifdef USE_VULKAN
	if ( r_fastsky->integer && vk.clearAttachment ) {
#else
	if ( r_fastsky->integer ) {
#endif
		if ( stereoFrame != STEREO_RIGHT ) {
			clearColorCommand_t *clrcmd; 
			if ( ( clrcmd = R_GetCommandBuffer( sizeof( *clrcmd ) ) ) == NULL )
				return;
			clrcmd->commandId = RC_CLEARCOLOR;
		}
	}
#endif

	tr.refdef.stereoFrame = stereoFrame;
}

void RE_EndFrame( int *frontEndMsec, int *backEndMsec ) {

	swapBuffersCommand_t *cmd;

	if ( !tr.registered ) {
		return;
	}

	cmd = R_GetCommandBufferReserved( sizeof( *cmd ), 0 );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_SWAP_BUFFERS;

	R_IssueRenderCommands();

	if ( !glConfig.smpActive ) {
		R_PerformanceCounters();
	}

	R_InitNextFrame();

	if ( frontEndMsec ) {
		*frontEndMsec = tr.frontEndMsec;
	}
	tr.frontEndMsec = 0;

	if ( backEndMsec ) {
		*backEndMsec = glConfig.smpActive ? smpBackEndMsec : backEnd.pc.msec;
	}
	if ( !glConfig.smpActive ) {
		backEnd.pc.msec = 0;
	}

	backEnd.throttle = qfalse;

	if ( RI_Cvar_CheckGroup( CVG_RENDERER ) ) {

		R_SyncRenderThread();

		if ( r_textureMode->modified || r_textureSharpness->modified ) {
			GL_TextureMode( r_textureMode->string );
		}

		if ( r_gamma->modified ) {
			R_SetColorMappings();
		}

#ifdef USE_VULKAN
		vk_update_post_process_pipelines();
#endif

		RI_Cvar_ResetGroup( CVG_RENDERER, qtrue  );
	}
}

void RE_TakeVideoFrame( int width, int height,
		byte *captureBuffer, byte *encodeBuffer, qboolean motionJpeg )
{
	videoFrameCommand_t	*cmd;

	if( !tr.registered ) {
		return;
	}

	R_WaitRenderThread();

	backEnd.screenshotMask |= SCREENSHOT_AVI;

	cmd = &backEnd.vcmd;

	cmd->width = width;
	cmd->height = height;
	cmd->captureBuffer = captureBuffer;
	cmd->encodeBuffer = encodeBuffer;
	cmd->motionJpeg = motionJpeg;
}

void RE_ThrottleBackend( void )
{
	backEnd.throttle = qtrue;
}

void RE_FinishBloom( void )
{
	finishBloomCommand_t *cmd;

	if ( !tr.registered ) {
		return;
	}

	cmd = R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_FINISHBLOOM;
}

qboolean RE_CanMinimize( void )
{
#ifdef USE_VULKAN
	if ( vk.fboActive || vk.offscreenRender )
		return qtrue;
#endif
	return qfalse;
}

const glconfig_t *RE_GetConfig( void )
{
	return &glConfig;
}

void RE_VertexLighting( qboolean allowed )
{
	tr.vertexLightingAllowed = allowed;
}

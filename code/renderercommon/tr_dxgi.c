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

#ifdef _WIN32

#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_5.h>

#include "../qcommon/q_shared.h"
#include "tr_dxgi.h"

#define DXGI_SPIN_US 100

#define SCREEN_AWAKE_MS 16

#define QUEUE_IDLE_MS 2000
#define RECORDER_MS 250

#define STALL_MS 250
#define STALL_SPAN_MS 20000
#define STALL_LIMIT 4

typedef HRESULT ( WINAPI *createFactory_t )( REFIID riid, void **factory );

static struct {
	HMODULE d3d11Library;
	HMODULE d3d12Library;
	HMODULE dxgiLibrary;
	PFN_D3D11_CREATE_DEVICE createDevice;
	ID3D11Device *device;
	ID3D11Device5 *device5;
	ID3D11DeviceContext *context;
	ID3D11DeviceContext4 *context4;
	IDXGIFactory5 *factory;
	IDXGISwapChain1 *swapchain;
	ID3D11Texture2D *backBuffer;
	ID3D11Texture2D *textures[DXGI_TEXTURES];
	HANDLE textureHandles[DXGI_TEXTURES];
	ID3D11Fence *drawn;
	ID3D11Fence *copied;
	HANDLE drawnHandle;
	HANDLE copiedHandle;
	HWND window;
	LUID luid;
	UINT interval;
	UINT flags;
	char error[96];
} dx;

static struct {
	ID3D12Device *device;
	ID3D12CommandQueue *queue;
	ID3D12CommandAllocator *allocator;
	ID3D12GraphicsCommandList *nothing;
	ULONGLONG lastNothing;
	IDXGISwapChain3 *swapchain;
	ID3D12Resource *buffers[DXGI_TEXTURES];
	ID3D12Fence *drawn;
	ID3D12Fence *released;
	ID3D12Fence *idle;
	UINT64 idleValue;
	HANDLE idleEvent;
	UINT first;
} direct;

static struct {
	HANDLE thread;
	HANDLE wake;
	HANDLE done;
	LONGLONG spin;
	int texture;
	uint64_t value;
	volatile LONG pending;
	volatile LONG stop;
	volatile LONG workerAsleep;
	volatile LONG ownerAsleep;
	volatile HRESULT result;
} mailbox;

static struct {
	HANDLE thread;
	HANDLE stop;
	LUID luid;
} screen;

static struct {
	ULONGLONG first;
	int count;
} stalls;

#define DXGI_RELEASE( type, object ) do { if ( object ) { type##_Release( object ); object = NULL; } } while ( 0 )

static qboolean DXGI_StalledTooOften( ULONGLONG start ) {
	const ULONGLONG now = GetTickCount64();

	if ( now - start < STALL_MS || GetForegroundWindow() != dx.window ) {
		return qfalse;
	}
	if ( now - stalls.first > STALL_SPAN_MS ) {
		stalls.first = now;
		stalls.count = 0;
	}

	return ++stalls.count >= STALL_LIMIT ? qtrue : qfalse;
}

static void DXGI_LetRecordersIn( ULONGLONG now ) {
	ID3D12CommandList *list = (ID3D12CommandList *)direct.nothing;

	if ( now - direct.lastNothing < RECORDER_MS || ID3D12Fence_GetCompletedValue( direct.idle ) < direct.idleValue ) {
		return;
	}
	direct.lastNothing = now;
	ID3D12CommandQueue_ExecuteCommandLists( direct.queue, 1, &list );
	ID3D12CommandQueue_Signal( direct.queue, direct.idle, ++direct.idleValue );
}

static HRESULT DXGI_Deliver( int texture, uint64_t value ) {
	ULONGLONG start;
	HRESULT result;

	if ( direct.queue ) {
		ID3D12CommandQueue_Wait( direct.queue, direct.drawn, value );
	} else {
		ID3D11DeviceContext4_Wait( dx.context4, dx.drawn, value );
		ID3D11DeviceContext4_CopyResource( dx.context4, (ID3D11Resource *)dx.backBuffer, (ID3D11Resource *)dx.textures[texture] );
		ID3D11DeviceContext4_Signal( dx.context4, dx.copied, value );
	}

	start = GetTickCount64();
	result = IDXGISwapChain1_Present( dx.swapchain, dx.interval, dx.flags );

	if ( direct.queue ) {
		ID3D12CommandQueue_Signal( direct.queue, direct.released, value );
		DXGI_LetRecordersIn( start );
		if ( SUCCEEDED( result ) && IDXGISwapChain3_GetCurrentBackBufferIndex( direct.swapchain ) != ( direct.first + value ) % DXGI_TEXTURES ) {
			return DXGI_ERROR_FRAME_STATISTICS_DISJOINT;
		}
	}

	return SUCCEEDED( result ) && DXGI_StalledTooOften( start ) ? HRESULT_FROM_WIN32( ERROR_TIMEOUT ) : result;
}

static void DXGI_WaitUntil( volatile LONG *flag, LONG value, volatile LONG *asleep, HANDLE event ) {
	LARGE_INTEGER start, now;

	QueryPerformanceCounter( &start );
	for ( now = start; *flag != value && now.QuadPart - start.QuadPart < mailbox.spin; ) {
		YieldProcessor();
		QueryPerformanceCounter( &now );
	}

	while ( *flag != value ) {
		InterlockedExchange( asleep, 1 );
		if ( *flag != value ) {
			WaitForSingleObject( event, 100 );
		}
		InterlockedExchange( asleep, 0 );
	}
	MemoryBarrier();
}

static DWORD WINAPI DXGI_Worker( void *unused ) {
	for ( ;; ) {
		DXGI_WaitUntil( &mailbox.pending, 1, &mailbox.workerAsleep, mailbox.wake );
		if ( mailbox.stop ) {
			return 0;
		}

		mailbox.result = DXGI_Deliver( mailbox.texture, mailbox.value );

		InterlockedExchange( &mailbox.pending, 0 );
		if ( mailbox.ownerAsleep ) {
			SetEvent( mailbox.done );
		}
	}
}

static void DXGI_Post( void ) {
	InterlockedExchange( &mailbox.pending, 1 );
	if ( mailbox.workerAsleep ) {
		SetEvent( mailbox.wake );
	}
}

static void DXGI_StartWorker( void ) {
	LARGE_INTEGER frequency;
	SYSTEM_INFO system;

	GetSystemInfo( &system );
	if ( mailbox.thread || system.dwNumberOfProcessors < 4 ) {
		return;
	}

	QueryPerformanceFrequency( &frequency );
	mailbox.spin = frequency.QuadPart * DXGI_SPIN_US / 1000000;
	mailbox.pending = 0;
	mailbox.stop = 0;
	mailbox.result = S_OK;
	mailbox.wake = CreateEventW( NULL, FALSE, FALSE, NULL );
	mailbox.done = CreateEventW( NULL, FALSE, FALSE, NULL );
	if ( mailbox.wake && mailbox.done ) {
		mailbox.thread = CreateThread( NULL, 0, DXGI_Worker, NULL, 0, NULL );
	}
	if ( mailbox.thread ) {
		SetThreadPriority( mailbox.thread, THREAD_PRIORITY_ABOVE_NORMAL );
	}
}

static void DXGI_StopWorker( void ) {
	if ( mailbox.thread ) {
		DXGI_Drain();
		mailbox.stop = 1;
		DXGI_Post();
		WaitForSingleObject( mailbox.thread, INFINITE );
		CloseHandle( mailbox.thread );
		mailbox.thread = NULL;
	}
	if ( mailbox.wake ) {
		CloseHandle( mailbox.wake );
		mailbox.wake = NULL;
	}
	if ( mailbox.done ) {
		CloseHandle( mailbox.done );
		mailbox.done = NULL;
	}
}

qboolean DXGI_Busy( void ) {
	return mailbox.thread && mailbox.pending ? qtrue : qfalse;
}

void DXGI_Drain( void ) {
	if ( mailbox.thread ) {
		DXGI_WaitUntil( &mailbox.pending, 0, &mailbox.ownerAsleep, mailbox.done );
	}
}

static qboolean DXGI_Fail( const char *step, HRESULT result ) {
	Com_sprintf( dx.error, sizeof( dx.error ), "%s returned 0x%08lx", step, (unsigned long)result );
	DXGI_Close();
	return qfalse;
}

const char *DXGI_Error( void ) {
	return dx.error;
}

void DXGI_SetError( const char *error ) {
	Q_strncpyz( dx.error, error, sizeof( dx.error ) );
}

void *DXGI_TextureHandle( int index ) {
	return dx.textureHandles[index];
}

void *DXGI_DrawnHandle( void ) {
	return dx.drawnHandle;
}

void *DXGI_CopiedHandle( void ) {
	return dx.copiedHandle;
}

static DXGI_FORMAT DXGI_FormatOf( dxgiPixels_t pixels ) {
	switch ( pixels ) {
		case DXGI_PIXELS_RGB10A2:
			return DXGI_FORMAT_R10G10B10A2_UNORM;
		case DXGI_PIXELS_RGBA8:
			return DXGI_FORMAT_R8G8B8A8_UNORM;
		default:
			return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
}

static qboolean DXGI_ScreenAdapter( HWND window, LUID *luid ) {
	DISPLAYCONFIG_PATH_INFO *paths;
	DISPLAYCONFIG_MODE_INFO *modes;
	DISPLAYCONFIG_SOURCE_DEVICE_NAME name;
	MONITORINFOEXW monitor;
	UINT32 pathCount = 0, modeCount = 0, i;
	qboolean found = qfalse;

	monitor.cbSize = sizeof( monitor );
	if ( !GetMonitorInfoW( MonitorFromWindow( window, MONITOR_DEFAULTTONEAREST ), (MONITORINFO *)&monitor ) ||
		GetDisplayConfigBufferSizes( QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount ) != ERROR_SUCCESS || !pathCount ) {
		return qfalse;
	}

	paths = (DISPLAYCONFIG_PATH_INFO *)HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, pathCount * sizeof( *paths ) );
	modes = (DISPLAYCONFIG_MODE_INFO *)HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, ( modeCount + 1 ) * sizeof( *modes ) );

	if ( paths && modes && QueryDisplayConfig( QDC_ONLY_ACTIVE_PATHS, &pathCount, paths, &modeCount, modes, NULL ) == ERROR_SUCCESS ) {
		for ( i = 0; i < pathCount; i++ ) {
			name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
			name.header.size = sizeof( name );
			name.header.adapterId = paths[i].sourceInfo.adapterId;
			name.header.id = paths[i].sourceInfo.id;
			if ( DisplayConfigGetDeviceInfo( &name.header ) == ERROR_SUCCESS && !lstrcmpW( name.viewGdiDeviceName, monitor.szDevice ) ) {
				*luid = paths[i].sourceInfo.adapterId;
				found = qtrue;
				break;
			}
		}
	}

	HeapFree( GetProcessHeap(), 0, modes );
	HeapFree( GetProcessHeap(), 0, paths );

	return found;
}

qboolean DXGI_ScreenOnOtherGPU( void *window, const byte *luid ) {
	LUID owner;

	return DXGI_ScreenAdapter( (HWND)window, &owner ) && memcmp( &owner, luid, sizeof( owner ) ) ? qtrue : qfalse;
}

static IDXGIAdapter1 *DXGI_FindAdapter( const byte *luid ) {
	IDXGIAdapter1 *adapter;
	DXGI_ADAPTER_DESC1 desc;
	UINT i;

	for ( i = 0; IDXGIFactory5_EnumAdapters1( dx.factory, i, &adapter ) == S_OK; i++ ) {
		if ( SUCCEEDED( IDXGIAdapter1_GetDesc1( adapter, &desc ) ) && !memcmp( &desc.AdapterLuid, luid, sizeof( LUID ) ) ) {
			return adapter;
		}
		IDXGIAdapter1_Release( adapter );
	}

	return NULL;
}

static DWORD WINAPI DXGI_KeepScreenAwake( void *unused ) {
	static const FLOAT black[4];
	D3D11_TEXTURE2D_DESC desc;
	IDXGIAdapter1 *adapter = DXGI_FindAdapter( (const byte *)&screen.luid );
	ID3D11Device *device = NULL;
	ID3D11DeviceContext *context = NULL;
	ID3D11Texture2D *texture = NULL;
	ID3D11RenderTargetView *view = NULL;

	ZeroMemory( &desc, sizeof( desc ) );
	desc.Width = 64;
	desc.Height = 64;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET;

	if ( adapter &&
		SUCCEEDED( dx.createDevice( (IDXGIAdapter *)adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL,
			D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS,
			NULL, 0, D3D11_SDK_VERSION, &device, NULL, &context ) ) &&
		SUCCEEDED( ID3D11Device_CreateTexture2D( device, &desc, NULL, &texture ) ) &&
		SUCCEEDED( ID3D11Device_CreateRenderTargetView( device, (ID3D11Resource *)texture, NULL, &view ) ) ) {
		while ( WaitForSingleObject( screen.stop, SCREEN_AWAKE_MS ) == WAIT_TIMEOUT ) {
			ID3D11DeviceContext_ClearRenderTargetView( context, view, black );
			ID3D11DeviceContext_Flush( context );
		}
	}

	DXGI_RELEASE( ID3D11RenderTargetView, view );
	DXGI_RELEASE( ID3D11Texture2D, texture );
	DXGI_RELEASE( ID3D11DeviceContext, context );
	DXGI_RELEASE( ID3D11Device, device );
	DXGI_RELEASE( IDXGIAdapter1, adapter );

	return 0;
}

static void DXGI_WakeScreen( void ) {
	if ( screen.thread || !DXGI_ScreenAdapter( dx.window, &screen.luid ) || !memcmp( &screen.luid, &dx.luid, sizeof( LUID ) ) ) {
		return;
	}
	if ( !screen.stop ) {
		screen.stop = CreateEventW( NULL, TRUE, FALSE, NULL );
	}
	if ( screen.stop ) {
		screen.thread = CreateThread( NULL, 0, DXGI_KeepScreenAwake, NULL, 0, NULL );
	}
}

static void DXGI_LetScreenSleep( void ) {
	if ( screen.thread ) {
		SetEvent( screen.stop );
		WaitForSingleObject( screen.thread, INFINITE );
		CloseHandle( screen.thread );
		screen.thread = NULL;
	}
	if ( screen.stop ) {
		CloseHandle( screen.stop );
		screen.stop = NULL;
	}
}

static HRESULT DXGI_OpenQueue( IDXGIAdapter1 *adapter ) {
	PFN_D3D12_CREATE_DEVICE createDevice;
	D3D12_COMMAND_QUEUE_DESC desc;
	HRESULT result;

	if ( !dx.d3d12Library ) {
		dx.d3d12Library = LoadLibraryExW( L"d3d12.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32 );
	}
	createDevice = dx.d3d12Library ? (PFN_D3D12_CREATE_DEVICE)GetProcAddress( dx.d3d12Library, "D3D12CreateDevice" ) : NULL;
	if ( !createDevice ) {
		return HRESULT_FROM_WIN32( ERROR_MOD_NOT_FOUND );
	}

	result = createDevice( (IUnknown *)adapter, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&direct.device );
	if ( SUCCEEDED( result ) ) {
		ZeroMemory( &desc, sizeof( desc ) );
		desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
		result = ID3D12Device_CreateCommandQueue( direct.device, &desc, &IID_ID3D12CommandQueue, (void **)&direct.queue );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D12Device_CreateCommandAllocator( direct.device, desc.Type, &IID_ID3D12CommandAllocator, (void **)&direct.allocator );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D12Device_CreateCommandList( direct.device, 0, desc.Type, direct.allocator, NULL, &IID_ID3D12GraphicsCommandList, (void **)&direct.nothing );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D12GraphicsCommandList_Close( direct.nothing );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D12Device_CreateFence( direct.device, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&direct.idle );
	}
	if ( SUCCEEDED( result ) ) {
		direct.idleValue = 0;
		direct.idleEvent = CreateEventW( NULL, FALSE, FALSE, NULL );
	}

	return result;
}

static qboolean DXGI_OpenDevice( const byte *luid, qboolean withQueue ) {
	createFactory_t createFactory;
	IDXGIAdapter1 *adapter;
	D3D_FEATURE_LEVEL level;
	BOOL tearing = FALSE;
	HRESULT result;

	if ( !dx.d3d11Library ) {
		dx.d3d11Library = LoadLibraryExW( L"d3d11.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32 );
	}
	if ( !dx.dxgiLibrary ) {
		dx.dxgiLibrary = LoadLibraryExW( L"dxgi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32 );
	}
	dx.createDevice = dx.d3d11Library ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress( dx.d3d11Library, "D3D11CreateDevice" ) : NULL;
	createFactory = dx.dxgiLibrary ? (createFactory_t)GetProcAddress( dx.dxgiLibrary, "CreateDXGIFactory1" ) : NULL;
	if ( !dx.createDevice || !createFactory ) {
		return DXGI_Fail( "LoadLibrary", HRESULT_FROM_WIN32( GetLastError() ) );
	}

	result = createFactory( &IID_IDXGIFactory5, (void **)&dx.factory );
	if ( FAILED( result ) ) {
		return DXGI_Fail( "CreateDXGIFactory1", result );
	}
	result = IDXGIFactory5_CheckFeatureSupport( dx.factory, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof( tearing ) );
	if ( FAILED( result ) || !tearing ) {
		return DXGI_Fail( "CheckFeatureSupport", FAILED( result ) ? result : DXGI_ERROR_UNSUPPORTED );
	}

	adapter = DXGI_FindAdapter( luid );
	if ( !adapter ) {
		return DXGI_Fail( "EnumAdapters1", DXGI_ERROR_NOT_FOUND );
	}
	result = dx.createDevice( (IDXGIAdapter *)adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dx.device, &level, &dx.context );
	if ( SUCCEEDED( result ) && withQueue ) {
		result = DXGI_OpenQueue( adapter );
	}
	IDXGIAdapter1_Release( adapter );
	if ( FAILED( result ) ) {
		return DXGI_Fail( "CreateDevice", result );
	}
	memcpy( &dx.luid, luid, sizeof( dx.luid ) );

	return qtrue;
}

static HRESULT DXGI_CreateSwapchain( IUnknown *owner, UINT buffers, const dxgiSetup_t *setup ) {
	DXGI_SWAP_CHAIN_DESC1 desc;
	HRESULT result;

	if ( dx.swapchain ) {
		return IDXGISwapChain1_ResizeBuffers( dx.swapchain, 0, setup->width, setup->height, DXGI_FormatOf( setup->pixels ),
			DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING );
	}

	ZeroMemory( &desc, sizeof( desc ) );
	desc.Width = setup->width;
	desc.Height = setup->height;
	desc.Format = DXGI_FormatOf( setup->pixels );
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = buffers;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;

	result = IDXGIFactory5_CreateSwapChainForHwnd( dx.factory, owner, dx.window, &desc, NULL, NULL, &dx.swapchain );
	if ( SUCCEEDED( result ) ) {
		IDXGIFactory5_MakeWindowAssociation( dx.factory, dx.window, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER );
	}

	return result;
}

static qboolean DXGI_OpenBuffers( const dxgiSetup_t *setup ) {
	HRESULT result;
	int i;

	result = ID3D12Device_CreateFence( direct.device, 0, D3D12_FENCE_FLAG_SHARED, &IID_ID3D12Fence, (void **)&direct.drawn );
	if ( SUCCEEDED( result ) ) {
		result = ID3D12Device_CreateFence( direct.device, 0, D3D12_FENCE_FLAG_SHARED, &IID_ID3D12Fence, (void **)&direct.released );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D12Device_CreateSharedHandle( direct.device, (ID3D12DeviceChild *)direct.drawn, NULL, GENERIC_ALL, NULL, &dx.drawnHandle );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D12Device_CreateSharedHandle( direct.device, (ID3D12DeviceChild *)direct.released, NULL, GENERIC_ALL, NULL, &dx.copiedHandle );
	}
	if ( FAILED( result ) ) {
		return DXGI_Fail( "ID3D12Fence", result );
	}

	result = DXGI_CreateSwapchain( (IUnknown *)direct.queue, DXGI_TEXTURES, setup );
	if ( SUCCEEDED( result ) && !direct.swapchain ) {
		result = IDXGISwapChain1_QueryInterface( dx.swapchain, &IID_IDXGISwapChain3, (void **)&direct.swapchain );
	}
	if ( FAILED( result ) ) {
		return DXGI_Fail( "swap chain", result );
	}

	direct.first = IDXGISwapChain3_GetCurrentBackBufferIndex( direct.swapchain );
	for ( i = 0; i < DXGI_TEXTURES; i++ ) {
		result = IDXGISwapChain3_GetBuffer( direct.swapchain, ( direct.first + i ) % DXGI_TEXTURES, &IID_ID3D12Resource, (void **)&direct.buffers[i] );
		if ( SUCCEEDED( result ) ) {
			result = ID3D12Device_CreateSharedHandle( direct.device, (ID3D12DeviceChild *)direct.buffers[i], NULL, GENERIC_ALL, NULL,
				&dx.textureHandles[i] );
		}
		if ( FAILED( result ) ) {
			return DXGI_Fail( "shared buffer", result );
		}
	}

	return qtrue;
}

static qboolean DXGI_OpenShared( const dxgiSetup_t *setup ) {
	D3D11_TEXTURE2D_DESC desc;
	IDXGIResource1 *resource = NULL;
	HRESULT result;
	int i;

	if ( !dx.device5 ) {
		result = ID3D11Device_QueryInterface( dx.device, &IID_ID3D11Device5, (void **)&dx.device5 );
		if ( FAILED( result ) ) {
			return DXGI_Fail( "ID3D11Device5", result );
		}
		result = ID3D11DeviceContext_QueryInterface( dx.context, &IID_ID3D11DeviceContext4, (void **)&dx.context4 );
		if ( FAILED( result ) ) {
			return DXGI_Fail( "ID3D11DeviceContext4", result );
		}
	}

	result = ID3D11Device5_CreateFence( dx.device5, 0, D3D11_FENCE_FLAG_SHARED, &IID_ID3D11Fence, (void **)&dx.drawn );
	if ( SUCCEEDED( result ) ) {
		result = ID3D11Device5_CreateFence( dx.device5, 0, D3D11_FENCE_FLAG_SHARED, &IID_ID3D11Fence, (void **)&dx.copied );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D11Fence_CreateSharedHandle( dx.drawn, NULL, GENERIC_ALL, NULL, &dx.drawnHandle );
	}
	if ( SUCCEEDED( result ) ) {
		result = ID3D11Fence_CreateSharedHandle( dx.copied, NULL, GENERIC_ALL, NULL, &dx.copiedHandle );
	}
	if ( FAILED( result ) ) {
		return DXGI_Fail( "ID3D11Fence", result );
	}

	ZeroMemory( &desc, sizeof( desc ) );
	desc.Width = setup->width;
	desc.Height = setup->height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FormatOf( setup->pixels );
	desc.SampleDesc.Count = 1;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;

	for ( i = 0; i < DXGI_TEXTURES; i++ ) {
		result = ID3D11Device_CreateTexture2D( dx.device, &desc, NULL, &dx.textures[i] );
		if ( SUCCEEDED( result ) ) {
			result = ID3D11Texture2D_QueryInterface( dx.textures[i], &IID_IDXGIResource1, (void **)&resource );
		}
		if ( SUCCEEDED( result ) ) {
			result = IDXGIResource1_CreateSharedHandle( resource, NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL,
				&dx.textureHandles[i] );
			IDXGIResource1_Release( resource );
		}
		if ( FAILED( result ) ) {
			return DXGI_Fail( "shared texture", result );
		}
	}

	return qtrue;
}

qboolean DXGI_Open( const dxgiSetup_t *setup ) {
	if ( dx.device && ( dx.window != (HWND)setup->window || memcmp( &dx.luid, setup->luid, sizeof( dx.luid ) ) ||
		( direct.queue ? qtrue : qfalse ) != setup->direct ) ) {
		DXGI_Close();
	}
	dx.error[0] = '\0';

	if ( !dx.device && !DXGI_OpenDevice( setup->luid, setup->direct ) ) {
		return qfalse;
	}
	dx.window = (HWND)setup->window;

	return setup->direct ? DXGI_OpenBuffers( setup ) : DXGI_OpenShared( setup );
}

static qboolean DXGI_AttachCopies( const dxgiSetup_t *setup ) {
	IDXGIDevice1 *queue;
	HRESULT result;

	result = ID3D11Device_QueryInterface( dx.device, &IID_IDXGIDevice1, (void **)&queue );
	if ( SUCCEEDED( result ) ) {
		IDXGIDevice1_SetMaximumFrameLatency( queue, setup->queuedFrames );
		IDXGIDevice1_Release( queue );
	}

	result = DXGI_CreateSwapchain( (IUnknown *)dx.device, DXGI_TEXTURES + 1, setup );
	if ( FAILED( result ) ) {
		return DXGI_Fail( "swap chain", result );
	}

	result = IDXGISwapChain1_GetBuffer( dx.swapchain, 0, &IID_ID3D11Texture2D, (void **)&dx.backBuffer );
	if ( FAILED( result ) ) {
		return DXGI_Fail( "GetBuffer", result );
	}

	return qtrue;
}

qboolean DXGI_Attach( const dxgiSetup_t *setup ) {
	if ( !setup->direct && !DXGI_AttachCopies( setup ) ) {
		return qfalse;
	}

	DXGI_WakeScreen();
	stalls.count = 0;

	dx.interval = setup->interval == 1 ? 1 : 0;
	dx.flags = setup->interval ? 0 : DXGI_PRESENT_ALLOW_TEARING;

	if ( setup->threaded ) {
		DXGI_StartWorker();
	} else {
		DXGI_StopWorker();
	}

	return qtrue;
}

qboolean DXGI_Present( int texture, uint64_t value ) {
	HRESULT result;

	if ( mailbox.thread ) {
		DXGI_Drain();
		result = mailbox.result;
		if ( SUCCEEDED( result ) ) {
			mailbox.texture = texture;
			mailbox.value = value;
			DXGI_Post();
		}
	} else {
		result = DXGI_Deliver( texture, value );
	}

	if ( FAILED( result ) ) {
		Com_sprintf( dx.error, sizeof( dx.error ), "Present returned 0x%08lx", (unsigned long)result );
		return qfalse;
	}

	return qtrue;
}

static void DXGI_FinishQueue( void ) {
	if ( !direct.idle || !direct.idleEvent || FAILED( ID3D12CommandQueue_Signal( direct.queue, direct.idle, ++direct.idleValue ) ) ) {
		return;
	}
	if ( SUCCEEDED( ID3D12Fence_SetEventOnCompletion( direct.idle, direct.idleValue, direct.idleEvent ) ) ) {
		WaitForSingleObject( direct.idleEvent, QUEUE_IDLE_MS );
	}
}

void DXGI_ReleaseBuffers( void ) {
	int i;

	if ( !dx.device ) {
		return;
	}
	DXGI_Drain();
	DXGI_FinishQueue();

	for ( i = 0; i < DXGI_TEXTURES; i++ ) {
		if ( dx.textureHandles[i] ) {
			CloseHandle( dx.textureHandles[i] );
			dx.textureHandles[i] = NULL;
		}
		DXGI_RELEASE( ID3D11Texture2D, dx.textures[i] );
		DXGI_RELEASE( ID3D12Resource, direct.buffers[i] );
	}
	if ( dx.drawnHandle ) {
		CloseHandle( dx.drawnHandle );
		dx.drawnHandle = NULL;
	}
	if ( dx.copiedHandle ) {
		CloseHandle( dx.copiedHandle );
		dx.copiedHandle = NULL;
	}
	DXGI_RELEASE( ID3D11Fence, dx.drawn );
	DXGI_RELEASE( ID3D11Fence, dx.copied );
	DXGI_RELEASE( ID3D12Fence, direct.drawn );
	DXGI_RELEASE( ID3D12Fence, direct.released );
	DXGI_RELEASE( ID3D11Texture2D, dx.backBuffer );

	if ( dx.context ) {
		ID3D11DeviceContext_ClearState( dx.context );
		ID3D11DeviceContext_Flush( dx.context );
	}
}

void DXGI_Close( void ) {
	DXGI_LetScreenSleep();
	DXGI_StopWorker();
	DXGI_ReleaseBuffers();

	DXGI_RELEASE( IDXGISwapChain3, direct.swapchain );
	DXGI_RELEASE( IDXGISwapChain1, dx.swapchain );
	DXGI_RELEASE( ID3D12Fence, direct.idle );
	DXGI_RELEASE( ID3D12GraphicsCommandList, direct.nothing );
	DXGI_RELEASE( ID3D12CommandAllocator, direct.allocator );
	DXGI_RELEASE( ID3D12CommandQueue, direct.queue );
	DXGI_RELEASE( ID3D12Device, direct.device );
	if ( direct.idleEvent ) {
		CloseHandle( direct.idleEvent );
		direct.idleEvent = NULL;
	}
	DXGI_RELEASE( ID3D11DeviceContext4, dx.context4 );
	DXGI_RELEASE( ID3D11Device5, dx.device5 );
	if ( dx.context ) {
		ID3D11DeviceContext_ClearState( dx.context );
		ID3D11DeviceContext_Flush( dx.context );
	}
	DXGI_RELEASE( ID3D11DeviceContext, dx.context );
	DXGI_RELEASE( ID3D11Device, dx.device );
	DXGI_RELEASE( IDXGIFactory5, dx.factory );
	dx.window = NULL;
}

#endif

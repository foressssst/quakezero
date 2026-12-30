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
#include <stdlib.h>
#include <stdio.h>

#include <SDL3/SDL.h>

#include "../qcommon/q_shared.h"
#include "../client/snd_local.h"
#include "../client/client.h"

qboolean snd_inited = qfalse;

cvar_t* s_sdlBits;
cvar_t* s_sdlSpeed;
cvar_t* s_sdlChannels;
cvar_t* s_sdlDevSamps;

static SDL_AudioStream* sdlPlaybackStream;

static SDL_AtomicInt sdlMuted;

static int SNDDMA_FrameSize(void) {
    return dma.channels * (dma.samplebits / 8);
}

static void SDLCALL SNDDMA_AudioCallback(void* userdata, SDL_AudioStream* stream, int additional, int total) {
    short mix[4096];
    const int frameSize = SNDDMA_FrameSize();

    (void)userdata;
    (void)total;

    while (additional > 0) {
        const int frames = SDL_min((additional + frameSize - 1) / frameSize, (int)sizeof(mix) / frameSize);

        if (!S_MixSound((byte*)mix, frames) || SDL_GetAtomicInt(&sdlMuted)) {
            Com_Memset(mix, dma.samplebits == 8 ? 0x80 : 0, frames * frameSize);
        }
        SDL_PutAudioStreamData(stream, mix, frames * frameSize);
        additional -= frames * frameSize;
    }
}

static void SNDDMA_PrintAudiospec(const char* str, const SDL_AudioSpec* spec, int samples) {
    Com_Printf("%s:\n", str);
    Com_Printf("  Format:   %s\n", SDL_GetAudioFormatName(spec->format));
    Com_Printf("  Freq:     %d\n", spec->freq);
    Com_Printf("  Samples:  %d\n", samples);
    Com_Printf("  Channels: %d\n", spec->channels);
}

int SND_PlaybackDevice(int index, char* name, int size) {
    SDL_AudioDeviceID* devices;
    qboolean opened = SDL_WasInit(SDL_INIT_AUDIO) ? qfalse : qtrue;
    int count = 0;

    if (name && size > 0) {
        name[0] = '\0';
    }
    if (opened && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        Com_Printf("SND_PlaybackDevice: SDL_InitSubSystem failed: %s\n", SDL_GetError());
        return 0;
    }

    devices = SDL_GetAudioPlaybackDevices(&count);
    if (devices && index >= 0 && index < count && name && size > 0) {
        const char* deviceName = SDL_GetAudioDeviceName(devices[index]);

        if (deviceName) {
            Q_strncpyz(name, deviceName, size);
        }
    }
    SDL_free(devices);
    if (opened) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    return count;
}

void SND_DeviceList_f(void) {
    char name[256];
    int count = SND_PlaybackDevice(-1, NULL, 0);
    int i;

    Com_Printf("Available audio playback devices:\n");
    Com_Printf("  0: Default\n");
    for (i = 0; i < count; i++) {
        SND_PlaybackDevice(i, name, sizeof(name));
        Com_Printf("  %d: %s%s\n", i + 1, name,
                   s_device && !Q_stricmp(s_device->string, name) ? "  (selected)" : "");
    }
    Com_Printf("s_device is \"%s\"\n", s_device && s_device->string[0] ? s_device->string : "Default");
}

static SDL_AudioDeviceID SND_FindPlaybackDevice(void) {
    SDL_AudioDeviceID* devices;
    SDL_AudioDeviceID chosen = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    int count = 0;
    int i;

    if (!s_device || !s_device->string[0] || !Q_stricmp(s_device->string, "Default")) {
        return chosen;
    }

    devices = SDL_GetAudioPlaybackDevices(&count);
    if (!devices) {
        return chosen;
    }
    for (i = 0; i < count; i++) {
        const char* deviceName = SDL_GetAudioDeviceName(devices[i]);

        if (deviceName && !Q_stricmp(deviceName, s_device->string)) {
            chosen = devices[i];
            break;
        }
    }
    SDL_free(devices);
    if (chosen == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK) {
        Com_Printf("Audio device \"%s\" not found. Using the default device.\n", s_device->string);
    }
    return chosen;
}

qboolean SNDDMA_Init(void) {
    SDL_AudioSpec spec;
    SDL_AudioSpec device;
    SDL_AudioDeviceID playbackDevice;
    int samples;
    int tmp;

    if (snd_inited)
        return qtrue;

    if (!s_sdlBits) {
        s_sdlBits = Cvar_Get("s_sdlBits", "16", CVAR_ARCHIVE);
        s_sdlSpeed = Cvar_Get("s_sdlSpeed", "0", CVAR_ARCHIVE);
        s_sdlChannels = Cvar_Get("s_sdlChannels", "2", CVAR_ARCHIVE);
        s_sdlDevSamps = Cvar_Get("s_sdlDevSamps", "0", CVAR_ARCHIVE);
    }

    Com_Printf("SDL_InitSubSystem( SDL_INIT_AUDIO )... ");

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        Com_Printf("FAILED (%s)\n", SDL_GetError());
        return qfalse;
    }

    Com_Printf("OK\n");

    Com_Printf("SDL audio driver is \"%s\".\n", SDL_GetCurrentAudioDriver());

    tmp = ((int)s_sdlBits->value);
    if ((tmp != 16) && (tmp != 8))
        tmp = 16;

    SDL_zero(spec);
    spec.freq = (int)s_sdlSpeed->value;
    if (!spec.freq)
        spec.freq = 22050;
    spec.format = ((tmp == 16) ? SDL_AUDIO_S16 : SDL_AUDIO_U8);
    spec.channels = s_sdlChannels->integer == 1 ? 1 : 2;

    if (s_sdlDevSamps->value)
        samples = s_sdlDevSamps->value;
    else if (spec.freq <= 11025)
        samples = 256;
    else if (spec.freq <= 22050)
        samples = 512;
    else if (spec.freq <= 44100)
        samples = 1024;
    else
        samples = 2048;

    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, va("%d", samples));

    dma.samplebits = SDL_AUDIO_BITSIZE(spec.format);
    dma.channels = spec.channels;
    dma.speed = spec.freq;

    playbackDevice = SND_FindPlaybackDevice();
    Com_Printf("SDL audio output device: %s\n",
               SDL_GetAudioDeviceName(playbackDevice) ? SDL_GetAudioDeviceName(playbackDevice) : "default");

    sdlPlaybackStream = SDL_OpenAudioDeviceStream(playbackDevice, &spec, SNDDMA_AudioCallback, NULL);
    if (!sdlPlaybackStream && playbackDevice != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK) {
        Com_Printf("Could not open the selected audio device (%s), falling back to default.\n", SDL_GetError());
        playbackDevice = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
        sdlPlaybackStream = SDL_OpenAudioDeviceStream(playbackDevice, &spec, SNDDMA_AudioCallback, NULL);
    }
    if (!sdlPlaybackStream) {
        Com_Printf("SDL_OpenAudioDeviceStream() failed: %s\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return qfalse;
    }

    SNDDMA_PrintAudiospec("SDL_AudioSpec", &spec, samples);

    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(sdlPlaybackStream), &device, &tmp))
        Com_Printf("  Device:   %s, %d Hz, %d channels, %d samples\n", SDL_GetAudioFormatName(device.format), device.freq, device.channels, tmp);

    Com_Printf("Starting SDL audio callback...\n");
    SDL_ResumeAudioStreamDevice(sdlPlaybackStream);

    Com_Printf("SDL audio initialized.\n");
    snd_inited = qtrue;
    return qtrue;
}

void SNDDMA_Mute(qboolean mute) {
    SDL_SetAtomicInt(&sdlMuted, mute ? 1 : 0);
}

void SNDDMA_Shutdown(void) {
    if (sdlPlaybackStream) {
        Com_Printf("Closing SDL audio playback device...\n");
        SDL_DestroyAudioStream(sdlPlaybackStream);
        Com_Printf("SDL audio playback device closed.\n");
        sdlPlaybackStream = NULL;
    }

    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    snd_inited = qfalse;
    Com_Printf("SDL audio shut down.\n");
}

void SNDDMA_Lock(void) {
    if (sdlPlaybackStream)
        SDL_LockAudioStream(sdlPlaybackStream);
}

void SNDDMA_Unlock(void) {
    if (sdlPlaybackStream)
        SDL_UnlockAudioStream(sdlPlaybackStream);
}

void SNDDMA_PlayRecorded(const byte* data, int bytes) {
    const int limit = dma.speed / 5 * SNDDMA_FrameSize();

    if (sdlPlaybackStream && !SDL_GetAtomicInt(&sdlMuted) && SDL_GetAudioStreamQueued(sdlPlaybackStream) < limit)
        SDL_PutAudioStreamData(sdlPlaybackStream, data, bytes);
}

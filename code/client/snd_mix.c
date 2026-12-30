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
#include "client.h"
#include "snd_local.h"

#define GAIN_ONE 256

typedef struct {
    int left;
    int right;
    int leftStep;
    int rightStep;
} blockGain_t;

static portable_samplepair_t paintbuffer[PAINTBUFFER_SIZE];
static int snd_vol;

static int S_ClampSample(int val) {
    val >>= 8;
    return val > 0x7fff ? 0x7fff : val < -0x8000 ? -0x8000 : val;
}

static void S_TransferPaintBuffer(byte* out, int count) {
    int channel;
    int i;

    if (s_testsound->integer) {
        for (i = 0; i < count; i++)
            paintbuffer[i].left = paintbuffer[i].right = sin((s_paintedtime + i) * 0.1) * 20000 * 256;
    }

    if (dma.samplebits == 16 && dma.channels == 2) {
        short* samples = (short*)out;

        for (i = 0; i < count; i++) {
            samples[i * 2] = S_ClampSample(paintbuffer[i].left);
            samples[i * 2 + 1] = S_ClampSample(paintbuffer[i].right);
        }
        return;
    }

    for (i = 0; i < count; i++) {
        for (channel = 0; channel < dma.channels; channel++) {
            int val = channel == 0 ? S_ClampSample(paintbuffer[i].left) : channel == 1 ? S_ClampSample(paintbuffer[i].right) : 0;

            if (dma.samplebits == 16) {
                *(short*)out = val;
                out += 2;
            } else {
                *out++ = (val >> 8) + 128;
            }
        }
    }
}

static qboolean S_BlockGain(const channel_t* ch, int count, blockGain_t* gain) {
    const int left = ch->leftvol * snd_vol;
    const int right = ch->rightvol * snd_vol;
    mixGain_t* mixed = ch->mixed;
    const qboolean follows = (qboolean)(mixed->end == s_paintedtime);
    const int fromLeft = follows ? mixed->left : left;
    const int fromRight = follows ? mixed->right : right;

    mixed->left = left;
    mixed->right = right;
    mixed->end = s_paintedtime + count;

    gain->left = fromLeft * GAIN_ONE;
    gain->right = fromRight * GAIN_ONE;
    gain->leftStep = (left - fromLeft) * GAIN_ONE / count;
    gain->rightStep = (right - fromRight) * GAIN_ONE / count;
    return (qboolean)(left || right || (!ch->hrtf && (fromLeft || fromRight)));
}

static void S_PaintChannelFrom16_scalar(channel_t* ch, const sfx_t* sc, const blockGain_t* gain, int count, int sampleOffset, int bufferOffset) {
    int data, aoff, boff;
    int left = gain->left + gain->leftStep * bufferOffset;
    int right = gain->right + gain->rightStep * bufferOffset;
    int i, j;
    portable_samplepair_t* samp;
    sndBuffer* chunk;
    short* samples;
    float ooff, fdata[2], fdiv;

    if (sc->soundChannels <= 0) {
        return;
    }

    samp = &paintbuffer[bufferOffset];

    if (ch->doppler) {
        sampleOffset = sampleOffset * ch->oldDopplerScale;
    }

    if (sc->soundChannels == 2) {
        sampleOffset *= sc->soundChannels;

        if (sampleOffset & 1) {
            sampleOffset &= ~1;
        }
    }

    chunk = sc->soundData;
    while (sampleOffset >= SND_CHUNK_SIZE) {
        chunk = chunk->next;
        sampleOffset -= SND_CHUNK_SIZE;
        if (!chunk) {
            chunk = sc->soundData;
        }
    }

    if (!ch->doppler || ch->dopplerScale == 1.0f) {
        samples = chunk->sndChunk;
        for (i = 0; i < count; i++) {
            data = samples[sampleOffset++];
            samp[i].left += (data * (left / GAIN_ONE)) >> 8;

            if (sc->soundChannels == 2) {
                data = samples[sampleOffset++];
            }
            samp[i].right += (data * (right / GAIN_ONE)) >> 8;
            left += gain->leftStep;
            right += gain->rightStep;

            if (sampleOffset == SND_CHUNK_SIZE) {
                chunk = chunk->next;
                samples = chunk->sndChunk;
                sampleOffset = 0;
            }
        }
    } else {
        ooff = sampleOffset;
        samples = chunk->sndChunk;

        for (i = 0; i < count; i++) {
            aoff = ooff;
            ooff = ooff + ch->dopplerScale * sc->soundChannels;
            boff = ooff;
            fdata[0] = fdata[1] = 0;
            for (j = aoff; j < boff; j += sc->soundChannels) {
                if (j == SND_CHUNK_SIZE) {
                    chunk = chunk->next;
                    if (!chunk) {
                        chunk = sc->soundData;
                    }
                    samples = chunk->sndChunk;
                    ooff -= SND_CHUNK_SIZE;
                }
                if (sc->soundChannels == 2) {
                    fdata[0] += samples[j & (SND_CHUNK_SIZE - 1)];
                    fdata[1] += samples[(j + 1) & (SND_CHUNK_SIZE - 1)];
                } else {
                    fdata[0] += samples[j & (SND_CHUNK_SIZE - 1)];
                    fdata[1] += samples[j & (SND_CHUNK_SIZE - 1)];
                }
            }
            fdiv = 256 * (boff - aoff) / sc->soundChannels;
            samp[i].left += (fdata[0] * (left / GAIN_ONE)) / fdiv;
            samp[i].right += (fdata[1] * (right / GAIN_ONE)) / fdiv;
            left += gain->leftStep;
            right += gain->rightStep;
        }
    }
}

static void S_PaintChannelFrom16(channel_t* ch, const sfx_t* sc, const blockGain_t* gain, int count, int sampleOffset, int bufferOffset) {
    if (ch->hrtf &&
        S_HrtfPaint(ch, sc, count, sampleOffset, &paintbuffer[bufferOffset], snd_vol, ch >= loop_channels && ch < loop_channels + MAX_CHANNELS)) {
        return;
    }
    S_PaintChannelFrom16_scalar(ch, sc, gain, count, sampleOffset, bufferOffset);
}

void S_PaintChannels(byte* out, int endtime) {
    int i;
    int end;
    int stream;
    channel_t* ch;
    sfx_t* sc;
    int ltime, count;
    int sampleOffset;
    blockGain_t gain;

    snd_vol = s_volume->value * 255;

    while (s_paintedtime < endtime) {
        end = endtime;
        if (endtime - s_paintedtime > PAINTBUFFER_SIZE) {
            end = s_paintedtime + PAINTBUFFER_SIZE;
        }

        Com_Memset(paintbuffer, 0, (end - s_paintedtime) * sizeof(paintbuffer[0]));
        for (stream = 0; stream < MAX_RAW_STREAMS; stream++) {
            if (s_rawend[stream] >= s_paintedtime) {
                const portable_samplepair_t* rawsamples = s_rawsamples[stream];
                const int stop = (end < s_rawend[stream]) ? end : s_rawend[stream];
                for (i = s_paintedtime; i < stop; i++) {
                    const int s = i & (MAX_RAW_SAMPLES - 1);
                    paintbuffer[i - s_paintedtime].left += rawsamples[s].left;
                    paintbuffer[i - s_paintedtime].right += rawsamples[s].right;
                }
            }
        }

        if (s_voiceVolume->value > 0.0f) {
            voiceChannel_t* vc = s_voiceChannels;

            for (stream = 0; stream < MAX_VOICE_CHANNELS; stream++, vc++) {
                const int gain = (int)(s_voiceVolume->value * vc->volume * 256.0);
                int from;
                int to;

                if (vc->start >= vc->end) {
                    continue;
                }
                from = (vc->start < s_paintedtime) ? s_paintedtime : vc->start;
                to = (vc->end > end) ? end : vc->end;
                if (from < to) {
                    for (i = from; i < to; i++) {
                        const int v = vc->samples[i & (MAX_VOICE_SAMPLES - 1)] * gain;
                        paintbuffer[i - s_paintedtime].left += v;
                        paintbuffer[i - s_paintedtime].right += v;
                    }
                }
                if (vc->start < s_paintedtime) {
                    vc->start = s_paintedtime;
                }
            }
        }

        ch = s_channels;
        for (i = 0; i < MAX_CHANNELS; i++, ch++) {
            if (!ch->thesfx || !S_BlockGain(ch, end - s_paintedtime, &gain)) {
                continue;
            }

            ltime = s_paintedtime;
            sc = ch->thesfx;

            if (sc->soundData == NULL || sc->soundLength == 0) {
                continue;
            }

            sampleOffset = ltime - ch->startSample;
            count = end - ltime;
            if (sampleOffset + count > sc->soundLength) {
                count = sc->soundLength - sampleOffset;
            }

            if (count > 0) {
                S_PaintChannelFrom16(ch, sc, &gain, count, sampleOffset, ltime - s_paintedtime);
            }
        }

        ch = loop_channels;
        for (i = 0; i < numLoopChannels; i++, ch++) {
            if (!ch->thesfx || !S_BlockGain(ch, end - s_paintedtime, &gain)) {
                continue;
            }

            ltime = s_paintedtime;
            sc = ch->thesfx;

            if (sc->soundData == NULL || sc->soundLength == 0) {
                continue;
            }
            do {
                sampleOffset = (ltime % sc->soundLength);

                count = end - ltime;
                if (sampleOffset + count > sc->soundLength) {
                    count = sc->soundLength - sampleOffset;
                }

                if (count > 0) {
                    S_PaintChannelFrom16(ch, sc, &gain, count, sampleOffset, ltime - s_paintedtime);
                    ltime += count;
                }
            } while (ltime < end);
        }

        S_TransferPaintBuffer(out, end - s_paintedtime);
        out += (end - s_paintedtime) * dma.channels * (dma.samplebits / 8);
        s_paintedtime = end;
    }
}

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
#include "../renderercommon/tr_image_blur.h"
#include "../renderercommon/tr_image_crosshair.h"
#include "../renderercommon/tr_image_icon.h"

static byte			 s_intensitytable[256];
static unsigned char s_gammatable[256];
qboolean			 textureNonPowerOfTwo;

#ifdef USE_VULKAN
static unsigned char s_gammatable_linear[256];
#endif

GLint	gl_filter_min = GL_LINEAR_MIPMAP_NEAREST;
GLint	gl_filter_max = GL_LINEAR;

#define FILE_HASH_SIZE		1024
static	image_t*		hashTable[FILE_HASH_SIZE];

#define generateHashValue(fname) Com_GenerateHashValue((fname),FILE_HASH_SIZE)

void R_GammaCorrect( byte *buffer, int bufSize ) {
	int i;
#ifdef USE_VULKAN
	if ( vk.capture.image != VK_NULL_HANDLE )
		return;
	if ( !gls.deviceSupportsGamma )
		return;
#endif
	if ( !R_CaptureGammaCorrect() ) {
		return;
	}
	for ( i = 0; i < bufSize; i++ ) {
		buffer[i] = s_gammatable[buffer[i]];
	}
}

typedef struct {
	const char *name;
	GLint minimize, maximize;
} textureMode_t;

static const textureMode_t modes[] = {
	{"GL_NEAREST", GL_NEAREST, GL_NEAREST},
	{"GL_LINEAR", GL_LINEAR, GL_LINEAR},
	{"GL_NEAREST_MIPMAP_NEAREST", GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST},
	{"GL_LINEAR_MIPMAP_NEAREST", GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR},
	{"GL_NEAREST_MIPMAP_LINEAR", GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST},
	{"GL_LINEAR_MIPMAP_LINEAR", GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR}
};

void GL_TextureMode( const char *string ) {
	const textureMode_t *mode;
	image_t	*img;
	int		i;

	mode = NULL;
	for ( i = 0 ; i < ARRAY_LEN( modes ) ; i++ ) {
		if ( !Q_stricmp( modes[i].name, string ) ) {
			mode = &modes[i];
			break;
		}
	}

	if ( mode == NULL ) {
		ri.Printf( PRINT_ALL, "bad texture filter name '%s'\n", string );
		return;
	}

	gl_filter_min = mode->minimize;
	gl_filter_max = mode->maximize;

#ifdef USE_VULKAN
	if ( gl_filter_min == vk.samplers.filter_min && gl_filter_max == vk.samplers.filter_max && r_textureSharpness->value == vk.samplers.sharpness ) {
		return;
	}
	vk_wait_idle();
	vk_destroy_samplers();

	vk.samplers.filter_min = gl_filter_min;
	vk.samplers.filter_max = gl_filter_max;
	vk.samplers.sharpness = r_textureSharpness->value;
	vk_update_attachment_descriptors();
	for ( i = 0; i < tr.numImages; i++ ) {
		img = tr.images[i];
		if ( img->descriptor != VK_NULL_HANDLE ) {
			vk_update_descriptor_set( img, ( img->flags & IMGFLAG_MIPMAP ) ? qtrue : qfalse );
		}
	}
#else
	if ( glConfig.hardwareType == GLHW_3DFX_2D3D && gl_filter_max == GL_LINEAR &&
		gl_filter_min == GL_LINEAR_MIPMAP_LINEAR ) {
		gl_filter_min = GL_LINEAR_MIPMAP_NEAREST;
		ri.Printf( PRINT_ALL, "Refusing to set trilinear on a voodoo.\n" );
	}

	for ( i = 0; i < tr.numImages; i++ ) {
		img = tr.images[ i ];
		if ( img->flags & IMGFLAG_MIPMAP ) {
			GL_Bind( img );
			qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, gl_filter_min );
			qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, gl_filter_max );
		}
	}
#endif
}

int R_SumOfUsedImages( void ) {
	const image_t *img;
	int i, total = 0;

	for ( i = 0; i < tr.numImages; i++ ) {
		img = tr.images[ i ];
		if ( img->frameUsed == tr.frameCount ) {
			total += img->uploadWidth * img->uploadHeight;
		}
	}

	return total;
}

void R_ImageList_f( void ) {
	const image_t *image;
	int i, estTotalSize = 0;
	char *name, buf[MAX_QPATH*2 + 5];

	ri.Printf( PRINT_ALL, "\n -n- --w-- --h-- type  -size- --name-------\n" );

	for ( i = 0; i < tr.numImages; i++ )
	{
		const char *format = "???? ";
		const char *sizeSuffix;
		int estSize;
		int displaySize;

		image = tr.images[ i ];
		estSize = image->uploadHeight * image->uploadWidth;

		switch ( image->internalFormat )
		{
#ifdef USE_VULKAN
			case VK_FORMAT_B8G8R8A8_UNORM:
				format = "BGRA ";
				estSize *= 4;
				break;
			case VK_FORMAT_R8G8B8A8_UNORM:
				format = "RGBA ";
				estSize *= 4;
				break;
			case VK_FORMAT_R8G8B8_UNORM:
				format = "RGB  ";
				estSize *= 3;
				break;
			case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
				format = "RGBA ";
				estSize *= 2;
				break;
			case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
				format = "RGB  ";
				estSize *= 2;
				break;
#else
			case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
			case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
				format = "DXT1 ";
				estSize /= 2;
				break;
			case GL_RGB4_S3TC:
				format = "S3TC ";
				estSize /= 2;
				break;
			case GL_RGBA4:
			case GL_RGBA8:
			case GL_RGBA:
				format = "RGBA ";
				estSize *= 4;
				break;
			case GL_RGB5:
			case GL_RGB8:
			case GL_RGB:
				format = "RGB  ";
				estSize *= 3;
				break;
#endif
		}

		if (image->flags & IMGFLAG_MIPMAP)
			estSize += estSize / 2;

		sizeSuffix = "b ";
		displaySize = estSize;

		if ( displaySize >= 2048 )
		{
			displaySize = ( displaySize + 1023 ) / 1024;
			sizeSuffix = "kb";
		}

		if ( displaySize >= 2048 )
		{
			displaySize = ( displaySize + 1023 ) / 1024;
			sizeSuffix = "Mb";
		}

		if ( displaySize >= 2048 )
		{
			displaySize = ( displaySize + 1023 ) / 1024;
			sizeSuffix = "Gb";
		}

		if ( Q_stricmp( image->imgName, image->imgName2 ) == 0 ) {
			name = image->imgName;
		} else {
			Com_sprintf( buf, sizeof( buf ), "%s => " S_COLOR_YELLOW "%s",
				image->imgName, image->imgName2 );
			name = buf;
		}

		ri.Printf( PRINT_ALL, " %3i %5i %5i %s %4i%s %s\n", i, image->uploadWidth, image->uploadHeight, format, displaySize, sizeSuffix, name );
		estTotalSize += estSize;
	}

	ri.Printf( PRINT_ALL, " -----------------------\n" );
	ri.Printf( PRINT_ALL, " approx %i kbytes\n", (estTotalSize + 1023) / 1024 );
	ri.Printf( PRINT_ALL, " %i total images\n\n", tr.numImages );
}

static void ResampleTexture( unsigned *in, int inwidth, int inheight, unsigned *out,  
							int outwidth, int outheight ) {
	int		i, j;
	unsigned	*inrow, *inrow2;
	unsigned	frac, fracstep;
	unsigned	p1[MAX_TEXTURE_SIZE];
	unsigned	p2[MAX_TEXTURE_SIZE];
	byte		*pix1, *pix2, *pix3, *pix4;

	if ( outwidth > ARRAY_LEN( p1 ) )
		ri.Error( ERR_DROP, "ResampleTexture: max width" );

	fracstep = inwidth * 0x10000 / outwidth;

	frac = fracstep>>2;
	for ( i=0 ; i<outwidth ; i++ ) {
		p1[i] = 4*(frac>>16);
		frac += fracstep;
	}
	frac = 3*(fracstep>>2);
	for ( i=0 ; i<outwidth ; i++ ) {
		p2[i] = 4*(frac>>16);
		frac += fracstep;
	}

	for (i=0 ; i<outheight ; i++, out += outwidth) {
		inrow = in + inwidth*(int)((i+0.25)*inheight/outheight);
		inrow2 = in + inwidth*(int)((i+0.75)*inheight/outheight);
		for (j=0 ; j<outwidth ; j++) {
			pix1 = (byte *)inrow + p1[j];
			pix2 = (byte *)inrow + p2[j];
			pix3 = (byte *)inrow2 + p1[j];
			pix4 = (byte *)inrow2 + p2[j];
			((byte *)(out+j))[0] = (pix1[0] + pix2[0] + pix3[0] + pix4[0])>>2;
			((byte *)(out+j))[1] = (pix1[1] + pix2[1] + pix3[1] + pix4[1])>>2;
			((byte *)(out+j))[2] = (pix1[2] + pix2[2] + pix3[2] + pix4[2])>>2;
			((byte *)(out+j))[3] = (pix1[3] + pix2[3] + pix3[3] + pix4[3])>>2;
		}
	}
}

static void R_LightScaleTexture( byte *in, int inwidth, int inheight, qboolean only_gamma )
{
	if ( in == NULL )
		return;

	if ( r_colorCorrectActive->integer ) {
		if ( !only_gamma ) {
			int		i, c;
			byte	*p;

			p = (byte *)in;
			c = inwidth*inheight;
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_intensitytable[p[0]];
				p[1] = s_intensitytable[p[1]];
				p[2] = s_intensitytable[p[2]];
			}
		}
		return;
	}

	if ( only_gamma )
	{
#ifdef USE_VULKAN
		if ( !glConfig.deviceSupportsGamma && ( !vk.fboActive || r_ignorehwgamma->integer ) )
#else
		if ( !glConfig.deviceSupportsGamma )
#endif
		{
			int		i, c;
			byte	*p;

			p = (byte *)in;

			c = inwidth*inheight;
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_gammatable[p[0]];
				p[1] = s_gammatable[p[1]];
				p[2] = s_gammatable[p[2]];
			}
		}
	}
	else
	{
		int		i, c;
		byte	*p;

		p = (byte *)in;

		c = inwidth*inheight;

#ifdef USE_VULKAN
		if ( glConfig.deviceSupportsGamma || ( vk.fboActive && !r_ignorehwgamma->integer ) )
#else
		if ( glConfig.deviceSupportsGamma )
#endif
		{
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_intensitytable[p[0]];
				p[1] = s_intensitytable[p[1]];
				p[2] = s_intensitytable[p[2]];
			}
		}
		else
		{
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_gammatable[s_intensitytable[p[0]]];
				p[1] = s_gammatable[s_intensitytable[p[1]]];
				p[2] = s_gammatable[s_intensitytable[p[2]]];
			}
		}
	}
}

static void R_MipMap2( unsigned * const out, unsigned * const in, int inWidth, int inHeight ) {
	int			i, j, k;
	byte		*outpix;
	int			inWidthMask, inHeightMask;
	int			total;
	int			outWidth, outHeight;
	unsigned	*temp;

	outWidth = inWidth >> 1;
	outHeight = inHeight >> 1;

	if ( out == in )
		temp = ri.Hunk_AllocateTempMemory( outWidth * outHeight * 4 );
	else
		temp = out;

	inWidthMask = inWidth - 1;
	inHeightMask = inHeight - 1;

	for ( i = 0 ; i < outHeight ; i++ ) {
		for ( j = 0 ; j < outWidth ; j++ ) {
			outpix = (byte *) ( temp + i * outWidth + j );
			for ( k = 0 ; k < 4 ; k++ ) {
				total = 
					1 * ((byte *)&in[ ((i*2-1)&inHeightMask)*inWidth + ((j*2-1)&inWidthMask) ])[k] +
					2 * ((byte *)&in[ ((i*2-1)&inHeightMask)*inWidth + ((j*2)&inWidthMask) ])[k] +
					2 * ((byte *)&in[ ((i*2-1)&inHeightMask)*inWidth + ((j*2+1)&inWidthMask) ])[k] +
					1 * ((byte *)&in[ ((i*2-1)&inHeightMask)*inWidth + ((j*2+2)&inWidthMask) ])[k] +

					2 * ((byte *)&in[ ((i*2)&inHeightMask)*inWidth + ((j*2-1)&inWidthMask) ])[k] +
					4 * ((byte *)&in[ ((i*2)&inHeightMask)*inWidth + ((j*2)&inWidthMask) ])[k] +
					4 * ((byte *)&in[ ((i*2)&inHeightMask)*inWidth + ((j*2+1)&inWidthMask) ])[k] +
					2 * ((byte *)&in[ ((i*2)&inHeightMask)*inWidth + ((j*2+2)&inWidthMask) ])[k] +

					2 * ((byte *)&in[ ((i*2+1)&inHeightMask)*inWidth + ((j*2-1)&inWidthMask) ])[k] +
					4 * ((byte *)&in[ ((i*2+1)&inHeightMask)*inWidth + ((j*2)&inWidthMask) ])[k] +
					4 * ((byte *)&in[ ((i*2+1)&inHeightMask)*inWidth + ((j*2+1)&inWidthMask) ])[k] +
					2 * ((byte *)&in[ ((i*2+1)&inHeightMask)*inWidth + ((j*2+2)&inWidthMask) ])[k] +

					1 * ((byte *)&in[ ((i*2+2)&inHeightMask)*inWidth + ((j*2-1)&inWidthMask) ])[k] +
					2 * ((byte *)&in[ ((i*2+2)&inHeightMask)*inWidth + ((j*2)&inWidthMask) ])[k] +
					2 * ((byte *)&in[ ((i*2+2)&inHeightMask)*inWidth + ((j*2+1)&inWidthMask) ])[k] +
					1 * ((byte *)&in[ ((i*2+2)&inHeightMask)*inWidth + ((j*2+2)&inWidthMask) ])[k];
				outpix[k] = total / 36;
			}
		}
	}

	if ( out == in ) {
		Com_Memcpy( out, temp, outWidth * outHeight * 4 );
		ri.Hunk_FreeTempMemory( temp );
	}
}

static void R_MipMapUI( byte *out, const byte *in, int width, int height ) {
	const int outWidth = MAX( 1, width >> 1 );
	const int outHeight = MAX( 1, height >> 1 );
	const int stepX = width > 1 ? 4 : 0;
	const int stepY = height > 1 ? width * 4 : 0;
	int x, y, k, a, c;

	if ( in == NULL )
		return;

	for ( y = 0; y < outHeight; y++ ) {
		for ( x = 0; x < outWidth; x++, out += 4 ) {
			const byte *p = in + ( y * 2 * width + x * 2 ) * 4;
			const byte *q = p + stepX;
			const byte *r = p + stepY;
			const byte *s = r + stepX;

			a = p[3] + q[3] + r[3] + s[3];
			for ( k = 0; k < 3; k++ ) {
				c = p[k] * p[3] + q[k] * q[3] + r[k] * r[3] + s[k] * s[3];
				out[k] = a ? ( c + a / 2 ) / a : 0;
			}
			out[3] = ( a + 2 ) >> 2;
		}
	}
}

static void R_MipMap( byte *out, byte *in, int width, int height ) {
	int		i, j;
	int		row, skip;

	if ( in == NULL )
		return;

	if ( !r_simpleMipMaps->integer ) {
		R_MipMap2( (unsigned *)out, (unsigned *)in, width, height );
		return;
	}

	if ( width == 1 && height == 1 ) {
		return;
	}

	row = width * 4;
	skip = row + ( width & 1 ) * 4;
	width >>= 1;
	height >>= 1;

	if ( width == 0 || height == 0 ) {
		width += height;
		for (i=0 ; i<width ; i++, out+=4, in+=8 ) {
			out[0] = ( in[0] + in[4] )>>1;
			out[1] = ( in[1] + in[5] )>>1;
			out[2] = ( in[2] + in[6] )>>1;
			out[3] = ( in[3] + in[7] )>>1;
		}
		return;
	}

	for (i=0 ; i<height ; i++, in+=skip) {
		for (j=0 ; j<width ; j++, out+=4, in+=8) {
			out[0] = (in[0] + in[4] + in[row+0] + in[row+4])>>2;
			out[1] = (in[1] + in[5] + in[row+1] + in[row+5])>>2;
			out[2] = (in[2] + in[6] + in[row+2] + in[row+6])>>2;
			out[3] = (in[3] + in[7] + in[row+3] + in[row+7])>>2;
		}
	}
}

static void R_BlendOverTexture( byte *data, int pixelCount, int mipLevel ) {

	static const byte blendColors[][4] = {
		{255,0,0,128},
		{255,255,0,128},
		{0,255,0,128},
		{0,255,255,128},
		{0,0,255,128},
		{255,0,255,128}
	};

	const byte *blend;
	int		i;
	int		inverseAlpha;
	int		premult[3];

	if ( data == NULL )
		return;

	if ( mipLevel <= 0 )
		return;

	blend = blendColors[ ( mipLevel - 1 ) % ARRAY_LEN( blendColors ) ];

	inverseAlpha = 255 - blend[3];
	premult[0] = blend[0] * blend[3];
	premult[1] = blend[1] * blend[3];
	premult[2] = blend[2] * blend[3];

	for ( i = 0 ; i < pixelCount ; i++, data+=4 ) {
		data[0] = ( data[0] * inverseAlpha + premult[0] ) >> 9;
		data[1] = ( data[1] * inverseAlpha + premult[1] ) >> 9;
		data[2] = ( data[2] * inverseAlpha + premult[2] ) >> 9;
	}
}

static qboolean RawImage_HasAlpha( const byte *scan, const int numPixels )
{
	int i;

	if ( !scan )
		return qtrue;

	for ( i = 0; i < numPixels; i++ )
	{
		if ( scan[i*4 + 3] != 255 )
		{
			return qtrue;
		}
	}

	return qfalse;
}

#ifdef USE_VULKAN

typedef struct {
	byte *buffer;
	int buffer_size;
	int mip_levels;
	int base_level_width;
	int base_level_height;
	int width;
	int height;
} Image_Upload_Data;

static void *alloc_upload_memory( int width, int height, int bytes ) {
	if ( width * height <= 2048 * 2048 ) {
		return ri.Hunk_AllocateTempMemory( width * height * bytes );
	}
	return ri.Malloc( width * height * bytes );
}

static void free_upload_memory( void *memory, int width, int height ) {
	if ( width * height <= 2048 * 2048 ) {
		ri.Hunk_FreeTempMemory( memory );
	} else {
		ri.Free( memory );
	}
}

static void generate_image_upload_data( image_t *image, byte *data, Image_Upload_Data *upload_data ) {

	qboolean mipmap = (image->flags & IMGFLAG_MIPMAP) ? qtrue : qfalse;
	qboolean picmip = (image->flags & IMGFLAG_PICMIP) ? qtrue : qfalse;
	byte* resampled_buffer = NULL;
	int scaled_width, scaled_height;
	int width = image->width;
	int height = image->height;
	unsigned* scaled_buffer;
	int base_width, base_height;
	int mip_level_size;
	int miplevel;

	Com_Memset( upload_data, 0, sizeof( *upload_data ) );

	if ( ( image->flags & IMGFLAG_NOSCALE ) || !mipmap || textureNonPowerOfTwo ) {
		scaled_width = width;
		scaled_height = height;
	} else {
		for (scaled_width = 1 ; scaled_width < width ; scaled_width<<=1)
			;
		for (scaled_height = 1 ; scaled_height < height ; scaled_height<<=1)
			;

		if ( r_roundImagesDown->integer && scaled_width > width )
			scaled_width >>= 1;
		if ( r_roundImagesDown->integer && scaled_height > height )
			scaled_height >>= 1;
	}

	while ( scaled_width > glConfig.maxTextureSize
		|| scaled_height > glConfig.maxTextureSize ) {
		scaled_width >>= 1;
		scaled_height >>= 1;
	}

	upload_data->width = scaled_width;
	upload_data->height = scaled_height;
	upload_data->buffer = (byte*) alloc_upload_memory( scaled_width, scaled_height, 2 * 4 );
	if ( data == NULL ) {
		Com_Memset( upload_data->buffer, 0, 2 * 4 * scaled_width * scaled_height );
	}

	if ( ( scaled_width != width || scaled_height != height ) && data ) {
		resampled_buffer = (byte*) alloc_upload_memory( scaled_width, scaled_height, 4 );
		ResampleTexture ((unsigned*)data, width, height, (unsigned*)resampled_buffer, scaled_width, scaled_height);
		data = resampled_buffer;
	}

	width = scaled_width;
	height = scaled_height;

	if ( data == NULL ) {
		data = upload_data->buffer;
	} else {
		if ( image->flags & IMGFLAG_COLORSHIFT ) {
			byte *p = data;
			int i, n = width * height;
			for ( i = 0; i < n; i++, p+=4 ) {
				R_ColorShiftLightingBytes( p, p, qfalse );
			}
		}
	}

	if ( picmip && ( tr.mapLoading || r_nomip->integer == 0 ) ) {
		scaled_width >>= r_picmip->integer;
		scaled_height >>= r_picmip->integer;
	}

	if (scaled_width < 1) {
		scaled_width = 1;
	}
	if (scaled_height < 1) {
		scaled_height = 1;
	}

	upload_data->base_level_width = scaled_width;
	upload_data->base_level_height = scaled_height;

	if ( scaled_width == width && scaled_height == height && !mipmap ) {
		upload_data->mip_levels = 1;
		upload_data->buffer_size = scaled_width * scaled_height * 4;

		if ( data != NULL ) {
			Com_Memcpy( upload_data->buffer, data, upload_data->buffer_size );
		}

		if ( resampled_buffer != NULL ) {
			free_upload_memory( resampled_buffer, upload_data->width, upload_data->height );
		}

		return;
	}

	while (width > scaled_width || height > scaled_height) {
		R_MipMap(data, data, width, height);

		width >>= 1;
		if (width < 1) width = 1;

		height >>= 1;
		if (height < 1) height = 1; 
	}

	base_width = scaled_width;
	base_height = scaled_height;
	scaled_buffer = (unsigned int*) alloc_upload_memory( base_width, base_height, sizeof( unsigned ) );
	Com_Memcpy(scaled_buffer, data, scaled_width * scaled_height * 4);

	if ( !(image->flags & IMGFLAG_NOLIGHTSCALE ) ) {
		R_LightScaleTexture( (byte*)scaled_buffer, scaled_width, scaled_height, !mipmap );
	}

	miplevel = 0;
	mip_level_size = scaled_width * scaled_height * 4;

	Com_Memcpy(upload_data->buffer, scaled_buffer, mip_level_size);
	upload_data->buffer_size = mip_level_size;

	if ( mipmap ) {
		while (scaled_width > 1 && scaled_height > 1) {
			if ( image->flags & IMGFLAG_UI )
				R_MipMapUI((byte *)scaled_buffer, (byte *)scaled_buffer, scaled_width, scaled_height);
			else
				R_MipMap((byte *)scaled_buffer, (byte *)scaled_buffer, scaled_width, scaled_height);

			scaled_width >>= 1;
			if (scaled_width < 1) scaled_width = 1;

			scaled_height >>= 1;
			if (scaled_height < 1) scaled_height = 1;

			miplevel++;
			mip_level_size = scaled_width * scaled_height * 4;

			if ( r_colorMipLevels->integer ) {
				R_BlendOverTexture( (byte *)scaled_buffer, scaled_width * scaled_height, miplevel );
			}

			Com_Memcpy(&upload_data->buffer[upload_data->buffer_size], scaled_buffer, mip_level_size);
			upload_data->buffer_size += mip_level_size;
		}
	}

	upload_data->mip_levels = miplevel + 1;

	free_upload_memory( scaled_buffer, base_width, base_height );

	if ( resampled_buffer != NULL )
		free_upload_memory( resampled_buffer, upload_data->width, upload_data->height );
}

static void upload_vk_image( image_t *image, byte *pic ) {

	Image_Upload_Data upload_data;
	int w, h;

	generate_image_upload_data( image, pic, &upload_data );

	w = upload_data.base_level_width;
	h = upload_data.base_level_height;

	if ( r_texturebits->integer > 16 || r_texturebits->integer == 0 || ( image->flags & ( IMGFLAG_LIGHTMAP | IMGFLAG_UI ) ) ) {
		image->internalFormat = VK_FORMAT_R8G8B8A8_UNORM;
	} else {
		qboolean has_alpha = RawImage_HasAlpha( upload_data.buffer, w * h );
		image->internalFormat = has_alpha ? VK_FORMAT_B4G4R4A4_UNORM_PACK16 : VK_FORMAT_A1R5G5B5_UNORM_PACK16;
	}

	image->uploadWidth = w;
	image->uploadHeight = h;

	vk_create_image( image, w, h, upload_data.mip_levels );
	vk_upload_image_data( image, 0, 0, w, h, upload_data.mip_levels, upload_data.buffer, upload_data.buffer_size, qfalse );

	free_upload_memory( upload_data.buffer, upload_data.width, upload_data.height );
}

#else

static GLint RawImage_GetInternalFormat( const byte *scan, int numPixels, qboolean lightMap, qboolean allowCompression )
{
	GLint internalFormat;

	if ( lightMap )
		return GL_RGB;

	if ( RawImage_HasAlpha( scan, numPixels ) )
	{
		if ( r_texturebits->integer == 16 )
		{
			internalFormat = GL_RGBA4;
		}
		else if ( r_texturebits->integer == 32 )
		{
			internalFormat = GL_RGBA8;
		}
		else
		{
			internalFormat = GL_RGBA;
		}
	}
	else
	{
		if ( allowCompression && glConfig.textureCompression == TC_S3TC_ARB )
		{
			internalFormat = GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
		}
		else if ( allowCompression && glConfig.textureCompression == TC_S3TC )
		{
			internalFormat = GL_RGB4_S3TC;
		}
		else if ( r_texturebits->integer == 16 )
		{
			internalFormat = GL_RGB5;
		}
		else if ( r_texturebits->integer == 32 )
		{
			internalFormat = GL_RGB8;
		}
		else
		{
			internalFormat = GL_RGB;
		}
	}

	return internalFormat;
}

static void LoadTexture( int miplevel, int x, int y, int width, int height, const byte *data, qboolean subImage, image_t *image )
{
	if ( subImage )
		qglTexSubImage2D( GL_TEXTURE_2D, miplevel, x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, data );
	else
		qglTexImage2D( GL_TEXTURE_2D, miplevel, image->internalFormat, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data );
}

static void Upload32( byte *data, int x, int y, int width, int height, image_t *image, qboolean subImage )
{
	qboolean allowCompression = !(image->flags & IMGFLAG_NO_COMPRESSION);
	qboolean lightMap = image->flags & IMGFLAG_LIGHTMAP;
	qboolean mipmap = image->flags & IMGFLAG_MIPMAP;
	qboolean picmip = image->flags & IMGFLAG_PICMIP;
	byte		*resampledBuffer = NULL;
	int			scaled_width, scaled_height;

	if ( ( image->flags & IMGFLAG_NOSCALE ) || !mipmap || textureNonPowerOfTwo ) {
		scaled_width = width;
		scaled_height = height;
	} else {
		for (scaled_width = 1 ; scaled_width < width ; scaled_width<<=1)
			;
		for (scaled_height = 1 ; scaled_height < height ; scaled_height<<=1)
			;

		if ( r_roundImagesDown->integer && scaled_width > width )
			scaled_width >>= 1;
		if ( r_roundImagesDown->integer && scaled_height > height )
			scaled_height >>= 1;
	}

	while ( scaled_width > glConfig.maxTextureSize
		|| scaled_height > glConfig.maxTextureSize ) {
		scaled_width >>= 1;
		scaled_height >>= 1;
		x >>= 1;
		y >>= 1;
	}

	if ( scaled_width != width || scaled_height != height ) {
		if ( data ) {
			resampledBuffer = ri.Hunk_AllocateTempMemory( scaled_width * scaled_height * 4 );
			ResampleTexture( (unsigned*)data, width, height, (unsigned*)resampledBuffer, scaled_width, scaled_height );
			data = resampledBuffer;
		}
		width = scaled_width;
		height = scaled_height;
	}

	if ( image->flags & IMGFLAG_COLORSHIFT ) {
		byte *p = data;
		int i, n = width * height;
		for ( i = 0; i < n; i++, p+=4 ) {
			R_ColorShiftLightingBytes( p, p, qfalse );
		}
	}

	if ( picmip && ( tr.mapLoading || r_nomip->integer == 0 ) ) {
		scaled_width >>= r_picmip->integer & 31;
		scaled_height >>= r_picmip->integer & 31;
		x >>= r_picmip->integer & 31;
		y >>= r_picmip->integer & 31;
	}

	if (scaled_width < 1) {
		scaled_width = 1;
	}
	if (scaled_height < 1) {
		scaled_height = 1;
	}

	if ( !subImage ) {
		if ( image->internalFormat == 0 ) {
			image->internalFormat = RawImage_GetInternalFormat( data, width*height, lightMap, allowCompression );
		}
		image->uploadWidth = scaled_width;
		image->uploadHeight = scaled_height;
	}

	if ( ( scaled_width == width ) && ( scaled_height == height ) )
	{
		if ( !mipmap )
		{
			LoadTexture( 0, x, y, scaled_width, scaled_height, data, subImage, image );
			goto done;
		}
	}
	else
	{
		while ( width > scaled_width || height > scaled_height ) {
			R_MipMap( data, data, width, height );
			width = MAX( 1, width >> 1 );
			height = MAX( 1, height >> 1 );
		}
	}

	if ( !(image->flags & IMGFLAG_NOLIGHTSCALE) )
		R_LightScaleTexture( data, scaled_width, scaled_height, !mipmap );

	LoadTexture( 0, x, y, scaled_width, scaled_height, data, subImage, image );

	if ( mipmap )
	{
		int	miplevel = 0;
		while (scaled_width > 1 || scaled_height > 1)
		{
			R_MipMap( data, data, scaled_width, scaled_height );
			scaled_width = MAX( 1, scaled_width >> 1 );
			scaled_height = MAX( 1, scaled_height >> 1 );
			x >>= 1;
			y >>= 1;
			miplevel++;

			if ( r_colorMipLevels->integer ) {
				R_BlendOverTexture( data, scaled_width * scaled_height, miplevel );
			}

			LoadTexture( miplevel, x, y, scaled_width, scaled_height, data, subImage, image );
		}
	}
done:
	if ( resampledBuffer != NULL )
		ri.Hunk_FreeTempMemory( resampledBuffer );

	GL_CheckErrors();
}

void R_UploadSubImage( byte *data, int x, int y, int width, int height, image_t *image )
{
	if ( image )
	{
		GL_Bind( image );
		Upload32( data, x, y, width, height, image, qtrue );
	}
}
#endif

image_t *R_CreateImage( const char *name, const char *name2, byte *pic, int width, int height, imgFlags_t flags ) {
	image_t		*image;
	long		hash;
#ifndef USE_VULKAN
	GLint		glWrapClampMode;
	GLuint		currTexture;
	int			currTMU;
#endif
	int			namelen, namelen2;
	const char	*slash;

	R_SyncRenderThread();

	namelen = (int)strlen( name ) + 1;
	if ( namelen > MAX_QPATH ) {
		ri.Error( ERR_DROP, "R_CreateImage: \"%s\" is too long", name );
	}

	if ( name2 && Q_stricmp( name, name2 ) != 0 ) {
		name2 = ( slash = strrchr( name2, '/' ) ) != NULL ? slash + 1 : name2;
		namelen2 = (int)strlen( name2 ) + 1;
	} else {
		namelen2 = 0;
	}

	if ( tr.numImages == MAX_DRAWIMAGES ) {
		ri.Error( ERR_DROP, "R_CreateImage: MAX_DRAWIMAGES hit" );
	}

	image = ri.Hunk_Alloc( sizeof( *image ) + namelen + namelen2, h_low );
	image->imgName = (char *)( image + 1 );
	strcpy( image->imgName, name );
	if ( namelen2 ) {
		image->imgName2 = image->imgName + namelen;
		strcpy( image->imgName2, name2 );
	} else {
		image->imgName2 = image->imgName; 
	}

	hash = generateHashValue( name );
	image->next = hashTable[ hash ];
	hashTable[ hash ] = image;

	tr.images[ tr.numImages++ ] = image;

	image->flags = flags;
	image->width = width;
	image->height = height;

	if ( namelen > 6 && Q_stristr( image->imgName, "maps/" ) == image->imgName && Q_stristr( image->imgName + 6, "/lm_" ) != NULL ) {
		image->flags |= IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE;
	}

	if ( !Q_stricmpn( image->imgName, "webui/", 6 ) || !Q_stricmpn( image->imgName, "ui/qz/", 6 ) ) {
		image->flags = ( image->flags & ~IMGFLAG_PICMIP ) | IMGFLAG_UI | IMGFLAG_MIPMAP | IMGFLAG_NOSCALE |
			IMGFLAG_NOLIGHTSCALE | IMGFLAG_NO_COMPRESSION;
	}

#ifdef USE_VULKAN
	if ( flags & IMGFLAG_CLAMPTOBORDER )
		image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
	else if ( flags & IMGFLAG_CLAMPTOEDGE )
		image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	else
		image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_REPEAT;

	image->handle = VK_NULL_HANDLE;
	image->view = VK_NULL_HANDLE;
	image->descriptor = VK_NULL_HANDLE;

	upload_vk_image( image, pic );
#else
	if ( flags & IMGFLAG_RGB )
		image->internalFormat = GL_RGB;
	else
		image->internalFormat = 0;

	if ( flags & IMGFLAG_CLAMPTOBORDER )
		glWrapClampMode = GL_CLAMP_TO_BORDER;
	else if ( flags & IMGFLAG_CLAMPTOEDGE )
		glWrapClampMode = gl_clamp_mode;
	else
		glWrapClampMode = GL_REPEAT;

	currTMU = glState.currenttmu;
	currTexture = glState.currenttextures[ glState.currenttmu ];

	qglGenTextures( 1, &image->texnum );

	if ( qglActiveTextureARB && (flags & IMGFLAG_LIGHTMAP) ) {
		image->TMU = 1;
	} else {
		image->TMU = 0;
	}

	if ( qglActiveTextureARB ) {
		GL_SelectTexture( image->TMU );
	}

	GL_Bind( image );
	{
		int64_t uploadStart = ri.Microseconds();

		Upload32( pic, 0, 0, image->width, image->height, image, qfalse );
		r_imageUploadUs += ri.Microseconds() - uploadStart;
	}

	if ( image->flags & IMGFLAG_MIPMAP )
	{
		if ( textureFilterAnisotropic ) {
			qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, (GLint) maxAnisotropy );
		}

		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, gl_filter_min );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, gl_filter_max );
	}
	else
	{
		if ( textureFilterAnisotropic )
			qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 1 );

		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	}

	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, glWrapClampMode );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, glWrapClampMode );

	GL_SelectTexture( currTMU );
	glState.currenttextures[ glState.currenttmu ] = currTexture;
	qglBindTexture( GL_TEXTURE_2D, currTexture );

#endif
	return image;
}

typedef struct
{
	const char *ext;
	void (*ImageLoader)( const char *, unsigned char **, int *, int * );
} imageExtToLoaderMap_t;

static const imageExtToLoaderMap_t imageLoaders[] =
{
	{ "png",  R_LoadPNG },
	{ "tga",  R_LoadTGA },
	{ "jpg",  R_LoadJPG },
	{ "jpeg", R_LoadJPG },
	{ "pcx",  R_LoadPCX },
	{ "bmp",  R_LoadBMP }
};

static const int numImageLoaders = ARRAY_LEN( imageLoaders );

static const char *R_LoadImage( const char *name, byte **pic, int *width, int *height )
{
	static char localName[ MAX_QPATH ];
	const char *altName, *ext;
	int orgLoader = -1;
	int i;

	*pic = NULL;
	*width = 0;
	*height = 0;

	Q_strncpyz( localName, name, sizeof( localName ) );

	ext = COM_GetExtension( localName );
	if ( *ext )
	{
		for ( i = 0; i < numImageLoaders; i++ )
		{
			if ( !Q_stricmp( ext, imageLoaders[ i ].ext ) )
			{
				imageLoaders[ i ].ImageLoader( localName, pic, width, height );
				break;
			}
		}

		if ( i < numImageLoaders )
		{
			if ( *pic == NULL )
			{
				orgLoader = i;
				COM_StripExtension( name, localName, MAX_QPATH );
			}
			else
			{
				return localName;
			}
		}
	}

	for ( i = 0; i < numImageLoaders; i++ )
	{
		if ( i == orgLoader )
			continue;

		altName = va( "%s.%s", localName, imageLoaders[ i ].ext );

		imageLoaders[ i ].ImageLoader( altName, pic, width, height );

		if ( *pic )
		{
#if 0
			if ( orgNameFailed )
			{
				ri.Printf( PRINT_DEVELOPER, S_COLOR_YELLOW "WARNING: %s not present, using %s instead\n",
						name, altName );
			}
#endif
			Q_strncpyz( localName, altName, sizeof( localName ) );
			break;
		}
	}

	return localName;
}

void R_ImageLoadStatsReset( void ) {
	r_shaderFindUs = r_shaderCachedUs = 0;
	r_shaderFindCount = r_shaderCachedCount = 0;
	r_imageDecodeUs = 0;
	r_imageUploadUs = 0;
	r_imageReadUs = 0;
	r_imageCount = 0;
}

void R_ImageLoadStatsReport( void ) {
	if ( !r_imageCount ) {
		return;
	}
	ri.Printf( PRINT_DEVELOPER, "shaders: %i asked, %.2f s of which %.2f s is their images\n",
		r_shaderFindCount, r_shaderFindUs / 1000000.0f,
		( r_imageDecodeUs + r_imageUploadUs ) / 1000000.0f );
	ri.Printf( PRINT_DEVELOPER, "  %i were already loaded and cost %.2f s just to look up\n",
		r_shaderCachedCount, r_shaderCachedUs / 1000000.0f );
	ri.Printf( PRINT_DEVELOPER, "images: %i loaded, %.2f s reading, %.2f s decoding, %.2f s uploading\n",
		r_imageCount, r_imageReadUs / 1000000.0f,
		( r_imageDecodeUs - r_imageReadUs ) / 1000000.0f, r_imageUploadUs / 1000000.0f );
}

#define R_PREFETCH_MAX		2048
#define R_PREFETCH_AHEAD	16

typedef enum { PF_EMPTY, PF_WORKING, PF_READY, PF_FAILED } prefetchState_t;

typedef struct {
	char			name[MAX_QPATH];
	void			*file;
	int				fileLen;
	byte			*pixels;
	int				width, height;
	Q_ATOMIC int	state;
} prefetchEntry_t;

static prefetchEntry_t	r_prefetch[R_PREFETCH_MAX];
static int				r_prefetchCount;
static int				r_prefetchNext;
static int				r_prefetchTaken;
static qboolean			r_prefetchOn;
static int				r_prefetchHits, r_prefetchMisses;
static int64_t			r_prefetchWaitUs;

static char				r_loadedNames[R_PREFETCH_MAX][MAX_QPATH];
static int				r_loadedCount;
static char				r_prefetchList[MAX_QPATH];

static void R_PrefetchFile( const char *list, char *out, int size ) {
	char base[MAX_QPATH];

	COM_StripExtension( list, base, sizeof( base ) );
	Com_sprintf( out, size, "prefetch/%s.txt", COM_SkipPath( base ) );
}

static qboolean R_PrefetchSameName( const char *wanted, const char *entry ) {
	char a[MAX_QPATH], b[MAX_QPATH];

	COM_StripExtension( wanted, a, sizeof( a ) );
	COM_StripExtension( entry, b, sizeof( b ) );
	return !Q_stricmp( a, b ) ? qtrue : qfalse;
}

static void R_PrefetchDecode( void *data ) {
	prefetchEntry_t *entry = (prefetchEntry_t *)data;
	byte *pixels = NULL;
	int width = 0, height = 0;

	if ( !Q_stricmp( COM_GetExtension( entry->name ), "png" ) ) {
		R_DecodePNG( (byte *)entry->file, entry->fileLen, entry->name, &pixels, &width, &height );
	} else if ( !Q_stricmp( COM_GetExtension( entry->name ), "tga" ) ) {
		R_DecodeTGA( (byte *)entry->file, entry->fileLen, entry->name, &pixels, &width, &height, malloc, free, qtrue );
	} else {
		R_DecodeJPG( (byte *)entry->file, entry->fileLen, &pixels, &width, &height, malloc, qtrue );
	}
	entry->pixels = pixels;
	entry->width = width;
	entry->height = height;
	entry->state = pixels ? PF_READY : PF_FAILED;
}

static void R_PrefetchPump( void ) {
	while ( r_prefetchNext < r_prefetchCount && r_prefetchNext - r_prefetchTaken < R_PREFETCH_AHEAD ) {
		prefetchEntry_t *entry = &r_prefetch[r_prefetchNext++];
		void *buffer = NULL;
		int len = ri.FS_ReadFile( entry->name, &buffer );

		if ( len <= 0 || !buffer ) {
			if ( buffer ) {
				ri.FS_FreeFile( buffer );
			}
			entry->state = PF_FAILED;
			continue;
		}
		entry->file = malloc( len );
		if ( entry->file ) {
			Com_Memcpy( entry->file, buffer, len );
		}
		ri.FS_FreeFile( buffer );
		if ( !entry->file ) {
			entry->state = PF_FAILED;
			continue;
		}
		entry->fileLen = len;
		entry->state = PF_WORKING;
		ri.JobsSubmit( R_PrefetchDecode, entry );
	}
}

static void R_PrefetchRelease( prefetchEntry_t *entry ) {
	if ( entry->file ) {
		free( entry->file );
		entry->file = NULL;
	}
	if ( entry->pixels ) {
		free( entry->pixels );
		entry->pixels = NULL;
	}
	entry->state = PF_EMPTY;
	while ( r_prefetchTaken < r_prefetchNext && r_prefetch[r_prefetchTaken].state == PF_EMPTY ) {
		r_prefetchTaken++;
	}
}

static qboolean R_PrefetchTake( const char *name, byte **pic, int *width, int *height, const char **localName ) {
	static char	takenName[MAX_QPATH];
	int			i;

	if ( !r_prefetchOn ) {
		return qfalse;
	}
	R_PrefetchPump();

	for ( i = r_prefetchTaken; i < r_prefetchNext; i++ ) {
		prefetchEntry_t *entry = &r_prefetch[i];
		int bytes;

		if ( entry->state == PF_EMPTY || !R_PrefetchSameName( name, entry->name ) ) {
			continue;
		}
		if ( entry->state == PF_WORKING ) {
			int64_t waitStart = ri.Microseconds();

			while ( entry->state == PF_WORKING ) {
				ri.ThreadYield();
			}
			r_prefetchWaitUs += ri.Microseconds() - waitStart;
		}
		if ( entry->state != PF_READY ) {
			R_PrefetchRelease( entry );
			return qfalse;
		}
		bytes = entry->width * entry->height * 4;
		Q_strncpyz( r_lastImageName, entry->name, sizeof( r_lastImageName ) );
		Q_strncpyz( takenName, entry->name, sizeof( takenName ) );
		*localName = takenName;
		r_prefetchHits++;
		*pic = (byte *)ri.Malloc( bytes );
		Com_Memcpy( *pic, entry->pixels, bytes );
		*width = entry->width;
		*height = entry->height;
		R_PrefetchRelease( entry );
		R_PrefetchPump();
		return qtrue;
	}
	r_prefetchMisses++;
	return qfalse;
}

#define R_SIDE_MAX			32
#define R_SIDE_EXPIRE_MSEC	180000

static prefetchEntry_t	r_side[R_SIDE_MAX];
static int				r_sideTime[R_SIDE_MAX];

static qboolean R_ImageLoaded( const char *name ) {
	char	stripped[MAX_QPATH];
	image_t	*image;
	int		hash;

	COM_StripExtension( name, stripped, sizeof( stripped ) );
	hash = generateHashValue( name );
	for ( image = hashTable[ hash ]; image; image = image->next ) {
		if ( !Q_stricmp( name, image->imgName ) || !Q_stricmp( stripped, image->imgName ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

static void R_SideFree( prefetchEntry_t *entry ) {
	while ( entry->state == PF_WORKING ) {
		ri.ThreadYield();
	}
	if ( entry->file ) {
		free( entry->file );
		entry->file = NULL;
	}
	if ( entry->pixels ) {
		free( entry->pixels );
		entry->pixels = NULL;
	}
	entry->name[0] = '\0';
	entry->state = PF_EMPTY;
}

void R_SideClear( void ) {
	int i;

	for ( i = 0; i < R_SIDE_MAX; i++ ) {
		if ( r_side[i].name[0] || r_side[i].state != PF_EMPTY ) {
			R_SideFree( &r_side[i] );
		}
	}
}

static void R_SideQueue( const char *name ) {
	int i, slot = -1;
	int now = ri.Milliseconds();

	if ( !name[0] || R_ImageLoaded( name ) ) {
		return;
	}
	for ( i = 0; i < R_SIDE_MAX; i++ ) {
		prefetchEntry_t *entry = &r_side[i];

		if ( entry->name[0] ) {
			if ( R_PrefetchSameName( name, entry->name ) ) {
				return;
			}
			if ( ( now - r_sideTime[i] > R_SIDE_EXPIRE_MSEC || now < r_sideTime[i] ) && entry->state != PF_WORKING ) {
				R_SideFree( entry );
			}
		}
		if ( !entry->name[0] && slot < 0 ) {
			slot = i;
		}
	}
	if ( slot < 0 ) {
		return;
	}
	Q_strncpyz( r_side[slot].name, name, MAX_QPATH );
	r_side[slot].state = PF_EMPTY;
	r_sideTime[slot] = now;
}

static qboolean R_SideRead( prefetchEntry_t *entry ) {
	char		base[MAX_QPATH];
	const char	*ext, *candidate;
	void		*buffer = NULL;
	int			i, known = -1, len = 0;

	Q_strncpyz( base, entry->name, sizeof( base ) );
	ext = COM_GetExtension( entry->name );
	if ( *ext ) {
		for ( i = 0; i < numImageLoaders; i++ ) {
			if ( !Q_stricmp( ext, imageLoaders[ i ].ext ) ) {
				known = i;
				break;
			}
		}
	}
	if ( known >= 0 ) {
		len = ri.FS_ReadFile( entry->name, &buffer );
		if ( len <= 0 || !buffer ) {
			if ( buffer ) {
				ri.FS_FreeFile( buffer );
				buffer = NULL;
			}
			COM_StripExtension( entry->name, base, sizeof( base ) );
		} else {
			candidate = entry->name;
		}
	}
	for ( i = 0; !buffer && i < numImageLoaders; i++ ) {
		if ( i == known ) {
			continue;
		}
		candidate = va( "%s.%s", base, imageLoaders[ i ].ext );
		len = ri.FS_ReadFile( candidate, &buffer );
		if ( len <= 0 || !buffer ) {
			if ( buffer ) {
				ri.FS_FreeFile( buffer );
			}
			buffer = NULL;
			continue;
		}
		Q_strncpyz( entry->name, candidate, MAX_QPATH );
	}
	if ( !buffer ) {
		return qfalse;
	}
	ext = COM_GetExtension( entry->name );
	if ( Q_stricmp( ext, "png" ) && Q_stricmp( ext, "tga" ) && Q_stricmp( ext, "jpg" ) && Q_stricmp( ext, "jpeg" ) ) {
		ri.FS_FreeFile( buffer );
		return qfalse;
	}
	entry->file = malloc( len );
	if ( !entry->file ) {
		ri.FS_FreeFile( buffer );
		return qfalse;
	}
	Com_Memcpy( entry->file, buffer, len );
	ri.FS_FreeFile( buffer );
	entry->fileLen = len;
	return qtrue;
}

void R_SidePump( void ) {
	int i;

	for ( i = 0; i < R_SIDE_MAX; i++ ) {
		prefetchEntry_t *entry = &r_side[i];

		if ( !entry->name[0] || entry->state != PF_EMPTY || entry->file ) {
			continue;
		}
		if ( !R_SideRead( entry ) ) {
			entry->state = PF_FAILED;
			return;
		}
		entry->state = PF_WORKING;
		ri.JobsSubmit( R_PrefetchDecode, entry );
		return;
	}
}

static qboolean R_SideTake( const char *name, byte **pic, int *width, int *height, const char **localName ) {
	static char	takenName[MAX_QPATH];
	int			i, bytes;

	for ( i = 0; i < R_SIDE_MAX; i++ ) {
		prefetchEntry_t *entry = &r_side[i];

		if ( !entry->name[0] || !R_PrefetchSameName( name, entry->name ) ) {
			continue;
		}
		while ( entry->state == PF_WORKING ) {
			ri.ThreadYield();
		}
		if ( entry->state != PF_READY ) {
			R_SideFree( entry );
			return qfalse;
		}
		bytes = entry->width * entry->height * 4;
		Q_strncpyz( r_lastImageName, entry->name, sizeof( r_lastImageName ) );
		Q_strncpyz( takenName, entry->name, sizeof( takenName ) );
		*localName = takenName;
		*pic = (byte *)ri.Malloc( bytes );
		Com_Memcpy( *pic, entry->pixels, bytes );
		*width = entry->width;
		*height = entry->height;
		R_SideFree( entry );
		return qtrue;
	}
	return qfalse;
}

void R_PrefetchStart( const char *listName ) {
	char	fileName[MAX_QPATH];
	char	*text;
	char	*line;
	int		len;

	R_PrefetchFinish();
	R_SideClear();

	r_prefetchCount = r_prefetchNext = r_prefetchTaken = 0;
	r_prefetchHits = r_prefetchMisses = 0;
	r_prefetchWaitUs = 0;
	r_loadedCount = 0;
	r_prefetchOn = qfalse;
	Q_strncpyz( r_prefetchList, listName, sizeof( r_prefetchList ) );

	if ( !ri.JobWorkers() || !r_prefetchTextures || !r_prefetchTextures->integer ) {
		return;
	}
	R_PrefetchFile( listName, fileName, sizeof( fileName ) );
	len = ri.FS_ReadCacheFile( fileName, (void **)&text );
	if ( len <= 0 || !text ) {
		return;
	}
	for ( line = strtok( text, "\r\n" ); line && r_prefetchCount < R_PREFETCH_MAX; line = strtok( NULL, "\r\n" ) ) {
		if ( *line ) {
			Q_strncpyz( r_prefetch[r_prefetchCount].name, line, MAX_QPATH );
			r_prefetch[r_prefetchCount].state = PF_EMPTY;
			r_prefetchCount++;
		}
	}
	ri.FS_FreeFile( text );

	if ( r_prefetchCount ) {
		r_prefetchOn = qtrue;
		R_PrefetchPump();
	}
}

static void R_PrefetchRecord( void ) {
	if ( r_loadedCount < R_PREFETCH_MAX && r_lastImageName[0] ) {
		Q_strncpyz( r_loadedNames[r_loadedCount++], r_lastImageName, MAX_QPATH );
	}
	r_lastImageName[0] = '\0';
}

void R_PrefetchDrop( void ) {
	while ( r_prefetchTaken < r_prefetchNext ) {
		prefetchEntry_t *entry = &r_prefetch[r_prefetchTaken];

		while ( entry->state == PF_WORKING ) {
			ri.ThreadYield();
		}
		R_PrefetchRelease( entry );
	}
	r_prefetchOn = qfalse;
}

void R_PrefetchFinish( void ) {
	char	fileName[MAX_QPATH];
	char	*text;
	int		size = 0;
	int		i;

	if ( r_prefetchCount || r_prefetchHits ) {
		ri.Printf( PRINT_DEVELOPER, "prefetch: %i ready, %i not listed, %i listed, %.2f s waiting\n",
			r_prefetchHits, r_prefetchMisses, r_prefetchCount, r_prefetchWaitUs / 1000000.0f );
	}

	R_PrefetchDrop();

	if ( !r_loadedCount || !r_prefetchList[0] || !r_prefetchTextures || !r_prefetchTextures->integer ) {
		return;
	}
	for ( i = 0; i < r_loadedCount; i++ ) {
		size += (int)strlen( r_loadedNames[i] ) + 1;
	}
	text = (char *)ri.Malloc( size + 1 );
	text[0] = '\0';
	for ( i = 0; i < r_loadedCount; i++ ) {
		Q_strcat( text, size + 1, r_loadedNames[i] );
		Q_strcat( text, size + 1, "\n" );
	}
	R_PrefetchFile( r_prefetchList, fileName, sizeof( fileName ) );
	ri.FS_WriteCacheFile( fileName, text, (int)strlen( text ) );
	ri.Free( text );
	r_loadedCount = 0;
	r_prefetchList[0] = '\0';
}

image_t	*R_FindImageFile( const char *name, imgFlags_t flags )
{
	image_t	*image;
	const char *localName;
	const char *blur, *grey;
	char	strippedName[ MAX_QPATH ];
	char	baseName[ MAX_QPATH ];
	int		width, height;
	byte	*pic;
	int		hash;

	if ( !name ) {
		return NULL;
	}

	hash = generateHashValue( name );

	for ( image = hashTable[ hash ]; image; image = image->next ) {
		if ( !Q_stricmp( name, image->imgName ) ) {
			if ( strcmp( name, "*white" ) ) {
				if ( image->flags != flags ) {
					ri.Printf( PRINT_DEVELOPER, "WARNING: reused image %s with mixed flags (%i vs %i)\n", name, image->flags, flags );
				}
			}
			return image;
		}
	}

	if ( strrchr( name, '.' ) > name ) {
		COM_StripExtension( name, strippedName, sizeof( strippedName ) );
		for ( image = hashTable[ hash ]; image; image = image->next ) {
			if ( !Q_stricmp( strippedName, image->imgName ) ) {
					if ( image->flags != flags ) {
						ri.Printf( PRINT_DEVELOPER, "WARNING: reused image %s with mixed flags (%i vs %i)\n", strippedName, image->flags, flags );
					}
				return image;
			}
		}
	}

	blur = strstr( name, "@blur" );
	grey = strstr( name, "@grey" );
	{
		int64_t start = ri.Microseconds();

		if ( blur || grey ) {
			Q_strncpyz( baseName, name, MIN( (int)sizeof( baseName ), (int)( ( blur ? blur : grey ) - name ) + 1 ) );
			localName = R_LoadImage( baseName, &pic, &width, &height );
		} else if ( !R_PrefetchTake( name, &pic, &width, &height, &localName ) && !R_SideTake( name, &pic, &width, &height, &localName ) ) {
			localName = R_LoadImage( name, &pic, &width, &height );
		}
		r_imageDecodeUs += ri.Microseconds() - start;
	}
	if ( pic == NULL ) {
		return NULL;
	}
	if ( blur ) {
		R_BlurImage( pic, &width, &height );
		r_lastImageName[0] = '\0';
	}
	if ( grey ) {
		R_GreyImage( pic, width, height );
		r_lastImageName[0] = '\0';
	}
	if ( R_RoundCrosshair( name, &pic, &width, &height ) ) {
		flags = ( flags & ~IMGFLAG_PICMIP ) | IMGFLAG_UI | IMGFLAG_MIPMAP | IMGFLAG_NOSCALE | IMGFLAG_NO_COMPRESSION;
	}
	if ( r_hdIcons->integer && !blur && R_IsIcon( name ) && R_SharpenIcon( &pic, &width, &height ) ) {
		flags = ( flags & ~IMGFLAG_PICMIP ) | IMGFLAG_UI | IMGFLAG_MIPMAP | IMGFLAG_NOSCALE | IMGFLAG_NO_COMPRESSION;
	}
	R_PrefetchRecord();
	r_imageCount++;

	if ( tr.mapLoading && r_mapGreyScale->value > 0 ) {
		byte *img;
		int i;
		for ( i = 0, img = pic; i < width * height; i++, img += 4 ) {
			if ( r_mapGreyScale->integer ) {
				byte luma = LUMA( img[0], img[1], img[2] );
				img[0] = luma;
				img[1] = luma;
				img[2] = luma;
			} else {
				float luma = LUMA( img[0], img[1], img[2] );
				img[0] = LERP( img[0], luma, r_mapGreyScale->value );
				img[1] = LERP( img[1], luma, r_mapGreyScale->value );
				img[2] = LERP( img[2], luma, r_mapGreyScale->value );
			}
		}
	}

	image = R_CreateImage( name, localName, pic, width, height, flags );
	ri.Free( pic );
	return image;
}

#define	DLIGHT_SIZE	16
static void R_CreateDlightImage( void ) {
	int		x,y;
	byte	data[DLIGHT_SIZE][DLIGHT_SIZE][4];
	int		b;

	for (x=0 ; x<DLIGHT_SIZE ; x++) {
		for (y=0 ; y<DLIGHT_SIZE ; y++) {
			float	d;

			d = ( DLIGHT_SIZE/2 - 0.5f - x ) * ( DLIGHT_SIZE/2 - 0.5f - x ) +
				( DLIGHT_SIZE/2 - 0.5f - y ) * ( DLIGHT_SIZE/2 - 0.5f - y );
			b = 4000 / d;
			if (b > 255) {
				b = 255;
			} else if ( b < 75 ) {
				b = 0;
			}
			data[y][x][0] = 
			data[y][x][1] = 
			data[y][x][2] = b;
			data[y][x][3] = 255;
		}
	}
	tr.dlightImage = R_CreateImage( "*dlight", NULL, (byte*)data, DLIGHT_SIZE, DLIGHT_SIZE, IMGFLAG_CLAMPTOEDGE );
}

void R_InitFogTable( void ) {
	int		i;
	float	d;
	float	exp;

	exp = 0.5;

	for ( i = 0 ; i < FOG_TABLE_SIZE ; i++ ) {
		d = powf( (float)i/(FOG_TABLE_SIZE-1), exp );

		tr.fogTable[i] = d;
	}
}

float R_FogFactor( float s, float t ) {
	float	d;

	s -= 1.0/512;
	if ( s < 0 ) {
		return 0;
	}
	if ( t < 1.0/32 ) {
		return 0;
	}
	if ( t < 31.0/32 ) {
		s *= (t - 1.0f/32.0f) / (30.0f/32.0f);
	}

	s *= 8;

	if ( s > 1.0 ) {
		s = 1.0;
	}

	d = tr.fogTable[ (uint32_t)(s * (FOG_TABLE_SIZE-1)) ];

	return d;
}

#define	FOG_S	256
#define	FOG_T	32
static void R_CreateFogImage( void ) {
	int		x,y;
	byte	*data;
	float	d;

	data = ri.Hunk_AllocateTempMemory( FOG_S * FOG_T * 4 );

	for (x=0 ; x<FOG_S ; x++) {
		for (y=0 ; y<FOG_T ; y++) {
			d = R_FogFactor( ( x + 0.5f ) / FOG_S, ( y + 0.5f ) / FOG_T );

			data[(y*FOG_S+x)*4+0] = 
			data[(y*FOG_S+x)*4+1] = 
			data[(y*FOG_S+x)*4+2] = 255;
			data[(y*FOG_S+x)*4+3] = 255*d;
		}
	}
	tr.fogImage = R_CreateImage( "*fog", NULL, data, FOG_S, FOG_T, IMGFLAG_CLAMPTOEDGE );
	ri.Hunk_FreeTempMemory( data );
}

static int Hex( char c )
{
	if ( c >= '0' && c <= '9' ) {
		return c - '0';
	}
	if ( c >= 'A' && c <= 'F' ) {
		return 10 + c - 'A';
	}
	if ( c >= 'a' && c <= 'f' ) {
		return 10 + c - 'a';
	}

	return -1;
}

#define	DEFAULT_SIZE 16
static qboolean R_BuildDefaultImage( const char *format ) {
	byte data[DEFAULT_SIZE][DEFAULT_SIZE][4];
	byte color[4];
	int i, len, hex[6];
	int x, y;

	if ( *format++ != '#' ) {
		return qfalse;
	}

	len = (int)strlen( format );
	if ( len <= 0 || len > 6 ) {
		return qfalse;
	}

	for ( i = 0; i < len; i++ ) {
		hex[i] = Hex( format[i] );
		if ( hex[i] == -1 ) {
			return qfalse;
		}
	}

	switch ( len ) {
		case 3:
			color[0] = hex[0] << 4 | hex[0];
			color[1] = hex[1] << 4 | hex[1];
			color[2] = hex[2] << 4 | hex[2];
			color[3] = 255;
			break;
		case 6:
			color[0] = hex[0] << 4 | hex[1];
			color[1] = hex[2] << 4 | hex[3];
			color[2] = hex[4] << 4 | hex[5];
			color[3] = 255;
			break;
		default:
			return qfalse;
	}

	for ( y = 0; y < DEFAULT_SIZE; y++ ) {
		for ( x = 0; x < DEFAULT_SIZE; x++ ) {
			data[x][y][0] = color[0];
			data[x][y][1] = color[1];
			data[x][y][2] = color[2];
			data[x][y][3] = color[3];
		}
	}

	tr.defaultImage = R_CreateImage( "*default", NULL, (byte *)data, DEFAULT_SIZE, DEFAULT_SIZE, IMGFLAG_MIPMAP );

	return qtrue;
}

static void R_CreateDefaultImage( void ) {
	int		x;
	byte	data[DEFAULT_SIZE][DEFAULT_SIZE][4];

	if ( r_defaultImage->string[0] )
	{
		if ( R_BuildDefaultImage( r_defaultImage->string ) )
			return;
		tr.defaultImage = R_FindImageFile( r_defaultImage->string, IMGFLAG_MIPMAP | IMGFLAG_PICMIP );
		if ( tr.defaultImage )
			return;
	}

	Com_Memset( data, 32, sizeof( data ) );
	for ( x = 0 ; x < DEFAULT_SIZE ; x++ ) {
		data[0][x][0] =
		data[0][x][1] =
		data[0][x][2] =
		data[0][x][3] = 255;

		data[x][0][0] =
		data[x][0][1] =
		data[x][0][2] =
		data[x][0][3] = 255;

		data[DEFAULT_SIZE-1][x][0] =
		data[DEFAULT_SIZE-1][x][1] =
		data[DEFAULT_SIZE-1][x][2] =
		data[DEFAULT_SIZE-1][x][3] = 255;

		data[x][DEFAULT_SIZE-1][0] =
		data[x][DEFAULT_SIZE-1][1] =
		data[x][DEFAULT_SIZE-1][2] =
		data[x][DEFAULT_SIZE-1][3] = 255;
	}

	tr.defaultImage = R_CreateImage( "*default", NULL, (byte *)data, DEFAULT_SIZE, DEFAULT_SIZE, IMGFLAG_MIPMAP );
}

static void R_CreateBuiltinImages( void ) {
	int		x,y;
	byte	data[DEFAULT_SIZE][DEFAULT_SIZE][4];

	R_CreateDefaultImage();

	Com_Memset( data, 0, sizeof( data ) );
	tr.blackImage = R_CreateImage( "*black", NULL, (byte *)data, 8, 8, IMGFLAG_NONE );

	Com_Memset( data, 255, sizeof( data ) );
	tr.whiteImage = R_CreateImage( "*white", NULL, (byte *)data, 8, 8, IMGFLAG_NONE );

	for (x=0 ; x<DEFAULT_SIZE ; x++) {
		for (y=0 ; y<DEFAULT_SIZE ; y++) {
			data[y][x][0] = 
			data[y][x][1] = 
			data[y][x][2] = tr.identityLightByte;
			data[y][x][3] = 255;
		}
	}

	tr.identityLightImage = R_CreateImage( "*identityLight", NULL, (byte *)data, 8, 8, IMGFLAG_NONE );

	R_CreateDlightImage();
	R_CreateFogImage();
}

void R_SetColorMappings( void ) {
	int		i, j;
	float	g;
	int		inf;
	qboolean postGamma;

	if ( !tr.inited ) {
		return;
	}

	postGamma = ( r_colorCorrectActive->integer || vk.fboActive ) ? qtrue : qfalse;

	tr.overbrightBits = r_overBrightBits->integer;

	if ( ( !postGamma && ( !glConfig.deviceSupportsGamma || !glConfig.isFullscreen ) ) || ( !r_colorCorrectActive->integer && r_ignorehwgamma->integer ) ) {
		tr.overbrightBits = 0;
	}

	if ( glConfig.colorBits > 16 ) {
		if ( tr.overbrightBits > 2 ) {
			tr.overbrightBits = 2;
		}
	} else {
		if ( tr.overbrightBits > 1 ) {
			tr.overbrightBits = 1;
		}
	}
	if ( tr.overbrightBits < 0 ) {
		tr.overbrightBits = 0;
	}

	tr.identityLight = 1.0f / ( 1 << tr.overbrightBits );
	tr.identityLightByte = 255 * tr.identityLight;

	if ( r_intensity->value <= 1.0f ) {
		ri.Cvar_Set( "r_intensity", "1" );
	}

	if ( r_gamma->value < 0.5f ) {
		ri.Cvar_Set( "r_gamma", "0.5" );
	} else if ( r_gamma->value > 3.0f ) {
		ri.Cvar_Set( "r_gamma", "3.0" );
	}

	g = r_gamma->value;

	for ( i = 0; i < ARRAY_LEN( s_gammatable ); i++ ) {
		if ( g == 1.0f ) {
			inf = i;
		} else {
			inf = 255 * powf( i/255.0f, 1.0f / g ) + 0.5f;
		}
		inf <<= tr.overbrightBits;
		if (inf < 0) {
			inf = 0;
		}
		if (inf > 255) {
			inf = 255;
		}
		s_gammatable[i] = inf;
	}

	for ( i = 0; i < ARRAY_LEN( s_intensitytable ); i++ ) {
		j = i * r_intensity->value;
		if ( j > 255 ) {
			j = 255;
		}
		s_intensitytable[i] = j;
	}

	if ( gls.deviceSupportsGamma ) {
		if ( postGamma ) {
			GLimp_SetGamma( s_gammatable_linear, s_gammatable_linear, s_gammatable_linear );
		} else {
			GLimp_SetGamma( s_gammatable, s_gammatable, s_gammatable );
		}
	}
}

void R_InitImages( void ) {

#ifdef USE_VULKAN
	int i;

	for ( i = 0; i < 256; i++ )
		s_gammatable_linear[i] = (unsigned char)i;
#endif

	Com_Memset( hashTable, 0, sizeof( hashTable ) );

	R_SetColorMappings();

	R_CreateBuiltinImages();

#ifdef USE_VULKAN
	vk_update_post_process_pipelines();
#endif
}

void R_DeleteTextures( void ) {
	int i;

	if ( tr.numImages == 0 ) {
		return;
	}

#ifdef USE_VULKAN
	vk_wait_idle();

	for ( i = 0; i < tr.numImages; i++ ) {
		image_t *img = tr.images[ i ];
		vk_destroy_image_resources( &img->handle, &img->view );

	}
#else
	for ( i = 0; i < tr.numImages; i++ ) {
		image_t *img = tr.images[ i ];
		qglDeleteTextures( 1, &img->texnum );
	}

	if ( qglActiveTextureARB ) {
		for ( i = glConfig.numTextureUnits - 1; i >= 0; i-- ) {
			qglActiveTextureARB( GL_TEXTURE0_ARB + i );
			qglBindTexture( GL_TEXTURE_2D, 0 );
		}
	} else {
		qglBindTexture( GL_TEXTURE_2D, 0 );
	}
#endif

	Com_Memset( tr.images, 0, sizeof( tr.images ) );
	Com_Memset( tr.scratchImage, 0, sizeof( tr.scratchImage ) );
	tr.numImages = 0;

	Com_Memset( glState.currenttextures, 0, sizeof( glState.currenttextures ) );
}

static char *CommaParse( const char **data_p ) {
	int c, len;
	const char *data;
	static char com_token[ MAX_TOKEN_CHARS ];

	data = *data_p;
	com_token[0] = '\0';

	if ( !data ) {
		*data_p = NULL;
		return com_token;
	}

	len = 0;

	while ( 1 ) {
		while ( (c = *data) <= ' ' ) {
			if ( c == '\0' ) {
				break;
			}
			data++;
		}

		c = *data;

		if ( c == '/' && data[1] == '/' )
		{
			data += 2;
			while ( *data && *data != '\n' ) {
				data++;
			}
		}
		else if ( c == '/' && data[1] == '*' ) 
		{
			data += 2;
			while ( *data && ( *data != '*' || data[1] != '/' ) ) 
			{
				data++;
			}
			if ( *data ) 
			{
				data += 2;
			}
		}
		else
		{
			break;
		}
	}

	if ( c == '\0' ) {
		return "";
	}

	if ( c == '\"' )
	{
		data++;
		while (1)
		{
			c = *data;
			if ( c == '\"' || c == '\0' )
			{
				if ( c == '\"' )
					data++;
				com_token[ len ] = '\0';
				*data_p = data;
				return com_token;
			}
			data++;
			if ( len < MAX_TOKEN_CHARS-1 )
			{
				com_token[ len ] = c;
				len++;
			}
		}
	}

	do
	{
		if ( len < MAX_TOKEN_CHARS-1 )
		{
			com_token[ len ] = c;
			len++;
		}
		data++;
		c = *data;
	} while ( c > ' ' && c != ',' );

	com_token[ len ] = '\0';

	*data_p = data;
	return com_token;
}

qhandle_t RE_RegisterSkin( const char *name ) {
	skinSurface_t parseSurfaces[MAX_SKIN_SURFACES];
	qhandle_t	hSkin;
	skin_t		*skin;
	skinSurface_t	*surf;
	union {
		char *c;
		void *v;
	} text;
	const char	*text_p;
	const char	*token;
	char		surfName[MAX_QPATH];
	int			totalSurfaces;

	if ( !name || !name[0] ) {
		ri.Printf( PRINT_DEVELOPER, "Empty name passed to RE_RegisterSkin\n" );
		return 0;
	}

	if ( strlen( name ) >= MAX_QPATH ) {
		ri.Printf( PRINT_DEVELOPER, "Skin name exceeds MAX_QPATH\n" );
		return 0;
	}

	for ( hSkin = 1; hSkin < tr.numSkins ; hSkin++ ) {
		skin = tr.skins[hSkin];
		if ( !Q_stricmp( skin->name, name ) ) {
			if( skin->numSurfaces == 0 ) {
				return 0;
			}
			return hSkin;
		}
	}

	if ( tr.numSkins == MAX_SKINS ) {
		ri.Printf( PRINT_WARNING, "WARNING: RE_RegisterSkin( '%s' ) MAX_SKINS hit\n", name );
		return 0;
	}
	tr.numSkins++;
	skin = ri.Hunk_Alloc( sizeof( skin_t ), h_low );
	tr.skins[hSkin] = skin;
	Q_strncpyz( skin->name, name, sizeof( skin->name ) );
	skin->numSurfaces = 0;

	if ( strlen( name ) < 5 || strcmp( name + strlen( name ) - 5, ".skin" ) ) {
		skin->numSurfaces = 1;
		skin->surfaces = ri.Hunk_Alloc( sizeof( skinSurface_t ), h_low );
		skin->surfaces[0].shader = R_FindShader( name, LIGHTMAP_NONE, qtrue );
		return hSkin;
	}

	ri.FS_ReadFile( name, &text.v );
	if ( !text.c ) {
		return 0;
	}

	totalSurfaces = 0;
	text_p = text.c;
	while ( text_p && *text_p ) {
		token = CommaParse( &text_p );
		Q_strncpyz( surfName, token, sizeof( surfName ) );

		if ( !token[0] ) {
			break;
		}
		Q_strlwr( surfName );

		if ( *text_p == ',' ) {
			text_p++;
		}

		if ( strstr( token, "tag_" ) ) {
			continue;
		}

		token = CommaParse( &text_p );

		if ( skin->numSurfaces < MAX_SKIN_SURFACES ) {
			surf = &parseSurfaces[skin->numSurfaces];
			Q_strncpyz( surf->name, surfName, sizeof( surf->name ) );
			surf->shader = R_FindShader( token, LIGHTMAP_NONE, qtrue );
			skin->numSurfaces++;
		}

		totalSurfaces++;
	}

	ri.FS_FreeFile( text.v );

	if ( totalSurfaces > MAX_SKIN_SURFACES ) {
		ri.Printf( PRINT_WARNING, "WARNING: Ignoring excess surfaces (found %d, max is %d) in skin '%s'!\n",
					totalSurfaces, MAX_SKIN_SURFACES, name );
	}

	if ( skin->numSurfaces == 0 ) {
		return 0;
	}

	skin->surfaces = ri.Hunk_Alloc( skin->numSurfaces * sizeof( skinSurface_t ), h_low );
	memcpy( skin->surfaces, parseSurfaces, skin->numSurfaces * sizeof( skinSurface_t ) );

	return hSkin;
}

void RE_PrefetchSkin( const char *name ) {
	char		images[8][MAX_QPATH];
	char		*text;
	const char	*text_p;
	const char	*token;
	int			i, j, count;

	if ( !name || !name[0] || strlen( name ) >= MAX_QPATH || !ri.JobWorkers() || !r_prefetchTextures || !r_prefetchTextures->integer ) {
		return;
	}
	if ( strlen( name ) < 5 || Q_stricmp( name + strlen( name ) - 5, ".skin" ) ) {
		return;
	}
	for ( i = 1; i < tr.numSkins; i++ ) {
		if ( !Q_stricmp( tr.skins[i]->name, name ) ) {
			return;
		}
	}
	if ( ri.FS_ReadFile( name, (void **)&text ) <= 0 || !text ) {
		return;
	}
	text_p = text;
	while ( text_p && *text_p ) {
		token = CommaParse( &text_p );
		if ( !token[0] ) {
			break;
		}
		if ( *text_p == ',' ) {
			text_p++;
		}
		if ( strstr( token, "tag_" ) ) {
			continue;
		}
		token = CommaParse( &text_p );
		count = R_ShaderImageNames( token, images, ARRAY_LEN( images ) );
		for ( j = 0; j < count; j++ ) {
			R_SideQueue( images[j] );
		}
	}
	ri.FS_FreeFile( text );
}

void	R_InitSkins( void ) {
	skin_t		*skin;

	tr.numSkins = 1;

	skin = tr.skins[0] = ri.Hunk_Alloc( sizeof( skin_t ), h_low );
	Q_strncpyz( skin->name, "<default skin>", sizeof( skin->name )  );
	skin->numSurfaces = 1;
	skin->surfaces = ri.Hunk_Alloc( sizeof( skinSurface_t ), h_low );
	skin->surfaces[0].shader = tr.defaultShader;
}

skin_t	*R_GetSkinByHandle( qhandle_t hSkin ) {
	if ( hSkin < 1 || hSkin >= tr.numSkins ) {
		return tr.skins[0];
	}
	return tr.skins[ hSkin ];
}

void	R_SkinList_f( void ) {
	int			i, j;
	skin_t		*skin;

	ri.Printf (PRINT_ALL, "------------------\n");

	for ( i = 0 ; i < tr.numSkins ; i++ ) {
		skin = tr.skins[i];

		ri.Printf( PRINT_ALL, "%3i:%s (%d surfaces)\n", i, skin->name, skin->numSurfaces );
		for ( j = 0 ; j < skin->numSurfaces ; j++ ) {
			ri.Printf( PRINT_ALL, "       %s = %s\n", 
				skin->surfaces[j].name, skin->surfaces[j].shader->name );
		}
	}
	ri.Printf (PRINT_ALL, "------------------\n");
}

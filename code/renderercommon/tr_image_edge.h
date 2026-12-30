#ifndef TR_IMAGE_EDGE_H
#define TR_IMAGE_EDGE_H

#include "../qcommon/q_shared.h"

static void R_SpreadEdgeColor( byte *pic, int width, int height ) {
	static const int	stepX[4] = { 1, -1, 0, 0 };
	static const int	stepY[4] = { 0, 0, 1, -1 };
	const int	count = width * height;
	int			*queue = ri.Malloc( count * sizeof( *queue ) );
	byte		*done = ri.Malloc( count );
	int			i, x, y, next, first, last = 0;

	for ( i = 0; i < count; i++ ) {
		done[i] = pic[i * 4 + 3] != 0;
		if ( done[i] ) {
			queue[last++] = i;
		}
	}
	for ( first = 0; first < last; first++ ) {
		for ( i = 0; i < 4; i++ ) {
			x = queue[first] % width + stepX[i];
			y = queue[first] / width + stepY[i];
			next = y * width + x;
			if ( x < 0 || x >= width || y < 0 || y >= height || done[next] ) {
				continue;
			}
			done[next] = 1;
			Com_Memcpy( pic + next * 4, pic + queue[first] * 4, 3 );
			queue[last++] = next;
		}
	}
	ri.Free( done );
	ri.Free( queue );
}

#endif

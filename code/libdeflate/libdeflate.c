/*
 * libdeflate.c - the decompression half of libdeflate as a single object
 *
 * Copyright 2016 Eric Biggers
 * Copyright 2024 Google LLC
 *
 * See COPYING for the license.
 */
#if defined(_MSC_VER) && !defined(__clang__) && !defined(__STDC_NO_ATOMICS__)
#define __STDC_NO_ATOMICS__ 1
#endif

#include "lib/utils.c"
#include "lib/x86/cpu_features.c"
#include "lib/arm/cpu_features.c"
#include "lib/crc32.c"
#include "lib/deflate_decompress.c"

// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
#pragma once
// hirav_mii.h -- included first in every unit of mii's (-include; Hira-V, not
// part of mii). mii is written for glibc; newlib differs in three places:
//
//   - <ctype.h> defines _P (and others) as character-class flags, and mii's
//     65c02 has registers named _D and _P. ctype.h is included here, once
//     (it is guarded), and those two names taken away; mii calls no ctype
//     macro that needs _P (ispunct, isgraph, isprint).
//   - uint (glibc's <sys/types.h>, in the BSD names).
//   - le16toh, le32toh, htole16, htole32, be64toh (<endian.h>): this machine
//     is little-endian.
//   - asprintf: newlib has one only under _GNU_SOURCE, which mii defines after
//     this file has fixed the features; hirav/compat.c has it.
#include <ctype.h>
#include <sys/types.h>
#include <stdint.h>
#undef _P
#undef _D

typedef unsigned int uint;

#define le16toh(x)	((uint16_t)(x))
#define le32toh(x)	((uint32_t)(x))
#define htole16(x)	((uint16_t)(x))
#define htole32(x)	((uint32_t)(x))
#define be64toh(x)	__builtin_bswap64(x)
#define htobe64(x)	__builtin_bswap64(x)

int asprintf(char ** out, const char * fmt, ...);

// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// sys.cpp -- Hira-V's files and clock for mii's core (hirav/compat.c,
// mii_dd.c, glue.c) (Hira-V; not part of mii). The core is hosted C, built
// against newlib's headers, and cannot include libu (whose headers need the
// freestanding <cstdlib>); this unit is built freestanding, as the app is, and
// gives it plain C calls. host/miihost.c has the same calls over POSIX.
#include "libu.hpp"

using namespace u;

extern "C" {

int hirav_sys_open(const char * path, unsigned flags) { return open(ustr(path), flags); }
int hirav_sys_read(int fd, void * buf, unsigned n) { return read(fd, buf, n); }
int hirav_sys_write(int fd, const void * buf, unsigned n) { return write(fd, buf, n); }
long long hirav_sys_lseek(int fd, long long off, unsigned whence) { return lseek(fd, off, whence); }
int hirav_sys_close(int fd) { return close(fd); }

[[noreturn]] void hirav_sys_exit(int code) { exit(code); }

// Seconds since 1970 in local time (the No Slot Clock's); 0 if the clock is
// not set.
unsigned hirav_sys_time_local(void)
{
    usys::TimeInfo t{};
    if (time_get(&t) < 0 || !t.set) return 0;
    return u32(i32(t.utc) + t.offset_s);
}

// The open flags, by their usys names, for the C side (which cannot see them).
// extern: a namespace-scope const is otherwise internal to this unit.
extern const unsigned hirav_sys_rdonly, hirav_sys_wronly, hirav_sys_creat, hirav_sys_trunc;
const unsigned hirav_sys_rdonly = usys::OPEN_RDONLY, hirav_sys_wronly = usys::OPEN_WRONLY,
               hirav_sys_creat = usys::OPEN_CREAT, hirav_sys_trunc = usys::OPEN_TRUNC;

}  // extern "C"

// compat.c -- the C library mii's core calls, for Hira-V (Hira-V; not part of
// mii).
//
// mii is hosted C, compiled against newlib's HEADERS with no newlib linked:
// its code addresses data absolutely, which a program the loader moves cannot
// have (hvlink refuses it) -- as FrodoC64's and TI99sim's compat. What mii
// asks for, from `nm -u`:
//
//   - stdio: printf, fprintf, puts, putchar, fwrite, perror to the app's
//     console when verbose (mii says a great deal); snprintf, sprintf,
//     vsnprintf, asprintf; fopen fails (only the VCD tracer, a debugging aid,
//     opens files -- disk images are read by mii_dd.c's Hira-V path).
//   - <string.h>, strdup, strcasecmp, basename, rindex; rand, random.
//   - time, localtime_r (the No Slot Clock): Hira-V's time of day, local;
//     ctime (the tracer's).
//   - newlib's _ctype_ (tolower, isupper ...) and _impure_ptr (stdout and
//     stderr are read from it before the call).
//   - libgcc's 64-bit helpers: division (its version reads __clz_tab
//     absolutely), float <-> 64-bit integer conversions, ffs, bswap.
//
// Built with -fno-builtin and no loop-pattern distribution, so these loops
// stay loops rather than becoming calls to themselves.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

__attribute__((noreturn)) void hirav_sys_exit(int code);
unsigned hirav_sys_time_local(void);		// sys.cpp: seconds since 1970, local time

extern void (*hirav_compat_log)(const char *);	// glue.c
extern int hirav_compat_verbose;

// stdout and stderr are _impure_ptr->_stdout and ->_stderr, read before the
// call: something they can be read from. The FILE pointers are never used.
static struct _reent s_reent;
struct _reent * _impure_ptr = &s_reent;


/*
 *  stdio
 */

// %d %i %u %x %X %c %s %p %f %%, with '-', '0', a width, a precision for %s
// (and %.*s), the l/ll/z/h length modifiers. %f: whole and two decimals.
int vsnprintf(char * out, size_t cap, const char * fmt, va_list ap)
{
	size_t n = 0;
#define PUT(_c) do { if (n + 1 < cap) out[n] = (_c); ++n; } while (0)
	for (; *fmt; ++fmt) {
		if (*fmt != '%') { PUT(*fmt); continue; }
		++fmt;
		int left = 0, zero = 0;
		for (;; ++fmt) {
			if (*fmt == '-') left = 1;
			else if (*fmt == '0') zero = 1;
			else if (*fmt == '+' || *fmt == ' ' || *fmt == '#') { }
			else break;
		}
		int width = 0, prec = -1;
		if (*fmt == '*') { width = va_arg(ap, int); ++fmt; }
		while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
		if (*fmt == '.') {
			prec = 0; ++fmt;
			if (*fmt == '*') { prec = va_arg(ap, int); ++fmt; }
			while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
		}
		int lng = 0;
		while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h' || *fmt == 'j') { if (*fmt == 'l' || *fmt == 'j') ++lng; ++fmt; }
		char tmp[40];
		const char * s = tmp;
		size_t len = 0;
		const char conv = *fmt;
		if (conv == '%') { PUT('%'); continue; }
		if (conv == 'c') { tmp[0] = (char)va_arg(ap, int); len = 1; }
		else if (conv == 's') {
			s = va_arg(ap, const char *);
			if (!s) s = "(null)";
			len = strlen(s);
			if (prec >= 0 && (size_t)prec < len) len = (size_t)prec;
		} else if (conv == 'f') {
			double x = va_arg(ap, double);
			if (x < 0) { tmp[len++] = '-'; x = -x; }
			uint32_t w = (uint32_t)x, f = (uint32_t)((x - w) * 100.0 + 0.5);
			if (f >= 100) { w++; f -= 100; }
			char rev[12]; size_t k = 0;
			do { rev[k++] = (char)('0' + w % 10); w /= 10; } while (w);
			while (k) tmp[len++] = rev[--k];
			tmp[len++] = '.'; tmp[len++] = (char)('0' + f / 10); tmp[len++] = (char)('0' + f % 10);
		} else if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'x' || conv == 'X' || conv == 'p') {
			unsigned long long v;
			int neg = 0;
			if (conv == 'p') { v = (uintptr_t)va_arg(ap, void *); }
			else if (conv == 'd' || conv == 'i') {
				long long x = lng >= 2 ? va_arg(ap, long long) : lng ? va_arg(ap, long) : va_arg(ap, int);
				neg = x < 0; v = neg ? 0ull - (unsigned long long)x : (unsigned long long)x;
			} else {
				v = lng >= 2 ? va_arg(ap, unsigned long long) : lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
			}
			const unsigned base = (conv == 'x' || conv == 'X' || conv == 'p') ? 16 : 10;
			const char * digits = conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
			char rev[24]; size_t k = 0;
			do { rev[k++] = digits[v % base]; v /= base; } while (v);
			if (neg) tmp[len++] = '-';
			if (zero && !left) while (len + k < (size_t)width) tmp[len++] = '0';
			while (k) tmp[len++] = rev[--k];
		} else { PUT('%'); if (conv) PUT(conv); else break; continue; }
		if (!left) for (size_t i = len; i < (size_t)width; ++i) PUT(' ');
		for (size_t i = 0; i < len; ++i) PUT(s[i]);
		if (left) for (size_t i = len; i < (size_t)width; ++i) PUT(' ');
	}
#undef PUT
	if (cap) out[n < cap ? n : cap - 1] = 0;
	return (int)n;
}

int snprintf(char * out, size_t cap, const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	const int n = vsnprintf(out, cap, fmt, ap);
	va_end(ap);
	return n;
}

int sprintf(char * out, const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	const int n = vsnprintf(out, (size_t)-1 / 2, fmt, ap);
	va_end(ap);
	return n;
}

int asprintf(char ** res, const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	char probe[1];
	const int n = vsnprintf(probe, sizeof probe, fmt, ap);
	va_end(ap);
	*res = malloc((size_t)n + 1);
	if (!*res) return -1;
	va_start(ap, fmt);
	vsnprintf(*res, (size_t)n + 1, fmt, ap);
	va_end(ap);
	return n;
}

// mii's messages, a line at a time, when verbose.
static void log_text(const char * s, size_t len)
{
	static char line[160];
	static size_t at = 0;
	if (!hirav_compat_verbose || !hirav_compat_log) return;
	for (size_t i = 0; i < len; i++) {
		if (s[i] == '\n' || at + 1 >= sizeof line) {
			line[at] = 0;
			if (at) hirav_compat_log(line);
			at = 0;
			if (s[i] == '\n') continue;
		}
		line[at++] = s[i];
	}
}

int vprintf_log(const char * fmt, va_list ap)
{
	char buf[256];
	const int n = vsnprintf(buf, sizeof buf, fmt, ap);
	log_text(buf, strlen(buf));
	return n;
}

int printf(const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	const int n = vprintf_log(fmt, ap);
	va_end(ap);
	return n;
}

int fprintf(FILE * f, const char * fmt, ...)
{
	(void)f;
	va_list ap; va_start(ap, fmt);
	const int n = vprintf_log(fmt, ap);
	va_end(ap);
	return n;
}

size_t fwrite(const void * data, size_t size, size_t n, FILE * f)
{
	(void)f;
	log_text(data, size * n);
	return n;
}
int puts(const char * s) { log_text(s, strlen(s)); log_text("\n", 1); return 0; }
int putchar(int c) { const char ch = (char)c; log_text(&ch, 1); return c; }
void perror(const char * s) { if (s) { log_text(s, strlen(s)); log_text(": error\n", 8); } }

FILE * fopen(const char * path, const char * mode) { (void)path; (void)mode; return NULL; }
int fclose(FILE * f) { (void)f; return 0; }


/*
 *  <string.h>, rand
 */

size_t strlen(const char * s) { const char * p = s; while (*p) ++p; return (size_t)(p - s); }
int strcmp(const char * a, const char * b)
{
	while (*a && *a == *b) { ++a; ++b; }
	return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char * a, const char * b, size_t n)
{
	for (; n; --n, ++a, ++b)
		if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
	return 0;
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }
int strcasecmp(const char * a, const char * b)
{
	while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
	return lower((unsigned char)*a) - lower((unsigned char)*b);
}
char * strncpy(char * d, const char * s, size_t n)
{
	size_t i = 0;
	for (; i < n && s[i]; ++i) d[i] = s[i];
	for (; i < n; ++i) d[i] = 0;
	return d;
}
char * strrchr(const char * s, int c)
{
	const char * r = NULL;
	for (;; ++s) {
		if (*s == (char)c) r = s;
		if (!*s) return (char *)r;
	}
}
char * rindex(const char * s, int c) { return strrchr(s, c); }
char * strdup(const char * s)
{
	const size_t n = strlen(s) + 1;
	char * d = malloc(n);
	if (d) memcpy(d, s, n);
	return d;
}
// GNU's: the part after the last '/', the string itself unchanged
char * basename(const char * path)
{
	const char * s = strrchr(path, '/');
	return (char *)(s ? s + 1 : path);
}

static uint32_t s_rand = 1;
int rand(void) { s_rand = s_rand * 1103515245u + 12345u; return (int)((s_rand >> 16) & 0x7fff); }
long random(void) { return ((long)rand() << 16) ^ rand(); }
void srand(unsigned seed) { s_rand = seed; }

void abort(void)
{
	if (hirav_compat_log) hirav_compat_log("miiv: abort()");
	hirav_sys_exit(1);
}
void __assert_func(const char * file, int line, const char * fn, const char * what)
{
	(void)file; (void)line; (void)fn; (void)what;
	abort();
}


/*
 *  <time.h>: the No Slot Clock's
 */

time_t time(time_t * t)
{
	const time_t now = (time_t)hirav_sys_time_local();
	if (t) *t = now;
	return now;
}

// The calendar from days since 1970 (Howard Hinnant's civil_from_days).
struct tm * localtime_r(const time_t * t, struct tm * out)
{
	const uint32_t s = (uint32_t)*t;
	uint32_t days = s / 86400, rem = s % 86400;
	memset(out, 0, sizeof *out);
	out->tm_hour = (int)(rem / 3600);
	out->tm_min = (int)(rem / 60 % 60);
	out->tm_sec = (int)(rem % 60);
	out->tm_wday = (int)((days + 4) % 7);
	const int32_t z = (int32_t)days + 719468;
	const int32_t era = z / 146097;
	const uint32_t doe = (uint32_t)(z - era * 146097);
	const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const uint32_t mp = (5 * doy + 2) / 153;
	const uint32_t d = doy - (153 * mp + 2) / 5 + 1;
	const uint32_t m = mp < 10 ? mp + 3 : mp - 9;
	const int32_t y = (int32_t)yoe + era * 400 + (m <= 2);
	out->tm_year = y - 1900;
	out->tm_mon = (int)m - 1;
	out->tm_mday = (int)d;
	return out;
}

char * ctime(const time_t * t)
{
	(void)t;
	static char text[] = "(the time)\n";
	return text;
}


/*
 *  newlib's character classes (<ctype.h>'s macros read _ctype_ + 1 + c)
 */

#define C_U 01
#define C_L 02
#define C_N 04
#define C_S 010
#define C_P 020
#define C_C 040
#define C_X 0100
#define C_B 0200
// An array, as newlib declares it (extern const char _ctype_[]): filled at
// start-up, so not const here (this unit does not include <ctype.h>).
char _ctype_[1 + 256];

__attribute__((constructor)) static void make_ctype(void)
{
	for (int c = 0; c < 128; c++) {
		char f = 0;
		if (c >= 'A' && c <= 'Z') f |= C_U;
		if (c >= 'a' && c <= 'z') f |= C_L;
		if (c >= '0' && c <= '9') f |= C_N;
		if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) f |= C_X;
		if (c == ' ' || (c >= '\t' && c <= '\r')) f |= C_S;
		if (c < 32 || c == 127) f |= C_C;
		if (c == ' ') f |= C_B;
		if (c > 32 && c < 127 && !(f & (C_U | C_L | C_N))) f |= C_P;
		_ctype_[1 + c] = f;
	}
}


/*
 *  libgcc's 64-bit helpers
 */

unsigned long long __udivdi3(unsigned long long n, unsigned long long d)
{
	if (!d) return ~0ull;
	if (!(n >> 32) && !(d >> 32)) return (unsigned)n / (unsigned)d;
	unsigned long long q = 0, r = 0;
	for (int i = 63; i >= 0; --i) {
		r = (r << 1) | ((n >> i) & 1u);
		if (r >= d) { r -= d; q |= 1ull << i; }
	}
	return q;
}
unsigned long long __umoddi3(unsigned long long n, unsigned long long d) { return n - __udivdi3(n, d) * d; }
long long __divdi3(long long n, long long d)
{
	const int neg = (n < 0) != (d < 0);
	const unsigned long long q = __udivdi3(n < 0 ? 0ull - (unsigned long long)n : (unsigned long long)n,
	                                       d < 0 ? 0ull - (unsigned long long)d : (unsigned long long)d);
	return neg ? -(long long)q : (long long)q;
}
long long __moddi3(long long n, long long d) { return n - __divdi3(n, d) * d; }

// float <-> 64-bit integers, through double and two 32-bit halves (the A25's
// own conversions do 32 bits)
unsigned long long __fixunssfdi(float a)
{
	const double d = a;
	if (!(d > 0)) return 0;
	const uint32_t hi = (uint32_t)(d / 4294967296.0);
	const uint32_t lo = (uint32_t)(d - (double)hi * 4294967296.0);
	return ((unsigned long long)hi << 32) | lo;
}
long long __fixsfdi(float a)
{
	return a < 0 ? -(long long)__fixunssfdi(-a) : (long long)__fixunssfdi(a);
}
float __floatdisf(long long a)
{
	const int neg = a < 0;
	const unsigned long long u = neg ? 0ull - (unsigned long long)a : (unsigned long long)a;
	const double d = (double)(uint32_t)(u >> 32) * 4294967296.0 + (double)(uint32_t)u;
	return (float)(neg ? -d : d);
}
float __floatundisf(unsigned long long u)
{
	return (float)((double)(uint32_t)(u >> 32) * 4294967296.0 + (double)(uint32_t)u);
}

int __ffssi2(unsigned x)
{
	if (!x) return 0;
	int n = 1;
	while (!(x & 1)) { x >>= 1; n++; }
	return n;
}
int __ffsdi2(unsigned long long x)
{
	if ((uint32_t)x) return __ffssi2((uint32_t)x);
	if (x >> 32) return 32 + __ffssi2((uint32_t)(x >> 32));
	return 0;
}

unsigned long long __bswapdi2(unsigned long long x)
{
	unsigned long long r = 0;
	for (int i = 0; i < 8; i++) { r = (r << 8) | (x & 0xff); x >>= 8; }
	return r;
}

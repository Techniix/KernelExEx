/* host test of net/rt/vsnfmt.h (nocrt.c's and the WDM drivers' _vsnprintf) against the C
 * library's vsnprintf. Build: a file with stddef.h, stdarg.h, #define _vsnprintf
 * kx_vsnprintf and #include "vsnfmt.h" (-I net/rt), linked with this one. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
int kx_vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
static int fails;
static void t(const char *fmt, ...)
{
	char a[256], b[256];
	va_list ap, ap2;
	va_start(ap, fmt);
	va_copy(ap2, ap);
	int ra = kx_vsnprintf(a, sizeof(a), fmt, ap);
	int rb = vsnprintf(b, sizeof(b), fmt, ap2);
	va_end(ap);
	va_end(ap2);
	if (ra != rb || strcmp(a, b))
	{
		printf("FAIL %s: ours [%s] %d, libc [%s] %d\n", fmt, a, ra, b, rb);
		fails++;
	}
}
int main(void)
{
	char small[5];
	t("plain"); t("%d|%5d|%-5d|%05d|%+d|% d", 42, -42, 42, -42, 7, 7);
	t("%u %x %X %08X %#x %o", 3000000000u, 0xbeefu, 0xbeefu, 0x1au, 255u, 8u);
	t("%s|%10s|%-10s|%.3s|%.*s", "abc", "abc", "abc", "abcdef", 2, "xyz");
	t("%c%c %% %ld %lu %lld %llu", 'h', 'i', -5L, 5UL, -9000000000LL, 18000000000ULL);
	t("%02X%02X:%d.%d", 0xab, 0x5, 1, 2); t("%*d|%-*d|", 6, 12, 6, 12); t("%.0d|%.5d", 0, 42);
	{
		/* truncation: msvcrt returns -1, no terminator past n */
	}
	printf(fails ? "FAIL\n" : "PASS\n");
	return fails;
}

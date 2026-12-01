/* Host tests for the Xbox 360 packet translation (input/kexpad/x360.c). */
#include "../kexpad/x360.h"
#include "../kexpad/xpad98/xpcore.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* minimal HID report descriptor walk: total input bits must equal the report size */
static unsigned input_bits(const unsigned char *d, unsigned n)
{
	unsigned i = 0, size = 0, count = 0, bits = 0;
	while (i < n)
	{
		unsigned char pfx = d[i];
		unsigned len = pfx & 3, v = 0, k;
		if (len == 3) len = 4;
		for (k = 0; k < len; k++) v |= (unsigned) d[i + 1 + k] << (8 * k);
		switch (pfx & 0xFC)
		{
		case 0x74: size = v; break;          /* Report Size */
		case 0x94: count = v; break;         /* Report Count */
		case 0x80: bits += size * count; break; /* Input */
		}
		i += 1 + len;
	}
	return bits;
}

int main(void)
{
	unsigned char pkt[20], r[X360_REPORT_SIZE], led[3], rum[8];
	memset(pkt, 0, sizeof(pkt));
	pkt[0] = 0x00; pkt[1] = 0x14;

	CHECK(input_bits(x360_report_descriptor, x360_report_descriptor_size) == X360_REPORT_SIZE * 8);

	/* idle */
	CHECK(x360_translate(pkt, 20, r) == 1);
	CHECK(r[0] == 0 && r[1] == 0 && r[2] == 8);
	CHECK(r[3] == 0x00 && r[4] == 0x80);     /* X centred: 32768 of 0..65535 */
	CHECK(r[5] == 0xFF && r[6] == 0x7F);     /* Y centred (32767: Y is flipped) */

	/* A + guide, dpad up+right, left stick full up, right stick full left, triggers */
	pkt[3] = 0x10 | 0x04;
	pkt[2] = 0x01 | 0x08;
	pkt[8] = 0xFF; pkt[9] = 0x7F;            /* LY = 32767 (up) */
	pkt[10] = 0x00; pkt[11] = 0x80;          /* RX = -32768 */
	pkt[4] = 200; pkt[5] = 17;
	CHECK(x360_translate(pkt, 20, r) == 1);
	CHECK(r[0] == 0x01 && r[1] == 0x04);     /* button 1 and button 11 */
	CHECK(r[2] == 1);                         /* up-right */
	CHECK(r[5] == 0x00 && r[6] == 0x00);     /* Y = 0 (HID: up is small) */
	CHECK(r[7] == 0x00 && r[8] == 0x00);     /* Rx = 0, full left */
	CHECK(r[11] == 200 && r[12] == 17);

	/* LY = -32768 (fully down) maps to 65535 */
	pkt[8] = 0x00; pkt[9] = 0x80;
	x360_translate(pkt, 20, r);
	CHECK(r[5] == 0xFF && r[6] == 0xFF);

	/* other packet types and short packets are not input */
	pkt[0] = 0x01; pkt[1] = 0x03;
	CHECK(x360_translate(pkt, 3, r) == 0);
	pkt[0] = 0x00; pkt[1] = 0x14;
	CHECK(x360_translate(pkt, 10, r) == 0);

	x360_led_packet(1, led);
	CHECK(led[0] == 1 && led[1] == 3 && led[2] == 6);
	x360_rumble_packet(255, 10, rum);
	CHECK(rum[1] == 8 && rum[3] == 255 && rum[4] == 10);

	printf(fails ? "x360: %d FAILED\n" : "x360: all tests passed\n", fails);
	/* Xbox One/Series (GIP, via xpad98's parser): Menu + A, dpad down, LT full, left stick
	 * full up, idle the same as the 360 path */
	{
		XP_PAD pad;
		XU8 g[18], ack[16];
		unsigned acklen;
		memset(&pad, 0, sizeof(pad));
		memset(g, 0, sizeof(g));
		g[0] = 0x20; g[3] = 14;
		CHECK(XpGipParse(g, 18, &pad, ack, &acklen) & XP_EV_DATA);
		CHECK(pad_translate(&pad, r) == 1);
		CHECK(r[0] == 0 && r[2] == 8 && r[3] == 0x00 && r[4] == 0x80 && r[5] == 0xFF && r[6] == 0x7F);
		g[4] = 0x04 | 0x10;                  /* Menu (Start), A */
		g[5] = 0x02;                         /* dpad down */
		g[6] = 0xFF; g[7] = 0x03;            /* LT = 1023 */
		g[12] = 0xFF; g[13] = 0x7F;          /* LY = 32767 (up) */
		CHECK(XpGipParse(g, 18, &pad, ack, &acklen) & XP_EV_DATA);
		pad_translate(&pad, r);
		CHECK(r[0] == (1 | 0x80) && r[2] == 4 && r[11] == 255);
		CHECK(r[5] == 0x00 && r[6] == 0x00);  /* Y full up = 0, as the 360 path */
		/* the Guide report asks for an acknowledgement */
		memset(g, 0, sizeof(g));
		g[0] = 0x07; g[1] = 0x30; g[2] = 5; g[3] = 2; g[4] = 1;
		CHECK(XpGipParse(g, 6, &pad, ack, &acklen) & XP_EV_ACK);
		CHECK(acklen == 13 && ack[2] == 5);
		pad_translate(&pad, r);
		CHECK(r[1] & 0x04);                   /* Guide = button 11 */
	}
	return fails != 0;
}

#include "common.h"
#include "iobuf.c"

u32 Hash(ssz n, const char s[n])
{
	u32 h = 5381;
	DO(n, h = h * 33 ^ s[i]);
	return h;
}

ssz strlen(const char *s)
{
	ssz n = 0;
	while (s[n++]);
	return n-1;
}

#define is identstart
#define ic identcontinue
void Collides(struct IoBuf *out, ssz n, const char s[n])
{
	u8 identstart[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
	u8 identcontinue[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
	if (n == 2) {
		u32 h = Hash(n, s);
		DO(ssizeof(is)-1,DOj(ssizeof(ic)-1,if(((5381*33^is[i])*33^ic[j])==h)PutLine(out,"col: ",$S(1,&is[i]),$S(1,&ic[j]))))
	} else if (n == 3) {
		u32 h = Hash(2, s);
		u32 hfull = h * 33 ^ s[2];
		for (u8 c = 'a'; c <= 'z'; ++c) {
			if ((h * 33 ^ c) == hfull) {
				PutLine(out, "collides: ", $S(2,s), $S(1,&c));
			}
		}
		for (u8 c = 'A'; c <= 'Z'; ++c) {
			if ((h * 33 ^ c) == hfull) {
				PutLine(out, "collides: ", $S(2,s), $S(1,&c));
			}
		}
		for (u8 c = '0'; c <= '9'; ++c) {
			if ((h * 33 ^ c) == hfull) {
				PutLine(out, "collides: ", $S(2,s), $S(1,&c));
			}
		}
		u8 c = '_';
		if ((h * 33 ^ c) == hfull) {
			PutLine(out, "collides: ", $S(2,s), $S(1,&c));
		}
	} else if (n == 5) {
		u32 h = Hash(4, s);
		u32 hfull = h * 33 ^ s[4];
		for (u8 c = 'a'; c <= 'z'; ++c) {
			if ((h * 33 ^ c) == hfull) {
				PutLine(out, "collides: ", $S(4,s), $S(1,&c));
			}
		}
		for (u8 c = 'A'; c <= 'Z'; ++c) {
			if ((h * 33 ^ c) == hfull) {
				PutLine(out, "collides: ", $S(4,s), $S(1,&c));
			}
		}
		for (u8 c = '0'; c <= '9'; ++c) {
			if ((h * 33 ^ c) == hfull) {
				PutLine(out, "collides: ", $S(4,s), $S(1,&c));
			}
		}
		u8 c = '_';
		if ((h * 33 ^ c) == hfull) {
			PutLine(out, "collides: ", $S(4,s), $S(1,&c));
		}
	}
}

void mainCRTStartup(void)
{
	u8 buf[512] = {0};
	struct IoBuf stdout = {.cap = ssizeof(buf), .b = buf, .h = GetStdHandle((DWORD)-11), .n = 0, .err = 0};

	const char *kw[] = {
		"do", "end", "fun", "if", "then", "while"
	};

	DO(countof(kw), ssz n = strlen(kw[i]); PutLine(&stdout, $S(n, kw[i]), " => ", Hash(n, kw[i])); Collides(&stdout, n, kw[i]))
}

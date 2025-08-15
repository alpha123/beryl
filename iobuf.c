#pragma once

#include "common.h"
#include "os.c"

ASSUME_NONNULL

enum IoError { IOERR_OK = 0, IOERR_BUFFER_TOO_SMALL = -1, IOERR_OS_WRITE_FAILED = -2 };

struct IoBuf {
	ssz cap;
	ssz n;
	u8 *b __attribute__((sized_by(n)));
	OsFileHandle h;
	enum IoError err;
};

struct StringFmt { ssz n; u8 *_Nullable s; };
struct DoubleFmt { double f; i32 prec; };

#define $S(n_,s_) ((struct StringFmt){.n = (n_), .s = (u8 *)(s_)})
#define $F(f_,p) ((struct DoubleFmt){.f = (f_), .prec = (p)})

#define Format_DISPATCH(x) \
	_Generic((x), \
		u8: FormatUnsigned, \
		i8: FormatSigned, \
		u16: FormatUnsigned, \
		i16: FormatSigned, \
		u32: FormatUnsigned, \
		i32: FormatSigned, \
		u64: FormatUnsigned, \
		i64: FormatSigned, \
		void *: FormatPtr, \
		float: FormatSingle, \
		double: FormatDouble, \
		char *: FormatCstring, \
		const char *: FormatCstring, \
		struct DoubleFmt: FormatDoubleFmt, \
		struct StringFmt: FormatStringFmt \
	)($iob, (x));

#define Format_INNER(buf, ...) struct IoBuf *$iob = (buf); FOREACH(Format_DISPATCH, __VA_ARGS__)
#define Format(buf, ...) do{Format_INNER(buf, __VA_ARGS__)}while(0)

#define PutLine(buf, ...) do{Format_INNER((buf), __VA_ARGS__, "\n"); IoBufFlush($iob);}while(0)

void IoBufFlush(struct IoBuf *buf)
{
	if (buf->h == INVALID_FILE_HANDLE) { buf->err = IOERR_BUFFER_TOO_SMALL; return; }
	if (OsWriteFile(buf->h, buf->n, buf->b) != buf->n) { buf->err = IOERR_OS_WRITE_FAILED; return; }
	buf->n = 0;
}

void IoBufAppend(struct IoBuf *buf, ssz n, const u8 bytes[NP n])
{
	ssz written = 0;
	while (!buf->err && written < n) {
		ssz free = buf->cap - buf->n;
		ssz z = min(free, n);
		Copy(z, buf->b + buf->n, bytes);
		written += z;
		buf->n += z;
		bytes += z;
		if (z < n) IoBufFlush(buf);
	}
}

void FormatCstring(struct IoBuf *buf, const char *const s __attribute__((pass_object_size(2))))
{
	ssz n = __builtin_object_size(s, 2);
	assert(n > 0);  // was passed something other than a string literal
	IoBufAppend(buf, n - 1, (const u8 *)s);
}

void FormatStringFmt(struct IoBuf *buf, struct StringFmt fmt)
{
	IoBufAppend(buf, fmt.n, fmt.s);
}

void FormatPtr(struct IoBuf *buf, void *p)
{
	uptr x = (uptr)p;
	u8 s[18];  // 0xffffffffffffffff
	ssz i = 18;
	do s[--i] = (x % 16 < 10 ? '0' + x % 16 : 'a' + x % 16 - 10); while (x /= 16);
	s[--i] = 'x';
	s[--i] = '0';
	IoBufAppend(buf, 18 - i, s + i);
}

void FormatUnsigned(struct IoBuf *buf, u64 x)
{
	u8 s[20];  // longest possible u64 decimal representation is 20 characters
	ssz i = 20;
	do s[--i] = '0' + x % 10; while (x /= 10);
	IoBufAppend(buf, 20 - i, s + i);
}

void FormatSigned(struct IoBuf *buf, i64 x)
{
	u8 s[21];
	ssz i = 21;
	bool neg = x < 0;
	if (neg) x = -x;
	do s[--i] = '0' + x % 10; while (x /= 10);
	if (neg) s[--i] = '-';
	IoBufAppend(buf, 21 - i, s + i);
}

void FormatSingle(struct IoBuf *buf, float f)
{
}

void FormatDoubleFmt(struct IoBuf *buf, struct DoubleFmt fmt)
{
}

void FormatDouble(struct IoBuf *buf, double d)
{
	FormatDoubleFmt(buf, $F(d, 16));
}

#if TEST
int mainCRTStartup(void)
{
	u8 buf[512] = {0};
	HANDLE h = GetStdHandle((DWORD)-11); 
	struct IoBuf stdout = {.cap = ssizeof(buf), .b = buf, .h = h, .n = 0, .err = 0};

	u8 world[5] = {'w','o','r','l','d'};
	PutLine(&stdout, "hello ", 42, $S(5,world), " ", -50);
	return 0;
}
#endif

ASSUME_NONNULL_END

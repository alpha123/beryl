#pragma once

#if !CBMC
#include <inttypes.h>
#include <sys/types.h>
#include <stdbool.h>
#else
typedef _Bool bool;
// feels a bit sketchy to me but these are the sizes CBMC uses for these types
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
typedef int64_t ssize_t;
typedef uint64_t size_t;
typedef uint64_t uintptr_t;
typedef int64_t ptrdiff_t;
#endif

#pragma clang diagnostic ignored "-Wc2x-extensions"
#pragma clang diagnostic ignored "-Wshift-op-parentheses"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic warning "-Wnullable-to-nonnull-conversion"
#pragma clang diagnostic warning "-Wdouble-promotion"

#include "pp.h"

#define BE_EXPORT __attribute__((dllexport))

#ifdef TEST
#define BE_TEST_EXPORT __attribute__((dllexport))
#else
#define BE_TEST_EXPORT
#endif

#define ASSUME_NONNULL _Pragma("clang assume_nonnull begin")
#define ASSUME_NONNULL_END _Pragma("clang assume_nonnull end")

#if __clang__ && !CBMC
#define NP _Nullable
#else
#define NP
#endif

#define NULL ((void *)0)

#define R __restrict

#define NPR NP R

#define nonzterm __attribute__((nonstring))

#define noalloc __attribute__((nonallocating))

#ifndef __has_feature
#define __has_feature(x) 0
#endif

typedef int8_t i8;
typedef uint8_t u8;
typedef int16_t i16;
typedef uint16_t u16;
typedef int32_t i32;
typedef uint32_t u32;
typedef int64_t i64;
typedef uint64_t u64;
typedef ssize_t ssz;  // size in bytes
typedef size_t usz;
typedef ssize_t ix;  // index, also count (size in units)
typedef uintptr_t uptr;
typedef ptrdiff_t ptrdiff;

typedef u16 __attribute__((aligned(1))) unaligned_u16;
typedef u32 __attribute__((aligned(1))) unaligned_u32;
typedef u64 __attribute__((aligned(1))) unaligned_u64;

#if CBMC
#define CBMC_ASSERT_MSG __FILE__ ":" EVAL(DEFER(STRINGIFY)(__LINE__))
#define assert(x) __CPROVER_assert((x), CBMC_ASSERT_MSG)
#define assume(x) __CPROVER_assume((x))
#define requires(...) FOREACH(__CPROVER_requires, __VA_ARGS__)
#define ensures(...) FOREACH(__CPROVER_ensures, __VA_ARGS__)
#define assigns(x) __CPROVER_assigns((x))
#define RETURN_VALUE __CPROVER_return_value
#define OLD(x) __CPROVER_old((x))
#else
#ifndef NDEBUG
#define assert(x) do{ if (!(x)) __builtin_debugtrap(); }while(0)
#else
#define assert(x) ((void)(x))
#endif
#define assume(x) __builtin_assume((x))
#define requires(...)
#define ensures(...)
#define assigns(x)
#endif

#define static_warn(c, message) \
	(void)__builtin_choose_expr((c), \
		(struct {char *msg __attribute__((deprecated(message))); char x;}){.x=0}, \
		(struct {char *msg;}){0} \
	).msg

#define max(a,b) ({ __auto_type $a = (a); __auto_type $b = (b); $a > $b ? $a : $b; })
#define min(a,b) ({ __auto_type $a = (a); __auto_type $b = (b); $a < $b ? $a : $b; })

#define sgn(x) ({ __auto_type $x = (x); ($x > 0) - ($x < 0); })

#define swap(a,b) do{ __auto_type $a = (a); a = (b); b = $a; }while(0)

// GCC defines __builtin_clz as being undefined for 0. clang doesn't seem to document what it does so i assume it
// follows the GCC behavior. on both ARMv8 and x86_64, though, the clz/lzcnt instruction produces the operand size. we
// want this behavior, so use __builtin_ia32_lzcnt instead so clang doesn't get any funny ideas. unfortunately can't
// seem to find an equivalent for ARM.
#if defined(__x86_64__) && !CBMC
#define clz(x) _Generic((x), u16:__builtin_ia32_lzcnt_u16, u32:__builtin_ia32_lzcnt_u32, u64:__builtin_ia32_lzcnt_u64)((x))
#define ctz(x) _Generic((x), u16:__builtin_ia32_tzcnt_u16, u32:__builtin_ia32_tzcnt_u32, u64:__builtin_ia32_tzcnt_u64)((x))
#elif CBMC
int __lzcnt16(unsigned int);
int __lzcnt(unsigned long);
int __lzcnt64(unsigned long long);
#define clz(x) _Generic((x), u16:__lzcnt16, u32:__lzcnt, u64:__lzcnt64)((x))
//#define ctz(x) _Generic((x), u16:__builtin_ia32_tzcnt_u16, u32:__builtin_ia32_tzcnt_u32, u64:__builtin_ia32_tzcnt_u64)((x))
#else
#define clz __builtin_clzg
#define ctz __builtin_ctzg
#endif

#if CBMC
int __builtin_popcount(unsigned int);
int __builtin_popcountl(unsigned long);
int __builtin_popcountll(unsigned long long);
#define popcnt(x) _Generic((x), u16:__builtin_popcount, u32:__builtin_popcountl, u64:__builtin_popcountll)((x))
#else
#define popcnt __builtin_popcountg
#endif

#define likely(x) __builtin_expect(!!(x),1)
#define unlikely(x) __builtin_expect(!!(x),0)

#define countof(a) (ssizeof(a) / ssizeof(0[a]) + \
	({_Static_assert(!__builtin_types_compatible_p(typeof(a), typeof(&0[a])), "countof() called with pointer instead of array");0;}))

#define ssizeof(x) ((ssz)sizeof(x))
#define offsetof(type, member) ((ssz)__builtin_offsetof(type, member))
#define ssizeof_member(type, member) ssizeof(((type *)0)->member)

#define DO(n, ...) do{ __auto_type $n = (n); for (ix i = 0; i < $n; ++i) { __VA_ARGS__; } }while(0);
#define DOj(n, ...) do{ __auto_type $n = (n); for (ix j = 0; j < $n; ++j) { __VA_ARGS__; } }while(0);

// wrap this in __has_feature() to avoid breaking non-clang parsers (e.g., the luajit ffi declaration parser) and to
// avoid spurious errors in editors without having to configure them to pass -fblocks to clangd
#if __has_feature(blocks)

// NOTE: we don't actually want to have to link in the blocks runtime library. however, in such simple cases like this
// the ExecDefer() calls always get inlined and the blocks go away completely. they're just a trick to get arbitrary
// deferred statements out of __attribute__((cleanup)).

// unfortunately clang doesn't succeed in completely inlining our blocks until -O2 and higher, so for -Og debug builds
// we still need these symbols referenced by the blocks runtime. i /think/ we never need any of the actual blocks runtime
// functions—our blocks are always executed in the same scope they are defined, so we can reasonably hope the compiler
// never decides to heap allocate them.
void *_NSConcreteStackBlock;
void *_NSConcreteGlobalBlock;

inline __attribute__((always_inline))
void ExecDefer(void (^*b)(void)) { (*b)(); }

#define defer __attribute__((cleanup(ExecDefer))) void (^CAT($deferblock,__COUNTER__))(void) = ^

#else

// because of how we defined `defer` above (with trailing ^) defer blocks look like `defer { Close(h); };`
// thus we can safely define `defer` to be empty and get a syntactically valid (but semantically different) result to
// prevent spurious syntax errors in editors using clangd without -fblocks
#define defer

#endif

// NOTE: It's tempting to use __builtin_setjmp and __builtin_longjmp. They almost do what we want (I think—their actual
// semantics are obscure at best). There's a popular blog post that uses them. Unfortunately they don't actually work.
//
// I'm not entirely sure why this is. The assembly they generate in simple examples is very close to the below anyway.
// Unfortunately they seem to destroy the entire stack frame for reasons as yet beyond my ken. Googling them turns up
// compiler writers on mailing lists begging people not to use them and saying it was a mistake to expose them to user
// code. Foolishly I did not at first honor their request, reveling in the challenge.
//
// Well, it's not really much more effort to just write our own anyway.

// The returns_twice attribute very conveniently signals that we clobber everything, so we don't have to save any
// registers besides rbp, rsp, and rip.
typedef struct {
	void *ip;
	void *sp;
	void *fp;
} Exception;

__attribute__((naked,sysv_abi))
_Noreturn void Throw(Exception *e, i32 err)
{
	asm (
	"mov %esi,%eax\n"
	"mov 16(%rdi),%rbp\n"
	"mov 8(%rdi),%rsp\n"
	"jmp *(%rdi)"
	);
}

__attribute__((naked,returns_twice,sysv_abi))
i32 Catch(Exception *e)
{
	asm (
	"mov %rbp,16(%rdi)\n"
	"lea 8(%rsp),%rax\n"
	"mov %rax,8(%rdi)\n"
	"mov (%rsp),%rax\n"
	"mov %rax,(%rdi)\n"
	"xor %eax,%eax\n"
	"ret"
	);
}

// the 3rd argument to __builtin_memcpy_inline must be a constant, and annoyingly clang doesn't recognize this
// inside the __builtin_constant_p() branch
#define INLINE_MEMCPY_CASE(n,dst,src) case n: __builtin_memcpy_inline((dst),(src),(n)); break;
#define INLINE_MEMCPY_SWITCH(k,n,dst,src) do{switch((n)){REPEAT(INC(k),INLINE_MEMCPY_CASE,dst,src)}}while(0)

__attribute__((always_inline))
void Copy8(ssz nbytes, u8 *dst, const u8 *src)
{
	if (__builtin_constant_p(nbytes) && nbytes <= 128) {
		INLINE_MEMCPY_SWITCH(128,nbytes,dst,src);
	} else {
		asm ("rep movsb" : "+D" (dst), "+S" (src), "+c" (nbytes), "=m" (*(u8 (*)[nbytes])dst) : "m" (*(u8 (*)[nbytes])src));
	}
}

__attribute__((always_inline))
void Copy16(ssz nbytes, u16 *dst, const u16 *src)
{
	if (__builtin_constant_p(nbytes) && nbytes <= 128) {
		INLINE_MEMCPY_SWITCH(128,nbytes,dst,src);
	} else {
		ix count = nbytes / ssizeof(u16);
		asm ("rep movsw" : "+D" (dst), "+S" (src), "+c" (count), "=m" (*(u16 (*)[count])dst) : "m" (*(u16 (*)[count])src) :);
	}
}

__attribute__((always_inline))
void Copy32(ssz nbytes, u32 *dst, const u32 *src)
{
	if (__builtin_constant_p(nbytes) && nbytes <= 128) {
		INLINE_MEMCPY_SWITCH(128,nbytes,dst,src);
	} else {
		ix count = nbytes / ssizeof(u32);
		asm ("rep movsl" : "+D" (dst), "+S" (src), "+c" (count), "=m" (*(u32 (*)[count])dst) : "m" (*(u32 (*)[count])src) :);
	}
}

__attribute__((always_inline))
void Copy64(ssz nbytes, u64 *dst, const u64 *src)
{
	if (__builtin_constant_p(nbytes) && nbytes <= 128) {
		INLINE_MEMCPY_SWITCH(128,nbytes,dst,src);
	} else {
		ix count = nbytes / sizeof(u64);
		asm ("rep movsq" : "+D" (dst), "+S" (src), "+c" (count), "=m" (*(u64 (*)[count])dst) : "m" (*(u64 (*)[count])src) :);
	}
}

#define Copy(nbytes, dst, src) do{ \
	ssz $asz = ssizeof(*(dst)), $bsz = ssizeof(*(src)); \
	_Static_assert(!__builtin_constant_p((nbytes)) || (nbytes) % ssizeof(*(dst)) == 0); \
	if ($asz % 8 == 0 && $bsz % 8 == 0) Copy64((nbytes), (u64 *)(dst), (u64 *)(src)); \
	else if ($asz % 4 == 0 && $bsz % 4 == 0) Copy32((nbytes), (u32 *)(dst), (u32 *)(src)); \
	else if ($asz % 2 == 0 && $bsz % 2 == 0) Copy16((nbytes), (u16 *)(dst), (u16 *)(src)); \
	else Copy8((nbytes), (u8 *)(dst), (u8 *)(src)); \
}while(0)

__attribute__((always_inline))
void Fill8(ssz nbytes, u8 *buf, u8 x)
{
	if (__builtin_constant_p(nbytes) && nbytes <= 16) {
		for (ssz i = 0; i < nbytes; ++i) buf[i] = x;
	} else {
		asm ("rep stosb" : "+D" (buf), "+c" (nbytes), "=m" (*(u8 (*)[nbytes])buf) : "a" (x));
	}
}

__attribute__((always_inline))
void Fill16(ssz nbytes, u16 *buf, u16 x)
{
	ix count = nbytes / ssizeof(u16);
	if (__builtin_constant_p(count) && count <= 16) {
		for (ix i = 0; i < count; ++i) buf[i] = x;
	} else {
		asm ("rep stosw" : "+D" (buf), "+c" (count), "=m" (*(u16 (*)[count])buf) : "a" (x));
	}
}

__attribute__((always_inline))
void Fill32(ssz nbytes, u32 *buf, u32 x)
{
	ix count = nbytes / ssizeof(u32);
	if (__builtin_constant_p(count) && count <= 16) {
		for (ix i = 0; i < count; ++i) buf[i] = x;
	} else {
		asm ("rep stosl" : "+D" (buf), "+c" (count), "=m" (*(u32 (*)[count])buf) : "a" (x));
	}
}

__attribute__((always_inline))
void Fill64(ssz nbytes, u64 *buf, u64 x)
{
	ix count = nbytes / ssizeof(u64);
	if (__builtin_constant_p(count) && count <= 16) {
		for (ix i = 0; i < count; ++i) buf[i] = x;
	} else {
		asm ("rep stosq" : "+D" (buf), "+c" (count), "=m" (*(u64 (*)[count])buf) : "a" (x));
	}
}

#define Fill(nbytes, buf, x) do{ \
		_Static_assert(ssizeof((x)) == 1 || ssizeof((x)) == 2 || ssizeof((x)) == 4 || ssizeof((x)) == 8); \
		_Static_assert(ssizeof(*(buf)) % ssizeof((x)) == 0); \
		_Static_assert(!__builtin_constant_p((nbytes)) || (nbytes) % ssizeof((x)) == 0); \
		switch (ssizeof((x))) \
		{ \
		_Pragma("clang diagnostic push") \
		_Pragma("clang diagnostic ignored \"-Wvoid-pointer-to-int-cast\"") \
		case 8: Fill64((nbytes), (u64 *)(buf), (u64)(x)); break; \
		case 4: Fill32((nbytes), (u32 *)(buf), (u32)(x)); break; \
		case 2: Fill16((nbytes), (u16 *)(buf), (u16)(x)); break; \
		case 1: Fill8((nbytes), (u8 *)(buf), (u8)(x)); break; \
		_Pragma("clang diagnostic pop") \
		default: __builtin_unreachable(); \
		} \
	}while(0)

__attribute__((always_inline))
i32 Eq8(ssz nbytes, const u8 *buf1, const u8 *buf2)
{
	i32 x;
	asm ("repe cmpsb" : "+c" (nbytes), "=@ccz" (x) : "D" (buf1), "S" (buf2));
	return x;
}

// compilers expect these to be available with the standard signatures
__attribute__((section(".text.memcpy")))
//NOLINTNEXTLINE
void *memcpy(void *d, const void *s, size_t n)
{
	Copy8(n, (u8 *)d, (const u8 *)s);
	return d;
}

__attribute__((section(".text.memset")))
//NOLINTNEXTLINE
void *memset(void *d, int c, size_t n)
{
	Fill8(n, (u8 *)d, (u8)c);
	return d;
}

#if defined(_WIN32) && defined(TEST)
// allow building individual files as dlls for running the test suite

//NOLINTNEXTLINE
bool DllMainCRTStartup(void *hDllHandle, u32 dwReason, void *lpReserved) { return 1; }
#endif

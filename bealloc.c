/* rpmalloc.h  -  Memory allocator  -  Public Domain  -  2016-2024 Mattias Jansson
 *
 * This library provides a cross-platform lock free thread caching malloc
 * implementation in C11. The latest source code is always available at
 *
 * https://github.com/mjansson/rpmalloc
 *
 * This library is put in the public domain; you can redistribute it and/or
 * modify it without any restrictions.
 *
 */

#pragma once

// TODO:
// - move BeHeap to before the start of the reserved address space
//   - remove the ->heap members, find heap by masking to 4GB and then ((BeHeap *)ptr)[-1]
// - Region -> Range
// - block_t* -> Block *
// - switch to signed types
// - remove atomic stuff

#include "common.h"
#include <immintrin.h>
#include <stddef.h>

#define RPMALLOC_CACHE_LINE_SIZE 64
#define RPMALLOC_EXPORT __attribute__((visibility("default")))
#define RPMALLOC_RESTRICT __restrict
//#define RPMALLOC_ALLOCATOR __declspec(allocator)
#define RPMALLOC_ALLOCATOR
#define RPMALLOC_CACHE_ALIGNED __attribute__((aligned(RPMALLOC_CACHE_LINE_SIZE)))
#define RPMALLOC_ATTRIB_MALLOC __attribute__((__malloc__))
#define RPMALLOC_ATTRIB_ALLOC_SIZE(size) __attribute__((alloc_size(size)))
#define RPMALLOC_ATTRIB_ALLOC_SIZE2(count, size) __attribute__((alloc_size(count, size)))
#define RPMALLOC_CDECL

#define RPMALLOC_MAX_ALIGNMENT (256 * 1024)

//! Flag to rpaligned_realloc to not preserve content in reallocation
#define RPMALLOC_NO_PRESERVE 1
//! Flag to rpaligned_realloc to fail and return null pointer if grow cannot be done in-place,
//  in which case the original pointer is still valid (just like a call to realloc which failes to allocate
//  a new block).
#define RPMALLOC_GROW_OR_FAIL 2

typedef struct rpmalloc_global_statistics_t {
	//! Current amount of virtual memory mapped, all of which might not have been committed (only if
	//! ENABLE_STATISTICS=1)
	size_t mapped;
	//! Peak amount of virtual memory mapped, all of which might not have been committed (only if ENABLE_STATISTICS=1)
	size_t mapped_peak;
	//! Current amount of memory in global caches for small and medium sizes (<32KiB)
	size_t cached;
	//! Current amount of memory allocated in huge allocations, i.e larger than LARGE_SIZE_LIMIT which is 2MiB by
	//! default (only if ENABLE_STATISTICS=1)
	size_t huge_alloc;
	//! Peak amount of memory allocated in huge allocations, i.e larger than LARGE_SIZE_LIMIT which is 2MiB by default
	//! (only if ENABLE_STATISTICS=1)
	size_t huge_alloc_peak;
	//! Total amount of memory mapped since initialization (only if ENABLE_STATISTICS=1)
	size_t mapped_total;
	//! Total amount of memory unmapped since initialization  (only if ENABLE_STATISTICS=1)
	size_t unmapped_total;
} rpmalloc_global_statistics_t;

typedef struct rpmalloc_thread_statistics_t {
	//! Current number of bytes available in thread size class caches for small and medium sizes (<32KiB)
	size_t sizecache;
	//! Current number of bytes available in thread span caches for small and medium sizes (<32KiB)
	size_t spancache;
	//! Total number of bytes transitioned from thread cache to global cache (only if ENABLE_STATISTICS=1)
	size_t thread_to_global;
	//! Total number of bytes transitioned from global cache to thread cache (only if ENABLE_STATISTICS=1)
	size_t global_to_thread;
	//! Per span count statistics (only if ENABLE_STATISTICS=1)
	struct {
		//! Currently used number of spans
		size_t current;
		//! High water mark of spans used
		size_t peak;
		//! Number of spans transitioned to global cache
		size_t to_global;
		//! Number of spans transitioned from global cache
		size_t from_global;
		//! Number of spans transitioned to thread cache
		size_t to_cache;
		//! Number of spans transitioned from thread cache
		size_t from_cache;
		//! Number of spans transitioned to reserved state
		size_t to_reserved;
		//! Number of spans transitioned from reserved state
		size_t from_reserved;
		//! Number of raw memory map calls (not hitting the reserve spans but resulting in actual OS mmap calls)
		size_t map_calls;
	} span_use[64];
	//! Per size class statistics (only if ENABLE_STATISTICS=1)
	struct {
		//! Current number of allocations
		size_t alloc_current;
		//! Peak number of allocations
		size_t alloc_peak;
		//! Total number of allocations
		size_t alloc_total;
		//! Total number of frees
		size_t free_total;
		//! Number of spans transitioned to cache
		size_t spans_to_cache;
		//! Number of spans transitioned from cache
		size_t spans_from_cache;
		//! Number of spans transitioned from reserved state
		size_t spans_from_reserved;
		//! Number of raw memory map calls (not hitting the reserve spans but resulting in actual OS mmap calls)
		size_t map_calls;
	} size_use[128];
} rpmalloc_thread_statistics_t;

//! Heap type
typedef struct BeHeap BeHeap;

typedef struct rpmalloc_config_t {
	//! Size of memory pages. The page size MUST be a power of two. All memory mapping
	//  requests to memory_map will be made with size set to a multiple of the page size.
	//  Set to 0 to use the OS default page size.
	size_t page_size;
	//! Enable use of large/huge pages. If this flag is set to non-zero and page size is
	//  zero, the allocator will try to enable huge pages and auto detect the configuration.
	//  If this is set to non-zero and page_size is also non-zero, the allocator will
	//  assume huge pages have been configured and enabled prior to initializing the
	//  allocator.
	//  For Windows, see https://docs.microsoft.com/en-us/windows/desktop/memory/large-page-support
	//  For Linux, see https://www.kernel.org/doc/Documentation/vm/hugetlbpage.txt
	int enable_huge_pages;
	//! Disable decommitting unused pages when allocator determines the memory pressure
	//  is low and there is enough active pages cached. If set to 1, keep all pages committed.
	int disable_decommit;
	//! Allocated pages names for systems supporting it to be able to distinguish among anonymous regions.
	const char* page_name;
	//! Allocated huge pages names for systems supporting it to be able to distinguish among anonymous regions.
	const char* huge_page_name;
	//! Unmap all memory on finalize if set to 1. Normally you can let the OS unmap all pages
	//  when process exits, but if using rpmalloc in a dynamic library you might want to unmap
	//  all pages when the dynamic library unloads to avoid process memory leaks and bloat.
	int unmap_on_finalize;
#if defined(__linux__) || defined(__ANDROID__)
	///! Allows to disable the Transparent Huge Page feature on Linux on a process basis,
	///  rather than enabling/disabling system-wise (done via /sys/kernel/mm/transparent_hugepage/enabled).
	///  It can possibly improve performance and reduced allocation overhead in some contexts, albeit
	///  THP is usually enabled by default.
	int disable_thp;
#endif
} rpmalloc_config_t;

//! Initialize allocator
RPMALLOC_EXPORT int
rpmalloc_initialize(void);

//! Initialize allocator
RPMALLOC_EXPORT int
rpmalloc_initialize_config(rpmalloc_config_t* config);

//! Get allocator configuration
RPMALLOC_EXPORT const rpmalloc_config_t*
rpmalloc_config(void);

//! Get per-thread statistics
RPMALLOC_EXPORT void
rpmalloc_thread_statistics(rpmalloc_thread_statistics_t* stats);

//! Get global statistics
RPMALLOC_EXPORT void
rpmalloc_global_statistics(rpmalloc_global_statistics_t* stats);

//! Dump all statistics in human readable format to file (should be a FILE*)
RPMALLOC_EXPORT void
rpmalloc_dump_statistics(void *file);

//! Query the usable size of the given memory block (from given pointer to the end of block)
RPMALLOC_EXPORT size_t
rpmalloc_usable_size(void *ptr);

//! Heap API is implemented with the strict assumption that only one single thread will call heap functions for a given
//  heap at any given time, no functions are thread safe.
void BeInitHeap(BeHeap *heap);

//! Allocate a memory block of at least the given size using the given heap.
RPMALLOC_EXPORT RPMALLOC_ALLOCATOR void*
rpmalloc_heap_alloc(BeHeap *heap, size_t size) RPMALLOC_ATTRIB_MALLOC RPMALLOC_ATTRIB_ALLOC_SIZE(2);

//! Allocate a memory block of at least the given size using the given heap. The returned
//  block will have the requested alignment. Alignment must be a power of two and a multiple of sizeof(void*),
//  and should ideally be less than memory page size. A caveat of rpmalloc
//  internals is that this must also be strictly less than the span size (default 64KiB).
RPMALLOC_EXPORT RPMALLOC_ALLOCATOR void*
rpmalloc_heap_aligned_alloc(BeHeap *heap, size_t alignment, size_t size) RPMALLOC_ATTRIB_MALLOC
    RPMALLOC_ATTRIB_ALLOC_SIZE(3);

//! Allocate a memory block of at least the given size using the given heap and zero initialize it.
RPMALLOC_EXPORT RPMALLOC_ALLOCATOR void*
rpmalloc_heap_calloc(BeHeap *heap, size_t num, size_t size) RPMALLOC_ATTRIB_MALLOC
    RPMALLOC_ATTRIB_ALLOC_SIZE2(2, 3);

//! Allocate a memory block of at least the given size using the given heap and zero initialize it. The returned
//  block will have the requested alignment. Alignment must either be zero, or a power of two and a multiple of
//  sizeof(void*), and should ideally be less than memory page size. A caveat of rpmalloc internals is that this must
//  also be strictly less than the span size (default 64KiB).
RPMALLOC_EXPORT RPMALLOC_ALLOCATOR void*
rpmalloc_heap_aligned_calloc(BeHeap *heap, size_t alignment, size_t num, size_t size) RPMALLOC_ATTRIB_MALLOC
    RPMALLOC_ATTRIB_ALLOC_SIZE2(3, 4);

//! Reallocate the given block to at least the given size. The memory block MUST be allocated
//  by the same heap given to this function.
RPMALLOC_EXPORT RPMALLOC_ALLOCATOR void*
rpmalloc_heap_realloc(BeHeap *heap, void *ptr, size_t size, unsigned int flags) RPMALLOC_ATTRIB_MALLOC
    RPMALLOC_ATTRIB_ALLOC_SIZE(3);

//! Reallocate the given block to at least the given size. The memory block MUST be allocated
//  by the same heap given to this function. The returned block will have the requested alignment.
//  Alignment must be either zero, or a power of two and a multiple of sizeof(void*), and should ideally be
//  less than memory page size. A caveat of rpmalloc internals is that this must also be strictly less than
//  the span size (default 64KiB).
RPMALLOC_EXPORT RPMALLOC_ALLOCATOR void*
rpmalloc_heap_aligned_realloc(BeHeap *heap, void *ptr, size_t alignment, size_t size,
                              unsigned int flags) RPMALLOC_ATTRIB_MALLOC RPMALLOC_ATTRIB_ALLOC_SIZE(4);

//! Free the given memory block from the given heap. The memory block MUST be allocated
//  by the same heap given to this function.
RPMALLOC_EXPORT void
rpmalloc_heap_free(BeHeap *heap, void *ptr);

//! Free all memory allocated by the heap
RPMALLOC_EXPORT void
rpmalloc_heap_free_all(BeHeap *heap);

//! Returns which heap the given pointer is allocated on
RPMALLOC_EXPORT BeHeap*
rpmalloc_get_heap_for_ptr(void *ptr);

/* rpmalloc.c  -  Memory allocator  -  Public Domain  -  2016-2020 Mattias
 * Jansson
 *
 * This library provides a cross-platform lock free thread caching malloc
 * implementation in C11. The latest source code is always available at
 *
 * https://github.com/mjansson/rpmalloc
 *
 * This library is put in the public domain; you can redistribute it and/or
 * modify it without any restrictions.
 *
 */

#include <stdatomic.h>

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wunused-macros"
#pragma clang diagnostic ignored "-Wunused-function"
#if __has_warning("-Wreserved-identifier")
#pragma clang diagnostic ignored "-Wreserved-identifier"
#endif
#if __has_warning("-Wstatic-in-inline")
#pragma clang diagnostic ignored "-Wstatic-in-inline"
#endif
#if __has_warning("-Wunsafe-buffer-usage")
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage"
#endif
#endif

#if defined(_WIN32) || defined(__WIN32__) || defined(_WIN64)
#define PLATFORM_WINDOWS 1
#define PLATFORM_POSIX 0
#else
#define PLATFORM_WINDOWS 0
#define PLATFORM_POSIX 1
#endif

#define NOINLINE __attribute__((noinline))

#if PLATFORM_WINDOWS
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunknown-pragmas"
#define align aligned
#include "win32/process.h"
#include "win32/file.h"
#include "win32/io.h"
#include "win32/sysinfo.h"
#include "win32/dbghelp.h"
#include "win32/misc.h"
#undef align
#pragma clang diagnostic pop
#endif
#if PLATFORM_POSIX
#include <sys/mman.h>
#include <sched.h>
#include <unistd.h>
#include <pthread.h>
static pthread_key_t pthread_key;
#ifdef __FreeBSD__
#include <sys/sysctl.h>
#define MAP_HUGETLB MAP_ALIGNED_SUPER
#ifndef PROT_MAX
#define PROT_MAX(f) 0
#endif
#else
#define PROT_MAX(f) 0
#endif
#ifdef __sun
extern int
madvise(caddr_t, size_t, int);
#endif
#ifndef MAP_UNINITIALIZED
#define MAP_UNINITIALIZED 0
#endif
#endif

#if defined(__linux__) || defined(__ANDROID__)
#include <sys/prctl.h>
#if !defined(PR_SET_VMA)
#define PR_SET_VMA 0x53564d41
#define PR_SET_VMA_ANON_NAME 0
#endif
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE && !TARGET_OS_SIMULATOR
#include <mach/mach_vm.h>
#include <mach/vm_statistics.h>
#endif
#include <pthread.h>
#endif
#if defined(__HAIKU__) || defined(__TINYC__)
#include <pthread.h>
#endif

#include <limits.h>
#if (INTPTR_MAX > INT32_MAX)
#define ARCH_64BIT 1
#define ARCH_32BIT 0
#else
#define ARCH_64BIT 0
#define ARCH_32BIT 1
#endif

#define pointer_offset(ptr, ofs) (void*)((char*)(ptr) + (ptrdiff_t)(ofs))
#define pointer_diff(first, second) (ptrdiff_t)((const char*)(first) - (const char*)(second))

////////////
///
/// Build time configurable limits
///
//////

#ifndef ENABLE_STATISTICS
//! Enable statistics
#define ENABLE_STATISTICS 0
#endif

////////////
///
/// Built in size configurations
///
//////

#define PAGE_HEADER_SIZE 128
#define SPAN_HEADER_SIZE PAGE_HEADER_SIZE

#define SMALL_GRANULARITY 16

#define SMALL_BLOCK_SIZE_LIMIT (4 * 1024)
#define MEDIUM_BLOCK_SIZE_LIMIT (256 * 1024)
#define LARGE_BLOCK_SIZE_LIMIT (8 * 1024 * 1024)

#define SMALL_SIZE_CLASS_COUNT 73
#define MEDIUM_SIZE_CLASS_COUNT 24
#define LARGE_SIZE_CLASS_COUNT 20
#define SIZE_CLASS_COUNT (SMALL_SIZE_CLASS_COUNT + MEDIUM_SIZE_CLASS_COUNT + LARGE_SIZE_CLASS_COUNT)

#define SMALL_PAGE_SIZE_SHIFT 16
#define SMALL_PAGE_SIZE (1 << SMALL_PAGE_SIZE_SHIFT)
#define SMALL_PAGE_MASK (~((uintptr_t)SMALL_PAGE_SIZE - 1))
#define MEDIUM_PAGE_SIZE_SHIFT 22
#define MEDIUM_PAGE_SIZE (1 << MEDIUM_PAGE_SIZE_SHIFT)
#define MEDIUM_PAGE_MASK (~((uintptr_t)MEDIUM_PAGE_SIZE - 1))
#define LARGE_PAGE_SIZE_SHIFT 26
#define LARGE_PAGE_SIZE (1 << LARGE_PAGE_SIZE_SHIFT)
#define LARGE_PAGE_MASK (~((uintptr_t)LARGE_PAGE_SIZE - 1))

#define SPAN_SIZE (256 * 1024 * 1024)
#define SPAN_MASK (~((uintptr_t)(SPAN_SIZE - 1)))

////////////
///
/// Utility macros
///
//////

#define RPMALLOC_TOSTRING_M(x) #x
#define RPMALLOC_TOSTRING(x) RPMALLOC_TOSTRING_M(x)
#define rpmalloc_assert(truth, message) assert((truth) && (message))

////////////
///
/// Low level abstractions
///
//////

static inline
size_t rpmalloc_clz(uintptr_t x)
{
	return (size_t)clz(x);
}

static inline
void wait_spin(void)
{
	_mm_pause();
}

#define memcpy_const(x, y, s) __builtin_memcpy_inline(x, y, s)

#define memset_const(x, y, s) __builtin_memset_inline(x, y, s)

////////////
///
/// Data types
///
//////

//! A memory heap, per thread
typedef struct BeHeap BeHeap;
//! Span of memory pages
typedef struct HeapSpan HeapSpan;
//! Memory page
typedef struct HeapPage HeapPage;
//! Memory block
typedef struct block_t block_t;
//! Size class for a memory block
typedef struct size_class_t size_class_t;

//! Memory page type
typedef enum page_type_t {
	PAGE_SMALL,   // 64KiB
	PAGE_MEDIUM,  // 4MiB
	PAGE_LARGE,   // 64MiB
	PAGE_HUGE
} page_type_t;

//! Block size class
struct size_class_t {
	//! Size of blocks in this class
	uint32_t block_size;
	//! Number of blocks in each chunk
	uint32_t block_count;
};

//! A memory block
struct block_t {
	//! Next block in list
	block_t* next;
};

//! A page contains blocks of a given size
struct HeapPage {
	//! Size class of blocks
	uint32_t size_class;
	//! Block size
	uint32_t block_size;
	//! Block count
	uint32_t block_count;
	//! Block initialized count
	uint32_t block_initialized;
	//! Block used count
	uint32_t block_used;
	//! Page type
	page_type_t page_type;
	//! Flag set if part of heap full list
	uint32_t is_full : 1;
	//! Flag set if part of heap free list
	uint32_t is_free : 1;
	//! Flag set if blocks are zero initialied
	uint32_t is_zero : 1;
	//! Flag set if memory pages have been decommitted
	uint32_t is_decommitted : 1;
	//! Flag set if containing aligned blocks
	uint32_t has_aligned_block : 1;
	//! Fast combination flag for either huge, fully allocated or has aligned blocks
	uint32_t generic_free : 1;
	//! Local free list count
	uint32_t local_free_count;
	//! Local free list
	block_t* local_free;
	//! Owning heap
	BeHeap *heap;
	//! Next page in list
	HeapPage *next;
	//! Previous page in list
	HeapPage *prev;
	//! Multithreaded free list, block index is in low 32 bit, list count is high 32 bit
	atomic_ullong thread_free;
};

//! A span contains pages of a given type
struct HeapSpan {
	//! Page header
	HeapPage page;
	//! Owning heap
	BeHeap *heap;
	//! Page address mask
	uintptr_t page_address_mask;
	//! Number of pages initialized
	uint32_t page_initialized;
	//! Number of pages in use
	uint32_t page_count;
	//! Number of bytes per page
	uint32_t page_size;
	//! Page type
	page_type_t page_type;
	//! Offset to start of mapped memory region
	uint32_t offset;
	//! Mapped size
	uint64_t mapped_size;
	//! Next span in list
	HeapSpan *next;
};

// Control structure for a heap, either a thread heap or a first class heap if enabled
struct BeHeap {
	//! Heap local free list for small size classes
	block_t* local_free[SIZE_CLASS_COUNT];
	//! Available non-full pages for each size class
	HeapPage *page_available[SIZE_CLASS_COUNT];
	//! Free pages for each page type
	HeapPage *page_free[3];
	//! Free but still committed page count for each page tyoe
	uint32_t page_free_commit_count[3];
	//! Multithreaded free list
	atomic_uintptr_t thread_free[3];
	//! Available partially initialized spans for each page type
	HeapSpan *span_partial[3];
	//! Spans in full use for each page type
	HeapSpan *span_used[4];
	//! Heap base address
	u8 *mark;
	//! Finalization state flag
	uint32_t finalize;
};

_Static_assert(sizeof(HeapPage) <= PAGE_HEADER_SIZE, "Invalid page header size");
_Static_assert(sizeof(HeapSpan) <= SPAN_HEADER_SIZE, "Invalid span header size");
_Static_assert(sizeof(BeHeap) <= 4096, "Invalid heap size");

////////////
///
/// Global data
///
//////

//! Initialized flag
static int global_rpmalloc_initialized;
//! Current configuration
static rpmalloc_config_t global_config = {0};

//! Size classes
#define SCLASS(n) \
	{ (n * SMALL_GRANULARITY), (SMALL_PAGE_SIZE - PAGE_HEADER_SIZE) / (n * SMALL_GRANULARITY) }
#define MCLASS(n) \
	{ (n * SMALL_GRANULARITY), (MEDIUM_PAGE_SIZE - PAGE_HEADER_SIZE) / (n * SMALL_GRANULARITY) }
#define LCLASS(n) \
	{ (n * SMALL_GRANULARITY), (LARGE_PAGE_SIZE - PAGE_HEADER_SIZE) / (n * SMALL_GRANULARITY) }
static const size_class_t global_size_class[SIZE_CLASS_COUNT] = {
    SCLASS(1),      SCLASS(1),      SCLASS(2),      SCLASS(3),      SCLASS(4),      SCLASS(5),      SCLASS(6),
    SCLASS(7),      SCLASS(8),      SCLASS(9),      SCLASS(10),     SCLASS(11),     SCLASS(12),     SCLASS(13),
    SCLASS(14),     SCLASS(15),     SCLASS(16),     SCLASS(17),     SCLASS(18),     SCLASS(19),     SCLASS(20),
    SCLASS(21),     SCLASS(22),     SCLASS(23),     SCLASS(24),     SCLASS(25),     SCLASS(26),     SCLASS(27),
    SCLASS(28),     SCLASS(29),     SCLASS(30),     SCLASS(31),     SCLASS(32),     SCLASS(33),     SCLASS(34),
    SCLASS(35),     SCLASS(36),     SCLASS(37),     SCLASS(38),     SCLASS(39),     SCLASS(40),     SCLASS(41),
    SCLASS(42),     SCLASS(43),     SCLASS(44),     SCLASS(45),     SCLASS(46),     SCLASS(47),     SCLASS(48),
    SCLASS(49),     SCLASS(50),     SCLASS(51),     SCLASS(52),     SCLASS(53),     SCLASS(54),     SCLASS(55),
    SCLASS(56),     SCLASS(57),     SCLASS(58),     SCLASS(59),     SCLASS(60),     SCLASS(61),     SCLASS(62),
    SCLASS(63),     SCLASS(64),     SCLASS(80),     SCLASS(96),     SCLASS(112),    SCLASS(128),    SCLASS(160),
    SCLASS(192),    SCLASS(224),    SCLASS(256),    MCLASS(320),    MCLASS(384),    MCLASS(448),    MCLASS(512),
    MCLASS(640),    MCLASS(768),    MCLASS(896),    MCLASS(1024),   MCLASS(1280),   MCLASS(1536),   MCLASS(1792),
    MCLASS(2048),   MCLASS(2560),   MCLASS(3072),   MCLASS(3584),   MCLASS(4096),   MCLASS(5120),   MCLASS(6144),
    MCLASS(7168),   MCLASS(8192),   MCLASS(10240),  MCLASS(12288),  MCLASS(14336),  MCLASS(16384),  LCLASS(20480),
    LCLASS(24576),  LCLASS(28672),  LCLASS(32768),  LCLASS(40960),  LCLASS(49152),  LCLASS(57344),  LCLASS(65536),
    LCLASS(81920),  LCLASS(98304),  LCLASS(114688), LCLASS(131072), LCLASS(163840), LCLASS(196608), LCLASS(229376),
    LCLASS(262144), LCLASS(327680), LCLASS(393216), LCLASS(458752), LCLASS(524288)};

//! Threshold number of pages for when free pages are decommitted
static uint32_t global_page_free_overflow[4] = {16, 8, 2, 0};

//! Number of pages to retain when free page threshold overflows
static uint32_t global_page_free_retain[4] = {4, 2, 1, 0};

//! OS huge page support
static int os_huge_pages;
//! OS memory map granularity
static size_t os_map_granularity;
//! OS memory page size
static size_t os_page_size;

static
void heap_page_free_decommit(BeHeap *heap, uint32_t page_type, uint32_t page_retain_count);

//! Get the size class from given size in bytes for tiny blocks (below 16 times the minimum granularity)
static inline
uint32_t get_size_class_tiny(size_t size)
{
	return (((uint32_t)size + (SMALL_GRANULARITY - 1)) / SMALL_GRANULARITY);
}

//! Get the size class from given size in bytes
static inline
uint32_t get_size_class(size_t size)
{
	uintptr_t minblock_count = (size + (SMALL_GRANULARITY - 1)) / SMALL_GRANULARITY;
	// For sizes up to 64 times the minimum granularity (i.e 1024 bytes) the size class is equal to number of such
	// blocks
	if (size <= (SMALL_GRANULARITY * 64)) {
		rpmalloc_assert(global_size_class[minblock_count].block_size >= size, "Size class misconfiguration");
		return (uint32_t)(minblock_count ? minblock_count : 1);
	}
	--minblock_count;
	// Calculate position of most significant bit, since minblock_count now guaranteed to be > 64 this position is
	// guaranteed to be >= 6
#if ARCH_64BIT
	const uint32_t most_significant_bit = (uint32_t)(63 - (int)rpmalloc_clz(minblock_count));
#else
	const uint32_t most_significant_bit = (uint32_t)(31 - (int)rpmalloc_clz(minblock_count));
#endif
	// Class sizes are of the bit format [..]000xxx000[..] where we already have the position of the most significant
	// bit, now calculate the subclass from the remaining two bits
	const uint32_t subclass_bits = (minblock_count >> (most_significant_bit - 2)) & 0x03;
	const uint32_t class_idx = (uint32_t)((most_significant_bit << 2) + subclass_bits) + 41;
	rpmalloc_assert((class_idx >= SIZE_CLASS_COUNT) || (global_size_class[class_idx].block_size >= size),
	                "Size class misconfiguration");
	rpmalloc_assert((class_idx >= SIZE_CLASS_COUNT) || (global_size_class[class_idx - 1].block_size < size),
	                "Size class misconfiguration");
	return class_idx;
}

static inline
page_type_t get_page_type(uint32_t size_class)
{
	if (size_class < SMALL_SIZE_CLASS_COUNT) {
		return PAGE_SMALL;
	} else if (size_class < (SMALL_SIZE_CLASS_COUNT + MEDIUM_SIZE_CLASS_COUNT)) {
		return PAGE_MEDIUM;
	} else if (size_class < SIZE_CLASS_COUNT) {
		return PAGE_LARGE;
	} else {
		return PAGE_HUGE;
	}
}

static inline
size_t get_page_aligned_size(size_t size)
{
	size_t unalign = size % global_config.page_size;
	if (unalign) {
		size += global_config.page_size - unalign;
	}
	return size;
}

////////////
///
/// OS entry points
///
//////

void *ReserveMoreHeap(BeHeap *heap, size_t size, size_t alignment, size_t *mapped_size)
{
	assert(((uptr)heap->mark & (alignment - 1)) == 0);
	if (size & (alignment - 1)) {
		size = (size & ~(alignment - 1)) + alignment;
	}
	*mapped_size = size;
	void *addr = heap->mark;
	heap->mark += size;
	return addr;
}

void ShrinkHeap(BeHeap *heap, void *address, size_t size)
{
	assert((uptr)address + size == (uptr)heap->mark);
	heap->mark -= size;
}

void CommitRegion(BeHeap *heap, void *address, size_t size)
{
	(void)heap;
	void *ok = VirtualAlloc(address, size, MEM_COMMIT, PAGE_READWRITE);
	assert(ok);
}

void DecommitRegion(BeHeap *heap, void *address, size_t size)
{
	(void)heap;
	i32 ok = VirtualFree(address, size, MEM_DECOMMIT);
	assert(ok);
}

////////////
///
/// Page interface
///
//////

static inline
HeapSpan *page_get_span(HeapPage *page)
{
	return (HeapSpan *)((uintptr_t)page & SPAN_MASK);
}

static inline
size_t page_get_size(HeapPage *page)
{
	switch (page->page_type)
	{
	case PAGE_SMALL:
		return SMALL_PAGE_SIZE;
	case PAGE_MEDIUM:
		return MEDIUM_PAGE_SIZE;
	case PAGE_LARGE:
		return LARGE_PAGE_SIZE;
	default:
		return page_get_span(page)->page_size;
	}
}

static inline
int page_is_thread_heap(HeapPage *page)
{
	return 1;
}

static inline
block_t* page_block_start(HeapPage *page)
{
	return pointer_offset(page, PAGE_HEADER_SIZE);
}

static inline
block_t* page_block(HeapPage *page, uint32_t block_index)
{
	return pointer_offset(page, PAGE_HEADER_SIZE + (page->block_size * block_index));
}

static inline
uint32_t page_block_index(HeapPage *page, block_t* block)
{
	block_t* block_first = page_block_start(page);
	return (uint32_t)pointer_diff(block, block_first) / page->block_size;
}

static inline
uint32_t page_block_from_thread_free_list(HeapPage *page, uint64_t token, block_t **block)
{
	uint32_t block_index = (uint32_t)(token & 0xFFFFFFFFULL);
	uint32_t list_count = (uint32_t)((token >> 32ULL) & 0xFFFFFFFFULL);
	*block = list_count ? page_block(page, block_index) : 0;
	return list_count;
}

static inline
uint64_t page_block_to_thread_free_list(HeapPage *page, uint32_t block_index, uint32_t list_count)
{
	(void)page;
	return ((uint64_t)list_count << 32ULL) | (uint64_t)block_index;
}

static inline
block_t* page_block_realign(HeapPage *page, block_t* block)
{
	void *blocks_start = page_block_start(page);
	uint32_t block_offset = (uint32_t)pointer_diff(block, blocks_start);
	return pointer_offset(block, -(int32_t)(block_offset % page->block_size));
}

static
block_t* page_get_local_free_block(HeapPage *page)
{
	block_t* block = page->local_free;
	page->local_free = block->next;
	--page->local_free_count;
	++page->block_used;
	return block;
}

static inline
void page_decommit_memory_pages(HeapPage *page) {
	if (page->is_decommitted) {
		return;
	}
	void *extra_page = pointer_offset(page, global_config.page_size);
	size_t extra_page_size = page_get_size(page) - global_config.page_size;
	DecommitRegion(page->heap, extra_page, extra_page_size);
	page->is_decommitted = 1;
}

static inline
void page_commit_memory_pages(BeHeap *heap, HeapPage *page)
{
	if (!page->is_decommitted) {
		return;
	}
	void *extra_page = pointer_offset(page, global_config.page_size);
	size_t extra_page_size = page_get_size(page) - global_config.page_size;
	CommitRegion(heap, extra_page, extra_page_size);
	page->is_decommitted = 0;
#if !defined(__APPLE__)
	// When page is recommitted, the blocks in the second memory page and forward
	// will be zeroed out by OS - take advantage in zalloc/calloc calls and make sure
	// blocks in first page is zeroed out
	void *first_page = pointer_offset(page, PAGE_HEADER_SIZE);
	memset(first_page, 0, global_config.page_size - PAGE_HEADER_SIZE);
	page->is_zero = 1;
#endif
}

static
void page_available_to_free(HeapPage *page)
{
	rpmalloc_assert(page->is_full == 0, "Page full flag internal failure");
	rpmalloc_assert(page->is_decommitted == 0, "Page decommitted flag internal failure");
	BeHeap *heap = page->heap;
	if (heap->page_available[page->size_class] == page) {
		heap->page_available[page->size_class] = page->next;
	} else {
		page->prev->next = page->next;
		if (page->next) {
			page->next->prev = page->prev;
		}
	}
	page->is_free = 1;
	page->is_zero = 0;
	page->next = heap->page_free[page->page_type];
	heap->page_free[page->page_type] = page;
	if (++heap->page_free_commit_count[page->page_type] >= global_page_free_overflow[page->page_type]) {
		heap_page_free_decommit(heap, page->page_type, global_page_free_retain[page->page_type]);
	}
}

static
void page_full_to_available(HeapPage *page) {
	rpmalloc_assert(page->is_full == 1, "Page full flag internal failure");
	rpmalloc_assert(page->is_decommitted == 0, "Page decommitted flag internal failure");
	BeHeap *heap = page->heap;
	page->next = heap->page_available[page->size_class];
	if (page->next) {
		page->next->prev = page;
	}
	heap->page_available[page->size_class] = page;
	page->is_full = 0;
	if (page->has_aligned_block == 0) {
		page->generic_free = 0;
	}
}

static
void page_full_to_free_on_new_heap(HeapPage *page, BeHeap *heap)
{
	rpmalloc_assert(page->is_full == 1, "Page full flag internal failure");
	rpmalloc_assert(page->is_decommitted == 0, "Page decommitted flag internal failure");
	page->is_full = 0;
	page->is_free = 1;
	page->heap = heap;
	atomic_store_explicit(&page->thread_free, 0, memory_order_release);
	page->next = heap->page_free[page->page_type];
	heap->page_free[page->page_type] = page;
	if (++heap->page_free_commit_count[page->page_type] >= global_page_free_overflow[page->page_type]) {
		heap_page_free_decommit(heap, page->page_type, global_page_free_retain[page->page_type]);
	}
}

static void
page_available_to_full(HeapPage *page) {
	BeHeap *heap = page->heap;
	if (heap->page_available[page->size_class] == page) {
		heap->page_available[page->size_class] = page->next;
	} else {
		page->prev->next = page->next;
		if (page->next) {
			page->next->prev = page->prev;
		}
	}
	page->is_full = 1;
	page->is_zero = 0;
	page->generic_free = 1;
}

static inline
void page_put_local_free_block(HeapPage *page, block_t* block)
{
	block->next = page->local_free;
	page->local_free = block;
	++page->local_free_count;
	if (unlikely(--page->block_used == 0)) {
		page_available_to_free(page);
	} else if (unlikely(page->is_full != 0)) {
		page_full_to_available(page);
	}
}

static NOINLINE
void page_adopt_thread_free_block_list(HeapPage *page)
{
	if (page->local_free) return;
	unsigned long long thread_free = atomic_load_explicit(&page->thread_free, memory_order_acquire);
	if (thread_free != 0) {
		// Other threads can only replace with another valid list head, this will never change to 0 in other threads
		while (!atomic_compare_exchange_weak_explicit(&page->thread_free, &thread_free, 0, memory_order_acquire,
		                                              memory_order_relaxed))
			wait_spin();
		page->local_free_count = page_block_from_thread_free_list(page, thread_free, &page->local_free);
		rpmalloc_assert(page->local_free_count <= page->block_used, "Page thread free list count internal failure");
		page->block_used -= page->local_free_count;
	}
}

static NOINLINE
void page_put_thread_free_block(HeapPage *page, block_t* block)
{
	atomic_thread_fence(memory_order_acquire);
	if (page->is_full) {
		// Page is full, put the block in the heap thread free list instead, otherwise
		// the heap will not pick up the free blocks until a thread local free happens
		BeHeap *heap = page->heap;
		uintptr_t prev_head = atomic_load_explicit(&heap->thread_free[page->page_type], memory_order_relaxed);
		block->next = (void*)prev_head;
		while (!atomic_compare_exchange_weak_explicit(&heap->thread_free[page->page_type], &prev_head, (uintptr_t)block,
		                                              memory_order_release, memory_order_relaxed)) {
			block->next = (void*)prev_head;
			wait_spin();
		}
	} else {
		unsigned long long prev_thread_free = atomic_load_explicit(&page->thread_free, memory_order_relaxed);
		uint32_t block_index = page_block_index(page, block);
		rpmalloc_assert(page_block(page, block_index) == block, "Block pointer is not aligned to start of block");
		uint32_t list_size = page_block_from_thread_free_list(page, prev_thread_free, &block->next) + 1;
		uint64_t thread_free = page_block_to_thread_free_list(page, block_index, list_size);
		while (!atomic_compare_exchange_weak_explicit(&page->thread_free, &prev_thread_free, thread_free,
		                                              memory_order_release, memory_order_relaxed)) {
			list_size = page_block_from_thread_free_list(page, prev_thread_free, &block->next) + 1;
			thread_free = page_block_to_thread_free_list(page, block_index, list_size);
			wait_spin();
		}
	}
}

static
void page_push_local_free_to_heap(HeapPage *page)
{
	// Push the page free list as the fast track list of free blocks for heap
	page->heap->local_free[page->size_class] = page->local_free;
	page->block_used += page->local_free_count;
	page->local_free = 0;
	page->local_free_count = 0;
}

static NOINLINE
void *page_initialize_blocks(HeapPage *page)
{
	rpmalloc_assert(page->block_initialized < page->block_count, "Block initialization internal failure");
	block_t* block = page_block(page, page->block_initialized);
	++page->block_initialized;
	++page->block_used;

	if ((page->page_type == PAGE_SMALL) && (page->block_size < (global_config.page_size >> 1))) {
		// Link up until next memory page in free list
		void *memory_page_start = (void*)((uintptr_t)block & ~(uintptr_t)(global_config.page_size - 1));
		void *memory_page_next = pointer_offset(memory_page_start, global_config.page_size);
		block_t* free_block = pointer_offset(block, page->block_size);
		block_t* first_block = free_block;
		block_t* last_block = free_block;
		uint32_t list_count = 0;
		uint32_t max_list_count = page->block_count - page->block_initialized;
		while (((void*)free_block < memory_page_next) && (list_count < max_list_count)) {
			last_block = free_block;
			free_block->next = pointer_offset(free_block, page->block_size);
			free_block = free_block->next;
			++list_count;
		}
		if (list_count) {
			last_block->next = 0;
			page->local_free = first_block;
			page->block_initialized += list_count;
			page->local_free_count = list_count;
		}
	}

	return block;
}

static inline RPMALLOC_ALLOCATOR
void *page_allocate_block(HeapPage *page)
{
	block_t* block = (page->local_free != 0) ? page_get_local_free_block(page) : 0;
	if (unlikely(block == 0)) {
		if (atomic_load_explicit(&page->thread_free, memory_order_acquire) != 0) {
			page_adopt_thread_free_block_list(page);
			block = (page->local_free != 0) ? page_get_local_free_block(page) : 0;
		}
		if (block == 0) {
			block = page_initialize_blocks(page);
		}
	}

	rpmalloc_assert(page->block_used <= page->block_count, "Page block use counter out of sync");
	if (page->local_free && !page->heap->local_free[page->size_class]) {
		page_push_local_free_to_heap(page);
	}

	// The page might be full when free list has been pushed to heap local free list,
	// check if there is a thread free list to adopt
	if (page->block_used == page->block_count) {
		page_adopt_thread_free_block_list(page);
	}

	if (page->block_used == page->block_count) {
		// Page is now fully utilized
		rpmalloc_assert(!page->is_full, "Page block use counter out of sync with full flag");
		page_available_to_full(page);
	}

	return block;
}

////////////
///
/// Span interface
///
//////

static inline
HeapPage *span_get_page_from_block(HeapSpan *span, void *block)
{
	return (HeapPage *)((uintptr_t)block & span->page_address_mask);
}

//! Find or allocate a page from the given span
static inline
HeapPage *span_allocate_page(HeapSpan *span)
{
	// Allocate path, initialize a new chunk of memory for a page in the given span
	rpmalloc_assert(span->page_initialized < span->page_count, "Page initialization internal failure");
	BeHeap *heap = span->heap;
	HeapPage *page = pointer_offset(span, span->page_size * span->page_initialized);

	// The first page is always committed on initial span map of memory
	if (span->page_initialized) {
		CommitRegion(heap, page, span->page_size);
	}
	++span->page_initialized;

	page->page_type = span->page_type;
	page->is_zero = 1;
	page->heap = heap;
	rpmalloc_assert(page_is_thread_heap(page), "Page owner thread mismatch");

	if (span->page_initialized == span->page_count) {
		// Span fully utilized
		rpmalloc_assert(span == heap->span_partial[span->page_type], "Span partial tracking out of sync");
		heap->span_partial[span->page_type] = 0;

		span->next = heap->span_used[span->page_type];
		heap->span_used[span->page_type] = span;
	}

	return page;
}

static NOINLINE
void span_deallocate_block(HeapSpan *span, HeapPage *page, void *block)
{
	if (unlikely(page->page_type == PAGE_HUGE)) {
		ShrinkHeap(span->heap, span, span->mapped_size);
		return;
	}

	if (page->has_aligned_block) {
		// Realign pointer to block start
		block = page_block_realign(page, block);
	}

	int is_thread_local = page_is_thread_heap(page);
	if (likely(is_thread_local != 0)) {
		page_put_local_free_block(page, block);
	} else {
		// Multithreaded deallocation, push to deferred deallocation list.
		page_put_thread_free_block(page, block);
	}
}

////////////
///
/// Block interface
///
//////

static inline
HeapSpan *block_get_span(block_t* block)
{
	return (HeapSpan *)((uintptr_t)block & SPAN_MASK);
}

static inline
void block_deallocate(block_t* block)
{
	HeapSpan *span = (HeapSpan *)((uintptr_t)block & SPAN_MASK);
	HeapPage *page = span_get_page_from_block(span, block);
	const int is_thread_local = page_is_thread_heap(page);

	// Optimized path for thread local free with non-huge block in page
	// that has no aligned blocks
	if (likely(is_thread_local != 0)) {
		if (likely(page->generic_free == 0)) {
			// Page is not huge, not full and has no aligned block - fast path
			block->next = page->local_free;
			page->local_free = block;
			++page->local_free_count;
			if (unlikely(--page->block_used == 0)) {
				page_available_to_free(page);
			}
		} else {
			span_deallocate_block(span, page, block);
		}
	} else {
		span_deallocate_block(span, page, block);
	}
}

static inline
size_t block_usable_size(block_t* block)
{
	HeapSpan *span = (HeapSpan *)((uintptr_t)block & SPAN_MASK);
	if (likely(span->page_type <= PAGE_LARGE)) {
		HeapPage *page = span_get_page_from_block(span, block);
		void *blocks_start = pointer_offset(page, PAGE_HEADER_SIZE);
		return page->block_size - ((size_t)pointer_diff(block, blocks_start) % page->block_size);
	} else {
		return ((size_t)span->page_size * (size_t)span->page_count) - (size_t)pointer_diff(block, span);
	}
}

////////////
///
/// Heap interface
///
//////

static
void heap_page_free_decommit(BeHeap *heap, uint32_t page_type, uint32_t page_retain_count)
{
	HeapPage *page = heap->page_free[page_type];
	while (page && page_retain_count) {
		page = page->next;
		--page_retain_count;
	}
	while (page && (page->is_decommitted == 0)) {
		page_decommit_memory_pages(page);
		--heap->page_free_commit_count[page_type];
		page = page->next;
	}
}

static inline
void heap_make_free_page_available(BeHeap *heap, uint32_t size_class, HeapPage *page)
{
	page->size_class = size_class;
	page->block_size = global_size_class[size_class].block_size;
	page->block_count = global_size_class[size_class].block_count;
	page->block_used = 0;
	page->block_initialized = 0;
	page->local_free = 0;
	page->local_free_count = 0;
	page->is_full = 0;
	page->is_free = 0;
	page->has_aligned_block = 0;
	page->generic_free = 0;
	page->heap = heap;
	HeapPage *head = heap->page_available[size_class];
	page->next = head;
	page->prev = 0;
	atomic_store_explicit(&page->thread_free, 0, memory_order_release);
	if (head) head->prev = page;
	heap->page_available[size_class] = page;
	if (page->is_decommitted) {
		page_commit_memory_pages(heap, page);
	}
}

//! Find or allocate a span for the given page type with the given size class
static inline
HeapSpan *heap_get_span(BeHeap *heap, page_type_t page_type)
{
	// Fast path, available span for given page type
	if (likely(heap->span_partial[page_type] != 0)) {
		return heap->span_partial[page_type];
	}

	// Fallback path, map more memory
	size_t mapped_size;
	HeapSpan *span = ReserveMoreHeap(heap, SPAN_SIZE, SPAN_SIZE, &mapped_size);
	if (likely(span != 0)) {
		uint32_t page_count = 0;
		uint32_t page_size = 0;
		uintptr_t page_address_mask = 0;
		if (page_type == PAGE_SMALL) {
			page_count = SPAN_SIZE / SMALL_PAGE_SIZE;
			page_size = SMALL_PAGE_SIZE;
			page_address_mask = SMALL_PAGE_MASK;
		} else if (page_type == PAGE_MEDIUM) {
			page_count = SPAN_SIZE / MEDIUM_PAGE_SIZE;
			page_size = MEDIUM_PAGE_SIZE;
			page_address_mask = MEDIUM_PAGE_MASK;
		} else {
			page_count = SPAN_SIZE / LARGE_PAGE_SIZE;
			page_size = LARGE_PAGE_SIZE;
			page_address_mask = LARGE_PAGE_MASK;
		}
		CommitRegion(heap, span, page_size);
		span->heap = heap;
		span->page_type = page_type;
		span->page_count = page_count;
		span->page_size = page_size;
		span->page_address_mask = page_address_mask;
		span->mapped_size = mapped_size;

		heap->span_partial[page_type] = span;
	}

	return span;
}

static
HeapPage *heap_get_page(BeHeap *heap, uint32_t size_class);

static
void block_deallocate(block_t* block);

static
HeapPage *heap_get_page_generic(BeHeap *heap, uint32_t size_class)
{
	page_type_t page_type = get_page_type(size_class);

	// Check if there is a free page from multithreaded deallocations
	uintptr_t block_mt = atomic_load_explicit(&heap->thread_free[page_type], memory_order_acquire);
	if (unlikely(block_mt != 0)) {
		while (!atomic_compare_exchange_weak_explicit(&heap->thread_free[page_type], &block_mt, 0, memory_order_release,
		                                              memory_order_relaxed)) {
			wait_spin();
		}
		block_t* block = (void*)block_mt;
		while (block) {
			block_t* next_block = block->next;
			block_deallocate(block);
			block = next_block;
		}
		// Retry after processing deferred thread frees
		return heap_get_page(heap, size_class);
	}

	// Check if there is a free page
	HeapPage *page = heap->page_free[page_type];
	if (likely(page != 0)) {
		heap->page_free[page_type] = page->next;
		if (page->is_decommitted == 0) {
			rpmalloc_assert(heap->page_free_commit_count[page_type] > 0, "Free committed page count out of sync");
			--heap->page_free_commit_count[page_type];
		}
		heap_make_free_page_available(heap, size_class, page);
		return page;
	}
	rpmalloc_assert(heap->page_free_commit_count[page_type] == 0, "Free committed page count out of sync");

	// Fallback path, find or allocate span for given size class
	// If thread was not initialized, the heap for the new span
	// will be different from the local heap variable in this scope
	// (which is the default heap) - so use span page heap instead
	HeapSpan *span = heap_get_span(heap, page_type);
	if (likely(span != 0)) {
		page = span_allocate_page(span);
		heap_make_free_page_available(heap, size_class, page);
	}

	return page;
}

//! Find or allocate a page for the given size class
static
HeapPage *heap_get_page(BeHeap *heap, uint32_t size_class)
{
	// Fast path, available page for given size class
	HeapPage *page = heap->page_available[size_class];
	if (likely(page != 0)) {
		return page;
	}
	return heap_get_page_generic(heap, size_class);
}

//! Pop a block from the heap local free list
static inline RPMALLOC_ALLOCATOR
void *heap_pop_local_free(BeHeap *heap, uint32_t size_class)
{
	block_t** free_list = heap->local_free + size_class;
	block_t* block = *free_list;
	if (likely(block != 0)) {
		*free_list = block->next;
	}
	return block;
}

//! Generic allocation path from heap pages, spans or new mapping
static NOINLINE RPMALLOC_ALLOCATOR
void *heap_allocate_block_small_to_large(BeHeap *heap, uint32_t size_class)
{
	HeapPage *page = heap_get_page(heap, size_class);
	if (likely(page != 0)) {
		return page_allocate_block(page);
	}
	return 0;
}

//! Generic allocation path from heap pages, spans or new mapping
static NOINLINE RPMALLOC_ALLOCATOR
void *heap_allocate_block_huge(BeHeap *heap, size_t size)
{
	size_t alloc_size = get_page_aligned_size(size + SPAN_HEADER_SIZE);
	size_t mapped_size;
	void *block = ReserveMoreHeap(heap, alloc_size, SPAN_SIZE, &mapped_size);
	if (block) {
		HeapSpan *span = block;
		CommitRegion(heap, span, alloc_size);
		span->heap = heap;
		span->page_type = PAGE_HUGE;
		span->page_size = (uint32_t)global_config.page_size;
		span->page_count = (uint32_t)(alloc_size / global_config.page_size);
		span->page_address_mask = LARGE_PAGE_MASK;
		span->mapped_size = mapped_size;
		span->page.heap = heap;
		span->page.is_full = 1;
		span->page.generic_free = 1;
		span->page.page_type = PAGE_HUGE;
		// Keep track of span if first class heap
		span->next = heap->span_used[PAGE_HUGE];
		heap->span_used[PAGE_HUGE] = span;
		void *ptr = pointer_offset(block, SPAN_HEADER_SIZE);
		return ptr;
	}
	return 0;
}

static RPMALLOC_ALLOCATOR NOINLINE
void *heap_allocate_block_generic(BeHeap *heap, size_t size)
{
	uint32_t size_class = get_size_class(size);
	if (likely(size_class < SIZE_CLASS_COUNT)) {
		block_t* block = heap_pop_local_free(heap, size_class);
		if (likely(block != 0)) {
			// Fast track with small block available in heap level local free list
			return block;
		}

		return heap_allocate_block_small_to_large(heap, size_class);
	}

	return heap_allocate_block_huge(heap, size);
}

//! Find or allocate a block of the given size
static inline RPMALLOC_ALLOCATOR
void *heap_allocate_block(BeHeap *heap, size_t size)
{
	if (size <= (SMALL_GRANULARITY * 64)) {
		uint32_t size_class = get_size_class_tiny(size);
		block_t* block = heap_pop_local_free(heap, size_class);
		if (likely(block != 0)) {
			// Fast track with small block available in heap level local free list
			return block;
		}
	}
	return heap_allocate_block_generic(heap, size);
}

static RPMALLOC_ALLOCATOR
void *heap_allocate_block_aligned(BeHeap *heap, size_t alignment, size_t size)
{
	assert(alignment < RPMALLOC_MAX_ALIGNMENT);
	assert((size + alignment) >= size);
	assert((alignment & (alignment - 1)) == 0);
	if (alignment <= SMALL_GRANULARITY) {
		return heap_allocate_block(heap, size);
	}

	size_t align_mask = alignment - 1;
	block_t* block = heap_allocate_block(heap, size + alignment);
	if ((uintptr_t)block & align_mask) {
		block = (void*)(((uintptr_t)block & ~(uintptr_t)align_mask) + alignment);
		// Mark as having aligned blocks
		HeapSpan *span = block_get_span(block);
		HeapPage *page = span_get_page_from_block(span, block);
		page->has_aligned_block = 1;
		page->generic_free = 1;
	}
	return block;
}

static
void *heap_reallocate_block(BeHeap *heap, void *block, size_t size, size_t old_size, unsigned int flags)
{
	if (block) {
		// Grab the span using guaranteed span alignment
		HeapSpan *span = block_get_span(block);
		if (likely(span->page_type <= PAGE_LARGE)) {
			// Normal sized block
			HeapPage *page = span_get_page_from_block(span, block);
			void *blocks_start = pointer_offset(page, PAGE_HEADER_SIZE);
			uint32_t block_offset = (uint32_t)pointer_diff(block, blocks_start);
			uint32_t block_idx = block_offset / page->block_size;
			void *block_origin = pointer_offset(blocks_start, (size_t)block_idx * page->block_size);
			if (!old_size) old_size = (size_t)((ptrdiff_t)page->block_size - pointer_diff(block, block_origin));
			if ((size_t)page->block_size >= size) {
				// Still fits in block, never mind trying to save memory, but preserve data if alignment changed
				if ((block != block_origin) && !(flags & RPMALLOC_NO_PRESERVE)) {
					assert(0 && "preserve not implemented");
					//__builtin_memmove(block_origin, block, old_size);
				}
				return block_origin;
			}
		} else {
			// Huge block
			void *block_start = pointer_offset(span, SPAN_HEADER_SIZE);
			if (!old_size) old_size = ((size_t)span->page_size * (size_t)span->page_count) - SPAN_HEADER_SIZE;
			if ((size < old_size) && (size > LARGE_BLOCK_SIZE_LIMIT)) {
				// Still fits in block and still huge, never mind trying to save memory,
				// but preserve data if alignment changed
				if ((block_start != block) && !(flags & RPMALLOC_NO_PRESERVE)) {
					assert(0 && "preserve not implemented");
					//__builtin_memmove(block_start, block, old_size);
				}
				return block_start;
			}
		}
	} else {
		old_size = 0;
	}

	if (!!(flags & RPMALLOC_GROW_OR_FAIL)) {
		return 0;
	}

	// Size is greater than block size or saves enough memory to resize, need to allocate a new block
	// and deallocate the old. Avoid hysteresis by overallocating if increase is small (below 37%)
	size_t lower_bound = old_size + (old_size >> 2) + (old_size >> 3);
	size_t new_size = (size > lower_bound) ? size : ((size > old_size) ? lower_bound : size);
	void *old_block = block;
	block = heap_allocate_block(heap, new_size);
	if (block && old_block) {
		if (!(flags & RPMALLOC_NO_PRESERVE)) {
			memcpy(block, old_block, old_size < new_size ? old_size : new_size);
		}
		block_deallocate(old_block);
	}

	return block;
}

static
void *heap_reallocate_block_aligned(BeHeap *heap, void *block, size_t alignment, size_t size, size_t old_size,
                              unsigned int flags)
{
	if (alignment <= SMALL_GRANULARITY) {
		return heap_reallocate_block(heap, block, size, old_size, flags);
	}

	int no_alloc = !!(flags & RPMALLOC_GROW_OR_FAIL);
	size_t usable_size = (block ? block_usable_size(block) : 0);
	if ((usable_size >= size) && !((uintptr_t)block & (alignment - 1))) {
		if (no_alloc || (size >= (usable_size / 2))) {
			return block;
		}
	}
	// Aligned alloc marks span as having aligned blocks
	void *old_block = block;
	block = (!no_alloc ? heap_allocate_block_aligned(heap, alignment, size) : 0);
	if (likely(block != 0)) {
		if (!(flags & RPMALLOC_NO_PRESERVE) && old_block) {
			if (!old_size) old_size = usable_size;
			memcpy(block, old_block, old_size < size ? old_size : size);
		}
		if (likely(old_block != 0)) {
			block_deallocate(old_block);
		}
	}
	return block;
}

static
void heap_free_all(BeHeap *heap)
{
	for (int itype = 0; itype < 3; ++itype) {
		HeapSpan *span = heap->span_partial[itype];
		while (span) {
			HeapSpan *span_next = span->next;
			ShrinkHeap(heap, span, span->mapped_size);
			span = span_next;
		}
		heap->span_partial[itype] = 0;
		heap->page_free[itype] = 0;
		heap->page_free_commit_count[itype] = 0;
		atomic_store_explicit(&heap->thread_free[itype], 0, memory_order_release);
	}
	for (int itype = 0; itype < 4; ++itype) {
		HeapSpan *span = heap->span_used[itype];
		while (span) {
			HeapSpan *span_next = span->next;
			ShrinkHeap(heap, span, span->mapped_size);
			span = span_next;
		}
		heap->span_used[itype] = 0;
	}
	Fill64(sizeof(heap->local_free), (u64 *)heap->local_free, 0);
	Fill64(sizeof(heap->page_available), (u64 *)heap->page_available, 0);
}

////////////
///
/// Extern interface
///
//////


extern
size_t rpmalloc_usable_size(void *ptr)
{
	return (ptr ? block_usable_size(ptr) : 0);
}

////////////
///
/// Initialization and finalization
///
//////

extern
int rpmalloc_initialize_config(rpmalloc_config_t *config)
{
	if (global_rpmalloc_initialized) {
		if (config)
			*config = global_config;
		return 0;
	}

	if (config)
		global_config = *config;

	int result = rpmalloc_initialize();

	if (config)
		*config = global_config;

	return result;
}

extern
int rpmalloc_initialize(void)
{
	if (global_rpmalloc_initialized) {
		return 0;
	}

	global_rpmalloc_initialized = 1;

#if PLATFORM_WINDOWS
	SYSTEM_INFO system_info;
	memset(&system_info, 0, sizeof(system_info));
	GetSystemInfo(&system_info);
	os_map_granularity = system_info.dwAllocationGranularity;
#else
	os_map_granularity = (size_t)sysconf(_SC_PAGESIZE);
#endif

#if PLATFORM_WINDOWS
	os_page_size = system_info.dwPageSize;
#else
	os_page_size = os_map_granularity;
#endif
	if (global_config.enable_huge_pages) {
#if PLATFORM_WINDOWS
		HANDLE token = 0;
		size_t large_page_minimum = 2 * 1024 * 1024;
		if (large_page_minimum) {
			OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token);
		}
		if (token) {
			LUID luid;
			if (LookupPrivilegeValueA(0, "SeLockMemoryPrivilege", &luid)) {
				TOKEN_PRIVILEGES token_privileges;
				memset(&token_privileges, 0, sizeof(token_privileges));
				token_privileges.PrivilegeCount = 1;
				token_privileges.Privileges[0].Luid = luid;
				token_privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
				if (AdjustTokenPrivileges(token, FALSE, &token_privileges, 0, 0, 0)) {
					if (GetLastError() == ERROR_SUCCESS) os_huge_pages = 1;
				}
			}
			CloseHandle(token);
		}
		if (os_huge_pages) {
			if (large_page_minimum > os_page_size) os_page_size = large_page_minimum;
			if (large_page_minimum > os_map_granularity) os_map_granularity = large_page_minimum;
		}
#endif
	} else {
		os_huge_pages = 0;
	}

	global_config.enable_huge_pages = os_huge_pages;

	if ((global_config.page_size < os_page_size)) {
		global_config.page_size = os_page_size;
	}

	if (global_config.enable_huge_pages || global_config.page_size > (256 * 1024)) {
		global_config.disable_decommit = 1;
	}

	return 0;
}

extern
const rpmalloc_config_t *rpmalloc_config(void)
{
	return &global_config;
}

void BeInitHeap(BeHeap *heap)
{
	size_t align = 256ull * 1024 * 1024;
	u8 *base = VirtualAlloc(NULL, 4ull * 1024 * 1024 * 1024 + align, MEM_RESERVE, PAGE_NOACCESS);
	if ((uptr)base & (align-1)) {
		base = (u8 *)(((uptr)base & ~(align-1)) + align);
	}
	heap->mark = base;
}

RPMALLOC_ALLOCATOR
void *rpmalloc_heap_alloc(BeHeap *heap, size_t size)
{
	return heap_allocate_block(heap, size);
}

RPMALLOC_ALLOCATOR
void *rpmalloc_heap_aligned_alloc(BeHeap *heap, size_t alignment, size_t size)
{
	return heap_allocate_block_aligned(heap, alignment, size);
}

RPMALLOC_ALLOCATOR
void *rpmalloc_heap_realloc(BeHeap *heap, void *ptr, size_t size, unsigned int flags)
{
	return heap_reallocate_block(heap, ptr, size, 0, flags);
}

RPMALLOC_ALLOCATOR
void *rpmalloc_heap_aligned_realloc(BeHeap *heap, void *ptr, size_t alignment, size_t size, unsigned int flags)
{
	assert(size + alignment >= size);
	return heap_reallocate_block_aligned(heap, ptr, alignment, size, 0, flags);
}

void rpmalloc_heap_free(BeHeap *heap, void *ptr)
{
	(void)heap;
	block_deallocate(ptr);
}

//! Free all memory allocated by the heap
void rpmalloc_heap_free_all(BeHeap *heap)
{
	heap_free_all(heap);
}

BeHeap *rpmalloc_get_heap_for_ptr(void *ptr)
{
	// Grab the span, and then the heap from the span
	HeapSpan *span = (HeapSpan *)((uintptr_t)ptr & SPAN_MASK);
	if (span)
		return span_get_page_from_block(span, ptr)->heap;
	return 0;
}

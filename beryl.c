#include "common.h"

#include "iobuf.c"

#include "bealloc.c"

#define STRINGIFY_ENUM(x,...) case x: return $S(sizeof(#x)-1,#x);

typedef enum {
	EOK,
	EMEM,
	EBADTOKEN, EPARSEERROR,
	EUNDEFINED, EREDECL,
	EBCTOOLONG, EMAXREG, ETOOMANYLOCALS, ETOOMANYCONST, EARGLIMITEXCEEDED, ETUPTOOBIG, ETOOFAR,
	ETYPERR, EARGMISMATCH, EMATCHFAILURE
} BeError;

#define LIST_TOKEN_TYPES(X) \
	X(TEOF) \
	X(TINVALID) X(TNL) \
	X(TINT) X(TATOM) X(TIDENT) \
	X(TCOMMA) X(TCOLON) X(TSEMI) X(TLPAREN) X(TRPAREN) X(TLBRAC) X(TRBRAC) X(TLCURLY) X(TRCURLY) \
	X(TPLUS) X(TMINUS) X(TSTAR) X(TPERCENT) X(TEQ) X(TASSIGN) X(TEQEQ) \
	X(TCASE) X(TDO) X(TELSE) X(TELSEIF) X(TEND) X(TFUN) X(TIF) X(TTHEN) X(TWHILE) X(TWITH)

typedef enum { LIST_TOKEN_TYPES(ENUMERATE) } TokenType;

struct StringFmt TokenName(TokenType t)
{
	switch (t)
	{
	LIST_TOKEN_TYPES(STRINGIFY_ENUM)
	}
}

typedef struct {
	ssz n;
	const u8 *name;
	u32 hash;
} Identifier;

typedef struct {
	union {
		Identifier ident;
		i32 intval;
	};
	TokenType k;
} Token;

i32 IsWhitespace(u8 c)
{
	return c == ' ' || c == '\t';
}

i32 IsDigit(u8 c)
{
	return c >= '0' && c <= '9';
}

i32 IsIdentStart(u8 c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

i32 IsIdentContinue(u8 c)
{
	return IsIdentStart(c) || IsDigit(c);
}

ssz ReadToken(ssz n, const u8 s[n], Token *t)
{
	ssz i = 0;
	while (IsWhitespace(s[i])) ++i;
	if (i >= n) {
		t->k = TEOF;
		return i;
	}
#define YIELD(tk) t->k = (tk); return i+1;
	switch (s[i])
	{
	case '\n': case '\r':
		while (s[++i] == '\n' || s[i] == '\r' || IsWhitespace(s[i]));
		t->k = TNL;
		return i;
	case ',': YIELD(TCOMMA);
	case ';': YIELD(TSEMI);
	case '(': YIELD(TLPAREN);
	case ')': YIELD(TRPAREN);
	case '[': YIELD(TLBRAC);
	case ']': YIELD(TRBRAC);
	case '{': YIELD(TLCURLY);
	case '}': YIELD(TRCURLY);
	case '+': YIELD(TPLUS);
	case '-': YIELD(TMINUS);
	case '*': YIELD(TSTAR);
	case '%': YIELD(TPERCENT);
	case '=':
		if (i+1 < n && s[i+1] == '=') {
			++i;
			YIELD(TEQEQ);
		}
		YIELD(TEQ);
	case ':':
		if (i+1 < n && s[i+1] == '=') {
			++i;
			YIELD(TASSIGN);
		} else {
			YIELD(TCOLON);
		}
	}
	if (IsIdentStart(s[i])) {
		u32 h = 5381;
		h = h * 33 ^ s[i];
		t->k = TIDENT;
		t->ident.name = s+i;
		ssz start = i;
		while (IsIdentContinue(s[++i])) h = h * 33 ^ s[i];
		t->ident.n = i - start;
		t->ident.hash = h;
		switch (i-start)
		{
		case 2:
			if (*(u16 *)(s+start) == 'od') t->k = TDO;
			else if (*(u16 *)(s+start) == 'fi') t->k = TIF;
			break;
		case 3:
			// verified there are no collisions with this hash and any 3rd valid identifier character
			if (h == 193405706 && *(u16 *)(s+start) == 'ne') t->k = TEND;
			else if (h == 193411448 && *(u16 *)(s+start) == 'uf') t->k = TFUN;
			break;
		case 4:
			switch (*(u32 *)(s+start))
			{
			case 'esac': t->k = TCASE; break;
			case 'esle': t->k = TELSE; break;
			case 'neht': t->k = TTHEN; break;
			}
			break;
		case 5:
			// verified there are no collisions with this hash and any 5th valid identifier character
			if (h == 191284826 && *(u32 *)(s+start) == 'lihw') t->k = TWHILE;
			break;
		case 6:
			if (*(u32 *)(s+start) == 'esle' && *(u16 *)(s+start+4) == 'fi') t->k = TELSEIF;
			break;
		}
		return i;
	} else if (IsDigit(s[i])) {
		i32 intval = 0;
		while (IsDigit(s[i])) intval = intval * 10 + (s[i++] - '0');
		t->k = TINT;
		t->intval = intval;
		return i;
	}
#undef YIELD
	t->k = TINVALID;
	return i;
}

typedef u32 BeValue;

// TODO: I'm not sure the thing with forcing the int tag to be zero actually helps much. we still have to shift and
// unshift for aarithmetic due to negative numbers; all this really saves is having to re-tag the resulting int. and
// unfortunately, we can't use the scaled addressing mode for tagged pointers because (obviously) the scale gets shifted
// into the rest and the tag doesn't get removed; at most we could offset the heap to counteract this? which would
// require merging fun and obj, i think. anyway, you can't have addressing modes like mov dst,[rdx+8*eax] or something,
// so we can't really easily use it to remove the tag. i think the available solutions are:
// 
// 1) make obj or fun 0, use scaled addressing to load that (and have to do a manual shift for the other one, or again
//    merge them); make int something else and just eat the re-tagging
// 2) keep int 0, merge obj and fun and offset the heap by the obj tag so that when it's shifted into the higher bits it
//    adds up to the actual heap base. have to adjust the allocator to be aware of this also. (offset by
//    sizeof(BeHeapInteral) - BE_TAG_OBJ or something, since we've already backed up by the tag offset)
// 
// boxnums also complicate this considerably, since even if we fold funs into objs we still have at least two heap
// allocated types.

enum { BE_INT_MAX = (1<<29)-1, BE_TAG_MASK = 0xe0000000, BE_FLOAT_OFFSET = 0x20000000 };
enum {
	BE_TAG_ATOM = 0xe0000000, BE_TAG_INT = 0x0, BE_TAG_IMMFLOAT1 = 0x40000000, BE_TAG_IMMFLOAT2 = 0x60000000,
	BE_TAG_BOXNUM = 0x20000000, BE_TAG_FUN = 0x80000000, BE_TAG_OBJ = 0xa0000000
};
enum {
	BE_NUMBER_CHECK_SHIFT = 31, BE_NUMBER_CHECK_CONST = 0x0,
	BE_IMMFLOAT_CHECK_SHIFT = 30, BE_IMMFLOAT_CHECK_CONST = 0x2,
	BE_HEAPOBJ_CHECK_MASK = 0x7fffffff, BE_HEAPOBJ_CHECK_CONST = 0x20000000
};

// reserve atom 0 for the "unfilled hole" marker used for unbound variables on the lhs of a pattern matching expression
const BeValue BE_HOLE = BE_TAG_ATOM | 0;

_Static_assert(BE_TAG_INT == 0);

__attribute__((always_inline))
i32 BeIsImmfloat(BeValue v)
{
	return (v >> BE_IMMFLOAT_CHECK_SHIFT) * 2 == BE_IMMFLOAT_CHECK_CONST;
}

__attribute__((always_inline))
i32 BeIsImmfloat2(BeValue a, BeValue w)
{
	return (a >> BE_IMMFLOAT_CHECK_SHIFT) + (w >> BE_IMMFLOAT_CHECK_SHIFT) == BE_IMMFLOAT_CHECK_CONST;
}

__attribute__((always_inline))
i32 BeIsNumber(BeValue v)
{
	return (v >> BE_NUMBER_CHECK_SHIFT) * 2 == BE_NUMBER_CHECK_CONST;
}

__attribute__((always_inline))
i32 BeIsNumber2(BeValue a, BeValue w)
{
	return (a >> BE_NUMBER_CHECK_SHIFT) + (w >> BE_NUMBER_CHECK_SHIFT) == BE_NUMBER_CHECK_CONST;
}

__attribute__((always_inline))
i32 BeIsHeapobj(BeValue v)
{
	return (v & BE_HEAPOBJ_CHECK_MASK) == BE_HEAPOBJ_CHECK_CONST;
}

__attribute__((always_inline))
BeValue BeFromInt(i32 n)
{
	assert(n <= BE_INT_MAX);
	return BE_TAG_INT | n;
}

__attribute__((always_inline))
i32 BeToInt(BeValue v)
{
	assert((v & BE_TAG_MASK) == BE_TAG_INT);
	struct { i32 x : 29; } s;
	return (s.x = v);  // sign extend
}

__attribute__((always_inline))
BeValue BeFromFloat(BeHeap *heap, float f)
{
	assert(0);  // TODO
	return 0;
}

__attribute__((always_inline))
float BeToFloat(BeValue v)
{
	// TODO boxnums
	assert((v >> BE_IMMFLOAT_CHECK_SHIFT) * 2 == BE_IMMFLOAT_CHECK_CONST);
	return (float)__builtin_rotateright32(v,1);
}

#define VMFUNC __attribute__((preserve_most))
struct TypeFuncs {
	VMFUNC BeValue (*Negate)(BeHeap *, BeValue);
	VMFUNC BeValue (*Add)(BeHeap *, BeValue, BeValue);
	VMFUNC BeValue (*Sub)(BeHeap *, BeValue, BeValue);
	VMFUNC BeValue (*Mul)(BeHeap *, BeValue, BeValue);
	VMFUNC BeValue (*Div)(BeHeap *, BeValue, BeValue);
	BeValue (*AddInt)(BeHeap *, BeValue, BeValue);
	BeValue (*SubInt)(BeHeap *, BeValue, BeValue);
	BeValue (*MulInt)(BeHeap *, BeValue, BeValue);
	BeValue (*DivInt)(BeHeap *, BeValue, BeValue);
};
struct TypeFuncs TYPEFUNCS[];

// OP_FMT_A_IS_DST is not a format, but for formats numerically higher than that the ~A~ field represents a destination
// register
enum { OP_FMT_000, OP_FMT_A, OP_FMT_ABI, OP_FMT_AJ, OP_FMT_AK2, OP_FMT_A_IS_DST, OP_FMT_AC, OP_FMT_AK, OP_FMT_ABC, OP_FMT_ABK };

#define LIST_OPCODES(X) \
	X(OP_HALT, OP_FMT_000) \
	X(OP_LOADCONST, OP_FMT_AK) \
	X(OP_LOADENV, OP_FMT_AK) \
	X(OP_MAKEFUN, OP_FMT_AK) \
	X(OP_PUTENV, OP_FMT_ABI) \
	X(OP_MOVE, OP_FMT_AC) \
	X(OP_CALL, OP_FMT_ABI) \
	X(OP_RET, OP_FMT_A) \
	X(OP_JUMP, OP_FMT_AJ) \
	X(OP_JUMPFALSE, OP_FMT_AJ) \
	X(OP_JUMPFAIL, OP_FMT_AJ) \
	X(OP_MAKETUP, OP_FMT_AK) \
	X(OP_FILL, OP_FMT_ABI) \
	X(OP_MATCH, OP_FMT_ABK) \
	X(OP_TESTK, OP_FMT_AK2) \
	X(OP_ORFAIL, OP_FMT_000) \
	X(OP_NEG, OP_FMT_AC) \
	X(OP_ADD, OP_FMT_ABC) \
	X(OP_SUB, OP_FMT_ABC) \
	X(OP_MUL, OP_FMT_ABC) \
	X(OP_DIV, OP_FMT_ABC)

typedef enum { LIST_OPCODES(ENUMERATE) OP_NUMOPCODE } Opcode;

#define DEF_OPTYPE_TABLE(op, type) [op] = type,
const u8 OPCODE_FORMAT[] = {
	LIST_OPCODES(DEF_OPTYPE_TABLE)
};
#undef DEF_OPTYPE_TABLE

typedef u8 Reg;
typedef u32 Instr;

struct StringFmt OpcodeName(Opcode op)
{
	assert(op != OP_NUMOPCODE);
	switch (op)
	{
	LIST_OPCODES(STRINGIFY_ENUM)
	case OP_NUMOPCODE: __builtin_unreachable();
	}
}

void Disassemble(struct IoBuf *iobuf, Instr ins)
{
	const char ws[] = "          \t";
	struct StringFmt opname = OpcodeName(ins & 0xff);
	struct StringFmt pad = $S(ssizeof(ws) - (opname.n - 2), ws + (opname.n - 2));
	switch (OPCODE_FORMAT[ins & 0xff])
	{
	case OP_FMT_000: PutLine(iobuf, opname); break;
	case OP_FMT_A: PutLine(iobuf, opname, pad, "r",ins >> 8); break;
	case OP_FMT_AK2:  // fallthrough
	case OP_FMT_AK: PutLine(iobuf, opname, pad, "r",(ins >> 8) & 0xff, "\t\tk",ins >> 16); break;
	case OP_FMT_AC: PutLine(iobuf, opname, pad, "r",(ins >> 8) & 0xff, "\t\tr",ins >> 16); break;
	case OP_FMT_AJ: PutLine(iobuf, opname, pad, "r",(ins >> 8) & 0xff, "\t\t",(i16)(ins >> 16)); break;
	case OP_FMT_ABC: PutLine(iobuf, opname, pad, "r",(ins >> 8) & 0xff, "\tr",(ins >> 16) & 0xff, "\tr",ins >> 24); break;
	case OP_FMT_ABK: PutLine(iobuf, opname, pad, "r",(ins >> 8) & 0xff, "\tr",(ins >> 16) & 0xff, "\tk",ins >> 24); break;
	case OP_FMT_ABI: PutLine(iobuf, opname, pad, "r",(ins >> 8) & 0xff, "\tr",(ins >> 16) & 0xff, "\t#",ins >> 24); break;
	}
}

typedef enum { BE_OBJ_CODE, BE_OBJ_TUPLE, BE_OBJ_PATTERN } BeObjType;

typedef struct {
	i32 rc;
	i32 what;
} BeObj;

typedef struct {
	BeObj;
	ssz z;
	Instr *bc;
	u8 maxreg;
	u8 nargs;
	u8 nenv;
	BeValue constpool[];
} BeCodeObj;

typedef struct {
	BeObj;
	i32 z;
	BeValue values[];
} BeTuple;

ix BeTupleN(const BeTuple *tup)
{
	return (tup->z - ssizeof(BeTuple)) / ssizeof(BeValue);
}

__attribute__((always_inline))
BeValue BeFromObj(const BeObj *obj)
{
	assert((uptr)obj % 8 == 0);
	return ((u32)((uptr)obj & (BE_HEAP_ALIGN-1)) >> 3) | BE_TAG_OBJ;
}

__attribute__((always_inline))
BeObj *BeToObj(const BeHeap *heap, BeValue v)
{
	assert((v & BE_TAG_MASK) == BE_TAG_OBJ);
	return (BeObj *)((uptr)heap + (v << 3));
}

typedef struct {
	BeCodeObj *code;
	BeValue env[];
} BeFun;

// bc is placed immediately after constpool above, make sure it is aligned
_Static_assert(sizeof(BeValue) % _Alignof(Instr) == 0);

__attribute__((always_inline))
BeValue BeFromFun(const BeFun *fun)
{
	assert((uptr)fun % 8 == 0);
	return ((u32)((uptr)fun & (BE_HEAP_ALIGN-1)) >> 3) | BE_TAG_FUN;
}

__attribute__((always_inline))
BeFun *BeToFun(const BeHeap *heap, BeValue v)
{
	assert((v & BE_TAG_MASK) == BE_TAG_FUN);
	return (BeFun *)((uptr)heap + (v << 3));
}

typedef struct {
	Identifier ident;
	i16 scope;
	Reg r;
} LocalVar;

_Static_assert(ssizeof(LocalVar) % 8 == 0);  // Fill64 used to zero locals in FunctionState

enum { BE_MAX_CONST = 256, BE_MAX_LOCAL = 256, BE_COMPILER_ARENA_Z = 2*1024*1024 };

typedef struct FunctionState {
	BeValue constpool[BE_MAX_CONST];
	LocalVar locals[BE_MAX_LOCAL];
	LocalVar *envvals[BE_MAX_LOCAL];
	// save the old arena pointer in case it wasn't aligned with _Alignof(FunctionState); must to back to the old arena
	// pointer exactly to resume writing bytecode instructions
	u8 *allocbase;
	struct FunctionState *parent;
	Instr *pc;
	i32 nlocals;
	i16 nenv;
	i16 nextconst;
	i16 scope;
	i16 nextreg;
	Reg maxreg;
	Instr bcbase[];
} FunctionState;

// >>> ZombieEnvvalsHack
_Static_assert(offsetof(FunctionState, envvals) > sizeof(Instr) * BE_MAX_LOCAL);  // don't ask
_Static_assert(offsetof(FunctionState, nenv) > sizeof(Instr) * BE_MAX_LOCAL);

typedef enum __attribute__((flag_enum)) { CS_IGNORE_NEWLINES = 1 << 0 } CSFlags;

typedef struct {
	Exception exh;
	Token t;
	ssz n;
	const u8 *s;
	u8 *arenabase;
	u8 *arenanext;
	u8 *arenadown;
	BeHeap *heap;
	FunctionState *fs;
	CSFlags flags;
} CompilerState;

_Noreturn void Raise(CompilerState *cs, BeError err)
{
	Throw(&cs->exh, err);
}

FunctionState *PushFunctionState(CompilerState *cs)
{
	usz offset = (uintptr_t)cs->arenanext & (_Alignof(FunctionState)-1) ? 4 : 0;
	if (cs->arenanext + sizeof(FunctionState) + offset > cs->arenabase + BE_COMPILER_ARENA_Z) {
		Raise(cs, EBCTOOLONG);
	}
	// <<< BytecodeAllocation
	// We don't allocate space for the bytecode at first since we don't know how long it is. Instructions are allocated
	// one at a time in ~Emit~. This is fine (except not really, see the ZombieEnvvalsHack) since the only things
	// allocated in the arena are ~FunctionState~s and instructions belonging to the previous one, and then instructions
	// are copied into the code object when the function is done parsing. This does mean though that we have to zero
	// everything carefully.
	FunctionState *fs = (FunctionState *)(cs->arenanext + offset);
	assert(((uptr)fs & (_Alignof(FunctionState) - 1)) == 0);
	fs->allocbase = cs->arenanext;
	cs->arenanext += sizeof(FunctionState) + offset;
	fs->parent = cs->fs;
	fs->pc = fs->bcbase;
	fs->nextreg = 0;
	fs->nlocals = 0;
	// <<< zero locals in FunctionState
	Fill64(ssizeof(fs->locals), (u64 *)fs->locals, 0);
	fs->nenv = 0;  // don't need to zero envvals since we write each one up to nenv
	fs->nextconst = 0;  // similarly with constants
	fs->scope = 0;
	cs->fs = fs;
	return fs;
}

void PopFunctionState(CompilerState *cs, FunctionState *fs)
{
	cs->fs = fs->parent;
	cs->arenanext = fs->allocbase;
}

void *AllocScratch(CompilerState *cs, ssz n)
{
	if (cs->arenadown - n < cs->arenanext) {
		Raise(cs, EMEM);
	}
	cs->arenadown -= n;
	return cs->arenadown;
}

// perhaps confusingly, ~to~ should be the *end* of the object getting freed (i.e., the value of ->arenadown before the
// allocations that we want to free)
void FreeScratch(CompilerState *cs, void *to)
{
	// ~to~ is the end of the allocation so check bounds accordingly
	assert((uptr)to > (uptr)cs->arenabase && (uptr)to <= (uptr)cs->arenabase + BE_COMPILER_ARENA_Z);
	cs->arenadown = to;
}

i16 PushConstant(CompilerState *cs, BeValue constant)
{
	if (cs->fs->nextconst == BE_MAX_CONST) {
		Raise(cs, ETOOMANYCONST);
	}
	i16 idx = cs->fs->nextconst++;
	cs->fs->constpool[idx] = constant;
	return idx;
}

void Emit(CompilerState *cs, Instr ins)
{
	if ((uptr)cs->fs->pc >= (uptr)cs->arenabase + BE_COMPILER_ARENA_Z) {
		Raise(cs, EBCTOOLONG);
	}
	// >>> BytecodeAllocation
	cs->arenanext += sizeof(Instr);
	*cs->fs->pc++ = ins;
}

void EmitAD(CompilerState *cs, Opcode op, Reg a, u16 d)
{
	i32 fmt = OPCODE_FORMAT[op];
	assert(
		(fmt == OP_FMT_000 && a == 0 && d == 0) ||
		(fmt == OP_FMT_A && d == 0) ||
		fmt == OP_FMT_AK || fmt == OP_FMT_AK2 || fmt == OP_FMT_AC || fmt == OP_FMT_AJ
	);
	Emit(cs, (d << 16) | (a << 8) | op);
}

void EmitABC(CompilerState *cs, Opcode op, Reg a, Reg b, Reg c)
{
	i32 fmt = OPCODE_FORMAT[op];
	assert(fmt == OP_FMT_ABI || fmt == OP_FMT_ABC || fmt == OP_FMT_ABK);
	Emit(cs, (c << 24) | (b << 16) | (a << 8) | op);
}

Instr *EmitJ(CompilerState *cs, Opcode op, Reg a)
{
	assert(OPCODE_FORMAT[op] == OP_FMT_AJ && (op != OP_JUMP || a == 0));
	Instr *j = cs->fs->pc;
	EmitAD(cs, op, a, 0);
	return j;
}

void PatchJ(CompilerState *cs, Instr *j, Instr *target)
{
	if ((ptrdiff)target - (ptrdiff)j > INT16_MAX) {
		Raise(cs, ETOOFAR);
	}
	*j |= ((((ptrdiff)target - (ptrdiff)j) / ssizeof(Instr) - 1) << 16);

}

Reg AllocReg(CompilerState *cs)
{
	if (cs->fs->nextreg == 256) Raise(cs, EMAXREG);
	if (cs->fs->nextreg > cs->fs->maxreg) ++cs->fs->maxreg;
	return (Reg)cs->fs->nextreg++;
}

Reg GetTempReg(CompilerState *cs)
{
	if (cs->fs->nextreg == 256) Raise(cs, EMAXREG);
	if (cs->fs->nextreg > cs->fs->maxreg) ++cs->fs->maxreg;
	return (Reg)cs->fs->nextreg;
}

void FreeReg(CompilerState *cs, Reg r)
{
	if (cs->fs->nextreg - r == 1) {
		--cs->fs->nextreg;
	}
}

void FreeRegsTo(CompilerState *cs, Reg r)
{
	assert(cs->fs->nextreg > r);
	cs->fs->nextreg = r;
}

i32 LookupLocal(CompilerState *cs, FunctionState *fs, Identifier *ident, i16 scope, LocalVar **out)
{
	i32 i = ident->hash;
	i32 step = (ident->hash >> 24) | 1;
	while (1) {
		i = (i + step) & BE_MAX_LOCAL-1;
		LocalVar *var = &fs->locals[i];
		if (var->ident.n == 0) {
			if (fs->nlocals == BE_MAX_LOCAL) {  // FIXME this seems wrong
				Raise(cs, ETOOMANYLOCALS);
			}
			*out = var;
			return 0;
		} else if (var->ident.n == ident->n && var->scope == scope && Eq8(var->ident.n, var->ident.name, ident->name)) {
			*out = var;
			return 1;
		}
	}
	__builtin_unreachable();
}

// value kinds higher than VRELOCATABLE can have their destination moved, for example to save a MOVE instruction when
// assigning to a variable we can edit their destination field in-place if the opcode allows (see OP_FMT_A_IS_DST)
typedef enum { VNOTAVALUE, VUNBOUND, VBOUND, VENVVAL, VFIXED, VPATTERN, VRELOCATABLE, VTEMP, VCONST } ValueKind;

struct Pattern {
	i16 constidx;
	i16 nvars;
	i16 vars[] __attribute__((counted_by(nvars)));
};

typedef struct {
	ValueKind k;
	union {
		struct {
			Reg r;
			i16 envidx;
		};
		i16 constidx;
		LocalVar *var;
		struct Pattern *pattern;
	};
} ValueDesc;

#define VTEMP(r_) ((ValueDesc){.k = VTEMP, .r = (r_)})
#define VFIXED(r_) ((ValueDesc){.k = VFIXED, .r = (r_)})
#define VCONST(ki) ((ValueDesc){.k = VCONST, .constidx = (ki)})
#define VBOUND(var_) ((ValueDesc){.k = VBOUND, .var = (var_)})
#define VENVVAL(r_,vi) ((ValueDesc){.k = VENVVAL, .r = (r_), .envidx = (vi)})

Reg ConsumeValue(CompilerState *cs, ValueDesc v)
{
	switch (v.k)
	{
	case VNOTAVALUE:
		Raise(cs, EPARSEERROR);
	case VFIXED:  // fallthrough
	case VTEMP:
		FreeReg(cs, v.r);
		return v.r;
	case VCONST: {
		Reg r = GetTempReg(cs);
		EmitAD(cs, OP_LOADCONST, r, v.constidx);
		return r;
	}
	case VBOUND:
		return v.var->r;
	case VPATTERN:  // fallthrough
	case VUNBOUND:
		Raise(cs, EUNDEFINED);
	case VENVVAL:
		EmitAD(cs, OP_LOADENV, v.r, v.envidx);
		FreeReg(cs, v.r);
		return v.r;
	case VRELOCATABLE:
		// this is not a value type, only a flag; this will never be hit and exists only to appease clang
		assert(0);
		__builtin_unreachable();
	}
}

void Relocate(CompilerState *cs, Reg dst, Reg src, ValueKind srck, Instr *ins)
{
	if (srck > VRELOCATABLE && OPCODE_FORMAT[*ins & 0xff] > OP_FMT_A_IS_DST) {
		*ins = (*ins & ~0x0000ff00) | ((u32)dst << 8);
	} else {
		EmitAD(cs, OP_MOVE, dst, src);
	}
}

void Advance(CompilerState *cs)
{
	ssz read = ReadToken(cs->n, cs->s, &cs->t);
	cs->n -= read;
	cs->s += read;
}

void Consume(CompilerState *cs, TokenType expect)
{
	if (cs->t.k == TNL) Advance(cs);
	if (cs->t.k != expect) Raise(cs, EPARSEERROR);
	Advance(cs);
}

_Noreturn ValueDesc RaiseNudError(CompilerState *cs, Token *_t)
{
	Raise(cs, EPARSEERROR);
}

_Noreturn ValueDesc RaiseLedError(CompilerState *cs, Token *_t, ValueDesc _v)
{
	Raise(cs, EPARSEERROR);
}

ValueDesc Expression(CompilerState *cs, i32 rbp);

ValueDesc ParseInt(CompilerState *cs, Token *t)
{
	i16 idx = PushConstant(cs, BeFromInt(t->intval));
	return VCONST(idx);
}

ValueDesc ParseIdent(CompilerState *cs, Token *t)
{
	LocalVar *var;
	FunctionState *fs = cs->fs;
	for (i16 scope = fs->scope; scope >= 0; --scope) {
		if (LookupLocal(cs, fs, &t->ident, scope, &var)) {
			return VBOUND(var);
		}
	}
	while ((fs = fs->parent)) {
		// can't overwrite ~var~ because we need the version belonging to this fs below if nothing is found
		LocalVar *var2;
		for (i16 scope = fs->scope; scope >= 0; --scope) {
			if (LookupLocal(cs, fs, &t->ident, scope, &var2)) {
				for (i16 i = 0; i < cs->fs->nenv; ++i) {
					if (cs->fs->envvals[i] == var2) {
						Reg r = AllocReg(cs);
						return VENVVAL(r,i);
					}
				}
				if (cs->fs->nenv == 256) {
					Raise(cs, ETOOMANYLOCALS);
				}
				i16 vi = cs->fs->nenv++;
				cs->fs->envvals[vi] = var2;
				Reg r = AllocReg(cs);
				return VENVVAL(r,vi);
			}
		}
	}
	Reg r = AllocReg(cs);
	var->ident = t->ident;
	var->scope = cs->fs->scope;
	var->r = r;
	return (ValueDesc){.k = VUNBOUND, .var = var};
}

// end1: usually TEND. this is a token that only ends multi-line blocks (i.e. not : blocks) and should be consumed
// end2: this is present after either multi-line or single-line blocks and is left unconsumed
// 
// e.g., for functions ~end1~ is ~TEND~ and ~end2~ is ~TCASE~, or for if statements ~end1~ is ~TEND~ and ~end2~ is
// ~TELSE~. in such cases the caller doesn't know whether the block was started by : or not, so we have to consume
// ~TEND~ inside this function, but whether ~end2~ is present is important information.
ValueDesc ParseBlock(CompilerState *cs, TokenType end1, TokenType end2)
{
	CSFlags flags = cs->flags;
	cs->flags &= ~CS_IGNORE_NEWLINES;
	i32 r = -1;
	if (cs->t.k == TCOLON) {
		Advance(cs);
		ValueDesc v = Expression(cs, 0);
		r = ConsumeValue(cs, v);
	} else {
		while (cs->t.k != end1 && cs->t.k != end2) {
			ValueDesc v = Expression(cs, 0);
			r = v.k == VNOTAVALUE ? -1 : ConsumeValue(cs, v);
			if (cs->t.k == TNL) Advance(cs);
			else Consume(cs, TSEMI);
		}
		if (cs->t.k == end1) Advance(cs);
		else if (cs->t.k != end2) Raise(cs, EPARSEERROR);
	}
	cs->flags = flags;
	if (r == -1) Raise(cs, EPARSEERROR);
	return VTEMP((Reg)r);
}

ValueDesc ParseFun(CompilerState *cs, Token *_t)
{
	Token namet = cs->t;
	Consume(cs, TIDENT);
	ValueDesc name = ParseIdent(cs, &namet);
	if (name.k == VBOUND) {
		Raise(cs, EREDECL);
	}
	CSFlags flags = cs->flags;
	cs->flags |= CS_IGNORE_NEWLINES;
	FunctionState *fs = PushFunctionState(cs);
	i32 firstcase = 1;
 readcase:
	Consume(cs, TLPAREN);
	u8 nargs = 0;
	ValueDesc args[255];
	if (cs->t.k != TRPAREN) {
		do {
			// we have 256 registers but the number of args is encoded in an 8-bit field in the call instruction so we
			// only support 0-255 arguments
			if (nargs == 255) {
				Raise(cs, EARGLIMITEXCEEDED);
			}
			// TODO we need some way to force idents to not search for envvals here
			// otherwise something like ~fun f(f)~ fails to parse due to binding the second f to the first one
			ValueDesc arg = Expression(cs, 0);
			if (arg.k == VBOUND) {
				Raise(cs, EREDECL);
			} else if (arg.k != VUNBOUND && arg.k != VPATTERN && arg.k != VCONST) {
				Raise(cs, EPARSEERROR);
			}
			args[nargs++] = arg;
		} while (cs->t.k == TCOMMA && (Advance(cs),1));  // TODO cant have newlines between arguments… whatever for now
	}
	Consume(cs, TRPAREN);
	u8 *offsets = __builtin_alloca(nargs), cumoffset = 0, anypattern = 0;
	for (u8 i = 0; i < nargs; ++i) {
		offsets[i] = cumoffset;
		if (args[i].k == VPATTERN) {
			anypattern = 1;
			if (__builtin_add_overflow(cumoffset, (u8)args[i].pattern->nvars - 1, &cumoffset)) Raise(cs, EARGLIMITEXCEEDED);
		} else if (args[i].k == VCONST) {
			anypattern = 1;
		}
	}
	Instr *failhandler;
	if (anypattern) {
		// emit all MATCHes consecutively and then check the flag only once at the end
		if (firstcase) for (ix i = nargs - 1; i >= 0; --i) {
			if (offsets[i] != 0) EmitAD(cs, OP_MOVE, (u8)i + offsets[i], (u8)i);
		}
		for (u8 i = 0; i < nargs; ++i) {
			if (args[i].k == VCONST && !BeIsHeapobj(fs->constpool[args[i].constidx])) {
				EmitAD(cs, OP_TESTK, i+offsets[i], args[i].constidx);
			} else if (args[i].k == VPATTERN /* || args[i].k == VCONST */) {  // TODO match against non-pattern obj constants
				EmitABC(cs, OP_MATCH, i+offsets[i], i+offsets[i], (u8)args[i].pattern->constidx);
			}
		}
		EmitAD(cs, OP_ORFAIL, 0, 0);
		failhandler = &cs->fs->pc[-1];
	}
	ValueDesc ret = ParseBlock(cs, TEND, TCASE);
	assert(ret.k == VTEMP);
	EmitAD(cs, OP_RET, ret.r, 0);
	if (cs->t.k == TCASE) {
		Advance(cs);
		if (!anypattern) Raise(cs, EPARSEERROR);
		if ((ptrdiff)cs->fs->pc - (ptrdiff)failhandler > INT16_MAX) {
			Raise(cs, ETOOFAR);
		}
		*failhandler = OP_JUMPFAIL | (Instr)((((ptrdiff)cs->fs->pc - (ptrdiff)failhandler) / ssizeof(Instr) - 1) << 16);
		firstcase = 0;
		fs->nextreg = 0;
		goto readcase;
	}
	// insert an extra instruction since the load of next_next can read over the end of the actual bytecode due to
	// interpreter pipelining
	EmitAD(cs, OP_HALT, 0, 0);
	cs->flags = flags;
	ssz bcoffset = sizeof(BeCodeObj) + (fs->nextconst - 1) * sizeof(BeValue);
	ssz bcsize = (ptrdiff)fs->pc - (ptrdiff)fs->bcbase;
	BeCodeObj *code = rpmalloc_heap_alloc(cs->heap, bcoffset + bcsize);
	code->what = BE_OBJ_CODE;
	code->z = bcoffset + bcsize;
	code->maxreg = fs->maxreg;
	code->nargs = nargs;
	code->nenv = (u8)fs->nenv;
	code->bc = (Instr *)((u8 *)code + bcoffset);
	Copy32(bcsize, code->bc, fs->bcbase);
	Copy32(fs->nextconst * sizeof(BeValue), code->constpool, fs->constpool);

	// <<< ZombieEnvvalsHack
	// This is kind of horrible, and it's fair to say that it only works by accident. It's sort of a calculated mistake.
	// You see, the issue is, as described in BytecodeAllocation the bytecode is allocated sequentially after the
	// ~FunctionState~ as required. But nested ~FunctionState~s are also allocated after the last ~FunctionState~ (or
	// really, after the bytecode belonging to the last ~FunctionState~). Normally, this isn't an issue since only one
	// ~FunctionState~ is active at a given time, and once we enter one we don't append to the previous
	// ~FunctionState~'s bytecode until we're done with the nested one. Unfortunately, in the case of filling a new
	// function's environment pointer, we need both to be active at the same time: we need to append OP_PUTENVs to the
	// containing function, and we need to keep the nested function's ~envvals~ alive so we know what to generate.
	// 
	// So what does one do here? Well, unfortunately we just free the nested function and then access its ~envvals~
	// after death. This turns out to be okay (practically, if not morally) because there's at least 4*256 bytes of
	// space before the ~envvals~ member of the ~FunctionState~ struct for its constant pool + locals, an ~Instr~ is 4
	// bytes, and we can't generate more than 256 OP_PUTENVs (that's the maximum number of ~envvals~). So we can just
	// overwrite ~fs~'s constant pool with the new instructions but continue to use its zombie ~envvals~ since we know
	// they won't be overwritten. ~nenv~ is sufficiently far away, too.
	// 
	// I'm not particularly proud of this.
	PopFunctionState(cs, fs);  // free ~fs~
	i16 ki = PushConstant(cs, BeFromObj((BeObj *)code));
	EmitAD(cs, OP_MAKEFUN, name.var->r, ki);
	for (i16 i = 0; i < fs->nenv; ++i) {
		LocalVar *envval = fs->envvals[i];  // access ~fs~ in spite of the fact that it has been freed
		/* is it our local or do we have to go up further? */
		if ((uptr)envval >= (uptr)cs->fs->locals) {
			EmitABC(cs, OP_PUTENV, name.var->r, envval->r, (u8)i);
		} else {
			if (cs->fs->nenv == 256) {
				Raise(cs, ETOOMANYLOCALS);
			}
			i16 vi = cs->fs->nenv++;
			cs->fs->envvals[vi] = envval;
			Reg tmp = GetTempReg(cs);
			EmitAD(cs, OP_LOADENV, tmp, vi);
			EmitABC(cs, OP_PUTENV, name.var->r, tmp, (u8)i);
		}
	}
	return VBOUND(name.var);
}

ValueDesc ParseCall(CompilerState *cs, Token *_t, ValueDesc fn)
{
	CSFlags flags = cs->flags;
	cs->flags |= CS_IGNORE_NEWLINES;
	Reg fnr = ConsumeValue(cs, fn);
	// need to keep this register alive throughout the call so it's not overwritten by its arguments
	i32 needsfree = 0;
	if (cs->fs->nextreg == fnr) { AllocReg(cs); needsfree = 1; }
	u8 nargs = 0;
	u8 args_r[256];
	u8 args_k[256];
	Instr *args_pc[256];
	while (cs->t.k != TRPAREN) {
		// we have 256 registers but the number of args is encoded in an 8-bit field in the call instruction so we only
		// support 0-255 arguments
		if (nargs == 255) {
			Raise(cs, EARGLIMITEXCEEDED);
		}
		ValueDesc v = Expression(cs, 0);
		Reg r = ConsumeValue(cs, v);
		args_r[nargs] = r;
		args_k[nargs] = (u8)v.k; assert(v.k < 256);
		args_pc[nargs++] = &cs->fs->pc[-1];
		if (cs->t.k != TRPAREN) {
			Consume(cs, TCOMMA);
		}
	}
	Advance(cs);  // TRPAREN
	if (needsfree) FreeReg(cs, fnr);
	// set up stack frame
	Reg base = AllocReg(cs);  // return value, pc pointer lo
	Reg framebegin = AllocReg(cs);  // pc pointer hi
	(void)AllocReg(cs);  // base register lo
	(void)AllocReg(cs);  // base register hi
	(void)AllocReg(cs);  // constant pool pointer lo
	(void)AllocReg(cs);  // constant pool pointer hi
	//(void)AllocReg(cs);  // environment pointer lo
	//(void)AllocReg(cs);  // environment pointer hi
	for (u8 i = 0; i < nargs; ++i) {
		Relocate(cs, AllocReg(cs), args_r[i], args_k[i], args_pc[i]);
	}
	EmitABC(cs, OP_CALL, fnr, base, nargs);
	FreeRegsTo(cs, framebegin);
	cs->flags = flags;
	return VTEMP(base);  // return value goes in the register where we saved the program counter
}

ValueDesc ParseIf(CompilerState *cs, Token *_t)
{
	ValueDesc cond = Expression(cs, 0);
	Reg condr = ConsumeValue(cs, cond);
	Consume(cs, TTHEN);
	Instr *jf = EmitJ(cs, OP_JUMPFALSE, condr);
	Reg resr = AllocReg(cs);
	ValueDesc iftrue = ParseBlock(cs, TELSE, TELSE);
	Consume(cs, TELSE);
	Reg truer = ConsumeValue(cs, iftrue);
	Relocate(cs, resr, truer, iftrue.k, &cs->fs->pc[-1]);
	Instr *jt = EmitJ(cs, OP_JUMP, 0);
	PatchJ(cs, jf, cs->fs->pc);
	ValueDesc iffalse = ParseBlock(cs, TEND, TEND);
	Reg falser = ConsumeValue(cs, iffalse);
	Relocate(cs, resr, falser, iffalse.k, &cs->fs->pc[-1]);
	PatchJ(cs, jt, cs->fs->pc);
	return VFIXED(resr);
}

ValueDesc ParseWhile(CompilerState *cs, Token *_t)
{
	// ideally we would convert this to an if followed by a do-while structure since that reduces the number of
	// instructions dispatched by 1 per iteration. unfortunately this is not really trivial with a single pass compiler.
	Instr *begin = cs->fs->pc;
	ValueDesc cond = Expression(cs, 0);
	Reg condr = ConsumeValue(cs, cond);
	Consume(cs, TDO);
	Instr *jf = EmitJ(cs, OP_JUMPFALSE, condr);
	++cs->fs->scope;
	(void)ConsumeValue(cs, ParseBlock(cs, TEND, TEND));
	--cs->fs->scope;
	Instr *loop = EmitJ(cs, OP_JUMP, 0);
	PatchJ(cs, loop, begin);
	PatchJ(cs, jf, cs->fs->pc);
	return (ValueDesc){.k = VNOTAVALUE};
}

ValueDesc ParseNewLine(CompilerState *cs, Token *_t)
{
	ValueDesc v = Expression(cs, 0);
	return v;
}

ValueDesc ParseParens(CompilerState *cs, Token *_t)
{
	CSFlags flags = cs->flags;
	cs->flags |= CS_IGNORE_NEWLINES;
	ValueDesc v = Expression(cs, 0);
	cs->flags = flags;
	Consume(cs, TRPAREN);
	return v;
}

ValueDesc ParseVarDecl(CompilerState *cs, Token *_t, ValueDesc lhs)
{
	if (lhs.k == VBOUND) {
		Raise(cs, EREDECL);
	} else if (lhs.k != VUNBOUND && lhs.k != VPATTERN) {
		Raise(cs, EPARSEERROR);
	}
	++cs->fs->nlocals;
	ValueDesc rhs = Expression(cs, 9);
	Reg rhs_r = ConsumeValue(cs, rhs);
	if (lhs.k == VUNBOUND) {
		if (rhs_r != lhs.var->r) {
			Relocate(cs, lhs.var->r, rhs_r, rhs.k, &cs->fs->pc[-1]);
		}
		return VBOUND(lhs.var);
	} else {  /* lhs.k == VPATTERN */
		struct Pattern *p = lhs.pattern;
		i32 sequential = 1;
		// guaranteed to have at least one unbound var or we wouldnt be a VPATTERN
		Reg prev = cs->fs->locals[p->vars[0]].r;
		DO(p->nvars - 1, if (!(sequential = cs->fs->locals[p->vars[i+1]].r == ++prev))break;)
		if (sequential) {
			assert(p->constidx < 256);
			EmitABC(cs, OP_MATCH, cs->fs->locals[p->vars[0]].r, rhs_r, (u8)p->constidx);
		} else {
			// not sure this branch is actually ever used, but can't prove to myself that the register assignments for
			// unbound variables will always be sequential
			Reg base = GetTempReg(cs);
			assert(p->constidx < 256);
			EmitABC(cs, OP_MATCH, base, rhs_r, (u8)p->constidx);
			DO(p->nvars, if(cs->fs->locals[p->vars[i]].r!=base+i)EmitAD(cs,OP_MOVE,cs->fs->locals[p->vars[i]].r,base+(Reg)i))
		}
		if ((uptr)cs->arenadown == (uptr)p) FreeScratch(cs, p + 1);
		EmitAD(cs, OP_ORFAIL, 0, 0);
		return VFIXED(rhs_r);
	}
}

ValueDesc ParseAssignment(CompilerState *cs, Token *_t, ValueDesc lhs)
{
	if (lhs.k == VUNBOUND) {
		// remove from the variable table temporarily
		// we'll redo variable lookup later in case this variable was bound in the rhs, in which case this will be reset
		// (and if it's not we'll issue an error anyway)
		lhs.var->ident.n = 0;
		FreeReg(cs, lhs.var->r);
	} else if (lhs.k != VBOUND) {
		Raise(cs, EPARSEERROR);
	}
	ValueDesc rhs = Expression(cs, 9);
	Reg rhs_r = ConsumeValue(cs, rhs);
	// need to redo variable lookup in case this variable was bound in the rhs
	// (e.g. x := (x = 2) + 1)
	LocalVar *var;
	for (i16 scope = cs->fs->scope; scope >= 0; --scope) {
		if (LookupLocal(cs, cs->fs, &lhs.var->ident, scope, &var)) {
			lhs = VBOUND(var);
			break;
		}
	}
	if (lhs.k != VBOUND) {
		Raise(cs, EUNDEFINED);
	}
	if (rhs_r != lhs.var->r) {
		Relocate(cs, lhs.var->r, rhs_r, rhs.k, &cs->fs->pc[-1]);
	}
	return VBOUND(lhs.var);
}

ValueDesc ParseTuple(CompilerState *cs, Token *_t)
{
	enum { Const, Pattern, Fillable } state = Const;
	i32 flags = cs->flags;
	cs->flags |= CS_IGNORE_NEWLINES;
	i32 tupn = 0;
	BeValue *values = (BeValue *)cs->arenadown - 1;
	i16 ti = PushConstant(cs, 0);  // reserve slot, fill later
	i16 patternvars[BE_MAX_LOCAL];
	i16 npatternvars = 0;
	Reg tupr;
	do {
		if (++tupn > 255) {
			Raise(cs, ETUPTOOBIG);
		}
		ValueDesc v = Expression(cs, 0);
		if (v.k == VCONST) {
			*(BeValue *)AllocScratch(cs, sizeof(BeValue)) = cs->fs->constpool[v.constidx];
			assert(v.constidx == cs->fs->nextconst - 1);
			--cs->fs->nextconst;
		} else if (v.k == VUNBOUND) {
			if (state == Fillable) {
				Raise(cs, EPARSEERROR);
			}
			state = Pattern;
			*(BeValue *)AllocScratch(cs, sizeof(BeValue)) = BE_HOLE;
			if (npatternvars >= BE_MAX_LOCAL) Raise(cs, ETUPTOOBIG);
			patternvars[npatternvars++] = (i16)(v.var - cs->fs->locals);
		} else if (v.k == VPATTERN) {
			if (state == Fillable) {
				Raise(cs, EPARSEERROR);
			}
			state = Pattern;
			struct Pattern *nested = v.pattern;
			// flatten nested patterns by absorbing the variables they bind into ours
			// we need to free ~nested~ right away so that all the values are contiguous
			// stash constidx here so that we can use it after freeing
			i16 nestedki = nested->constidx;
			DO(nested->nvars, if(npatternvars>=BE_MAX_LOCAL)Raise(cs,ETUPTOOBIG); patternvars[npatternvars++]=nested->vars[i])
			assert((uptr)cs->arenadown == (uptr)nested);
			FreeScratch(cs, (u8 *)nested + sizeof(struct Pattern) + sizeof(i16) * nested->nvars);
			*(BeValue *)AllocScratch(cs, sizeof(BeValue)) = cs->fs->constpool[nestedki];
			assert(nestedki == cs->fs->nextconst - 1);
			--cs->fs->nextconst;
		} else {
			if (state == Pattern) {
				Raise(cs, EPARSEERROR);
			} else if (state != Fillable) {
				state = Fillable;
				tupr = AllocReg(cs);
				EmitAD(cs, OP_MAKETUP, tupr, ti);
			}
			*(BeValue *)AllocScratch(cs, sizeof(BeValue)) = BE_HOLE;
			Reg r = ConsumeValue(cs, v);
			EmitABC(cs, OP_FILL, tupr, r, (Reg)(tupn - 1));
		}
		if (cs->t.k != TRCURLY) {
			Consume(cs, TCOMMA);
		}
	} while (cs->t.k != TRCURLY);
	Consume(cs, TRCURLY);
	cs->flags = flags;
	ssz z = ssizeof(BeTuple) + ssizeof(BeValue) * tupn;
	BeTuple *tup = rpmalloc_heap_alloc(cs->heap, z);
	tup->what = BE_OBJ_TUPLE;
	tup->z = (i32)z;
	for (i32 i = 0; i < tupn; ++i) {
		tup->values[i] = values[-i];
	}
	cs->fs->constpool[ti] = BeFromObj((BeObj *)tup);
	FreeScratch(cs, values + 1);
	switch (state)
	{
	case Const: return VCONST(ti);
	case Fillable: return VFIXED(tupr);
	case Pattern:
		struct Pattern *p = AllocScratch(cs, ssizeof(struct Pattern) + ssizeof(i16) * npatternvars);
		p->constidx = ti;
		p->nvars = npatternvars;
		Copy16(ssizeof(i16) * npatternvars, (u16 *)p->vars, (u16 *)patternvars);
		return (ValueDesc){.k = VPATTERN, .pattern = p};
	}
}

ValueDesc ParseMonad(CompilerState *cs, Token *t);
ValueDesc ParseDyad(CompilerState *cs, Token *t, ValueDesc a);

enum { MONADIC_BP = 100 };

struct {
	i32 lbp;
	ValueDesc (*nud)(CompilerState *, Token *);
	ValueDesc (*led)(CompilerState *, Token *, ValueDesc);
} TOKEN_TABLE[] = {
	[TEOF] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TINVALID] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TNL] = {.lbp = 0, .nud = ParseNewLine, .led = RaiseLedError},
	[TCOMMA] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TSEMI] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TINT] = {.lbp = 0, .nud = ParseInt, .led = RaiseLedError},
	[TIDENT] = {.lbp = 0, .nud = ParseIdent, .led = RaiseLedError},
	[TFUN] = {.lbp = 0, .nud = ParseFun, .led = RaiseLedError},
	[TIF] = {.lbp = 0, .nud = ParseIf, .led = RaiseLedError},
	[TWHILE] = {.lbp = 0, .nud = ParseWhile, .led = RaiseLedError},
	[TLPAREN] = {.lbp = MONADIC_BP + 10, .nud = ParseParens, .led = ParseCall},
	[TRPAREN] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TLCURLY] = {.lbp = 0, .nud = ParseTuple, .led = RaiseLedError},
	[TRCURLY] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TEQ] = {.lbp = 10, .nud = RaiseNudError, .led = ParseVarDecl},
	[TASSIGN] = {.lbp = 10, .nud = RaiseNudError, .led = ParseAssignment},
	[TPLUS] = {.lbp = 20, .nud = RaiseNudError, .led = ParseDyad},
	[TMINUS] = {.lbp = 20, .nud = ParseMonad, .led = ParseDyad},
	[TSTAR] = {.lbp = 40, .nud = RaiseNudError, .led = ParseDyad},
	[TPERCENT] = {.lbp = 40, .nud = RaiseNudError, .led = ParseDyad}
};

ValueDesc Expression(CompilerState *cs, i32 rbp)
{
	Token t = cs->t;
	Advance(cs);
	ValueDesc a = TOKEN_TABLE[t.k].nud(cs, &t);
	t = cs->t;
expr_continue:
	while (rbp < TOKEN_TABLE[t.k].lbp) {
		Advance(cs);
		a = TOKEN_TABLE[t.k].led(cs, &t, a);
		t = cs->t;
	}
	if (cs->flags & CS_IGNORE_NEWLINES) {
		if (t.k == TNL) {
			Advance(cs);
			t = cs->t;
			goto expr_continue;
		}
	}
	return a;
}

#define TYPECHECK(v,t) do{if(unlikely(((v)&BE_TAG_MASK)!=(t)))Raise(cs,ETYPERR);}while(0)
#define CHECK_NUMBER(v) do{if(unlikely(!BeIsNumber((v))))Raise(cs,ETYPERR);}while(0)
#define CHECK_NUMBER2(v1,v2) do{if(unlikely(!BeIsNumber2((v1),(v2))))Raise(cs,ETYPERR);}while(0)

struct {
	Opcode op;
	BeValue (^eval)(CompilerState *, BeValue);
} MONADIC_OPS[] = {
	[TMINUS] = {
		.op = OP_NEG,
		.eval = ^(CompilerState *cs, BeValue w) { CHECK_NUMBER(w); return TYPEFUNCS[w >> 29].Negate(cs->heap, w); }
	}
};

ValueDesc ParseMonad(CompilerState *cs, Token *t)
{
	ValueDesc w = Expression(cs, MONADIC_BP);
	if (w.k == VCONST) {
		BeValue folded = MONADIC_OPS[t->k].eval(cs, cs->fs->constpool[w.constidx]);
		cs->fs->constpool[w.constidx] = folded;
		return VCONST(w.constidx);
	}
	Reg rw = ConsumeValue(cs, w);
	Reg rd = AllocReg(cs);
	EmitAD(cs, MONADIC_OPS[t->k].op, rd, rw);
	return VTEMP(rd);
}

struct {
	Opcode op;
	BeValue (^eval)(CompilerState *, BeValue, BeValue);
} DYADIC_OPS[] = {
	[TPLUS] = {
		.op = OP_ADD,
		.eval = ^(CompilerState *cs, BeValue a, BeValue w) {
			CHECK_NUMBER2(a,w);
			return TYPEFUNCS[a >> 29].Add(cs->heap, a, w);
		}
	},
	[TMINUS] = {
		.op = OP_SUB,
		.eval = ^(CompilerState *cs, BeValue a, BeValue w) {
			CHECK_NUMBER2(a,w);
			return TYPEFUNCS[a >> 29].Sub(cs->heap, a, w);
		}
	},
	[TSTAR] = {
		.op = OP_MUL,
		.eval = ^(CompilerState *cs, BeValue a, BeValue w) {
			CHECK_NUMBER2(a,w);
			return TYPEFUNCS[a >> 29].Mul(cs->heap, a, w);
		}
	},
	[TPERCENT] = {
		.op = OP_DIV,
		.eval = ^(CompilerState *cs, BeValue a, BeValue w) {
			CHECK_NUMBER2(a,w);
			return TYPEFUNCS[a >> 29].Div(cs->heap, a, w);
		}
	},
};

ValueDesc ParseDyad(CompilerState *cs, Token *t, ValueDesc a)
{
	ValueDesc w = Expression(cs, TOKEN_TABLE[t->k].lbp);
	if (a.k == VCONST && w.k == VCONST) {
		BeValue folded = DYADIC_OPS[t->k].eval(cs, cs->fs->constpool[a.constidx], cs->fs->constpool[w.constidx]);
		cs->fs->constpool[a.constidx] = folded;
		--cs->fs->nextconst;
		return VCONST(a.constidx);
	}
	Reg rw = ConsumeValue(cs, w);
	Reg ra = ConsumeValue(cs, a);
	Reg rd = AllocReg(cs);
	EmitABC(cs, DYADIC_OPS[t->k].op, rd, ra, rw);
	return VTEMP(rd);
}

// -------------- VM --------------

typedef enum __attribute__((flag_enum)) { BE_MATCH_FAIL = 1 << 0 } BeVMFlags;

typedef struct {
	Exception exh;
	// 1) the output registers of a MATCH instruction can overlap with its input
	// 2) we only check the match flag once after a sequence of MATCH instructions
	// 3) if a match fails, we need to keep the input around so that the next case can test it
	// therefore we need to preserve enough state to rollback all previous MATCHes as soon as one fails
	// 
	// ~rollback_occupied~ is a bitmap of which registers we overwrote as a result of a successful MATCH instruction. it
	// is cleared on JUMPFAIL when the match flag is checked (if the match succeeded, we don't need these anymore, and
	// if it failed we roll back).
	// 
	// ~match_rollback~ is the values of the registers corresponding to set bits in ~rollback_occupied~ before they were
	// overwritten by a MATCH. these could potentially be counted as gc roots, but I think the gc can never run between
	// a match and check, so just assert that ~rollback_occupied~ is always 0 in the gc instead.
	// 
	// this does not need to be per-process state because we can't be preëmpted between MATCH instructions and a
	// JUMPFAIL
	// 
	// I am not entirely happy with this solution. we could also test the match flag after every MATCH; this is simple
	// and correct but adds extra instructions (can't have MATCH statically jump to JUMPFAIL because the test may be
	// either a JUMPFAIL or an ORFAIL)
	u64 rollback_occupied[4];
	BeValue match_rollback[256];
	BeVMFlags flags;
} BeVMState;

VMFUNC
_Noreturn void VM_Raise(BeError err, BeVMState *vm)
{
	Throw(&vm->exh, err);
}

VMFUNC
BeValue IntFuncs_Negate(BeHeap *_heap, BeValue w)
{
	return -w & ~BE_TAG_MASK;
}

// implement smalltalk-style double dispatch for arithmetic. this is the slow path, and the fastpath handlers are
// inlined into type-specialized bytecode handlers in the vm, so the dispatch overhead isn't as severe as it might seem
// at first.

// TODO: there are a fairly small number of types, so consider whether it wouldn't be feasible and more performant to
// dispatch on both operands of dyadic functions at once.
// (i.e. TYPEFUNCS[((a & BE_TAG_MASK) >> 26) | (w >> 29)].Add(a,w) or something like that)

VMFUNC
BeValue IntFuncs_Add(BeHeap *heap, BeValue a, BeValue w)
{
	return TYPEFUNCS[w >> 29].AddInt(heap, a, w);
}

VMFUNC
BeValue IntFuncs_Sub(BeHeap *heap, BeValue a, BeValue w)
{
	return TYPEFUNCS[w >> 29].SubInt(heap, a, w);
}

VMFUNC
BeValue IntFuncs_Mul(BeHeap *heap, BeValue a, BeValue w)
{
	return TYPEFUNCS[w >> 29].MulInt(heap, a, w);
}

VMFUNC
BeValue IntFuncs_Div(BeHeap *heap, BeValue a, BeValue w)
{
	return TYPEFUNCS[w >> 29].DivInt(heap, a, w);
}

BeValue IntFuncs_AddInt(BeHeap *heap, BeValue a, BeValue w)
{
	// note adding and comparing against BE_INT_MAX doesn't work for negative numbers, we do have to do the shift i
	// think
	i32 c;
	if (__builtin_sadd_overflow(a << 3, w << 3, &c)) {
		assert(0);  // TODO
	}
	return (BeValue)c >> 3;
}

BeValue IntFuncs_SubInt(BeHeap *heap, BeValue a, BeValue w)
{
	i32 c;
	if (__builtin_ssub_overflow((i32)a << 3 >> 3, (i32)w << 3 >> 3, &c)) {
		assert(0);  // TODO
	}
	return (BeValue)c & ~BE_TAG_MASK;
}

BeValue IntFuncs_MulInt(BeHeap *heap, BeValue a, BeValue w)
{
	i32 c;
	if (__builtin_smul_overflow((i32)a << 3 >> 3, (i32)w << 3 >> 3, &c)) {
		assert(0);  // TODO
	}
	return (BeValue)c & ~BE_TAG_MASK;
}

BeValue IntFuncs_DivInt(BeHeap *heap, BeValue a, BeValue w)
{
	return ((i32)a << 3 >> 3) / ((i32)w << 3 >> 3) & ~BE_TAG_MASK;
}

struct TypeFuncs TYPEFUNCS[] = {
	[BE_TAG_INT >> 29] = {
		.Negate = IntFuncs_Negate,
		.Add = IntFuncs_Add,
		.Sub = IntFuncs_Sub,
		.Mul = IntFuncs_Mul,
		.Div = IntFuncs_Div,
		.AddInt = IntFuncs_AddInt,
		.SubInt = IntFuncs_SubInt,
		.MulInt = IntFuncs_MulInt,
		.DivInt = IntFuncs_DivInt,
	}
};

// platform-dependent not for correctness but to minimize the amount of register shuffling we have to do when calling
// from the VM to runtime functions.
// 
// the preserve_nonecc argument passing order is not documented and surprisingly hard to ascertain. it appears to depend
// on the widths of the arguments. for the signature below (void*, void*, void*, u8, u16, void*, void*, void*, void*) at
// present (as of llvm/clang 21.1.0) the order goes:
//   r12 r13 r14 rdi rsi r15 rdx rcx r8  (r9  r11)  (x86)
//   x20 x21 x22 w0  w1  x23 x24 x25 x26 (x27 x28)  (aarch64)
// 
// if they were all machine-word-width:
//   r12 r13 r14 r15 rdi rsi rdx rcx r8  (r9 r11 rax)  (x86)
//   x20 x21 x22 x23 x24 x25 x26 x27 x28 (x0 x1 x2)    (aarch64)
// 
// for reference, sysv:
//   rdi rsi rdx rcx r8 r9
// and microsoft:
//   rcx rdx r8 r9
// and aarch64:
//   x0 x1 x2 x3 x4 x5 x6 x7
// 
// TODO this change in order where it switches to using w0/x0 and w1/x1 for the smaller arguments is somewhat annoying,
// and for ARM in particular we might want to pass word-width arguments (there are no tricks we can do on ARM with
// byte-sized reigsters anyway, while we might be able to save some instructions on x86 this way)
// 
// preserve_most/preserve_all match the host argument order. thus we want interpreter state that gets passed to runtime
// functions to start from the argument matching the host cc. also, runtime functions that may trigger a garbage
// collection take and return 1 additional pointer which may be moved during the gc; this is currently not very useful
// but is necessary to keep open the option of moving to an accumulator machine design. there are a few different
// constraints at play here:
// 
//   - broadly speaking, we have two types of runtime helper functions: ones that take a ~BeHeap~ and ones that take a
//     ~BeVMState~. we would like to avoid shuffling as much as possible, so the current design is for the former to
//     take a ~BeHeap~ as their first argument and the latter to take a ~BeVMState~ as their /second/ argument.
//   - runtime helpers don't need access to the pc, rbase, next handler address, constant pool, call stack, or a/d
//     fields, so those should be in the arguments that don't overlap between opcode handlers and helper functions
//   - r11 is not saved by preserve_mostcc/preserve_allcc so we would like to avoid using that for interpreter state
//   - return values are in rax and rdx (or x0 and x1), so for passing and returning the accumulator for functions that
//     may move it we would like the accumulator to be in one of those
//   - on x86, integer multiply and divide put their outputs in rax and rdx, so we should use those for in-flight values
//     (this works out nicely with the return value situation)
// 
// this may necessitate having some unused "filler" arguments in some functions to serve as placeholders to force others
// into other registers. as a reminder we can't use the same ones that were passed into us because we would like those
// registers to be usable as scratch registers in the handler without spilling anything, so uninitialized variables must
// be freshly declared before calling any function that uses filler arguments. it would be nice to be able to use the
// clang function ~__builtin_nondeterminate_value()~ which communicates our intention better, but that doesn't actually
// work: [[https://github.com/llvm/llvm-project/issues/101121]]. it's unclear to me if this is actually a bug or not.
// 
// note that preserve_nonecc does not make any guarantees about ABI stability, so this will have to be reëvaluated with
// each LLVM update
// 
// TODO consider pipelining the load of b/d (unfortunately this would require an additional & in the dispatch to mask
// off c in abc instructions, and since we don't know the format of the next instruction we would have to pay this
// penalty always, which is basically the same as doing a full abc decode always, so we might as well pipeline c also.
// might still be worth testing.)
// 
// TODO consider storing the constant pool/environment pointers in the register file (i.e. passing them as implicit
// arguments in r0 and r1)
// 
// that is, instead of LOADCONST doing ~rbase[a] = constpool[d]~, it would look more like
// ~rbase[a] = ((BeValue *)(heap + rbase[0]))[d]~
// 
// advantages:
//   - saves having to save/restore these pointers on calls
//   - frees up registers for use in instructions that don't access them - not currently an issue yet, but when the
//     interpreter is more complete check the disassembly and run benchmarks
// 
// disadvantages:
//   - requires an extra load when loading constants/envvals
#if defined(_WIN32)
// you'd think we could just compile with -mabi=sysv, but apparently the -mabi= option isn't supported on the
// x86_64-w64-windows-gnu target.
// 
// so then you'd think we could use ~#pragma clang attribute push(__attribute__((sysv_abi)), apply_to=function)~ to
// force every function to sysv anyway, but apparently that attribute is not supported in the #pragma clang attribute
// feature. we can't manually add it to everything because it can't be used at the same time as
// ~__attribute__((preserve_most/preserve_all))~. (this also rules out the pragma attempt even if it worked.)
// 
// so anyway, just switch the order around. the caveat here is that the ms abi can't return two registers from a
// function, which screws up codegen considerably for runtime functions that may run the gc. you'd think we could use
// the -freg-struct-return flag to force it to do that anyway, but that appears not to be supported on 64-bit targets.
// the only option may be to return (where possible) two 32-bit values packed together as a u64?
#define INSTR(op) \
	__attribute__((preserve_none)) \
	void op(Instr *pc, BeValue *rbase, void *next, u8 a, u16 d, void *unused, BeVMState *vm, BeHeap *heap)

#define PROLOGUE_AD \
	Instr thisi = *pc; \
	u8 next_a = (thisi >> 8) & 0xff; \
	u16 next_d = thisi >> 16; \
	Instr nexti = *++pc; \
	OpHandler next_next = DISPATCH_TABLE[nexti & 0xff];

#define PROLOGUE_ABC \
	PROLOGUE_AD \
	u8 b = d & 0xff; \
	u8 c = d >> 8;

#define NEXT() \
	void *unused_; \
	__attribute__((musttail)) return ((OpHandler)next)(pc, rbase, next_next, next_a, next_d, unused_, vm, heap);
#endif

typedef INSTR((*OpHandler));

OpHandler DISPATCH_TABLE[OP_NUMOPCODE];

#undef TYPECHECK
#undef CHECK_NUMBER
#undef CHECK_NUMBER2

#define TYPECHECK(v,t) if(unlikely(((v)&BE_TAG_MASK)!=(t)))VM_Raise(ETYPERR,vm);
#define CHECK_NUMBER(v) if(unlikely(!BeIsNumber((v))))VM_Raise(ETYPERR,vm);
#define CHECK_NUMBER2(v1,v2) if(unlikely(!BeIsNumber2((v1),(v2))))VM_Raise(ETYPERR,vm);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wuninitialized"

#define CONSTPOOL ((BeValue *)((uptr)heap + rbase[-1]))
#define ENVP ((BeValue *)((uptr)heap + rbase[-2]))

INSTR(I_HALT)
{
	return;
}

INSTR(I_LOADCONST)
{
	PROLOGUE_AD
	//rbase[a] = constpool[d];
	rbase[a] = CONSTPOOL[d];
	NEXT()
}

INSTR(I_LOADENV)
{
	PROLOGUE_AD
	//rbase[a] = env[d];
	rbase[a] = ENVP[d];
	NEXT()
}

INSTR(I_MAKEFUN)
{
	PROLOGUE_AD
	BeCodeObj *code = (BeCodeObj *)BeToObj(heap, CONSTPOOL[d]);
	assert(code->what == BE_OBJ_CODE);
	BeFun *f = rpmalloc_heap_alloc(heap, sizeof(BeFun) + sizeof(BeValue) * code->nenv);
	f->code = code;
	rbase[a] = BeFromFun(f);
	NEXT()
}

INSTR(I_PUTENV)
{
	PROLOGUE_ABC
	// don't need a typecheck because this can't be generated by user error; the assert in BeToFun will catch any
	// compiler bugs
	BeFun *f = BeToFun(heap, rbase[a]);
	f->env[c] = rbase[b];
	NEXT()
}

INSTR(I_MOVE)
{
	PROLOGUE_AD
	rbase[a] = rbase[d];
	NEXT()
}

enum { STACKFRAME_SLOT_N = 6 };

INSTR(I_CALL)
{
	u8 b = d & 0xff;
	u8 c = d >> 8;
	BeValue fv = rbase[a];
	TYPECHECK(fv, BE_TAG_FUN)
	BeFun *f = BeToFun(heap, fv);
	if (unlikely(c != f->code->nargs)) VM_Raise(EARGMISMATCH, vm);
	((void **)(rbase + b))[0] = pc+1;
	((void **)(rbase + b))[1] = rbase;
	//((void **)(rbase + b))[2] = constpool;
	//((void **)(rbase + b))[3] = env;
	rbase[b+4] = (BeValue)((uintptr_t)f->env & BE_HEAP_ALIGN-1);
	rbase[b+5] = (BeValue)((uintptr_t)f->code->constpool & BE_HEAP_ALIGN-1);
	Instr start = f->code->bc[0];
	void *unused_;
	__attribute__((musttail)) return DISPATCH_TABLE[start & 0xff](
		f->code->bc + 1, rbase + b + STACKFRAME_SLOT_N,
		DISPATCH_TABLE[f->code->bc[1] & 0xff], (start >> 8) & 0xff, start >> 16,
		unused_, vm, heap
	);
}

INSTR(I_RET)
{
	Instr *up_pc = ((void **)rbase)[-3];
	BeValue *up_rbase = ((void **)rbase)[-2];
	//BeValue *up_constpool = ((void **)rbase)[-2];
	//BeValue *up_env = ((void **)rbase)[-1];
	rbase[-STACKFRAME_SLOT_N] = rbase[a];
	Instr start = up_pc[-1];
	void *unused_;
	__attribute__((musttail)) return DISPATCH_TABLE[start & 0xff](
		up_pc, up_rbase,
		DISPATCH_TABLE[up_pc[0] & 0xff], (start >> 8) & 0xff, start >> 16,
		unused_, vm, heap
	);
}

INSTR(I_JUMP)
{
	Instr *target = &pc[(i16)d];
	Instr start = *target;
	void *unused_;
	__attribute__((musttail)) return DISPATCH_TABLE[start & 0xff](
		target + 1, rbase, DISPATCH_TABLE[target[1] & 0xff], (start >> 8) & 0xff, start >> 16, unused_, vm, heap
	);
}

INSTR(I_JUMPFALSE)
{
	if (rbase[a]) {
		PROLOGUE_AD
		NEXT()
	} else {
		Instr *target = &pc[(i16)d];
		Instr start = *target;
		void *unused_;
		__attribute__((musttail)) return DISPATCH_TABLE[start & 0xff](
			target + 1, rbase, DISPATCH_TABLE[target[1] & 0xff], (start >> 8) & 0xff, start >> 16, unused_, vm, heap
		);
	}
}

INSTR(I_JUMPFAIL)
{
	if (vm->flags & BE_MATCH_FAIL) {
		vm->flags &= ~BE_MATCH_FAIL;
		for (ix i = 0; i < countof(vm->rollback_occupied); ++i) {
			while (vm->rollback_occupied[i]) {
				ix j = ctz(vm->rollback_occupied[i]);
				rbase[64 * i + j] = vm->match_rollback[64 * i + j];
				vm->rollback_occupied[i] &= ~(1ull << j);
			}
		}
		Instr *target = &pc[(i16)d];
		Instr start = *target;
		void *unused_;
		__attribute__((musttail)) return DISPATCH_TABLE[start & 0xff](
			target + 1, rbase, DISPATCH_TABLE[target[1] & 0xff], (start >> 8) & 0xff, start >> 16, unused_, vm, heap
		);
	} else {
		PROLOGUE_AD
		Fill64(ssizeof(vm->rollback_occupied), vm->rollback_occupied, 0ull);
		NEXT()
	}
}

INSTR(I_MAKETUP)
{
	PROLOGUE_AD
	BeTuple *templ = (BeTuple *)BeToObj(heap, CONSTPOOL[d]);
	assert(templ->what == BE_OBJ_TUPLE);  // not generated by user code, skip real type check
	BeTuple *tup = rpmalloc_heap_alloc(heap, templ->z);
	_Static_assert(sizeof(BeObj) % 4 == 0);
	Copy32(templ->z, (u32 *)tup, (u32 *)templ);
	rbase[a] = BeFromObj((BeObj *)tup);
	NEXT()
}

INSTR(I_FILL)
{
	PROLOGUE_ABC
	BeTuple *tup = (BeTuple *)BeToObj(heap, rbase[a]);
	assert(tup->what == BE_OBJ_TUPLE);  // not generated by user code, skip real type check
	assert(c < BeTupleN(tup));
	tup->values[c] = rbase[b];  // TODO write barrier?
	NEXT()
}

INSTR(I_MATCH)
{
	PROLOGUE_ABC
	u8 rnext = a;
	u8 idxstack[256];
	BeTuple *patternstack[256];
	BeTuple *tupstack[256];
	ix depth = 0;
	BeTuple *pattern = (BeTuple *)BeToObj(heap, CONSTPOOL[c]);
	assert(pattern->what == BE_OBJ_TUPLE);  // not generated by user code, skip real type check
	BeValue vt = rbase[b];
	// save tested value in case we fail after beginning to set registers or a later match fails and we need to rollback
	// this one as well
	vm->match_rollback[b] = vt;
	vm->rollback_occupied[b / 64] |= (1ull << b % 64);
	if ((vt & BE_TAG_MASK) != BE_TAG_OBJ || BeToObj(heap, vt)->what != BE_OBJ_TUPLE) goto fail;
	BeTuple *tup = (BeTuple *)BeToObj(heap, vt);
	if (tup->z != pattern->z) goto fail;
	ix i = 0;
 loop:
	for (; i < BeTupleN(pattern); ++i) {
		BeValue v = pattern->values[i];
		BeValue m = tup->values[i];
		if (v == BE_HOLE) {
			rbase[rnext++] = m;
		} else switch (v & BE_TAG_MASK)
		{
		case BE_TAG_OBJ:
			if (BeToObj(heap, v)->what == BE_OBJ_TUPLE) {
				if ((m & BE_TAG_MASK) != BE_TAG_OBJ || BeToObj(heap, m)->what != BE_OBJ_TUPLE) goto fail;
				idxstack[depth] = (u8)i;
				patternstack[depth] = pattern;
				tupstack[depth++] = tup;
				i = -1;
				pattern = (BeTuple *)BeToObj(heap, v);
				tup = (BeTuple *)BeToObj(heap, m);
				break;
			}
			// fallthrough
		default:
			if (m != v) goto fail;
		}
	}
	if (depth != 0) {
		i = idxstack[--depth] + 1;
		pattern = patternstack[depth];
		tup = tupstack[depth];
		goto loop;
	}
	{NEXT()}
 fail:
	vm->flags |= BE_MATCH_FAIL;
	NEXT()
}

INSTR(I_TESTK)
{
	PROLOGUE_AD
	if (rbase[a] != CONSTPOOL[d]) vm->flags |= BE_MATCH_FAIL;
	NEXT()
}

INSTR(I_ORFAIL)
{
	PROLOGUE_AD
	if (vm->flags & BE_MATCH_FAIL) VM_Raise(EMATCHFAILURE, vm);
	NEXT()
}

INSTR(I_NEG_GENERIC)
{
	PROLOGUE_AD
	BeValue vw = rbase[d];
	CHECK_NUMBER(vw)
	rbase[a] = TYPEFUNCS[vw >> 29].Negate(heap, vw);
	NEXT()
}

INSTR(I_ADD_GENERIC)
{
	PROLOGUE_ABC
	BeValue va = rbase[b];
	BeValue vw = rbase[c];
	CHECK_NUMBER2(va,vw)
	rbase[a] = TYPEFUNCS[va >> 29].Add(heap, va, vw);
	NEXT()
}

INSTR(I_SUB_GENERIC)
{
	PROLOGUE_ABC
	BeValue va = rbase[b];
	BeValue vw = rbase[c];
	CHECK_NUMBER2(va,vw)
	rbase[a] = TYPEFUNCS[va >> 29].Sub(heap, va, vw);
	NEXT()
}

INSTR(I_MUL_GENERIC)
{
	PROLOGUE_ABC
	BeValue va = rbase[b];
	BeValue vw = rbase[c];
	CHECK_NUMBER2(va,vw)
	rbase[a] = TYPEFUNCS[va >> 29].Mul(heap, va, vw);
	NEXT()
}

INSTR(I_DIV_GENERIC)
{
	PROLOGUE_ABC
	BeValue va = rbase[b];
	BeValue vw = rbase[c];
	CHECK_NUMBER2(va,vw)
	rbase[a] = TYPEFUNCS[va >> 29].Div(heap, va, vw);
	NEXT()
}

#pragma clang diagnostic pop

OpHandler DISPATCH_TABLE[] = {
	[OP_HALT] = I_HALT,
	[OP_LOADCONST] = I_LOADCONST,
	[OP_LOADENV] = I_LOADENV,
	[OP_MAKEFUN] = I_MAKEFUN,
	[OP_PUTENV] = I_PUTENV,
	[OP_MOVE] = I_MOVE,
	[OP_CALL] = I_CALL,
	[OP_RET] = I_RET,
	[OP_JUMP] = I_JUMP,
	[OP_JUMPFALSE] = I_JUMPFALSE,
	[OP_JUMPFAIL] = I_JUMPFAIL,
	[OP_MAKETUP] = I_MAKETUP,
	[OP_FILL] = I_FILL,
	[OP_MATCH] = I_MATCH,
	[OP_TESTK] = I_TESTK,
	[OP_ORFAIL] = I_ORFAIL,
	[OP_NEG] = I_NEG_GENERIC,
	[OP_ADD] = I_ADD_GENERIC,
	[OP_SUB] = I_SUB_GENERIC,
	[OP_MUL] = I_MUL_GENERIC,
	[OP_DIV] = I_DIV_GENERIC,
};

BE_EXPORT
BeError BeEval(BeHeap *h, ssz n, const u8 s[n], BeValue *out)
{
	CompilerState cs = {0};
	cs.arenanext = cs.arenabase = VirtualAlloc(NULL, BE_COMPILER_ARENA_Z, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	cs.arenadown = cs.arenabase + BE_COMPILER_ARENA_Z;
	cs.heap = h;
	BeError err;
	if ((err = Catch(&cs.exh))) {
		return err;
	}
	cs.n = n; cs.s = s;
	FunctionState *fs = PushFunctionState(&cs);
	Advance(&cs);
	ValueDesc v = Expression(&cs, 0);
	Reg rfinal = ConsumeValue(&cs, v);
	EmitAD(&cs, OP_HALT, 0, 0);
	EmitAD(&cs, OP_HALT, 0, 0);  // need two since the load of next_next can go over the actual end of the bytecode
	BeVMState vm = {0};
	if ((err = Catch(&vm.exh))) {
		return err;
	}
	BeValue regfile[1024];
	Instr start = fs->bcbase[0];
	Instr next = fs->bcbase[1];
	ssz bcoffset = sizeof(BeCodeObj) + (fs->nextconst - 1) * sizeof(BeValue);
	ssz bcsize = (ptrdiff)fs->pc - (ptrdiff)fs->bcbase;
	BeCodeObj *code = rpmalloc_heap_alloc(cs.heap, bcoffset + bcsize);
	code->what = BE_OBJ_CODE;
	code->z = bcoffset + bcsize;
	code->maxreg = fs->maxreg;
	code->nargs = 0;
	code->nenv = (u8)fs->nenv;
	code->bc = (Instr *)((u8 *)code + bcoffset);
	Copy32(bcsize, code->bc, fs->bcbase);
	Copy32(fs->nextconst * sizeof(BeValue), code->constpool, fs->constpool);
	regfile[0] = 0;
	regfile[1] = (BeValue)((uptr)code->constpool & BE_HEAP_ALIGN-1);
	void *unused_ = NULL;
	DISPATCH_TABLE[start & 0xff](
		// pc, rbase, next, a, d, constpool, vm, heap
		fs->bcbase + 1, regfile + 2,
		DISPATCH_TABLE[next & 0xff], (start >> 8) & 0xff, start >> 16,
		unused_, &vm, cs.heap
	);
	VirtualFree(cs.arenabase, 0, MEM_RELEASE);
	*out = regfile[rfinal + 2];
	return 0;
}

#ifndef TEST
#include "win32/process.h"
#include "win32/misc.h"
	
void PrintFun(struct IoBuf *stdout, BeHeap *heap, BeCodeObj *f);

void PrintValue(struct IoBuf *stdout, BeHeap *heap, BeValue v, BeCodeObj **funcs, ix *funci)
{
	switch (v & BE_TAG_MASK)
	{
	case BE_TAG_INT:
		Format(stdout, " ", BeToInt(v));
		break;
	case BE_TAG_ATOM:
		if (v == BE_HOLE) Format(stdout, " <hole>");
		break;
	case BE_TAG_OBJ: {
		BeObj *o = BeToObj(heap, v);
		switch (o->what)
		{
		case BE_OBJ_CODE:
			Format(stdout, " <function ", (void *)(funcs[(*funci)++] = (BeCodeObj *)o), ">");
			break;
		case BE_OBJ_TUPLE:
			Format(stdout, " {");
			DO(BeTupleN((BeTuple *)o), PrintValue(stdout, heap, ((BeTuple *)o)->values[i], funcs, funci); if(i!=$n-1)Format(stdout, ","))
			Format(stdout, " }");
			break;
		}
		break;
	}
	}
}

void PrintFun(struct IoBuf *stdout, BeHeap *heap, BeCodeObj *f)
{
	PutLine(stdout, "\nfunction ", (void *)f, ":");
	BeCodeObj *funcs[8];
	ix funci = 0;
	Format(stdout, "constants:");
	for (ix i = 0; i < ((ptrdiff)f->bc - (ptrdiff)f->constpool) / ssizeof(BeValue); ++i) {
		BeValue v = f->constpool[i];
		PrintValue(stdout, heap, v, funcs, &funci);
	}
	Format(stdout, "\n\n");
	IoBufFlush(stdout);
	for (ix i = 0; i < (f->z - ((ptrdiff)f->bc - (ptrdiff)f)) / ssizeof(Instr); ++i) {
		Instr ins = f->bc[i];
		Disassemble(stdout, ins);
	}
	DO(funci, PrintFun(stdout, heap, funcs[i]));
};

void mainCRTStartup(void)
{
	u8 buf[512] = {0};
	struct IoBuf stdout = {.cap = ssizeof(buf), .b = buf, .h = GetStdHandle((DWORD)-11), .n = 0, .err = 0};

	u8 inb[512] = {0};

		//u8 fsbuf[sizeof(FunctionState) + sizeof(Instr) * 512] = {0};
	CompilerState cs = {0};
	cs.arenanext = cs.arenabase = VirtualAlloc(NULL, BE_COMPILER_ARENA_Z, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	cs.arenadown = cs.arenabase + BE_COMPILER_ARENA_Z;
	cs.heap = BeCreateHeap();
	FunctionState *fs = PushFunctionState(&cs);

	BeError err;
	if ((err = Catch(&cs.exh))) {
		PutLine(&stdout, "error ", err);
		ExitProcess(1);
		return;
	}

	PutLine(&stdout, "hello world");
	DWORD read;
	if (!ReadFile(GetStdHandle((DWORD)-10), inb, sizeof(inb), &read, NULL)) {
	struct IoBuf stdout = {.cap = ssizeof(buf), .b = buf, .h = GetStdHandle((DWORD)-11), .n = 0, .err = 0};
		PutLine(&stdout, "error ", (u32)GetLastError());
		ExitProcess(1);
		return;
	}

	{
		ssz sn = read, sr; u8 *ss = inb;
		Token tt;
		while ((sr = ReadToken(sn, ss, &tt))) {
			switch (tt.k)
			{
			case TINT: PutLine(&stdout, "TINT(", tt.intval, ")"); break;
			case TATOM: PutLine(&stdout, "TATOM (todo)"); break;
			case TIDENT: PutLine(&stdout, "TIDENT(", $S(tt.ident.n, tt.ident.name), ") => ", tt.ident.hash); break;
			default: PutLine(&stdout, TokenName(tt.k)); break;
			}
			sn -= sr;
			ss += sr;
		}
	}
	
	cs.s = inb; cs.n = read;
	fs->pc = fs->bcbase; fs->nextreg = 0; fs->nlocals = 0; fs->nenv = 0; fs->nextconst = 0; fs->scope = 0;
	PutLine(&stdout, "read ", (u32)read, " bytes: ", $S(cs.n,cs.s));

	Advance(&cs);
	ValueDesc v = Expression(&cs, 0);
	Reg rfinal = ConsumeValue(&cs, v);
	EmitAD(&cs, OP_HALT, 0, 0);
	EmitAD(&cs, OP_HALT, 0, 0);  // need two since the load of next_next can go over the actual end of the bytecode

	BeCodeObj *funcs[256];
	ix funci = 0;
	Format(&stdout, "constants:");
	for (i16 i = 0; i < fs->nextconst; ++i) {
		BeValue v = fs->constpool[i];
		PrintValue(&stdout, cs.heap, v, funcs, &funci);
	}
	Format(&stdout, "\n\n");
	IoBufFlush(&stdout);

	for (Instr *i = fs->bcbase; i < fs->pc; ++i) {
		Instr ins = *i;
		Disassemble(&stdout, ins);
	}

	DO(funci, PrintFun(&stdout, cs.heap, funcs[i]));

	BeVMState vm = {0};
	if ((err = Catch(&vm.exh))) {
		PutLine(&stdout, "vm error: ", err);
		ExitProcess(1);
		return;
	}
	ssz bcoffset = sizeof(BeCodeObj) + (fs->nextconst - 1) * sizeof(BeValue);
	ssz bcsize = (ptrdiff)fs->pc - (ptrdiff)fs->bcbase;
	BeCodeObj *code = rpmalloc_heap_alloc(cs.heap, bcoffset + bcsize);
	code->what = BE_OBJ_CODE;
	code->z = bcoffset + bcsize;
	code->maxreg = fs->maxreg;
	code->nargs = 0;
	code->nenv = (u8)fs->nenv;
	code->bc = (Instr *)((u8 *)code + bcoffset);
	Copy32(bcsize, code->bc, fs->bcbase);
	Copy32(fs->nextconst * sizeof(BeValue), code->constpool, fs->constpool);
	BeValue regfile[1024];
	Instr start = code->bc[0];
	Instr next = code->bc[1];
				void *unused_ = NULL;
				regfile[0] = 0;
				regfile[1] = (BeValue)((uptr)code->constpool & BE_HEAP_ALIGN-1);
	DISPATCH_TABLE[start & 0xff](
		// pc, rbase, next, a, d, constpool, vm, heap
		fs->bcbase + 1, regfile + 2,
		DISPATCH_TABLE[next & 0xff], (start >> 8) & 0xff, start >> 16,
		unused_, &vm, cs.heap
	);
	for (i32 i = 0; i < fs->maxreg; ++i) {
		PutLine(&stdout, "r", i, " contents: ", regfile[i+2]);
	}
	Format(&stdout, "rfinal: r", rfinal, ":");
	PrintValue(&stdout, cs.heap, regfile[rfinal+2], funcs, &funci);
	Format(&stdout, "\n");
	IoBufFlush(&stdout);

	BeDestroyHeap(cs.heap);
	ExitProcess(0);
}
#endif

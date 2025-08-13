#include "common.h"

#include "iobuf.c"

typedef enum { EOK, EMEM, EBADTOKEN, EPARSEERROR, EBCTOOLONG, ETOOMANYLOCALS, EREDECL, ETYPERR } Error;

typedef enum {
	TEOF, TINVALID, TINT, TATOM, TIDENT,
	TDO, TEND, TFUN, TIF, TTHEN, TWHILE,
	TLPAREN, TRPAREN, TPLUS, TMINUS, TSTAR, TPERCENT, TEQ, TASSIGN, TEQEQ
} TokenType;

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
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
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
	case '(': YIELD(TLPAREN);
	case ')': YIELD(TRPAREN);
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
			if (*(u32 *)(s+start) == 'neht') t->k = TTHEN;
			break;
		case 5:
			// verified there are no collisions with this hash and any 5th valid identifier character
			if (h == 191284826 && *(u32 *)(s+start) == 'lihw') t->k = TWHILE;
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

/*enum { BE_INT_MAX = 1<<29, BE_TAG_MASK = 0xE0000000, BE_FLOAT_OFFSET = 0x60000000 };
enum {
	BE_TAG_ATOM = 0x0, BE_TAG_INT = 0x40000000, BE_TAG_BOXFLOAT = 0x60000000, BE_TAG_OBJ = 0x80000000,
	BE_TAG_IMMFLOAT1 = 0xC0000000, BE_TAG_IMMFLOAT2 = 0xE0000000
};
enum {
	NUMBER_CHECK_a = 0xE0000000, NUMBER_CHECK_b = 0x40000000, NUMBER_CHECK_c = 0x40000000,
	IMMFLOAT_CHECK_a_M = 0xC0000000, IMMFLOAT_CHECK_b_M = 0xC0000000,
	IMMFLOAT_CHECK_a_D = 0xC0000000, IMMFLOAT_CHECK_b_D = 0xE0000000, IMMFLOAT_CHECK_c_D = 0xC0000000
};*/
enum { BE_INT_MAX = 1<<29, BE_TAG_MASK = 0xe0000000, BE_FLOAT_OFFSET = 0x60000000 };
enum {
        BE_TAG_ATOM = 0x0, BE_TAG_INT = 0x40000000, BE_TAG_IMMFLOAT1 = 0xc0000000, BE_TAG_IMMFLOAT2 = 0xe0000000,
        BE_TAG_BOXNUM = 0x60000000, BE_TAG_FUN = 0xa0000000, BE_TAG_OBJ = 0x80000000
};
enum {
        BE_NUMBER_CHECK_a = 0x40000000, BE_NUMBER_CHECK_b = 0xe0000000, BE_NUMBER_CHECK_c = 0x40000000,
        BE_IMMFLOAT_CHECK_a_M = 0xc0000000, BE_IMMFLOAT_CHECK_b_M = 0xc0000000,
        BE_IMMFLOAT_CHECK_a_D = 0xe0000000, BE_IMMFLOAT_CHECK_b_D = 0xc0000000, BE_IMMFLOAT_CHECK_c_D = 0xc0000000
};

BeValue BeFromInt(i32 n)
{
	assert(n <= BE_INT_MAX);
	return BE_TAG_INT | n;
}

i32 BeToInt(BeValue v)
{
	return v & ~BE_TAG_INT;
}

enum { OP_FMT_A, OP_FMT_AK, OP_FMT_ABC, OP_FMT_AC };

#define LIST_OPCODES(X) \
	X(OP_RETURN, OP_FMT_A) \
	X(OP_LOADCONST, OP_FMT_AK) \
	X(OP_MOVE, OP_FMT_AC) \
	X(OP_NEG, OP_FMT_AC) \
	X(OP_ADD, OP_FMT_ABC) \
	X(OP_SUB, OP_FMT_ABC) \
	X(OP_MUL, OP_FMT_ABC) \
	X(OP_DIV, OP_FMT_ABC)

#define ENUMERATE_OPCODES(opc, _) opc,
typedef enum { LIST_OPCODES(ENUMERATE_OPCODES) } Opcode;
#undef ENUMERATE_OPCODES

typedef u8 Reg;
typedef u32 Instr;

typedef struct {
	ssz n;
	const u8 *name;
	i16 scope;
	Reg r;
} LocalVar;

enum { BE_MAX_CONST = 256, BE_MAX_LOCAL = 256 };

typedef struct FunctionState {
	BeValue constpool[BE_MAX_CONST];
	LocalVar locals[BE_MAX_LOCAL];
	struct FunctionState *parent;
	//Instr *pc;
	ix bci;
	ix bcmax;
	i32 nextreg;
	i32 nlocals;
	i16 nextconst;
	i16 scope;
	//Instr bcbase[];
	Instr bc[];
} FunctionState;

typedef struct {
	JumpBuf exh;
	Token t;
	ssz n;
	u8 *s;
	FunctionState *fs;
	Error err;
} CompilerState;

_Noreturn void Raise(CompilerState *cs, Error err)
{
	cs->err = err;
	Jump(cs->exh);
}

i16 PushConstant(CompilerState *cs, BeValue constant)
{
	i16 idx = cs->fs->nextconst++;
	cs->fs->constpool[idx] = constant;
	return idx;
}

void Emit(CompilerState *cs, Instr inst)
{
	if (cs->fs->bci >= cs->fs->bcmax) {
		Raise(cs, EBCTOOLONG);
	}
	cs->fs->bc[cs->fs->bci++] = inst;
}

void EmitAD(CompilerState *cs, Opcode op, Reg a, u16 d)
{
	Emit(cs, (d << 16) | (a << 8) | op);
}

void EmitABC(CompilerState *cs, Opcode op, Reg a, Reg b, Reg c)
{
	Emit(cs, (c << 24) | (b << 16) | (a << 8) | op);
}

Reg AllocReg(CompilerState *cs)
{
	return (Reg)cs->fs->nextreg++;
}

void FreeReg(CompilerState *cs, Reg r)
{
	if (r == cs->fs->nextreg-1) {
		--cs->fs->nextreg;
	}
}

i32 LookupLocal(CompilerState *cs, Identifier *ident, i16 scope, LocalVar **out)
{
	i32 i = ident->hash;
	i32 step = (ident->hash >> 24) | 1;
	while (1) {
		i = (i + step) & BE_MAX_LOCAL-1;
		LocalVar *var = &cs->fs->locals[i];
		if (var->n == 0) {
			if (cs->fs->nlocals == BE_MAX_LOCAL) {
				Raise(cs, ETOOMANYLOCALS);
			}
			*out = var;
			return 0;
		} else if (var->n == ident->n && var->scope == scope && Eq8(var->n, var->name, ident->name)) {
			*out = var;
			return 1;
		}
	}
	__builtin_unreachable();
}

typedef enum { VREG, VCONST, VUNBOUND, VBOUND } ValueKind;

typedef struct {
	ValueKind k;
	union {
		Reg r;
		i16 constidx;
		LocalVar *var;
	};
} ValueDesc;

Reg ReifyValue(CompilerState *cs, ValueDesc v, i32 reghint)
{
	Reg r;
	switch (v.k)
	{
	case VUNBOUND:
		assert(r=0);
		break;
	case VREG:
		r = v.r;
		break;
	case VCONST:
		r = reghint == -1 ? AllocReg(cs) : (Reg)reghint;
		EmitAD(cs, OP_LOADCONST, r, v.constidx);
		break;
	case VBOUND:
		if (reghint != -1 && v.var->r != reghint) {
			r = (Reg)reghint;
			EmitAD(cs, OP_MOVE, r, v.var->r);
		} else {
			r = v.var->r;
		}
		break;
	}
	return r;
}

void Advance(CompilerState *cs)
{
	ssz read = ReadToken(cs->n, cs->s, &cs->t);
	cs->n -= read;
	cs->s += read;
}

void Consume(CompilerState *cs, TokenType expect)
{
	if (cs->t.k != expect) Raise(cs, EPARSEERROR);
	Advance(cs);
}

_Noreturn ValueDesc RaiseNudError(CompilerState *cs, Token *_t, i32 _dst)
{
	Raise(cs, EPARSEERROR);
}

_Noreturn ValueDesc RaiseLedError(CompilerState *cs, Token *_t, i32 _dst, ValueDesc _v)
{
	Raise(cs, EPARSEERROR);
}

ValueDesc Expression(CompilerState *cs, i32 rbp, i32 dst);

ValueDesc ParseInt(CompilerState *cs, Token *t, i32 _dst)
{
	i16 idx = PushConstant(cs, BeFromInt(t->intval));
	return (ValueDesc){.k = VCONST, .constidx = idx};
}

ValueDesc ParseIdent(CompilerState *cs, Token *t, i32 _dst)
{
	LocalVar *var;
	for (i16 scope = cs->fs->scope; scope >= 0; --scope) {
		if (LookupLocal(cs, &t->ident, scope, &var)) {
			return (ValueDesc){.k = VBOUND, .var = var};
		}
	}
	Reg r = AllocReg(cs);
	var->n = t->ident.n;
	var->name = t->ident.name;
	var->scope = cs->fs->scope;
	var->r = r;
	return (ValueDesc){.k = VUNBOUND, .var = var};
}

ValueDesc ParseFun(CompilerState *cs, Token *_t, i32 dst)
{
	Token namet = cs->t;
	Consume(cs, TIDENT);
	ValueDesc name = ParseIdent(cs, &namet, -1);
	if (name.k == VBOUND) {
		Raise(cs, EREDECL);
	}
	FunctionState *fs = VirtualAlloc(NULL, 64 * 4096, MEM_RESERVE, PAGE_NOACCESS);
	if (fs == NULL) {
		Raise(cs, EMEM);
	}
	if (VirtualAlloc(fs, sizeof(FunctionState), MEM_COMMIT, PAGE_READWRITE) == NULL) {
		Raise(cs, EMEM);
	}
	fs->parent = cs->fs;
	//fs->pc = fs->bcbase = (u8 *)fs + sizeof(FunctionState);
	fs->nextreg = 0;
	fs->nlocals = 0;
	fs->nextconst = 0;
	fs->scope = 0;
	cs->fs = fs;
	Consume(cs, TLPAREN);
	Consume(cs, TRPAREN);
	ValueDesc ret = Expression(cs, 0, 0);
	Reg r = ReifyValue(cs, ret, 0);
	if (r != 0) {
		EmitAD(cs, OP_MOVE, 0, r);
	}
	Consume(cs, TEND);
	ValueDesc fun = {.k = VCONST, };
	return fun;
}

ValueDesc ParseParens(CompilerState *cs, Token *_t, i32 dst)
{
	ValueDesc v = Expression(cs, 0, dst);
	Consume(cs, TRPAREN);
	return v;
}

ValueDesc ParseVarDecl(CompilerState *cs, Token *_t, i32 dst, ValueDesc target)
{
	if (target.k == VBOUND) {
		Raise(cs, EREDECL);
	} else if (target.k != VUNBOUND) {
		Raise(cs, EPARSEERROR);
	}
	++cs->fs->nlocals;
	ValueDesc v = Expression(cs, 9, target.var->r);
	Reg r = ReifyValue(cs, v, target.var->r);
	if (r != target.var->r) {
		EmitAD(cs, OP_MOVE, target.var->r, r);
	}
	if (dst != -1) {
		EmitAD(cs, OP_MOVE, (Reg)dst, target.var->r);
		return (ValueDesc){.k = VREG, .r = (Reg)dst};
	} else {
		return (ValueDesc){.k = VBOUND, .var = target.var};
	}
}

ValueDesc ParseAssignment(CompilerState *cs, Token *_t, i32 dst, ValueDesc target)
{
	if (target.k != VBOUND) {
		Raise(cs, EPARSEERROR);
	}
	ValueDesc v = Expression(cs, 9, target.var->r);
	Reg r = ReifyValue(cs, v, target.var->r);
	if (r != target.var->r) {
		EmitAD(cs, OP_MOVE, target.var->r, r);
	}
	if (dst != -1) {
		EmitAD(cs, OP_MOVE, (Reg)dst, target.var->r);
		return (ValueDesc){.k = VREG, .r = (Reg)dst};
	} else {
		return (ValueDesc){.k = VBOUND, .var = target.var};
	}
}

ValueDesc ParseMonad(CompilerState *cs, Token *t, i32 dst);
ValueDesc ParseDyad(CompilerState *cs, Token *t, i32 dst, ValueDesc a);

enum { MONADIC_BP = 100 };

struct {
	i32 lbp;
	ValueDesc (*nud)(CompilerState *, Token *, i32);
	ValueDesc (*led)(CompilerState *, Token *, i32, ValueDesc);
} TOKEN_TABLE[] = {
	[TEOF] = {.lbp = 0, .nud = RaiseNudError, .led = RaiseLedError},
	[TINT] = {.lbp = 0, .nud = ParseInt, .led = RaiseLedError},
	[TIDENT] = {.lbp = 0, .nud = ParseIdent, .led = RaiseLedError},
	//[TFUN] = {.lbp = 0, .nud = ParseFun, .led = RaiseLedError},
	[TLPAREN] = {.lbp = MONADIC_BP + 10, .nud = ParseParens, .led = RaiseLedError},
	[TEQ] = {.lbp = 10, .nud = RaiseNudError, .led = ParseVarDecl},
	[TASSIGN] = {.lbp = 10, .nud = RaiseNudError, .led = ParseAssignment},
	[TPLUS] = {.lbp = 20, .nud = RaiseNudError, .led = ParseDyad},
	[TMINUS] = {.lbp = 20, .nud = ParseMonad, .led = ParseDyad},
	[TSTAR] = {.lbp = 40, .nud = RaiseNudError, .led = ParseDyad},
	[TPERCENT] = {.lbp = 40, .nud = RaiseNudError, .led = ParseDyad}
};

ValueDesc Expression(CompilerState *cs, i32 rbp, i32 dst)
{
	Token t = cs->t;
	Advance(cs);
	ValueDesc a = TOKEN_TABLE[t.k].nud(cs, &t, dst);
	t = cs->t;
	while (rbp < TOKEN_TABLE[t.k].lbp) {
		Advance(cs);
		a = TOKEN_TABLE[t.k].led(cs, &t, dst, a);
		t = cs->t;
	}
	return a;
}

#define TYPECHECK(v,t) do{if(unlikely(((v)&BE_TAG_MASK)!=(t)))Raise(cs,ETYPERR);}while(0)
#define CHECK_NUMBER(v) do{if(unlikely(((v)&NUMBER_CHECK_a&NUMBER_CHECK_b)!=NUMBER_CHECK_c))Raise(cs,ETYPERR);}while(0)

struct {
	Opcode op;
	BeValue (^eval)(CompilerState *cs, BeValue w);
} MONADIC_OPS[] = {
	[TMINUS] = {
		.op = OP_NEG,
		.eval = ^(CompilerState *cs, BeValue w) { TYPECHECK(w, BE_TAG_INT); return BeFromInt(-BeToInt(w)); }
	}
};

ValueDesc ParseMonad(CompilerState *cs, Token *t, i32 dst)
{
	ValueDesc w = Expression(cs, MONADIC_BP, dst);
	if (w.k == VCONST) {
		BeValue folded = MONADIC_OPS[t->k].eval(cs, cs->fs->constpool[w.constidx]);
		cs->fs->constpool[w.constidx] = folded;
	}
	Reg rw = ReifyValue(cs, w, dst);
	EmitAD(cs, MONADIC_OPS[t->k].op, (Reg)dst, rw);
	return (ValueDesc){.k = VREG, .r = (Reg)dst};
}

Opcode DYADIC_OPS[] = {
	[TPLUS] = OP_ADD,
	[TMINUS] = OP_SUB,
	[TSTAR] = OP_MUL,
	[TPERCENT] = OP_DIV
};

ValueDesc ParseDyad(CompilerState *cs, Token *t, i32 dst, ValueDesc a)
{
	Reg ra = ReifyValue(cs, a, dst);
	Reg rw = AllocReg(cs);
	ValueDesc w = Expression(cs, TOKEN_TABLE[t->k].lbp, rw);
	rw = ReifyValue(cs, w, rw);
	EmitABC(cs, DYADIC_OPS[t->k], (Reg)dst, ra, rw);
	FreeReg(cs, rw);
	return (ValueDesc){.k = VREG, .r = (Reg)dst};
}

#undef TEST
#include "win32/process.h"
u32 GetLastError(void);

void mainCRTStartup(void)
{
	u8 buf[512] = {0};
	struct IoBuf stdout = {.cap = ssizeof(buf), .b = buf, .h = GetStdHandle((DWORD)-11), .n = 0, .err = 0};

	u8 inb[512] = {0};

	u8 fsbuf[sizeof(FunctionState) + sizeof(Instr) * 512] = {0};
	FunctionState *fs = (FunctionState *)fsbuf;
	CompilerState cs = {0};
	cs.fs = fs;

	if (SetJump(cs.exh)) {
		PutLine(&stdout, "error, ", cs.err);
		ExitProcess(1);
		return;
	}

	PutLine(&stdout, "hello world");
	DWORD read;
	if (!ReadFile(GetStdHandle((DWORD)-10), inb, sizeof(inb), &read, NULL)) {
		PutLine(&stdout, "error ", GetLastError());
		ExitProcess(1);
		return;
	}

	{
		ssz sn = read, sr; u8 *ss = inb;
		Token tt;
		while ((sr = ReadToken(sn, ss, &tt))) {
			switch (tt.k)
			{
			case TEOF: PutLine(&stdout, "TEOF"); break;
			case TINVALID: PutLine(&stdout, "TINVALID"); break;
			case TINT: PutLine(&stdout, "TINT(", tt.intval, ")"); break;
			case TATOM: PutLine(&stdout, "TATOM (todo)"); break;
			case TIDENT: PutLine(&stdout, "TIDENT(", $S(tt.ident.n, tt.ident.name), ") => ", tt.ident.hash); break;
			case TDO: PutLine(&stdout, "TDO"); break;
			case TEND: PutLine(&stdout, "TEND"); break;
			case TFUN: PutLine(&stdout, "TFUN"); break;
			case TIF: PutLine(&stdout, "TIF"); break;
			case TTHEN: PutLine(&stdout, "TTHEN"); break;
			case TWHILE: PutLine(&stdout, "TWHILE"); break;
			case TLPAREN: PutLine(&stdout, "TLPAREN"); break;
			case TRPAREN: PutLine(&stdout, "TRPAREN"); break;
			case TPLUS: PutLine(&stdout, "TPLUS"); break;
			case TMINUS: PutLine(&stdout, "TMINUS"); break;
			case TSTAR: PutLine(&stdout, "TSTAR"); break;
			case TPERCENT: PutLine(&stdout, "TPERCENT"); break;
			case TEQ: PutLine(&stdout, "TEQ"); break;
			case TASSIGN: PutLine(&stdout, "TASSIGN"); break;
			case TEQEQ: PutLine(&stdout, "TEQEQ"); break;
			}
			sn -= sr;
			ss += sr;
		}
	}
	
	cs.s = inb; cs.n = read; cs.err = 0;
	fs->bcmax = 512; fs->nextreg = 0; fs->nlocals = 0; fs->nextconst = 0; fs->scope = 0;
	PutLine(&stdout, "read ", (u32)read, " bytes: ", $S(cs.n,cs.s));

	Advance(&cs);
	ValueDesc v = Expression(&cs, 0, 42);
	ReifyValue(&cs, v, 42);

	Format(&stdout, "constants: ");
	for (i16 i = 0; i < fs->nextconst; ++i) {
		Format(&stdout, BeToInt(fs->constpool[i]), " ");
	}
	Format(&stdout, "\n\n");
	IoBufFlush(&stdout);

	for (ix i = 0; i < fs->bci; ++i) {
		Instr inst = fs->bc[i];
		switch (inst & 0xff)
		{
		case OP_RETURN: PutLine(&stdout, "RETURN\tr", inst >> 8); break;
		case OP_LOADCONST: PutLine(&stdout, "LOADCONST\tr", (inst >> 8) & 0xff, "\tk", inst >> 16); break;
		case OP_MOVE: PutLine(&stdout, "MOVE    \tr", (inst >> 8) & 0xff, "\tr", inst >> 16); break;
		case OP_ADD: PutLine(&stdout, "ADD     \tr", (inst >> 8) & 0xff, "\tr", (inst >> 16) & 0xff, "\tr", inst >> 24); break;
		case OP_SUB: PutLine(&stdout, "SUB     \tr", (inst >> 8) & 0xff, "\tr", (inst >> 16) & 0xff, "\tr", inst >> 24); break;
		case OP_MUL: PutLine(&stdout, "MUL     \tr", (inst >> 8) & 0xff, "\tr", (inst >> 16) & 0xff, "\tr", inst >> 24); break;
		case OP_NEG: PutLine(&stdout, "NEG     \tr", (inst >> 8) & 0xff, "\tr", inst >> 16); break;
		}
	}

	ExitProcess(0);
}

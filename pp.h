// See e.g. https://github.com/pfultz2/Cloak/wiki/C-Preprocessor-tricks,-tips,-and-idioms

#define PASTE(a,...) a ## __VA_ARGS__
#define CAT(a,...) PASTE(a,__VA_ARGS__)

#define ENUMERATE(x) x,
#define ID(x) x
#define STRINGIFY(x) #x

#define EMPTY()
#define BLOCK_EXPANSION(x) x EMPTY()
#define DEFER(...) __VA_ARGS__ BLOCK_EXPANSION(EMPTY)()
#define EXPAND(...) __VA_ARGS__
#define EAT(...)

#define EVAL(...)  EVAL1(EVAL1(EVAL1(__VA_ARGS__)))
#define EVAL1(...) EVAL2(EVAL2(EVAL2(__VA_ARGS__)))
#define EVAL2(...) EVAL3(EVAL3(EVAL3(__VA_ARGS__)))
#define EVAL3(...) EVAL4(EVAL4(EVAL4(__VA_ARGS__)))
#define EVAL4(...) EVAL5(EVAL5(EVAL5(__VA_ARGS__)))
#define EVAL5(...) EXPAND(EXPAND(EXPAND(__VA_ARGS__)))

#define IF_(b) PASTE(IF__,b)
#define IF__0(t,...) __VA_ARGS__
#define IF__1(t,...) t

#define NEGATE(x) PASTE(NEGATE_,x)
#define NEGATE_0 1
#define NEGATE_1 0

#define CHECK_N(x,n,...) n
#define CHECK(...) CHECK_N(__VA_ARGS__,0,)
#define PROBE(x) x, 1,
#define IS_PAREN_PROBE(...) PROBE(~)
#define IS_PAREN(x) CHECK(IS_PAREN_PROBE x)

#define NOT(x) CHECK(PASTE(NOT_,x))
#define NOT_0 PROBE(~)
#define AND(x) PASTE(AND_,x)
#define AND_0(y) 0
#define AND_1(y) y
#define OR(x) PASTE(OR_,x)
#define OR_0(y) y
#define OR_1(y) 1

#define IS_TRUTHY(x) NEGATE(NOT(x))
#define IF(pred) IF_(IS_TRUTHY(pred))

#define WHEN(pred) IF(pred)(EXPAND,EAT)
#define UNLESS(pred) IF(pred)(EAT,EXPAND)

#define NEQ_COMPARABLE(x,y) IS_PAREN(COMPARE_##x(COMPARE_##y)(()))
#define IS_COMPARABLE(x) IS_PAREN(CAT(COMPARE_,x)(()))
#define NOT_EQUAL(x,y) \
  IF_(AND(IS_COMPARABLE(x))(IS_COMPARABLE(y))) \
  (                                                            \
    NEQ_COMPARABLE,                                        \
    1 EAT                                                  \
  )(x,y)
#define EQUAL(x,y) NEGATE(NOT_EQUAL(x,y))

#define REPEAT_(n,f,...)      \
  WHEN(n)                    \
  (                              \
    DEFER(REPEAT__) ()  (DEC(n), f, __VA_ARGS__) \
    DEFER(f) (DEC(n), __VA_ARGS__)                   \
  )

#define REPEAT__() REPEAT_

#define REPEAT(...) EVAL(REPEAT_(__VA_ARGS__))

#define N_VA_ARGS_(_0,_1,_2,_3,_4,_5,_6,_7,_8,_9,_10,_11,_12,_13,_14,_15,_16,_17,_18,_19,_20,_21,_22,_23,_24,_25,_26,_27,_28,_29,_30,_31,N,...) N
#define N_VA_ARGS(...) N_VA_ARGS_(~,##__VA_ARGS__,31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0)

#define OVERLOAD(fn, ...) CAT(fn, N_VA_ARGS(__VA_ARGS__))(__VA_ARGS__)

// https://www.scs.stanford.edu/~dm/blog/va-opt.html
#define FOREACH(f,...) __VA_OPT__(EVAL(FOREACH_IMPL(f, __VA_ARGS__)))
#define FOREACH_IMPL(f,x,...) f(x) __VA_OPT__(BLOCK_EXPANSION(FOREACH_RECURSE) ()  (f, __VA_ARGS__))
#define FOREACH_RECURSE() FOREACH_IMPL


// No nicer way to write this. More cases can be added on an as-needed basis.
// Saturate instead of wraparound.
#define INC(x) PASTE(INC_,x)
#define INC_0 1
#define INC_1 2
#define INC_2 3
#define INC_3 4
#define INC_4 5
#define INC_5 6
#define INC_6 7
#define INC_7 8
#define INC_8 9
#define INC_9 10
#define INC_10 11
#define INC_11 12
#define INC_12 13
#define INC_13 14
#define INC_14 15
#define INC_15 16
#define INC_16 17
#define INC_17 18
#define INC_18 19
#define INC_19 20
#define INC_20 21
#define INC_21 22
#define INC_22 23
#define INC_23 24
#define INC_24 25
#define INC_25 26
#define INC_26 27
#define INC_27 28
#define INC_28 29
#define INC_29 30
#define INC_30 31
#define INC_31 32
#define INC_32 33
#define INC_33 34
#define INC_34 35
#define INC_35 36
#define INC_36 37
#define INC_37 38
#define INC_38 39
#define INC_39 40
#define INC_40 41
#define INC_41 42
#define INC_42 43
#define INC_43 44
#define INC_44 45
#define INC_45 46
#define INC_46 47
#define INC_47 48
#define INC_48 49
#define INC_49 50
#define INC_50 51
#define INC_51 52
#define INC_52 53
#define INC_53 54
#define INC_54 55
#define INC_55 56
#define INC_56 57
#define INC_57 58
#define INC_58 59
#define INC_59 60
#define INC_60 61
#define INC_61 62
#define INC_62 63
#define INC_63 63

#define DEC(x) PASTE(DEC_,x)
#define DEC_0 0
#define DEC_1 0
#define DEC_2 1
#define DEC_3 2
#define DEC_4 3
#define DEC_5 4
#define DEC_6 5
#define DEC_7 6
#define DEC_8 7
#define DEC_9 8
#define DEC_10 9
#define DEC_11 10
#define DEC_12 11
#define DEC_13 12
#define DEC_14 13
#define DEC_15 14
#define DEC_16 15
#define DEC_17 16
#define DEC_18 17
#define DEC_19 18
#define DEC_20 19
#define DEC_21 20
#define DEC_22 21
#define DEC_23 22
#define DEC_24 23
#define DEC_25 24
#define DEC_26 25
#define DEC_27 26
#define DEC_28 27
#define DEC_29 28
#define DEC_30 29
#define DEC_31 30
#define DEC_32 31
#define DEC_33 32
#define DEC_34 33
#define DEC_35 34
#define DEC_36 35
#define DEC_37 36
#define DEC_38 37
#define DEC_39 38
#define DEC_40 39
#define DEC_41 40
#define DEC_42 41
#define DEC_43 42
#define DEC_44 43
#define DEC_45 44
#define DEC_46 45
#define DEC_47 46
#define DEC_48 47
#define DEC_49 48
#define DEC_50 49
#define DEC_51 50
#define DEC_52 51
#define DEC_53 52
#define DEC_54 53
#define DEC_55 54
#define DEC_56 55
#define DEC_57 56
#define DEC_58 57
#define DEC_59 58
#define DEC_60 59
#define DEC_61 60
#define DEC_62 61
#define DEC_63 62

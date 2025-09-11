# https://weinholt.se/articles/design-low-tagging-z3py/

from z3 import *

tag_int = BitVec('tag-int', 32)
tag_immfloat1 = BitVec('tag-immfloat1', 32)
tag_immfloat2 = BitVec('tag-immfloat2', 32)
tag_boxnumber = BitVec('tag-boxnumber', 32)
tag_fun = BitVec('tag-fun', 32)
tag_atom = BitVec('tag-atom', 32)
tag_obj = BitVec('tag-obj', 32)

mask = BitVecVal(0b111 << 29, 32)

tags = (tag_int, tag_immfloat1, tag_immfloat2, tag_boxnumber, tag_fun, tag_atom, tag_obj)

number = (tag_int, tag_immfloat1, tag_immfloat2, tag_boxnumber)
nonnumber = tuple(set(tags) - set(number))

float = (tag_immfloat1, tag_immfloat2)
nonfloat = tuple(set(tags) - set(float))

heapobj = (tag_boxnumber, tag_obj)
nonheapobj = tuple(set(tags) - set(heapobj))

s = Solver()
s.add(Distinct(tags))
s.add([(tag & mask) == tag for tag in tags])

float_encode = BitVec('float-offset', 32)
s.add(tag_immfloat1 + float_encode == (0b011 << 29))
s.add(tag_immfloat2 + float_encode == (0b100 << 29))

a = BitVec('a', 32)
w = BitVec('w', 32)
intmask = BitVecVal(0b1111 << 28, 32)
s.add(ForAll([a, w], Implies(And((a & intmask) == tag_int, (w & intmask) == tag_int), ((a + w) & mask) == tag_int)))

num_check_shift = BitVec('num-check-shift', 32)
num_check_const = BitVec('num-check-const', 32)
for a in number:
    for w in number:
        s.add((a >> num_check_shift) + (w >> num_check_shift) == num_check_const)
    for w in nonnumber:
        s.add((a >> num_check_shift) + (w >> num_check_shift) != num_check_const)
for a in nonnumber:
    for w in tags:
        s.add((a >> num_check_shift) + (w >> num_check_shift) != num_check_const)

immfloat_check_shift = BitVec('immfloat-check-shift', 32)
immfloat_check_const = BitVec('immfloat-check-const', 32)
for a in float:
    for w in float:
        s.add((a >> immfloat_check_shift) + (w >> immfloat_check_shift) == immfloat_check_const)
    for w in nonfloat:
        s.add((a >> immfloat_check_shift) + (w >> immfloat_check_shift) != immfloat_check_const)
for a in nonfloat:
    for w in tags:
        s.add((a >> immfloat_check_shift) + (w >> immfloat_check_shift) != immfloat_check_const)

heapobj_check_mask = BitVec('heapobj-check-mask', 32)
heapobj_check_const = BitVec('heapobj-check-const', 32)
for w in heapobj:
    s.add((w & heapobj_check_mask) == heapobj_check_const)
for w in nonheapobj:
    s.add((w & heapobj_check_mask) != heapobj_check_const)

if __name__ == '__main__':
    if s.check().r == 1:
        m = s.model()
        h = lambda var: hex(m[var].as_long())
        d = lambda var: str(m[var].as_long())
        print(f"""enum {{ BE_INT_MAX = (1<<29)-1, BE_TAG_MASK = {hex(0b111<<29)}, BE_FLOAT_OFFSET = {h(float_encode)} }};
enum {{
\tBE_TAG_ATOM = {h(tag_atom)}, BE_TAG_INT = {h(tag_int)}, BE_TAG_IMMFLOAT1 = {h(tag_immfloat1)}, BE_TAG_IMMFLOAT2 = {h(tag_immfloat2)},
\tBE_TAG_BOXNUM = {h(tag_boxnumber)}, BE_TAG_FUN = {h(tag_fun)}, BE_TAG_OBJ = {h(tag_obj)}
}};
enum {{
\tBE_NUMBER_CHECK_SHIFT = {d(num_check_shift)}, BE_NUMBER_CHECK_CONST = {h(num_check_const)},
\tBE_IMMFLOAT_CHECK_SHIFT = {d(immfloat_check_shift)}, BE_IMMFLOAT_CHECK_CONST = {h(immfloat_check_const)},
\tBE_HEAPOBJ_CHECK_MASK = {h(heapobj_check_mask)}, BE_HEAPOBJ_CHECK_CONST = {h(heapobj_check_const)}
}};""")
    else:
        print("unsat")

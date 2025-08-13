# https://weinholt.se/articles/design-low-tagging-z3py/

from z3 import *

tag_int = BitVec('tag-int', 3)
tag_immfloat1 = BitVec('tag-immfloat1', 3)
tag_immfloat2 = BitVec('tag-immfloat2', 3)
tag_boxnumber = BitVec('tag-boxnumber', 3)
tag_fun = BitVec('tag-fun', 3)
tag_atom = BitVec('tag-atom', 3)
tag_obj = BitVec('tag-obj', 3)

tags = (tag_int, tag_immfloat1, tag_immfloat2, tag_boxnumber, tag_fun, tag_atom, tag_obj)

number = (tag_int, tag_immfloat1, tag_immfloat2, tag_boxnumber)
nonnumber = tuple(set(tags) - set(number))

float = (tag_immfloat1, tag_immfloat2)
nonfloat = tuple(set(tags) - set(float))

s = Solver()
s.add(Distinct(tags))

float_encode = BitVec('float-offset', 3)
s.add(float_encode != 0b111)
s.add(tag_immfloat1 - float_encode == 0b011)
s.add(tag_immfloat2 - float_encode == 0b100)

C0 = BitVec('num-check-a', 3)
C1 = BitVec('num-check-b', 3)
C2 = BitVec('num-check-c', 3)
for a in number:
    for w in number:
        s.add(((a & C0) & (w & C1)) == C2)
    for w in nonnumber:
        s.add(((a & C0) & (w & C1)) != C2)
for a in nonnumber:
    for w in tags:
        s.add(((a & C0) & (w & C1)) != C2)

CF0 = BitVec('float-check-a', 3)
CF1 = BitVec('float-check-b', 3)
CF2 = BitVec('float-check-c', 3)
for a in float:
    for w in float:
        s.add(((a & CF0) & (w & CF1)) == CF2)
    for w in nonfloat:
        s.add(((a & CF0) & (w & CF1)) != CF2)
for a in nonfloat:
    for w in tags:
        s.add(((a & CF0) & (w & CF1)) != CF2)

if __name__ == '__main__':
    if s.check().r == 1:
        m = s.model()
        h = lambda var: hex(m[var].as_long() << 29)
        print(f"""enum {{ BE_INT_MAX = 1<<29, BE_TAG_MASK = {hex(0b111<<29)}, BE_FLOAT_OFFSET = {h(float_encode)} }};
enum {{
\tBE_TAG_ATOM = {h(tag_atom)}, BE_TAG_INT = {h(tag_int)}, BE_TAG_IMMFLOAT1 = {h(tag_immfloat1)}, BE_TAG_IMMFLOAT2 = {h(tag_immfloat2)},
\tBE_TAG_BOXNUM = {h(tag_boxnumber)}, BE_TAG_FUN = {h(tag_fun)}, BE_TAG_OBJ = {h(tag_obj)}
}};
enum {{
\tBE_NUMBER_CHECK_a = {h(C0)}, BE_NUMBER_CHECK_b = {h(C1)}, BE_NUMBER_CHECK_c = {h(C2)},
\tBE_IMMFLOAT_CHECK_a = {h(CF0)}, BE_IMMFLOAT_CHECK_b = {h(CF1)}, BE_IMMFLOAT_CHECK_c = {h(CF2)}
}};""")
    else:
        print("unsat")

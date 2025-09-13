local ffi = require "ffi"
local lu = require "luaunit"

ffi.cdef[[
void *BeCreateHeap();
void BeDestroyHeap(void *);
int BeEval(void *, ssize_t, const uint8_t *, uint32_t *);
]]
local be = ffi.load "../beryl"

TestSanityChecks = {}

local checks = {
	["x := (x = 1) + (y = x + 1) + x + y"] = 6,
	["(fun f(x,y) x + y; end)(2,3)"] = 5,
	["x := (x = 2) + -x"] = 0,
	["(fun f(x,y) fun g(a,b) a+b+3; end; g(x,y); end)(2,3)"] = 8,
	["(fun f(x,y) x+y; end)(x=1, x)"] = 2,
	["-1 + -2 + -3 + -4 + -5"] = -15,
	["(fun f(x,y): x+y+2)(2,3)"] = 7,
	["-(2*-3 - 4*5)"] = 26,
	["(x=-2)*(y=3) + (z=-4)*(w=5)"] = -26,
	["(x=5)%(x-3)"] = 2,
	["(fun f(x): (x+x)%2)(3)"] = 3,
	["(fun f(g,x): g(x,2))(fun g(x,y):x+y,3)"] = 5,
	["--(x=2)"] = 2,
	["---(x=2)"] = -2,
	["(fun f(g): g(2) + g(3))(fun h(x): x * 2)"] = 10,
	["(fun f(x) fun g(y): x+y; end)(2)(3)"] = 5,
	["(fun f(x): fun g(y): fun h(z): fun i(w): x*y+z*w)(2)(3)(4)(5)"] = 26,
	["(fun f(x) y = x + 1; fun g(z): z + y; y := y + 5; g; end)(3)(4)"] = 8,
	["(fun f(x) y = x + 1; fun g(z): z + y; y := y + 5; fun h(z): g(z) + y; end)(3)(4)"] = 17,
	["if 1 then: 2 else: 3"] = 2,
	["if 0 then: 2 else: 3"] = 3,
	["if (x = 2) - ((y = 1) + 1) then: x * 7 + y else: x * 3 + y"] = 7,
	["(fun f(x) y = 1; while x do y := y * 2; x := x - 1; end; y; end)(10)"] = 1024,
	[ [[
	(fun f(x,g,h)
	  y = 1
	  z = 2048
	  while g(x) - h(x) do
	    y := y * 2
	    z := z % 2
	    x := x - 1
	  end
	  y + z
	end)(10, fun g(x): x * 2, fun h(x): x % 2)
	]] ] = 1026,
	["fun f() {a,{b,c}} = {1,{2,3}}; a + b + c; end()"] = 6,
	["fun f() {a,{2,3,{4,b}},c} = {1,{2,3,{4,5}},6}; a + b + c; end()"] = 12,
	["fun f(x) {a,b} = x; {c,d} = x; a+b+c+d; end({1,2})"] = 6,
	["(fun f({1,x,y},{z,5,w},a): x + y + z + w + a)({1,2,3},{4,5,6},7)"] = 22,
	[ [[
	(fun f({a,{2,b,{c,d,6},7},8},e,f_,{11,12,{g,h}},i,{j})
	  a+b+c+d+e+f_+g+h+i+j
	end)({1,{2,3,{4,5,6},7},8},9,10,{11,12,{13,14}},15,{16})
	]] ] = 90,
	["fun f({x,1}) x+1; case({y,2}) y+2; case({z,_}) z; end({5,1})"] = 6,
	["fun f({x,1}) x+1; case({y,2}) y+2; case({z,_}) z; end({5,2})"] = 7,
	["fun f({x,1}) x+1; case({y,2}) y+2; case({z,_}) z; end({5,3})"] = 5,
	["(fun f({1,x},{y,4},{5,z,7}): x+y+z case({1,a},{b,4},{5,c,10}): a*b*c case(_,__,___): -1)({1,2},{3,4},{5,6,10})"] = 36,
	["(fun f(1): 1 case(2): 1 case(n): f(n-1) + f(n-2))(8)"] = 21,
	[ [[
	(fun outer()
	  fun Z(le)
	    fun a(f): le(fun n(x): f(f)(x))
	    a(a)
	  end
	  fun F(f)
	    fun y(0): 1 case(n): n * f(n - 1)
	  end
	  fat = Z(F)
	  s = 0
	  j = 0
	  while 5 - j do
	    i = 1
	    while 12 - i do
	      s := s + fat(i)
	      i := i + 1
	    end
	    j := j + 1
	  end
	  s
	end)()
	]] ] = 219773565,
}

local heap = be.BeCreateHeap()
local v = ffi.new("uint32_t[1]")
for s,x in pairs(checks) do
	TestSanityChecks["test: " .. s] = function ()
		lu.assertEquals(be.BeEval(heap,#s,s,v),0)
		lu.assertEquals(v[0],bit.band(x,0x1fffffff))
	end
end

local exitCode = lu.LuaUnit.run()

be.BeDestroyHeap(heap)

os.exit(exitCode)
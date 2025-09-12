local ffi = require "ffi"
local lu = require "luaunit"

ffi.cdef[[
bool QueryPerformanceCounter(uint64_t *);
bool QueryPerformanceFrequency(uint64_t *);

void *BeCreateHeap();
void BeDestroyHeap(void *);
int BeEval(void *, ssize_t, const uint8_t *, uint32_t *);
]]
local be = ffi.load "../beryl"

local ITERATIONS = 5
local FIBN = 31

local freq = ffi.new "uint64_t[1]"
ffi.C.QueryPerformanceFrequency(freq)

local timer = ffi.new "uint64_t[1]"
local function time(f)
	ffi.C.QueryPerformanceCounter(timer)
	local start = timer[0]
	local res = f()
	ffi.C.QueryPerformanceCounter(timer)
	return res, tonumber(timer[0] - start) / tonumber(freq[0])
end

local besrc = string.format([[
(fun outer()
	fun fib(1): 1 case(2): 1 case(n): fib(n - 1) + fib(n - 2)
	n = 0
	res = 0
	while %d - n do
		res := fib(%d)
		n := n + 1
	end
	res
end)()
]], ITERATIONS, FIBN)

local heap = be.BeCreateHeap()
local v = ffi.new("uint32_t[1]")

local beres, bet = time(function ()
	be.BeEval(heap, #besrc, besrc, v)
	return v[0]
end)

be.BeDestroyHeap(heap)

ffi.cdef[[
void *luaL_newstate();
int luaL_loadstring(void *, const char *);
int lua_pcall(void *, int, int, int);
double lua_tonumber(void *, int);
void lua_close(void *);
]]
local lj = ffi.load "lua51"

local lsrc = string.format([[
return (function ()
	local function fib(n)
		if n == 1 then return 1
		elseif n == 2 then return 1
		else return fib(n - 1) + fib(n - 2) end
	end
	local res = 0
	for i = 0,%d do
		res = fib(%d)
	end
	return res
end)()
]], ITERATIONS - 1, FIBN)

local L = lj.luaL_newstate()
local ljres, ljt = time(function ()
	lj.luaL_loadstring(L, lsrc)
	lj.lua_pcall(L, 0, 1, 0)
	return lj.lua_tonumber(L, -1)
end)
lj.lua_close(L)

ffi.cdef[[
void *luaL_newstate();
int luaL_loadstring(void *, const char *);
int lua_pcallk(void *, int, int, int, intptr_t, void *);
double lua_tonumberx(void *, int, void *);
void lua_close(void *);
]]
local l54 = ffi.load "lua54"

L = l54.luaL_newstate()
local l54res, l54t = time(function ()
	l54.luaL_loadstring(L, lsrc)
	l54.lua_pcallk(L, 0, 1, 0, 0, nil)
	return l54.lua_tonumberx(L, -1, nil)
end)
l54.lua_close(L)

if 0 then
ffi.cdef[[
void Py_SetPath(const uint16_t *);
uint16_t *Py_DecodeLocale(const char *, size_t *);
void Py_InitializeEx(int);
void *PyDict_New();
void *PyDict_GetItemString(void *, const char *);
void *PyRun_String(const char *, int, void *, void *);
long PyLong_AsLong(void *);
void Py_Finalize(void);
]]
local py = ffi.load "python39"
local Py_single_input = 256

local pysrc = string.format([[
@lambda f: f()
def result():
	def fib(n):
		if n == 1 or n == 2:
			return 1
		return fib(n - 1) + fib(n - 2)
	i = 0
	res = 0
	while i < %d:
		res = fib(%d)
		i = i + 1
	return res
]], ITERATIONS, FIBN)

local h = io.popen("python -c \"import sys;print(';'.join(sys.path))\"")
local pypath = h:read("*a")
h:close()
py.Py_SetPath(py.Py_DecodeLocale(pypath, nil))
py.Py_InitializeEx(0)
local pyglobals = py.PyDict_New()
local pylocals = py.PyDict_New()
local pyres, pyt = time(function ()
	py.PyRun_String(pysrc, Py_single_input, pyglobals, pylocals)
	return py.PyLong_AsLong(py.PyDict_GetItemString(pylocals, "result"))
end)
py.Py_Finalize()
end

print("lang", "result", "time")
print("beryl", beres, bet)
print("luajit", ljres, ljt)
print("lua54", l54res, l54t)
print("python", pyres, pyt)

os.exit(0)
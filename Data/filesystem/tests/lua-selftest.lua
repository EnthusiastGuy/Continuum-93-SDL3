-- Lua self-test for the Continuum 93 Lua compiler (docs/LUA.md).
-- Run it from Halcyon or Q OS: every check prints a line, failures in red, and the summary
-- goes to tests/lua-selftest.txt as well.

local passed, failed, log = 0, 0, {}

local function check(name, got, want)
  if got == want then
    passed = passed + 1
  else
    failed = failed + 1
    local line = "FAIL " .. name .. ": got " .. tostring(got) .. ", want " .. tostring(want)
    log[#log + 1] = line
    print(line)
  end
end

-- arithmetic: integers only, floor division and modulo
check("add", 2 + 3 * 4, 14)
check("idiv", 7 // 2, 3)
check("div floors", -7 // 2, -4)
check("slash is floor division", 7 / 2, 3)
check("mod", -7 % 3, 2)
check("mod2", 7 % -3, -2)
check("pow", 2 ^ 10, 1024)
check("unary minus", -(3 - 5), 2)
check("bits", (12 & 10) | (1 << 4), 24)
check("xor", 5 ~ 3, 6)
check("bnot", ~0, -1)
check("shr", 256 >> 4, 16)
check("big", 1073741823, 0x3FFFFFFF)
check("neg big", -1073741824, -0x40000000)
check("string coercion", "10" + 5, 15)
check("compare", 3 < 4 and 4 <= 4 and 5 > 4 and 5 >= 5, true)
check("string compare", "abc" < "abd" and "b" > "a", true)
check("equality", "x" .. "y" == "xy", true)

-- and / or keep values
check("and", nil and 1, nil)
check("or", false or "d", "d")
check("and2", 1 and 2, 2)
check("or2", 0 or 5, 0)
local t0 = nil
check("guarded index", t0 and t0.x, nil)
local a0 = nil
check("guarded arith", a0 ~= nil and a0 + 1 > 5, false)

-- strings
local s = "Hello, Continuum"
check("len", #s, 16)
check("upper", s:upper(), "HELLO, CONTINUUM")
check("sub", s:sub(1, 5), "Hello")
check("sub neg", s:sub(-3), "uum")
check("byte", s:byte(1), 72)
check("char", string.char(72, 105), "Hi")
check("rep", ("ab"):rep(3), "ababab")
check("find", s:find("Cont"), 8)
check("format", string.format("%05d|%-4s|%x|%s", 42, "ab", 255, true), "00042|ab  |ff|true")
check("format neg", string.format("%04d", -7), "-007")
check("concat number", "n=" .. 12, "n=12")
check("tostring nil", tostring(nil), "nil")
check("tonumber", tonumber("123") + tonumber("0x10"), 139)
check("tonumber base", tonumber("ff", 16), 255)
check("tonumber bad", tonumber("12a"), nil)
check("long string", [[a
b]], "a\nb")
check("escapes", "\65\x42\u{43}\t", "ABC\t")

-- tables
local list = {10, 20, 30}
list[#list + 1] = 40
check("array len", #list, 4)
table.insert(list, 1, 5)
check("insert front", list[1] + list[5], 45)
check("remove", table.remove(list), 40)
check("remove len", #list, 4)
check("concat", table.concat(list, "-"), "5-10-20-30")
local rec = {x = 1, y = 2, ["z z"] = 3}
rec.x = rec.x + 10
check("record", rec.x + rec.y + rec["z z"], 16)
rec.y = nil
local keys = 0
for k, v in pairs(rec) do keys = keys + 1 end
check("pairs skips nil", keys, 2)
local sum = 0
for i, v in ipairs({1, 2, 3, nil, 5}) do sum = sum + v end
check("ipairs stops at nil", sum, 6)
local nums = {5, 3, 9, 1, 7}
table.sort(nums)
check("sort", table.concat(nums, ","), "1,3,5,7,9")
table.sort(nums, function(a, b) return a > b end)
check("sort cmp", table.concat(nums, ","), "9,7,5,3,1")
local words = {"pear", "apple", "fig"}
table.sort(words)
check("sort strings", table.concat(words, " "), "apple fig pear")
local sparse = {}
sparse[1000] = "far"
sparse[-5] = "neg"
check("sparse", sparse[1000] .. sparse[-5], "farneg")
local nested = {a = {b = {c = "deep"}}}
check("nested", nested.a.b.c, "deep")
check("unpack", select("#", table.unpack({1, 2, 3})), 3)

-- functions: multiple results, varargs, closures
local function two() return 1, 2 end
local p, q, r = two()
check("multi", p + q, 3)
check("multi pad", r, nil)
local packed = {two(), two()}
check("multi in table", #packed, 3)
local function count(...) return select("#", ...) end
check("varargs", count(1, nil, 3), 3)
check("varargs pass", count(two()), 2)
local function sumall(...)
  local total = 0
  for _, v in ipairs({...}) do total = total + v end
  return total
end
check("vararg sum", sumall(1, 2, 3, 4), 10)
local function second(...) local _, b = ... return b end
check("vararg locals", second(7, 8, 9), 8)
check("select n", select(2, "a", "b", "c"), "b")

local function counter()
  local n = 0
  return function() n = n + 1 return n end
end
local c1, c2 = counter(), counter()
c1(); c1()
check("closure", c1(), 3)
check("closure separate", c2(), 1)
local fns = {}
for i = 1, 3 do fns[i] = function() return i end end
check("fresh loop var", fns[1]() + fns[3](), 4)
local acc = {}
local j = 0
while j < 3 do
  j = j + 1
  local k = j * 10
  acc[j] = function() return k end
end
check("fresh while local", acc[1]() + acc[2]() + acc[3](), 60)
local function outer()
  local x = 1
  local function mid()
    local function inner() x = x + 1 return x end
    return inner
  end
  return mid()
end
local inc = outer()
inc()
check("deep upvalue", inc(), 3)

local function fact(n) if n <= 1 then return 1 end return n * fact(n - 1) end
check("recursion", fact(10), 3628800)

-- loops
local n = 0
for i = 10, 1, -2 do n = n + i end
check("for down", n, 30)
n = 0
repeat
  local m = n + 1
  n = m
until m >= 5
check("repeat sees body locals", n, 5)
n = 0
for i = 1, 100 do
  if i % 2 == 0 then
  elseif i > 9 then
    break
  else
    n = n + i
  end
end
check("if/elseif/break", n, 25)
local function iter(limit)
  local i = 0
  return function() i = i + 1 if i <= limit then return i, i * i end end
end
n = 0
for a, b in iter(4) do n = n + b end
check("custom iterator", n, 30)

-- metatables: classes, __index function, __newindex, __call, __tostring
local Vec = {}
Vec.__index = Vec
function Vec.new(x, y) return setmetatable({x = x, y = y}, Vec) end
function Vec:len2() return self.x * self.x + self.y * self.y end
Vec.__tostring = function(v) return "(" .. v.x .. "," .. v.y .. ")" end
local v = Vec.new(3, 4)
check("method", v:len2(), 25)
check("__tostring", tostring(v), "(3,4)")
local Animal = {}
Animal.__index = Animal
function Animal.new(name) return setmetatable({name = name}, Animal) end
function Animal:speak() return self.name .. " makes a sound" end
local Dog = setmetatable({}, {__index = Animal})
Dog.__index = Dog
function Dog.new(name) return setmetatable(Animal.new(name), Dog) end
function Dog:speak() return self.name .. " barks" end
check("override", Dog.new("Rex"):speak(), "Rex barks")
check("inherit", Animal.speak(Dog.new("Rex")), "Rex makes a sound")
local defaults = setmetatable({}, {__index = function(t, k) return k .. "!" end})
check("__index fn", defaults.hey, "hey!")
local log2 = {}
local guarded = setmetatable({}, {__newindex = function(t, k, v) rawset(t, k, v * 2) end})
guarded.a = 5
check("__newindex", guarded.a, 10)
local callable = setmetatable({}, {__call = function(self, a, b) return a + b end})
check("__call", callable(2, 3), 5)
check("getmetatable", getmetatable(v) == Vec, true)

-- globals and types
gcount = 1
gcount = gcount + 1
check("global", gcount, 2)
check("type", type(1) .. type("") .. type({}) .. type(print) .. type(nil) .. type(true),
  "numberstringtablefunctionnilboolean")
check("math", math.max(3, 9, 2) + math.min(4, -1) + math.abs(-5), 13)
check("sin", math.sin(90), 1024)
check("cos", math.cos(180), -1024)
check("sqrt", math.sqrt(1000000), 1000)
local r1 = math.random(5, 6)
check("random range", r1 >= 5 and r1 <= 6, true)

-- the collector: build lots of garbage while a structure must survive
local keep = {}
for i = 1, 200 do keep[i] = {id = i, name = "item" .. i} end
for round = 1, 60 do
  local junk = {}
  for i = 1, 200 do junk[i] = {i, "junk" .. i .. "/" .. round} end
end
local ok = true
for i = 1, 200 do if keep[i].id ~= i or keep[i].name ~= "item" .. i then ok = false end end
check("survives collection", ok, true)
local big = {}
for i = 1, 5000 do big[i] = i end
check("big array", #big + big[5000], 10000)
local str = ""
for i = 1, 100 do str = str .. "x" end
check("string build", #str, 100)

local summary = "lua selftest: " .. passed .. " passed, " .. failed .. " failed"
print(summary)
log[#log + 1] = summary
writefile("tests/lua-selftest.txt", table.concat(log, "\n") .. "\n")

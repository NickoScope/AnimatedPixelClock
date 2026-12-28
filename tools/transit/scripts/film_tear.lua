-- @name film_tear
-- @ru Плёнка рвётся
-- @en Film tears
PERIOD = 3
MOOD = "film"
CLIMAX = .2
-- the strip: pictures of 64 lines with 6 between them, holes at both sides, a lamp that flickers, scratches, dust
local STRIP = [[
  q = y + p
  n = floor(q / 70)
  v = q - n * 70
  h = x + jx
  c = pick(n >= last, h, v - fast * (y % 2))
  lamp = 1 + o * (.16 * rnd(f) - .10)
  c = (v < 64 ? c : rgb(.03, .024, .02)) * lamp
  g = mono(c)
  c = mix(c, rgb(g * 1.12 + .03, g * .96 + .016, g * .72), o * .35)
  scratch = o > .3 && (x == floor(rnd(floor(f / 3), 5) * 128) || (x == floor(rnd(f, 6) * 128) && rnd(f, 9) > .6))
  c = mix(c, rgb(.92, .9, .8), scratch * .45)
  c = o > .3 && rnd(floor(x / 2) + floor(y / 2) * 64, f) > .9985 ? rgb(.08, .06, .05) : c
  side = floor(9 * o)
  z = x < 64 ? side - 1 - x : x - 128 + side
  w = q % 14
  hole = z > 1 && z < 7 && w > 3 && w < 11
  out = z < 0 ? c : hole ? rgb(1, .96, .86) * lamp : rgb(.06, .05, .04)
]]
local function smooth(x) x = math.max(0, math.min(1, x)) return x * x * (3 - 2 * x) end
local function old(t) return smooth(math.min(t / .1, (1 - t) / .12)) end
local function strip(t, p, jx, last, fast) tr.field(STRIP, {p = p, jx = jx, last = last, o = old(t), fast = fast, f = t * 48 // 1}) end

local TORN = [[
  lean = (x - 64) * .012 * open * 22
  h = x - 8 * open
  a = y + open * open * 74 + lean                                       // where in the upper piece, and in the lower
  b = y - pow(open, 1.6) * 84 + lean * .8
  ra = 30 + (x - 64) * .16 + (noise(x * 2, 17) - .5) * 20 + (rnd(floor(x / 3)) - .5) * 4
  rb = 30 + (h - 64) * .16 + (noise(h * 2, 17) - .5) * 20 + (rnd(floor(h / 3)) - .5) * 4
  one = a < ra; two = b > rb && b < 64 && h >= 0
  sx = two ? h : x; sy = two ? b : a; e = two ? b - rb : ra - a
  z = min(sx, 127 - sx); w = sy % 14
  c = old(sx, sy) * rgb(1.02, .92, .75) + .015
  c = z < 9 ? (z > 1 && z < 7 && w > 3 && w < 11 ? rgb(1, .96, .86) : rgb(.06, .05, .04)) : c
  out = one || two ? (e < 1.6 ? rgb(.98, .94, .88) : c) : rgb(1, .96, .86) * (1 + .07 * sin(t * 190))
]]
function draw()
  local t = px.t()
  if t < .2 then
    strip(t, (tr.rnd(t * 48 // 1) - .4) * 10 * math.min(1, t * 8), 0, 9, 0)
  elseif t < .60 then
    tr.field(TORN, {open = (t - .2) / .36})
  else                                                                  -- threaded again: it jumps in and settles
    local u = (t - .6) / .4
    strip(t, 210 - 210 * math.max(0, 1 - u * 1.5) ^ 2 + 9 * math.sin(u * 34) * math.max(0, 1 - u * 1.7), 0, -9, u < .4 and 7 * (1 - u) or 0)
  end
end

-- @name film_run
-- @ru Плёнка убегает
-- @en Film runs away
PERIOD = 2.6
MOOD = "film"
-- the strip: pictures of 64 lines with 6 between them, holes at both sides, a lamp that flickers, scratches, dust
local STRIP = [[
  q = y + p
  n = floor(q / 70)
  v = q - n * 70
  h = x + jx
  c = mix(pick(n >= last, h, v), pick(n >= last, h, v - fast), .35)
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

local function at(u) u = math.max(0, math.min(1, u)) return 490 * u * u * u * (u * (u * 6 - 15) + 10) end
function draw()
  local t = px.t()
  strip(t, at(t), 1.5 * math.sin(t * 60) * old(t), 7, (at(t + .012) - at(t)) * .5)
end

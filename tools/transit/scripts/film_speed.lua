-- @name film_speed
-- @ru Проектор сбился со скорости
-- @en The projector loses its pace
PERIOD = 3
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

-- it slips, sticks half way, goes back, and races: when, and how far the strip has gone
local K = {{0, 0}, {.09, 16}, {.15, 2}, {.23, 40}, {.33, 34}, {.38, 72}, {.47, 104}, {.55, 98}, {.60, 128}, {.72, 268}, {.80, 330}, {.87, 368}, {.93, 343}, {1, 350}}
function draw()
  local t, i = px.t(), 1
  while i < 13 and t > K[i + 1][1] do i = i + 1 end
  local a, b = K[i], K[i + 1]
  local p = a[2] + (b[2] - a[2]) * smooth((t - a[1]) / (b[1] - a[1]))
  local f = t * 40 // 1
  strip(t, p + (tr.rnd(f) - .5) * 5 * old(t), (tr.rnd(f + 500) - .5) * 6 * old(t), 5, math.abs((b[2] - a[2]) / (b[1] - a[1])) / 120)
end

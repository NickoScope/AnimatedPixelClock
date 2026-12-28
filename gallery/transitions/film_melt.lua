-- @name film_melt
-- @ru Плёнка плавится от лампы
-- @en Film melts in the lamp
PERIOD = 3.2
MOOD = "film"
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

local HOLE = [[
  d = hypot(x - 58, (y - 34) * 1.25) + (noise(x + 20, y + 9) - .5) * 44 + (noise(x * 2, y * 2) - .5) * 12 - g       // below 0: burnt through
  lamp = 1 + .05 * sin(t * 160)
  white = mix(rgb(1, .67, .24), rgb(1, .96, .86) * lamp, clamp(-d / 7, 0, 1))
  rim = mix(rgb(1, .47, .04), rgb(.24, .06, .01), d / 5)
  brown = noise(x * 3, y * 3) > .62 ? rgb(.42, .21, .06) : rgb(.17, .05, .02)
  c = mix(old(clamp(x, 9, 118), y) * rgb(1, .92, .75), brown, clamp(1 - (d - 5) / 21, 0, 1) * .95)
  z = min(x, 127 - x); w = y % 14
  c = z < 9 ? (z > 1 && z < 7 && w > 3 && w < 11 ? rgb(1, .96, .86) : rgb(.06, .05, .04)) : c
  out = d < 0 ? white : d < 5 ? rim : c
]]
function draw()
  local t = px.t()
  if t < .16 then
    strip(t, (tr.rnd(t * 48 // 1) - .3) * 9 * (1 - t / .2) * old(t), 0, 9, 0)
  elseif t < .70 then
    tr.field(HOLE, {g = ((t - .12) / .50) ^ 1.5 * 108 - 9})
  else                                                                  -- the next reel, out of the white
    strip(t, (1 - smooth((t - .7) / .16)) * 26, 0, -9, 0)
    px.fade(math.max(0, 1 - (t - .7) / .14), 255, 246, 220)
  end
end

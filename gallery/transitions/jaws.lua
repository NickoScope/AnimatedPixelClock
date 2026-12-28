-- @name jaws
-- @ru Зубастая пасть
-- @en Toothy jaws
PERIOD = 2.8
MOOD = "jaws"
CLIMAX = .40
local F = [[
  h = x + sx; w = y + sy
  c = pick(t >= .40, x, y) * (1 - (t < .40 ? .6 : .75) * e)
  arch = (h - 64) * (h - 64) * .0052 * (1.1 - e * .8)
  gum = reach - 10 + arch
  up = w < 32
  d = up ? w : 63 - w
  p = fract((h + (up ? 0 : 7) + 280) / 14)
  tip = gum + 14 * (1 - abs(2 * p - 1))
  o = fract(p + .5)                                                     // the teeth of the other jaw reach over
  d2 = 63 - d
  tip2 = gum + 14 * (1 - abs(2 * o - 1))
  tooth = rgb(1, .99, .93) * (1 - .28 * p)
  in = gum - d
  flesh = mix(rgb(.88, .24, .29), rgb(.47, .05, .13), clamp(in / 5, 0, 1))
  k = clamp(in / 26, 0, 1); g = .85 + noise(x * 2, y * 2) * .3
  skin = (up ? mix(rgb(.27, .36, .47), rgb(.15, .2, .31), k) : mix(rgb(.8, .84, .87), rgb(.55, .6, .66), k)) * g
  m = d < tip ? (d > gum ? tooth : in < 5 ? flesh : skin) : d2 < tip2 && d2 > gum ? tooth * .9 : c
  eye = hypot(abs(h - 64) - 34, w - reach + 24)
  m = reach > 14 && eye < 4.2 ? (eye < 1.9 ? rgb(.04, .02, .04) : rgb(.98, .92, .47)) : m
  out = m
]]
local function smooth(x) x = math.max(0, math.min(1, x)) return x * x * (3 - 2 * x) end
function draw()
  local t = px.t()
  local e = t < .40 and (t / .40) ^ 2.4 or t < .54 and 1 or 1 - smooth((t - .54) / .4)
  local q = t > .40 and t < .56 and 1 - (t - .40) / .16 or 0            -- the snap shakes it all
  local f = t * 50 // 1
  tr.field(F, {e = e, reach = -16 + e * 50, sx = ((tr.rnd(f) - .5) * 14 * q) // 1, sy = ((tr.rnd(f + 9) - .5) * 10 * q) // 1})
end

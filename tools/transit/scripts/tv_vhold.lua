-- @name tv_vhold
-- @ru Срыв развёртки
-- @en Vertical hold lost
PERIOD = 2.6
MOOD = "tube"
local F = [[
  k = 1 - abs(2 * t - 1)                                                // how bad it is
  str = smooth(0, .2, k)
  v = (y + roll) % 73                                                   // the picture rolls, a black bar between
  tear = rnd(floor(y / 5), f) > 1 - .3 * k ? (rnd(floor(y / 5) + 9, f) - .5) * 60 * k : 0
  pull = str * (k * 26 * sin(y * .11 + t * 31) * sin(t * 17) + tear + max(0, 7 - v) * 3.5 * k)
  h = x + pull
  s3 = 3 * k * str
  n = t >= .5
  c = rgb(pick(n, h - s3, v).r, pick(n, h, v).g, pick(n, h + s3, v).b)
  snow = clamp(k * 1.7 - .75, 0, .92) + (v >= 64) * .1
  g = rnd(floor(x / 2) + y * 64, f) * .92
  out = mix(c, rgb(g, g, g * 1.05), snow) * mix(1, y % 2 ? .78 : 1.06, str)      // and the lines of the tube
]]
function draw()
  local t = px.t()
  local n = t < .5 and 5 * (t * 2) ^ 2.2 or 5 + 5 * (1 - (2 - t * 2) ^ 2.2)
  tr.field(F, {roll = n % 1 * 73, f = t * 60 // 1})
end

-- @name tv_testcard
-- @ru Испытательная таблица
-- @en TV test card
PERIOD = 3
MOOD = "tube"
local F = [[
  k = floor(x * 7 / 128)
  yy = (y + up) % 64
  bars = rgb((k % 4) < 2, k < 4, k % 2 == 0) * .75
  low = k % 2 == 0 ? rgb((6 - k) % 4 < 2, 6 - k < 4, 1) * .75 : rgb(.07, .07, .07)
  foot = x < 23 ? rgb(0, .13, .30) : x < 46 ? rgb(1, 1, 1) : x < 69 ? rgb(.2, 0, .42) : x > 91 && x < 97 ? rgb(.03, .03, .03) : rgb(.09, .09, .09)
  c = yy < 42 ? bars : yy < 48 ? low : foot
  ring = clamp(1.4 - abs(hypot(x - 63.5, yy - 31.5) - 28), 0, 1)
  c = mix(c, rgb(1, 1, 1), ring * .8)
  pull = snow * (rnd(floor(y / 4), f) - .5) * 50
  pic = card ? c : pick(t >= .5, clamp(x + pull, 0, 127), y)
  g = rnd(floor(x / 2) + y * 64, f) * .92
  out = mix(pic, rgb(g, g, g * 1.05), snow) * (card || snow > 0 ? (y % 2 ? .8 : 1.1) : 1)
]]
function draw()
  local t = px.t()
  local card = t > .16 and t < .74
  local far = math.abs(t - (t < .45 and .16 or .74))
  local slip = card and math.max(0, 1 - (t - .16) / .12) or 0
  tr.field(F, {card = card and 1 or 0, snow = math.max(0, math.min(1, 1.05 - far / .09)), up = slip * slip * 90 // 1, f = t * 60 // 1})
end

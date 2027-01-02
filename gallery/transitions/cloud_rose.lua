-- @name cloud_rose
-- @ru Закатное облако
-- @en A sunset cloud
PERIOD = 2.8
MOOD = "airy"
local F = [[
  X = floor(-52 + t * 232)          // the middle of the cloud
  n = noise(x - X + 64, y)
  d = 1.15 - abs(x - X) / 46 + (n - .5) * 1.5
  l = clamp(.62 - y / 64 * .35 + (n - noise(x - X + 67, y + 3)) * 2.6 + (d < .6) * .12, 0, 1)
  light = rgb(1, .69, .63)
  deep = light * rgb(.52, .58, .72)
  out = mix(pick(x < X, x, y), mix(deep, light, l), clamp((d - .2) * 3.5, 0, 1))
]]
function draw() tr.field(F) end

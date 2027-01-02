-- @name campfire
-- @ru Сгорает в костре
-- @en Burnt in a campfire
PERIOD = 2.7
MOOD = "fire"
local F = [[
  climb = floor(t * 210)
  L = 76 - t * 108 + (noise(x, 20 + climb / 9) - .5) * 26 + 3 * sin(x * .3 + t * 20)       // the burning line
  tongue = 18 + 20 * noise(x * 2, climb / 3)
  d = L - y
  hot = clamp(1 - d / 34, 0, 1) * .8
  base = mix(pick(d <= 0, x, y), rgb(.24, .05, 0), hot * (d > 0))
  reach = d > 0 ? 1 - d / tongue : 1 + d / 13
  h = reach < -.3 ? 0 : min(1.2, reach + (noise(x * 2, y * 2 + climb) - .5) * 1.15 * (1.1 - reach * .4))
  c = h < .4 ? mix(rgb(.43, .03, 0), rgb(1, .29, 0), h / .4) : h < .8 ? mix(rgb(1, .29, 0), rgb(1, .77, .16), h / .4 - 1) : mix(rgb(1, .77, .16), rgb(1, .98, .78), h / .4 - 2)
  out = mix(base, c, clamp((h - .1) * 2.8, 0, 1))
]]
function draw()
  local t = px.t()
  tr.field(F)
  for i = 1, 24 do                            -- sparks
    local j = (tr.rnd(i) + t * (1.5 + tr.rnd(i + 30))) % 1
    px.dot(tr.rnd(i + 60) * 128 + 7 * math.sin(j * 9 + i), 76 - t * 108 - j * 46, 255 - 35 * j, 230 - 190 * j, 120 - 120 * j, 1 - j * j)
  end
end

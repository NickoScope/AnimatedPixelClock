-- @name sakura
-- @ru Лепестки сакуры
-- @en Cherry blossom petals
PERIOD = 3.4
MOOD = "airy"
local F = [[
  light = rgb(1, .69, .82)
  deep = light * rgb(.66, .74, .9)
  g = t < .56 ? 73 - pow(t / .56, 1.35) * 82 : -9 + (t - .56) / .44 * 82      // it heaps up, then sinks away
  d = y - (g + (noise(x, 30) - .5) * 20 + 3 * sin(x * .11 + seed * 6))
  l = clamp((d < 3 ? 1 : .72) + (noise(x, y) - noise(x + 3, y + 3)) * 1.6, 0, 1)
  out = d < 0 ? pick(t >= .56, x, y) : mix(deep, light, l)
]]
local R, G, B = 255, 176, 208
function draw()
  local t = px.t()
  tr.field(F)
  local k = math.min(1, t * 6, (1 - t) * 4)
  for i = 1, 90 do
    local v = .9 + tr.rnd(i) * 1.1
    local y = (tr.rnd(i + 200) + t * v * 1.5) % 1 * 70 - 3
    local x = (tr.rnd(i + 400) * 128 + 6 * math.sin(t * 9 + i) + t * 18) % 128
    if i % 3 == 0 then tr.disc(x, y, 1.5, R, G, B, k) else px.dot(x, y, R, G, B, k) end
  end
end

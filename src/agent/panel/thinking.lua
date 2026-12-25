-- While Claude thinks: a crystal ball breathing, for an oracle.
PERIOD, FPS = 4, 15
local sin, pi = math.sin, math.pi
function draw()
  px.clear(0, 0, 0)
  local t = px.t()
  local b = 0.5 + 0.5 * sin(2 * pi * t)
  px.glow(64, 26, 26, 90, 60, 200, 0.35 + 0.35 * b)
  px.circle(64, 26, 13, 36, 26, 84, true)
  px.circle(64, 26, 13, 120, 90, 220, false)
  for i = 0, 5 do
    local a = 2 * pi * (t + i / 6)
    local r = 7 + 2 * sin(2 * pi * (t * 2 + i / 3))
    px.glow(64 + r * math.cos(a), 26 + r * 0.6 * sin(a), 4, 150, 190, 255, 0.8)
  end
  px.glow(59, 20, 3, 255, 255, 255, 0.8)
  px.rect(54, 40, 21, 2, 150, 100, 40, true)
  px.rect(51, 42, 27, 2, 110, 70, 28, true)
  local n = math.floor(t * 8) % 4
  px.text(46, 51, "Думаю" .. string.rep(".", n), 255, 214, 140, "5x7")
end

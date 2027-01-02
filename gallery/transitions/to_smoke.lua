-- @name to_smoke
-- @ru Превращается в дым
-- @en Turns into smoke
PERIOD = 2.6
MOOD = "sand"
local F = [[
  rise = floor(t * 95)
  k = clamp((t * 1.55 - .55 * (1 - y / 64) - .12 * noise(x, 5)) / .95, 0, 1)      // it catches below and goes up
  n = noise(x + 13, y + rise) - .5
  m = noise(x + 70, y + rise * 2) - .5
  c = old(x + n * 90 * k, min(63, y + 34 * k + m * 40 * k))
  g = .23 + mono(c) * .62 + m * .35
  smoke = mix(c, rgb(g * .96, g, g * 1.08), clamp(k * 2.4, 0, 1))
  a = clamp((1 - k) * 2.2 + (n + m) * 2.4 * k, 0, 1) * clamp((1 - k) * 4, 0, 1)
  out = mix(new(x, y), smoke, a)
]]
function draw() tr.field(F) end

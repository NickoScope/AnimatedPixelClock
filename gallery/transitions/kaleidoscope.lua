-- @name kaleidoscope
-- @ru Калейдоскоп
-- @en Kaleidoscope
PERIOD = 3.2
MOOD = "magic"
local F = [[
  a = abs(u); b = abs(v)                                                // mirrors: twice across, then by 60 degrees
  d = min(0, a * .5 - b * .866); a = a - d; b = b + d * 1.732
  d = max(0, b * .866 - a * .5); a = a + d; b = abs(b - d * 1.732)
  k = 1.3 - .5 * e
  h = 63.5 + mix(u, (a * c - b * s1) * k + 20 * s1, e)
  w = 31.5 + mix(v, (a * s1 + b * c) * k, e)
  h = abs(h) % 254; h = h > 127 ? 254 - h : h                           // the edges mirror too
  w = abs(w) % 126; w = w > 63 ? 126 - w : w
  out = mix(old(h, w), new(h, w), smooth(.4, .6, t)) * (1 + .7 * e) + .24 * e * clamp(1 - r / 26, 0, 1)
]]
function draw()
  local t = px.t()
  local e = math.min(1, math.sin(t * math.pi) * 1.25)
  tr.field(F, {e = e * e * (3 - 2 * e), c = math.cos(t * 5), s1 = math.sin(t * 5)})
end

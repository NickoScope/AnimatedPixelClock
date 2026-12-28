-- @name butterfly
-- @ru Улетает бабочкой
-- @en Flies off as a butterfly
PERIOD = 3.2
MOOD = "magic"
local F = [[
  nx = (x - cx) / (hw * flap)
  ny = (y - cy - abs(x - cx) * (1 - flap) * .35) / hh
  ax = abs(nx)
  p = (ax - .53) / .47; q = (ny + .38) / .6                             // the upper wing
  k = (ax - .40) / .36; l = (ny - .50) / .48                            // the lower one
  in = min(p * p + q * q, k * k + l * l) * e
  on = ax < 1 && abs(ny) < 1 && in < 1
  c = pick(!on, on ? (nx * .5 + .5) * 127 : x, on ? (ny * .5 + .5) * 63 : y)
  out = c * (on ? mix(1, .55 + .45 * flap, e) * (in > .74 ? .25 : 1) : 1)
]]
local sin, cos, abs = math.sin, math.cos, math.abs
function draw()
  local t = px.t()
  local e = math.min(1, t / .32); e = e * e * (3 - 2 * e)
  local v = math.max(0, (t - .3) / .7)
  local flap = 1 + (.28 + .72 * abs(cos(t * 26)) - 1) * e
  local x, y = 64 + 46 * sin(v * 4.4) * v + 30 * v * v, 32 + 9 * sin(v * 9) - 74 * v * v
  tr.field(F, {cx = x, cy = y, hw = 66 - 39 * e, hh = 34 - 13 * e, flap = flap, e = e})
  if e > .4 then
    px.aline(x, y - 9 * e, x, y + 10 * e, 30, 22, 26)
    px.aline(x + 1, y - 9 * e, x + 1, y + 10 * e, 30, 22, 26)
    px.aline(x, y - 9, x - 5, y - 16, 240, 220, 170)
    px.aline(x + 1, y - 9, x + 6, y - 16, 240, 220, 170)
    px.mode("add")
    for i = 0, 15 do                                                   -- pollen of light
      local j = (i / 16 + t * 2) % 1
      if i % 2 == 0 then px.dot(x + (tr.rnd(i) - .5) * 40, y + 8 + j * 30, 255, 144, 224, (1 - j) * e)
      else px.dot(x + (tr.rnd(i) - .5) * 40, y + 8 + j * 30, 255, 224, 128, (1 - j) * e) end
    end
    px.mode("set")
  end
end

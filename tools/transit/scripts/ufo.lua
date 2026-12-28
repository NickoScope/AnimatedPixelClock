-- @name ufo
-- @ru Похищает летающая тарелка
-- @en Taken by a flying saucer
PERIOD = 3.8
MOOD = "theremin"
local sin, min, max = math.sin, math.min, math.max
local function smooth(x) x = max(0, min(1, x)) return x * x * (3 - 2 * x) end
local BEAM = [[
  w = 9 + (y - cy) * 1.05
  e = clamp((1 - abs(x - cx) / w) * 2.5, 0, 1) * (y > cy + 4)
  base = pick(!whole, x, y)
  out = base + rgb(.43, 1, .67) * e * beam * (.75 + .25 * sin(y * .55 + t * 90)) * .42
]]
local HULL = px.path("M-20 0C-14 -6 14 -6 20 0C14 6 -14 6 -20 0Z")
local LAMP = {{255, 48, 64}, {255, 224, 64}, {64, 255, 128}}
function draw()
  local t = px.t()
  local come, away = smooth(t / .2), max(0, (t - .72) / .28)
  local x = 64 - (1 - come) * 96 + away * away * 130 + 3 * sin(t * 24)
  local y = 11 + 2 * sin(t * 31) - away * away * 44
  local lift = max(0, min(1, (t - .3) / .38))
  local beam = smooth((t - .2) / .08) * (1 - smooth((t - .69) / .05))
  tr.field(BEAM, {cx = x, cy = y, beam = beam, whole = lift <= 0 and 1 or 0})
  if lift > 0 and lift < 1 then                                         -- up it goes, small and smaller
    local e = smooth(lift)
    local s = 1 - e * .93
    tr.card("old", {x = 64 + 3 * sin(t * 50) * e, y = 32 - 17 * e * e, w = 128 * s + 2, h = 64 * s + 2, round = e * .5, lean = 9 * sin(t * 38) * e, light = 1 + .3 * e})
  end
  tr.disc(x, y - 5, 6.5, 90, 220, 240)
  tr.disc(x - 2, y - 7, 2.2, 225, 255, 255)
  px.fill(HULL, {x = x, y = y, r = 150, g = 160, b = 182})
  px.aline(x - 13, y - 3, x + 10, y - 3, 225, 232, 245, .8)
  for i = -3, 3 do
    local c = LAMP[(i + 3 + (t * 40 // 1)) % 3 + 1]
    tr.disc(x + i * 5, y + 1.6, 1.3, c[1], c[2], c[3])
  end
end

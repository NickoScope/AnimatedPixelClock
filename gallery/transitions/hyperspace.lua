-- @name hyperspace
-- @ru Прыжок в гиперпространство
-- @en Jump to hyperspace
PERIOD = 3.2
MOOD = "jump"
CLIMAX = .72
local GO = [[
  z = 1 + k * k * k * 5
  c = (old(63.5 + u / z, 31.5 + v / z) + old(63.5 + u / z / (1 + .16 * k), 31.5 + v / z / (1 + .16 * k)) + old(63.5 + u / z / (1 + .32 * k), 31.5 + v / z / (1 + .32 * k))) / 3
  g = clamp(1 - r / 40, 0, 1) * smooth(.3, .6, t)
  out = c * (1 - smooth(.16, .42, t)) + rgb(.16, .31, .75) * g
]]
local COME = [[
  h = 64 + u / z; w = 32 + v / z
  in = h >= 0 && w >= 0 && h < 128 && w < 64
  out = in ? new(h - .5, w - .5) : rgb(.08, .16, .43)
]]
local cos, sin, min, max = math.cos, math.sin, math.min, math.max
function draw()
  local t = px.t()
  if t >= .72 then
    local e = (t - .72) / .28
    tr.field(COME, {z = .25 + .75 * (1 - (1 - e) ^ 4)})
    px.fade(max(0, 1 - e * 2.6), 255, 255, 255)
    return
  end
  local k = min(1, t / .4)
  tr.field(GO, {k = k})
  px.mode("add")
  for i = 1, 150 do                                                     -- the stars draw out
    local a, v = tr.rnd(i) * 6.283, .5 + tr.rnd(i + 200)
    local j = (tr.rnd(i + 400) + t * t * 5 * v) % 1
    local d = 4 + j * j * 84
    local e = min(80, d + 2 + k * k * 44 * j)
    local c, s, w = cos(a), sin(a), min(1, t * 8) * (.35 + .65 * j)
    local R, G, B = 170, 205, 255
    if i % 5 == 0 then G, R, B = 190, 255, 240 elseif i % 3 == 0 then R, G = 255, 255 end
    px.aline(64 + c * d, 32 + s * d, 64 + c * e, 32 + s * e, R, G, B, w * .45)
    px.aline(64 + c * (d + e) / 2, 32 + s * (d + e) / 2, 64 + c * e, 32 + s * e, R, G, B, w * .5)
  end
  px.mode("set")
  px.fade(max(0, (t - .65) / .07), 255, 255, 255)
end

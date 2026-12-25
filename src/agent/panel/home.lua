-- The AGENT page: a QR code that opens the agent on a phone, and the ball asleep beside it.
-- The words between the at signs are filled in by the firmware (agent.cpp).
PERIOD, FPS = 12, 20
local QR = "@QR@"
local S, C, F, pi, max, sqrt = math.sin, math.cos, math.floor, math.pi, math.max, math.sqrt
local TAU = 2 * pi
local CX, CY, R = 96, 28, 14

-- the ball: the fog and its two maps as on the thinking screen, smaller
local fog = px.layer()
for x = 0, 127, 4 do
  local c, d = C(TAU * x / 128), S(TAU * x / 128)
  for y = 0, 63, 4 do
    local n = px.noise(c * 1.3, d * 1.3, y * .07) + .4 * px.noise(c * 2.4 + 7, d * 2.4, y * .12)
    local v = F(max(0, math.min(255, 130 + 270 * n)))
    px.rect(x, y, 4, 4, v, v, v, true)
  end
end
px.blur(.7) px.blur(.7) px.capture(fog)
local shell, pool = px.uvmap("blank"), px.uvmap("blank")
local K = 1 / (R + .5)
for y = -R - 1, R + 1 do
  for x = -R - 1, R + 1 do
    local d2, i, j = (x * x + y * y) * K * K, CX + x, CY + y
    if d2 < 1 then
      local z, d, lat = sqrt(1 - d2), sqrt(d2), y * K
      local l = F(255 * (.4 + .6 * z) * (1 - .012 * max(0, x + y)))
      shell:set(i, j, F(math.atan(x * K, z) * 40.7 + 30 * lat) % 256, F(128 + 96 * lat) % 256, l)
      pool:set(i, j, F(math.atan(y, x) * 81.5 + 130 * (1 - d) ^ 1.3) % 256, F(20 + 190 * d) % 256, l)
    else
      shell:set(i, j, 0, 0, 0) pool:set(i, j, 0, 0, 0)
    end
  end
end

-- what never moves: the code on its white card, the words
px.clear(0, 0, 0)
for y = 0, 63 do
  local k = y / 63
  px.line(64, y, 127, y, F(7 + 9 * k), F(3 + 3 * k), F(20 + 22 * k))
end
px.rect(0, 0, 64, 64, 205, 200, 215, true)
for i = 1, #QR do
  if QR:byte(i) == 49 then px.rect(7 + (i - 1) % 25 * 2, 7 + (i - 1) // 25 * 2, 2, 2, 0, 0, 0, true) end
end
local function word(s, y, r, g, b) px.text(CX - px.width(s, "5x7") // 2, y, s, r, g, b, "5x7") end
for i, h in ipairs{ 8, 6, 9 } do
  local l = i == 2 and .6 or 1
  px.rect(CX - h, 41 + i, 2 * h, 1, F(225 * l), F(150 * l), F(50 * l), true)
end
word("наведи", 47, 190, 170, 235)
word("камеру", 55, 190, 170, 235)
px.save(1)

function draw()
  local t = px.t()
  local w = .5 + .5 * S(TAU * t)
  local r, g, b = 120 + 100 * w, 60 + 20 * (1 - w), 255 - 60 * w
  local pal = px.palette{ { 0, 6, 2, 22 }, { 90, F(r * .2), F(g * .2), F(b * .32) }, { 150, F(r * .8), F(g * .8), F(b * .9) },
                          { 205, F(r), F(g), F(b) }, { 255, 225, 205, 255 } }
  px.remap(pool, fog, F(t * 512) % 256, 0, pal)
  px.save(2)
  px.remap(shell, fog, F(-t * 512) % 256, 0, pal)
  px.mix(2, .46, CX - R - 1, CY - R - 1, 2 * R + 3, 2 * R + 3)
  local ball, bx, by = px.grab(CX - R - 1, CY - R - 1, 2 * R + 3, 2 * R + 3)
  px.restore(1)
  for i, ch in ipairs{ "А", "Г", "Е", "Н", "Т" } do
    local k = .5 + .5 * S(TAU * (2 * t - i * .1))
    px.text(75 + 6 * i, 2, ch, 255, F(180 + 50 * k), F(90 + 130 * k), "5x7")
  end
  if ball then px.blit(ball, CX - R - 1 + bx, CY - R - 1 + by) end
  px.mode("add")
  px.glow(CX, CY, 9, 255, 170, 240, .18 + .16 * w)
  for i = 0, 47 do
    local a = TAU * i / 48
    local l = .18 + .6 * max(0, C(a - 3.93)) ^ 3 + .45 * max(0, C(a - .85)) ^ 6
    px.dot(CX + (R - .2) * C(a), CY + (R - .2) * S(a), F(170 * l), F(200 * l), F(255 * l))
  end
  for i = 0, 2 do
    local a = TAU * (i / 3 + t)
    local x, y, l = CX + 24 * C(a), CY + 7 * S(a) + 9 * C(a) * (i - 1) * .5, .5 + .3 * S(a)
    if S(a) > 0 or math.abs(C(a)) > .62 then px.glow(x, y, 3, 255, 200, 180, l) end
  end
  px.mode("set")
  px.tri(CX - 9, CY - 6, CX - 5, CY - 10, CX - 3.5, CY - 8.5, 236, 242, 255)
  px.tri(CX - 9, CY - 6, CX - 3.5, CY - 8.5, CX - 6.5, CY - 5, 214, 226, 255)
end

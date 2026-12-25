-- The AGENT page: a QR code that opens the agent on a phone, and the ball asleep beside it.
-- A phone close by sees single LEDs with dark between them, so the code comes in two kinds by turns: a small
-- one with squares of 3 x 3 LEDs, and one of 2 x 2 with wide margins that survives losing a quarter of itself.
-- And the panel lights its rows one after another, 84 times a second: a camera that meets a bright white card
-- shortens its exposure and gets only some of the rows. So the card is dim first, and bright for a sunny room.
-- The words between the at signs are filled in by the firmware (agent.cpp).
PERIOD, FPS = 15, 20
local BIG, SAFE, HOST = "@QR1@", "@QR2@", "@HOST@"
local S, C, F, pi, max, sqrt = math.sin, math.cos, math.floor, math.pi, math.max, math.sqrt
local TAU = 2 * pi
local CX, CY, R = 104, 27, 12
local FIELD = 81                               -- the white card, 9 LEDs beside the big code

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

-- what never moves, once with each code
local function plate(slot, code, n, k, x0, y0, white)
  px.clear(0, 0, 0)
  for y = 0, 63 do
    local l = y / 63
    px.line(FIELD, y, 127, y, F(7 + 9 * l), F(3 + 3 * l), F(20 + 22 * l))
  end
  px.rect(0, 0, FIELD, 64, white, white, white, true)
  for i = 1, #code do
    if code:byte(i) == 49 then px.rect(x0 + (i - 1) % n * k, y0 + (i - 1) // n * k, k, k, 0, 0, 0, true) end
  end
  for i, h in ipairs{ 7, 5, 8 } do
    local l = i == 2 and .6 or 1
    px.rect(CX - h, CY + R - 2 + i, 2 * h, 1, F(225 * l), F(150 * l), F(50 * l), true)
  end
  local at = HOST:find(":", 1, true)
  local one, two = at and HOST:sub(1, at - 1) or HOST, (at and HOST:sub(at) or "") .. "/agent"
  px.text(CX - px.width(one, "pico") // 2, 47, one, 200, 180, 245, "pico")
  px.text(CX - px.width(two, "pico") // 2, 55, two, 200, 180, 245, "pico")
  px.save(slot)
end
plate(1, BIG, 21, 3, 9, 0, 90)
plate(3, SAFE, 25, 2, 15, 7, 120)
plate(4, BIG, 21, 3, 9, 0, 255)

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
  px.restore(t < .4 and 1 or t < .75 and 3 or 4)
  for i, ch in ipairs{ "А", "Г", "Е", "Н", "Т" } do
    local k = .5 + .5 * S(TAU * (2 * t - i * .1))
    px.text(83 + 6 * i, 2, ch, 255, F(180 + 50 * k), F(90 + 130 * k), "5x7")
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
    local x, y, l = CX + 18 * C(a), CY + 6 * S(a) + 9 * C(a) * (i - 1) * .5, .5 + .3 * S(a)
    if S(a) > 0 or math.abs(C(a)) > .72 then px.glow(x, y, 2.5, 255, 200, 180, l) end
  end
  px.mode("set")
  px.tri(CX - 8, CY - 5, CX - 4.5, CY - 8.5, CX - 3, CY - 7, 236, 242, 255)
  px.tri(CX - 8, CY - 5, CX - 3, CY - 7, CX - 5.5, CY - 4, 214, 226, 255)
end

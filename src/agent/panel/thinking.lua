-- While Claude thinks: a crystal ball turning on a gold stand, with a magic fog whirling in it. The fog is one
-- seamless texture seen through two maps built once: a shell that turns with the ball, sheared into bands, and
-- a whirlpool behind it turning the other way. Over it lies the glass: gold meridians, rim, window, caustic.
PERIOD, FPS = 8, 20
local S, C, F, pi, max, min, sqrt = math.sin, math.cos, math.floor, math.pi, math.max, math.min, math.sqrt
local TAU = 2 * pi
local CX, CY, R = 64, 24, 21

-- the room behind: waves that meet themselves at the edges, seen through a polar map
local room = px.layer()
px.field(room, { { "sin", TAU * 3 / 128, TAU / 64, 0, .34 }, { "sin", -TAU * 5 / 128, TAU * 2 / 64, 1, .27 },
                 { "sin", TAU * 2 / 128, -TAU * 3 / 64, 2, .22 }, { "sin", TAU * 9 / 128, TAU / 64, 4, .17 } })
local whirl = px.uvmap("polar", { cx = CX, cy = CY, scale = 2 })
local dusk = px.palette{ { 0, 0, 0, 0 }, { 130, 2, 0, 8 }, { 175, 12, 3, 36 }, { 215, 32, 10, 78 }, { 255, 44, 60, 130 } }

-- fog that closes on itself all the way round: noise taken on a cylinder, coarse, then blurred on the canvas.
-- All this must be quick: the ball opens while the TLS handshake has the core, and a load may take 3 s at most.
local fog = px.layer()
for x = 0, 127, 4 do
  local a = TAU * x / 128
  local c, d = C(a), S(a)
  for y = 0, 63, 4 do
    local n = px.noise(c * 1.5, d * 1.5, y * .075) + .42 * px.noise(c * 2.7 + 7, d * 2.7, y * .13)
    local v = F(max(0, min(255, 130 + 270 * n)))
    px.rect(x, y, 4, 4, v, v, v, true)
  end
end
px.blur(.7) px.blur(.7) px.blur(.5)
px.capture(fog)
local shell, pool = px.uvmap("blank"), px.uvmap("blank")
local K = 1 / (R + .5)
for y = 0, R + 1 do                          -- a quarter worked out, the other three from it
  local lat = y * K
  local shear, band = 34 * lat + 22 * S(4 * lat), 96 * lat
  for x = 0, R + 1 do
    local d2 = (x * x + y * y) * K * K
    if d2 < 1 then
      local z, d = sqrt(1 - d2), sqrt(d2)
      local lon = math.atan(x * K, z) * 40.7
      local a, twist, v = math.atan(y, x) * 81.5, 150 * (1 - d) ^ 1.3, F(20 + 190 * d)
      local light, edge = 255 * (.42 + .58 * z), .176 / R
      for i = 0, 3 do
        local p, q = i % 2 * 2 - 1, i // 2 * 2 - 1
        local l = F(light * (1 - edge * max(0, x * p + y * q)))
        shell:set(CX + x * p, CY + y * q, F(lon * p + shear * q) % 256, F(128 + band * q) % 256, l)
        pool:set(CX + x * p, CY + y * q, F(a * p * q + twist) % 256, v, l)
      end
    else
      for i = 0, 3 do                        -- dark round the ball: a new map is not
        local p, q = i % 2 * 2 - 1, i // 2 * 2 - 1
        shell:set(CX + x * p, CY + y * q, 0, 0, 0)
        pool:set(CX + x * p, CY + y * q, 0, 0, 0)
      end
    end
  end
end

-- the stand, drawn once and cut out
px.clear(0, 0, 0)
local function turned(y, half, r, g, b)
  for x = -half, half do
    local n = (x + .5) / (half + 1)
    local l = .22 + .78 * max(0, 1 - ((n + .35) / .95) ^ 2) + .25 * max(0, 1 - ((n - .72) / .16) ^ 2)
    px.pixel(CX + x, y, F(min(255, r * l)), F(min(255, g * l)), F(min(255, b * l)))
  end
end
for i, h in ipairs{ 13, 12, 9, 7, 8, 13, 17, 18 } do
  local e = (i == 1 or i == 6) and 1.25 or i == 8 and .55 or .85
  turned(42 + i, h, 235 * e, 158 * e, 52 * e)
end
for s = -1, 1, 2 do                          -- two claws that hold the ball
  for i = 0, 6 do
    local l = 1 - i * .07
    px.pixel(CX + s * (13 + F(i * .8)), 43 - i, F(245 * l), F(170 * l), F(64 * l))
    px.pixel(CX + s * (14 + F(i * .8)), 43 - i, F(140 * l), F(84 * l), F(24 * l))
  end
end
local stand, sx, sy = px.grab(40, 32, 48, 20)
px.clear(0, 0, 0)

local dust = px.particles(140, 5)
local WORD = { "Д", "у", "м", "а", "ю" }
local HUES = { { 160, 60, 255 }, { 255, 48, 170 }, { 90, 90, 255 }, { 20, 205, 215 } }

-- sparks with tails on tilted orbits: the far half of each before the ball, the near half after
local function sparks(t, front)
  for i = 0, 6 do
    local tilt = (i % 2 * 2 - 1) * (.22 + .05 * i)
    for k = 0, 6 do
      local a = TAU * (i / 7 - 2 * t) - k * .085
      local x, z = C(a), S(a)
      if (z > 0) == front then
        local l = (1 - k / 7) * (.62 + .38 * z)
        local px0, py0 = CX + 30 * x, CY + 30 * x * tilt + 8 * z
        if k == 0 then px.glow(px0, py0, 3.6, 255, 200, 190, .45 + .3 * z) end
        px.dot(px0, py0, F(255 * l), F((160 + 12 * i) * l), F((110 + 120 * (i % 2)) * l))
      end
    end
  end
end

function draw()
  local t = px.t()
  local breath = .5 + .5 * S(TAU * 2 * t)
  -- the fog's colour wanders: violet, rose, blue, sea green
  local q = t * #HUES
  local i, w = F(q), q - F(q)
  w = w * w * (3 - 2 * w)
  local p, n = HUES[i + 1], HUES[(i + 1) % #HUES + 1]
  local r, g, b = p[1] + (n[1] - p[1]) * w, p[2] + (n[2] - p[2]) * w, p[3] + (n[3] - p[3]) * w
  local pal = px.palette{ { 0, F(r * .05), F(g * .05), F(14 + b * .10) }, { 90, F(r * .22), F(g * .22), F(b * .34) },
                          { 150, F(r * .85), F(g * .85), F(b * .92) }, { 200, F(r), F(g), F(b) },
                          { 255, F(150 + r * .41), F(170 + g * .33), 255 } }
  px.remap(pool, fog, F(t * 512) % 256, 0, pal)
  px.save(2)
  px.remap(shell, fog, F(-t * 512) % 256, 0, pal)
  px.mix(2, .46, CX - R - 1, CY - R - 1, 2 * R + 3, 2 * R + 3)
  px.blur(.3, CX - R, CY - R, 2 * R + 1, 2 * R + 1)
  local ball, bx, by = px.grab(CX - R - 1, CY - R - 1, 2 * R + 3, 2 * R + 3)

  px.remap(whirl, room, F(t * 256), F(-t * 256) % 256, dusk)
  px.mode("add")
  px.glow(CX, CY, 38, r * .5, g * .4, b * .8, .42 + .2 * breath)
  sparks(t, false)
  px.mode("set")
  if ball then px.blit(ball, CX - R - 1 + bx, CY - R - 1 + by) end

  px.mode("add")
  px.glow(CX, CY + 2, 13, 255, 190, 240, .24 + .24 * breath)        -- the heart
  for i = 0, 8 do                                                   -- small stars adrift inside
    local a, q = TAU * (t * (i % 3 + 1) + i * .37), 5 + (i * 7) % 12
    local z = S(a)
    local l = (.45 + .4 * z) * (.6 + .4 * S(TAU * (5 * t + i * .31)))
    px.dot(CX + q * C(a), CY + (i - 4) * 2.6 + q * .3 * z, F(255 * l), F(240 * l), F(255 * l))
  end
  for m = 0, 5 do                                                   -- gold meridians: the ball itself turns
    local lon = TAU * (m / 6 + 2 * t)
    local sl, z = S(lon), C(lon)
    local l = z > 0 and .16 + .34 * z or .10
    for k = -5, 5 do
      local lat = k * .262
      local node = k % 2 == 0 and z > 0 and 1.7 or 1
      px.dot(CX + (R - 1) * C(lat) * sl, CY + (R - 1) * S(lat), F(min(255, 255 * l * node)), F(min(255, 196 * l * node)), F(100 * l * node))
    end
  end
  for i = 0, 71 do                                                  -- the rim, brightest up left and down right
    local a = TAU * i / 72
    local l = .16 + .62 * max(0, C(a - 3.93)) ^ 3 + .5 * max(0, C(a - .85)) ^ 6
    px.dot(CX + (R - .2) * C(a), CY + (R - .2) * S(a), F(170 * l), F(200 * l), F(255 * l))
  end
  for i = 0, 10 do                                                  -- light gathered on the far side of the glass
    local a = .85 + (i - 5) * .085
    local l = .34 * (1 - ((i - 5) / 6) ^ 2)
    px.dot(CX + (R - 3) * C(a), CY + (R - 3) * S(a), F(r * l), F((g + 90) * l), F(255 * l))
  end
  px.glow(CX - 9, CY - 11, 7, 200, 215, 255, .38)                   -- the window in the glass
  px.mode("set")
  px.tri(CX - 13, CY - 9, CX - 8, CY - 15, CX - 5.5, CY - 13, 236, 242, 255)
  px.tri(CX - 13, CY - 9, CX - 5.5, CY - 13, CX - 10, CY - 7.5, 214, 226, 255)
  px.dot(CX - 13.5, CY - 5, 210, 224, 255, .8)

  px.blit(stand, 40 + sx, 32 + sy)
  px.mode("add")
  px.glow(CX, 44, 17, r * .7, g * .7, b * .8, .30 + .16 * breath)   -- its light on the gold
  sparks(t, true)
  dust:emit{ x = CX - 26, y = 50, w = 52, h = 1, n = 1, speed = 10, speedj = .6, angle = -pi / 2, spread = .5,
             life = 2.6, lifej = .5, r = F(r), g = F(min(255, g + 60)), b = F(b) }
  dust:step{ dt = 1 / FPS, gy = -3 }
  dust:draw{ bri = .6 }
  px.mode("set")

  px.fade(.4, 0, 0, 0, 0, 52, 128, 1)
  px.fade(.75, 0, 0, 0, 0, 53, 128, 11)
  for i = 1, #WORD do
    local w = .5 + .5 * S(TAU * (3 * t - i * .11))
    px.text(34 + 6 * i, 54, WORD[i], 255, F(176 + 60 * w), F(90 + 165 * w), "5x7")
  end
  for i = 0, 2 do
    local w = max(0, S(TAU * (4 * t - i * .14)))
    px.dot(72.5 + 5 * i, 60 - 3 * w, 255, F(190 + 60 * w), F(110 + 140 * w))
    px.dot(73.5 + 5 * i, 60 - 3 * w, 255, F(190 + 60 * w), F(110 + 140 * w))
  end
end

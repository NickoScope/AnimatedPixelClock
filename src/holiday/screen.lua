
-- ---------------------------------------------------------------- the birthday
-- The photograph whole and bright. The words were drawn on a Mac with a real typeface, a gradient, a white rim and a
-- soft shadow, and lie here as patches of the picture; the digits as points with their cover; the balloons as sprites.
-- Every year on its day: px.now().yday counts from 0. The countdown begins a week before.
local MO, DA, TS, WEEK = @MO@, @DA@, @TS@, 7 * 86400
local RIGHT, DY, BY = @RIGHT@, @DY@, @BY@      -- the words' side; the digits' row; the large number's middle
local CUM = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334}
local function leap(y) return y % 4 == 0 and (y % 100 ~= 0 or y % 400 == 0) end
local function yd(y) return CUM[MO] + DA - 1 + ((MO > 2 and leap(y)) and 1 or 0) end
local P = rawget(_G, "panel")
local floor, sin, abs, pi, rnd, byte, pixel = math.floor, math.sin, math.abs, math.pi, math.random, string.byte, px.pixel
local A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
local V = {}
for i = 1, #A do V[A:byte(i)] = i - 1 end
local FIRE = px.palette{{0, 255, 90, 120}, {64, 255, 220, 90}, {128, 255, 255, 220}, {192, 120, 220, 255}, {255, 255, 120, 230}}
local RAIN = px.palette{{0, 255, 240, 90}, {128, 255, 150, 20}, {255, 255, 40, 120}}
local sparks = px.particles(420, 2027)
local T, step = 0, 0
local seen, sang, shown = nil, false, -1
local bal, glyph = {}, {}

local function put(rows, x0, y0, w)
  for y = 1, #rows do
    local row, i = rows[y], 1
    for x = x0, x0 + w - 1 do
      local a, b, c, d = byte(row, i, i + 3)
      pixel(x, y0 + y - 1, V[a] * 4 + (V[b] >> 4), (V[b] & 15) * 16 + (V[c] >> 2), (V[c] & 3) * 64 + V[d])
      i = i + 4
    end
  end
end
local HEX = {}
for i = 0, 9 do HEX[48 + i] = i end
for i = 0, 5 do HEX[97 + i] = 10 + i end
-- the digits: for each, the points that are there at all, as x, y, r, g, b, cover
local function digitsIn()
  for n = 0, 10 do
    local g = {}
    for y = 1, 16 do
      local row = DIG[y]
      for x = 0, 9 do
        local i = (n * 10 + x) * 6 + 1
        local a, b, c, d, h1, h2 = byte(row, i, i + 5)
        local cover = HEX[h1] * 16 + HEX[h2]
        if cover > 6 then
          local k = #g
          g[k + 1], g[k + 2], g[k + 3], g[k + 4], g[k + 5], g[k + 6] = x, y - 1, V[a] * 4 + (V[b] >> 4), (V[b] & 15) * 16 + (V[c] >> 2), (V[c] & 3) * 64 + V[d], cover / 255
        end
      end
    end
    glyph[n] = g
  end
end
local function stampDigits(s, y)
  local w = 0
  for i = 1, #s do w = w + (s:byte(i) == 58 and 4 or 8) end
  local x = RIGHT and 127 - w or 2
  for i = 1, #s do
    local v = s:byte(i)
    local colon = v == 58
    local g = glyph[colon and 10 or v - 48]
    local ox = x - (colon and 3 or 1)
    for k = 1, #g, 6 do px.blend(ox + g[k], y + g[k + 1], g[k + 2], g[k + 3], g[k + 4], g[k + 5]) end
    x = x + (colon and 4 or 8)
  end
end

-- The first frames make everything, a piece a frame, so that none of them is long.
local function make()
  step = step + 1
  if step == 1 then
    put(ROWS, 0, 0, 128) px.save(5)
  elseif step == 2 then
    px.clear(0, 0, 0) put(BAL, 0, 0, 96)
    for i = 0, 5 do bal[i + 1] = px.grab(i * 16, 0, 16, 20) end
    digitsIn()
    px.restore(5)
  elseif step == 3 then
    put(P1, PATCH.P1[1], PATCH.P1[2], PATCH.P1[3]) px.save(1)
    px.restore(5) put(P3, PATCH.P3[1], PATCH.P3[2], PATCH.P3[3]) px.save(3)
    px.restore(5) put(P4, PATCH.P4[1], PATCH.P4[2], PATCH.P4[3]) px.save(4)
    px.restore(5)
    ROWS, BAL, P1, P3, P4, DIG = nil, nil, nil, nil, nil, nil
  end
  return step >= 3
end

-- balloons: up their lanes at the sides, leaning as they sway, each on its thread
local LANE = RIGHT and {7, 19, 118, 31, 44, 124, 12, 96} or {121, 109, 10, 97, 84, 4, 116, 32}
local function balloon(i, speed)
  local sp = bal[(i - 1) % #bal + 1]
  if not sp then return end
  local ph = (T * (speed + i % 3 * 1.3) + i * 29) % 100
  local sway = sin(T * 0.8 + i * 1.7)
  local x, y = LANE[i] + sway * 3, 78 - ph
  px.aline(x - sway * 1.2, y + 9, x - sway * 2.5 + sin(T * 1.7 + i) * 1.2, y + 21, 255, 255, 255, 0.7)
  px.stamp(sp, x, y, {rot = sway * 0.16})
end
-- a glint that comes and goes on the words
local function twinkle(x, y, ph)
  local k = sin(T * 1.9 + ph)
  if k > 0.55 then
    local a = (k - 0.55) / 0.45
    px.mode("add")
    px.glow(x, y, 3, 255, 255, 230, a * 0.7)
    px.aline(x - 2.5 * a, y, x + 2.5 * a, y, 255, 255, 255, a) px.aline(x, y - 2.5 * a, x, y + 2.5 * a, 255, 255, 255, a)
    px.mode("set")
  end
end

local function left()
  local n = px.now()
  local now = n.hour * 3600 + n.min * 60 + n.sec
  local y, td = n.year, yd(n.year)
  if n.yday <= td then return (td - n.yday) * 86400 + TS - now, n end      -- this year's; below zero on the day itself, after the hour
  return ((leap(y) and 366 or 365) - n.yday + yd(y + 1)) * 86400 + TS - now, n
end

local function countdown(d)
  if d ~= shown then                      -- once a second: the words and the new digits into one picture
    shown = d
    px.restore(1)
    local s = string.format("%02d:%02d:%02d", floor(d / 3600), floor(d / 60) % 60, d % 60)
    stampDigits(s, DY)
    px.save(2)
  end
  px.restore(2)
  balloon(1, 4.5) balloon(2, 4.5) balloon(4, 4.5) balloon(7, 4.5)
  twinkle(@T1@, 0) twinkle(@T2@, 2.1) twinkle(@T3@, 4.2)
end

local function lastMinute(d)
  px.restore(5)
  balloon(1, 8) balloon(2, 8) balloon(4, 8) balloon(7, 8)
  local k = 1 - (T % 1)
  local hh = (d > 9 and 25 or 36) + floor(k * 3)      -- beside the face, never over it: two digits are smaller
  px.big(RIGHT and 126 or 2, BY - hh / 2, tostring(d), {h = hh, pal = RAIN, outline = {255, 255, 255}, ow = 2, align = RIGHT and "r" or "l"})
end

local burst = 0
local function party()
  local ph = T % 10                       -- the two pictures in turn, one melting into the other
  if ph < 4 then px.restore(3)
  elseif ph < 5 then px.restore(3) px.mix(4, ph - 4)
  elseif ph < 9 then px.restore(4)
  else px.restore(4) px.mix(3, ph - 9) end
  burst = burst - 1
  if burst <= 0 then
    burst = 7 + rnd(0, 9)
    local x = rnd(0, 1) == 0 and rnd(6, 40) or rnd(88, 122)
    local y = @FY@
    sparks:emit{x = x, y = y, n = 50, speed = 22, speedj = 0.5, life = 1.4, lifej = 0.4, pal = FIRE, idx = rnd(0, 255), idxj = 0.12}
    px.mode("add") px.glow(x, y, 10, 255, 240, 200, 0.7) px.mode("set")
  end
  sparks:step{dt = 1 / 20, gy = 14, drag = 0.9}
  sparks:draw{mode = "add", fade = true, size = 1}
  balloon(1, 7) balloon(2, 7) balloon(4, 7) balloon(7, 7)
  twinkle(@T1@, 0) twinkle(@T2@, 2.1) twinkle(@T4@, 4.2)
  if P then P.light{effect = "fireworks", bright = 90, speed = 70} end
end

function draw()
  if step < 3 then if not make() then return end end
  T = (T + 1 / 20) % 86400
  local d, n = left()
  if d > WEEK then d = nil
  elseif d > 60 then countdown(d)
  elseif d > 0 then lastMinute(d)
  else
    if seen and seen > 0 and not sang then
      sang = true
      snd.play("t112 @1 o4 l8 g g a4 g4 >c4 <b2 g g a4 g4 >d4 c2 <g g >g4 e4 c4 <b4 a2 >f f e4 c4 d4 c2")
    end
    party()
  end
  if not d then
    -- the rest of the year: the photograph and the time, as it was
    px.restore(5)
    local s = string.format("%02d:%02d", n.hour, n.min)
    local tx = 128 - px.width(s) - 2
    px.text(tx - 1, 56, s, 0, 0, 0) px.text(tx + 1, 56, s, 0, 0, 0) px.text(tx, 55, s, 0, 0, 0) px.text(tx, 57, s, 0, 0, 0)
    px.text(tx, 56, s, 245, 245, 250)
  end
  seen = d
end

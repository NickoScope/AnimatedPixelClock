-- @upload-only
-- RADAR - who is in the room, by an LD2410 on the Sense, and for how long, today and the last seven days
-- @name.en Radar
-- @name.ru Радар
-- @about.en Who is in the room, by the LD2410 radar on the Sense. On the left the radar itself: a wave runs out,
-- @about.en and an arc lights up as far away as the person is. On the right how long somebody was here: today by
-- @about.en the hour, and the last seven days.
-- @about.ru Есть ли кто в комнате, по радару LD2410 на модуле Sense. Слева сам радар: бежит волна, и на том
-- @about.ru расстоянии, где человек, загорается дуга. Справа сколько времени в комнате кто-то был: сегодня
-- @about.ru по часам и за последние семь дней.
-- @control.en knob press: Nothing: this screen does not use the button.
-- @control.ru knob press: Ничего: этот экран кнопку не использует.
-- @function.en An arc, not a dot: this radar knows how far somebody is, not on which side
-- @function.en Orange moves, green keeps still
-- @function.ru Дуга, а не точка: этот радар знает расстояние, но не сторону
-- @function.ru Оранжевый движется, зелёный неподвижен
--
-- radar.lua - `radar` is bound by the panel (src/link/room_radar.cpp). In the simulator, where there is none, a
-- made-up evening plays. A panel without a radar says so and shows the week it has.
local PERIOD_S = 60
PERIOD, FPS = PERIOD_S, 15
local floor, sqrt, exp, min, max, abs = math.floor, math.sqrt, math.exp, math.min, math.max, math.abs
local R = radar

-- ---- a story for the simulator: comes in, sits down, leaves
if not R then
  local function at(t)
    if t < 4 or t > 52 then return 1, 0 end
    if t < 14 then return 3, 5.4 - (t - 4) * .33 end
    if t < 42 then return 2, 2.1 + .03 * math.sin(t) end
    return 3, 2.1 + (t - 42) * .33
  end
  R = { now = function() local s, d = at(px.t() * PERIOD_S) return s, d, s > 1 and 0 or 1260, s == 3 and 80 or 5, s == 2 and 64 or 20 end,
        piece = function(d, i) local h = i / 6
          if d == 0 and h > 19.4 then return nil end
          if (h > 7 and h < 9.2) or (h > 12.5 and h < 14) or (h > 17.2 and h < 23.4) then return floor(400 + 200 * math.sin(i * 1.7)) end
          return h < 7 and i % 23 == 0 and 60 or 0 end,
        total = function(d) return ({ 20400, 31000, 18600, 27800, 9400, 36800, 24100 })[d + 1] end,
        weekday = function(d) return (0 - d) % 7 + 1 end }
end

-- ---- the left half: a fan of 60 degrees to each side, 6 m deep
local CX, CY, PPM, FAR = 31.5, 61.5, 6, 6
local X, Y, RI, SH, N = {}, {}, {}, {}, 0          -- a pixel: where, how far in quarters of a pixel, how lit it is by its place
for y = 24, 61 do for x = 0, 63 do
  local dx, dy = x - CX, CY - y
  local r = sqrt(dx * dx + dy * dy)
  local a = abs(math.atan(dx, dy))
  if r >= 1 and r <= FAR * PPM + .5 and a <= 1.0472 + .4 / r then
    N = N + 1
    X[N], Y[N], RI[N] = x, y, floor(r * 4)
    local edge = (1.0472 - a) * r                  -- pixels from the side
    SH[N] = edge < 1 and 2 or 1
  end
end end
local QN = (FAR * PPM + 1) * 4
local RED, GREEN, BLUE, GRID = {}, {}, {}, {}
for q = 0, QN do
  local d = q / 4 / PPM
  local near = abs(d / 2 - floor(d / 2 + .5)) * 2 * PPM     -- a ring every two metres
  GRID[q] = d > 1 and near < .55 and 1 or 0
end
local shown, lit, heat = 3, 0, 0                   -- the arc: metres, brightness, 0 still .. 1 moving; they glide
local ghost = {}                                   -- where it was, a mark a second, for twenty seconds
local GN, frame = 20, 0
local TRAIL = {} for q = 0, QN do TRAIL[q] = 0 end
local function trail()                             -- once a second is enough
  for q = 0, QN do local d, a = q / 4 / PPM, 0
    for k = 2, GN do local z = ghost[k]
      if z and z > 0 then local f = abs(d - z) * PPM if f < 1.2 then a = max(a, .3 * (1 - k / GN) * (1 - f / 1.2)) end end end
    TRAIL[q] = a
  end
end

local function fan(state, dist)
  local T = px.t() * PERIOD_S
  local here = state >= 2
  if here then
    if lit < .05 then shown = dist end
    shown = shown + (dist - shown) * .12
  end
  lit = lit + ((here and 1 or 0) - lit) * .1
  heat = heat + ((state == 3 and 1 or 0) - heat) * .1
  if frame % 15 == 0 then table.insert(ghost, 1, here and shown or -1) ghost[GN + 1] = nil trail() end
  local wave = (T % 3) / 3 * (FAR + 1.2)           -- a wave out every three seconds
  local beat = heat > .5 and .8 + .2 * math.sin(T * 9) or .85 + .15 * math.sin(T * 1.6)       -- quick steps, slow breath
  local ar, ag, ab = 40 + 215 * heat, 235 - 95 * heat, 110 - 80 * heat
  local on = state > 0 and 1 or .35
  for q = 0, QN do
    local d = q / 4 / PPM
    local w = wave - d
    local tail = state > 0 and w > 0 and w < 2 and (1 - w / 2) * (1 - w / 2) or 0
    local g = GRID[q]
    local r0, g0, b0 = (4 + 16 * g) * on, (16 + 48 * g) * on + 46 * tail, (20 + 44 * g) * on + 52 * tail
    local e = (d - shown) * PPM
    local a = e * e < 16 and lit * beat * exp(-e * e / 3.2) or 0
    if TRAIL[q] > a then a = TRAIL[q] end
    RED[q], GREEN[q], BLUE[q] = floor(min(255, r0 + ar * a)), floor(min(255, g0 + ag * a)), floor(min(255, b0 + ab * a))
  end
  local pixel = px.pixel
  for i = 1, N do local q = RI[i]
    if SH[i] == 2 then pixel(X[i], Y[i], floor(26 * on) + RED[q] // 2, floor(84 * on) + GREEN[q] // 2, floor(78 * on) + BLUE[q] // 2)
    else pixel(X[i], Y[i], RED[q], GREEN[q], BLUE[q]) end end
  px.rect(30, 60, 4, 3, 150, 235, 215, true)       -- the radar itself
end

local function ago(s)
  if s < 0 then return "" end
  if s < 60 then return s .. " С НАЗАД" end
  if s < 3600 then return s // 60 .. " МИН НАЗАД" end
  return s // 3600 .. " Ч НАЗАД"
end
local function mid(s, cx, y, r, g, b, f) px.text(floor(cx - px.width(s, f) / 2 + .5), y, s, r, g, b, f) end

local function int(...) local a, b, c = ... return floor(a), floor(b), floor(c) end
local FAR_BIG = { h = 13, w = 2, align = "c" }
local function words(state, dist, since)
  if state == 0 then mid("НЕТ РАДАРА", 32, 6, 170, 90, 70, "small") return end
  if state == 1 then mid("НИКОГО", 32, 3, 120, 150, 165, "5x7") mid(ago(since), 32, 14, 80, 105, 120, "small") return end
  local r, g, b = 60 + 195 * heat, 235 - 75 * heat, 130 - 90 * heat
  FAR_BIG.r, FAR_BIG.g, FAR_BIG.b = r, g, b
  px.big(30, 1, string.format("%.1f", shown), FAR_BIG)
  local r7, g7, b7 = int(r * .7, g * .7, b * .7)
  px.text(46, 7, "М", r7, g7, b7, "small")
  mid(state == 3 and "ДВИЖЕТСЯ" or "НЕПОДВИЖНО", 32, 17, r7, g7, b7, "small")
end

-- ---- the right half: today and the week. Counted anew every ten seconds.
local X0 = 70                                      -- 48 columns of half an hour
local HALF, WEEK, WD, today, TOP = {}, {}, {}, nil, 1
local LETTER = { "П", "В", "С", "Ч", "П", "С", "В" }
local function count()
  for h = 0, 47 do
    local s, any = 0, false
    for i = h * 3, h * 3 + 2 do local v = R.piece(0, i) if v then s, any = s + v, true end end
    HALF[h] = any and s / 1800 or -1
  end
  today, TOP = R.total(0), 3600
  for d = 0, 6 do WEEK[d] = R.total(d) or -1 WD[d] = R.weekday(d) TOP = max(TOP, WEEK[d]) end
end
count()

local DAY_BIG = { h = 13, w = 2, pal = px.palette{ { 0, 150, 255, 225 }, { 255, 30, 170, 150 } } }
local function stats()
  px.line(65, 0, 65, 63, 16, 30, 40)
  px.text(X0, 1, "СЕГОДНЯ", 95, 125, 150, "small")
  local s = today
  local t = s and string.format("%d:%02d", s // 3600, s // 60 % 60) or "--:--"
  px.big(X0, 9, t, DAY_BIG)
  if s then px.text(X0 + floor(px.bigwidth(t, DAY_BIG)) + 3, 14, "Ч", 95, 125, 150, "small") end
  local n = px.now()
  local cur = n and n.hour * 2 + n.min // 30 or -1
  for h = 0, 47 do local v, x = HALF[h], X0 + h
    if v > 0 then local k = max(1, floor(v * 10 + .5))
      for y = 0, k - 1 do px.pixel(x, 36 - y, 20 + 5 * y, 120 + 13 * y, 110 + 4 * y) end
    else px.pixel(x, 36, 14, v == 0 and 38 or 18, v == 0 and 44 or 22) end
    if h == cur and frame % 15 < 9 then px.pixel(x, 38, 255, 190, 70) end
  end
  for h = 0, 48, 12 do px.pixel(X0 + min(h, 47), 37, 70, 95, 115) end
  px.text(X0, 39, "0", 70, 95, 115, "pico") mid("12", X0 + 24, 39, 70, 95, 115, "pico") px.text(X0 + 41, 39, "24", 70, 95, 115, "pico")
  for d = 0, 6 do local x, v = X0 + (6 - d) * 7, WEEK[d]
    local now = d == 0
    if v >= 0 then local k = max(1, floor(v / TOP * 9 + .5)) px.rect(x, 56 - k, 5, k, now and 255 or 50, now and 180 or 120, now and 70 or 170, true)
    else px.rect(x, 55, 5, 1, 18, 26, 34, true) end
    local w = WD[d]
    if w then px.text(x + 1, 56, LETTER[w], now and 255 or 85, now and 200 or 110, now and 110 or 130, "small") end
  end
end

function draw()
  local state, dist, since = R.now()
  px.clear(0, 0, 0)
  fan(state, dist)
  words(state, dist, since)
  frame = frame + 1
  if frame % 150 == 0 then count() end
  stats()
end

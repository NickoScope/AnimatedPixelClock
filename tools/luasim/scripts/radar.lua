-- @upload-only
-- RADAR - who is in the room, by an LD2410 on the Sense, and for how long, today and the last seven days
-- @name.en Radar
-- @name.ru Радар
-- @about.en Who is in the room, by the LD2410 radar on the Sense. On the left the radar itself: a wave runs out,
-- @about.en and an arc lights up as far away as the person is. On the right how long somebody was here: today by
-- @about.en the hour, and the last seven days. Beside it, in violet, the same by the movement the camera sees.
-- @about.ru Есть ли кто в комнате, по радару LD2410 на модуле Sense. Слева сам радар: бежит волна, и на том
-- @about.ru расстоянии, где человек, загорается дуга. Справа сколько времени в комнате кто-то был: сегодня
-- @about.ru по часам и за последние семь дней. Рядом фиолетовым то же по движению, которое видит камера.
-- @control.en knob press: Nothing: this screen does not use the button.
-- @control.ru knob press: Ничего: этот экран кнопку не использует.
-- @function.en An arc, not a dot: this radar knows how far somebody is, not on which side
-- @function.en Orange moves, green keeps still; violet is the camera, it sees movement only and nothing in the dark
-- @function.ru Дуга, а не точка: этот радар знает расстояние, но не сторону
-- @function.ru Оранжевый движется, зелёный неподвижен; фиолетовый это камера, она видит только движение и не видит в темноте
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
        camera = function() local s = at(px.t() * PERIOD_S) return s == 3 and 2 or 1, s == 3 and 18 or .4, s == 3 and 0 or 25 end,
        piece = function(d, i, eye) local h = i / 6
          if d == 0 and h > 19.4 then return nil end
          if (h > 7 and h < 9.2) or (h > 12.5 and h < 14) or (h > 17.2 and h < 23.4) then return floor((400 + 200 * math.sin(i * 1.7)) * (eye and .45 or 1)) end
          return h < 7 and i % 23 == 0 and 60 or 0 end,
        total = function(d, eye) return floor(({ 20400, 31000, 18600, 27800, 9400, 36800, 24100 })[d + 1] * (eye and .4 + d * .04 or 1)) end,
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

local sway = 0                                    -- the camera's movement, 0..1; it glides
local function fan(state, dist, eye, motion)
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
  sway = sway + ((eye == 2 and min(1, .35 + motion / 25) or 0) - sway) * .12
  local all = state == 0 and eye > 0 and sway or 0   -- it does not know how far: the whole fan
  local on = state > 0 and 1 or .35
  for q = 0, QN do
    local d = q / 4 / PPM
    local w = wave - d
    local tail = (state > 0 or all > .02) and w > 0 and w < 2 and (1 - w / 2) * (1 - w / 2) or 0
    local g = GRID[q]
    local r0, g0, b0 = (4 + 16 * g) * on, (16 + 48 * g) * on + 46 * tail, (20 + 44 * g) * on + 52 * tail
    local e = (d - shown) * PPM
    local a = e * e < 16 and lit * beat * exp(-e * e / 3.2) or 0
    if TRAIL[q] > a then a = TRAIL[q] end
    if all > .02 then local v = all * (.25 + .75 * tail) r0, g0, b0 = r0 + 120 * v, g0 * (1 - all), b0 + 190 * v end
    RED[q], GREEN[q], BLUE[q] = floor(min(255, r0 + ar * a)), floor(min(255, g0 + ag * a)), floor(min(255, b0 + ab * a))
  end
  local pixel = px.pixel
  for i = 1, N do local q = RI[i]
    if SH[i] == 2 then pixel(X[i], Y[i], floor(26 * on) + RED[q] // 2, floor(84 * on) + GREEN[q] // 2, floor(78 * on) + BLUE[q] // 2)
    else pixel(X[i], Y[i], RED[q], GREEN[q], BLUE[q]) end end
  px.rect(30, 60, 4, 3, 150, 235, 215, true)       -- the radar itself
  if eye > 0 then                                  -- the camera, in the corner under the fan: how much of the view moves
    local k = .4 + .6 * sway
    local cr, cg, cb = floor(190 * k), floor(110 * k), floor(255 * k)
    px.rect(1, 50, 7, 5, cr, cg, cb) px.pixel(8, 51, cr, cg, cb) px.pixel(8, 53, cr, cg, cb) px.pixel(4, 52, cr, cg, cb)
    px.text(1, 55, floor(motion + .5) .. "%", cr, cg, cb, "pico")
  end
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
local function words(state, dist, since, eye, moved)
  if state == 0 and eye > 0 then
    if eye == 2 then mid("ДВИЖЕНИЕ", 32, 3, 200, 130, 255, "5x7") else mid("ТИХО", 32, 3, 130, 110, 165, "5x7") end
    mid(eye == 2 and "КАМЕРА" or ago(moved), 32, 14, 110, 85, 140, "small")
    return
  end
  if state == 0 then mid("НЕТ РАДАРА", 32, 6, 170, 90, 70, "small") return end
  if state == 1 then mid("НИКОГО", 32, 3, 120, 150, 165, "5x7") mid(ago(since), 32, 14, 80, 105, 120, "small") return end
  local r, g, b = 60 + 195 * heat, 235 - 75 * heat, 130 - 90 * heat
  FAR_BIG.r, FAR_BIG.g, FAR_BIG.b = r, g, b
  px.big(30, 1, string.format("%.1f", shown), FAR_BIG)
  local r7, g7, b7 = int(r * .7, g * .7, b * .7)
  px.text(46, 7, "М", r7, g7, b7, "small")
  mid(state == 3 and "ДВИЖЕТСЯ" or "НЕПОДВИЖНО", 32, 17, r7, g7, b7, "small")
end

-- ---- the right half: today and the week, twice: the radar's in teal, upwards, the camera's in violet, downwards. Counted anew
-- every ten seconds.
local X0 = 70                                      -- 48 columns of half an hour
local LETTER = { "П", "В", "С", "Ч", "П", "С", "В" }
local EYE = { { half = {}, week = {} }, { half = {}, week = {}, no = 1 } }
local WD, TOP = {}, 1
local function count()
  TOP = 3600
  for _, e in ipairs(EYE) do
    for h = 0, 47 do
      local s, any = 0, false
      for i = h * 3, h * 3 + 2 do local v = R.piece(0, i, e.no) if v then s, any = s + v, true end end
      e.half[h] = any and s / 1800 or -1
    end
    for d = 0, 6 do e.week[d] = R.total(d, e.no) or -1 TOP = max(TOP, e.week[d]) end
  end
  for d = 0, 6 do WD[d] = R.weekday(d) end
end
count()

local function hours(s) return s >= 0 and string.format("%d:%02d", s // 3600, s // 60 % 60) or "--:--" end
local function stats()
  px.line(65, 0, 65, 63, 16, 30, 40)
  px.text(X0, -1, "СЕГОДНЯ", 95, 125, 150, "small")
  local a, c = EYE[1], EYE[2]
  px.text(X0, 7, "РАДАР", 40, 120, 105, "small") px.text(X0, 15, "КАМЕРА", 95, 65, 130, "small")
  local ta, tc = hours(a.week[0]), hours(c.week[0])
  px.text(X0 + 58 - px.width(ta, "5x7"), 7, ta, 110, 255, 215, "5x7") px.text(X0 + 58 - px.width(tc, "5x7"), 15, tc, 200, 130, 255, "5x7")
  local n = px.now()
  local cur = n and n.hour * 2 + n.min // 30 or -1
  for h = 0, 47 do local x, v, w = X0 + h, a.half[h], c.half[h]
    px.pixel(x, 33, 14, v >= 0 and 44 or 20, v >= 0 and 50 or 26)
    if v > 0 then for y = 1, max(1, floor(v * 8 + .5)) do px.pixel(x, 33 - y, 20 + 5 * y, 130 + 14 * y, 118 + 6 * y) end end
    if w > 0 then for y = 1, max(1, floor(w * 5 + .5)) do px.pixel(x, 33 + y, 110 + 14 * y, 62 + 9 * y, 170 + 14 * y) end end
    if h == cur and frame % 15 < 9 then px.pixel(x, 33, 255, 190, 70) end
  end
  px.text(X0, 37, "0", 70, 95, 115, "pico") mid("12", X0 + 24, 37, 70, 95, 115, "pico") px.text(X0 + 41, 37, "24", 70, 95, 115, "pico")
  for d = 0, 6 do local x, v, w = X0 + (6 - d) * 7, a.week[d], c.week[d]
    local b = d == 0 and 1 or .62
    if v < 0 and w < 0 then px.rect(x, 55, 5, 1, 18, 26, 34, true) end
    if v >= 0 then local k = max(1, floor(v / TOP * 10 + .5)) px.rect(x, 56 - k, 3, k, floor(50 * b), floor(230 * b), floor(195 * b), true) end
    if w >= 0 then local k = max(1, floor(w / TOP * 10 + .5)) px.rect(x + 3, 56 - k, 2, k, floor(185 * b), floor(115 * b), floor(250 * b), true) end
    if WD[d] then px.text(x + 1, 56, LETTER[WD[d]], d == 0 and 255 or 85, d == 0 and 200 or 110, d == 0 and 110 or 130, "small") end
  end
end

function draw()
  local state, dist, since = R.now()
  local eye, motion, moved = 0, 0, -1
  if R.camera then eye, motion, moved = R.camera() end
  px.clear(0, 0, 0)
  fan(state, dist, eye, motion)
  words(state, dist, since, eye, moved)
  frame = frame + 1
  if frame % 150 == 0 then count() end
  stats()
end

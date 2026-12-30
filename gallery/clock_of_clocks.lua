-- @upload-only
-- CLOCK OF CLOCKS - a wall of small clocks whose hands draw the time, and twice a minute something else
-- @name.en Clock of clocks
-- @name.ru Часы из часов
-- @about.en A wall of small clocks, 17 across and 6 down. Their hands turn together until they draw the
-- @about.en time; the column in the middle is the colon. Twice a minute the wall leaves the time and draws
-- @about.en a picture, words that run across, or a figure that moves, and no two minutes are the same.
-- @about.ru Стена маленьких часов, 17 в ряд и 6 в высоту. Их стрелки поворачиваются вместе, пока не
-- @about.ru нарисуют время; средняя колонка это двоеточие. Два раза в минуту стена оставляет время и
-- @about.ru рисует картинку, бегущие слова или движущуюся фигуру, и две минуты подряд не повторяются.
-- @control.en knob press: Nothing: this effect does not use the button.
-- @control.ru knob press: Ничего: этот эффект кнопку не использует.
-- @function.en The time is the picture
-- @function.en A show at 15 and at 45 seconds of every minute
-- @function.en The day of the week and the date under the wall
-- @function.ru Время и есть картинка
-- @function.ru Шоу на 15-й и на 45-й секунде каждой минуты
-- @function.ru День недели и дата под стеной
--
-- A port of the Apple TV app's scene "Kinetic digits" (NickoScope-AppleTV, Sources/NickoKit/ScenesClocks.swift),
-- written there as a Metal shader; that repository's docs/kinetic-for-panel/ALGORITHM.md says how it works.
-- For the panel: the fraction of the second comes from px.t() (PERIOD is 60, so the phase is the second hand),
-- the wall stands 8 px down so that the corners the panel keeps for itself stay free, turning hands are drawn
-- smooth and resting ones hard, and the date is written under the wall.
--
-- Every small clock has two hands. A hand's direction is counted in quarter turns from "right", anticlockwise:
-- 0 right, 1 up, 2 left, 3 down. A shape is a pair of hands: a corner, a bar, or "rest" (both hands down-left).

FPS = 20
PERIOD = 60.0

local floor, sin, cos, sqrt, abs, max, min = math.floor, math.sin, math.cos, math.sqrt, math.abs, math.max, math.min
local atan = math.atan
local W, H = 128, 64
local COLS, ROWS = 17, 6
local CELL = 7                       -- a small clock's cell, px; 17 x 7 = 119 across, 6 x 7 = 42 down
local X0, Y0 = floor((W - COLS * CELL) / 2), 8
local HAND = 3.0                     -- a hand's length, px
local QUARTER = math.pi / 2

-- The shapes: 0 rest, 1 ┌, 2 ┐, 3 └, 4 ┘, 5 ─, 6 │. H1 and H2 are the two hands of each, in quarter turns.
local H1 = { [0] = 2.5, 0.0, 2.0, 0.0, 2.0, 2.0, 1.0 }
local H2 = { [0] = 2.5, 3.0, 3.0, 1.0, 1.0, 0.0, 3.0 }

-- The ten digits, 4 clocks across and 6 down, row after row: the shape of each clock.
local K = {
  [0] = "155261266666666663463554",
  "152032600660066014323554",
  "155235261546615463523554",
  "155235261546352615463554",
  "121266666346352600660034",
  "155261546352352615463554",
  "155261546352612663463554",
  "155235260066006600660034",
  "155261266346612663463554",
  "155261266346352615463554"
}
local function kshape(digit, row, cx) return K[digit]:byte(row * 4 + cx + 1) - 48 end

-- The pictures of the show, 5 rows each, at most 16 across: # is filled. The hands draw the outline.
local ART = {
  { ".##.##.", "#######", "#######", ".#####.", "..###.." },                                   -- a heart
  { "...#...", "..###..", ".#####.", "#######", "...#..." },                                   -- a fir tree
  { "...#...", "..###..", ".#####.", ".##.##.", ".##.##." },                                   -- a house
  { "..###...#", ".#####.##", "#########", ".#####.##", "..###...#" },                         -- a fish
  { "...#....", "..##....", ".###....", "########", ".######." },                              -- a boat
  { ".#####.", "#.#.#.#", "#######", "#.....#", ".#####." },                                   -- a face
  { "#..#..#", "##.#.##", "#######", "#######", "#######" },                                   -- a crown
  { "######..", "#....###", "#....#.#", "#....###", ".####..." },                              -- a cup
  { "......#.", "......##", "########", "......##", "......#." },                              -- an arrow
  { "################", "................", "################", "................", "################" },      -- bars
  { "#.#.#.#.#.#.#.#.", "#.#.#.#.#.#.#.#.", "#.#.#.#.#.#.#.#.", "#.#.#.#.#.#.#.#.", "#.#.#.#.#.#.#.#." },      -- posts
  { "################", "#..............#", "#.############.#", "#..............#", "################" },      -- frames
  { "#.#.#", ".###.", "#####", ".###.", "#.#.#" },                                             -- a sun
  { "..#.....#..", "...#####...", "..#.###.#..", ".#########.", ".#.#...#.#." },               -- a visitor from space
}
local WORDS = { "С НОВЫМ ГОДОМ", "ПРИВЕТ", "ВРЕМЯ ЛЕТИТ", "КАННЫ", "МИР", "ТИК ТАК", "ДОМ", "ЛЕТО РЯДОМ" }
-- A letter 5 rows high, as many columns as it needs.
local FONT = {
  A = { ".#.", "#.#", "###", "#.#", "#.#" }, B = { "##.", "#.#", "##.", "#.#", "##." }, C = { "###", "#..", "#..", "#..", "###" },
  D = { "##.", "#.#", "#.#", "#.#", "##." }, E = { "###", "#..", "##.", "#..", "###" }, F = { "###", "#..", "##.", "#..", "#.." },
  G = { "###", "#..", "#.#", "#.#", "###" }, H = { "#.#", "#.#", "###", "#.#", "#.#" }, I = { "###", ".#.", ".#.", ".#.", "###" },
  J = { "..#", "..#", "..#", "#.#", "###" }, K = { "#.#", "#.#", "##.", "#.#", "#.#" }, L = { "#..", "#..", "#..", "#..", "###" },
  M = { "#...#", "##.##", "#.#.#", "#...#", "#...#" }, N = { "#..#", "##.#", "#.##", "#..#", "#..#" }, O = { "###", "#.#", "#.#", "#.#", "###" },
  P = { "###", "#.#", "###", "#..", "#.." }, Q = { "###", "#.#", "#.#", "###", "..#" }, R = { "##.", "#.#", "##.", "#.#", "#.#" },
  S = { "###", "#..", "###", "..#", "###" }, T = { "###", ".#.", ".#.", ".#.", ".#." }, U = { "#.#", "#.#", "#.#", "#.#", "###" },
  V = { "#.#", "#.#", "#.#", "#.#", ".#." }, W = { "#...#", "#...#", "#.#.#", "##.##", "#...#" }, X = { "#.#", "#.#", ".#.", "#.#", "#.#" },
  Y = { "#.#", "#.#", ".#.", ".#.", ".#." }, Z = { "###", "..#", ".#.", "#..", "###" },
  ["0"] = { "###", "#.#", "#.#", "#.#", "###" }, ["1"] = { ".#.", "##.", ".#.", ".#.", "###" }, ["2"] = { "###", "..#", "###", "#..", "###" },
  ["3"] = { "###", "..#", "###", "..#", "###" }, ["4"] = { "#.#", "#.#", "###", "..#", "..#" }, ["5"] = { "###", "#..", "###", "..#", "###" },
  ["6"] = { "###", "#..", "###", "#.#", "###" }, ["7"] = { "###", "..#", "..#", "..#", "..#" }, ["8"] = { "###", "#.#", "###", "#.#", "###" },
  ["9"] = { "###", "#.#", "###", "..#", "###" }, [" "] = { "..", "..", "..", "..", ".." },
  ["А"] = { ".#.", "#.#", "###", "#.#", "#.#" }, ["Б"] = { "###", "#..", "###", "#.#", "###" }, ["В"] = { "##.", "#.#", "##.", "#.#", "##." },
  ["Г"] = { "###", "#..", "#..", "#..", "#.." }, ["Д"] = { ".###.", ".#.#.", ".#.#.", "#####", "#...#" }, ["Е"] = { "###", "#..", "##.", "#..", "###" },
  ["И"] = { "#..#", "#.##", "##.#", "#..#", "#..#" }, ["К"] = { "#.#", "#.#", "##.", "#.#", "#.#" }, ["Л"] = { ".##", "#.#", "#.#", "#.#", "#.#" },
  ["М"] = { "#...#", "##.##", "#.#.#", "#...#", "#...#" }, ["Н"] = { "#.#", "#.#", "###", "#.#", "#.#" }, ["О"] = { "###", "#.#", "#.#", "#.#", "###" },
  ["П"] = { "###", "#.#", "#.#", "#.#", "#.#" }, ["Р"] = { "###", "#.#", "###", "#..", "#.." }, ["С"] = { "###", "#..", "#..", "#..", "###" },
  ["Т"] = { "###", ".#.", ".#.", ".#.", ".#." }, ["У"] = { "#.#", "#.#", "###", "..#", "###" }, ["Ы"] = { "#...#", "#...#", "###.#", "#.#.#", "###.#" },
  ["Я"] = { ".##", "#.#", ".##", "#.#", "#.#" },
}

-- Everything the show draws, as columns: a column is a number, bit j is row j from the top.
local function columns(rows)
  local width = 0
  for r = 1, #rows do width = max(width, #rows[r]) end
  local out = {}
  for x = 1, width do
    local v = 0
    for r = 1, #rows do if rows[r]:sub(x, x) == "#" then v = v + (1 << (r - 1)) end end
    out[x] = v
  end
  return out
end
local ARTC = {}                      -- each picture, centred in 16 columns
for i = 1, #ART do
  local c = columns(ART[i])
  local left = floor((16 - #c) / 2)
  local full = {}
  for x = 1, 16 do full[x] = c[x - left] or 0 end
  ARTC[i] = full
end
local WORDC = {}                     -- each run of words: its letters with an empty column between them
for i = 1, #WORDS do
  local cols = {}
  for ch in WORDS[i]:gmatch("[%z\1-\127\194-\244][\128-\191]*") do
    local g = FONT[ch]
    if g then
      if #cols > 0 then cols[#cols + 1] = 0 end
      local c = columns(g)
      for x = 1, #c do cols[#cols + 1] = c[x] end
    end
  end
  WORDC[i] = cols
end

-- Is square (i, j) of a bitmap filled (i from 0 across, j from 0 down).
local function sqr(cols, i, j)
  if i < 0 or i >= #cols or j < 0 or j > 4 then return 0 end
  return (cols[i + 1] >> j) & 1
end
-- The shape of the clock at node (c, r) when the bitmap lies `shift` squares to the left. The clocks stand at the
-- CORNERS of the bitmap's squares, and the outline runs where a filled square meets an empty one.
local function node(cols, c, r, shift)
  local tl, tr = sqr(cols, c - 1 + shift, r - 1), sqr(cols, c + shift, r - 1)
  local bl, br = sqr(cols, c - 1 + shift, r), sqr(cols, c + shift, r)
  local up, dn, lf, rt = tl ~= tr, bl ~= br, tl ~= bl, tr ~= br
  if up and dn and lf and rt then return tl == 1 and 4 or 3 end     -- two squares touch at their corners
  if up and dn then return 6 end
  if lf and rt then return 5 end
  if rt and dn then return 1 end
  if lf and dn then return 2 end
  if rt and up then return 3 end
  if lf and up then return 4 end
  return 0
end

local function clamp01(x) return x < 0 and 0 or (x > 1 and 1 or x) end
local function smooth(a, b, x)
  local t = clamp01((x - a) / (b - a))
  return t * t * (3 - 2 * t)
end
local function fract(x) return x - floor(x) end

-- The second, with its fraction. On the panel px.t() is the phase of the minute, taken from the wall clock, so
-- it is the second hand. Where it does not agree with px.now() (a preview, whose phase runs over its frames),
-- the frames between two seconds are counted.
local lastsec, sub = -1, 0
local function clock()
  local n = px.now()
  local s = px.t() * PERIOD
  local frac
  if floor(s) == n.sec then frac = s - n.sec
  else
    if n.sec ~= lastsec then sub = 0 else sub = min(sub + 1 / FPS, 0.999) end
    frac = sub
  end
  lastsec = n.sec
  return n, n.sec + frac
end

-- A hand: hard when it lies along the grid, smooth while it turns.
local function hand(cx, cy, q, r, g, b)
  local a = q * QUARTER
  local ex, ey = cx + cos(a) * HAND, cy - sin(a) * HAND
  if abs(q * 2 - floor(q * 2 + 0.5)) < 0.03 then
    px.line(cx, cy, floor(ex + 0.5), floor(ey + 0.5), r, g, b)
  else
    px.aline(cx, cy, ex, ey, r, g, b)
  end
end

-- The date under the wall: the day of the week, the day and the month, from the year and the day of the year.
local DAYS = { "ПН", "ВТ", "СР", "ЧТ", "ПТ", "СБ", "ВС" }
local MONTHS = { "ЯНВАРЯ", "ФЕВРАЛЯ", "МАРТА", "АПРЕЛЯ", "МАЯ", "ИЮНЯ", "ИЮЛЯ", "АВГУСТА", "СЕНТЯБРЯ", "ОКТЯБРЯ",
                 "НОЯБРЯ", "ДЕКАБРЯ" }
local MLEN = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }
local dkey, dtext, dx = -1, "", 0
local function dateline(n)
  local year, yday = n.year or 0, n.yday or 0
  if year < 2000 then return end                                   -- the clock is not set yet
  local key = year * 400 + yday
  if key ~= dkey then
    dkey = key
    local leap = (year % 4 == 0 and year % 100 ~= 0) or year % 400 == 0
    local d, mon = yday, 1
    while mon < 12 do
      local len = MLEN[mon] + ((mon == 2 and leap) and 1 or 0)
      if d < len then break end
      d = d - len; mon = mon + 1
    end
    local y1 = year - 1                                            -- 1 January of year 1 was a Monday
    local wd = (y1 * 365 + y1 // 4 - y1 // 100 + y1 // 400 + yday) % 7
    dtext = DAYS[wd + 1] .. " " .. (d + 1) .. " " .. MONTHS[mon]
    dx = floor((W - px.width(dtext, "5x7")) / 2)
  end
  px.text(dx, 54, dtext, 120, 104, 80, "5x7")
end

function draw()
  local n, second = clock()
  local hh, mm = n.hour, n.min
  local T = hh * 60 + mm
  local Tm, Th = (T + 1439) % 1440, (T + 1380) % 1440          -- the minute before, the hour before
  px.clear(0, 0, 0)

  -- the show: from 45 s a picture; from 15 s words (even minutes) or a figure that moves (odd minutes)
  local late = second >= 45.0
  local st = late and (second - 45.0) or (second - 15.0)
  local kind, cols, off, f, m, lasts = 0, nil, 0, 0, 0, 9.0
  if st >= 0 then
    if late then kind, cols = 1, ARTC[mm % #ARTC + 1]
    elseif mm % 2 == 0 then
      kind, cols = 2, WORDC[(mm // 2) % #WORDC + 1]
      local tt = max(st - 1.6, 0) / 0.30                       -- a column every 0.3 s
      off = floor(tt)
      f = smooth(0.12, 0.88, fract(tt))
      lasts = 1.6 + (#cols + 17) * 0.30
    else kind, m = 3, (mm // 2) % 8 end
  end

  for row = 0, ROWS - 1 do
    for col = 0, COLS - 1 do
      -- the time's own pose, turning from the minute before
      local a1, a2 = 2.5, 2.5
      if col ~= 8 then
        local slot = col < 8 and col // 4 or (col - 9) // 4 + 2
        local cx = col < 8 and col % 4 or (col - 9) % 4
        local dc, dp
        if slot == 0 then dc, dp = hh // 10, (Th // 60) // 10
        elseif slot == 1 then dc, dp = hh % 10, (Th // 60) % 10
        elseif slot == 2 then dc, dp = mm // 10, (Tm % 60) // 10
        else dc, dp = mm % 10, (Tm % 60) % 10 end
        local kc, kp = kshape(dc, row, cx), kshape(dp, row, cx)
        local since = slot < 2 and (mm * 60 + second) or second
        local e = clamp01((since - 0.10 * col - 0.22 * row) / 6.0)       -- six seconds, the wall answering from the upper left
        e = e * e * (3 - 2 * e)
        local turn = dc ~= dp and 4.0 or 0.0                              -- a digit that changes goes a whole turn round
        a1 = H1[kp] + e * ((H1[kc] - H1[kp] + 8.0) % 4.0 + turn)          -- one hand anticlockwise,
        a2 = H2[kp] - e * ((H2[kp] - H2[kc] + 8.0) % 4.0 + turn)          -- the other clockwise
      elseif row == 1 or row == 4 then                                    -- the colon: two bars, a quarter turn every second
        local q4 = floor(second) + smooth(0.0, 0.45, fract(second))
        a1 = 1.0 + (row == 1 and q4 or -q4)
        a2 = a1 + 2.0
      end

      if kind ~= 0 then
        local s1, s2
        local fc, fr = col, row
        if kind == 1 then
          local code = node(cols, col, row, 0)
          s1, s2 = H1[code] + 4.0, H2[code] - 4.0                         -- a whole turn on the way there
        elseif kind == 2 then
          local ca, cb = node(cols, col, row, off - 16), node(cols, col, row, off - 15)
          s1 = H1[ca] + f * ((H1[cb] - H1[ca] + 8.0) % 4.0)
          s2 = H2[ca] - f * ((H2[ca] - H2[cb] + 8.0) % 4.0)
        else
          local round = atan(2.5 - fr, fc - 8.0) / QUARTER
          if m == 0 then s1 = 0.85 * sin(fc * 0.55 - st * 1.5 + fr * 0.35); s2 = s1 + 2.0                       -- a wave running along
          elseif m == 1 then s1 = round + 1.0 + st * 0.35; s2 = s1 + 2.0                                        -- a whirl round the middle
          elseif m == 2 then s1 = (((fc + fr) % 2 < 0.5) and 1.0 or -1.0) * st * 0.55 + (fc % 2) * 2.0; s2 = s1 + 1.0   -- corners, each against its neighbour
          elseif m == 3 then s1 = 0.9 * sin(sqrt((fc - 8.0) ^ 2 + ((fr - 2.5) * 1.6) ^ 2) * 0.9 - st * 1.8); s2 = s1 + 2.0  -- rings from the middle
          elseif m == 4 then s1 = 1.0 + st * 0.5 + fr * 0.15; s2 = 1.0 - st * 0.5 - fr * 0.15                   -- scissors, all together
          elseif m == 5 then s1 = round + 0.55 * sin(st * 1.5); s2 = round - 0.55 * sin(st * 1.5)               -- wings beating
          elseif m == 6 then s1 = 1.0 + 2.0 * smooth(0.0, 1.0, fract(st * 0.45 - (fc + fr) * 0.06)); s2 = s1 + 2.0    -- bars falling over in a row
          else s1 = 1.0 + 0.7 * sin(st * 1.4 - fc * 0.5); s2 = s1 + 2.0 end                                     -- rain in a gust
        end
        local wave = 0.045 * col + 0.07 * row                              -- the wall answers from the upper left
        local k = smooth(0.0, 1.0, clamp01((st - wave) / 2.4)) * (1.0 - smooth(0.0, 1.0, clamp01((st - lasts - wave) / 2.4)))
        a1 = a1 + (s1 - a1) * k
        a2 = a2 + (s2 - a2) * k
      end

      local cx, cy = X0 + col * CELL + 3, Y0 + row * CELL + 3
      px.pixel(cx - 3, cy, 14, 15, 18); px.pixel(cx + 3, cy, 14, 15, 18)   -- the dial: four faint marks
      px.pixel(cx, cy - 3, 14, 15, 18); px.pixel(cx, cy + 3, 14, 15, 18)
      hand(cx, cy, a1, 255, 245, 225)
      hand(cx, cy, a2, 255, 245, 225)
    end
  end
  dateline(n)
end

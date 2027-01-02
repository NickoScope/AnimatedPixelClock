-- @upload-only
-- CLOCK OF CLOCKS - twenty-four clocks whose hands write the time in one line
-- @name.en Clock of clocks
-- @name.ru Часы из часов
-- @about.en Twenty-four clocks, 8 across and 3 down. A digit takes two clocks across and three down, and
-- @about.en the two hands of each clock are one stroke of it, so the time is written in a single line.
-- @about.en Twice a minute the hands leave the time: they write words that run across, draw a picture,
-- @about.en or move together as a figure, then come back.
-- @about.ru Двадцать четыре циферблата, 8 в ряд и 3 в высоту. Цифра занимает два циферблата в ширину
-- @about.ru и три в высоту, и две стрелки каждого это один её штрих: время написано одной линией.
-- @about.ru Два раза в минуту стрелки оставляют время: пишут бегущую надпись, рисуют картинку
-- @about.ru или движутся вместе как фигура, и возвращаются.
-- @control.en knob press: Nothing: this effect does not use the button.
-- @control.ru knob press: Ничего: этот эффект кнопку не использует.
-- @function.en The time is the picture
-- @function.en At 15 seconds: running words in even minutes, a picture in odd ones
-- @function.en At 45 seconds: one of twelve moving figures
-- @function.en Every clock has a dark grey face
-- @function.ru Время и есть картинка
-- @function.ru На 15-й секунде: бегущая надпись в чётные минуты, картинка в нечётные
-- @function.ru На 45-й секунде: одна из двенадцати движущихся фигур
-- @function.ru У каждых часов тёмно-серый циферблат
--
-- The panel's own version of the Apple TV app's scene "Kinetic digits" (NickoScope-AppleTV,
-- Sources/NickoKit/ScenesClocks.swift). The TV has a wall of 17 x 6 clocks with digits drawn as outlines; on
-- 128 x 64 that wall was too small to read, so here the digits are written in one line on 8 x 3 clocks of
-- 16 px, the way the first mechanical clock of this kind did it. That repository's
-- docs/kinetic-for-panel/ALGORITHM.md says how it works. The fraction of the second comes from px.t(): PERIOD
-- is 60, so on the panel the phase is the second hand.
--
-- Every clock has two hands. A hand's direction is counted in quarter turns from "right", anticlockwise:
-- 0 right, 1 up, 2 left, 3 down. A shape is a pair of hands.

FPS = 20
PERIOD = 60.0

local floor, sin, cos, sqrt, abs, max, min = math.floor, math.sin, math.cos, math.sqrt, math.abs, math.max, math.min
local atan = math.atan
local W, H = 128, 64
local COLS, ROWS = 8, 3
local CELL = 16                      -- a clock's cell, px: 8 x 16 = 128 across, 3 x 16 = 48 down
local X0, Y0 = 0, floor((H - ROWS * CELL) / 2)
local MID = 7.5                      -- a cell's middle lies between its pixels 7 and 8
local HAND = 7.5                     -- a hand reaches the cell's edge, so neighbours join into one line
local QUARTER = math.pi / 2

-- The shapes, by the letter that stands for them in the digits below: the two hands of each, in quarter turns.
local SHAPE = {
  [" "] = { 2.5, 2.5 },              -- rest: both hands down-left
  ["r"] = { 0.0, 3.0 },              -- ┌
  ["7"] = { 2.0, 3.0 },              -- ┐
  ["L"] = { 0.0, 1.0 },              -- └
  ["J"] = { 2.0, 1.0 },              -- ┘
  ["|"] = { 1.0, 3.0 },              -- │
  ["-"] = { 2.0, 0.0 },              -- ─
  [">"] = { 0.0, 0.0 },              -- both hands right: the end of a stroke
  ["<"] = { 2.0, 2.0 },              -- both left
  ["v"] = { 3.0, 3.0 },              -- both down
  ["^"] = { 1.0, 1.0 },              -- both up
  ["/"] = { 0.5, 2.5 },              -- a slanting bar, up-right to down-left
  ["\\"] = { 1.5, 3.5 },             -- the other slant
  ["d"] = { 3.0, 2.5 },              -- down and down-left
  ["u"] = { 1.0, 0.5 },              -- up and up-right
  ["q"] = { 1.5, 1.5 },              -- both up-left
  ["h"] = { 1.0, 3.5 },              -- up and down-right
  ["g"] = { 1.0, 2.5 },              -- up and down-left
  ["b"] = { 1.5, 0.0 },              -- up-left and right
  ["p"] = { 0.5, 2.0 },              -- up-right and left
  ["K"] = { 1.5, 2.5 },              -- an arrow's head, pointing right
}
-- The ten digits, 2 clocks across and 3 down, row after row. Where three strokes meet, a clock has only two
-- hands: it takes two of them and the neighbour's hand covers half of the third.
local K = {
  [0] = "r7||LJ",
  " v | ^",
  ">7rJL<",
  ">7>J>J",
  "vvLJ ^",
  "r<L7>J",
  "r<r7LJ",
  ">7 | ^",
  "r7LJLJ",
  "r7LJ>J",
}
local REST = SHAPE[" "]

-- Letters for the running words, written the way the digits are. A letter is its columns, left to right; a
-- column is three shapes, top to bottom. Most are two clocks wide, the wide ones three.
local FONT = {
  ["А"] = { "rL^", "7J^" }, ["В"] = { "rLL", "7JJ" }, ["Г"] = { "r|^", "<  " }, ["Д"] = { "r|J", "7|L" },
  ["Е"] = { "rLL", "<<<" }, ["И"] = { "v|u", "d|^" }, ["К"] = { "v|^", " <q" }, ["Л"] = { "r|J", "7|^" },
  ["М"] = { "r|^", "v^ ", "7|^" }, ["Н"] = { "vL^", "vJ^" }, ["О"] = { "r|L", "7|J" }, ["П"] = { "r|^", "7|^" },
  ["Р"] = { "rL^", "7J " }, ["С"] = { "r|L", "< <" }, ["Т"] = { ">  ", "-|^", "<  " }, ["У"] = { "vL>", "vJJ" },
  ["Ы"] = { "vrL", " 7J", "v|^" }, [" "] = { "   " },
}
local WORDS = { "С НОВЫМ ГОДОМ", "ПРИВЕТ", "ТИК ТАК", "КАННЫ", "МИР ДОМУ", "ДОМ ГДЕ ТЕПЛО" }
local STRIP = {}                     -- each run of words as columns of shapes, an empty column between letters
for i = 1, #WORDS do
  local cols = {}
  for ch in WORDS[i]:gmatch("[%z\1-\127\194-\244][\128-\191]*") do
    local g = FONT[ch]
    if g then
      if #cols > 0 then cols[#cols + 1] = { REST, REST, REST } end
      for x = 1, #g do
        local c = g[x]
        cols[#cols + 1] = { SHAPE[c:sub(1, 1)], SHAPE[c:sub(2, 2)], SHAPE[c:sub(3, 3)] }
      end
    end
  end
  STRIP[i] = cols
end
local STEP = 0.42                    -- seconds for the words to move one clock to the left

-- Pictures drawn with the hands, 8 clocks across and 3 down, row after row.
local ART = {
  { "  r7r7  ", "  hLJg  ", "   bp   " },                     -- a heart
  { "r------7", "|>----<|", "L------J" },                     -- a frame
  { "/\\/\\/\\/\\", "\\/\\/\\/\\/", "/\\/\\/\\/\\" },   -- a lattice of diamonds
  { "   r----", " r-J    ", "-J      " },                     -- stairs
  { "r7r7r7r7", "LJLJLJLJ", ">------<" },                     -- four windows over a sill
  { "r7r7r7r7", "|LJLJLJ|", "L------J" },                     -- a castle wall
  { "--------", "/\\/\\/\\/\\", "--------" },             -- mountains between two lines
  { ">------K", ">------K", ">------K" },                     -- three arrows
}
local PIC = {}
for i = 1, #ART do
  local rows = {}
  for r = 1, 3 do
    local line = {}
    for c = 1, COLS do line[c] = SHAPE[ART[i][r]:sub(c, c)] end
    rows[r] = line
  end
  PIC[i] = rows
end
local function kshape(digit, row, cx)
  local i = row * 2 + cx + 1
  return SHAPE[K[digit]:sub(i, i)]
end

-- The dials: every clock has a dark grey face with a lighter rim, so that the wall is seen to be made of
-- clocks with hands, and a brighter mark at each quarter. They stand still, so they are painted once and
-- kept in slot 1.
px.clear(0, 0, 0)
for row = 0, ROWS - 1 do
  for col = 0, COLS - 1 do
    local x, y = X0 + col * CELL, Y0 + row * CELL
    for j = 0, CELL - 1 do
      for i = 0, CELL - 1 do
        local d = sqrt((i - MID) ^ 2 + (j - MID) ^ 2)
        if d >= 6.9 and d < 7.9 then px.pixel(x + i, y + j, 52, 54, 62)          -- the rim
        elseif d < 6.9 then px.pixel(x + i, y + j, 26, 27, 32) end                -- the face
      end
    end
    for q = 0, 3 do
      local a = q * math.pi / 2
      px.pixel(x + floor(MID + cos(a) * 7.5 + 0.5), y + floor(MID - sin(a) * 7.5 + 0.5), 74, 77, 86)
    end
  end
end
px.save(1)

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
  return n.hour, n.min, n.sec + frac
end

-- A hand two pixels thick: two lines side by side, a pixel apart across the hand's own direction.
local function hand(x, y, a, v)
  local dx, dy = cos(a), -sin(a)
  local cx, cy = x + MID, y + MID
  local ex, ey = cx + dx * HAND, cy + dy * HAND
  local r, g, b = floor(255 * v), floor(245 * v), floor(225 * v)
  for s = -0.5, 0.5 do
    local x1, y1, x2, y2
    if abs(dx) >= abs(dy) then x1, y1, x2, y2 = cx, cy + s, ex, ey + s else x1, y1, x2, y2 = cx + s, cy, ex + s, ey end
    x1, y1, x2, y2 = floor(x1 + 0.5), floor(y1 + 0.5), floor(x2 + 0.5), floor(y2 + 0.5)
    x2 = x2 < x and x or (x2 > x + CELL - 1 and x + CELL - 1 or x2)        -- a hand stays inside its own cell
    y2 = y2 < y and y or (y2 > y + CELL - 1 and y + CELL - 1 or y2)
    px.line(x1, y1, x2, y2, r, g, b)
  end
end

function draw()
  local hh, mm, second = clock()
  local T = hh * 60 + mm
  local Tm, Th = (T + 1439) % 1440, (T + 1380) % 1440          -- the minute before, the hour before
  px.restore(1)

  -- the show. At 15 s: words that run across (even minutes) or a picture (odd minutes). At 45 s: one of twelve
  -- figures that move. So no two minutes running show the same.
  local late = second >= 45.0
  local st = late and (second - 45.0) or (second - 15.0)
  local show = st >= 0
  local kind, m, lasts = 3, mm % 12, 8.0
  local strip, pic, off, f = nil, nil, 0, 0.0
  if not late then
    if mm % 2 == 0 then
      kind, strip = 2, STRIP[(mm // 2) % #STRIP + 1]
      local tt = max(st - 1.2, 0.0) / STEP
      off = floor(tt)
      f = smooth(0.12, 0.88, fract(tt))
      lasts = 1.2 + (#strip + COLS) * STEP
    else
      kind, pic, lasts = 1, PIC[(mm // 2) % #PIC + 1], 9.0
    end
  end

  for row = 0, ROWS - 1 do
    for col = 0, COLS - 1 do
      -- the time's own pose, turning from the minute before
      local slot, cx = col // 2, col % 2
      local dc, dp
      if slot == 0 then dc, dp = hh // 10, (Th // 60) // 10
      elseif slot == 1 then dc, dp = hh % 10, (Th // 60) % 10
      elseif slot == 2 then dc, dp = mm // 10, (Tm % 60) // 10
      else dc, dp = mm % 10, (Tm % 60) % 10 end
      local kc, kp = kshape(dc, row, cx), kshape(dp, row, cx)
      local since = slot < 2 and (mm * 60 + second) or second
      local e = clamp01((since - 0.20 * col - 0.40 * row) / 6.0)          -- six seconds, the wall answering from the upper left
      e = e * e * (3 - 2 * e)
      local turn = dc ~= dp and 4.0 or 0.0                                -- a digit that changes goes a whole turn round
      local a1 = kp[1] + e * ((kc[1] - kp[1] + 8.0) % 4.0 + turn)         -- one hand anticlockwise,
      local a2 = kp[2] - e * ((kp[2] - kc[2] + 8.0) % 4.0 + turn)         -- the other clockwise
      -- a clock that is no part of its digit rests, both hands down-left. Its hands are as bright as any:
      -- these are mechanical clocks, and a clock's hands do not fade
      local v = 1.0

      if show then
        local s1, s2
        local fc, fr = col, row
        local round = atan(1.0 - fr, fc - 3.5) / QUARTER
        if kind == 1 then                                                 -- a picture, a whole turn on the way there
          local sh = pic[row + 1][col + 1]
          s1, s2 = sh[1] + 4.0, sh[2] - 4.0
        elseif kind == 2 then                                             -- words: between the strip here and one clock on
          local i = off + col - COLS + 2
          local ca, cb = strip[i], strip[i + 1]
          ca, cb = ca and ca[row + 1] or REST, cb and cb[row + 1] or REST
          s1 = ca[1] + f * ((cb[1] - ca[1] + 8.0) % 4.0)
          s2 = ca[2] - f * ((ca[2] - cb[2] + 8.0) % 4.0)
        elseif m == 0 then s1 = 0.85 * sin(fc * 0.9 - st * 1.5 + fr * 0.5); s2 = s1 + 2.0                          -- a wave running along
        elseif m == 1 then s1 = round + 1.0 + st * 0.35; s2 = s1 + 2.0                                         -- a whirl round the middle
        elseif m == 2 then s1 = (((fc + fr) % 2 < 0.5) and 1.0 or -1.0) * st * 0.55 + (fc % 2) * 2.0; s2 = s1 + 1.0   -- corners, each against its neighbour
        elseif m == 3 then s1 = 0.9 * sin(sqrt((fc - 3.5) ^ 2 + ((fr - 1.0) * 1.3) ^ 2) * 1.5 - st * 1.8); s2 = s1 + 2.0  -- rings from the middle
        elseif m == 4 then s1 = 1.0 + st * 0.5 + fr * 0.25; s2 = 1.0 - st * 0.5 - fr * 0.25                    -- scissors, all together
        elseif m == 5 then s1 = round + 0.55 * sin(st * 1.5); s2 = round - 0.55 * sin(st * 1.5)                -- wings beating
        elseif m == 6 then s1 = 1.0 + 2.0 * smooth(0.0, 1.0, fract(st * 0.45 - (fc + fr) * 0.10)); s2 = s1 + 2.0     -- bars falling over in a row
        elseif m == 7 then s1 = 1.0 + 0.7 * sin(st * 1.4 - fc * 0.8); s2 = s1 + 2.0                            -- rain in a gust
        elseif m == 8 then                                                 -- every clock tells the time, an hour on with each column
          s1 = 1.0 - (mm * 6.0 + second * 0.1) / 90.0
          s2 = 1.0 - (((hh + col) % 12) * 30.0 + mm * 0.5) / 90.0
        elseif m == 9 then                                                 -- all hands follow a point that wanders over the wall
          s1 = atan(fr - (1.0 + 0.9 * sin(st * 1.7)), (3.5 + 3.2 * sin(st * 0.9)) - fc) / QUARTER
          s2 = s1 + 0.18
        elseif m == 10 then                                                -- a lattice of diamonds that breathes
          local open = 0.5 * sin(st * 1.6)
          if (fc + fr) % 2 == 0 then s1, s2 = 0.5 + open, 2.5 - open else s1, s2 = 1.5 - open, 3.5 + open end
        else s1 = st * (0.25 + 0.12 * fc) * ((fr % 2 == 0) and 1.0 or -1.0); s2 = s1 + 2.0 end                 -- propellers, faster to the right
        local wave = 0.09 * col + 0.14 * row                               -- the wall answers from the upper left
        local k = smooth(0.0, 1.0, clamp01((st - wave) / 2.4)) * (1.0 - smooth(0.0, 1.0, clamp01((st - lasts - wave) / 2.4)))
        a1 = a1 + (s1 - a1) * k
        a2 = a2 + (s2 - a2) * k
      end

      local x, y = X0 + col * CELL, Y0 + row * CELL
      hand(x, y, a1 * QUARTER, v)
      hand(x, y, a2 * QUARTER, v)
    end
  end
end

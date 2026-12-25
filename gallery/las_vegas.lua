-- @upload-only
-- LAS VEGAS - a one-armed bandit whose four reels are the clock
-- @name.en Las Vegas
-- @name.ru Лас-Вегас
-- @about.en A one-armed bandit under a neon LAS VEGAS sign. The four reels show the time. Just before
-- @about.en each new minute the lever comes down by itself, the reels spin and stop one after another
-- @about.en on the new time, and coins pour out. Twice a minute the lever turns up the date, then the
-- @about.en year, for a few seconds.
-- @about.ru Однорукий бандит под неоновой вывеской LAS VEGAS. Четыре барабана показывают время. Перед
-- @about.ru каждой новой минутой рычаг опускается сам, барабаны крутятся и по очереди встают на новое
-- @about.ru время, а сверху сыплются монеты. Дважды в минуту рычаг на несколько секунд выкручивает
-- @about.ru дату, а потом год.
-- @control.en knob press: A bonus spin: cherries, sevens, bells and BAR; then the time comes back.
-- @control.ru knob press: Бонусная игра: вишни, семёрки, колокольчики и BAR, потом возвращается время.
-- @function.en Time on the reels, 24-hour
-- @function.en At :14 the date on the reels (day.month), at :34 the year
-- @function.en Day of the week and date below, a lamp for every 5 seconds
-- @function.en On the hour and when hours equal minutes: JACKPOT
-- @function.ru Время на барабанах, 24 часа
-- @function.ru В :14 на барабанах дата (день.месяц), в :34 год
-- @function.ru Внизу день недели и дата, лампочка на каждые 5 секунд
-- @function.ru Ровно в час и когда часы равны минутам: JACKPOT
--
-- The reels are a function of the clock, not of the frames drawn: every panel
-- pulls the lever at the same moment and stops on the same symbols. Digits and
-- symbols are drawn once at load, cut out with px.grab and stamped after that.

PERIOD = 60
FPS = 20

local floor, min, max, abs = math.floor, math.min, math.max, math.abs
local sin, cos, pi = math.sin, math.cos, math.pi

-- ---------------------------------------------------------------- layout
local RX = {6, 30, 60, 84}                 -- left edge of each reel
local RW = 22
local WY, WH = 16, 34                      -- the window: rows 16..49
local CY = WY + WH // 2                    -- the pay line
local PITCH = 30                           -- one symbol to the next

-- ------------------------------------------------- digits, 8 x 11, smoothed
local GLYPH = {
  [0] = {".######.","########","###..###","###..###","###..###","###..###","###..###","###..###","###..###","########",".######."},
  {"...###..","..####..",".#####..","...###..","...###..","...###..","...###..","...###..","...###..",".#######",".#######"},
  {".######.","########","###..###",".....###","....####","...####.","..####..",".####...","####....","########","########"},
  {".######.","########","###..###",".....###","...####.","...#####",".....###",".....###","###..###","########",".######."},
  {"....####","...#####","..######",".###.###","###..###","###..###","########","########",".....###",".....###",".....###"},
  {"########","########","###.....","###.....","#######.","########",".....###",".....###","###..###","########",".######."},
  {".######.","########","###..###","###.....","#######.","########","###..###","###..###","###..###","########",".######."},
  {"########","########","###..###",".....###","....###.","....###.","...###..","...###..","..###...","..###...","..###..."},
  {".######.","########","###..###","###..###",".######.","########","###..###","###..###","###..###","########",".######."},
  {".######.","########","###..###","###..###","###..###","########",".#######",".....###","###..###","########",".######."},
}

-- Scale2x: each pixel becomes four, and the corners of a diagonal are filled.
local function smooth(g)
  local h, w = #g, #g[1]
  local function at(x, y)
    if x < 1 or y < 1 or x > w or y > h then return false end
    return g[y]:sub(x, x) == "#"
  end
  local out = {}
  for y = 1, h do
    local a, b = {}, {}
    for x = 1, w do
      local e, u, l, r, d = at(x, y), at(x, y - 1), at(x - 1, y), at(x + 1, y), at(x, y + 1)
      local p, q, s, t = e, e, e, e
      if u ~= d and l ~= r then
        if l == u then p = l end
        if u == r then q = r end
        if l == d then s = l end
        if d == r then t = r end
      end
      a[2 * x - 1], a[2 * x], b[2 * x - 1], b[2 * x] = p, q, s, t
    end
    out[2 * y - 1], out[2 * y] = a, b
  end
  return out
end

-- A sprite and where its corner sits from the middle of its cell.
local SPR = {}
local function cut(i)
  local s, dx, dy = px.grab(32, 16, 32, 32)
  SPR[i] = {s, dx - 16, dy - 16}
end

local function stamp_digit(n, x0, y0)
  local g = smooth(GLYPH[n])
  local h, w = #g, #g[1]
  -- a dark edge to the right and below first, then the red face, lighter toward the top
  for y = 1, h do
    for x = 1, w do
      if g[y][x] then px.rect(x0 + x - 1, y0 + y - 1, 2, 2, 90, 0, 14, true) end
    end
  end
  for y = 1, h do
    local k = (y - 1) / (h - 1)
    for x = 1, w do
      if g[y][x] then
        px.pixel(x0 + x - 1, y0 + y - 1, floor(245 - 65 * k), floor(28 * (1 - k)), floor(36 - 16 * k))
      end
    end
  end
end

-- The symbols, round the middle (48, 32) of the cut-out box.
local function cherry()
  px.line(43, 37, 50, 23, 30, 120, 30); px.line(44, 37, 51, 23, 30, 120, 30)
  px.line(53, 38, 50, 23, 30, 120, 30); px.line(54, 38, 51, 23, 30, 120, 30)
  px.circle(54, 24, 2, 40, 170, 40, true); px.rect(50, 22, 6, 3, 40, 170, 40, true)
  px.circle(43, 37, 5, 110, 0, 16, true); px.circle(43, 37, 4, 225, 10, 35, true)
  px.circle(54, 38, 5, 110, 0, 16, true); px.circle(54, 38, 4, 225, 10, 35, true)
  px.rect(41, 34, 2, 2, 255, 190, 190, true); px.rect(52, 35, 2, 2, 255, 190, 190, true)
end
local function bell()
  px.circle(48, 28, 6, 150, 85, 0, true); px.rect(42, 28, 13, 9, 150, 85, 0, true)
  px.rect(39, 36, 19, 4, 150, 85, 0, true)
  px.circle(48, 28, 5, 255, 190, 20, true); px.rect(43, 28, 11, 9, 255, 190, 20, true)
  px.rect(40, 37, 17, 2, 255, 215, 70, true)
  px.rect(47, 20, 3, 3, 150, 85, 0, true)
  px.circle(48, 41, 2, 180, 60, 10, true)
  px.line(45, 26, 45, 34, 255, 245, 190); px.line(46, 25, 46, 34, 255, 235, 150)
end
local function lemon()
  for i = -9, 9 do
    local h = floor(7 * math.sqrt(max(0, 1 - (i / 9.5) ^ 2)) + 0.5)
    px.line(48 + i, 32 - h, 48 + i, 32 + h, 170, 120, 0)
    if h > 1 then px.line(48 + i, 33 - h, 48 + i, 31 + h, 255, 222, 30) end
  end
  px.rect(38, 31, 2, 3, 170, 120, 0, true); px.rect(57, 31, 2, 3, 170, 120, 0, true)
  px.line(43, 28, 47, 27, 255, 255, 200); px.line(42, 29, 45, 28, 255, 255, 200)
end
local function diamond()
  for y = 0, 17 do
    local w = y < 5 and 5 + y or floor(9 * (17 - y) / 12 + 0.5)
    px.line(48 - w, 23 + y, 48 + w, 23 + y, 0, 80, 170)
    if w > 1 then px.line(49 - w, 23 + y, 47 + w, 23 + y, 40, 180, 255) end
  end
  px.line(40, 28, 56, 28, 190, 240, 255)
  px.line(44, 28, 48, 39, 150, 225, 255); px.line(52, 28, 48, 39, 0, 120, 220)
  px.line(44, 24, 46, 27, 230, 250, 255)
end
local function bar()
  px.rect(38, 25, 21, 15, 20, 10, 40, true)
  px.rect(38, 25, 21, 15, 230, 170, 30, false)
  px.text(40, 29, "BAR", 255, 235, 150, "5x7")
end

local CHERRY, SEVEN, BELL, LEMON, DIAMOND, BAR = 10, 7, 11, 12, 13, 14
for n = 0, 9 do px.clear(0, 0, 0); stamp_digit(n, 40, 21); cut(n) end
for i, f in ipairs({cherry, bell, lemon, diamond, bar}) do px.clear(0, 0, 0); f(); cut(9 + i) end
local PRIZES = {CHERRY, SEVEN, BELL, LEMON, DIAMOND, BAR}

-- ----------------------------------------------------- the cabinet, once
local function cabinet()
  px.clear(0, 0, 0)
  px.rect(0, 0, 112, 3, 5, 1, 8, true)            -- not black: black would let the reels through
  -- body: deep red, lighter in the middle like a lacquered curve
  for x = 1, 110 do
    local k = 1 - abs(x - 55) / 75
    px.line(x, 2, x, 63, floor(46 + 74 * k), floor(2 + 4 * k), floor(16 + 18 * k))
  end
  px.rect(0, 14, 112, 1, 200, 140, 30, true)
  px.rect(0, 51, 112, 1, 200, 140, 30, true)
  -- the sign
  px.rect(1, 1, 110, 12, 14, 2, 30, true)
  -- the window with its gold rim
  px.rect(3, WY - 1, 106, WH + 2, 235, 175, 50, false)
  px.rect(4, WY, 104, WH, 60, 30, 8, true)
  for i = 1, 4 do px.rect(RX[i], WY, RW, WH, 238, 220, 180, true) end
  -- the coin display
  px.rect(3, 53, 106, 9, 210, 150, 40, false)
  px.rect(4, 54, 104, 7, 12, 2, 4, true)
  -- the lever's housing
  px.rect(111, 32, 5, 14, 90, 92, 104, true)
  px.line(111, 32, 111, 45, 170, 172, 186)
  px.rect(112, 37, 4, 4, 40, 40, 50, true)
end
cabinet()
px.save(1)
-- What hides a symbol rolling out of the window: the cabinet above and below.
local TOP, TX, TY = px.grab(0, 0, 112, WY)
local LOW, LX, LY = px.grab(0, WY + WH, 112, 64 - WY - WH)

-- ------------------------------------------------------------- the lamps
local LAMPS = {}
for x = 1, 109, 4 do LAMPS[#LAMPS + 1] = {x, 0} end
for y = 4, 12, 4 do LAMPS[#LAMPS + 1] = {111, y} end
for x = 107, 3, -4 do LAMPS[#LAMPS + 1] = {x, 13} end
for y = 12, 4, -4 do LAMPS[#LAMPS + 1] = {0, y} end

-- ---------------------------------------------------------- small helpers
local function hash(a, b)
  local v = (a * 374761393 + b * 668265263) & 0xffffffff
  v = ((v ~ (v >> 13)) * 1274126177) & 0xffffffff
  return (v ~ (v >> 16)) & 0x7fffffff
end
local function clamp01(v) return v < 0 and 0 or (v > 1 and 1 or v) end

local DAYS = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"}
local MONTHS = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"}
local function date_of(n)                             -- day of the week 0..6, day, month
  local y, d = n.year, n.yday
  local z = y - 1
  local wd = (z * 365 + z // 4 - z // 100 + z // 400 + d + 1) % 7      -- 1 Jan of year 1: Monday
  local leap = (y % 4 == 0 and y % 100 ~= 0) or y % 400 == 0
  local len = {31, leap and 29 or 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}
  local m = 1
  while m < 12 and d >= len[m] do d = d - len[m]; m = m + 1 end
  return wd, d + 1, m
end

local function digits(m)
  m = m % 1440
  local h, mi = m // 60, m % 60
  return {h // 10, h % 10, mi // 10, mi % 10}
end

-- What the lever turns up inside the minute: the date, then the year.
local SHOW = {{at = 14, sign = "DATE"}, {at = 34, sign = "YEAR"}}
local SSTOP, SBACK, SEND, SLEN = {1.9, 2.2, 2.5, 2.9}, 7.0, {8.1, 8.3, 8.5, 8.8}, 9
local function show_digits(k, n)
  if k == 1 then
    local _, d, m = date_of(n)
    return {d // 10, d % 10, m // 10, m % 10}
  end
  local y = n.year % 10000
  return {y // 1000, y // 100 % 10, y // 10 % 10, y % 10}
end

-- How far a reel has turned, in symbols, u from 0 to 1: away fast, slowing,
-- a little past the stop, and back onto it with a click.
local OVER = 0.17
local function travel(u, n)
  if u <= 0 then return 0 end
  if u >= 1 then return n end
  if u < 0.9 then
    local v = 1 - u / 0.9
    return (n + OVER) * (1 - v * v)
  end
  return n + OVER * (1 - (u - 0.9) / 0.1)
end

-- One reel: n symbols go by from `a` to `b`, the ones between are the drum's.
local function reel(i, a, b, u, n, seed)
  local pos = travel(u, n)
  local x = RX[i] + RW // 2
  if u <= 0 or u >= 1 then
    local s = SPR[u <= 0 and a or b]
    px.blit(s[1], x + s[2], CY + s[3])
    return false
  end
  local speed = (travel(u + 0.01, n) - pos) * 100 / n              -- 2 at the start, 0 at the stop
  local ghost = clamp01(speed - 0.5) * 0.75
  local k0 = floor(pos)
  for k = k0 - 1, k0 + 2 do
    if k >= 0 and k <= n + 1 then
      local id
      if k == 0 then id = a elseif k == n then id = b else
        local h = hash(seed + i * 57, k)
        id = h % 3 == 0 and (h // 7) % 10 or PRIZES[1 + (h // 7) % 6]
      end
      local s = SPR[id]
      local y = floor(CY + (pos - k) * PITCH + 0.5)
      if y > WY - 16 and y < WY + WH + 16 then
        if ghost > 0.05 then
          -- the trail of a symbol moving down: paler copies above it
          px.blit(s[1], x + s[2], y + s[3] - 8, false, 1, 238, 220, 180, 0.82)
          px.blit(s[1], x + s[2], y + s[3] - 4, false, 1, 238, 220, 180, 0.65)
        end
        px.blit(s[1], x + s[2], y + s[3], false, 1, 238, 220, 180, ghost * 0.6)
      end
    end
  end
  return true
end

-- The arm: q is 0 at rest, 1 pulled right down.
local function lever(q)
  local a = q * 2.1
  local bx, by = 119 + floor(3 * sin(a) + 0.5), floor(39 - 21 * cos(a) + 0.5)
  px.line(114, 38, bx, by, 215, 218, 230)
  px.line(115, 38, bx + 1, by, 130, 132, 148)
  px.line(114, 39, bx, by + 1, 130, 132, 148)
  px.circle(bx, by, 4, 120, 0, 12, true)
  px.circle(bx, by, 3, 240, 16, 30, true)
  px.rect(bx - 2, by - 2, 2, 2, 255, 200, 200, true)
end
local function pull(t)          -- t seconds from the hand taking the lever
  if t <= 0 or t >= 1.2 then return 0 end
  if t < 0.5 then local u = t / 0.5; return u * u * (3 - 2 * u) end
  if t < 0.6 then return 1 end
  local u = (t - 0.6) / 0.6
  return (1 - u) * (1 - u)
end

-- Coins: each one's fall is a function of the time since the win.
local COINW = {3, 2, 1, 0, 1, 2}
local function coins(t, seed, count)
  for i = 1, count do
    local h = hash(seed, i)
    local u = t - (h % 100) / 100 * 2.2
    if u > 0 then
      local x = 6 + (h // 128) % 100 + (((h // 16384) % 21) - 10) * u * 0.6
      local y = -5 + 14 * u + 58 * u * u
      if y > 58 then                                                -- one bounce off the tray
        local tb = (math.sqrt(14 * 14 + 4 * 58 * 63) - 14) / (2 * 58)
        local v = u - tb
        y = 58 - 42 * v + 90 * v * v
      end
      if y < 66 then
        local w = COINW[1 + floor(u * 14 + i) % 6]
        local cx, cy = floor(x), floor(y)
        px.rect(cx - w, cy - 2, 2 * w + 1, 5, 150, 90, 0, true)
        px.rect(cx - w, cy - 1, 2 * w + 1, 3, 255, 200, 30, true)
        if w > 1 then
          px.line(cx - w + 1, cy - 3, cx + w - 1, cy - 3, 255, 225, 90)
          px.line(cx - w + 1, cy + 3, cx + w - 1, cy + 3, 150, 90, 0)
          px.pixel(cx, cy, 150, 90, 0)
        end
      end
    end
  end
end

-- ------------------------------------------------------------- the frame
local START, STOPS = -3.4, {0, 0.5, 1.0, 1.7}       -- seconds round the minute
local TURNS = {12, 14, 16, 19}
local BSTOP = {2.3, 2.8, 3.3, 4.0}                  -- a bonus spin, from the press
local BACK, BEND = 6.6, {7.6, 7.8, 8.0, 8.2}
local presses, waiting, bonus, bseed, last = px.button(), false, nil, 0, nil
local skip = nil                                    -- a showing a bonus spin ran into: left out whole

local function bonus_symbols(seed)
  local h = hash(seed, 5)
  local s = PRIZES[1 + h % 6]
  local r = {s, s, s, s}
  if h // 8 % 3 > 0 then                             -- two times in three no four of a kind
    for i = 1, 4 do r[i] = PRIZES[1 + hash(seed, 10 + i) % 6] end
  end
  return r, r[1] == r[2] and r[2] == r[3] and r[3] == r[4]
end

function draw()
  local n = px.now()
  local s = px.t() * 60
  local dt = last and (s - last) % 60 or 0
  if dt > 5 then dt = 0 end
  last = s
  local c = s >= 30 and s - 60 or s                  -- -30..30, 0 on the minute
  local now = n.hour * 60 + n.min

  local show = nil
  for k = 1, #SHOW do
    if s >= SHOW[k].at and s < SHOW[k].at + SLEN then show = k end
  end
  if show ~= skip then skip = nil end

  -- the button
  local p = px.button()
  if p ~= presses then presses = p; waiting = true end
  if bonus then
    bonus = bonus + dt
    if bonus > 8.6 then bonus = nil end
  elseif waiting and (not show or skip) and (c > 6 or c < -13) then
    waiting, bonus, bseed = false, 0, now * 31 + p
  end
  if bonus and show then skip = show end
  if skip then show = nil end

  px.restore(1)

  -- the reels
  local spinning, win, big, arm = false, nil, false, 0
  if bonus then
    local got, four = bonus_symbols(bseed)
    local t = digits(now)
    arm = pull(bonus)
    for i = 1, 4 do
      local r
      if bonus < BACK then
        r = reel(i, t[i], got[i], (bonus - 0.4) / (BSTOP[i] - 0.4), TURNS[i] - 2, bseed)
      else
        r = reel(i, got[i], t[i], (bonus - BACK) / (BEND[i] - BACK), 4 + i, bseed + 9)
      end
      spinning = spinning or r
    end
    if four and bonus > BSTOP[4] then win, big = bonus - BSTOP[4], true end
  elseif show then
    local w = s - SHOW[show].at
    local t, d = digits(now), show_digits(show, n)
    arm = pull(w < SBACK and w or w - SBACK + 0.4)
    for i = 1, 4 do
      local r
      if w < SBACK then
        r = reel(i, t[i], d[i], (w - 0.4) / (SSTOP[i] - 0.4), 6 + 2 * i, now * 7 + show)
      else
        r = reel(i, d[i], t[i], (w - SBACK) / (SEND[i] - SBACK), 4 + i, now * 7 + show + 3)
      end
      spinning = spinning or r
    end
    -- the sign and the dot change with the reels, not before them
    if w < 1.4 or w > 8.1 then show = nil end
  elseif c > START - 0.6 and c < 8 then
    -- the minute this turn lands on, whichever side of it the clock reads
    local to = n.sec >= 30 and now + 1 or now
    local a, b = digits(to - 1), digits(to)
    arm = pull(c - START + 0.5)
    for i = 1, 4 do
      local r = reel(i, a[i], b[i], (c - START) / (STOPS[i] - START), TURNS[i], to)
      spinning = spinning or r
    end
    local h, m = (to % 1440) // 60, to % 60
    if c > STOPS[4] then win, big = c - STOPS[4], (m == 0 or h == m) end
  else
    local t = digits(now)
    for i = 1, 4 do reel(i, t[i], t[i], 0, 1, 0) end
  end

  -- the drums curve away from the glass
  for i = 0, 6 do
    local a = 0.66 * (1 - i / 7) ^ 1.6
    px.fade(a, 20, 6, 0, 4, WY + i, 104, 1)
    px.fade(a, 20, 6, 0, 4, WY + WH - 1 - i, 104, 1)
  end
  if spinning then
    px.blit(TOP, TX, TY)
    px.blit(LOW, LX, WY + WH + LY)
  end

  -- the colon: two lamps between the reels, once a second
  local on = s % 1 < 0.5
  -- (a date has one dot, low and steady; a year has none)
  for _, y in ipairs(show == 1 and {CY + 8} or show and {} or {CY - 7, CY + 5}) do
    if show then on = true end
    px.rect(54, y - 1, 4, 4, 110, 60, 0, true)
    px.rect(54, y, 4, 2, on and 255 or 140, on and 210 or 70, on and 60 or 0, true)
    px.rect(55, y - 1, 2, 4, on and 255 or 140, on and 210 or 70, on and 60 or 0, true)
  end
  -- the pay line's arrows
  px.pixel(4, CY - 1, 255, 60, 60); px.rect(4, CY, 2, 1, 255, 60, 60, true); px.pixel(4, CY + 1, 255, 60, 60)
  px.pixel(107, CY - 1, 255, 60, 60); px.rect(106, CY, 2, 1, 255, 60, 60, true); px.pixel(107, CY + 1, 255, 60, 60)

  -- the lamps round the sign: a slow chase, a fast one in a spin, all at a win
  local celebrate = win and win < (big and 6 or 3.6)
  local step = floor(s * (spinning and 14 or 5))
  for i = 1, #LAMPS do
    local l = LAMPS[i]
    local lit
    if celebrate then lit = (floor(s * 6) + i) % 2 == 0 else lit = (i - step) % 4 < 2 end
    if lit then px.pixel(l[1], l[2], 255, 225, 120); px.pixel(l[1] + (l[1] < 111 and 1 or 0), l[2], 255, 190, 60)
    else px.pixel(l[1], l[2], 120, 50, 0) end
  end

  -- the sign
  if celebrate then
    local txt = big and "JACKPOT!" or "WINNER!"
    if floor(s * 5) % 3 ~= 0 then
      px.text(56 - px.width(txt, "5x7") // 2, 3, txt, 255, 225, 40, "5x7")
    end
  else
    local txt = show and SHOW[show].sign or "LAS VEGAS"
    local x = 56 - px.width(txt, "5x7") // 2
    local sweep = (s * 9) % 40
    for i = 1, #txt do
      local k = clamp01(1 - abs(i * 2 - sweep) / 4)
      local r, g, b = 255, floor(30 + 200 * k), floor(130 + 110 * k)
      if show then r, g, b = 255, floor(170 + 80 * k), floor(30 + 150 * k)
      elseif i > 3 then r, g, b = floor(20 + 220 * k), floor(200 + 55 * k), 255 end
      px.text(x, 3, txt:sub(i, i), r, g, b, "5x7")
      x = x + 6
    end
  end

  -- the display: the date, and a lamp for every five seconds
  local wd, day, mon = date_of(n)
  px.text(7, 53, DAYS[wd + 1] .. " " .. day .. " " .. MONTHS[mon], 255, 70, 30)
  for i = 0, 11 do
    local x = 57 + i * 4
    if s >= i * 5 then px.rect(x, 56, 3, 3, 40 + i * 19, 230 - i * 12, 40, true)
    else px.rect(x, 56, 3, 3, 44, 18, 10, true) end
  end

  lever(arm)
  if win and win < 5 then coins(win, bonus and bseed or now, big and 34 or 14) end
end

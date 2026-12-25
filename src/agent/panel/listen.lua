-- The agent's page is open somewhere: what is typed there appears here, letter by letter.
-- The firmware keeps the global INPUT up to date: its first letter is the page's state (p a PIN is wanted,
-- k a key is wanted, q a question), the rest is the question, or one star for each hidden character.
PERIOD, FPS = 12, 20
INPUT = INPUT or "q"
local S, C, F, pi, max, min = math.sin, math.cos, math.floor, math.pi, math.max, math.min
local TAU = 2 * pi
local HINTS = { "Что летит надо мной?", "Нарисуй маяк в шторм", "Какой сегодня воздух?", "Почему небо синее?" }
local COLS, ROWS, LH = 21, 5, 9

local L = px.layer()
px.field(L, { { "sin", TAU * 2 / 128, TAU / 64, 0, .28 }, { "sin", -TAU * 3 / 128, TAU * 2 / 64, 1, .24 }, { "sin", TAU * 5 / 128, -TAU / 64, 2, .16 } })
local night = px.palette{ { 0, 2, 1, 8 }, { 128, 7, 3, 24 }, { 200, 20, 8, 52 }, { 255, 34, 16, 78 } }

local function letters(s)
  local t = {}
  for ch in s:gmatch("[%z\1-\127\194-\244][\128-\191]*") do t[#t + 1] = ch end
  return t
end
-- by words where they fit, by letters where they do not; every letter keeps its place in the text
local seen, rows, count, born = nil, {}, 0, {}
local function wrap(s)
  local t = letters(s)
  rows, count = { {} }, #t
  local i = 1
  while i <= #t do
    local j = i
    while j <= #t and t[j] ~= " " do j = j + 1 end
    if #rows[#rows] > 0 and #rows[#rows] + j - i > COLS then rows[#rows + 1] = {} end
    for k = i, min(j, #t) do
      if #rows[#rows] >= COLS then rows[#rows + 1] = {} end
      if t[k] ~= " " or #rows[#rows] > 0 then rows[#rows][#rows[#rows] + 1] = { t[k], k } end
    end
    i = j + 1
  end
end
local frame = 0
local function title(s, t)
  for i, ch in ipairs(letters(s)) do
    local k = .5 + .5 * S(TAU * (2 * t - i * .07))
    px.text(8 + 6 * i, 2, ch, 255, F(176 + 60 * k), F(90 + 150 * k), "5x7")
  end
end
local function hidden(n, what, t)
  px.text(64 - px.width(what, "5x7") // 2, 18, what, 205, 190, 245, "5x7")
  local m = min(n, 14)
  px.rect(14, 32, 100, 17, 60, 40, 110, false)
  px.rect(15, 33, 98, 15, 14, 7, 34, true)
  px.mode("add")
  for i = 1, m do
    local x = 64 + (i - (m + 1) / 2) * 6.8
    px.glow(x, 40, 4.5, 255, 190, 90, .35 + .55 * (.5 + .5 * S(TAU * (3 * t - i * .08))))
    px.rect(F(x) - 1, 39, 3, 3, 255, 226, 160, true)
  end
  px.mode("set")
  if n == 0 and frame % 20 < 11 then px.rect(63, 36, 2, 9, 255, 200, 110, true) end
end

function draw()
  local t = px.t()
  frame = frame + 1
  px.show(L, night, F(30 * S(TAU * t)))
  px.fade(.35, 4, 2, 14, 0, 12, 128, 52)
  -- a little ball in the corner, awake
  px.mode("add")
  px.glow(6, 6, 8, 140, 80, 255, .55 + .3 * S(TAU * 3 * t))
  for i = 0, 2 do local a = TAU * (4 * t + i / 3) px.dot(6 + 3 * C(a), 6 + 3 * S(a), 255, 200, 255, .8) end
  px.mode("set")
  px.circle(6, 6, 5, 150, 130, 230, false)
  px.pixel(4, 3, 255, 255, 255)
  px.line(0, 12, 127, 12, 70, 44, 130)
  local g = F(127 * ((t * 3) % 1))
  px.mode("add") px.line(max(0, g - 12), 12, min(127, g + 12), 12, 120, 90, 60) px.mode("set")

  local state, text = INPUT:sub(1, 1), INPUT:sub(2)
  if state == "p" then title("Доступ", t) return hidden(#text, "Введите PIN", t) end
  if state == "k" then title("Ключ", t) return hidden(#text, "Вставьте ключ", t) end
  title(text == "" and "Спроси меня" or "Слушаю", t)
  if text ~= seen then
    local before = count
    wrap(text)
    if seen == nil then before = count end
    for i = before + 1, count do born[i] = frame end
    seen = text
  end
  if text == "" then                         -- somebody is there but silent: whisper a question
    local at = (t * #HINTS) % 1
    local h = letters(HINTS[F(t * #HINTS) % #HINTS + 1])
    local n = min(#h, F(at * 60))
    local l = at > .86 and (1 - at) / .14 or 1
    local s = table.concat(h, "", 1, n)
    px.text(64 - #h * 3, 34, s, F(130 * l), F(104 * l), F(190 * l), "5x7")
    if frame % 20 < 11 then px.rect(64 - #h * 3 + n * 6, 33, 1, 9, 255, 200, 110, true) end
    return
  end
  local top = max(0, #rows - ROWS)
  for r = 1, min(ROWS, #rows) do
    local row, y = rows[top + r], 16 + (r - 1) * LH
    for c = 1, #row do
      local age = frame - (born[row[c][2]] or -99)
      local k = age < 14 and 1 - age / 14 or 0
      px.text(1 + (c - 1) * 6, y, row[c][1], F(232 + 23 * k), F(222 - 20 * k), F(250 - 130 * k), "5x7")
    end
  end
  local last = min(ROWS, #rows)
  local x, y = 1 + #rows[#rows] * 6, 16 + (last - 1) * LH
  if x > 125 then x = 125 end
  px.mode("add") px.glow(x + 1, y + 4, 8, 255, 180, 80, .35) px.mode("set")
  if frame % 20 < 11 then px.rect(x, y - 1, 1, 9, 255, 210, 120, true) end
end

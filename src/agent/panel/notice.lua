-- A reminder, an alarm or a timer that has run out. D: kind "say", "alarm" or "timer"; at "09:00"; text; late: minutes.
local D={kind="say",at="09:00",text="Выпить таблетку",late=0}--@DATA@
PERIOD, FPS = 8, 20
local F, S, C, TAU = math.floor, math.sin, math.cos, math.pi * 2
local max, min = math.max, math.min
local HUE = ({ say = { 255, 186, 84 }, alarm = { 255, 120, 60 }, timer = { 90, 210, 255 } })[D.kind] or { 255, 186, 84 }

-- the words in lines of w dots, pages of `rows`
local function lines(text, w)
  local out, l = {}, ""
  for word in text:gmatch("%S+") do
    while px.width(word, "5x7") > w do                      -- longer than a line: cut at a letter
      local k = 0
      for ch in word:gmatch("[%z\1-\127\194-\244][\128-\191]*") do local n = k + #ch if px.width(word:sub(1, n), "5x7") > w then break end k = n end
      if l ~= "" then out[#out + 1] = l l = "" end
      out[#out + 1] = word:sub(1, k) word = word:sub(k + 1)
    end
    local t = l == "" and word or l .. " " .. word
    if px.width(t, "5x7") > w then out[#out + 1] = l l = word else l = t end
  end
  if l ~= "" then out[#out + 1] = l end
  return out
end
local TEXT = D.text ~= "" and D.text or D.kind == "alarm" and "Доброе утро!" or D.kind == "timer" and "Время вышло!" or ""
local X = 44
local L = lines(TEXT, 127 - X)
local ROWS = 4
local PAGES = max(1, (#L + ROWS - 1) // ROWS)

local function bell(cx, cy, a, r, g, b)
  local function rot(x, y) return cx + x * C(a) - y * S(a), cy + x * S(a) + y * C(a) end
  for i = 0, 16 do                                           -- the body, a line a row
    local h = i < 4 and 3 + i * 1.2 or i < 13 and 7.5 + (i - 4) * .25 or 9.5 + (i - 12) * 1.1
    local x1, y1 = rot(-h, i) local x2, y2 = rot(h, i)
    local k = .55 + .45 * i / 16
    px.aline(x1, y1, x2, y2, F(r * k), F(g * k), F(b * k))
    local x3, y3 = rot(-h * .45, i) px.dot(x3, y3, 255, 240, 210)
  end
  local x, y = rot(0, 20 + 0) px.circle(F(x + S(-a * 3) * 4), F(y - 1), 2, r, g, b, true)
  local x4, y4 = rot(0, -2) px.circle(F(x4), F(y4), 1, r, g, b, true)
end
local function clock(cx, cy, t)
  px.circle(cx, cy, 14, HUE[1], HUE[2], HUE[3], false)
  px.circle(cx, cy, 13, F(HUE[1] * .4), F(HUE[2] * .4), F(HUE[3] * .4), false)
  px.rect(cx - 2, cy - 18, 5, 2, HUE[1], HUE[2], HUE[3], true)
  local a = TAU * t * 8
  px.aline(cx, cy, cx + 10 * S(a), cy - 10 * C(a), 255, 255, 255)
  px.circle(cx, cy, 1, 255, 255, 255, true)
end
function draw()
  local t = px.t()
  local beat = max(0, S(TAU * t * 4)) ^ 2
  px.clear(4, 3, 12)
  for y = 0, 63 do                                           -- light from where the bell hangs
    local l = max(0, 1 - math.abs(y - 26) / 46) * (.5 + .5 * beat)
    px.line(0, y, 39, y, F(4 + HUE[1] * .16 * l), F(3 + HUE[2] * .12 * l), F(12 + HUE[3] * .1 * l))
  end
  px.mode("add") px.glow(20, 26, 20, HUE[1], HUE[2], HUE[3], .16 + .2 * beat) px.mode("set")
  if D.kind == "timer" then clock(20, 28, t) else bell(20, 16, .42 * S(TAU * t * 4) * (D.kind == "alarm" and 1 or .75), HUE[1], HUE[2], HUE[3]) end
  if D.kind ~= "timer" then                                  -- its ringing
    for i = 1, 2 do local k = beat * (1 - i * .3) if k > .08 then
      for s = -1, 1, 2 do for q = -4, 4 do local a = q * .12 px.dot(20 + s * (13 + 4 * i) * C(a), 25 + (13 + 4 * i) * S(a), F(HUE[1] * k), F(HUE[2] * k), F(HUE[3] * k)) end end
    end end
  end
  px.text(20 - px.width(D.at, "5x7") // 2, D.late > 1 and 47 or 51, D.at, 255, 245, 225, "5x7")
  if D.late > 1 then px.text(20 - px.width("позже", "pico") // 2, 57, "позже", 170, 140, 110, "pico") end
  local page = F(t * PAGES * (PAGES > 2 and 1 or 2)) % PAGES
  local n = min(ROWS, #L - page * ROWS)
  local y = 32 - n * 6 + 1
  for i = 1, n do px.text(X, y + (i - 1) * 12, L[page * ROWS + i], 245, 240, 255, "5x7") end
  if PAGES > 1 then for i = 0, PAGES - 1 do px.rect(X + i * 5, 61, 3, 1, i == page and 255 or 70, i == page and 200 or 60, i == page and 120 or 90, true) end end
end

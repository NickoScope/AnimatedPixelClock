-- The day in three pictures: the sky, the room, the errands. D: day, date; out, lo, hi, sky (0 sun, 1 sun and cloud, 2 cloud, 3 fog,
-- 4 rain, 5 snow, 6 storm), wet (mm by the day's end), rise, set; room, rh, mm, air; n and items {{"09:00","..."}...}. -999: not known.
local D={day="Воскресенье",date="27 декабря",at="08:00",out=-4,lo=-9,hi=-2,sky=5,wet=3,rise="08:04",set="17:01",room=24,rh=45,mm=766,air=92,n=3,items={{"09:00","Выпить таблетку"},{"18:30","Позвонить маме"},{"21:00","Полить цветы"}}}--@DATA@
local PAGES = { "sky" }
if D.room > -999 then PAGES[#PAGES + 1] = "room" end
if D.n > 0 then PAGES[#PAGES + 1] = "todo" end
PERIOD, FPS = 7 * #PAGES, 20
local F, S, C, TAU = math.floor, math.sin, math.cos, math.pi * 2
local max, min = math.max, math.min
local rnd = {} do local s = 7 for i = 1, 60 do s = (s * 1103 + 12345) % 65536 rnd[i] = s / 65536 end end
local function deg(v) return (v > 0 and "+" or "") .. F(v) .. "°" end
local function back(r1, g1, b1, r2, g2, b2) for y = 0, 63 do local k = y / 63 px.line(0, y, 127, y, F(r1 + (r2 - r1) * k), F(g1 + (g2 - g1) * k), F(b1 + (b2 - b1) * k)) end end
local function cloud(x, y, k) for _, p in ipairs{ { -9, 2, 5 }, { -2, -2, 7 }, { 7, 1, 6 }, { 0, 4, 6 } } do px.circle(F(x + p[1]), F(y + p[2]), p[3], F(200 * k), F(210 * k), F(230 * k), true) end end
local show = {}
function show.sky(t)
  local wet = D.sky >= 4
  if wet or D.sky == 3 then back(10, 14, 34, 26, 34, 58) elseif D.sky == 2 then back(14, 26, 60, 44, 62, 96) else back(8, 28, 84, 60, 96, 140) end
  local x, y = 28, 32
  if D.sky <= 1 then
    px.mode("add") px.glow(x, y, 20, 255, 190, 80, .5 + .1 * S(TAU * t)) px.mode("set")
    for i = 0, 11 do local a = TAU * (i / 12 + t * .25) px.aline(x + 13 * C(a), y + 13 * S(a), x + 17 * C(a), y + 17 * S(a), 255, 200, 90) end
    px.circle(x, y, 10, 255, 214, 96, true)
  end
  if D.sky >= 1 and D.sky ~= 3 then cloud(x + (D.sky == 1 and 5 or 0) + 2 * S(TAU * t), D.sky == 1 and y + 6 or y - 6, wet and .62 or .95) end
  if D.sky == 3 then for i = 0, 5 do px.rect(F(8 + 5 * S(TAU * (t + i * .17))), 20 + i * 5, 38, 2, 120, 130, 150, true) end end
  if D.sky == 4 or D.sky == 6 then for i = 1, 14 do local p = (rnd[i] + t * 6) % 1 local a, b = 12 + rnd[i + 20] * 32, 34 + p * 22 px.line(F(a), F(b), F(a - 1), F(b + 3), 110, 160, 255) end end
  if D.sky == 5 then for i = 1, 16 do local p = (rnd[i] + t * 2) % 1 px.dot(12 + rnd[i + 20] * 32 + 2 * S(TAU * (p + rnd[i])), 34 + p * 24, 240, 245, 255) end end
  if D.sky == 6 and (t * 5) % 1 < .12 then px.line(28, 34, 24, 44, 255, 240, 140) px.line(24, 44, 29, 44, 255, 240, 140) px.line(29, 44, 25, 56, 255, 240, 140) end
  px.text(56, 3, D.day, 255, 224, 160, px.width(D.day, "5x7") > 71 and "pico" or "5x7")
  px.text(56, 13, D.date, 215, 220, 245, px.width(D.date, "5x7") > 71 and "pico" or "5x7")
  if D.out > -999 then px.text(56, 26, deg(D.out), 255, 255, 255, "5x7") px.text(56 + px.width(deg(D.out), "5x7") + 6, 26, "сейчас", 170, 180, 215, "pico") end
  if D.lo > -999 then px.text(56, 38, deg(D.lo) .. ".." .. deg(D.hi), 190, 210, 255, "5x7") end
  if D.wet >= 1 then px.text(56, 50, "осадки " .. F(D.wet) .. " мм", 140, 190, 255, "pico") elseif D.rise ~= "" then px.text(56, 50, D.rise .. " - " .. D.set, 255, 200, 130, "pico") end
end
local function ring(cx, cy, v, lo, hi, r, g, b, big, small)
  for i = 0, 40 do local a = TAU * (.375 + i / 40 * .75) local on = i / 40 <= max(0, min(1, (v - lo) / (hi - lo))) local k = on and 1 or .16 px.circle(F(cx + 14 * C(a) + .5), F(cy + 14 * S(a) + .5), 1, F(r * k), F(g * k), F(b * k), true) end
  px.text(cx - px.width(big, "5x7") // 2 + 1, cy - 3, big, 255, 255, 255, "5x7")
  px.text(cx - px.width(small, "pico") // 2, cy + 18, small, 180, 185, 215, "pico")
end
function show.room(t)
  back(20, 10, 34, 40, 22, 26)
  px.text(64 - px.width("ДОМА", "5x7") // 2, 2, "ДОМА", 255, 206, 130, "5x7")
  ring(20, 30, D.room, 10, 35, 255, 150, 70, F(D.room) .. "°", "тепло")
  ring(64, 30, D.rh, 0, 100, 90, 170, 255, F(D.rh) .. "%", "влажность")
  if D.air > -999 then ring(108, 30, D.air, 0, 100, 110, 230, 130, F(D.air) .. "%", "воздух") elseif D.mm > -999 then ring(108, 30, D.mm, 720, 790, 200, 160, 255, F(D.mm) .. "", "давление") end
  if D.mm > -999 and D.air > -999 then local s = F(D.mm) .. " мм рт. ст." px.text(64 - px.width(s, "pico") // 2, 57, s, 200, 170, 220, "pico") end
end
local function cut(s, w, f) if px.width(s, f) <= w then return s end local k = 0 for ch in s:gmatch("[%z\1-\127\194-\244][\128-\191]*") do local n = k + #ch if px.width(s:sub(1, n) .. "..", f) > w then break end k = n end return s:sub(1, k) .. ".." end
function show.todo(t)
  back(8, 12, 30, 18, 14, 46)
  px.text(4, 2, "СЕГОДНЯ", 255, 206, 130, "5x7")
  if D.n > #D.items then local s = "всего " .. D.n px.text(124 - px.width(s, "pico"), 3, s, 160, 165, 200, "pico") end
  for i, it in ipairs(D.items) do
    local y = 3 + i * 12
    px.circle(5, y + 3, 1, 255, 170, 80, true)
    px.text(11, y, it[1], 150, 200, 255, "5x7")
    px.text(45, y, cut(it[2], 81, "5x7"), 240, 240, 255, "5x7")
  end
end
function draw()
  local t = px.t() * #PAGES
  local k, u = F(t) % #PAGES + 1, t % 1
  show[PAGES[k]](u)
  local e = min(1, u * 14, (1 - u) * 14)                       -- one into another through the dark
  if e < 1 and #PAGES > 1 then px.fade(1 - e, 0, 0, 0) end
end

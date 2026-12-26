-- The room for a day or a week. D: hours; t and h: up to 96 values each, the oldest first, -999 a gap; now: the last hour's name.
local D={hours=24,first="15:00",last="15:00",t={},h={}}--@DATA@
PERIOD, FPS = 12, 20
local F, S, TAU = math.floor, math.sin, math.pi * 2
local max, min = math.max, math.min
if #D.t == 0 then for i = 1, 96 do D.t[i] = 22 + 2.5 * S(i * .08) + .3 * S(i) D.h[i] = 45 + 9 * S(i * .05 + 2) end end
local function range(v, least) local a, b = 1e9, -1e9 for _, x in ipairs(v) do if x > -999 then a, b = min(a, x), max(b, x) end end if a > b then return end local m = (a + b) / 2 if b - a < least then a, b = m - least / 2, m + least / 2 end return a, b end
local X0, W, Y0, H = 4, 96, 17, 36
local function curve(v, a, b, r, g, bl, u, fill)
  local n, px0, py0 = #v
  for i = 1, max(1, F(n * u)) do
    local x = X0 + (i - 1) * (W - 1) / max(1, n - 1)
    if v[i] <= -999 then px0 = nil else
      local y = Y0 + H - 1 - (v[i] - a) / (b - a) * (H - 1)
      if fill then for q = F(y) + 1, Y0 + H - 1 do local k = .34 * (1 - (q - y) / H) px.blend(F(x), q, r, g, bl, k > 0 and k or 0) end end
      if px0 then px.aline(px0, py0, x, y, r, g, bl) end
      px0, py0 = x, y
    end
  end
  return px0, py0
end
local ta, tb = range(D.t, 2) local ha, hb = range(D.h, 10)
local painted = false
local function last(v) for i = #v, 1, -1 do if v[i] > -999 then return v[i] end end end
local function paint(u)
  px.clear(5, 6, 18)
  for i = 0, 4 do local x = X0 + F(i * (W - 1) / 4) for y = Y0, Y0 + H - 1, 3 do px.pixel(x, y, 34, 38, 66) end end
  px.line(X0, Y0 + H, X0 + W - 1, Y0 + H, 50, 54, 90)
  px.text(4, 3, D.hours > 24 and "НЕДЕЛЯ ДОМА" or "СУТКИ ДОМА", 255, 206, 130, "5x7")
  px.text(4, 57, D.first, 130, 136, 175, "pico") px.text(X0 + W - px.width(D.last, "pico"), 57, D.last, 130, 136, 175, "pico")
  if ta then
    px.text(127 - px.width(""..F(tb + .5), "pico"), Y0 - 1, ""..F(tb + .5), 255, 160, 90, "pico") px.text(127 - px.width(""..F(ta + .5), "pico"), Y0 + H - 6, ""..F(ta + .5), 255, 160, 90, "pico")
    if ha then curve(D.h, ha, hb, 80, 150, 255, u, false) end
    return curve(D.t, ta, tb, 255, 150, 70, u, true)
  end
  px.text(20, 32, "Пока пусто", 200, 200, 230, "5x7")
end
local start
local ex, ey
function draw()
  start = start or px.t()
  local u = ((px.t() - start) % 1) * PERIOD / 1.6
  if not painted then
    ex, ey = paint(min(1, u))
    if u >= 1 then painted = true
      local t, h = last(D.t), last(D.h)
      if t then px.text(103, 27, F(t + .5) .. "°", 255, 190, 120, "5x7") end
      if h then px.text(103, 38, F(h + .5) .. "%", 130, 180, 255, "5x7") end
      px.save(1)
    end
  else
    px.restore(1)
    if ex then px.mode("add") px.glow(ex, ey, 5, 255, 170, 90, .4 + .3 * S(TAU * px.t() * 6)) px.mode("set") end
  end
end

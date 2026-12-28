-- @upload-only
-- ROOM LIVE - the room as a landscape: an example of a screen that uses the whole panel (PANEL.md 11.7)
-- @name.en Room live
-- @name.ru Живая комната
-- @about.en A hill under the sky of the hour. Its mist is the room's humidity, its sky clears with the air, the number is
-- @about.en the temperature. The nearest errand waits below. The strip glows in the sky's colour.
-- @about.ru Холм под небом этого часа. Туман на нём показывает влажность в комнате, небо яснеет вместе с воздухом, число -
-- @about.ru температура. Внизу ближайшее дело. Лента светится в цвет неба.
-- @control.en knob press: First press: turning plays a scale on the vibraphone. Second: out.
-- @control.ru knob press: Первое нажатие: поворот играет гамму на вибрафоне. Второе: выход.
-- @function.en Remembers the warmest and the coldest it has seen
-- @function.ru Помнит самую высокую и самую низкую температуру, какую видела
local P = rawget(_G, "panel")
local floor, sin, max, min, pi = math.floor, math.sin, math.max, math.min, math.pi
FPS = 20
PERIOD = 60
local hill, mist = px.layer(0), px.layer(0)
for x = 0, 127 do
  local top = 46 + 7 * sin(x * .045) + 3 * sin(x * .11 + 1)
  for y = floor(top), 63 do hill:set(x, y, floor(min(255, 60 + (y - top) * 9))) end
end
local green = px.palette{{0, 0, 0, 0}, {60, 20, 46, 26}, {255, 6, 16, 14}}
local fog = px.palette{{0, 0, 0, 0}, {120, 0, 0, 0}, {255, 110, 125, 135}}
local hi, lo = P and P.keep("hi"), P and P.keep("lo")
local SCALE, last = {60, 62, 64, 67, 69, 72, 74, 76, 79, 81}, nil

local function sky(h)                                      -- top and foot of the sky by the hour
  local d = max(0, sin((h - 6) / 12 * pi))                 -- 0 by night, 1 at noon
  local dusk = max(0, 1 - math.abs(h - 19) / 2) + max(0, 1 - math.abs(h - 7) / 2)
  return 6 + 30 * d + 40 * dusk, 10 + 80 * d + 10 * dusk, 30 + 140 * d, 14 + 80 * d + 170 * dusk, 18 + 120 * d + 60 * dusk, 40 + 110 * d
end

function draw()
  local n = px.now()
  local room, ago = nil, nil
  if P then room, ago = P.get("room") end
  if not P then room = {temp = 22.4, humidity = 46, air = 88, hpa = 1015} end      -- a computer has no room
  local r1, g1, b1, r2, g2, b2 = sky(n.hour + n.min / 60)
  local air = room and room.air or 60
  for y = 0, 63 do
    local k, q = y / 63, .55 + .45 * air / 100
    px.rect(0, y, 128, 1, floor((r1 + (r2 - r1) * k) * q), floor((g1 + (g2 - g1) * k) * q), floor((b1 + (b2 - b1) * k) * q), true)
  end
  px.show(hill, green, 0, 1, "skip0")
  local wet = room and room.humidity or 40
  px.field(mist, {{"noise", .035, px.t() * 6, .9, 2, x = px.t() * 20, sy = 3}}, floor(60 + wet), 34, 64)
  px.show(mist, fog, 0, min(1, wet / 70), "add", 34, 64)

  if room and room.temp then
    local t = room.temp
    if P and (not hi or t > hi + .05) then hi = P.keep("hi", floor(t * 10) / 10) end
    if P and (not lo or t < lo - .05) then lo = P.keep("lo", floor(t * 10) / 10) end
    px.big(64, 6, string.format("%.1f°", t), {h = 26, align = "c", pal = px.palette{{0, 255, 250, 235}, {255, 255, 196, 120}}, outline = {8, 10, 20}, ow = 1.5})
    if hi and lo then px.text(3, 35, string.format("%.1f", lo), 120, 180, 255); px.text(107, 35, string.format("%.1f", hi), 255, 150, 90) end
  else
    px.text(40, 16, "ЖДУ ДАТЧИК", 160, 170, 180)
  end
  px.text(3, 56, string.format("%d%%", floor(wet + .5)), 170, 200, 215)
  local e = P and P.get("errands")
  e = e and e.list and e.list[1]
  if e then
    local s = e.time .. " " .. e.text
    while px.width(s) > 98 do s = s:match("^(.*)%s%S+$") or e.time end
    px.text(125 - px.width(s), 56, s, 255, 214, 120)
  end

  local turns, stop = px.knob(1)
  if stop == 1 and last and turns ~= last then
    snd.note(12, SCALE[turns % #SCALE + 1], 90, .9)
    px.glow(64, 44, 14, 255, 220, 150, .7)
  end
  last = turns
  if P then P.light{effect = "solid", r = floor(r2), g = floor(g2), b = floor(b2), bright = 35} end
end

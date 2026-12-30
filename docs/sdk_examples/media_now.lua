-- @upload-only
-- MEDIA NOW - what plays at home, with its cover and the line that is sung: an example of the `media` table (PANEL.md 10.16)
-- @name.en Media now
-- @name.ru Что играет
-- @about.en The cover of what plays on the MEDIA page's player, the title, the artist and the words of the song as they
-- @about.en are sung. Bars move with the panel's own sound. Without a player it says so.
-- @about.ru Обложка того, что играет на плеере экрана MEDIA, название, исполнитель и слова песни, строка за строкой.
-- @about.ru Столбики двигаются под звук самой панели. Если плеер не выбран, экран так и пишет.
-- @control.en knob press: First press: turning is the volume, a click pauses and plays. Next press: out.
-- @control.ru knob press: Первое нажатие: поворот меняет громкость, щелчок ставит паузу. Следующее: выход.
local M = rawget(_G, "media")                     -- not there on a computer: the screen must still draw
local floor, max, min = math.floor, math.max, math.min
FPS = 20
PERIOD = 60
local turns, clicks, vol = 0, px.button(), nil

local function fit(s, room, font)                 -- cut to the room, never half a letter
  while #s > 0 and px.width(s, font) > room do
    local n = #s - 1
    while n > 0 and s:byte(n + 1) >= 128 and s:byte(n + 1) < 192 do n = n - 1 end
    s = s:sub(1, n)
  end
  return s
end

function draw()
  px.clear(0, 0, 0)
  local m = M and M.now()
  if not m or not m.on then
    px.text(34, 22, "NO PLAYER", 110, 116, 122, "5x7")
    px.text(22, 36, "CHOOSE ONE ON MEDIA", 70, 74, 80, "pico")
    return
  end
  -- the knob: one stop, where a turn is the volume and a click the pause
  local t, stop = px.knob(1)
  if stop == 1 then
    if t ~= turns then
      vol = max(0, min(100, (vol or max(0, m.volume)) + (t - turns) * 2))
      M.volume(vol)
    end
    if px.button() ~= clicks then M.cmd("toggle") end
  else
    vol = nil
  end
  turns, clicks = t, px.button()

  local left = 0
  if M.art(0, 9, 46) then left = 50 end
  local r, g, b = 0, 190, 220
  if m.kind == "radio" then r, g, b = 255, 96, 0 end
  px.rect(0, 0, 128, 7, r, g, b, true)
  px.text(2, 1, m.src .. "  " .. m.state:upper(), 0, 0, 0, "pico")      -- the small font has capitals only: no names in it
  px.text(left, 10, fit(m.title, 128 - left, "5x7"), 255, 255, 255, "5x7")
  px.text(left, 20, fit(m.artist, 128 - left, "5x7"), 120, 200, 255, "5x7")

  if m.lines > 0 then                             -- the line that is sung, and the one after it
    local now = m.line > 0 and M.line(m.line) or ""
    local nxt = M.line(m.line + 1) or ""
    px.text(left, 31, fit(now, 128 - left, "5x7"), 255, 150, 0, "5x7")
    px.text(left, 41, fit(nxt, 128 - left, "5x7"), 90, 96, 102, "5x7")
  else
    for i = 1, 12 do                              -- no words: bars to the panel's own sound
      local h = floor(snd.band(i * 2) * 20)
      px.rect(left + (i - 1) * 6, 52 - h, 4, h + 1, 0, 120 + i * 8, 200, true)
    end
  end

  if m.length > 0 then
    px.rect(0, 61, 128, 2, 40, 44, 48, true)
    px.rect(0, 61, floor(128 * min(1, m.at / m.length)), 2, 48, 232, 64, true)
  end
  local v = vol or m.volume
  if stop == 1 and v >= 0 then
    px.rect(0, 55, 128, 3, 40, 44, 48, true)
    px.rect(0, 55, floor(128 * v / 100), 3, 255, 150, 0, true)
  end
end

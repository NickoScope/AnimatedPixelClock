-- @upload-only
-- AVIARADAR - the aircraft over the house, on a radar.
-- @name.en Aviaradar
-- @name.ru АвиаРадар
-- @about.en The aircraft in the sky around Cannes. Left, a radar over the real coastline: arrows point
-- @about.en where each one flies, coloured by what it is. Right, a card for the nearest one and a list of
-- @about.en the next four. An emergency squawk takes the card and turns it red.
-- @about.ru Самолёты в небе вокруг Канн. Слева радар над настоящей береговой линией: стрелки показывают,
-- @about.ru куда летит каждый, цвет - что это за борт. Справа карточка ближайшего и список ещё четырёх.
-- @about.ru Аварийный код сразу занимает карточку, и она становится красной.
-- @control.en knob press: First press: turn to choose an aircraft. Second: turn to change the range. Third: out.
-- @control.ru knob press: Первое нажатие: поворот выбирает самолёт. Второе: поворот меняет радиус. Третье: выход.
-- @function.en Aircraft within 15, 40 or 80 km: callsign, type, height, distance, route
-- @function.en Time on screen
-- @function.ru Самолёты в радиусе 15, 40 или 80 км: рейс, тип, высота, расстояние, маршрут
-- @function.ru Время на экране
--
-- THE DATA. The firmware binds a global table `sky` before this chunk runs, as
-- src/presence binds `presence`. The script asks for nothing else:
--
--   sky.state()   0 nothing received yet, 1 live, 2 the feed stopped
--   sky.rev()     a number that changes whenever a new list has arrived
--   sky.age()     seconds since the positions in that list were true
--   sky.planes()  the list, a table of tables; called once per rev, not per frame
--
-- One aircraft (only hex, lat and lon are required):
--   hex   "3944ef"   the ICAO address, what tells one aircraft from another
--   call  "AFR1234"  callsign, or the registration when there is none
--   type  "A320"     ICAO type code, 4 characters
--   kind  "airline" | "private" | "military" | "police" | "ambulance"
--   heli  true       a helicopter: drawn as a cross, not an arrow
--   lat, lon         degrees          track  degrees, 0 north, clockwise
--   kmh   ground speed                alt    metres
--   climb 1, 0, -1                    who    operator or owner
--   from, to         cities           from_code, to_code  "LHR", "NCE"
--   squawk "7700"    a string         emergency  true: the feed says so itself
-- Text is Latin or Cyrillic; the panel's font has no accents. Aircraft on the
-- ground are left out by whoever fills the list.
--
-- Without `sky` (luasim, a build without the module) made-up aircraft fly and
-- the screen says ДЕМО. With `sky` bound nothing is ever invented.
--
-- Coastline: france-geojson (06, 83) and Natural Earth 10m, baked for the
-- centre below. Moving the centre needs the masks baked again.

FPS = 15
PERIOD = 60
local LAT0, LON0 = 43.55, 7.01
local RANGES = {15, 40, 80}
local MAPS = {
  "j509hij57eabca2bij55da7fj54fa8fj53iba9j53da10j52ha11j52da11j52ba11j51ha12j51ea12j51ca12j51a13j51a13j50ia13j50iba12j50hea12j50fba12j51ea12j50ia13j45h2j4cba11j42ida3bfj4ba10j41fa7ij3a11j40ga9ijfa11j40ca9ijhfa10j27i4jfgij4ea9ej3ea10j24ieba4ba2bijgda10dfhga11j23ea11g2a12b2a13j22da12cda27j21fa42j21ea42j20fa14c2fba25j20ba14gj2ihfba22j19fa16cede2da22j19fa16b3a25j20feba13ghfa25j22ea41j22da41j21ea42j21ca42j18hg2ba42j18fa45j18ea45j17da46j17da46j17ca46j17a47j16ia47j16ga47j14gba48j13ca50j12da51j6e2j4ea51j6cai2fea52j6caba55jij4fa57cacdijda57",
  "j381i2j63ij383iej61hcaj59fjca2j57hcacba2j56hba6j53h2ifa7j52ea11j50efa12j46dbchcica11j45ea5fa12j45ca18j40hd2gfa19j39iba2ca20j39fa24j39ba24j38ia25j38ha25j38ia25j36hi2ca24j35da2hfa24j29hg3jea3g2a24j28da4da4ba25j27ga5ca30j27ba5e2ba28j27hba4dba29j27ha36j26hca36j26ca37j26ba37j24iea38j22hjda39j15fhj5cba40j14fa2fdb2ea42j14ba49j14ba49j13ea50j13ba50j13ca50j10ifca51j10ca53j10ba53j7ifba54j6ica56j5fba3ba53j5a2bgcifa52j5i2j4ha52j10hca52j9ia54j9ia54j9ia54j10ga53j3hij3ica54",
  "j1151ij62faj59igca2j55igeba5j54gba8j47gdb4a11j45gea17j44da19j41idca20j38hdf2a22j38da2ba22j35haca26j35da28j35ca28j33ihea28j30g2hb2fa28j29fa2dba30j29ga2ca31j29da34j28ia35j27hba35j22ibfdea37j22ha41j22ea41j21fba41j20ha43j19da44j18e2f2a42j20ida42j20ha43j20iba42j16icejba43j12i2fgba2ba44j11fa52ij4hd2cgjda52ehfhia5eca55bga61behba8fea52b3fa3df2ea54fida3cea499",
}

local floor, sin, cos, atan, sqrt, abs, min, max, pi =
  math.floor, math.sin, math.cos, math.atan, math.sqrt, math.abs, math.min, math.max, math.pi
local fmt, rad = string.format, math.rad
local W = 128
local CX, CY, R = 31, 32, 31
local X0, X1 = 66, 127                 -- the text column; X1 is one past its last pixel
local KX, KY = 111.32 * cos(rad(LAT0)), 111.2      -- km in a degree
local TAU = 2 * pi
local SWEEP = 6                        -- seconds a turn; PERIOD holds a whole number of them
local STEP, TRAIL = 6, 9               -- a dot of the trail every STEP seconds, TRAIL of them
local COAST_ON = 60                    -- seconds an aircraft is flown on by its last speed
local SKY = rawget(_G, "sky")

local WHITE, GREY, DIM, AMBER, RED = {255,255,255}, {200,210,215}, {120,132,138}, {255,180,0}, {255,50,40}
local COL = {
  airline = {70,215,255}, private = {255,205,50}, military = {255,80,200},
  police = {90,130,255}, ambulance = {240,240,240}, heli = {90,235,110},
}
local KIND = {airline = "АВИАРЕЙС", private = "ЧАСТНЫЙ", military = "ВОЕННЫЙ",
              police = "ПОЛИЦИЯ", ambulance = "САНАВИАЦИЯ"}
local ALARM = {["7700"] = "АВАРИЯ 7700", ["7500"] = "ЗАХВАТ 7500", ["7600"] = "БЕЗ СВЯЗИ 7600"}

-- Arrows for the eight courses, from north clockwise, and the helicopter: lists
-- of dx, dy, so a frame is a dozen px.pixel calls and no string work.
local ICON = {}
do
  local function points(rows)
    local p = {}
    for y = 1, 5 do
      for x = 1, 5 do
        if rows[y]:sub(x, x) == "#" then p[#p + 1] = x - 3; p[#p + 1] = y - 3 end
      end
    end
    return p
  end
  ICON[1] = points{"..#..", ".###.", "#.#.#", "..#..", "..#.."}
  ICON[2] = points{".####", "...##", "..#.#", ".#..#", "#...."}
  ICON.heli = points{"#...#", ".#.#.", "..#..", ".#.#.", "#...#"}
  for i = 3, 8 do                      -- a quarter turn clockwise: x, y -> -y, x
    local a, b = ICON[i - 2], {}
    for j = 1, #a, 2 do b[j], b[j + 1] = -a[j + 1], a[j] end
    ICON[i] = b
  end
end

-- y is the top row of the letters: Picopixel starts two rows below px.text's y.
local function text(x, y, s, c) px.text(x, y - 2, s, c[1], c[2], c[3]) end
local function width(s) return px.width(s) - 1 end
local function right(y, s, c) text(X1 - width(s), y, s, c) end

-- ------------------------------------------------------------------ the chart
-- Drawn once a range and kept as a snapshot (slots 1-3), sixteen rows a frame: all of it
-- at once took more than the 500 ms a frame may, when the panel was busy with other things.
local baked = {}                       -- by range: true, or how far it has come
local function chart(k)
  local b = baked[k]
  if b == true and px.restore(k) then return end
  if type(b) ~= "table" or not px.restore(k) then
    b = {i = 0, left = 0, a = 0, run = MAPS[k]:gmatch("(%a)(%d*)")}
    baked[k] = b
    px.clear(0, 0, 0)
  end
  local i, left, a, run = b.i, b.left, b.a, b.run
  local shore = a > 0.25 and a < 0.75
  for _ = 1, 16 * 64 do
    if left == 0 then
      local level, n = run()
      if not level then break end
      a, left = (level:byte() - 97) / 9, n == "" and 1 or n // 1
      shore = a > 0.25 and a < 0.75
    end
    local x, y = i % 64, i // 64
    i, left = i + 1, left - 1
    local r = sqrt((x - CX) ^ 2 + (y - CY) ^ 2)
    if r <= R + 0.5 then
      local cr, cg, cb = 3 + 14 * a, 20 + 14 * a, 44 - 22 * a
      if shore then cr, cg, cb = 46, 92, 84 end
      local q = 0.5 * max(0, 1 - min(abs(r - R / 2), abs(r - R)))       -- the two rings
      px.pixel(x, y, floor(cr + (50 - cr) * q), floor(cg + (120 - cg) * q), floor(cb + (130 - cb) * q))
    end
  end
  b.i, b.left, b.a = i, left, a
  if i >= 64 * 64 then
    local c = {110, 140, 150}
    text(30, 0, "N", c); text(30, 59, "S", c); text(0, 30, "W", c); text(60, 30, "E", c)
    baked[k] = true
  end
  px.save(k)
end

-- --------------------------------------------------------------- the aircraft
local seen, order = {}, {}             -- by hex; and those in range, nearest first
local lastRev, listAt                  -- the list in hand

local function alarmed(p) return p.emergency == true or p.squawk == "7700" or p.squawk == "7500" end

-- A list has arrived. What was on screen stays where it was and glides to the
-- new fix over a second, instead of jumping.
local function take(list, now)
  for _, a in pairs(seen) do a.here = false end
  for _, p in ipairs(list) do
    if p.hex and p.lat and p.lon then
      local a = seen[p.hex]
      if not a then a = {trail = {}, at = 0, ox = 0, oy = 0}; seen[p.hex] = a end
      a.p, a.here = p, true
      a.fx, a.fy = (p.lon - LON0) * KX, (p.lat - LAT0) * KY
      local h, v = rad(p.track or 0), (p.kmh or 0) / 3600
      a.vx, a.vy = v * sin(h), v * cos(h)
      a.course = floor((p.track or 0) / 45 + 0.5) % 8 + 1
      a.fresh = now
      a.alarm = alarmed(p)
      a.call = p.call or p.hex
      a.col = a.alarm and RED or p.heli and p.kind ~= "police" and p.kind ~= "ambulance" and p.kind ~= "military"
              and COL.heli or COL[p.kind] or COL.private
      a.dim = {a.col[1] * 2 // 3, a.col[2] * 2 // 3, a.col[3] * 2 // 3}
      a.third = nil                    -- the card's last line, worked out when it is shown
    end
  end
  for hex, a in pairs(seen) do if not a.here then seen[hex] = nil end end
end

-- Where everybody is `age` seconds after the list was true.
local function fly(now, age, km)
  if age > COAST_ON then age = COAST_ON end
  for i = #order, 1, -1 do order[i] = nil end
  for _, a in pairs(seen) do
    local x, y = a.fx + a.vx * age, a.fy + a.vy * age
    if a.x and a.fresh == now then
      a.ox, a.oy = a.x - x, a.y - y
      if a.ox * a.ox + a.oy * a.oy > 100 then a.ox, a.oy, a.trail = 0, 0, {} end   -- 10 km: not a glide
    end
    a.ox, a.oy = a.ox * 0.8, a.oy * 0.8
    a.x, a.y = x + a.ox, y + a.oy
    a.d = sqrt(a.x * a.x + a.y * a.y)
    if now - a.at >= STEP then
      a.at = now
      table.insert(a.trail, 1, {a.x, a.y})
      a.trail[TRAIL + 1] = nil
    end
    if a.d <= km then order[#order + 1] = a end
  end
  table.sort(order, function(a, b)
    if a.d ~= b.d then return a.d < b.d end
    return a.p.hex < b.p.hex
  end)
end

-- ------------------------------------------------------------ made-up traffic
-- One minute of it, on the wall clock's second hand. The callsigns are invented.
local DEMO = {
  {hex="d1", call="AFR1234", type="A320", kind="airline", b=62, d=12, track=225, kmh=420, alt=1450, climb=-1, from="LONDON", to="NICE"},
  {hex="d2", call="FHJPB", type="H125", kind="private", heli=true, b=285, d=17, track=90, kmh=210, alt=400, climb=0},
  {hex="d3", call="EZY87KL", type="A20N", kind="airline", b=150, d=21, track=180, kmh=690, alt=5200, climb=1, from="NICE", to="PARIS"},
  {hex="d4", call="FGKXY", type="C172", kind="private", b=338, d=24, track=45, kmh=190, alt=900, climb=0, who="AERO CLUB"},
  {hex="d5", call="CTM1105", type="A400", kind="military", b=232, d=27, track=315, kmh=560, alt=6100, climb=0},
  {hex="d6", call="DLH5AB", type="A321", kind="airline", b=28, d=31, track=90, kmh=820, alt=9800, climb=0, from="FRANKFURT", to="ROME", from_code="FRA", to_code="FCO"},
  {hex="d7", call="SWR8TT", type="BCS3", kind="airline", b=112, d=33, track=270, kmh=780, alt=7600, climb=-1, from="ZURICH", to="NICE"},
  {hex="d8", call="TEST77", type="B738", kind="airline", b=212, d=19, track=45, kmh=600, alt=3100, climb=-1, squawk="7700"},
  {hex="d9", call="BAW9XX", type="A35K", kind="airline", b=310, d=62, track=135, kmh=900, alt=11300, climb=0, from="LONDON", to="CAIRO"},
}
for _, p in ipairs(DEMO) do
  p.lon = LON0 + p.d * sin(rad(p.b)) / KX
  p.lat = LAT0 + p.d * cos(rad(p.b)) / KY
end
local demoPart
local function demo(s, now)
  local part = (s >= 36 and s < 52) and 2 or s >= 52 and 3 or 1       -- the emergency comes and goes
  if part == demoPart then return end
  if demoPart and part == 1 then seen = {} end                       -- the minute starts over
  demoPart = part
  local list = {}
  for _, p in ipairs(DEMO) do
    if p.hex ~= "d8" or part == 2 then list[#list + 1] = p end
  end
  take(list, now)
end

-- ------------------------------------------------------------------- the card
local function third(a)
  local p = a.p
  if ALARM[p.squawk] then return ALARM[p.squawk] end
  if a.alarm then return "АВАРИЯ" end
  local room = X1 - X0
  local function route(f, t)
    local s = f and t and f ~= "" and t ~= "" and f .. ">" .. t
    return s and width(s) <= room and s
  end
  local s = route(p.from, p.to) or route(p.from_code, p.to_code)
  if s then return s end
  s = p.who or ""
  while s ~= "" and width(s) > room do s = s:match("^(.*%S)%s+%S+$") or "" end   -- whole words only
  if s ~= "" then return s end
  return p.heli and p.kind == "private" and "ВЕРТОЛЕТ" or KIND[p.kind] or ""
end

local function card(a, blink)
  if a.alarm then px.rect(X0 - 2, 15, W - X0 + 2, 21, blink and 96 or 40, blink and 6 or 3, blink and 4 or 2, true) end
  text(X0, 16, a.call, a.alarm and WHITE or a.col)
  right(16, floor(a.d + 0.5) .. "KM", WHITE)
  text(X0, 23, a.p.type or "", GREY)
  if a.p.alt then
    local s = floor(a.p.alt / 10 + 0.5) * 10 .. "M"
    right(23, s, GREY)
    local x, c = X1 - width(s) - 5, a.p.climb or 0
    if c > 0 then px.pixel(x, 24, 90, 235, 110); px.rect(x - 1, 25, 3, 1, 90, 235, 110, true)
    elseif c < 0 then px.rect(x - 1, 24, 3, 1, 255, 160, 60, true); px.pixel(x, 25, 255, 160, 60) end
  end
  a.third = a.third or third(a)
  text(X0, 30, a.third, a.alarm and {255, 230, 90} or AMBER)
end

local function row(a, y)
  text(X0, y, a.call, a.col)
  local km = tostring(floor(a.d + 0.5))
  right(y, km, a.col)
  local t = a.p.type
  if t then
    local x = max(97, X0 + width(a.call) + 3)
    if x + width(t) + 3 <= X1 - width(km) then text(x, y, t, a.dim) end
  end
end

-- ------------------------------------------------------------------- the knob
local range = 2
local picked, auto                     -- hex chosen by hand; hex the card is on by itself
local lastTurns

local function place(hex)
  for i, a in ipairs(order) do if a.p.hex == hex then return i end end
end

local function knob()
  local turns, stop = px.knob(2)
  local d = lastTurns and (turns - lastTurns + 32768) % 65536 - 32768 or 0
  lastTurns = turns
  if stop ~= 1 then picked = nil end
  if d ~= 0 and stop == 2 then range = max(1, min(#RANGES, range + d)) end
  return stop, stop == 1 and d or 0
end

-- Which one the card shows: the hand's choice, else an emergency, else the
-- nearest, kept until another is clearly nearer so that two do not flicker.
local function choose(stop, d)
  local n = #order
  if n == 0 then return end
  local at
  if stop == 1 then
    at = place(picked) or place(auto) or 1
    at = (at - 1 + d) % n + 1
    picked = order[at].p.hex
    return at
  end
  for i, a in ipairs(order) do if a.alarm then at = i; break end end
  if not at then
    at = place(auto)
    if not at or order[at].d > order[1].d + 1.5 then at = 1 end
  end
  auto = order[at].p.hex
  return at
end

-- ----------------------------------------------------------------------- draw
local clock, lastS = 0, nil            -- seconds this page has been drawing

function draw()
  local s = px.t() * PERIOD
  local dt = lastS and (s - lastS) % PERIOD or 0
  lastS, clock = s, clock + dt
  local stop, d = knob()

  local state, age = 1, 0
  if SKY then
    state = SKY.state()
    local rev = SKY.rev()
    if state ~= 0 and rev ~= lastRev then lastRev = rev; take(SKY.planes() or {}, clock) end
    age = SKY.age() or 0
    if state == 0 or age > 2 * COAST_ON then seen = {} end             -- too old to show as the sky
  else
    demo(s, clock)
    age = s
  end
  local km = RANGES[range]
  fly(clock, age, km)
  local at = choose(stop, d)
  local blink = s % 1 < 0.6

  chart(range)

  -- the beam, and a wake that fades behind it
  local th = s / SWEEP % 1 * TAU
  px.mode("add")
  for i = 12, 1, -1 do
    local a, k = th - i * 0.045, 1 - i / 13
    px.aline(CX, CY, CX + R * sin(a), CY - R * cos(a), floor(8 * k), floor(34 * k), floor(20 * k))
  end
  px.mode("set")
  px.aline(CX, CY, CX + R * sin(th), CY - R * cos(th), 95, 220, 150, 0.6)
  px.pixel(CX, CY, 255, 255, 255)

  -- farthest first, so the nearest lie on top; the one in the card last of all
  local k = R / km
  local function plane(a, mine)
    local c = a.col
    for i, t in ipairs(a.trail) do
      if t[1] * t[1] + t[2] * t[2] <= km * km then
        px.blend(floor(CX + t[1] * k + 0.5), floor(CY - t[2] * k + 0.5), c[1], c[2], c[3], 0.55 * (1 - i / (TRAIL + 1)))
      end
    end
    local x, y = floor(CX + a.x * k + 0.5), floor(CY - a.y * k + 0.5)
    x, y = max(2, min(61, x)), max(2, min(61, y))
    local r, g, b = c[1], c[2], c[3]
    if a.alarm then
      if not blink then r, g, b = r // 3, g // 3, b // 3 end
    else
      local lit = (th - atan(a.x, a.y)) % TAU                          -- how long ago the beam passed
      if lit < 0.9 then
        local w = 0.6 * (1 - lit / 0.9)
        r, g, b = floor(r + (255 - r) * w), floor(g + (255 - g) * w), floor(b + (255 - b) * w)
      end
    end
    local p = a.p.heli and ICON.heli or ICON[a.course]
    for i = 1, #p, 2 do px.pixel(x + p[i], y + p[i + 1], r, g, b) end
    if mine then
      local q = a.alarm and RED or WHITE
      for sx = -1, 1, 2 do
        for sy = -1, 1, 2 do
          px.blend(x + sx * 4, y + sy * 4, q[1], q[2], q[3], 0.9)
          px.blend(x + sx * 3, y + sy * 4, q[1], q[2], q[3], 0.9)
          px.blend(x + sx * 4, y + sy * 3, q[1], q[2], q[3], 0.9)
        end
      end
    end
  end
  for i = #order, 1, -1 do if i ~= at then plane(order[i]) end end
  if at then plane(order[at], true) end
  px.rect(64, 0, 64, 64, 0, 0, 0, true)                                -- whatever crossed into the column

  text(X0, 1, "АВИАРАДАР", WHITE)
  right(1, km .. "KM", stop == 2 and (blink and WHITE or AMBER) or DIM)
  local now = px.now()
  right(8, fmt("%02d:%02d", now.hour, now.min), DIM)
  if stop == 1 then text(X0, 8, "ВЫБОР " .. (at or 0) .. "/" .. #order, blink and WHITE or AMBER)
  elseif not SKY then text(X0, 8, "ДЕМО", AMBER)
  elseif state == 2 then text(X0, 8, "НЕТ СВЯЗИ", AMBER)
  elseif state == 1 then text(X0, 8, #order .. " В НЕБЕ", DIM) end
  px.rect(X0 - 1, 14, 62, 1, 40, 48, 54, true)
  px.rect(X0 - 1, 36, 62, 1, 40, 48, 54, true)

  if not at then
    text(X0, 23, state == 0 and "ЖДУ ДАННЫЕ" or state == 2 and "НЕТ ДАННЫХ" or "НЕБО ПУСТО", DIM)
    return
  end
  card(order[at], blink)
  -- the next four: by distance, or, choosing by hand, those the knob comes to
  local i, y = stop == 1 and at or 0, 38
  for _ = 1, #order do
    i = i % #order + 1
    if i ~= at and y < 64 then row(order[i], y); y = y + 7 end
  end
end

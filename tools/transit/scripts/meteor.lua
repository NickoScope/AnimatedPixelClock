-- @name meteor
-- @ru Удар метеорита
-- @en Meteor strike
PERIOD = 3.2
MOOD = "boom"
CLIMAX = .36
local SKY = [[
  d = hypot(x - cx, y - cy)
  g = clamp(1 - d / 60, 0, 1) * k * k
  out = old((x + shake) % 128, y) * (1 - .57 * k) + rgb(.82, .37, .08) * g
]]
local HIT = [[
  h = x + sx; v = y + sy
  dx = x - 70; dy = (y - 44) * 1.3
  d = hypot(dx, dy) + .01
  q = d - R - (noise(x, y) - .5) * 14                                    // below 0: the wave has passed
  bend = abs(q) < 14 ? cos(q * .112) * 15 * (1 - k) : 0
  h = clamp(h - dx / d * bend, 0, 127); v = clamp(v - dy / d * bend, 0, 63)
  hot = q < 0 ? clamp(1 + q / 42, 0, 1) * (1 - k) : 0
  ring = clamp(1 - abs(q) / 6, 0, 1) * (1 - k * .7)
  out = pick(q < 0, h, v) + rgb(1.3, .5, .08) * hot + rgb(1, .86, .59) * ring
]]
local cos, sin = math.cos, math.sin
function draw()
  local t = px.t()
  local f = t * 50 // 1
  if t < .36 then
    local k = t / .36
    local x, y = 150 - 80 * k * k, -34 + 78 * k * k
    tr.field(SKY, {cx = x, cy = y, k = k, shake = k > .5 and ((tr.rnd(f) - .5) * 6 * k) // 1 or 0})
    for i = 46, 0, -1 do                                                -- its tail
      local j = i / 46
      tr.disc(x + 68 * j + (tr.rnd(f + i) - .5) * 7 * j, y - 66 * j + (tr.rnd(f + i + 60) - .5) * 7 * j, (1 - j) * (6 + 5 * k), 255 - 25 * j, 230 - 190 * j, 120 - 120 * j, .5 * (1 - j))
    end
    tr.disc(x, y, 6 + 4 * k, 120, 60, 30)
    tr.disc(x - 1.5, y + 1.5, 5 + 3 * k, 255, 248, 215)
  else
    local k = (t - .36) / .64
    local quake = (1 - k) * (1 - k) * 7
    tr.field(HIT, {R = 175 * k ^ .62, k = k, sx = (tr.rnd(f) - .5) * quake, sy = (tr.rnd(f + 7) - .5) * quake})
    for i = 1, 80 do                                                    -- what it threw up
      local a, v = -math.pi * tr.rnd(i), 45 + 130 * tr.rnd(i + 100)
      local l = 1 - k
      tr.disc(70 + cos(a) * v * k * 1.3, 44 + sin(a) * v * k * 1.2 + 120 * k * k, .8 + 2.2 * tr.rnd(i + 200) * l, 130 + 125 * l, 40 + 195 * l, 10 + 140 * l, math.min(1, l * 1.6))
    end
    px.fade(math.max(0, math.min(1, 1.15 - k * 6)), 255, 255, 255)
  end
end

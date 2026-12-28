-- @name tornado
-- @ru Уносит торнадо
-- @en Carried off by a tornado
PERIOD = 3
MOOD = "wind"
local F = [[
  cx = -34 + t * 212 + 7 * sin(y * .075 + t * 13)
  w = 3 + (64 - y) * (64 - y) / 64 * .42
  k = (x - cx) / w
  round = sqrt(1 - k * k)
  p = noise(k * 26 * (1.6 - round * .6) - floor(t * 420) + y * 2, y * 2)
  g = (.35 + .65 * round) * (.45 + .95 * p)
  gone = floor(x / 4) * 4 + 24 - 26 * rnd(floor(x / 4), floor(y / 4)) < t * 212       // torn off, square by square
  land = pick(gone, x, y)
  out = abs(k) < 1 ? mix(land, rgb(.59, .56, .54) * g, clamp(round * 1.5, 0, .93)) : land
]]
local sin, cos, min, max = math.sin, math.cos, math.min, math.max
local P = {}
for i = 1, 150 do P[i] = {x = tr.rnd(i) * 128 // 1, y = tr.rnd(i + 200) * 64 // 1, r = tr.rnd(i + 400), q = tr.rnd(i + 600)} end
for i = 1, 150 do local p = P[i] p.R, p.G, p.B = tr.get("old", p.x, p.y) end
local function pieces(t, front)
  for i = 1, 150 do
    local p = P[i]
    local u = (t - (p.x + 24 - 26 * p.r) / 212) / .42
    if u > 0 and u < 1 then
      local a = p.r * 6.28 + u * (16 + 8 * p.q)
      if (sin(a) > 0) == front then
        local y = p.y - u * u * (88 + 20 * p.q)
        local h = max(0, min(64, y))
        local w = 6 + (64 - h) * (64 - h) / 64 * .42 + 7 * p.q
        local k = min(1, u * 2.6)
        local x = p.x + (-34 + t * 212 + 7 * sin(h * .075 + t * 13) + cos(a) * w - p.x) * k
        local l = front and 1.15 or .55
        px.rect(x // 1, (y + sin(a) * w * .2 * k) // 1, 3, 3, min(255, p.R * l) // 1, min(255, p.G * l) // 1, min(255, p.B * l) // 1, true)
      end
    end
  end
end
function draw()
  local t = px.t()
  tr.field(F)
  pieces(t, false)
  pieces(t, true)
  local x = -34 + t * 212 + 7 * sin(4.8 + t * 13)
  for i = 0, 15 do                                                     -- dust at its foot
    local j = (tr.rnd(i) + t * 6) % 1
    tr.disc(x + (i % 2 * 2 - 1) * j * 24, 62 - 9 * sin(j * 3.1) * tr.rnd(i + 20), 4 * (1 - j) + 1, 165, 150, 130, .5 * (1 - j))
  end
end

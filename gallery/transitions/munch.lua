-- @name munch
-- @ru Обжора и привидения
-- @en The muncher and the ghosts
PERIOD = 3.8
MOOD = "blip"
local F = [[
  top = y < 32
  gone = top ? second || x < cx : second && x > cx
  out = pick(gone, x, y)
]]
local BODY = px.path("M-9 9V-1C-9 -12 9 -12 9 -1V9L6 6L3 9L0 6L-3 9L-6 6Z")
local G = {{255, 32, 32}, {255, 144, 208}, {32, 224, 240}}
local sin, abs = math.sin, math.abs
function draw()
  local t = px.t()
  local s = t * 376
  local second = s > 188                                                -- two rows, there and back
  local along, dir = second and s - 188 or s, second and -1 or 1
  local x, y = second and 146 - along or along - 18, second and 48 or 16
  tr.field(F, {cx = x, second = second and 1 or 0})
  local open = .12 + .62 * abs(sin(t * 62))
  local a, b = math.cos(open) * 17, math.sin(open) * 17
  local mouth = px.path{"M", x, y, "L", x + a * dir, y - b, "C", x + 6 * dir, y - 27, x - 21 * dir, y - 21, x - 17 * dir, y, "C", x - 21 * dir, y + 21, x + 6 * dir, y + 27, x + a * dir, y + b, "Z"}
  px.fill(mouth, {r = 255, g = 210, b = 20})
  tr.disc(x + 2 * dir, y - 9, 2.2, 15, 10, 10)
  for i = 1, 3 do                                                       -- those who are after it
    local gx, gy, c = x - dir * (11 + i * 20), y + 1.5 * sin(t * 70 + i * 2), G[i]
    px.fill(BODY, {x = gx, y = gy, r = c[1], g = c[2], b = c[3]})
    for k = -1, 1, 2 do
      tr.disc(gx + k * 3.6 + dir, gy - 2, 2.6, 255, 255, 255)
      tr.disc(gx + k * 3.6 + dir * 2, gy - 2, 1.3, 20, 40, 200)
    end
  end
end

-- @name wand
-- @ru Волшебная палочка
-- @en Magic wand
PERIOD = 2.7
MOOD = "magic"
local F = [[
  d = X - 4 - abs(y - Y) * .45 - (noise(x, y) - .5) * 16 - x           // above 0: the star has been here
  k = clamp(1 - d / 34, 0, 1)
  p = rnd(y * 128 + x, floor(t * 24))
  gold = d > 0 && p > 1 - .16 * k
  edge = d > 0 ? clamp(1 - d / 4, 0, 1) * .8 : 0
  out = mix(pick(d > 0, x, y), rgb(1, .92, .67), edge) + (fract(p * 97) < .5 ? rgb(1, .85, .38) : rgb(1, .61, .94)) * gold * k * 1.2
]]
local sin = math.sin
function draw()
  local t = px.t()
  local q = math.min(1, t / .9)
  local X, Y = -16 + q * 168, 32 + 22 * sin(q * 8.5)
  tr.field(F, {X = X, Y = Y})
  px.mode("add")
  for i = 1, 40 do                                                     -- stardust falls from it
    local j = (tr.rnd(i) + t * 2.6) % 1
    local w = math.max(0, q - j * .2)
    local x, y = -16 + w * 168 + (tr.rnd(i + 99) - .5) * 16 * j, 32 + 22 * sin(w * 8.5) + j * j * 34
    if i % 3 == 0 then px.dot(x, y, 176, 240, 255, 1 - j) else px.dot(x, y, 255, 226, 122, 1 - j) end
  end
  local s = 9 + 2 * sin(t * 50)
  px.glow(X, Y, 11, 255, 236, 170, .8)
  for d = 0, 1 do
    px.aline(X - s, Y + d - .5, X + s, Y + d - .5, 255, 244, 190, .9 - d * .4)
    px.aline(X + d - .5, Y - s, X + d - .5, Y + s, 255, 244, 190, .9 - d * .4)
  end
  px.aline(X - s * .4, Y - s * .4, X + s * .4, Y + s * .4, 255, 244, 190, .8)
  px.aline(X - s * .4, Y + s * .4, X + s * .4, Y - s * .4, 255, 244, 190, .8)
  px.mode("set")
end

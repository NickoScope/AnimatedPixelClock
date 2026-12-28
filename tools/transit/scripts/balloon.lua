-- @name balloon
-- @ru Надувается и улетает шариком
-- @en Blown up and gone like a balloon
PERIOD = 3.2
MOOD = "airy"
local sin, cos = math.sin, math.cos
function draw()
  local t = px.t()
  local e = math.min(1, t / .36); e = e * e * (3 - 2 * e)              -- how far it is blown up
  local v = math.max(0, (t - .34) / .66)                              -- how far it has flown
  local puff = 1 + .07 * sin(t * 40) * (1 - e)
  local w, h = (132 - 90 * e) * puff, (68 - 18 * e) * puff
  local x, y = 64 + sin(v * 8) * 13 * v, 32 - 100 * v * v
  tr.new()
  if e > .5 then                                                      -- the string trails behind
    local px0, py0 = x, y + h / 2
    for i = 1, 24 do
      local x1 = x + sin(i * .35 - t * 16) * i * .16 - cos(v * 8) * v * i * .35
      local y1 = y + h / 2 + i * (e - .5) * 2
      px.aline(px0, py0, x1, y1, 225, 225, 235)
      px0, py0 = x1, y1
    end
    px.aline(x - 2, y + h / 2 + 1, x + 2, y + h / 2 + 1, 225, 225, 235)
  end
  tr.card("old", {x = x, y = y, w = w, h = h, round = e, shine = e})
end

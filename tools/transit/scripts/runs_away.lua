-- @name runs_away
-- @ru Оживает и убегает
-- @en Comes alive and runs away
PERIOD = 3.4
MOOD = "steps"
local sin, abs, min, max = math.sin, math.abs, math.min, math.max
local function smooth(x) x = max(0, min(1, x)) return x * x * (3 - 2 * x) end
local function eye(x, y, s, look, shut)
  if shut then px.aline(x - s * .7, y, x + s * .7, y, 20, 20, 30) return end
  tr.disc(x, y, s + .8, 15, 15, 25)
  tr.disc(x, y, s, 255, 255, 255)
  tr.disc(x + look * s * .42, y + s * .15, s * .5, 10, 10, 20)
end
function draw()
  local t = px.t()
  local e = smooth(t / .28)                                            -- it shrinks,
  local v = max(0, (t - .44) / .56)                                    -- and runs
  local go, step = v * v * (1.6 - .6 * v), v * 44
  local hop = v > 0 and abs(sin(step)) * 5 or t > .3 and sin(min(1, max(0, (t - .32) / .1)) * 3.14) * 9 or 0
  local w, h = 132 - 86 * e, (68 - 40 * e) * (1 + (v > 0 and .1 * sin(step * 2) or 0))
  local x, y, floor = 64 - 22 * e + go * 122, 32 + 2 * e - hop, 57
  tr.new()
  if e > .6 then
    local leg = (e - .6) * 2.5
    tr.disc(x, floor + 1, 2, 0, 0, 0, .3 * leg)
    px.aline(x - 17, floor + 1, x + 17, floor + 1, 0, 0, 0, .4 * leg)
    for k = -1, 1, 2 do
      local sw = v > 0 and sin(step + (k > 0 and 3.14 or 0)) or 0
      local hx, hy = x + k * 8, y + h / 2 - 1
      local foot = floor - (v > 0 and max(0, sw) * 4 or hop)
      local fx, fy = hx + sw * 9, hy + (foot - hy) * leg
      local kx, ky = (hx + fx) / 2 + 3, (hy + fy) / 2
      for d = 0, 1 do
        px.aline(hx + d, hy, kx + d, ky, 250, 200, 60)
        px.aline(kx + d, ky, fx + d, fy, 250, 200, 60)
      end
      px.aline(fx, fy, fx + 5, fy, 235, 70, 50)
      px.aline(fx, fy - 1, fx + 4, fy - 1, 235, 70, 50)
    end
  end
  if v > 0 then                                                        -- dust from under its feet
    for i = 0, 8 do
      local j = (i / 9 + v * 4) % 1
      tr.disc(x - w / 2 - 4 - j * 22, floor - j * 7 - tr.rnd(i) * 3, 3.4 * (1 - j), 200, 195, 185, .6 * (1 - j))
    end
  end
  tr.card("old", {x = x, y = y, w = w, h = h, round = .12 * e, lean = v > 0 and -5 * min(1, v * 5) or 0})
  if t > .14 then
    local s = smooth((t - .14) / .12) * 4.6
    local look = v > 0 and 1 or t < .3 and -1 or sin(t * 40)
    for k = -1, 1, 2 do eye(x + 5 * v + k * s * 1.25, y - 2, s, look, t > .30 and t < .33) end
  end
end

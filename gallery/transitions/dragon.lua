-- @name dragon
-- @ru Огнедышащий дракон
-- @en Fire-breathing dragon
PERIOD = 3.8
MOOD = "fire"
local F = [[
  d = hx + 22 + (noise(x * 2, y * 2 + floor(t * 160)) - .5) * 34 - x      // above 0: burnt by its breath
  c = pick(d > 0, x, y)
  ember = mix(rgb(1, .78, .24), rgb(.9, .16, 0), clamp(d / 16, 0, 1))
  out = d < 0 ? mix(c, rgb(.2, .04, 0), clamp(1 + d / 9, 0, 1)) : mix(c, ember, clamp(1 - d / 17, 0, 1))
]]
local sin = math.sin
local function path(x, t) return 31 + 15 * sin(x * .052 + 1 + t * 2.4) end
function draw()
  local t = px.t()
  local hx = -26 + t * 278
  local hy, f = path(hx, t), t * 50 // 1
  tr.field(F, {hx = hx})
  for i = 1, 60 do                                                      -- its breath goes before it
    local j = (tr.rnd(i) + t * 9) % 1
    local k = j < .4 and 0 or (j - .4) / .6
    tr.disc(hx + 13 + j * 44, hy + 3 + (tr.rnd(f + i) - .5) * 20 * j, 1 + j * 5, 255 - 55 * k, (j < .4 and 255 - 160 * j or 190) - 165 * k, (j < .4 and 215 - 430 * j or 40) * (1 - k), .62 * (1 - j * .8))
  end
  for i = 60, 0, -1 do                                                  -- the body from the tail on: scales, a crest, feet
    local x = hx - i * 2.1
    if x > -12 and x < 140 then
      local y = path(x, t)
      local w = i > 44 and 7 * (61 - i) / 17 or i < 8 and 6 + i * .2 or 7.4
      if i % 5 == 0 then px.aline(x, y - w, x - 4, y - w - 5, 255, 200, 50) px.aline(x + 1, y - w, x - 3, y - w - 5, 255, 160, 30) end
      if i % 4 < 2 then tr.disc(x, y, w, 190, 18, 26) tr.disc(x, y + w * .45, w * .45, 240, 180, 60)
      else tr.disc(x, y, w, 232, 44, 34) tr.disc(x, y + w * .45, w * .45, 255, 214, 110) end
      if i == 14 or i == 38 then
        local s = 5 * sin(t * 40 + i)
        px.aline(x, y + w - 1, x + s, y + w + 6, 200, 26, 26)
        px.aline(x + 1, y + w - 1, x + 1 + s, y + w + 6, 200, 26, 26)
        px.aline(x + s, y + w + 6, x + s + 4, y + w + 7, 255, 220, 120)
      end
    end
  end
  for k = 0, 4, 4 do                                                    -- horns
    px.aline(hx - 2 + k, hy - 7, hx - 12 + k, hy - 16, 255, 225, 140)
    px.aline(hx - 1 + k, hy - 7, hx - 11 + k, hy - 16, 255, 190, 80)
  end
  tr.disc(hx, hy, 9, 214, 30, 30)
  tr.disc(hx + 9, hy - 2, 5.5, 232, 50, 38)
  tr.disc(hx + 7, hy + 6, 3.6, 190, 20, 24)
  px.aline(hx + 6, hy + 3, hx + 15, hy + 1, 255, 235, 150)
  for k = 7, 13, 3 do px.aline(hx + k, hy + 2, hx + k, hy + 4, 255, 255, 255) end
  tr.disc(hx + 2, hy - 4, 3.2, 255, 240, 90)
  tr.disc(hx + 3, hy - 4, 1.3, 10, 10, 10)
  for k = 0, 1 do                                                       -- whiskers
    local x0, y0 = hx + 12, hy
    for i = 1, 13 do
      local x1, y1 = hx + 12 - i * 2, hy + (k == 0 and -1 or 6) + 4 * sin(i * .5 + t * 30 + k)
      px.aline(x0, y0, x1, y1, 255, 210, 90)
      x0, y0 = x1, y1
    end
  end
end

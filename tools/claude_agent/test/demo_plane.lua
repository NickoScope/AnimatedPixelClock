local sin, pi, floor = math.sin, math.pi, math.floor
local stars = {}
for i = 1, 26 do stars[i] = {(i * 47) % 128, (i * 29) % 34, i} end
function draw()
  local t = px.t()
  for y = 0, 45, 3 do px.rect(0, y, 128, 3, 6 + y, 8 + y // 2, 34 + y * 2, true) end
  for _, s in ipairs(stars) do
    local b = floor(120 + 100 * sin(2 * pi * (t * 2 + s[3] / 7)))
    px.pixel(s[1], s[2], b, b, b)
  end
  px.rect(0, 46, 128, 18, 4, 18, 44, true)
  for i = 0, 11 do
    local x = (i * 23 + t * 128) % 128
    px.line(x, 49 + i % 5 * 3, x + 7, 49 + i % 5 * 3, 30, 90, 140)
  end
  local x, y = t * 190 - 32, 22 + 3 * sin(2 * pi * t)
  for i = 1, 8 do px.glow(x - 14 - i * 4, y + 1, 3, 150, 170, 220, 0.5 - i * 0.05) end
  px.rect(x - 14, y - 1, 26, 5, 225, 230, 240, true)
  px.tri(x + 11, y - 1, x + 18, y + 2, x + 11, y + 4, 225, 230, 240)
  px.tri(x - 14, y - 1, x - 19, y - 8, x - 9, y - 1, 255, 150, 40)
  px.tri(x + 2, y + 2, x - 8, y + 11, x - 3, y + 2, 170, 178, 195)
  for i = 0, 5 do px.pixel(x - 8 + i * 3, y + 1, 40, 80, 130) end
  if t * 8 % 1 < 0.3 then px.glow(x - 8, y + 11, 6, 255, 40, 40, 1) end
end

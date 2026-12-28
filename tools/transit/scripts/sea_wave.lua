-- @name sea_wave
-- @ru Смывает волной
-- @en Washed away by a wave
PERIOD = 2.7
MOOD = "sea"
local F = [[
  k = smooth(0, 1, t); run = floor(t * 110)
  c = (y - 32) / 64
  fx = 150 - k * 246 + 7 * sin(y * .13 + t * 8) + (noise(y * 2, 11) - .5) * 20 + c * c * 46
  u = (x - fx) / (66 + (noise(y * 3, 40) - .5) * 26)         // 0 at the crest, 1 where the water ends
  foam = noise(x + run, y + run / 3)
  glint = noise(x * 2 - run, y * 2 + run / 2)
  sea = mix(rgb(.03, .24, .54), rgb(.27, .80, .84), clamp(u * u + glint * .3, 0, 1)) + max(0, glint - .66) * 2
  white = clamp(1 - u / .16, 0, 1) * (.45 + foam) + clamp((u - .8) * 3, 0, 1) * (foam > .45)
  sea = mix(sea, rgb(.96, .99, 1), clamp(white * 1.4, 0, 1))
  in = u >= 0 && u < 1
  c = pick(u >= 1, in ? clamp(x + (foam - .5) * 14, 0, 127) : x, y)
  wet = mix(c, sea, clamp(.62 + u * 1.6 + white, 0, 1))
  sand = mix(c, rgb(.88, .96, .98), (u < 1.35 && foam > u - .5) * .8)
  out = u < 0 ? c : u < 1 ? wet : sand
]]
function draw()
  local t = px.t()
  tr.field(F)
  local k = t * t * (3 - 2 * t)
  px.mode("add")
  for i = 1, 26 do                            -- spray before the crest
    local j = (tr.rnd(i) + t * 5) % 1
    px.dot(148 - k * 246 - 16 * j * tr.rnd(i + 80), tr.rnd(i + 40) * 64 - 12 * math.sin(j * 3.14), 200, 230, 255, 1 - j)
  end
  px.mode("set")
end

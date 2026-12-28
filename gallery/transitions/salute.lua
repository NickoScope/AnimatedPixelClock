-- @name salute
-- @ru Праздничный салют
-- @en Fireworks
PERIOD = 3.8
MOOD = "bursts"
BURSTS = {.20, .315, .43, .545, .66}
local C = {{255, 64, 96}, {64, 224, 255}, {255, 208, 64}, {176, 96, 255}, {96, 255, 128}, {255, 128, 208}}
local X, Y = {34, 94, 62, 16, 112}, {22, 26, 16, 40, 38}
-- each burst opens a round window on the next picture
local F = [[
  n = (noise(x, y) - .5) * 9
  q0 = Q0 - hypot(x - 34, y - 22) - n
  q1 = Q1 - hypot(x - 94, y - 26) + n
  q2 = Q2 - hypot(x - 62, y - 16) - n
  q3 = Q3 - hypot(x - 16, y - 40) + n
  q4 = Q4 - hypot(x - 112, y - 38) - n
  open = max(max(max(q0, q1), max(q2, q3)), q4) > 0
  a = max(0, 1 - abs(q0) * .2) * H0                                     // the ring of each, in its own colour
  b = max(0, 1 - abs(q1) * .2) * H1
  c = max(0, 1 - abs(q2) * .2) * H2
  d = max(0, 1 - abs(q3) * .2) * H3
  e = max(0, 1 - abs(q4) * .2) * H4
  glow = rgb(a + b * .25 + c + d * .69 + e * .38, a * .25 + b * .88 + c * .82 + d * .38 + e, a * .38 + b + c * .25 + d + e * .5)
  out = pick(open, x, y) * (open ? 1 : 1 - .72 * smooth(0, .18, t)) + glow
]]
local cos, sin, max = math.cos, math.sin, math.max
local V = {}
function draw()
  local t = px.t()
  for i = 0, 4 do
    local u = (t - BURSTS[i + 1]) / .34
    V["Q" .. i] = u > 0 and 82 * u ^ .55 or -99
    V["H" .. i] = u > 0 and max(0, 1.2 - u) or 0
  end
  tr.field(F, V)
  px.mode("add")
  for i = 1, 5 do
    local u, c, d = (t - BURSTS[i]) / .34, C[i], C[(i + 1) % 6 + 1]
    if u > -.55 and u < 0 then                                          -- the rocket climbs
      local j = 1 + u / .55
      for s = 0, 8 do
        local w = j - s * .035
        if w > 0 then px.dot(X[i] + 3 * sin(w * 12) * (1 - w), 68 + (Y[i] - 68) * (1 - (1 - w) * (1 - w)), 255, 220, 150, 1 - s / 9) end
      end
    elseif u > 0 and u < 1 then
      local far = 1 - (1 - u) * (1 - u)
      px.glow(X[i], Y[i], 30, c[1], c[2], c[3], max(0, 1 - u * 5))
      for p = 1, 44 do
        local a = p * .2856 + tr.rnd(i)
        local w = (p % 2 == 0 and 42 or 25) * (.85 + .3 * tr.rnd(p + i * 60)) * far
        local x, y, ca, sa, k = X[i], Y[i] + 16 * u * u, cos(a), sin(a), p % 2 == 0 and c or d
        px.aline(x + ca * max(0, w - 6 * (1 - u)), y + sa * max(0, w - 6 * (1 - u)), x + ca * w, y + sa * w, k[1], k[2], k[3], (1 - u) * .8)
        px.dot(x + ca * w, y + sa * w, 255, 255, 235, (1 - u) * ((p + (t * 60 // 1)) % 5 == 0 and 1 or .7))
      end
    end
  end
  px.mode("set")
end

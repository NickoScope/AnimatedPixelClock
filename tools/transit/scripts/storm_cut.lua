-- @name storm_cut
-- @ru Молния разрезает экран
-- @en Lightning cuts the screen
PERIOD = 2.8
MOOD = "thunder"
local F = [[
  a = floor(y / 6)
  bolt = 64 + (mix(rnd(a, 3), rnd(a + 1, 3), fract(y / 6)) - .5) * 36 + (noise(40, y) - .5) * 26
  l = x + open - bolt
  q = x - open - bolt
  on = l < 0 || q >= 0
  sky = pick(!on, on ? (l < 0 ? x + open : x - open) : x, y) * (1 - .62 * dark * on) + (rgb(.59, .65, .78) * flash + rgb(0, 0, .05) * dark) * on
  d = min(abs(l), abs(q))
  g = clamp(1 - d / wide, 0, 1) * glow
  out = sky + rgb(.67, .78, 1) * (d < 1.2 ? glow : g * g * .7)
]]
local function flash(t, at, len)
  local q = (t - at) / len
  if q < 0 or q > 1 then return 0 end
  return (1 - q) * ((q * 6 // 1) % 2 == 1 and .45 or 1)
end
function draw()
  local t = px.t()
  tr.field(F, {
    open = t < .44 and 0 or ((t - .44) / .56) ^ 1.6 * 100,
    dark = math.min(1, t / .3),
    flash = flash(t, .14, .08) * .5 + flash(t, .27, .06) * .4 + flash(t, .38, .14),
    glow = t > .37 and math.min(1, (1 - t) * 2.4) or 0,
    wide = t < .5 and 9 or 5})
  if t < .6 then                              -- rain
    px.mode("add")
    for i = 1, 46 do
      local y = (tr.rnd(i) + t * (3.6 + tr.rnd(i + 90) * 2.8)) % 1 * 72 - 8
      local x = tr.rnd(i + 200) * 148 - y / 5
      px.aline(x, y, x - 1, y + 5, 70, 95, 135, .8)
    end
    px.mode("set")
  end
end

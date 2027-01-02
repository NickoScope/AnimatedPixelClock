-- @name focus
-- @ru Теряет резкость и наводится заново
-- @en Loses focus and finds it again
PERIOD = 2.6
MOOD = "lens"
local function smooth(x) x = math.max(0, math.min(1, x)) return x * x * (3 - 2 * x) end
function draw()
  local t = px.t()
  tr.old()
  tr.new(smooth((t - .42) / .14))
  if t < .46 then tr.blur(12 * smooth(t / .46))
  elseif t < .78 then tr.blur(12 * (1 - smooth((t - .46) / .32)))
  else tr.blur(3.2 * math.sin((t - .78) / .22 * math.pi) * (1 - (t - .78) * 2)) end      -- past the sharp point and back, as a lens hunts
end

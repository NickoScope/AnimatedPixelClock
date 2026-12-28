-- @name sand_rise
-- @ru Песок собирает новый экран
-- @en Sand builds the next screen
PERIOD = 1.8
local change = {
  kind = "pieces", cut = "dust", order = "up", noise = 0.25, spread = 0.65, who = "in",
  gravity = -80, jitter = 8
}
function draw()
  tr.run(change)
end

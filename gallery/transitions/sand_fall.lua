-- @name sand_fall
-- @ru Осыпается песком
-- @en Crumbles to sand
PERIOD = 1.7
local change = {
  kind = "pieces", cut = "dust", order = "down", noise = 0.3, spread = 0.65, gravity = 90,
  jitter = 5
}
function draw()
  tr.run(change)
end

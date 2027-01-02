-- @name glass_heal
-- @ru Стекло срастается
-- @en Glass grows whole
PERIOD = 1.9
local change = {
  kind = "pieces", cut = "shard", size = 14, order = "edge", spread = 0.4, who = "in", burst = 100,
  spin = 0.8, fade = true
}
function draw()
  tr.run(change)
end

-- @name burn_side
-- @ru Огонь сбоку
-- @en Fire from the side
PERIOD = 2.1
local change = {
  kind = "mask", order = "right", noise = 0.4, soft = 0.02,
  edge = {"#120600", "#FF3A00", "#FFD050", "#401000"}, edgewidth = 0.1
}
function draw()
  tr.run(change)
end

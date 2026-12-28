-- @name portal
-- @ru Портал
-- @en Portal
PERIOD = 2.1
MOOD = "magic"
local change = {
  kind = "mask", order = "center", noise = 0.22, soft = 0.02, lens = 10,
  edge = {"#200060", "#8020FF", "#40E0FF", "#FFFFFF", "#6010C0"}, edgewidth = 0.1
}
function draw()
  tr.run(change)
end

-- @name star
-- @ru Звезда
-- @en Star
-- @plain
PERIOD = 1.5
local change = {
  kind = "mask", order = "star", soft = 0.02, edge = {"#FFB000", "#FFF0A0"}, edgewidth = 0.05
}
function draw()
  tr.run(change)
end

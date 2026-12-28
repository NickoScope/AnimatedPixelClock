-- @name frost
-- @ru Иней
-- @en Frost
PERIOD = 2.1
local change = {
  kind = "mask", order = "edge", noise = 0.55, soft = 0.1, edge = {"#206090", "#C0F0FF", "#FFFFFF"},
  edgewidth = 0.12
}
function draw()
  tr.run(change)
end

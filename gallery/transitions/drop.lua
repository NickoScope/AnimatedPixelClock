-- @name drop
-- @ru Капля
-- @en A drop
PERIOD = 1.6
local change = {
  kind = "mask", order = "center", soft = 0.03, lens = 13, edge = {"#80C8FF", "#FFFFFF"},
  edgewidth = 0.03
}
function draw()
  tr.run(change)
end

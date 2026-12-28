-- @name drop
-- @ru Капля
PERIOD = 1.6
local change = {
  kind = "mask", order = "center", soft = 0.03, lens = 13, edge = {"#80C8FF", "#FFFFFF"},
  edgewidth = 0.03
}
function draw()
  tr.run(change)
end

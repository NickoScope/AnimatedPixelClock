-- @name heart
-- @ru Сердце
-- @en Heart
PERIOD = 1.6
local change = {
  kind = "mask", order = "heart", soft = 0.02, edge = {"#FF1050", "#FF90B0"}, edgewidth = 0.05
}
function draw()
  tr.run(change)
end

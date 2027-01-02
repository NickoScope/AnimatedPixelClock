-- @name burn_center
-- @ru Прогорает от середины
-- @en Burnt through from the middle
PERIOD = 2.3
local change = {
  kind = "mask", order = "center", noise = 0.45, soft = 0.02,
  edge = {"#0C0400", "#6A1800", "#FF5A00", "#FFE070"}, edgewidth = 0.09
}
function draw()
  tr.run(change)
end

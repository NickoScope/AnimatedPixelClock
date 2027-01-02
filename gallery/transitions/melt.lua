-- @name melt
-- @ru Плавится
-- @en Melts
PERIOD = 1.8
local change = {
  kind = "pieces", cut = "columns", size = 2, order = "noise", spread = 0.55, dy = 70, ease = "in"
}
function draw()
  tr.run(change)
end

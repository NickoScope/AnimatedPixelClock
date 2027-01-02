-- @name black_hole
-- @ru Чёрная дыра
-- @en Black hole
PERIOD = 2
local change = {
  kind = "pieces", cut = "dust", order = "center", spread = 0.5, swirl = 1.1, burst = -90,
  fade = true
}
function draw()
  tr.run(change)
end

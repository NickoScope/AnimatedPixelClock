-- @name tornado_dust
-- @ru Пыльный смерч
-- @en Dust devil
PERIOD = 2.6
local change = {
  kind = "pieces", cut = "dust", order = "edge", spread = 0.45, tornado = true, swirl = 3.2,
  ox = 0.35, oy = 0.62
}
function draw()
  tr.run(change)
end

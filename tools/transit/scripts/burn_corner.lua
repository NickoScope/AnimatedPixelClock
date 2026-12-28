-- @name burn_corner
-- @ru Горит с угла
-- @en Fire from a corner
PERIOD = 2.3
local change = {
  kind = "mask", order = "corner", ox = 0, oy = 1, noise = 0.42, soft = 0.02,
  edge = {"#120600", "#5A1400", "#FF4A00", "#FFC030", "#2A0800"}, edgewidth = 0.09
}
function draw()
  tr.run(change)
end

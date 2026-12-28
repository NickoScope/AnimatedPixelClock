-- @name pixel_rain
-- @ru Пиксели перекрашиваются сверху вниз
-- @en Pixels change color from the top down
PERIOD = 2.3
local change = {
  kind = "mosaic", size = 8, order = "up", noise = 0.3, spread = 0.55
}
function draw()
  tr.run(change)
end

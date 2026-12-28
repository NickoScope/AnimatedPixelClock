-- @name pixel_rain
-- @ru Пиксели перекрашиваются сверху вниз
PERIOD = 2.3
local change = {
  kind = "mosaic", size = 8, order = "up", noise = 0.3, spread = 0.55
}
function draw()
  tr.run(change)
end

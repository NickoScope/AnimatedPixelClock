-- @name magic_pixels
-- @ru Волшебные пиксели
-- @en Magic pixels
PERIOD = 2.3
local change = {
  kind = "mosaic", order = "random", spread = 0.25
}
function draw()
  tr.run(change)
end

-- @name pixel_wave
-- @ru Волна пикселей от середины
-- @en A wave of pixels from the middle
PERIOD = 2.4
local change = {
  kind = "mosaic", order = "center", spread = 0.5
}
function draw()
  tr.run(change)
end

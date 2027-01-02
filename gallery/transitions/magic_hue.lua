-- @name magic_hue
-- @ru Волшебство по цветам
-- @en Magic by color
PERIOD = 2.4
local change = {
  kind = "morph", by = "hue", arc = -14, order = "left", spread = 0.4
}
function draw()
  tr.run(change)
end

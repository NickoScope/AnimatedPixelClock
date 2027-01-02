-- @name magic_light
-- @ru Волшебство: точки становятся новым экраном
-- @en Magic: the dots become the next screen
PERIOD = 2.3
local change = {
  kind = "morph", by = "light", arc = 10, order = "center", spread = 0.35
}
function draw()
  tr.run(change)
end

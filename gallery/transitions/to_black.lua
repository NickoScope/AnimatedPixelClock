-- @name to_black
-- @ru Через темноту
-- @en Through the dark
-- @plain
PERIOD = 1.3
local change = {
  kind = "mask", order = "together", via = "#000000"
}
function draw()
  tr.run(change)
end

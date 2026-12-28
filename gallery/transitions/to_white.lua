-- @name to_white
-- @ru Через белый свет
-- @plain
PERIOD = 1.3
local change = {
  kind = "mask", order = "together", via = "#FFFFFF"
}
function draw()
  tr.run(change)
end

-- @name dissolve
-- @ru Растворяется облаком
-- @en Dissolves like a cloud
PERIOD = 1.7
local change = {
  kind = "mask", order = "noise", soft = 0.3
}
function draw()
  tr.run(change)
end

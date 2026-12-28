-- @name page_turn
-- @ru Страница перелистывается
-- @en A page turns
PERIOD = 1.5
local change = {
  kind = "fold", angle = 18
}
function draw()
  tr.run(change)
end

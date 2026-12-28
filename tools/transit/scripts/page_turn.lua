-- @name page_turn
-- @ru Страница перелистывается
PERIOD = 1.5
local change = {
  kind = "fold", angle = 18
}
function draw()
  tr.run(change)
end

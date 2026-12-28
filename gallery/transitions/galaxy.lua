-- @name galaxy
-- @ru Галактика
-- @en Galaxy
PERIOD = 2.4
local change = {
  kind = "pieces", cut = "dust", order = "center", spread = 0.4, who = "both", swirl = 0.8,
  burst = 50, fade = true
}
function draw()
  tr.run(change)
end

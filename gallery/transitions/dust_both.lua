-- @name dust_both
-- @ru В пыль и обратно
-- @en To dust and back
PERIOD = 2.2
local change = {
  kind = "pieces", cut = "dust", order = "random", spread = 0.35, who = "both", burst = 46,
  jitter = 40, fade = true, ease = "out"
}
function draw()
  tr.run(change)
end

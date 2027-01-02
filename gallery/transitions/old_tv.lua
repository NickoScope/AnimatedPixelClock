-- @name old_tv
-- @ru Старый телевизор выключается
-- @en An old TV switches off
PERIOD = 1.3
local change = {
  kind = "warp", squash = true
}
function draw()
  tr.run(change)
end


-- The first picture whole, then each next one as the patch that differs; the last patch leads back to the first.
local byte, pixel = string.byte, px.pixel
local A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
local V = {}
for i = 1, #A do V[A:byte(i)] = i - 1 end
local function put(rows, x0, y0, w)
  for y = 1, #rows do
    local row, i = rows[y], 1
    for x = x0, x0 + w - 1 do
      local a, b, c, d = byte(row, i, i + 3)
      pixel(x, y0 + y - 1, V[a] * 4 + (V[b] >> 4), (V[b] & 15) * 16 + (V[c] >> 2), (V[c] & 3) * 64 + V[d])
      i = i + 4
    end
  end
end
local at, first, shown = 0, true, ""
-- A clock of the scene: the picture is kept in a snapshot, the time is written over it anew when it changes.
local function clock()
  local n = px.now()
  local s = CLOCK.sec and string.format("%02d:%02d:%02d", n.hour, n.min, n.sec) or string.format("%02d:%02d", n.hour, n.min)
  if s == shown then return end
  shown = s
  px.restore(1)
  px.big(CLOCK.x, CLOCK.y, s, {h = CLOCK.h, r = CLOCK.c[1], g = CLOCK.c[2], b = CLOCK.c[3], outline = CLOCK.o, ow = 1.5, align = CLOCK.align})
end
function draw()
  if first then put(F1, 0, 0, 128) first = false if CLOCK then px.save(1) clock() end return end
  if CLOCK then clock() return end
  if #PATCH == 0 then return end
  at = at % #PATCH + 1
  local p = PATCH[at]
  if p then put(p[1], p[2], p[3], p[4]) end
end

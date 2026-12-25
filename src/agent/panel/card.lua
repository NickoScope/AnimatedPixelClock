-- The answer on the panel: 5x7 text, 21 characters by 6 lines, page by page.
-- The word between the at signs below is replaced with the answer as a Lua string. It is an effect like any
-- other, so the simulator shows exactly what the panel would.
local TEXT = @TEXT@
local ROWS, LH = 6, 9
local lines, cur = {}, ""
local function width(s) return px.width(s, "5x7") end
for word in TEXT:gmatch("%S+") do
  local try = cur == "" and word or cur .. " " .. word
  if width(try) <= 126 then cur = try
  else
    if cur ~= "" then lines[#lines + 1] = cur end
    cur = ""
    for ch in word:gmatch("[%z\1-\127\194-\244][\128-\191]*") do   -- a word wider than the screen is cut
      if width(cur .. ch) > 126 then lines[#lines + 1] = cur; cur = "" end
      cur = cur .. ch
    end
  end
end
if cur ~= "" then lines[#lines + 1] = cur end
local PAGES = math.max(1, (#lines + ROWS - 1) // ROWS)
PERIOD, FPS = 6 * PAGES, 10

function draw()
  px.clear(0, 0, 0)
  local at = px.t() * PAGES
  local page = math.min(PAGES - 1, math.floor(at))
  local fade = math.min(1, (at - page) * 12)
  local n = math.min(ROWS, #lines - page * ROWS)
  local top = 3 + (ROWS - n) * LH // 2
  for i = 1, n do
    px.text(2, top + (i - 1) * LH, lines[page * ROWS + i], math.floor(255 * fade), math.floor(214 * fade), math.floor(140 * fade), "5x7")
  end
  if PAGES > 1 then
    for p = 0, PAGES - 1 do
      local on = p == page
      px.rect(64 - PAGES * 3 + p * 6, 61, 4, 2, on and 255 or 70, on and 150 or 45, on and 40 or 20, true)
    end
  end
end

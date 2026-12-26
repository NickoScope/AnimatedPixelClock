---
name: panel_lua
description: Lua 5.4 in this panel's sandbox. Read it when a scene was refused, before a big scene (a game, a clock, a simulation) and before keep_screen.
---
# Lua on this panel

It is Lua 5.4.8 with 32-bit integers and floats, not LuaJIT. Advice for LuaJIT, Roblox or Neovim does not apply.

## Not there
pcall, xpcall, load, dofile, coroutine, io, os, debug, utf8, table.create, table.clear, bit32, unpack (it is table.unpack), math.pow (use ^), math.atan2 (use math.atan(y, x)), files for require, print to the screen. string.gsub, table.sort, string.format and tostring may call back into Lua only two deep. A metatable with __gc is refused.

## Reading a refusal
- "attempt to index a nil value (local 'x')": px.grab gives nil when all is black; px.weather() and px.city() are nil without data. Write `local w = px.weather() or {temp=0}`.
- "attempt to perform arithmetic on a nil value (field '?')": an index past the end. Indices begin at 1: `t[i % #t + 1]`.
- "number has no integer representation": L:set, L:get, string.char, `&`, `|`, `<<` and table indices want integers: `x // 1 | 0` for numbers or math.floor(x).
- "too many local variables" (200 in a function) and "function at line N has more than 60 upvalues": put them into one table.
- "nest at most 2 deep", "nesting": flatten functions within functions, 16 levels at the most.
- a slow scene: see the costs. Move work to load, halve the particles, use one px.field in place of loops.
- "nothing drawn": the first frame is black. Draw something at t = 0.
Mend the one line the message names and send the whole script again. Do not rewrite what worked.

## Habits
- `local` for everything but draw. Hot functions as locals: `local S, C, floor = math.sin, math.cos, math.floor`.
- Nothing new in draw(): no tables, no closures, no string joining in loops. Make them at load and reuse them.
- A list that things leave: walk it backwards and swap with the last, `t[i] = t[#t]; t[#t] = nil`. No nil in the middle of a list.
- `//` rounds down, `%` is never negative for a positive divisor. `1 / 0` is inf and no error by itself, but inf or nan in a coordinate stops the scene ("number has no integer representation"): guard divisions.
- State machine: `local state, since = "wait", 0`; one table of functions by state, one line in draw() that calls it.
- Numbers that look random but repeat: `local function rnd(n) n = (n * 1103515245 + 12345) & 0x7fffffff return n end`.

## A big scene, in this order
1. Constants and palettes. 2. Textures into layers and snapshots. 3. Sprites drawn on black and cut with px.grab. 4. The state in one table. 5. step(dt): only numbers. 6. paint(): only drawing, back to front. 7. draw(): time, step, paint.
A game that plays itself: the player follows the nearest goal with a small delay and an error now and then; that looks alive.

## A screen that stays (keep_screen)
It runs for hours, so nothing may grow: no list without an end, no counter that overflows. Take the scene and its turn from the clock, not from sums of dt: `local n = px.now(); local s = n.hour * 3600 + n.min * 60 + n.sec`. px.t() must close its circle. Show the time large if it is a clock, and leave the top-left 6x6 and top-right 8x7 pixels free of anything that matters.

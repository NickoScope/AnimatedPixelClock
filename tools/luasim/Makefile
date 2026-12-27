# Host build of the panel's Lua runtime, for developing effects without hardware.
LUA_DIR := ../../src/lua/vendor/lua
LUA_SRC := $(filter-out $(LUA_DIR)/lua.c $(LUA_DIR)/luac.c, $(wildcard $(LUA_DIR)/*.c))
CFLAGS  := -O2 -I$(LUA_DIR) -Wall -Wno-unused-function

luasim: luasim.c font_picopixel.inc ../../src/fonts/utf8_next.h ../../src/fonts/classic_font.h ../../src/lua/px_terrain.h ../../src/lua/px_snapshot.h ../../src/lua/px_sprite.h ../../src/lua/px_raster.h ../../src/lua/px_layer.h ../../src/lua/px_feedback.h ../../src/lua/px_field.h ../../src/lua/px_particles.h ../../src/lua/px_sim.h ../../src/lua/px_draw.h ../../src/lua/px_remap.h ../../src/lua/px_path.h ../../src/lua/px_stamp.h ../../src/lua/px_sound.h $(LUA_SRC)
	$(CC) $(CFLAGS) -o $@ luasim.c $(LUA_SRC) -lm

font_picopixel.inc: ../../src/fonts/picopixel_fb.h gen_font.py
	python3 gen_font.py

clean:
	rm -f luasim font_picopixel.inc *.raw *.png *.gif

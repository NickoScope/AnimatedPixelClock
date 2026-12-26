// ============================================================
// px_stamp.h - a sprite turned, scaled and between pixels; a picture through a mask
// ============================================================
//   px.stamp(s, x, y [, {rot=0, scale=1, sx=1, sy=1, ox=.5, oy=.5, a=1, mul=1,
//                        flip=false, tint=0, r=, g=, b=}])
//       a sprite of px.grab's with its point (ox, oy) (0..1 of its size, the
//       middle by default) at (x, y), turned rot radians clockwise about it.
//       Fractions of a pixel move it smoothly, its edge is soft, and it follows
//       px.mode. mul scales the colours, tint 0..1 moves them toward r, g, b.
//       With ox = oy = 0, no turn, scale 1 and whole x, y it is px.blit.
//   px.mask(n, M [, a [, invert]]) -> true; false when slot n is empty
//       snapshot n over the canvas by the layer M: 0 leaves the canvas, 255
//       shows the snapshot; a 0..1 scales it. Any drawing becomes a mask
//       through px.capture: letters, a shape, a gradient for a soft wipe.
//
// Bilinear in Q8 on coverage-weighted colours: black is transparent, and an
// average with it would leave a dark rim. A sprite made smaller is averaged
// over up to 4 x 4 samples, or its details would flicker.
// px_raster.h, px_layer.h, px_field.h, px_snapshot.h, px_draw.h, px_sprite.h
// and px_path.h must be included first.
// ============================================================
#ifndef PX_STAMP_H
#define PX_STAMP_H

#include <stdint.h>

static int px_stamp_lua(lua_State *L, unsigned char *fb, int w, int h, int add, PxdCharge charge) {
  static const char who[] = "px.stamp";
  size_t len = 0;
  const unsigned char *s = (const unsigned char *)luaL_checklstring(L, 1, &len);
  if (len < 2 || s[0] < 1 || s[1] < 1 || len != 2 + (size_t)s[0] * s[1] * 3) return luaL_argerror(L, 1, "not a sprite");
  const int sw = s[0], sh = s[1];
  const unsigned char *pix = s + 2;
  const int64_t X = pxd_q8(luaL_checknumber(L, 2)), Y = pxd_q8(luaL_checknumber(L, 3));
  const int t = pxo_table(L, 4);
  const lua_Number sc = pxo_num(L, who, t, "scale", 1, -64, 64);
  lua_Number kx = sc * pxo_num(L, who, t, "sx", 1, -64, 64), ky = sc * pxo_num(L, who, t, "sy", 1, -64, 64);
  if (pxo_bool(L, t, "flip")) kx = -kx;
  kx = kx > 64 ? 64 : kx < -64 ? -64 : kx; ky = ky > 64 ? 64 : ky < -64 ? -64 : ky;
  const int64_t KX = (int64_t)(kx * 4096), KY = (int64_t)(ky * 4096);            // Q12
  const int a = pxr_q8(pxo_num(L, who, t, "a", 1, 0, 1)), tint = pxr_q8(pxo_num(L, who, t, "tint", 0, 0, 1));
  const int mul = (int)(pxo_num(L, who, t, "mul", 1, 0, 4) * 256);
  const int tc[3] = {pxl_num255(pxo_num(L, who, t, "r", 0, 0, 255)), pxl_num255(pxo_num(L, who, t, "g", 0, 0, 255)),
                     pxl_num255(pxo_num(L, who, t, "b", 0, 0, 255))};
  const int64_t OX = (int64_t)(pxo_num(L, who, t, "ox", (lua_Number)0.5, -8, 8) * 65536) * sw;   // the pivot, Q16 sprite px
  const int64_t OY = (int64_t)(pxo_num(L, who, t, "oy", (lua_Number)0.5, -8, 8) * 65536) * sh;
  const unsigned ph = pxo_phase(pxo_num(L, who, t, "rot", 0, -1000, 1000));
  if (a == 0 || (KX < 16 && KX > -16) || (KY < 16 && KY > -16)) return 0;         // thinner than 1/256: nothing
  const int64_t cs = pxo_cos(ph), sn = pxo_cos(ph - 16384u);              // Q15
  // the box on the canvas: its four corners
  int64_t bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
  for (int i = 0; i < 4; i++) {
    const int64_t u = (((i & 1) ? (int64_t)sw << 16 : 0) - OX) * KX >> 12, v = (((i & 2) ? (int64_t)sh << 16 : 0) - OY) * KY >> 12;   // Q16 px
    const int64_t x = X + ((u * cs - v * sn) >> 23), y = Y + ((u * sn + v * cs) >> 23);                                             // Q8
    if (!i || x < bx0) bx0 = x;
    if (!i || x > bx1) bx1 = x;
    if (!i || y < by0) by0 = y;
    if (!i || y > by1) by1 = y;
  }
  bx0 = (bx0 >> 8) - 1; by0 = (by0 >> 8) - 1; bx1 = (bx1 >> 8) + 1; by1 = (by1 >> 8) + 1;
  const int x0 = bx0 < 0 ? 0 : bx0 > w ? w : (int)bx0, y0 = by0 < 0 ? 0 : by0 > h ? h : (int)by0;
  const int x1 = bx1 > w - 1 ? w - 1 : bx1 < -1 ? -1 : (int)bx1, y1 = by1 > h - 1 ? h - 1 : by1 < -1 ? -1 : (int)by1;
  if (x0 > x1 || y0 > y1) return 0;
  // the inverse: a canvas pixel to the sprite, Q16
  const int64_t IX = ((int64_t)1 << 28) / KX, IY = ((int64_t)1 << 28) / KY;                        // 1/k, Q16
  const int64_t A = cs * IX >> 15, B = sn * IX >> 15, C = -(sn * IY >> 15), D = cs * IY >> 15;
  const int64_t ax = IX < 0 ? -IX : IX, ay = IY < 0 ? -IY : IY, worst = ax > ay ? ax : ay;
  const int n = worst <= 65536 * 3 / 2 ? 1 : worst <= 65536 * 5 / 2 ? 2 : worst <= 65536 * 7 / 2 ? 3 : 4;
  if (charge) charge(L, (unsigned long)(x1 - x0 + 1) * (unsigned long)(y1 - y0 + 1) * (unsigned long)(n * n * 2));
  const int nn = n * n;
  for (int y = y0; y <= y1; y++) {
    for (int x = x0; x <= x1; x++) {
      int cov = 0, c0 = 0, c1 = 0, c2 = 0;                 // Q8 sums over the samples
      for (int k = 0; k < nn; k++) {
        const int64_t px = x * 256 + 128 * (2 * (k % n) + 1) / n - X, py = y * 256 + 128 * (2 * (k / n) + 1) / n - Y;   // Q8
        const int64_t u = OX + ((A * px + B * py) >> 8) - 32768, v = OY + ((C * px + D * py) >> 8) - 32768;              // Q16, from the first pixel's middle
        if (u <= -65536 || v <= -65536 || u >= (int64_t)sw << 16 || v >= (int64_t)sh << 16) continue;
        const int iu = (int)(u >> 16), iv = (int)(v >> 16), fu = (int)(u >> 8) & 255, fv = (int)(v >> 8) & 255;
        for (int q = 0; q < 4; q++) {
          const int qx = iu + (q & 1), qy = iv + (q >> 1);
          if (qx < 0 || qy < 0 || qx >= sw || qy >= sh) continue;
          const int wt = ((q & 1) ? fu : 256 - fu) * ((q >> 1) ? fv : 256 - fv);                 // Q16
          const unsigned char *p = &pix[(qy * sw + qx) * 3];
          if (!wt || !(p[0] | p[1] | p[2])) continue;
          cov += wt >> 4; c0 += p[0] * (wt >> 4); c1 += p[1] * (wt >> 4); c2 += p[2] * (wt >> 4);   // Q12
        }
      }
      if (!cov) continue;
      const int cv = cov / nn;                             // Q12, 4096 = whole
      unsigned char *d = &fb[(y * w + x) * 3];
      const int sum[3] = {c0 / nn, c1 / nn, c2 / nn};
      const int keep = 4096 - (cv * a >> 8);
      for (int i = 0; i < 3; i++) {
        int c = (int)((int64_t)sum[i] * mul >> 8);         // Q12, coverage in it
        if (c > cv * 255) c = cv * 255;
        if (tint) c = (int)(((int64_t)c * (256 - tint) + (int64_t)tc[i] * cv * tint) >> 8);
        c = (int)((int64_t)c * a >> 8);
        const int o = add ? d[i] + (c >> 12) : (d[i] * keep + c) >> 12;
        d[i] = (unsigned char)(o > 255 ? 255 : o);
      }
    }
  }
  return 0;
}

// px.mask(n, M [, a [, invert]])
static int px_mask_lua(lua_State *L, unsigned char *fb, int w, int h, PxdCharge charge) {
  const int slot = pxs_slot(L, 1, 0);
  const PxLayer *m = pxl_check(L, 2);
  const int a = lua_isnoneornil(L, 3) ? 256 : pxr_q8(luaL_checknumber(L, 3));
  const int inv = lua_toboolean(L, 4) ? 255 : 0;
  if (m->w != w || m->h != h) return luaL_error(L, "px.mask: the layer is not the canvas's size");
  const unsigned char *b = pxs_buffer(L, slot, (size_t)w * h * 3, 0);
  if (!b) { lua_pushboolean(L, 0); return 1; }
  if (charge) charge(L, (unsigned long)w * h);
  for (int i = 0; i < w * h; i++) {
    const int v = m->v[i] ^ inv, k = ((v + (v >> 7)) * a) >> 8;   // 255 is all of it
    if (!k) continue;
    unsigned char *p = &fb[i * 3];
    const unsigned char *q = &b[i * 3];
    if (k == 256) { p[0] = q[0]; p[1] = q[1]; p[2] = q[2]; }
    else pxr_mix(p, q[0], q[1], q[2], k);
  }
  lua_pushboolean(L, 1);
  return 1;
}

#endif

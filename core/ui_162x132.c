#include "ui_162x132.h"

/* Pyxel 16-color palette (0x00RRGGBB) */
const uint32_t PYXEL_PALETTE_RGB[16] = {
  0x000000u, /* 0: Black */
  0x2B335Fu, /* 1: Dark Blue */
  0x7E2072u, /* 2: Dark Purple */
  0x19959Cu, /* 3: Teal / Dark Green */
  0x8B4852u, /* 4: Brown */
  0x395C98u, /* 5: Slate Blue */
  0xA9C1FFu, /* 6: Light Cyan-Blue */
  0xEEEEEEu, /* 7: White */
  0xD4186Cu, /* 8: Red-Pink */
  0xD38441u, /* 9: Orange */
  0xE9C35Bu, /* 10: Yellow */
  0x70C6A9u, /* 11: Mint Green */
  0x7696DEu, /* 12: Sky Blue */
  0xA3A3A3u, /* 13: Grey */
  0xFF9798u, /* 14: Peach Pink */
  0xEDC7B0u  /* 15: Cream */
};

/* Classic 5x7 ASCII bitmap font for 0x20..0x5F (lowercase maps to 0x41..0x5A) */
static const uint8_t FONT5X7[64][5] = {
  {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
  {0x00,0x00,0x5F,0x00,0x00}, /* '!' */
  {0x00,0x07,0x00,0x07,0x00}, /* '"' */
  {0x14,0x7F,0x14,0x7F,0x14}, /* '#' */
  {0x24,0x2A,0x7F,0x2A,0x12}, /* '$' */
  {0x23,0x13,0x08,0x64,0x62}, /* '%' */
  {0x36,0x49,0x55,0x22,0x50}, /* '&' */
  {0x00,0x05,0x03,0x00,0x00}, /* ''' */
  {0x00,0x1C,0x22,0x41,0x00}, /* '(' */
  {0x00,0x41,0x22,0x1C,0x00}, /* ')' */
  {0x08,0x2A,0x1C,0x2A,0x08}, /* '*' */
  {0x08,0x08,0x3E,0x08,0x08}, /* '+' */
  {0x00,0x50,0x30,0x00,0x00}, /* ',' */
  {0x08,0x08,0x08,0x08,0x08}, /* '-' */
  {0x00,0x60,0x60,0x00,0x00}, /* '.' */
  {0x20,0x10,0x08,0x04,0x02}, /* '/' */
  {0x3E,0x51,0x49,0x45,0x3E}, /* '0' */
  {0x00,0x42,0x7F,0x40,0x00}, /* '1' */
  {0x42,0x61,0x51,0x49,0x46}, /* '2' */
  {0x21,0x41,0x45,0x4B,0x31}, /* '3' */
  {0x18,0x14,0x12,0x7F,0x10}, /* '4' */
  {0x27,0x45,0x45,0x45,0x39}, /* '5' */
  {0x3C,0x4A,0x49,0x49,0x30}, /* '6' */
  {0x01,0x71,0x09,0x05,0x03}, /* '7' */
  {0x36,0x49,0x49,0x49,0x36}, /* '8' */
  {0x06,0x49,0x49,0x29,0x1E}, /* '9' */
  {0x00,0x36,0x36,0x00,0x00}, /* ':' */
  {0x00,0x56,0x36,0x00,0x00}, /* ';' */
  {0x08,0x14,0x22,0x41,0x00}, /* '<' */
  {0x14,0x14,0x14,0x14,0x14}, /* '=' */
  {0x00,0x41,0x22,0x14,0x08}, /* '>' */
  {0x02,0x01,0x51,0x09,0x06}, /* '?' */
  {0x32,0x49,0x79,0x41,0x3E}, /* '@' */
  {0x7E,0x11,0x11,0x11,0x7E}, /* 'A' */
  {0x7F,0x49,0x49,0x49,0x36}, /* 'B' */
  {0x3E,0x41,0x41,0x41,0x22}, /* 'C' */
  {0x7F,0x41,0x41,0x22,0x1C}, /* 'D' */
  {0x7F,0x49,0x49,0x49,0x41}, /* 'E' */
  {0x7F,0x09,0x09,0x09,0x01}, /* 'F' */
  {0x3E,0x41,0x49,0x49,0x7A}, /* 'G' */
  {0x7F,0x08,0x08,0x08,0x7F}, /* 'H' */
  {0x00,0x41,0x7F,0x41,0x00}, /* 'I' */
  {0x20,0x40,0x41,0x3F,0x01}, /* 'J' */
  {0x7F,0x08,0x14,0x22,0x41}, /* 'K' */
  {0x7F,0x40,0x40,0x40,0x40}, /* 'L' */
  {0x7F,0x02,0x04,0x02,0x7F}, /* 'M' */
  {0x7F,0x04,0x08,0x10,0x7F}, /* 'N' */
  {0x3E,0x41,0x41,0x41,0x3E}, /* 'O' */
  {0x7F,0x09,0x09,0x09,0x06}, /* 'P' */
  {0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' */
  {0x7F,0x09,0x19,0x29,0x46}, /* 'R' */
  {0x46,0x49,0x49,0x49,0x31}, /* 'S' */
  {0x01,0x01,0x7F,0x01,0x01}, /* 'T' */
  {0x3F,0x40,0x40,0x40,0x3F}, /* 'U' */
  {0x1F,0x20,0x40,0x20,0x1F}, /* 'V' */
  {0x3F,0x40,0x38,0x40,0x3F}, /* 'W' */
  {0x63,0x14,0x08,0x14,0x63}, /* 'X' */
  {0x07,0x08,0x70,0x08,0x07}, /* 'Y' */
  {0x61,0x51,0x49,0x45,0x43}, /* 'Z' */
  {0x00,0x7F,0x41,0x41,0x00}, /* '[' */
  {0x02,0x04,0x08,0x10,0x20}, /* '\' */
  {0x00,0x41,0x41,0x7F,0x00}, /* ']' */
  {0x04,0x02,0x01,0x02,0x04}, /* '^' */
  {0x40,0x40,0x40,0x40,0x40}  /* '_' */
};

static inline void ui_pset(uint8_t *fb, int x, int y, uint8_t col) {
  if ((unsigned)x < UI_W && (unsigned)y < UI_H) {
    fb[y * UI_W + x] = col;
  }
}

void ui_clear(uint8_t *fb, uint8_t col) {
  for (int i = 0; i < UI_W * UI_H; i++) fb[i] = col;
}

void ui_fill_rect(uint8_t *fb, int x, int y, int w, int h, uint8_t col) {
  if (w <= 0 || h <= 0) return;
  int x0 = x < 0 ? 0 : x;
  int y0 = y < 0 ? 0 : y;
  int x1 = (x + w > UI_W) ? UI_W : (x + w);
  int y1 = (y + h > UI_H) ? UI_H : (y + h);
  for (int yy = y0; yy < y1; yy++) {
    uint8_t *row = &fb[yy * UI_W];
    for (int xx = x0; xx < x1; xx++) row[xx] = col;
  }
}

void ui_draw_rect(uint8_t *fb, int x, int y, int w, int h, uint8_t col) {
  if (w <= 0 || h <= 0) return;
  ui_fill_rect(fb, x, y, w, 1, col);
  ui_fill_rect(fb, x, y + h - 1, w, 1, col);
  ui_fill_rect(fb, x, y, 1, h, col);
  ui_fill_rect(fb, x + w - 1, y, 1, h, col);
}

void ui_draw_line(uint8_t *fb, int x0, int y0, int x1, int y1, uint8_t col) {
  int dx = x1 - x0; if (dx < 0) dx = -dx;
  int dy = y1 - y0; if (dy < 0) dy = -dy;
  int sx = (x0 < x1) ? 1 : -1;
  int sy = (y0 < y1) ? 1 : -1;
  int err = dx - dy;
  for (;;) {
    ui_pset(fb, x0, y0, col);
    if (x0 == x1 && y0 == y1) break;
    int e2 = err * 2;
    if (e2 > -dy) { err -= dy; x0 += sx; }
    if (e2 <  dx) { err += dx; y0 += sy; }
  }
}

void ui_draw_text(uint8_t *fb, int x, int y, const char *s, uint8_t fg, int scale) {
  if (scale < 1) scale = 1;
  int cx = x;
  for (int i = 0; s[i] != '\0'; i++) {
    uint8_t ch = (uint8_t)s[i];
    if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 'a' + 'A');
    int gi = (ch >= 0x20 && ch <= 0x5F) ? (int)(ch - 0x20) : 0;
    const uint8_t *cols = FONT5X7[gi];
    for (int col = 0; col < 5; col++) {
      uint8_t bits = cols[col];
      for (int row = 0; row < 7; row++) {
        if ((bits >> row) & 1u) {
          if (scale == 1) ui_pset(fb, cx + col, y + row, fg);
          else ui_fill_rect(fb, cx + col * scale, y + row * scale, scale, scale, fg);
        }
      }
    }
    cx += 6 * scale;
  }
}

static void fmt_u2(char *p, uint32_t v) {
  p[0] = (char)('0' + ((v / 10u) % 10u));
  p[1] = (char)('0' + (v % 10u));
}

static int fmt_uint(char *p, uint32_t v) {
  char tmp[12];
  int n = 0;
  if (v == 0u) { p[0] = '0'; return 1; }
  while (v > 0u && n < 10) {
    tmp[n++] = (char)('0' + (v % 10u));
    v /= 10u;
  }
  for (int i = 0; i < n; i++) p[i] = tmp[n - 1 - i];
  return n;
}

static void fmt_note_name(int16_t midi, char *buf) {
  static const char *NAMES[12] = {"C-","C#","D-","D#","E-","F-","F#","G-","G#","A-","A#","B-"};
  if (midi < 0 || midi > 127) {
    buf[0] = '-'; buf[1] = '-'; buf[2] = '-'; buf[3] = '\0';
    return;
  }
  const char *nm = NAMES[midi % 12];
  int oct = (midi / 12) - 1;
  buf[0] = nm[0];
  buf[1] = nm[1];
  if (oct < 0) { buf[2] = '-'; buf[3] = '\0'; }
  else { buf[2] = (char)('0' + oct); buf[3] = '\0'; }
}

void ui_render_162x132(uint8_t *fb, const PyMmlEngine *eng, const PyUiState *ui) {
  ui_clear(fb, 0);

  if (eng->bank.song_count == 0u) {
    ui_draw_text(fb, 15, 60, "NO MML SONGS FOUND", 8, 1);
    return;
  }

  const PySongDef *s = &eng->bank.songs[eng->cur_song];
  bool fullScope = ui ? ui->full_scope : false;
  uint8_t volPct = ui ? ui->volume_pct : 100u;
  bool spkOn = ui ? ui->spk_on : true;

  /* 1. Header bar (y=0..11) */
  ui_fill_rect(fb, 0, 0, UI_W, 12, 1);
  ui_fill_rect(fb, 0, 12, UI_W, 1, 5);

  char hdr[20];
  int pos = 0;
  pos += fmt_uint(hdr + pos, (uint32_t)(eng->cur_song + 1));
  hdr[pos++] = '/';
  pos += fmt_uint(hdr + pos, (uint32_t)eng->bank.song_count);
  hdr[pos++] = ' ';
  for (int i = 0; i < 11 && s->title[i] != '\0' && pos < 15; i++) {
    hdr[pos++] = s->title[i];
  }
  hdr[pos] = '\0';
  ui_draw_text(fb, 2, 3, hdr, 6, 1);

  ui_draw_text(fb, 102, 3, "SPK", spkOn ? 11 : 13, 1);

  char vbuf[8];
  int vp = 0;
  vbuf[vp++] = 'V'; vbuf[vp++] = ':';
  if (volPct >= 100u) {
    vbuf[vp++] = '1'; vbuf[vp++] = '0'; vbuf[vp++] = '0';
  } else {
    fmt_u2(vbuf + vp, volPct);
    vp += 2;
  }
  vbuf[vp] = '\0';
  ui_draw_text(fb, 126, 3, vbuf, 10, 1);

  /* 2. Transport & timing bar (y=13..22) */
  ui_draw_text(fb, 2, 15, eng->playing ? "PLAY" : "PAUS", eng->playing ? 11 : 8, 1);

  uint32_t elMs = pm_elapsed_ms(eng);
  uint32_t elSec = elMs / 1000u;
  uint32_t totSec = s->durMs / 1000u;
  char tbuf[14];
  fmt_u2(tbuf + 0, elSec / 60u); tbuf[2] = ':';
  fmt_u2(tbuf + 3, elSec % 60u); tbuf[5] = '/';
  fmt_u2(tbuf + 6, totSec / 60u); tbuf[8] = ':';
  fmt_u2(tbuf + 9, totSec % 60u); tbuf[11] = '\0';
  ui_draw_text(fb, 30, 15, tbuf, 7, 1);

  char chbuf[10];
  fmt_u2(chbuf + 0, s->chCount);
  chbuf[2] = 'C'; chbuf[3] = 'H'; chbuf[4] = '\0';
  ui_draw_text(fb, 104, 15, chbuf, 13, 1);

  char kbuf[6];
  int kp = fmt_uint(kbuf, eng->sample_rate / 1000u);
  kbuf[kp++] = 'K'; kbuf[kp] = '\0';
  ui_draw_text(fb, 136, 15, kbuf, 12, 1);
  ui_fill_rect(fb, 0, 23, UI_W, 1, 1);

  /* 3. Visualizer Body (y=24..119) */
  if (fullScope) {
    int bx = 3, by = 25, bw = 156, bh = 93;
    int cy = by + bh / 2;
    ui_draw_rect(fb, bx, by, bw, bh, 5);
    ui_fill_rect(fb, bx + 1, cy, bw - 2, 1, 1);
    ui_fill_rect(fb, bx + 1, cy - 22, bw - 2, 1, 1);
    ui_fill_rect(fb, bx + 1, cy + 22, bw - 2, 1, 1);

    int prevX = bx + 2;
    int prevY = cy - (eng->scope_snap[0] * 40) / 64;
    if (prevY < by + 2) prevY = by + 2;
    if (prevY > by + bh - 3) prevY = by + bh - 3;

    for (int i = 1; i < PM_SCOPE_POINTS; i++) {
      int x = bx + 2 + (i * (bw - 5)) / (PM_SCOPE_POINTS - 1);
      int y = cy - (eng->scope_snap[i] * 40) / 64;
      if (y < by + 2) y = by + 2;
      if (y > by + bh - 3) y = by + bh - 3;
      ui_draw_line(fb, prevX, prevY, x, y, 11);
      ui_draw_line(fb, prevX, prevY + 1, x, y + 1, 3);
      prevX = x;
      prevY = y;
    }
  } else {
    int visibleCh = (int)s->chCount;
    if (visibleCh > 16) visibleCh = 16;
    bool twoCols = visibleCh > 8;
    for (int i = 0; i < visibleCh; i++) {
      int col = twoCols ? (i / 8) : 0;
      int row = i % 8;
      int x = 3 + col * 79;
      int y = 25 + row * 8;

      char line[7];
      if (twoCols) {
        line[0] = (char)('1' + (i % 9));
        if (i >= 9) line[0] = (char)('A' + (i - 9));
        line[1] = eng->ch_mute[i] ? 'M' : ':';
        fmt_note_name(eng->ch_note[i], line + 2);
      } else {
        fmt_u2(line, (uint32_t)(i + 1));
        line[2] = eng->ch_mute[i] ? 'M' : ':';
        fmt_note_name(eng->ch_note[i], line + 3);
      }
      ui_draw_text(fb, x, y, line, eng->ch_mute[i] ? 13 : 10, 1);

      int labelW = twoCols ? 31 : 37;
      int barMax = twoCols ? 44 : 118;
      int barX = x + labelW;
      ui_fill_rect(fb, barX, y + 1, barMax, 5, 1);
      int barW = ((int)eng->ch_level[i] * barMax) / 255;
      if (barW > 0) {
        uint8_t bcol = eng->ch_mute[i] ? 5 : (barW > (barMax * 3) / 4 ? 8 : (barW > barMax / 2 ? 10 : 11));
        ui_fill_rect(fb, barX, y + 1, barW, 5, bcol);
      }
    }

    int bx = 3, by = 91, bw = 156, bh = 28;
    int cy = by + bh / 2;
    ui_draw_rect(fb, bx, by, bw, bh, 5);
    ui_fill_rect(fb, bx + 1, cy, bw - 2, 1, 1);

    int prevX = bx + 2;
    int prevY = cy - (eng->scope_snap[0] * 11) / 64;
    if (prevY < by + 2) prevY = by + 2;
    if (prevY > by + bh - 3) prevY = by + bh - 3;

    for (int i = 1; i < PM_SCOPE_POINTS; i++) {
      int x = bx + 2 + (i * (bw - 5)) / (PM_SCOPE_POINTS - 1);
      int y = cy - (eng->scope_snap[i] * 11) / 64;
      if (y < by + 2) y = by + 2;
      if (y > by + bh - 3) y = by + bh - 3;
      ui_draw_line(fb, prevX, prevY, x, y, 6);
      prevX = x;
      prevY = y;
    }
  }

  /* 4. Footer progress bar (y=121..131) */
  ui_fill_rect(fb, 0, 121, UI_W, 11, 1);
  int px = 3, py = 124, pw = 156, ph = 5;
  ui_fill_rect(fb, px, py, pw, ph, 0);
  if (s->durMs > 0u) {
    uint32_t clamped = elMs > s->durMs ? s->durMs : elMs;
    int fillW = (int)((clamped * (uint32_t)pw) / s->durMs);
    if (fillW > 0) {
      ui_fill_rect(fb, px, py, fillW, ph, 11);
    }
  }
}

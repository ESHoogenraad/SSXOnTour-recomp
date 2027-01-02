/* HUD at the screen edges: the layout rules (vkr_hud.c), without the
 * renderer's state, so they can be tested (tests/hud_layout_test.c).
 * Boxes are in guest pixels (640x480). half: 0, or in split screen the
 * player's half the box lies in, 1 the left and 2 the right one. */
#ifndef VKR_HUD_H
#define VKR_HUD_H

#define HUD_TOUCH_PX  4.0f             /* gap still counted as touching */
#define HUD_MOTION_PX 24.0f            /* sideways drift allowed against last frame:
                                          the music notification slides in ~8 px a frame */
#define HUD_PIECE_MAX 0.45f            /* of the guest width; the notification body is 0.36 */
#define HUD_MAX_BOXES 2048             /* a race in split screen draws up to ~700 */
#define HUD_CONFIRM   30               /* frames (0.5 s) a new placement must hold before it is taken:
                                          a passing trick name merged with the speed readout for 14 */
#define HUD_FLICKER   90               /* a change undone within this many frames is a flicker */

typedef struct { float x0, x1, y0, y1; int half; int layer; } HudBox;
/* shift: the placement in use; pending/pend_n: a different placement and
 * for how many frames in a row the element's box has asked for it;
 * changed: the frame the placement last changed, from: what it was before
 * (the flicker report). */
typedef struct { HudBox b; float shift, pending, from; int pend_n; unsigned changed; } HudGroup;
/* The elements of the last frame and those of this one so far. */
typedef struct { HudGroup last[HUD_MAX_BOXES], now[HUD_MAX_BOXES]; int nlast, nnow; unsigned frame; } HudLayout;

int   hud_near(const HudBox *a, const HudBox *b, float dx);
/* 1: the two pieces belong to the same element. */
int   hud_touch(const HudBox *a, const HudBox *b);
/* The NDC x offset for an element's box on a guest screen gw wide; sq is the
 * shaders' squeeze2d, margin the inset (0..1) of the way to the edge. */
float hud_place(const HudBox *b, float gw, float sq, float margin);
/* hud_place for an element whose placement is cur: an element at an edge
 * holds it until its centre is well past the third's line. */
float hud_place_kept(const HudBox *b, float cur, float gw, float sq, float margin);
/* Split screen: sets each piece's half (0: shared by both players). */
void  hud_halves(HudBox *box, int n, float gw);
/* Joins n pieces (n <= HUD_MAX_BOXES) on a guest screen gw wide into
 * elements; writes each element's box to group[], each piece's element to
 * of[], and returns how many. */
int   hud_group(const HudBox *box, int n, float gw, HudBox *group, int *of);
/* Places n pieces drawn together, in split screen by each player's half: their
 * elements (added to l->now), and each piece's NDC x offset, its element's. */
void  hud_layout(HudLayout *l, HudBox *box, int n, int split, float gw, float sq, float margin, float *shift);
/* The frame is over. After one without a layout (a menu was up) every element
 * is placed afresh. */
void  hud_layout_flip(HudLayout *l);

#endif

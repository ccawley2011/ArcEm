/* (c) David Alan Gilbert 1995-1999 - see Readme file for copying info
   Nintendo 3DS version by Cameron Cawley, 2026 */
/* Display and keyboard interface for the Arc emulator */

#include <string.h>

#include "../armdefs.h"
#include "../arch/armarc.h"
#include "../arch/ControlPane.h"
#include "../arch/dbugsys.h"
#include "../arch/keyboard.h"
#include "../arch/displaydev.h"
#include "../dagstandalone.h"
#include "../eventq.h"

#include <3ds.h>
#include <citro2d.h>

#define MaxVideoWidth 1024
#define MaxVideoHeight 1024

static C2D_TexSurface screen, mouse;
static bool screen_dirty = false;

static C3D_RenderTarget *top_screen, *touch_screen;
static float xscale = 0.5f, yscale = 0.5f;
static float xoffset = 40.f, yoffset = 0.f;

/* Ensure enough heap memory is available to emulate a machine with 16M RAM. */
u32 __ctru_heap_size        = 48 * 1024 * 1024;
u32 __ctru_linear_heap_size = 8 * 1024 * 1024;

/* Standard display device, 16bpp */

#define SDD_HostColour uint16_t
#define SDD_Name(x) sdd16_##x
#define SDD_RowsAtOnce 1
#define SDD_Row SDD_HostColour *
#define SDD_DisplayDev SDD16_DisplayDev

static SDD_HostColour SDD_Name(Host_GetColour)(ARMul_State *state,uint_fast16_t col)
{
  uint_fast16_t r, g, b;
  UNUSED_VAR(state);
  /* Convert from XBGR to RGBA */
  r = (col & 0x00f) << 12;
  g = (col & 0x0f0) << 4;
  b = (col & 0xf00) >> 4;
  return r | g | b | 0xf;
}

static bool SDD_Name(Host_ChangeMode)(ARMul_State *state,int width,int height,int hz);

static inline SDD_Row SDD_Name(Host_BeginRow)(ARMul_State *state,int row,int offset)
{
  size_t pitch;
  void *buffer = C2D_TexSurfaceGetBuffer(screen, &pitch);
  UNUSED_VAR(state);
  return ((SDD_Row)(void *) ((uint8_t *)buffer + pitch*row))+offset;
}

static inline void SDD_Name(Host_EndRow)(ARMul_State *state,SDD_Row *row)
{
  /* nothing */
  UNUSED_VAR(state);
  UNUSED_VAR(row);
}

static inline void SDD_Name(Host_BeginUpdate)(ARMul_State *state,SDD_Row *row,unsigned int count)
{
  UNUSED_VAR(state);
  UNUSED_VAR(row);
  UNUSED_VAR(count);
  screen_dirty = true;
}

static inline void SDD_Name(Host_EndUpdate)(ARMul_State *state,SDD_Row *row)
{
  /* nothing */
  UNUSED_VAR(state);
  UNUSED_VAR(row);
}

static inline void SDD_Name(Host_SkipPixels)(ARMul_State *state,SDD_Row *row,unsigned int count)
{
  UNUSED_VAR(state);
  (*row) += count;
}

static inline void SDD_Name(Host_WritePixel)(ARMul_State *state,SDD_Row *row,SDD_HostColour pix)
{
  UNUSED_VAR(state);
  *(*row)++ = pix;
}

static inline void SDD_Name(Host_WritePixels)(ARMul_State *state,SDD_Row *row,SDD_HostColour pix,unsigned int count)
{
  UNUSED_VAR(state);
  while(count--) *(*row)++ = pix;
}

static void SDD_Name(Host_PollDisplay)(ARMul_State *state);

#include "../arch/stddisplaydev.c"

static inline float CalculateScale(float width, float height) {
  const float screenAspect = 400.f / 240.f;
  float rectAspect = width / height;

  if (screenAspect > rectAspect)
    return 240.f / height;
  else
    return 400.f / width;
}

static bool SDD_Name(Host_ChangeMode)(ARMul_State *state,int width,int height,int hz)
{
  UNUSED_VAR(hz);

  if (width > MaxVideoWidth || height > MaxVideoHeight) {
    ControlPane_Error(false,"Resize_Window: new size (%d, %d) exceeds maximum (%d, %d)",
        width, height, MaxVideoWidth, MaxVideoHeight);
    return false;
  }

  HD.XScale = 1;
  HD.YScale = 1;
  HD.Width = width;
  HD.Height = height;

  C2D_TexSurfaceSetViewableArea(screen, 0, 0, width, height);
  screen_dirty = true;

  /* Try and detect rectangular pixel modes */
  if (width >= height*2) {
     xscale = yscale = CalculateScale(width, height * 2);
     yscale *= 2;
  } else if (height >= width) {
     xscale = yscale = CalculateScale(width * 2, height);
     xscale *= 2;
  } else {
     xscale = yscale = CalculateScale(width, height);
  }

  xoffset = (400.f - (width * xscale)) / 2.f;
  yoffset = (240.f - (height * yscale)) / 2.f;

  return true;
}

/* Refresh the mouse's image */
static bool SDD_Name(RefreshMouse)(ARMul_State *state) {
  int x,y,offset, pix;
  int memptr;
  int Width = 32;
  int Height = ((int)VIDC.Vert_CursorEnd - (int)VIDC.Vert_CursorStart);
  SDD_HostColour cursorPal[4];
  SDD_HostColour *dst;
  size_t pitch;

  if (Height <= 0) return false;

  C2D_TexSurfaceSetViewableArea(mouse, 0, 0, Width, Height);

  /* Cursor palette */
  cursorPal[0] = 0;
  for(x=0; x<3; x++) {
    cursorPal[x+1] = SDD_Name(Host_GetColour)(state,VIDC.CursorPalette[x]);
  }

  offset=0;
  memptr=MEMC.Cinit*16;
  dst = (SDD_HostColour *)C2D_TexSurfaceGetBuffer(mouse, &pitch);
  for(y=0;y<Height;y++) {
    if (offset<512*1024) {
      ARMword tmp[2];

      tmp[0]=MEMC.PhysRam[memptr/4];
      tmp[1]=MEMC.PhysRam[memptr/4+1];

      for(x=0;x<32;x++) {
        pix = ((tmp[x/16]>>((x & 15)*2)) & 3);
        dst[x] = cursorPal[pix];
      } /* x */
      dst = (SDD_HostColour *)(void *) ((uint8_t *)dst + pitch);
    } else break;
    memptr+=8;
    offset+=8;
  }; /* y */

  C2D_TexSurfaceUpload(mouse);
  return true;
} /* RefreshMouse */

static void SDD_Name(Host_PollDisplay)(ARMul_State *state)
{
  int HorizPos, VertPos;
  bool has_mouse;

  C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
  C2D_TargetClear(top_screen, 0);
  C2D_TargetClear(touch_screen, 0);

  if (screen_dirty)
    C2D_TexSurfaceUpload(screen);
  screen_dirty = false;

  DisplayDev_GetCursorPos(state,&HorizPos,&VertPos);
  has_mouse = SDD_Name(RefreshMouse)(state);

  C2D_SceneBegin(top_screen);
  C2D_DrawImageAt(C2D_TexSurfaceGetImage(screen), xoffset, yoffset,
                  0.0f, NULL, xscale, yscale);
  if (has_mouse)
    C2D_DrawImageAt(C2D_TexSurfaceGetImage(mouse), xoffset+(HorizPos*xscale), yoffset+(VertPos*yscale),
                    0.0f, NULL, xscale, yscale);

  C2D_SceneBegin(touch_screen);
  // TODO: Render stuff on the touch screen

  C3D_FrameEnd(0);
}

#undef SDD_HostColour
#undef SDD_Name
#undef SDD_RowsAtOnce
#undef SDD_Row
#undef SDD_DisplayDev


/*-----------------------------------------------------------------------------*/
bool
DisplayDev_Init(ARMul_State *state)
{
  /* TODO: Resize these on the fly? */
  screen = C2D_TexSurfaceCreate(MaxVideoWidth, MaxVideoHeight, GPU_RGBA4, false);
  mouse = C2D_TexSurfaceCreate(64, MaxVideoHeight, GPU_RGBA4, false);

  if (!screen || !mouse) {
    ControlPane_Error(false,"Failed to allocate texture surfaces\n");
    return false;
  }

  C2D_TexSurfaceSetWrap(screen, GPU_CLAMP_TO_BORDER, GPU_CLAMP_TO_BORDER);
  C2D_TexSurfaceSetWrap(mouse, GPU_CLAMP_TO_BORDER, GPU_CLAMP_TO_BORDER);

  C2D_TexSurfaceSetFilter(screen, GPU_NEAREST, GPU_LINEAR);
  C2D_TexSurfaceSetFilter(mouse, GPU_NEAREST, GPU_LINEAR);

  /* Setup display and cursor bitmaps */
  return DisplayDev_Set(state,&SDD16_DisplayDev);
}

/*-----------------------------------------------------------------------------*/

typedef struct {
  u32 sym;
  arch_key_id kid;
} button_to_arch_key;

/* TODO: Provide a GUI for remapping the buttons */
static const button_to_arch_key button_to_arch_key_map[] = {
  { KEY_LEFT,  ARCH_KEY_left      },
  { KEY_DOWN,  ARCH_KEY_down      },
  { KEY_RIGHT, ARCH_KEY_right     },
  { KEY_UP,    ARCH_KEY_up        },
  { KEY_L,     ARCH_KEY_shift_r   },
  { KEY_R,     ARCH_KEY_control_r },
  { KEY_Y,     ARCH_KEY_button_1  },
  { KEY_B,     ARCH_KEY_button_2  },
  { KEY_A,     ARCH_KEY_button_3  },
  { KEY_X,     ARCH_KEY_space     },
  { 0, 0 }
};

static void ProcessButtons(ARMul_State *state, u32 pressed, u32 released) {
  const button_to_arch_key *btak;
  for (btak = button_to_arch_key_map; btak->sym; btak++) {
    if (pressed & btak->sym)
      keyboard_key_changed(&KBD, btak->kid, false);
    if (released & btak->sym)
      keyboard_key_changed(&KBD, btak->kid, true);
  }
} /* ProcessButtons */

/*-----------------------------------------------------------------------------*/
int
Kbd_PollHostKbd(ARMul_State *state)
{
  u32 pressed, released;
  circlePosition pos;
  int xdiff, ydiff;

  if (!aptMainLoop()) {
    ARMul_Exit(state, 0);
    return 0;
  }

  hidScanInput();

  pressed = hidKeysDown();
  released = hidKeysUp();
  ProcessButtons(state, pressed, released);

  hidCircleRead(&pos);

  xdiff = pos.dx / 16;
  ydiff = pos.dy / 16;

#ifdef DEBUG_MOUSEMOVEMENT
  dbug_kbd("MouseMoved: xdiff = %d  ydiff = %d\n",
           xdiff, ydiff);
#endif

  if (xdiff > 63)
    xdiff=63;
  if (xdiff < -63)
    xdiff=-63;

  if (ydiff>63)
    ydiff=63;
  if (ydiff<-63)
    ydiff=-63;

  KBD.MouseXCount = xdiff & 127;
  KBD.MouseYCount = ydiff & 127;

  return 0;
}


int main(int argc,char *argv[]) {
  int exit_code;
  u8 model = 0;

  osSetSpeedupEnable(true);
  gfxInit(GSP_RGBA4_OES,GSP_RGB565_OES,false);
#ifndef NDEBUG
  consoleInit(GFX_BOTTOM, NULL);
#endif
  romfsInit();

  if (R_SUCCEEDED(cfguInit())) {
    CFGU_GetSystemModel(&model);
    gfxSetWide(model != CFG_MODEL_2DS);
    cfguExit();
  }

  /* TODO: Check for errors! */

  C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
  C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
  C2D_Prepare();

  /* TODO: Add variant accepting custom formats to citro2d */
  if (gfxIsWide()) {
    top_screen = C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, GSP_SCREEN_HEIGHT_TOP_2X, GPU_RB_RGBA4, -1);
  } else {
    top_screen = C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, GSP_SCREEN_HEIGHT_TOP, GPU_RB_RGBA4, -1);
  }
  C3D_RenderTargetSetOutput(top_screen, GFX_TOP, GFX_LEFT,
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA4) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA4) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));

  touch_screen = C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, GSP_SCREEN_HEIGHT_TOP, GPU_RB_RGB565, -1);
  C3D_RenderTargetSetOutput(touch_screen, GFX_BOTTOM, GFX_LEFT,
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));

  exit_code = dagstandalone(argc, argv);

  if (top_screen)
    C3D_RenderTargetDelete(top_screen);
  if (touch_screen)
    C3D_RenderTargetDelete(touch_screen);
  C2D_Fini();
  C3D_Fini();

  romfsExit();
  gfxExit();

  return exit_code;
}

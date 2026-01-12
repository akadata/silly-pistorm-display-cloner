//
//  Silly Display Cloner (HiRes-capable refactor)
//  Shows the PI display on AMIGA OCS/ECS video
//
//  Based on upstream:
//    https://github.com/captain-amygdala/silly-pistorm-display-cloner
//
//  Notes:
//  - Refactored to support variable WIDTH/HEIGHT/PLANES via macros
//  - Uses dynamic buffers (enables 320x256 PAL and hires experiments)
//  - Keeps DispmanX capture path (vc_dispmanx_snapshot)
//

#include "ps_protocol.h"
#include <bcm_host.h>
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <syslog.h>
#include <unistd.h>

// ------------------------------
// Amiga custom chip registers
// ------------------------------
#define VPOSR 0xDFF004
#define INTREQR 0xDFF01E
#define DSKPTH 0xDFF020
#define DSKLEN 0xDFF024
#define LISAID 0xDFF07C
#define COP1LCH 0xDFF080
#define COP1LCL 0xDFF082
#define COPJMP1 0xDFF088
#define DIWSTRT 0xDFF08E
#define DIWSTOP 0xDFF090
#define DDFSTRT 0xDFF092
#define DDFSTOP 0xDFF094
#define DMACON 0xDFF096
#define INTENA 0xDFF09A
#define INTREQ 0xDFF09C
#define ADKCON 0xDFF09E
#define BPLCON0 0xDFF100
#define BPLCON1 0xDFF102
#define BPLCON2 0xDFF104
#define BPL1MOD 0xDFF108
#define BPL2MOD 0xDFF10A
#define COLOR0 0xDFF180
#define COLOR1 0xDFF182
#define COLOR2 0xDFF184
#define COLOR3 0xDFF186
#define COLOR4 0xDFF188
#define COLOR5 0xDFF18A
#define COLOR6 0xDFF18C
#define COLOR7 0xDFF18E
#define COLOR8 0xDFF190
#define COLOR9 0xDFF192
#define COLOR10 0xDFF194
#define COLOR11 0xDFF196
#define COLOR12 0xDFF198
#define COLOR13 0xDFF19A
#define COLOR14 0xDFF19C
#define COLOR15 0xDFF19E

#define BPL1PTH 0xdff0e0
#define BPL1PTL 0xdff0e2
#define BPL2PTH 0xdff0e4
#define BPL2PTL 0xdff0e6
#define BPL3PTH 0xdff0e8
#define BPL3PTL 0xdff0eA
#define BPL4PTH 0xdff0eC
#define BPL4PTL 0xdff0eE
#define BPL5PTH 0xdff0F0
#define BPL5PTL 0xdff0F2
#define BPL6PTH 0xdff0F4
#define BPL6PTL 0xdff0F6

// Chip RAM bases (written via ps_protocol)
#define COPBASE 0x0000
#define BP1BASE 0x1000
#define BP2BASE (BP1BASE + 0x28)
#define BP3BASE (BP2BASE + 0x28)
#define BP4BASE (BP3BASE + 0x28)
#define BP5BASE (BP4BASE + 0x28)
#define BP6BASE (BP5BASE + 0x28)

// ------------------------------
// Mode selection
// ------------------------------
// Set these for the mode desired.
//
// PAL-ish lores:
//   WIDTH=320 HEIGHT=256 PLANES=4 HIRES=0 LACE=0
//
// HiRes stepping stone:
//   WIDTH=640 HEIGHT=256 PLANES=4 HIRES=1 LACE=0
//
// Interlace experiment (needs proper DIWSTOP encoding beyond 256 lines):
//   WIDTH=640 HEIGHT=512 PLANES=2 HIRES=1 LACE=1  (recommended start)
//
#ifndef WIDTH
#define WIDTH 640
#endif
#ifndef HEIGHT
#define HEIGHT 256
#endif
#ifndef PLANES
#define PLANES 4
#endif
#ifndef HIRES
#define HIRES 1
#endif
#ifndef LACE
#define LACE 1
#endif

// Derived sizes
#define BPR (WIDTH / 8)                 // bytes per row per plane
#define BPL (BPR * PLANES)              // bytes per row across all planes (interleaved)
#define PLANAR_BYTES (BPL * HEIGHT)
#define FBSTRIDE_BYTES (WIDTH * 2)      // RGB565
#define FB_BYTES (WIDTH * HEIGHT * 2)
#define EIGHT_BYTES (WIDTH * HEIGHT)

// Display window positioning (tuned for classic PAL-ish timing)
// For NTSC or other timings, adjust these.
#ifndef XSTRT
#define XSTRT 129
#endif
#ifndef YSTRT
#define YSTRT 44
#endif
#define XSTOP (XSTRT + WIDTH)
#define YSTOP (YSTRT + HEIGHT)

// Horizontal data-fetch resolution constant for DDFSTRT/DDFSTOP
// RES=8 lores, RES=4 hires
#if HIRES
#define RES 4
#else
#define RES 8
#endif

#ifndef HSTRT
#define HSTRT 129
#endif

// ------------------------------
// Buffers
// ------------------------------
static unsigned char *fbdata;
static unsigned char *planar;
static unsigned char *eight;

// ------------------------------
// Helpers
// ------------------------------
static void fb2grey(void *dest, uint16_t *src, uint16_t x, uint16_t y,
                    uint16_t shift) {
  for (uint32_t i = 0; i < (uint32_t)x * (uint32_t)y; i++) {
    int16_t R = (src[i] & 0xF800) >> 11;
    int16_t G = (src[i] & 0x07E0) >> 5;
    int16_t B = (src[i] & 0x001F);
    uint8_t grey = (uint8_t)(R * 0.3 + G * 0.58 + B * 0.11);
    *(uint8_t *)(dest + i) = (uint8_t)(grey >> shift);
  }
}

// Chunky-to-planar (interleaved planes per scanline)
static void c2p(unsigned char *source, unsigned char *dest,
                unsigned int width, unsigned int height, unsigned int planes) {
  const unsigned int bpr = width / 8;
  const unsigned int bpl = bpr * planes;

  for (unsigned int y = 0; y < height; y++) {
    for (unsigned int x = 0; x < width; x++) {
      unsigned int mask = 0x80u >> (x & 7u);
      unsigned int offset = x / 8u;
      unsigned char chunkypix = source[x];

      for (unsigned int p = 0; p < planes; p++) {
        unsigned char *bytep = &dest[p * bpr + offset];
        if (chunkypix & (1u << p))
          *bytep |= mask;
        else
          *bytep &= (unsigned char)~mask;
      }
    }

    source += width;
    dest += bpl;
  }
}

static void setup_amiga_video(void) {
  // Overlay off (kick out ROM overlay so chipmem visible)
  write8(0xbfe201, 0x0101); // CIA OVL
  write8(0xbfe001, 0x0000); // CIA OVL LOW

  write16(DMACON, 0x0000); // dma stop

  // BPLCON0 layout: bits 12-14 = number of bitplanes, HIRES=0x8000, LACE=0x0004
  uint16_t bplcon0 = (uint16_t)(PLANES << 12);
  if (HIRES)
    bplcon0 |= 0x8000;
  if (LACE)
    bplcon0 |= 0x0004;
  write16(BPLCON0, bplcon0);

  write16(BPLCON1, 0x0000);
  write16(BPLCON2, 0x0000);

  // Interleaved planar layout: each scanline is PLANES * BPR bytes
  // Modulo = bytes to add at end of scanline for each plane fetch.
  // With interleaved layout, modulo should skip (PLANES-1) plane blocks.
  write16(BPL1MOD, (uint16_t)(BPR * (PLANES - 1)));
  write16(BPL2MOD, (uint16_t)(BPR * (PLANES - 1)));

  // Data fetch start/stop
  write16(DDFSTRT, (uint16_t)(HSTRT / 2 - RES));
  write16(DDFSTOP, (uint16_t)((HSTRT / 2 - RES) + (8 * ((WIDTH / 16) - 1))));

  // Display window
  // NOTE: DIWSTOP encoding becomes trickier beyond 256 lines.
  // This classic "-256 trick" works for common PAL-ish windows.
  write16(DIWSTRT, (uint16_t)(XSTRT + (YSTRT * 256)));
  write16(DIWSTOP, (uint16_t)((XSTOP - 256) + ((YSTOP - 256) * 256)));

  // Greyscale palette for up to 4 planes (16 colours)
  write16(COLOR0, 0x0000);
  write16(COLOR1, 0x1111);
  write16(COLOR2, 0x2222);
  write16(COLOR3, 0x3333);
  write16(COLOR4, 0x4444);
  write16(COLOR5, 0x5555);
  write16(COLOR6, 0x6666);
  write16(COLOR7, 0x7777);
  write16(COLOR8, 0x8888);
  write16(COLOR9, 0x9999);
  write16(COLOR10, 0xAAAA);
  write16(COLOR11, 0xBBBB);
  write16(COLOR12, 0xCCCC);
  write16(COLOR13, 0xDDDD);
  write16(COLOR14, 0xEEEE);
  write16(COLOR15, 0xFFFF);

  // Copper list: point planes 1..4 at BP1BASE..BP4BASE (interleaved)
  uint32_t addr = COPBASE;

  write16(addr, BPL1PTH);
  addr += 2;
  write16(addr, 0x0000);
  addr += 2;
  write16(addr, BPL1PTL);
  addr += 2;
  write16(addr, BP1BASE);
  addr += 2;

  write16(addr, BPL2PTH);
  addr += 2;
  write16(addr, 0x0000);
  addr += 2;
  write16(addr, BPL2PTL);
  addr += 2;
  write16(addr, BP2BASE);
  addr += 2;

  write16(addr, BPL3PTH);
  addr += 2;
  write16(addr, 0x0000);
  addr += 2;
  write16(addr, BPL3PTL);
  addr += 2;
  write16(addr, BP3BASE);
  addr += 2;

  write16(addr, BPL4PTH);
  addr += 2;
  write16(addr, 0x0000);
  addr += 2;
  write16(addr, BPL4PTL);
  addr += 2;
  write16(addr, BP4BASE);
  addr += 2;

  // End copper list
  write16(addr, 0xFFFF);
  addr += 2;
  write16(addr, 0xFFFE);
  addr += 2;

  // Start copper + DMA
  write32(COP1LCH, COPBASE);
  write16(COPJMP1, (uint16_t)COPBASE);

  // DMACON: enable copper, bitplane, DMA master
  // 0x8390 matches upstream behaviour
  write16(DMACON, 0x8390);
}

static int process(void) {
  DISPMANX_DISPLAY_HANDLE_T display;
  DISPMANX_MODEINFO_T display_info;
  DISPMANX_RESOURCE_HANDLE_T screen_resource;
  uint32_t image_ptr;
  VC_RECT_T rect;

  bcm_host_init();

  display = vc_dispmanx_display_open(0);
  if (!display) {
    syslog(LOG_ERR, "Unable to open primary display");
    return -1;
  }

  if (vc_dispmanx_display_get_info(display, &display_info)) {
    syslog(LOG_ERR, "Unable to get primary display information");
    vc_dispmanx_display_close(display);
    return -1;
  }
  syslog(LOG_INFO, "Primary display is %d x %d", display_info.width,
         display_info.height);

  screen_resource =
      vc_dispmanx_resource_create(VC_IMAGE_RGB565, WIDTH, HEIGHT, &image_ptr);
  if (!screen_resource) {
    syslog(LOG_ERR, "Unable to create screen buffer");
    vc_dispmanx_display_close(display);
    return -1;
  }

  vc_dispmanx_rect_set(&rect, 0, 0, WIDTH, HEIGHT);

  // Allocate buffers
  fbdata = (unsigned char *)malloc(FB_BYTES);
  eight = (unsigned char *)malloc(EIGHT_BYTES);
  planar = (unsigned char *)calloc(1, PLANAR_BYTES);
  if (!fbdata || !eight || !planar) {
    syslog(LOG_ERR, "Out of memory allocating buffers");
    vc_dispmanx_resource_delete(screen_resource);
    vc_dispmanx_display_close(display);
    return -1;
  }

  while (1) {
    if (vc_dispmanx_snapshot(display, screen_resource, 0) != 0) {
      syslog(LOG_ERR, "vc_dispmanx_snapshot failed");
      break;
    }

    // Read as tightly packed RGB565 WIDTH*2 bytes per line
    vc_dispmanx_resource_read_data(screen_resource, &rect, fbdata,
                                   FBSTRIDE_BYTES);

    // Convert to greyscale levels (shift controls brightness/levels)
    fb2grey(eight, (uint16_t *)fbdata, WIDTH, HEIGHT, 2);

    // Convert chunky greys into interleaved planar
    // Clear planar each frame (c2p uses |= and &= per bit)
    // For performance experiments: replace with a faster clear.
    for (uint32_t i = 0; i < PLANAR_BYTES; i++)
      planar[i] = 0;

    c2p(eight, planar, WIDTH, HEIGHT, PLANES);

    // Ship the whole planar buffer into Amiga chipmem at BP1BASE
    for (uint32_t i = 0; i < PLANAR_BYTES; i += 2) {
      write16(BP1BASE + i, (planar[i + 1]) | (planar[i] << 8));
    }
  }

  free(planar);
  free(eight);
  free(fbdata);

  vc_dispmanx_resource_delete(screen_resource);
  vc_dispmanx_display_close(display);
  return 0;
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;

  // Protocol init
  ps_setup_protocol();
  ps_reset_state_machine();
  ps_pulse_reset();
  usleep(100000);

  setup_amiga_video();
  return process();
}


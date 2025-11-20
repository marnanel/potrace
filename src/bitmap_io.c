/* Copyright (C) 2001-2019 Peter Selinger.
   This file is part of Potrace. It is free software and it is covered
   by the GNU General Public License. See the file COPYING for details. */


/* Routines for manipulating bitmaps, including reading pbm files. */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#ifdef HAVE_INTTYPES_H
#include <inttypes.h>
#endif

#include <gio/gunixinputstream.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

#include "bitmap.h"
#include "bitops.h"
#include "bitmap_io.h"

#define INTBITS (8*sizeof(int))

#define TRY(x) if (x) goto try_error
#define TRY_EOF(x) if (x) goto eof
#define TRY_STD(x) if (x) goto std_error

/* ---------------------------------------------------------------------- */
/* routines for reading pnm streams */

/* read next character after whitespace and comments. Return EOF on
   end of file or error. */
static int fgetc_ws(FILE *f) {
  int c;

  while (1) {
    c = fgetc(f);
    if (c=='#') {
      while (1) {
	c = fgetc(f);
	if (c=='\n' || c==EOF) {
	  break;
	}
      }
    }
    /* space, tab, line feed, carriage return, form-feed */
    if (c!=' ' && c!='\t' && c!='\r' && c!='\n' && c!=12) {
      return c;
    }
  }
}

/* skip whitespace and comments, then read a non-negative decimal
   number from a stream. Return -1 on EOF. Tolerate other errors (skip
   bad characters). Do not the read any characters following the
   number (put next character back into the stream) */

static int readnum(FILE *f) {
  int c;
  uint64_t acc;

  /* skip whitespace and comments */
  while (1) {
    c = fgetc_ws(f);
    if (c==EOF) {
      return -1;
    }
    if (c>='0' && c<='9') {
      break;
    }
  }

  /* first digit is already in c */
  acc = c-'0';
  while (1) {
    c = fgetc(f);
    if (c==EOF) {
      break;
    }
    if (c<'0' || c>'9') {
      ungetc(c, f);
      break;
    }
    acc *= 10;
    acc += c-'0';
    if (acc > 0x7fffffff) {
      return -1;
    }
  }
  return acc;
}

/* similar to readnum, but read only a single 0 or 1, and do not read
   any characters after it. */

static int readbit(FILE *f) {
  int c;

  /* skip whitespace and comments */
  while (1) {
    c = fgetc_ws(f);
    if (c==EOF) {
      return -1;
    }
    if (c>='0' && c<='1') {
      break;
    }
  }

  return c-'0';
}

/* ---------------------------------------------------------------------- */

/* read any gdk-pixbuf image from f, and
   convert the output to a bitmap. Return bitmap in *bmp. Return 0 on
   success, -1 on error with errno set, -2 on bad file format (with
   error message in bm_read_error), and 1 on premature end of file, -3
   on empty file (including files which contain only whitespace and
   comments), -4 if wrong magic number. If the return value is >=0,
   *bmp is valid. */

const char *bm_read_error = NULL;

int bm_read(FILE *f, double threshold, potrace_bitmap_t **bmp) {

  potrace_bitmap_t *bm = NULL;
  int mask;
  GInputStream *stream;
  GdkPixbuf *pixbuf;
  GError *error = NULL;
  int w, h, x, y, rowstride, n_channels, bits_per_sample;
  guchar *pixels;

  stream = g_unix_input_stream_new(
                  fileno(f),
                  TRUE /* try to close it ourselves */);

  pixbuf = gdk_pixbuf_new_from_stream(stream,
                  NULL,
                  &error);

  if (error!=NULL) {

          int result;

          if (error->domain==G_IO_ERROR) {
                  return -3;
          } else if (error->domain==GDK_PIXBUF_ERROR) {
                  fprintf(stderr, "Error %d loading image: %s\n",
                                  error->code, error->message);
                  g_clear_error(&error);
                  return -4;
          } else {
                  fprintf(stderr, "Error loading image: %s\n", error->message);
                  return -4;
          }

          g_clear_error(&error);
          return result;
  }

  bits_per_sample = gdk_pixbuf_get_bits_per_sample(pixbuf);
  if (bits_per_sample!=8) {
          bm_read_error = "unexpected number of bits per sample";
          return -2;
  }

  gdk_pixbuf_saturate_and_pixelate(
                  pixbuf, pixbuf,
                  0.0, /* greyscale */
                  FALSE); /* don't pixelate */

  w = gdk_pixbuf_get_width(pixbuf);
  h = gdk_pixbuf_get_height(pixbuf);
  rowstride = gdk_pixbuf_get_rowstride(pixbuf);
  n_channels = gdk_pixbuf_get_n_channels(pixbuf);

  pixels = gdk_pixbuf_get_pixels (pixbuf);

  bm = bm_new(w,h);
  if (!bm) {
          goto std_error;
  }

  for (y=0; y<h; y++) {
          for (x=0; x<w; x++) {
                  guchar *p = pixels + y*rowstride + x*n_channels;

                  BM_UPUT(bm, x, (h-y)-1, *p > threshold * 255 ? 0 : 1);

          }
  }

  g_input_stream_close(stream, NULL, &error);
  if (error!=NULL) {
          fprintf(stderr, "Error loading image: %s\n", error->message);
          g_clear_error(&error);
          return -4; /* giving up */
  }

  g_object_unref(pixbuf);

  *bmp = bm;
  return 0;

std_error:
  bm_free(bm);
  return -1;
}

/* ---------------------------------------------------------------------- */
/* output pbm format */

void bm_writepbm(FILE *f, potrace_bitmap_t *bm) {
  int w, h, bpr, y, i, c;

  w = bm->w;
  h = bm->h;

  bpr = (w+7)/8;

  fprintf(f, "P4\n%d %d\n", w, h);
  for (y=h-1; y>=0; y--) {
    for (i=0; i<bpr; i++) {
      c = (*bm_index(bm, i*8, y) >> (8*(BM_WORDSIZE-1-(i % BM_WORDSIZE)))) & 0xff;
      fputc(c, f);
    }
  }
  return;
}

/* ---------------------------------------------------------------------- */
/* output - for primitive debugging purposes only! */

/* print bitmap to screen */
int bm_print(FILE *f, potrace_bitmap_t *bm) {
  int x, y;
  int xx, yy;
  int d;
  int sw, sh;

  sw = bm->w < 79 ? bm->w : 79;
  sh = bm->w < 79 ? bm->h : bm->h*sw*44/(79*bm->w);

  for (yy=sh-1; yy>=0; yy--) {
    for (xx=0; xx<sw; xx++) {
      d=0;
      for (x=xx*bm->w/sw; x<(xx+1)*bm->w/sw; x++) {
	for (y=yy*bm->h/sh; y<(yy+1)*bm->h/sh; y++) {
	  if (BM_GET(bm, x, y)) {
	    d++;
	  }
	}
      }
      fputc(d ? '*' : ' ', f);
    }
    fputc('\n', f);
  }
  return 0;
}


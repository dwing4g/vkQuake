#ifndef _QUAKE_L10N_H
#define _QUAKE_L10N_H

#include <stdint.h>

struct gltexture_s;
extern struct gltexture_s *uchar_texture;

void L10n_Init (void);
void L10n_GetGlyph (uint32_t glyph, float uv[4]);

// Return NULL if no translation matches. Returned strings remain valid until exit.
const char *L10n_TranslateByKey (const char *key);
const char *L10n_Translate (const char *text);

#endif

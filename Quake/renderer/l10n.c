#include "quakedef.h"
#include "l10n.h"

typedef struct
{
	float x, y, w, h;
} rect;

enum
{
	L10N_GLYPH_COUNT = 0x10000,
	CONCHARS_GLYPH_COUNT = 256,
	CONCHARS_TILE_SIZE = 8,
	CONCHARS_SIZE = 128,
	CONCHARS_ATLAS_WIDTH = 1024,
	CONCHARS_ATLAS_Y = 1008,
	CONCHARS_ATLAS_BOTTOM = 1024
};

gltexture_t	*uchar_texture;
rect		*rects;

static hash_map_t *l10n_by_key;
static hash_map_t *l10n_by_text;
static char	  **l10n_translation_files;

static void L10n_Unescape (char *text)
{
	const char escapes[] = "ntvbf\"'\\ar?";
	const char values[] = "\n\t\v\b\f\"'\\\a\r?";
	char *out = text;
	for (const char *in = text; *in; ++in)
	{
		if (*in == '\\' && in[1])
		{
			const char *escape = strchr (escapes, in[1]);
			if (escape)
			{
				*out++ = values[escape - escapes];
				++in;
				continue;
			}
		}
		*out++ = *in;
	}
	*out = '\0';
}

static void L10n_LoadTranslationFile (const char *path)
{
	char *file = (char *)COM_LoadMallocFile_TextMode_OSPath (path, NULL);
	if (!file)
	{
		Con_Warning ("Couldn't read %s\n", path);
		return;
	}
	// Both indexes point into the file buffers for the lifetime of the program.
	VEC_PUSH (l10n_translation_files, file);

	char *lines[3];
	size_t num_lines = 0;
	char *first = strncmp (file, "\xef\xbb\xbf", 3) == 0 ? file + 3 : file;
	for (char *line = first, *next; line; line = next)
	{
		next = strchr (line, '\n');
		if (next)
		{
			if (next > line && next[-1] == '\r')
				next[-1] = '\0';
			*next++ = '\0';
		}
		if (*line)
		{
			if (num_lines < countof (lines))
				lines[num_lines] = line;
			++num_lines;
		}
		if (*line && next)
			continue;

		const char *key = NULL;
		if (num_lines == 3 && strncmp (lines[0], "> ", 2) == 0)
			key = q_strtrim (lines[0] + 2);
		if (num_lines == 2 || key)
		{
			char *source = lines[num_lines - 2];
			char *translated = lines[num_lines - 1];
			L10n_Unescape (source);
			L10n_Unescape (translated);
			const char *text = source;
			const char *value = translated;
			HashMap_Insert (l10n_by_text, &text, &value);
			if (key && *key)
				HashMap_Insert (l10n_by_key, &key, &value);
		}
		num_lines = 0;
	}
}

static int L10n_CompareFilenames (const void *a, const void *b)
{
	return strcmp (*(char *const *)a, *(char *const *)b);
}

static void L10n_LoadTranslations (void)
{
	static qboolean loaded;
	if (loaded)
		return;

	const char *base_path = SDL_GetBasePath ();
	if (!base_path)
		return;
	char **files = NULL;
	// Sys_FindFirst adds "/*.txt" to the directory on Windows.
	if (strlen (base_path) + sizeof ("/*.txt") <= MAX_OSPATH)
	{
		for (findfile_t *find = Sys_FindFirst (base_path, "txt"); find; find = Sys_FindNext (find))
		{
			const char *name = find->name;
			size_t len = strlen (name);
			if (!(find->attribs & FA_DIRECTORY) && len >= sizeof ("l10n_.txt") - 1 &&
				strncmp (name, "l10n_", 5) == 0 && strcmp (name + len - 4, ".txt") == 0)
			{
				char *filename = q_strdup (name);
				VEC_PUSH (files, filename);
			}
		}
	}
	if (VEC_SIZE (files) > 1)
		qsort (files, VEC_SIZE (files), sizeof (*files), L10n_CompareFilenames);
	if (VEC_SIZE (files))
	{
		l10n_by_key = HashMap_Create (const char *, const char *, &HashStr, &HashStrCmp);
		l10n_by_text = HashMap_Create (const char *, const char *, &HashStr, &HashStrCmp);
		for (size_t i = 0; i < VEC_SIZE (files); ++i)
		{
			char path[MAX_OSPATH];
			if ((size_t)q_snprintf (path, sizeof (path), "%s%s", base_path, files[i]) < sizeof (path) && Sys_FileType (path) == FS_ENT_FILE)
				L10n_LoadTranslationFile (path);
			Mem_Free (files[i]);
		}
		VEC_FREE (files);
	}
#ifndef USE_SDL3
	SDL_free ((void *)base_path);
#endif
	loaded = true;
}

static const char *L10n_LookupTranslation (hash_map_t *index, const char *text)
{
	if (!index || !text)
		return NULL;
	const char **translated = HashMap_Lookup (const char *, index, &text);
	return translated ? *translated : NULL;
}

const char *L10n_TranslateByKey (const char *key)
{
	return L10n_LookupTranslation (l10n_by_key, key);
}

const char *L10n_Translate (const char *text)
{
	return L10n_LookupTranslation (l10n_by_text, text);
}

static void L10n_PackConchars (byte *pixels, unsigned int width, unsigned int height, rect *glyphs, const byte *conchars)
{
	const int source_columns = CONCHARS_SIZE / CONCHARS_TILE_SIZE;
	const int atlas_columns = CONCHARS_ATLAS_WIDTH / CONCHARS_TILE_SIZE;
	const float tile_width = (float)CONCHARS_TILE_SIZE / (float)width;
	const float tile_height = (float)CONCHARS_TILE_SIZE / (float)height;
	TEMP_ALLOC (unsigned int, rgba, CONCHARS_SIZE * CONCHARS_SIZE);
	TexMgr_ConvertConchars (conchars, rgba, CONCHARS_SIZE, CONCHARS_SIZE);

	for (int glyph = 0; glyph < CONCHARS_GLYPH_COUNT; ++glyph)
	{
		const int src_x = (glyph % source_columns) * CONCHARS_TILE_SIZE;
		const int src_y = (glyph / source_columns) * CONCHARS_TILE_SIZE;
		const int dst_x = (glyph % atlas_columns) * CONCHARS_TILE_SIZE;
		const int dst_y = CONCHARS_ATLAS_Y + (glyph / atlas_columns) * CONCHARS_TILE_SIZE;
		for (int row = 0; row < CONCHARS_TILE_SIZE; ++row)
		{
			const unsigned int *src = rgba + (src_y + row) * CONCHARS_SIZE + src_x;
			byte *dst = pixels + ((size_t)(dst_y + row) * width + dst_x) * sizeof (*src);
			memcpy (dst, src, CONCHARS_TILE_SIZE * sizeof (*src));
		}
		glyphs[glyph] = (rect){(float)dst_x / (float)width, (float)dst_y / (float)height, tile_width, tile_height};
	}
	TEMP_FREE (rgba);
}

static void L10n_LoadAtlas (const byte *conchars)
{
	char path[MAX_OSPATH];
	char *font;
	const char *data;
	byte *pixels = NULL;
	rect *glyphs = NULL;
	int width, height;
	const char *error;

	const char *base_path = SDL_GetBasePath ();
	if (!base_path)
	{
		Con_Warning ("qconfont.kfont: couldn't locate the application directory\n");
		return;
	}
	// SDL_GetBasePath includes the trailing directory separator.
	size_t base_length = strlen (base_path);
	int path_length = q_snprintf (path, sizeof (path), "%sqconfont.kfont", base_path);
#ifndef USE_SDL3
	SDL_free ((void *)base_path);
#endif
	if ((size_t)path_length >= sizeof (path))
	{
		Con_Warning ("qconfont.kfont: path is too long\n");
		return;
	}

	font = (char *)COM_LoadMallocFile_TextMode_OSPath (path, NULL);
	if (!font)
	{
		Con_Warning ("Couldn't read %s\n", path);
		return;
	}

	error = "invalid font definition";
	data = COM_Parse (font);
	if (!data || strcmp (com_token, "texture"))
		goto fail;
	data = COM_Parse (data);
	if (!data || !com_token[0])
		goto fail;
	// Build the atlas path relative to the font definition.
	size_t filename_size = sizeof (path) - base_length;
	if (q_strlcpy (path + base_length, com_token, filename_size) >= filename_size)
		goto fail;

	data = COM_Parse (data);
	if (!data || strcmp (com_token, "unicode"))
		goto fail;
	data = COM_Parse (data);
	if (!data || strcmp (com_token, "mapchar"))
		goto fail;
	data = COM_Parse (data);
	if (!data || strcmp (com_token, "{"))
		goto fail;

	pixels = Image_LoadRGBAFile (path, &width, &height);
	if (!pixels)
	{
		Con_Warning ("qconfont.kfont: couldn't load atlas %s\n", path);
		goto cleanup;
	}
	if (width < CONCHARS_ATLAS_WIDTH || height < CONCHARS_ATLAS_BOTTOM)
	{
		error = "atlas is too small for the reserved conchars area";
		goto fail;
	}
	const unsigned int max_size = vulkan_globals.device_properties.limits.maxImageDimension2D;
	if ((unsigned int)width > max_size || (unsigned int)height > max_size)
	{
		error = "atlas exceeds the device texture size limit";
		goto fail;
	}

	glyphs = Mem_Alloc (L10N_GLYPH_COUNT * sizeof (*glyphs));
	if (!glyphs)
	{
		error = "couldn't allocate glyph rectangles";
		goto fail;
	}

	error = "invalid mapchar entry";
	data = COM_Parse (data);
	while (data && strcmp (com_token, "}"))
	{
		// Code point, x, y, width, height, and an extra field unused by rect.
		long fields[6];
		for (size_t i = 0; i < countof (fields); ++i)
		{
			char *end;
			if (!data)
				goto fail;
			fields[i] = strtol (com_token, &end, 10);
			if (end == com_token || *end)
				goto fail;
			data = COM_Parse (data);
		}
		long codepoint = fields[0], x = fields[1], y = fields[2], w = fields[3], h = fields[4];
		if (codepoint < 0 || codepoint >= L10N_GLYPH_COUNT || x < 0 || y < 0 || w < 0 || h < 0 || w > width - x || h > height - y)
			goto fail;
		if (codepoint < CONCHARS_GLYPH_COUNT)
			continue;
		if (w && h && x < CONCHARS_ATLAS_WIDTH && y < CONCHARS_ATLAS_BOTTOM && y + h > CONCHARS_ATLAS_Y)
		{
			error = "a glyph overlaps the reserved conchars area";
			goto fail;
		}

		glyphs[codepoint] = (rect){(float)x / (float)width, (float)y / (float)height, (float)w / (float)width, (float)h / (float)height};
	}
	if (!data)
		goto fail;

	L10n_PackConchars (pixels, width, height, glyphs, conchars);
	// The texture manager uses the decoded pixels again when reloading textures.
	uchar_texture = TexMgr_LoadImage (
		NULL, "qconfont", width, height, SRC_RGBA, pixels, "", (src_offset_t)pixels,
		TEXPREF_ALPHA | TEXPREF_NEAREST | TEXPREF_NOPICMIP | TEXPREF_PERSIST);
	if (uchar_texture)
	{
		rects = glyphs;
		Mem_Free (font);
		return;
	}
	error = "couldn't create atlas texture";

fail:
	Con_Warning ("qconfont.kfont: %s\n", error);
cleanup:
	Mem_Free (glyphs);
	Mem_Free (pixels);
	Mem_Free (font);
}

void L10n_Init (void)
{
	L10n_LoadTranslations ();
	if (isDedicated)
		return;

	lumpinfo_t *info;
	byte *conchars = W_GetLumpName ("conchars", &info);
	if (!conchars || info->size < CONCHARS_SIZE * CONCHARS_SIZE)
		Sys_Error ("L10n_Init: couldn't load conchars");

	// Refresh the packed glyphs after a game switch loads a new WAD and palette.
	if (rects)
	{
		L10n_PackConchars ((byte *)uchar_texture->source_offset, uchar_texture->source_width, uchar_texture->source_height, rects, conchars);
		TexMgr_ReloadImage (uchar_texture, -1, -1);
		return;
	}

	uchar_texture = NULL;
	L10n_LoadAtlas (conchars);
	if (!uchar_texture)
		uchar_texture = TexMgr_LoadImage (
			NULL, WADFILENAME ":conchars", CONCHARS_SIZE, CONCHARS_SIZE, SRC_INDEXED, conchars, WADFILENAME, (src_offset_t)(conchars - wad_base),
			TEXPREF_ALPHA | TEXPREF_NEAREST | TEXPREF_NOPICMIP | TEXPREF_CONCHARS);
}

void L10n_GetGlyph (uint32_t glyph, float uv[4])
{
	if (glyph >= CONCHARS_GLYPH_COUNT &&
		(!rects || glyph >= L10N_GLYPH_COUNT || rects[glyph].w == 0.0f || rects[glyph].h == 0.0f))
		glyph = '?';

	const unsigned int columns = CONCHARS_SIZE / CONCHARS_TILE_SIZE;
	const float tile_size = (float)CONCHARS_TILE_SIZE / CONCHARS_SIZE;
	const rect r = rects ? rects[glyph] : (rect){(glyph % columns) * tile_size, (glyph / columns) * tile_size, tile_size, tile_size};
	uv[0] = r.x;
	uv[1] = r.y;
	uv[2] = r.x + r.w;
	uv[3] = r.y + r.h;
}

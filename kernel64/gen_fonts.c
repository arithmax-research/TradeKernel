/* Pure C FreeType 2 Font Atlas Generator for TradeKernel OS (Zero Python)
 * Compiles with: gcc -O2 gen_fonts.c $(pkg-config --cflags --libs freetype2) -o build/gen_fonts
 */
#include <ft2build.h>
#include FT_FREETYPE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const char* name;
    const char* ttf;
    int px_size;
    int line_height;
} font_spec_t;

static const font_spec_t SPECS[4] = {
    { "font_ui_reg",  "/usr/share/fonts/truetype/lato/Lato-Regular.ttf",     16, 20 },
    { "font_ui_bold", "/usr/share/fonts/truetype/lato/Lato-Bold.ttf",        16, 20 },
    { "font_ui_h1",   "/usr/share/fonts/truetype/lato/Lato-Bold.ttf",        26, 32 },
    { "font_mono",    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 15, 19 },
};

static int bake_one(FT_Library ft, FILE* out, const font_spec_t* spec) {
    FT_Face face;
    if (FT_New_Face(ft, spec->ttf, 0, &face)) {
        fprintf(stderr, "Failed to load font: %s\n", spec->ttf);
        return 1;
    }
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)spec->px_size);
    int ascent = (int)(face->size->metrics.ascender >> 6);

    uint8_t* blob = NULL;
    size_t blob_len = 0, blob_cap = 0;

    typedef struct { uint8_t w, h; int8_t xoff, yoff; uint8_t adv; uint32_t off; } ginfo_t;
    ginfo_t glyphs[95];

    for (int code = 32; code <= 126; code++) {
        int idx = code - 32;
        if (FT_Load_Char(face, (FT_ULong)code, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT)) {
            glyphs[idx] = (ginfo_t){0, 0, 0, 0, 6, 0};
            continue;
        }
        FT_GlyphSlot g = face->glyph;
        FT_Bitmap* bm = &g->bitmap;
        uint32_t w = bm->width, h = bm->rows;
        int adv = (int)(g->advance.x >> 6);
        if (adv < 1) adv = 4;
        int xoff = g->bitmap_left;
        int yoff = ascent - g->bitmap_top;

        uint32_t off = (uint32_t)blob_len;
        size_t need = (size_t)w * (size_t)h;
        if (blob_len + need > blob_cap) {
            blob_cap = (blob_cap ? blob_cap * 2 : 8192) + need;
            blob = (uint8_t*)realloc(blob, blob_cap);
        }
        for (uint32_t r = 0; r < h; r++) {
            for (uint32_t c = 0; c < w; c++) {
                blob[blob_len++] = bm->buffer[r * (uint32_t)bm->pitch + c];
            }
        }
        glyphs[idx] = (ginfo_t){
            (uint8_t)w, (uint8_t)h, (int8_t)xoff, (int8_t)yoff, (uint8_t)adv, off
        };
    }

    fprintf(out, "static const uint8_t %s_bitmap[%zu] = {\n", spec->name, blob_len ? blob_len : 1);
    for (size_t i = 0; i < blob_len; i++) {
        if (i % 24 == 0) fprintf(out, "    ");
        fprintf(out, "0x%02X,", blob[i]);
        if (i % 24 == 23 || i + 1 == blob_len) fprintf(out, "\n");
    }
    if (blob_len == 0) fprintf(out, "    0\n");
    fprintf(out, "};\n\n");

    fprintf(out, "static const aa_glyph_t %s_glyphs[95] = {\n", spec->name);
    for (int i = 0; i < 95; i++) {
        fprintf(out, "    {%u, %u, %d, %d, %u, %u},\n",
                glyphs[i].w, glyphs[i].h, glyphs[i].xoff, glyphs[i].yoff, glyphs[i].adv, glyphs[i].off);
    }
    fprintf(out, "};\n\n");

    fprintf(out, "static const aa_font_t %s = { %d, %d, %s_glyphs, %s_bitmap };\n\n",
            spec->name, spec->line_height, ascent, spec->name, spec->name);

    free(blob);
    FT_Done_Face(face);
    return 0;
}

int main(int argc, char** argv) {
    const char* out_path = (argc > 1) ? argv[1] : "fonts_aa.h";
    FT_Library ft;
    if (FT_Init_FreeType(&ft)) return 1;

    FILE* out = fopen(out_path, "w");
    if (!out) return 1;

    fprintf(out, "#pragma once\n#include <stdint.h>\n\n"
                 "typedef struct { uint8_t w, h; int8_t xoff, yoff; uint8_t advance; uint32_t offset; } aa_glyph_t;\n"
                 "typedef struct { uint8_t line_height; uint8_t ascent; const aa_glyph_t* glyphs; const uint8_t* bitmap; } aa_font_t;\n\n");

    for (int i = 0; i < 4; i++) {
        if (bake_one(ft, out, &SPECS[i])) { fclose(out); return 1; }
    }
    fclose(out);
    FT_Done_FreeType(ft);
    printf("[OK] Generated %s via pure C FreeType 2\n", out_path);
    return 0;
}

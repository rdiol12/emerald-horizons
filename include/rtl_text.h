#ifndef GUARD_RTL_TEXT_H
#define GUARD_RTL_TEXT_H

// Hebrew and Arabic: the language a game is played in, the translation lookup,
// and the right-to-left text the printer draws. See translations/README.md.

enum TextLanguage
{
    LANGUAGE_TEXT_ENGLISH,
    LANGUAGE_TEXT_HEBREW,
    LANGUAGE_TEXT_ARABIC,
    LANGUAGE_TEXT_COUNT,
};

// Glyph ids the text printer passes around for Hebrew/Arabic glyphs:
// RTL_GLYPH_BASE + index in graphics/fonts/rtl_*.png
#define RTL_GLYPH_BASE 0x400

u32 GetTextLanguage(void);
void SetTextLanguage(u32 language);
bool32 IsTextLanguageRtl(void);

// The translation of an English game string, or the string itself.
// Short translations stay valid; long ones live in a ring of 4 buffers, so use
// them right away (print, expand or copy).
const u8 *TranslateText(const u8 *str);

// Hebrew/Arabic glyphs
bool32 IsRtlChar(u32 c);
u32 GetRtlGlyphIndex(u32 c);             // for a charmap byte or RTL_GLYPH_BASE + n
u32 GetRtlGlyphWidth(u32 glyphIndex);
const u16 *GetRtlGlyphData(u32 glyphIndex, bool32 small);
bool32 StringHasRtlChars(const u8 *str);

// Copies str into a new heap buffer ready to print: Arabic letters joined,
// Latin and number runs reversed. visualOrder: also reverse each line so it can
// be drawn left to right (sprite printers). Free it with Free().
u8 *RtlPrepareForPrinting(const u8 *str, bool32 visualOrder);

#endif // GUARD_RTL_TEXT_H

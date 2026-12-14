// Hebrew and Arabic: language choice, translation lookup and right-to-left text.
//
// Translations (translations/he, translations/ar) are built into tables by
// tools/rtl_text/build_tables.py. A string is looked up by the FNV-1a hash of
// its English bytes, so any English text the game prints, copies or expands
// can be swapped for its translation without touching the code that uses it.
//
// Hebrew letters and Arabic base letters have one charmap byte each. Before a
// string with them is drawn, RtlPrepareForPrinting picks the joined form of each
// Arabic letter and reverses Latin/number runs, so the text printer can draw the
// whole line from right to left (src/text.c).
#include "global.h"
#include "malloc.h"
#include "rtl_text.h"
#include "string_util.h"
#include "text.h"
#include "constants/characters.h"

#include "data/text/rtl_glyph_widths.h"
#include "../build/rtl_text/rtl_tables.h"

static const u16 sRtlGlyphsNormal[] = INCGFX_U16("graphics/fonts/rtl_normal.png", ".latfont");
static const u16 sRtlGlyphsSmall[] = INCGFX_U16("graphics/fonts/rtl_small.png", ".latfont");

#define TRANSLATION_BUFFERS     4
#define TRANSLATION_BUFFER_SIZE 1000

static EWRAM_DATA u8 sTranslationBuffers[TRANSLATION_BUFFERS][TRANSLATION_BUFFER_SIZE] = {0};
static EWRAM_DATA u8 sNextTranslationBuffer = 0;

u32 GetTextLanguage(void)
{
    if (gSaveBlock2Ptr == NULL || gSaveBlock2Ptr->textLanguage >= LANGUAGE_TEXT_COUNT)
        return LANGUAGE_TEXT_ENGLISH;
    return gSaveBlock2Ptr->textLanguage;
}

void SetTextLanguage(u32 language)
{
    if (language >= LANGUAGE_TEXT_COUNT)
        language = LANGUAGE_TEXT_ENGLISH;
    gSaveBlock2Ptr->textLanguage = language;
}

bool32 IsTextLanguageRtl(void)
{
    return GetTextLanguage() != LANGUAGE_TEXT_ENGLISH;
}

// ---------------------------------------------------------------------------
// Translation lookup

static u32 HashText(const u8 *str)
{
    u32 hash = 0x811C9DC5;
    u32 i;
    for (i = 0; str[i] != EOS && i < 2000; i++)
    {
        hash ^= str[i];
        hash *= 0x01000193;
    }
    return hash;
}

static s32 FindKey(u32 hash)
{
    s32 lo = 0, hi = RTL_NUM_KEYS - 1;
    while (lo <= hi)
    {
        s32 mid = (lo + hi) >> 1;
        u32 key = sRtlKeyHashes[mid];
        if (key == hash)
            return mid;
        if (key < hash)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static const u8 *DecodeHuffman(const u8 *bits, const u16 *counts, const u8 *symbols)
{
    u8 *dest = sTranslationBuffers[sNextTranslationBuffer];
    u32 bitPos = 0, n = 0;

    sNextTranslationBuffer = (sNextTranslationBuffer + 1) % TRANSLATION_BUFFERS;
    while (n < TRANSLATION_BUFFER_SIZE - 1)
    {
        s32 code = 0, first = 0, index = 0;
        u32 len;
        u8 sym = EOS;
        for (len = 1; len <= 16; len++)
        {
            s32 count = counts[len];
            code |= (bits[bitPos >> 3] >> (7 - (bitPos & 7))) & 1;
            bitPos++;
            if (code - first < count)
            {
                sym = symbols[index + code - first];
                break;
            }
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        dest[n++] = sym;
        if (sym == EOS)
            break;
    }
    dest[TRANSLATION_BUFFER_SIZE - 1] = EOS;
    return dest;
}

const u8 *TranslateText(const u8 *str)
{
    const u32 *offsets;
    const u8 *plain, *bits, *symbols;
    const u16 *counts;
    s32 key;
    u32 offset;

    if (str == NULL || *str == EOS)
        return str;

    switch (GetTextLanguage())
    {
    case LANGUAGE_TEXT_HEBREW:
        offsets = sRtlOffsetsHe;
        plain = sRtlPlainHe;
        bits = sRtlBitsHe;
        counts = sRtlHuffCountsHe;
        symbols = sRtlHuffSymbolsHe;
        break;
    case LANGUAGE_TEXT_ARABIC:
        offsets = sRtlOffsetsAr;
        plain = sRtlPlainAr;
        bits = sRtlBitsAr;
        counts = sRtlHuffCountsAr;
        symbols = sRtlHuffSymbolsAr;
        break;
    default:
        return str;
    }

    // Already a translation (or a ring buffer): nothing to look up
    if (str >= sTranslationBuffers[0] && str < sTranslationBuffers[TRANSLATION_BUFFERS])
        return str;

    key = FindKey(HashText(str));
    if (key < 0)
        return str;
    offset = offsets[key];
    if (offset == 0xFFFFFFFF)
        return str;
    if (offset & 0x80000000)
        return DecodeHuffman(bits + (offset & 0x7FFFFFFF), counts, symbols);
    return plain + offset;
}

// ---------------------------------------------------------------------------
// Glyphs

bool32 IsRtlChar(u32 c)
{
    if (c >= RTL_GLYPH_BASE)
        return TRUE;
    return c < 0x100 && sRtlGlyphOfByte[c] != 0xFF;
}

u32 GetRtlGlyphIndex(u32 c)
{
    if (c >= RTL_GLYPH_BASE)
        return c - RTL_GLYPH_BASE;
    return sRtlGlyphOfByte[c & 0xFF];
}

u32 GetRtlGlyphWidth(u32 glyphIndex)
{
    if (glyphIndex >= ARRAY_COUNT(sRtlGlyphWidths))
        return 0;
    return sRtlGlyphWidths[glyphIndex];
}

const u16 *GetRtlGlyphData(u32 glyphIndex, bool32 small)
{
    if (glyphIndex >= ARRAY_COUNT(sRtlGlyphWidths))
        glyphIndex = 0;
    return (small ? sRtlGlyphsSmall : sRtlGlyphsNormal) + 0x20 * glyphIndex;
}

static u32 TokenLength(const u8 *s)
{
    switch (*s)
    {
    case EXT_CTRL_CODE_BEGIN:
        switch (s[1])
        {
        case EXT_CTRL_CODE_RESET_FONT:
        case EXT_CTRL_CODE_PAUSE_UNTIL_PRESS:
        case EXT_CTRL_CODE_WAIT_SE:
        case EXT_CTRL_CODE_FILL_WINDOW:
        case EXT_CTRL_CODE_JPN:
        case EXT_CTRL_CODE_ENG:
        case EXT_CTRL_CODE_PAUSE_MUSIC:
        case EXT_CTRL_CODE_RESUME_MUSIC:
            return 2;
        case EXT_CTRL_CODE_COLOR_HIGHLIGHT_SHADOW:
        case EXT_CTRL_CODE_TEXT_COLORS:
            return 5;
        case EXT_CTRL_CODE_PLAY_BGM:
        case EXT_CTRL_CODE_PLAY_SE:
            return 4;
        default:
            return 3;
        }
    case PLACEHOLDER_BEGIN:
    case CHAR_DYNAMIC:
    case CHAR_KEYPAD_ICON:
    case CHAR_EXTRA_SYMBOL:
        return 2;
    default:
        return 1;
    }
}

bool32 StringHasRtlChars(const u8 *str)
{
    u32 i;
    for (i = 0; str[i] != EOS && i < 3000; i += TokenLength(&str[i]))
    {
        if (TokenLength(&str[i]) == 1 && IsRtlChar(str[i]))
            return TRUE;
    }
    return FALSE;
}

enum
{
    TOKEN_RTL,
    TOKEN_LTR,
    TOKEN_NEUTRAL,
    TOKEN_CONTROL,
};

static u32 TokenClass(const u8 *s)
{
    u8 c = *s;
    switch (c)
    {
    case EXT_CTRL_CODE_BEGIN:
        if (s[1] == EXT_CTRL_CODE_RTL_GLYPH)
            return TOKEN_RTL;
        return TOKEN_CONTROL;
    case CHAR_EXTRA_SYMBOL:
        return TOKEN_LTR;
    case PLACEHOLDER_BEGIN:
    case CHAR_DYNAMIC:
    case CHAR_KEYPAD_ICON:
        return TOKEN_NEUTRAL;
    }
    if (IsRtlChar(c))
        return TOKEN_RTL;
    if ((c >= CHAR_0 && c <= CHAR_9)
     || (c >= CHAR_A && c <= CHAR_z)
     || (c >= 0x01 && c <= 0x2C)
     || c == CHAR_LV || (c >= 0x53 && c <= 0x5A) || c == 0x68 || c == 0x6F
     || c == CHAR_SUPER_E || c == CHAR_SUPER_RE
     || (c >= 0xF1 && c <= 0xF6))
        return TOKEN_LTR;
    return TOKEN_NEUTRAL;
}

static bool32 IsArabic(const u8 *s)
{
    return TokenLength(s) == 1 && (sRtlJoinFlags[*s] & 4);
}

static u8 MirrorChar(u8 c)
{
    switch (c)
    {
    case CHAR_LEFT_PAREN:
        return CHAR_RIGHT_PAREN;
    case CHAR_RIGHT_PAREN:
        return CHAR_LEFT_PAREN;
    case CHAR_LESS_THAN:
        return CHAR_GREATER_THAN;
    case CHAR_GREATER_THAN:
        return CHAR_LESS_THAN;
    }
    return c;
}

#define MAX_LINE_TOKENS 128

// Writes one line (tokens between line breaks) in drawing order.
static u8 *PrepareLine(const u8 *src, const u16 *tok, u32 numTokens, u8 *dest, bool32 visualOrder)
{
    u16 order[MAX_LINE_TOKENS];
    u16 unitStart[MAX_LINE_TOKENS + 1];
    u8 *lineStart = dest;
    u32 i, j, numOrder = 0, numUnits = 0;

    // Logical order, with each Latin/number run reversed
    for (i = 0; i < numTokens; )
    {
        if (TokenClass(&src[tok[i]]) == TOKEN_LTR)
        {
            u32 last = i;
            for (j = i; j < numTokens; j++)
            {
                u32 cls = TokenClass(&src[tok[j]]);
                if (cls == TOKEN_LTR)
                    last = j;
                else if (cls != TOKEN_NEUTRAL || src[tok[j]] == PLACEHOLDER_BEGIN)
                    break;
            }
            for (j = last + 1; j > i; j--)
                order[numOrder++] = (j - 1) | 0x8000;  // 0x8000: inside a Latin run
            i = last + 1;
        }
        else
        {
            order[numOrder++] = i++;
        }
    }

    for (i = 0; i < numOrder; i++)
    {
        u32 t = order[i] & 0x7FFF;
        const u8 *s = &src[tok[t]];
        u32 len = TokenLength(s);

        unitStart[numUnits++] = dest - lineStart;
        if (IsArabic(s))
        {
            const u8 *prev = (t > 0) ? &src[tok[t - 1]] : NULL;
            const u8 *next = (t + 1 < numTokens) ? &src[tok[t + 1]] : NULL;
            bool32 joinPrev = prev && IsArabic(prev) && (sRtlJoinFlags[*prev] & 2) && (sRtlJoinFlags[*s] & 1);
            bool32 joinNext = next && IsArabic(next) && (sRtlJoinFlags[*s] & 2) && (sRtlJoinFlags[*next] & 1);
            u32 glyph;

            if (*s == RTL_CHAR_LAM && next && IsArabic(next) && sRtlLamAlef[*next * 2] != 0xFF)
            {
                glyph = sRtlLamAlef[*next * 2 + (joinPrev ? 1 : 0)];
                i++;  // the alef is part of the ligature
            }
            else
            {
                u32 form = joinPrev ? (joinNext ? 3 : 1) : (joinNext ? 2 : 0);
                glyph = sRtlShapeForms[*s * 4 + form];
            }
            *dest++ = EXT_CTRL_CODE_BEGIN;
            *dest++ = EXT_CTRL_CODE_RTL_GLYPH;
            *dest++ = glyph;
        }
        else if (len == 1 && !(order[i] & 0x8000))
        {
            *dest++ = MirrorChar(*s);
        }
        else
        {
            for (j = 0; j < len; j++)
                *dest++ = s[j];
        }
    }

    if (visualOrder && numUnits > 1)
    {
        // Reverse the units so the line reads correctly drawn left to right.
        // Control codes stay where they are relative to what follows them,
        // which is good enough for colour changes inside a name.
        u32 lineLen = dest - lineStart;
        u8 *tmp = Alloc(lineLen);
        if (tmp != NULL)
        {
            u8 *out = lineStart;
            unitStart[numUnits] = lineLen;
            memcpy(tmp, lineStart, lineLen);
            for (i = numUnits; i > 0; i--)
            {
                u32 start = unitStart[i - 1], end = unitStart[i];
                memcpy(out, tmp + start, end - start);
                out += end - start;
            }
            Free(tmp);
        }
    }
    return dest;
}

u8 *RtlPrepareForPrinting(const u8 *str, bool32 visualOrder)
{
    u16 tok[MAX_LINE_TOKENS];
    u32 len = 0, numTokens = 0, i;
    u8 *buffer, *dest;

    while (str[len] != EOS && len < 3000)
        len += TokenLength(&str[len]);

    buffer = Alloc(len * 3 + 4);
    if (buffer == NULL)
        return NULL;

    dest = buffer;
    for (i = 0; ; )
    {
        u8 c = str[i];
        if (c == EOS || i >= len || c == CHAR_NEWLINE || c == CHAR_PROMPT_SCROLL || c == CHAR_PROMPT_CLEAR || numTokens == MAX_LINE_TOKENS)
        {
            dest = PrepareLine(str, tok, numTokens, dest, visualOrder);
            numTokens = 0;
            if (c == EOS || i >= len)
                break;
            if (c == CHAR_NEWLINE || c == CHAR_PROMPT_SCROLL || c == CHAR_PROMPT_CLEAR)
            {
                *dest++ = c;
                i++;
            }
            continue;
        }
        tok[numTokens++] = i;
        i += TokenLength(&str[i]);
    }
    *dest = EOS;
    return buffer;
}

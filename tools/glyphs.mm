// Rasterize only the required glyphs, using the same threshold on every host.
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
int main(int argc, char** v) {
    if (argc != 4)
        return 2;
    int n = atoi(v[2]);
    if (n < 12 || n > 64)
        return 2;
    // A .ttc contains multiple faces. CoreText can substitute a different
    // family when a name is unavailable, so verify the actual PostScript name.
    CTFontRef font = nullptr;
    if (strncmp(v[1], "ps:", 3) == 0) {
        auto requested = CFStringCreateWithCString(nullptr, v[1] + 3, kCFStringEncodingUTF8);
        if (!requested)
            return 3;
        font = CTFontCreateWithName(requested, n, nullptr);
        auto actual = font ? CTFontCopyPostScriptName(font) : nullptr;
        bool exact = actual && CFEqual(requested, actual);
        if (actual)
            CFRelease(actual);
        CFRelease(requested);
        if (!exact) {
            fprintf(stderr, "Font unavailable in Font Book: %s\n", v[1] + 3);
            if (font)
                CFRelease(font);
            return 3;
        }
    } else {
        auto url =
            CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)v[1], strlen(v[1]), false);
        auto file = url ? CGDataProviderCreateWithURL(url) : nullptr;
        auto cg = file ? CGFontCreateWithDataProvider(file) : nullptr;
        if (cg) {
            font = CTFontCreateWithGraphicsFont(cg, n, nullptr, nullptr);
            CGFontRelease(cg);
        }
        if (file)
            CGDataProviderRelease(file);
        if (url)
            CFRelease(url);
        if (!font)
            return 3;
    }
    auto space = CGColorSpaceCreateDeviceGray();
    std::vector<unsigned char> buf(n * n), bits((n * n + 7) / 8);
    CGContextRef ctx = CGBitmapContextCreate(buf.data(), n, n, 8, n, space, kCGImageAlphaNone);
    CGContextSetShouldSmoothFonts(ctx, false);
    CGContextSetShouldAntialias(ctx, true);
    CGContextSetGrayFillColor(ctx, 1, 1);
    FILE* out = fopen(v[3], "wb");
    if (!out) {
        CGContextRelease(ctx);
        CGColorSpaceRelease(space);
        CFRelease(font);
        return 4;
    }
    UniChar ch;
    int missing = 0;
    while (fread(&ch, 2, 1, stdin) == 1) {
        CGGlyph g;
        if (!CTFontGetGlyphsForCharacters(font, &ch, &g, 1)) {
            if (missing++ < 10)
                fprintf(stderr, "U+%04X ", ch);
            UniChar box = 0x25a1;
            CTFontGetGlyphsForCharacters(font, &box, &g, 1);
        }
        CGSize advance;
        CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &g, &advance, 1);
        int width = ch < 128 ? int(round(advance.width)) : n;
        if (width > n)
            width = n;
        if (width < 2)
            width = 2;
        if (ch >= 32 && ch < 127)
            printf("%d,", width);
        CGPoint start = {round((width - advance.width) / 2), round(n * 0.12)};
        memset(buf.data(), 0, buf.size());
        memset(bits.data(), 0, bits.size());
        CTFontDrawGlyphs(font, &g, &start, 1, ctx);
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (buf[y * n + x] >= (n <= 22 ? 90 : 103))
                    bits[(y * n + x) >> 3] |= 128 >> ((y * n + x) & 7);
        fwrite(bits.data(), 1, bits.size(), out);
    }
    if (missing)
        fprintf(stderr, "missing %d at %d px\n", missing, n);
    fclose(out);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    CFRelease(font);
}

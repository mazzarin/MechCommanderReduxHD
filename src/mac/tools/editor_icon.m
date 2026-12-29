// Port-only (Redux HD): draws the map editor's icon, for the Mac and for Windows, at every size. editor_icon.sh runs it.
//
//     editor_icon <map.png> <mark.png> <out folder>
//
// <map.png> is mission 2-6's HD briefing map, <mark.png> the frame of the HD opening movie with the logo's mark alone on
// black (1100 a side). Makes <out folder>/MCEditor.iconset (for iconutil) and <out folder>/mainframe.ico.
//
// It's the original icon's picture, a map under a grid with the mark over its lower right corner, made of the game's own
// HD art. On Windows the map is a square in a black frame, which the mark hangs over, as in the original; on the Mac it
// fills the rounded tile. The sizes under 128 pixels are drawn for the size: a closer piece of the map, fewer lines on
// whole pixels, and a dark rim round the mark.
#import <AppKit/AppKit.h>
#import <CoreImage/CoreImage.h>

/// A part of the map's picture, in shares of its width, and how evenly all of it is lifted: it's dark for an icon.
typedef struct {
    double x, y, side;
    double exposure, gamma, saturation;
} Piece;

typedef struct {
    CGContextRef context;
    int size;
    BOOL isMac;
    CIImage *map;
    CGImageRef mark;
} Icon;

// Where the mark is in its frame, and the corners of its bar and its V, a pixel inside, with the corners' radii.
static const CGRect MarkBox = {{76, 204}, {800, 874}};
static const CGPoint BarCorners[] = {{81.5, 205}, {883.5, 205}, {715, 431}, {249, 431}};
static const double BarRadii[] = {20, 20, 14, 14};
static const CGPoint VeeCorners[] = {{61, 471}, {355.5, 471}, {481, 648.7}, {603.5, 470}, {892, 470}, {480.5, 1089}};
static const double VeeRadii[] = {20, 14, 0, 14, 20, 17};

static const uint32_t Black = 0x000000;
static const uint32_t White = 0xFFFFFF;
static const uint32_t Rim = 0x05080C;
static const uint32_t TileGround = 0x203820;
static const uint32_t SmallTileGround = 0x404830;

/// The large sizes are drawn in a square of this side.
static const double LargeSide = 1024;
static const int LargestSmall = 64;
/// The sizes that use the closer piece of the map and the mark's rim are under this.
static const int WholePiece = 48;

static CGColorSpaceRef space(void) {
    static CGColorSpaceRef colours;
    if (colours == NULL) {
        colours = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    }
    return colours;
}

static CGColorRef colour(uint32_t rgb, double alpha) {
    const CGFloat parts[] = {((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0, alpha};
    return (CGColorRef)CFAutorelease(CGColorCreate(space(), parts));
}

static void fill(CGContextRef context, CGPathRef path, uint32_t rgb) {
    CGContextAddPath(context, path);
    CGContextSetFillColorWithColor(context, colour(rgb, 1));
    CGContextFillPath(context);
}

static void stroke(CGContextRef context, CGPathRef path, double width, uint32_t rgb, double alpha) {
    CGContextAddPath(context, path);
    CGContextSetLineJoin(context, kCGLineJoinRound);
    CGContextSetLineWidth(context, width);
    CGContextSetStrokeColorWithColor(context, colour(rgb, alpha));
    CGContextStrokePath(context);
}

/// A shape of straight sides with its corners rounded, each by its own radius.
static void addRounded(CGMutablePathRef path, const CGPoint *corners, const double *radii, int count) {
    const CGPoint last = corners[count - 1];
    CGPathMoveToPoint(path, NULL, (last.x + corners[0].x) / 2, (last.y + corners[0].y) / 2);
    for (int i = 0; i < count; i++) {
        const CGPoint next = corners[(i + 1) % count];
        CGPathAddArcToPoint(path, NULL, corners[i].x, corners[i].y, next.x, next.y, radii[i]);
    }
    CGPathCloseSubpath(path);
}

/// The Mac's tile, as the game's icon has it: |x|^5 + |y|^5 = 1.
static CGPathRef tile(double middle, double radius) {
    static const int Steps = 720;
    static const double Power = 2.0 / 5;
    CGMutablePathRef path = CGPathCreateMutable();
    for (int i = 0; i <= Steps; i++) {
        const double angle = i * 2 * M_PI / Steps, across = cos(angle), down = sin(angle);
        const double x = middle + radius * copysign(pow(fabs(across), Power), across);
        const double y = middle + radius * copysign(pow(fabs(down), Power), down);
        if (i == 0) {
            CGPathMoveToPoint(path, NULL, x, y);
        } else {
            CGPathAddLineToPoint(path, NULL, x, y);
        }
    }
    CGPathCloseSubpath(path);
    return (CGPathRef)CFAutorelease(path);
}

/// Draws `part` of `picture`, in its pixels from its top left corner, over `place`.
static void drawPart(CGContextRef context, CGImageRef picture, CGRect part, CGRect place) {
    const double across = place.size.width / part.size.width, down = place.size.height / part.size.height;
    const double width = CGImageGetWidth(picture), height = CGImageGetHeight(picture);
    CGContextSaveGState(context);
    CGContextClipToRect(context, place);
    CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
    CGContextTranslateCTM(context, place.origin.x - part.origin.x * across,
                          place.origin.y - part.origin.y * down + height * down);
    CGContextScaleCTM(context, across, -down);
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), picture);
    CGContextRestoreGState(context);
}

static Piece pieceOf(int size) {
    if (size < 32) {
        return (Piece){.19, .04, .165, 1.05, .85, 1.35};
    }
    if (size < WholePiece) {
        return (Piece){.165, .03, .22, 1.0, .85, 1.35};
    }
    return (Piece){.105, .035, .35, .8, .85, 1.12};
}

/// Draws the size's piece of the map over `square`.
static void drawMap(const Icon *icon, CGRect square) {
    const Piece piece = pieceOf(icon->size);
    CIImage *lifted = [icon->map imageByApplyingFilter:@"CIExposureAdjust" withInputParameters:@{@"inputEV" : @(piece.exposure)}];
    lifted = [lifted imageByApplyingFilter:@"CIGammaAdjust" withInputParameters:@{@"inputPower" : @(piece.gamma)}];
    lifted = [lifted imageByApplyingFilter:@"CIColorControls"
                       withInputParameters:@{@"inputSaturation" : @(piece.saturation), @"inputContrast" : @1.0, @"inputBrightness" : @0.0}];
    CGImageRef picture = [[CIContext context] createCGImage:lifted fromRect:lifted.extent format:kCIFormatRGBA8 colorSpace:space()];
    const double width = CGImageGetWidth(picture), side = piece.side * width;
    drawPart(icon->context, picture, CGRectMake(piece.x * width, piece.y * width, side, side), square);
    CGImageRelease(picture);
}

/// Draws `count` lines of the grid each way over `square`, on whole pixels where `isWhole`. White, as the briefing map's
/// own thin lines are, which lie along the ground's tiles.
static void drawGrid(CGContextRef context, CGRect square, int count, double width, double alpha, BOOL isWhole) {
    const double left = CGRectGetMinX(square), top = CGRectGetMinY(square), side = square.size.width;
    for (int i = 1; i <= count; i++) {
        const double step = side * i / (count + 1.0), at = left + (isWhole ? round(step) + .5 : step);
        const CGPoint down[] = {{at, top}, {at, top + side}}, across[] = {{left, at}, {left + side, at}};
        CGContextSetLineCap(context, kCGLineCapButt);
        CGContextSetLineWidth(context, width);
        CGContextSetStrokeColorWithColor(context, colour(White, alpha));
        CGContextStrokeLineSegments(context, down, 2);
        CGContextStrokeLineSegments(context, across, 2);
    }
}

/// Draws the mark `height` high with its top left corner at `place`, with a dark rim and a shadow where they aren't 0.
static void drawMark(const Icon *icon, CGPoint place, double height, double rim, double shadow) {
    static const CGSize ShadowOffset = {-10, -22};
    static const double ShadowBlur = 70;
    CGContextRef context = icon->context;
    const double scale = height / MarkBox.size.height;
    CGMutablePathRef outline = CGPathCreateMutable();
    addRounded(outline, BarCorners, BarRadii, sizeof BarRadii / sizeof *BarRadii);
    addRounded(outline, VeeCorners, VeeRadii, sizeof VeeRadii / sizeof *VeeRadii);

    CGContextSaveGState(context);
    CGContextTranslateCTM(context, place.x - MarkBox.origin.x * scale, place.y - MarkBox.origin.y * scale);
    CGContextScaleCTM(context, scale, scale);
    CGContextSaveGState(context);
    if (shadow > 0) {
        const double pixels = CGContextGetCTM(context).a; // A shadow isn't scaled with what throws it.
        CGContextSetShadowWithColor(context, CGSizeMake(ShadowOffset.width * pixels, ShadowOffset.height * pixels),
                                    ShadowBlur * pixels, colour(Black, shadow));
    }
    CGContextBeginTransparencyLayer(context, NULL);
    if (rim > 0) {
        stroke(context, outline, rim / scale * 2, Rim, 1);
    }
    fill(context, outline, Rim);
    CGContextEndTransparencyLayer(context);
    CGContextRestoreGState(context);

    CGContextAddPath(context, outline);
    CGContextClip(context);
    const CGRect whole = CGRectMake(0, 0, CGImageGetWidth(icon->mark), CGImageGetHeight(icon->mark));
    drawPart(context, icon->mark, whole, whole);
    CGContextRestoreGState(context);
    CGPathRelease(outline);
}

/// Draws the Mac's tile in `ground` with its shadow, and has all after it drawn inside it.
static void clipToTile(CGContextRef context, CGPathRef shape, double offset, double blur, double shadow, uint32_t ground) {
    CGContextSaveGState(context);
    CGContextSetShadowWithColor(context, CGSizeMake(0, -offset), blur, colour(Black, shadow));
    fill(context, shape, ground);
    CGContextRestoreGState(context);
    CGContextAddPath(context, shape);
    CGContextClip(context);
}

static void drawLarge(const Icon *icon) {
    static const double TileSide = 824, FrameWidth = 32, SquareSide = 768, SquareStart = 96;
    static const double GridWidth = 5, GridShare = .3;
    static const int GridLines = 4;
    CGContextRef context = icon->context;
    const double pixels = icon->size / LargeSide;
    CGContextScaleCTM(context, pixels, pixels);

    if (icon->isMac) {
        const double start = (LargeSide - TileSide) / 2;
        const CGRect square = CGRectMake(start, start, TileSide, TileSide);
        CGPathRef shape = tile(LargeSide / 2, TileSide / 2);
        clipToTile(context, shape, 11 * pixels, 30 * pixels, .42, TileGround);
        drawMap(icon, square);
        drawGrid(context, square, GridLines, GridWidth, GridShare, NO);
        drawMark(icon, CGPointMake(452, 414), 440, 0, .75);
        stroke(context, shape, 5, White, .22); // The rim of light inside the edge.
        return;
    }

    static const CGPoint MarkPlace = {548, 508};
    static const double MarkHeight = 512;
    const CGRect square = CGRectMake(SquareStart, SquareStart, SquareSide, SquareSide);
    CGContextSetFillColorWithColor(context, colour(Black, 1));
    CGContextFillRect(context, CGRectInset(square, -FrameWidth, -FrameWidth));
    CGContextSaveGState(context);
    CGContextClipToRect(context, square);
    drawMap(icon, square);
    drawGrid(context, square, GridLines, GridWidth, GridShare, NO);
    drawMark(icon, MarkPlace, MarkHeight, 0, .8);
    CGContextRestoreGState(context);
    drawMark(icon, MarkPlace, MarkHeight, 0, 0); // The part over the frame and beside it, without a shadow.
}

/// The mark's height in a small size: whole pixels, and the larger for its size the smaller it is.
static double smallMarkHeight(int size, BOOL isMac) {
    if (isMac) {
        return size <= 16 ? 9 : round(size * .47);
    }
    return size <= 16 ? 10 : size <= 20 ? 12 : size <= 24 ? 14 : round(size * .52);
}

static void drawSmall(const Icon *icon) {
    static const double OriginalSide = 32, FrameFrom = 2, FrameTo = 28; // The original's frame, in its pixels.
    static const double RimWidth = .45, Shadow = .8;
    CGContextRef context = icon->context;
    const int size = icon->size;
    const BOOL isTiny = size <= 16;
    const double scale = size / OriginalSide, frame = MAX(1, round(scale));
    const double margin = icon->isMac ? round(size * (isTiny ? .0625 : .094)) : 0;
    double from = icon->isMac ? margin : round(FrameFrom * scale) + frame;
    double to = icon->isMac ? size - margin : round(FrameTo * scale) - frame;
    if (isTiny && !icon->isMac) {
        from = 1;
        to = 13;
    }
    const CGRect square = CGRectMake(from, from, to - from, to - from);
    const double height = smallMarkHeight(size, icon->isMac), width = height * MarkBox.size.width / MarkBox.size.height;
    const double rim = size < WholePiece ? RimWidth : 0;
    CGPoint place;

    CGContextSaveGState(context);
    if (icon->isMac) {
        CGPathRef shape = tile(size / 2.0, size / 2.0 - margin);
        if (!isTiny) {
            clipToTile(context, shape, size * .015, size * .04, .45, SmallTileGround);
        } else {
            CGContextAddPath(context, shape);
            CGContextClip(context);
        }
        place = CGPointMake(round(size - margin - width - (isTiny ? .6 : size * .06)),
                            round(size - margin - height - (isTiny ? 1 : size * .06)));
    } else {
        const double room = rim > 0 ? .3 : 0; // The rim's, at the picture's edge.
        place = CGPointMake(size - width - room, size - height - room);
        CGContextSetFillColorWithColor(context, colour(Black, 1));
        CGContextFillRect(context, CGRectInset(square, -frame, -frame));
    }
    CGContextClipToRect(context, square);
    drawMap(icon, square);
    if (size >= WholePiece) {
        drawGrid(context, square, 4, 1, .24, YES);
    } else if (size >= 32) {
        drawGrid(context, square, 3, 1, .22, YES);
    } else {
        drawGrid(context, square, 2, 1, .18, YES);
    }
    drawMark(icon, place, height, rim, Shadow);
    CGContextRestoreGState(context);
    if (!icon->isMac) {
        drawMark(icon, place, height, rim, 0);
    }
}

/// The icon at `size`, 8 bits a channel, its colours multiplied by the alpha.
static CGImageRef drawn(CIImage *map, CGImageRef mark, int size, BOOL isMac) {
    Icon icon = {.size = size, .isMac = isMac, .map = map, .mark = mark};
    icon.context = CGBitmapContextCreate(NULL, size, size, 8, 0, space(), (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextTranslateCTM(icon.context, 0, size);
    CGContextScaleCTM(icon.context, 1, -1);
    if (size > LargestSmall) {
        drawLarge(&icon);
    } else {
        drawSmall(&icon);
    }
    CGImageRef picture = CGBitmapContextCreateImage(icon.context);
    CGContextRelease(icon.context);
    return picture;
}

static NSData *pngOf(CGImageRef picture) {
    return [[[NSBitmapImageRep alloc] initWithCGImage:picture] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

static void add16(NSMutableData *data, uint16_t value) {
    const uint16_t little = CFSwapInt16HostToLittle(value);
    [data appendBytes:&little length:sizeof little];
}

static void add32(NSMutableData *data, uint32_t value) {
    const uint32_t little = CFSwapInt32HostToLittle(value);
    [data appendBytes:&little length:sizeof little];
}

/// The picture as an icon's bitmap: its header, 32 bits a pixel from the last row up, then a mask of what's clear.
static NSData *bitmapOf(CGImageRef picture) {
    static const uint32_t HeaderBytes = 40, PixelBytes = 4, MaskRowBits = 32;
    const uint32_t size = (uint32_t)CGImageGetWidth(picture), rowBytes = size * PixelBytes;
    const uint32_t maskRow = (size + MaskRowBits - 1) / MaskRowBits * MaskRowBits / 8;
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:picture];
    NSMutableData *data = [NSMutableData data], *mask = [NSMutableData dataWithLength:maskRow * size];
    add32(data, HeaderBytes);
    add32(data, size);
    add32(data, size * 2); // The picture's rows and the mask's.
    add16(data, 1);
    add16(data, PixelBytes * 8);
    add32(data, 0);
    add32(data, (rowBytes + maskRow) * size);
    for (int i = 0; i < 4; i++) {
        add32(data, 0);
    }
    for (uint32_t row = 0; row < size; row++) {
        const uint8_t *from = rep.bitmapData + (size - 1 - row) * rep.bytesPerRow;
        uint8_t *clear = (uint8_t *)mask.mutableBytes + row * maskRow;
        for (uint32_t x = 0; x < size; x++) {
            const uint8_t *pixel = from + x * PixelBytes, alpha = pixel[3];
            uint8_t blueFirst[] = {0, 0, 0, alpha};
            for (int channel = 0; channel < 3 && alpha > 0; channel++) {
                blueFirst[2 - channel] = (uint8_t)MIN(255, (pixel[channel] * 255 + alpha / 2) / alpha);
            }
            [data appendBytes:blueFirst length:sizeof blueFirst];
            if (alpha == 0) {
                clear[x / 8] |= 0x80 >> (x % 8);
            }
        }
    }
    [data appendData:mask];
    return data;
}

static BOOL writeIco(CIImage *map, CGImageRef mark, NSString *file) {
    static const int Sizes[] = {16, 20, 24, 32, 40, 48, 64, 256};
    static const int Count = sizeof Sizes / sizeof *Sizes;
    static const uint32_t HeadBytes = 6, EntryBytes = 16;
    static const int LargestBitmap = 64;
    NSMutableData *head = [NSMutableData data], *pictures = [NSMutableData data];
    add16(head, 0);
    add16(head, 1);
    add16(head, Count);
    for (int i = 0; i < Count; i++) {
        CGImageRef picture = drawn(map, mark, Sizes[i], NO);
        NSData *data = Sizes[i] > LargestBitmap ? pngOf(picture) : bitmapOf(picture);
        const uint8_t shape[] = {(uint8_t)Sizes[i], (uint8_t)Sizes[i], 0, 0}; // 256 is written as 0.
        [head appendBytes:shape length:sizeof shape];
        add16(head, 1);
        add16(head, 32);
        add32(head, (uint32_t)data.length);
        add32(head, HeadBytes + Count * EntryBytes + (uint32_t)pictures.length);
        [pictures appendData:data];
        CGImageRelease(picture);
    }
    [head appendData:pictures];
    return [head writeToFile:file atomically:YES];
}

static BOOL writeIconset(CIImage *map, CGImageRef mark, NSString *folder) {
    static const int Points[] = {16, 32, 128, 256, 512};
    BOOL isWritten = [NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
    for (int i = 0; i < (int)(sizeof Points / sizeof *Points); i++) {
        for (int scale = 1; scale <= 2; scale++) {
            NSString *name = [NSString stringWithFormat:@"icon_%dx%d%@.png", Points[i], Points[i], scale == 2 ? @"@2x" : @""];
            CGImageRef picture = drawn(map, mark, Points[i] * scale, YES);
            isWritten = [pngOf(picture) writeToFile:[folder stringByAppendingPathComponent:name] atomically:YES] && isWritten;
            CGImageRelease(picture);
        }
    }
    return isWritten;
}

int main(int count, char **words) {
    @autoreleasepool {
        if (count != 4) {
            fprintf(stderr, "editor_icon <map.png> <mark.png> <out folder>\n");
            return 2;
        }
        CIImage *map = [CIImage imageWithContentsOfURL:[NSURL fileURLWithPath:@(words[1])]];
        CIImage *frame = [CIImage imageWithContentsOfURL:[NSURL fileURLWithPath:@(words[2])]];
        if (map == nil || frame == nil) {
            fprintf(stderr, "%s can't be read\n", words[map == nil ? 1 : 2]);
            return 1;
        }
        CGImageRef mark = [[CIContext context] createCGImage:frame fromRect:frame.extent format:kCIFormatRGBA8 colorSpace:space()];
        NSString *folder = @(words[3]);
        if (!writeIconset(map, mark, [folder stringByAppendingPathComponent:@"MCEditor.iconset"]) ||
            !writeIco(map, mark, [folder stringByAppendingPathComponent:@"mainframe.ico"])) {
            fprintf(stderr, "the icon can't be written in %s\n", words[3]);
            return 1;
        }
    }
    return 0;
}

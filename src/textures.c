#include "include/opl.h"
#include "include/textures.h"
#include "include/util.h"
#include "include/ioman.h"
#include <png.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_SIMD
#include "include/stb_image.h"

extern int debugOpenProbe(const char *path);

extern void *loader_png;
extern void *logo_png;
extern void *cross_png;
extern void *square_png;
extern void *circle_png;
extern void *triangle_png;
extern void *focus_png;
void *usb_png = &loader_png;
void *usb_bd_png = &loader_png;
void *ilk_bd_png = &loader_png;
void *m4s_bd_png = &loader_png;
void *hdd_bd_png = &loader_png;
void *hdd_png = &loader_png;
void *eth_png = &loader_png;
void *app_png = &loader_png;
void *Index_0_png = &loader_png;
void *Index_1_png = &loader_png;
void *Index_2_png = &loader_png;
void *Index_3_png = &loader_png;
void *Index_4_png = &loader_png;

void *left_png = &loader_png;
void *right_png = &loader_png;
void *select_png = &loader_png;
void *start_png = &loader_png;
void *up_png = &loader_png;
void *down_png = &loader_png;
void *L1_png = &loader_png;
void *L2_png = &loader_png;
void *L3_png = &loader_png;
void *R1_png = &loader_png;
void *R2_png = &loader_png;
void *R3_png = &loader_png;

void *background_png = &loader_png;
void *info_png = &loader_png;
void *cover_png = &loader_png;
void *disc_png = &loader_png;
void *screen_png = &loader_png;

void *ELF_png = &loader_png;
void *HDL_png = &loader_png;
void *ISO_png = &loader_png;
void *ZSO_png = &loader_png;
void *UL_png = &loader_png;
void *APPS_png = &loader_png;
void *CD_png = &loader_png;
void *DVD_png = &loader_png;
void *Aspect_s_png = &loader_png;
void *Aspect_w_png = &loader_png;
void *Aspect_w1_png = &loader_png;
void *Aspect_w2_png = &loader_png;
void *Device_1_png = &loader_png;
void *Device_2_png = &loader_png;
void *Device_3_png = &loader_png;
void *Device_4_png = &loader_png;
void *Device_5_png = &loader_png;
void *Device_6_png = &loader_png;
void *Device_all_png = &loader_png;

void *Scan_240p_png = &loader_png;
void *Scan_240p1_png = &loader_png;
void *Scan_480i_png = &loader_png;
void *Scan_480p_png = &loader_png;
void *Scan_480p1_png = &loader_png;
void *Scan_480p2_png = &loader_png;
void *Scan_480p3_png = &loader_png;
void *Scan_480p4_png = &loader_png;
void *Scan_480p5_png = &loader_png;
void *Scan_576i_png = &loader_png;
void *Scan_576p_png = &loader_png;
void *Scan_720p_png = &loader_png;
void *Scan_1080i_png = &loader_png;
void *Scan_1080i2_png = &loader_png;
void *Scan_1080p_png = &loader_png;
void *Vmode_multi_png = &loader_png;
void *Vmode_ntsc_png = &loader_png;
void *Vmode_pal_png = &loader_png;

void *case_png = &loader_png;
void *apps_case_png = &loader_png;

// Not related to screen size, just to limit at some point
static int maxSize = 720 * 512 * 4;

typedef struct
{
    int id;
    char *name;
    void **texture;
} texture_t;

typedef struct
{
    u8 red;
    u8 green;
    u8 blue;
    u8 alpha;
} png_clut_t;

typedef struct
{
    png_colorp palette;
    int numPalette;
    int numTrans;
    png_bytep trans;
} png_texture_t;

static png_texture_t pngTexture;

static texture_t internalDefault[TEXTURES_COUNT] = {
    {LOADER_ICON, "loader", &loader_png},
    {BDM_ICON, "usb", &usb_png},
    {USB_ICON, "usb_bd", &usb_bd_png},
    {ILINK_ICON, "ilk_bd", &ilk_bd_png},
    {MX4SIO_ICON, "m4s_bd", &m4s_bd_png},
    {HDD_BD_ICON, "hdd_bd", &hdd_bd_png},
    {HDD_ICON, "hdd", &hdd_png},
    {ETH_ICON, "eth", &eth_png},
    {APP_ICON, "app", &app_png},
    {INDEX_0, "Index_0", &Index_0_png},
    {INDEX_1, "Index_1", &Index_1_png},
    {INDEX_2, "Index_2", &Index_2_png},
    {INDEX_3, "Index_3", &Index_3_png},
    {INDEX_4, "Index_4", &Index_4_png},
    {LEFT_ICON, "left", &left_png},
    {RIGHT_ICON, "right", &right_png},
    {CROSS_ICON, "cross", &cross_png},
    {TRIANGLE_ICON, "triangle", &triangle_png},
    {CIRCLE_ICON, "circle", &circle_png},
    {SQUARE_ICON, "square", &square_png},
    {SELECT_ICON, "select", &select_png},
    {START_ICON, "start", &start_png},
    /* currently unused.
    {UP_ICON, "up", &up_png},
    {DOWN_ICON, "down", &down_png},
    {L1_ICON, "L1", &L1_png},
    {L2_ICON, "L2", &L2_png},
    {L3_ICON, "L3", &L3_png},
    {R1_ICON, "R1", &R1_png},
    {R2_ICON, "R2", &R2_png},
    {R3_ICON, "R3", &R3_png}, */
    {MAIN_BG, "background", &background_png},
    {INFO_BG, "info", &info_png},
    {COVER_DEFAULT, "cover", &cover_png},
    {DISC_DEFAULT, "disc", &disc_png},
    {SCREEN_DEFAULT, "screen", &screen_png},
    {ELF_FORMAT, "ELF", &ELF_png},
    {HDL_FORMAT, "HDL", &HDL_png},
    {ISO_FORMAT, "ISO", &ISO_png},
    {ZSO_FORMAT, "ZSO", &ZSO_png},
    {UL_FORMAT, "UL", &UL_png},
    {APP_MEDIA, "APP", &APPS_png},
    {CD_MEDIA, "CD", &CD_png},
    {DVD_MEDIA, "DVD", &DVD_png},
    {ASPECT_STD, "Aspect_s", &Aspect_s_png},
    {ASPECT_WIDE, "Aspect_w", &Aspect_w_png},
    {ASPECT_WIDE1, "Aspect_w1", &Aspect_w1_png},
    {ASPECT_WIDE2, "Aspect_w2", &Aspect_w2_png},
    {DEVICE_1, "Device_1", &Device_1_png},
    {DEVICE_2, "Device_2", &Device_2_png},
    {DEVICE_3, "Device_3", &Device_3_png},
    {DEVICE_4, "Device_4", &Device_4_png},
    {DEVICE_5, "Device_5", &Device_5_png},
    {DEVICE_6, "Device_6", &Device_6_png},
    {DEVICE_ALL, "Device_all", &Device_all_png},

    {SCAN_240P, "Scan_240p", &Scan_240p_png},
    {SCAN_240P1, "Scan_240p1", &Scan_240p1_png},
    {SCAN_480I, "Scan_480i", &Scan_480i_png},
    {SCAN_480P, "Scan_480p", &Scan_480p_png},
    {SCAN_480P1, "Scan_480p1", &Scan_480p1_png},
    {SCAN_480P2, "Scan_480p2", &Scan_480p2_png},
    {SCAN_480P3, "Scan_480p3", &Scan_480p3_png},
    {SCAN_480P4, "Scan_480p4", &Scan_480p4_png},
    {SCAN_480P5, "Scan_480p5", &Scan_480p5_png},
    {SCAN_576I, "Scan_576i", &Scan_576i_png},
    {SCAN_576P, "Scan_576p", &Scan_576p_png},
    {SCAN_720P, "Scan_720p", &Scan_720p_png},
    {SCAN_1080I, "Scan_1080i", &Scan_1080i_png},
    {SCAN_1080I2, "Scan_1080i2", &Scan_1080i2_png},
    {SCAN_1080P, "Scan_1080p", &Scan_1080p_png},
    {VMODE_MULTI, "Vmode_multi", &Vmode_multi_png},
    {VMODE_NTSC, "Vmode_ntsc", &Vmode_ntsc_png},
    {VMODE_PAL, "Vmode_pal", &Vmode_pal_png},
    {LOGO_PICTURE, "logo", &logo_png},
    {FOCUS_ICON, "focus", &focus_png},
    {CASE_OVERLAY, "case", &case_png},
    {APPS_CASE_OVERLAY, "apps_case", &apps_case_png},
};

int texLookupInternalTexId(const char *name)
{
    int i;
    int result = -1;

    for (i = 0; i < TEXTURES_COUNT; i++) {
        if (!strcmp(name, internalDefault[i].name)) {
            result = internalDefault[i].id;
            break;
        }
    }

    return result;
}

static int texSizeValidate(int width, int height, u8 psm)
{
    if (width > 1024 || height > 1024)
        return -1;

    if (gsKit_texture_size(width, height, (int)psm) > maxSize)
        return -1;

    return 0;
}

static void texPrepare(GSTEXTURE *texture)
{
    texture->Width = 0;                              // Must be set by loader
    texture->Height = 0;                             // Must be set by loader
    texture->PSM = GS_PSM_CT24;                      // Must be set by loader
    texture->ClutPSM = 0;                            // Default, can be set by loader
    texture->TBW = 0;                                // gsKit internal value
    texture->Mem = NULL;                             // Must be allocated by loader
    texture->Clut = NULL;                            // Default, can be set by loader
    texture->Vram = 0;                               // VRAM allocation handled by texture manager
    texture->VramClut = 0;                           // VRAM allocation handled by texture manager
    texture->Filter = GS_FILTER_LINEAR;              // Default
    texture->ClutStorageMode = GS_CLUT_STORAGE_CSM1; // Default
    // Do not load the texture to VRAM directly, only load it to EE RAM
    texture->Delayed = 1;
}

void texFree(GSTEXTURE *texture)
{
    if (texture->Mem) {
        free(texture->Mem);
        texture->Mem = NULL;
    }
    if (texture->Clut) {
        free(texture->Clut);
        texture->Clut = NULL;
    }
}

static int texEnd(png_structp pngPtr, png_infop infoPtr, void *pFileBuffer, int status)
{
    if (pFileBuffer != NULL)
        free(pFileBuffer);

    if (infoPtr != NULL)
        png_destroy_read_struct(&pngPtr, &infoPtr, (png_infopp)NULL);

    return status;
}

static void texReadMemFunction(png_structp pngPtr, png_bytep data, png_size_t length)
{
    void **PngBufferPtr = png_get_io_ptr(pngPtr);

    memcpy(data, *PngBufferPtr, length);
    *PngBufferPtr = (u8 *)(*PngBufferPtr) + length;
}

static void texReadPixels4(GSTEXTURE *texture, png_bytep *rowPointers, size_t size)
{
    unsigned char *pixel = (unsigned char *)texture->Mem;
    png_clut_t *clut = (png_clut_t *)texture->Clut;
    int i;

    memset(&clut[pngTexture.numPalette], 0, (16 - pngTexture.numPalette) * sizeof(clut[0]));

    for (i = 0; i < pngTexture.numPalette; i++) {
        int aVal = (i < pngTexture.numTrans) ? pngTexture.trans[i] : 255;
        clut[i].red = (pngTexture.palette[i].red * aVal) / 255;
        clut[i].green = (pngTexture.palette[i].green * aVal) / 255;
        clut[i].blue = (pngTexture.palette[i].blue * aVal) / 255;
        clut[i].alpha = (aVal == 255) ? 128 : (aVal >> 1);
    }

    for (i = 0; i < texture->Height; i++)
        memcpy(&pixel[i * (texture->Width / 2)], rowPointers[i], texture->Width / 2);

    for (i = 0; i < size; i++)
        pixel[i] = (pixel[i] << 4) | (pixel[i] >> 4);
}

static void texReadPixels8(GSTEXTURE *texture, png_bytep *rowPointers, size_t size)
{
    unsigned char *pixel = (unsigned char *)texture->Mem;
    png_clut_t *clut = (png_clut_t *)texture->Clut;
    int i;

    memset(&clut[pngTexture.numPalette], 0, (256 - pngTexture.numPalette) * sizeof(clut[0]));

    for (i = 0; i < pngTexture.numPalette; i++) {
        int aVal = (i < pngTexture.numTrans) ? pngTexture.trans[i] : 255;
        clut[i].red = (pngTexture.palette[i].red * aVal) / 255;
        clut[i].green = (pngTexture.palette[i].green * aVal) / 255;
        clut[i].blue = (pngTexture.palette[i].blue * aVal) / 255;
        clut[i].alpha = (aVal == 255) ? 128 : (aVal >> 1);
    }

    for (i = 0; i < pngTexture.numPalette; i++) {
        if ((i & 0x18) == 8) {
            png_clut_t tmp = clut[i];
            clut[i] = clut[i + 8];
            clut[i + 8] = tmp;
        }
    }

    for (i = 0; i < texture->Height; i++)
        memcpy(&pixel[i * texture->Width], rowPointers[i], texture->Width);
}

static void texReadPixels24(GSTEXTURE *texture, png_bytep *rowPointers, size_t size)
{
    struct pixel3
    {
        unsigned char r, g, b;
    };
    struct pixel3 *Pixels = (struct pixel3 *)texture->Mem;

    int i, j, k = 0;
    for (i = 0; i < texture->Height; i++) {
        for (j = 0; j < texture->Width; j++) {
            memcpy(&Pixels[k++], &rowPointers[i][4 * j], 3);
        }
    }
}

static void texReadPixels32(GSTEXTURE *texture, png_bytep *rowPointers, size_t size)
{
    struct pixel
    {
        unsigned char r, g, b, a;
    };
    struct pixel *Pixels = (struct pixel *)texture->Mem;

    int i, j, k = 0;
    for (i = 0; i < texture->Height; i++) {
        for (j = 0; j < texture->Width; j++) {
            int r = rowPointers[i][4 * j]; int g = rowPointers[i][4 * j + 1]; int b = rowPointers[i][4 * j + 2]; int a = rowPointers[i][4 * j + 3]; Pixels[k].r = (r * a) / 255; Pixels[k].g = (g * a) / 255; Pixels[k].b = (b * a) / 255;
            Pixels[k++].a = (a == 255) ? 128 : (a >> 1);
        }
    }
}

static void texReadData(GSTEXTURE *texture, png_structp pngPtr, png_infop infoPtr,
                        void (*texPngReadPixels)(GSTEXTURE *texture, png_bytep *rowPointers, size_t size))
{
    int rowBytes = png_get_rowbytes(pngPtr, infoPtr);
    size_t size = gsKit_texture_size_ee(texture->Width, texture->Height, texture->PSM);
    texture->Mem = memalign(128, size);

    // failed allocation
    if (!texture->Mem) {
        LOG("TEXTURES PngReadData: Failed to allocate %d bytes\n", size);
        return;
    }

    png_bytep *rowPointers = calloc(texture->Height, sizeof(png_bytep));

    png_bytep allRows = malloc(rowBytes * texture->Height);
    if (!allRows) {
        free(rowPointers);
        LOG("TEXTURES PngReadData: Failed to allocate memory for PNG rows\n");
        return;
    }

    for (int row = 0; row < texture->Height; row++)
        rowPointers[row] = &allRows[row * rowBytes];

    png_read_image(pngPtr, rowPointers);

    texPngReadPixels(texture, rowPointers, size);

    free(allRows);
    free(rowPointers);

    png_read_end(pngPtr, NULL);
}

static int texComputeDownscaledDims(int srcW, int srcH, int maxW, int maxH, int *dstW, int *dstH)
{
    int w = srcW;
    int h = srcH;

    if (w <= 0 || h <= 0)
        return 0;

    if (w <= maxW && h <= maxH) {
        *dstW = w;
        *dstH = h;
        return 0;
    }

    if ((long long)w * maxH >= (long long)h * maxW) {
        *dstW = maxW;
        *dstH = (int)(((long long)h * maxW + (w / 2)) / w);
    } else {
        *dstH = maxH;
        *dstW = (int)(((long long)w * maxH + (h / 2)) / h);
    }

    if (*dstW < 1) *dstW = 1;
    if (*dstH < 1) *dstH = 1;
    return 1;
}

static int texLoadJpegMem(GSTEXTURE *texture, const unsigned char *buf, int bufSize)
{
    int srcW = 0, srcH = 0, comp = 0;
    unsigned char *rgb;
    int dstW, dstH;
    int needScale;
    size_t size;

    rgb = stbi_load_from_memory(buf, bufSize, &srcW, &srcH, &comp, 3);
    if (!rgb || srcW <= 0 || srcH <= 0) {
        if (rgb)
            stbi_image_free(rgb);
        return ERR_BAD_FILE;
    }

    needScale = texComputeDownscaledDims(srcW, srcH, 320, 448, &dstW, &dstH);
    texture->Width = dstW;
    texture->Height = dstH;
    texture->PSM = GS_PSM_CT24;

    if (texSizeValidate(texture->Width, texture->Height, texture->PSM) < 0) {
        stbi_image_free(rgb);
        return ERR_BAD_DIMENSION;
    }

    size = gsKit_texture_size_ee(texture->Width, texture->Height, texture->PSM);
    texture->Mem = memalign(128, size);
    if (!texture->Mem) {
        stbi_image_free(rgb);
        return ERR_BAD_FILE;
    }

    if (!needScale) {
        memcpy(texture->Mem, rgb, (size_t)dstW * (size_t)dstH * 3);
    } else {
        unsigned char *dst = (unsigned char *)texture->Mem;
        int y, x;
        for (y = 0; y < dstH; y++) {
            int sy0 = (y * srcH) / dstH;
            int sy1 = ((y + 1) * srcH) / dstH;
            if (sy1 <= sy0) sy1 = sy0 + 1;
            if (sy1 > srcH) sy1 = srcH;
            for (x = 0; x < dstW; x++) {
                int sx0 = (x * srcW) / dstW;
                int sx1 = ((x + 1) * srcW) / dstW;
                int rSum = 0, gSum = 0, bSum = 0, cnt = 0;
                int sy, sx;
                if (sx1 <= sx0) sx1 = sx0 + 1;
                if (sx1 > srcW) sx1 = srcW;
                for (sy = sy0; sy < sy1; sy++) {
                    const unsigned char *row = rgb + ((size_t)sy * (size_t)srcW * 3);
                    for (sx = sx0; sx < sx1; sx++) {
                        rSum += row[sx * 3 + 0];
                        gSum += row[sx * 3 + 1];
                        bSum += row[sx * 3 + 2];
                        cnt++;
                    }
                }
                if (cnt < 1) cnt = 1;
                *dst++ = (unsigned char)(rSum / cnt);
                *dst++ = (unsigned char)(gSum / cnt);
                *dst++ = (unsigned char)(bSum / cnt);
            }
        }
    }

    stbi_image_free(rgb);
    return 0;
}

static void texReadDataDownscaled(GSTEXTURE *texture, png_structp pngPtr, png_infop infoPtr, int srcW, int srcH, int hasAlpha)
{
    int rowBytes = png_get_rowbytes(pngPtr, infoPtr);
    size_t size = gsKit_texture_size_ee(texture->Width, texture->Height, texture->PSM);
    png_bytep *rowPointers;
    png_bytep allRows;
    int dstW = texture->Width;
    int dstH = texture->Height;
    int y, x;

    texture->Mem = memalign(128, size);
    if (!texture->Mem)
        return;

    rowPointers = calloc(srcH, sizeof(png_bytep));
    allRows = malloc((size_t)rowBytes * (size_t)srcH);
    if (!rowPointers || !allRows) {
        if (allRows) free(allRows);
        if (rowPointers) free(rowPointers);
        free(texture->Mem);
        texture->Mem = NULL;
        return;
    }

    for (y = 0; y < srcH; y++)
        rowPointers[y] = &allRows[(size_t)y * (size_t)rowBytes];

    png_read_image(pngPtr, rowPointers);

    if (hasAlpha) {
        unsigned char *dst = (unsigned char *)texture->Mem;
        for (y = 0; y < dstH; y++) {
            int sy0 = (y * srcH) / dstH;
            int sy1 = ((y + 1) * srcH) / dstH;
            if (sy1 <= sy0) sy1 = sy0 + 1;
            if (sy1 > srcH) sy1 = srcH;
            for (x = 0; x < dstW; x++) {
                int sx0 = (x * srcW) / dstW;
                int sx1 = ((x + 1) * srcW) / dstW;
                int rSum = 0, gSum = 0, bSum = 0, aSum = 0, cnt = 0;
                int sy, sx;
                if (sx1 <= sx0) sx1 = sx0 + 1;
                if (sx1 > srcW) sx1 = srcW;
                for (sy = sy0; sy < sy1; sy++) {
                    const unsigned char *row = rowPointers[sy];
                    for (sx = sx0; sx < sx1; sx++) {
                        int a = row[sx * 4 + 3];
                        rSum += (row[sx * 4 + 0] * a) / 255;
                        gSum += (row[sx * 4 + 1] * a) / 255;
                        bSum += (row[sx * 4 + 2] * a) / 255;
                        aSum += a;
                        cnt++;
                    }
                }
                if (cnt < 1) cnt = 1;
                int aAvg = aSum / cnt;
                *dst++ = (unsigned char)(rSum / cnt);
                *dst++ = (unsigned char)(gSum / cnt);
                *dst++ = (unsigned char)(bSum / cnt);
                *dst++ = (unsigned char)((aAvg == 255) ? 128 : (aAvg >> 1));
            }
        }
    } else {
        unsigned char *dst = (unsigned char *)texture->Mem;
        for (y = 0; y < dstH; y++) {
            int sy0 = (y * srcH) / dstH;
            int sy1 = ((y + 1) * srcH) / dstH;
            if (sy1 <= sy0) sy1 = sy0 + 1;
            if (sy1 > srcH) sy1 = srcH;
            for (x = 0; x < dstW; x++) {
                int sx0 = (x * srcW) / dstW;
                int sx1 = ((x + 1) * srcW) / dstW;
                int rSum = 0, gSum = 0, bSum = 0, cnt = 0;
                int sy, sx;
                if (sx1 <= sx0) sx1 = sx0 + 1;
                if (sx1 > srcW) sx1 = srcW;
                for (sy = sy0; sy < sy1; sy++) {
                    const unsigned char *row = rowPointers[sy];
                    for (sx = sx0; sx < sx1; sx++) {
                        rSum += row[sx * 4 + 0];
                        gSum += row[sx * 4 + 1];
                        bSum += row[sx * 4 + 2];
                        cnt++;
                    }
                }
                if (cnt < 1) cnt = 1;
                *dst++ = (unsigned char)(rSum / cnt);
                *dst++ = (unsigned char)(gSum / cnt);
                *dst++ = (unsigned char)(bSum / cnt);
            }
        }
    }

    free(allRows);
    free(rowPointers);
    png_read_end(pngPtr, NULL);
}

static int texLoadAll(GSTEXTURE *texture, const char *filePath, int texId, void **textureData)
{
    texPrepare(texture);
    png_structp pngPtr = NULL;
    png_infop infoPtr = NULL;
    png_voidp readData = NULL;
    png_rw_ptr readFunction = NULL;
    void *PngFileBufferPtr;
    void *pFileBuffer = NULL;
    int fileSize = 0;

    if (filePath) {
        int fd = debugOpenProbe(filePath);
        if (fd < 0)
            return ERR_BAD_FILE;

        fileSize = lseek(fd, 0, SEEK_END);
        lseek(fd, 0, SEEK_SET);
        if (fileSize <= 8 || fileSize > 4 * 1024 * 1024) {
            close(fd);
            return ERR_BAD_FILE;
        }

        pFileBuffer = malloc(fileSize);
        if (pFileBuffer == NULL) {
            close(fd);
            return ERR_BAD_FILE; // There's no out of memory error...
        }

        if (read(fd, pFileBuffer, fileSize) != fileSize) {
            LOG("texLoadAll: failed to read file %s\n", filePath);
            free(pFileBuffer);
            close(fd);
            return ERR_BAD_FILE;
        }

        close(fd);

        // Auto-detect JPEG images (FF D8) and decode with stb_image
        {
            const unsigned char *sig = (const unsigned char *)pFileBuffer;
            if (sig[0] == 0xFF && sig[1] == 0xD8) {
                int jStatus = texLoadJpegMem(texture, sig, fileSize);
                free(pFileBuffer);
                return jStatus;
            }
        }

        PngFileBufferPtr = pFileBuffer;
        readData = &PngFileBufferPtr;
        readFunction = &texReadMemFunction;
    } else {
        if (textureData == NULL) {
            if (texId == -1 || !internalDefault[texId].texture)
                return ERR_BAD_FILE;
            textureData = internalDefault[texId].texture;
        }

        if (!textureData)
            return ERR_BAD_FILE;

        PngFileBufferPtr = textureData;
        readData = &PngFileBufferPtr;
        readFunction = &texReadMemFunction;
    }

    pngPtr = png_create_read_struct(PNG_LIBPNG_VER_STRING, (png_voidp)NULL, NULL, NULL);
    if (!pngPtr)
        return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_READ_STRUCT);

    infoPtr = png_create_info_struct(pngPtr);
    if (!infoPtr)
        return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_INFO_STRUCT);

    if (setjmp(png_jmpbuf(pngPtr)))
        return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_SET_JMP);

    png_set_read_fn(pngPtr, readData, readFunction);

    unsigned int sigRead = 0;
    png_set_sig_bytes(pngPtr, sigRead);
    png_read_info(pngPtr, infoPtr);

    png_uint_32 pngWidth, pngHeight;
    int bitDepth, colorType, interlaceType;
    png_get_IHDR(pngPtr, infoPtr, &pngWidth, &pngHeight, &bitDepth, &colorType, &interlaceType, NULL, NULL);

    // Reject absurd dimensions before allocating rows
    if (pngWidth == 0 || pngHeight == 0 || pngWidth > 2048 || pngHeight > 2048)
        return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_BAD_DIMENSION);

    int dstW = (int)pngWidth;
    int dstH = (int)pngHeight;
    int needDownscale = (filePath != NULL) && texComputeDownscaledDims((int)pngWidth, (int)pngHeight, 320, 448, &dstW, &dstH);

    if (bitDepth == 16)
        png_set_strip_16(pngPtr);

    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8)
            png_set_expand_gray_1_2_4_to_8(pngPtr);
        png_set_gray_to_rgb(pngPtr);
        if (png_get_valid(pngPtr, infoPtr, PNG_INFO_tRNS))
            png_set_tRNS_to_alpha(pngPtr);
    } else if (colorType == PNG_COLOR_TYPE_PALETTE && (needDownscale || bitDepth < 4)) {
        png_set_palette_to_rgb(pngPtr);
        if (png_get_valid(pngPtr, infoPtr, PNG_INFO_tRNS))
            png_set_tRNS_to_alpha(pngPtr);
    } else if (bitDepth < 4) {
        png_set_expand(pngPtr);
        if (png_get_valid(pngPtr, infoPtr, PNG_INFO_tRNS))
            png_set_tRNS_to_alpha(pngPtr);
    } else if ((colorType == PNG_COLOR_TYPE_RGB) && png_get_valid(pngPtr, infoPtr, PNG_INFO_tRNS)) {
        png_set_tRNS_to_alpha(pngPtr);
    }

    png_set_filler(pngPtr, 0xff, PNG_FILLER_AFTER);
    png_read_update_info(pngPtr, infoPtr);

    texture->Width = needDownscale ? dstW : (int)pngWidth;
    texture->Height = needDownscale ? dstH : (int)pngHeight;

    if (needDownscale) {
        int hasAlpha = (png_get_color_type(pngPtr, infoPtr) == PNG_COLOR_TYPE_RGB_ALPHA);
        texture->PSM = hasAlpha ? GS_PSM_CT32 : GS_PSM_CT24;
        if (texSizeValidate(texture->Width, texture->Height, texture->PSM) < 0) {
            texFree(texture);
            return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_BAD_DIMENSION);
        }
        texReadDataDownscaled(texture, pngPtr, infoPtr, (int)pngWidth, (int)pngHeight, hasAlpha);
        return texEnd(pngPtr, infoPtr, pFileBuffer, texture->Mem ? 0 : ERR_BAD_FILE);
    }

    void (*texPngReadPixels)(GSTEXTURE * texture, png_bytep * rowPointers, size_t size);
    switch (png_get_color_type(pngPtr, infoPtr)) {
        case PNG_COLOR_TYPE_RGB_ALPHA:
            texture->PSM = GS_PSM_CT32;
            texPngReadPixels = &texReadPixels32;
            break;
        case PNG_COLOR_TYPE_RGB:
            texture->PSM = GS_PSM_CT24;
            texPngReadPixels = &texReadPixels24;
            break;
        case PNG_COLOR_TYPE_PALETTE:
            pngTexture.palette = NULL;
            pngTexture.numPalette = 0;
            pngTexture.trans = NULL;
            pngTexture.numTrans = 0;

            png_get_PLTE(pngPtr, infoPtr, &pngTexture.palette, &pngTexture.numPalette);
            png_get_tRNS(pngPtr, infoPtr, &pngTexture.trans, &pngTexture.numTrans, NULL);
            texture->ClutPSM = GS_PSM_CT32;

            if (bitDepth == 4) {
                texture->PSM = GS_PSM_T4;
                texture->Clut = memalign(128, gsKit_texture_size_ee(8, 2, GS_PSM_CT32));
                memset(texture->Clut, 0, gsKit_texture_size_ee(8, 2, GS_PSM_CT32));

                texPngReadPixels = &texReadPixels4;
            } else if (bitDepth == 8) {
                texture->PSM = GS_PSM_T8;
                texture->Clut = memalign(128, gsKit_texture_size_ee(16, 16, GS_PSM_CT32));
                memset(texture->Clut, 0, gsKit_texture_size_ee(16, 16, GS_PSM_CT32));

                texPngReadPixels = &texReadPixels8;
            } else
                return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_BAD_DEPTH);
            break;
        default:
            return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_BAD_DEPTH);
    }

    if (texSizeValidate(texture->Width, texture->Height, texture->PSM) < 0) {
        texFree(texture);

        return texEnd(pngPtr, infoPtr, pFileBuffer, ERR_BAD_DIMENSION);
    }

    texReadData(texture, pngPtr, infoPtr, texPngReadPixels);

    return texEnd(pngPtr, infoPtr, pFileBuffer, texture->Mem ? 0 : ERR_BAD_FILE);
}

static int texLoad(GSTEXTURE *texture, const char *filePath)
{
    return texLoadAll(texture, filePath, -1, NULL);
}

int texLoadInternal(GSTEXTURE *texture, int texId)
{
    return texLoadAll(texture, NULL, texId, NULL);
}

int texLoadMem(GSTEXTURE *texture, void **textureData)
{
    return texLoadAll(texture, NULL, -1, textureData);
}

static void texNormalizePathForDevice(char *filePath, size_t maxLen)
{
    int i;
    if (strncasecmp(filePath, "host", 4) == 0 || strncasecmp(filePath, "smb", 3) == 0) {
        for (i = 0; filePath[i]; i++) {
            if (filePath[i] == '/')
                filePath[i] = '\\';
        }
        // smbman rejects "smb0:\ART\..." — strip leading '\' immediately after "smbN:"
        if (strncasecmp(filePath, "smb", 3) == 0) {
            char *colon = strchr(filePath, ':');
            if (colon != NULL && colon[1] == '\\') {
                memmove(colon + 1, colon + 2, strlen(colon + 2) + 1);
            }
        }
    }
    (void)maxLen;
}

int texDiscoverLoad(GSTEXTURE *texture, const char *path, int texId)
{
    static const char *exts[] = {"png", "jpg", "PNG", "JPG", "jpeg", "JPEG"};
    char filePath[256];
    int e;

    LOG("texDiscoverLoad(%s)\n", path);

    for (e = 0; e < (int)(sizeof(exts) / sizeof(exts[0])); e++) {
        if (texId != -1)
            snprintf(filePath, sizeof(filePath), "%s%s.%s", path, internalDefault[texId].name, exts[e]);
        else
            snprintf(filePath, sizeof(filePath), "%s.%s", path, exts[e]);

        texNormalizePathForDevice(filePath, sizeof(filePath));

        int fd = debugOpenProbe(filePath);
        if (fd >= 0) {
            close(fd);
            if (texLoad(texture, filePath) >= 0)
                return 0;
        }
    }

    return ERR_BAD_FILE;
}

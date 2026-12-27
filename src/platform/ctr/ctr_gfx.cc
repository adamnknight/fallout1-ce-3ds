#include <malloc.h>

#include "ctr_input.h"
#include "ctr_gfx.h"
#include "ctr_rectmap.h"
#include "ctr_stereo.h"
#include "ctr_sys.h"
#include "ctr_touchpad.h"

#include "vshader_shbin.h"
#include "frame_tex.h"

#include "plib/color/color.h"
#include "plib/gnw/gnw.h"
#include "plib/gnw/memory.h"
#include "plib/gnw/mouse.h"
#include "plib/gnw/text.h"

#include "game/gmouse.h"
#include "game/intface.h"
#include "game/map.h"

namespace fallout {

ctr_gfx_t ctr_gfx;
ctr_rectMap_t ctr_rectMap;

static DVLB_s *vshader_dvlb;
static shaderProgram_s program;
static int8_t uLoc_projection;

static C3D_Mtx topProjection;
static C3D_Mtx bottomProjection;

static C3D_RenderTarget *topRenderTarget;
static C3D_RenderTarget *topRightRenderTarget;
static C3D_RenderTarget *bottomRenderTarget;

static uint8_t *renderTextureData;
static const uint16_t renderTextureWidth = 1024;
static const uint16_t renderTextureHeight = 512;
static const uint32_t renderTextureStride = renderTextureWidth * 3;
static const uint32_t renderTextureByteCount = renderTextureStride * renderTextureHeight;

// The game picture is 640 wide, which leaves columns 640-1023 of the texture
// free. They hold what the top screen keeps showing behind a small window, in
// two halves, and the touchpad strip.
#define KEPT_X 640
#define KEPT_HALF_WIDTH 200
#define KEPT_HEIGHT 240
#define PAD_X 840
#define PAD_HALF_WIDTH (TOUCHPAD_WIDTH / 2)

static uint8_t padPixels[TOUCHPAD_WIDTH * TOUCHPAD_HEIGHT];
static bool padDrawn = false;

// True when the top screen keeps showing the map, false for a picture of the
// menu the small window opened from.
static bool keptIsMap = true;

static C3D_Tex render_tex;
static C3D_Tex static_tex;

// Both eyes' pictures of the map, one above the other.
static const int eyeTextureSize = 512;
static uint8_t *eyeTextureData;
static C3D_Tex eye_tex;
static uint8_t eyePixels[2][STEREO_VIEW_WIDTH * STEREO_VIEW_HEIGHT];

// The interface bar with the status indicators above it.
#define INTERFACE_TOP_Y 359

static bool canBeWide;
static float stereoStrength;
static bool targetTop;

static C2D_TextBuf overlayTextBuf;

void beginRender(bool vSync);
void drawTopRenderTarget(C3D_RenderTarget* target, uint32_t clearColor);
void drawBottomRenderTarget(uint32_t clearColor);
void finishRender();

void drawRects();

static bool loadTextureFromMem(C3D_Tex* tex, C3D_TexCube* cube, const void* data, size_t size)
{
	Tex3DS_Texture t3x = Tex3DS_TextureImport(data, size, tex, cube, true);
	if (!t3x)
		return false;

	Tex3DS_TextureFree(t3x);
	return true;
}

static bool loadTextureFromFile(C3D_Tex* tex, C3D_TexCube* cube, const char* filePath)
{
	FILE* file = fopen(filePath, "rb");
	if (!file)
		return false;

	fseek(file, 0, SEEK_END);
	size_t size = ftell(file);
	rewind(file);

	void* data = malloc(size);
	if (!data) {
		fclose(file);
		return false;
	}

	size_t bytesRead = fread(data, 1, size, file);
	fclose(file);

	if (bytesRead != size) {
		free(data);
		return false;
	}

	bool result = loadTextureFromMem(tex, cube, data, size);

	free(data);

	return result;
}

#ifdef _DEBUG_OVERLAY
void show_overlay(void)
{
    if (!ctr_gfx.overlayEnable && !ctr_gfx.overlayEnableExtra)
        return;

    C2D_Prepare();
    C2D_SceneTarget(bottomRenderTarget);
    C2D_TextBufClear(overlayTextBuf);
    C2D_Text dynamicText;

    char fpsBuffer[32];
    char buffer[512];

    if ((ctr_gfx.overlayEnable) && (ctr_gfx.overlayEnableExtra)) {
        snprintf(fpsBuffer, sizeof(buffer), "FPS: %5.2f", ctr_sys_get_fps());
        snprintf(buffer, sizeof(buffer),
                "%s  MEM: %3.2f MB / %3.2f MB\n\ngpu: %5.2f%%  cpu: %5.2f%%  cmdBuf:%5.2f%%\nisWide: %s\nCur mem: %6d blocks, %9u bytes\nMax mem: %6d blocks, %9u bytes\n\nLinear Heap at start: %9.2f MB\nHeap at start:           %9.2f MB\nLinear Heap current : %9.2f MB\nHeap current :           %9.2f MB",
                fpsBuffer,get_mem_allocated() / (1024.0f * 1024.0f),get_max_allocated() / (1024.0f * 1024.0f),
                C3D_GetDrawingTime()*6, C3D_GetProcessingTime()*6, C3D_GetCmdBufUsage()*100, ctr_gfx.isWide?"true":"false",
                get_num_blocks(),get_mem_allocated(),get_max_blocks(),get_max_allocated(),
                linearHeapAvailableAtStart / (1024.0f * 1024.0f),
                heapAvailableAtStart / (1024.0f * 1024.0f),
                linearHeapAvailable / (1024.0f * 1024.0f),
                heapAvailable / (1024.0f * 1024.0f)
        );
        C2D_DrawRectSolid(10, 10, 0.9, 300, 25, C2D_Color32f(0, 1, 0, 0.5));
        C2D_DrawRectSolid(10, 42, 0.9, 300, 65, C2D_Color32f(1, 0, 1, 0.5));
		C2D_DrawRectSolid(10,114, 0.9, 300, 75, C2D_Color32f(0, 0, 1, 0.5));
    } else if (ctr_gfx.overlayEnable) {
        snprintf(fpsBuffer, sizeof(buffer), "FPS: %5.2f", ctr_sys_get_fps());
        snprintf(buffer, sizeof(buffer),
                "%s  MEM: %3.2f MB / %3.2f MB",
                fpsBuffer,get_mem_allocated() / (1024.0f * 1024.0f),get_max_allocated() / (1024.0f * 1024.0f));
        C2D_DrawRectSolid(10, 10, 0.9, 300, 25, C2D_Color32f(0, 1, 0, 0.5));
    } else if (ctr_gfx.overlayEnableExtra) {
        snprintf(buffer, sizeof(buffer),
                "gpu: %5.2f%%  cpu: %5.2f%%  cmdBuf:%5.2f%%\nisWide: %s\nCur mem: %6d blocks, %9u bytes\nMax mem: %6d blocks, %9u bytes\n\nLinear Heap at start: %9.2f MB\nHeap at start:           %9.2f MB\nLinear Heap current : %9.2f MB\nHeap current :           %9.2f MB",
                C3D_GetDrawingTime()*6, C3D_GetProcessingTime()*6, C3D_GetCmdBufUsage()*100, ctr_gfx.isWide?"true":"false",
                get_num_blocks(),get_mem_allocated(),get_max_blocks(),get_max_allocated(),
                linearHeapAvailableAtStart / (1024.0f * 1024.0f),
                heapAvailableAtStart / (1024.0f * 1024.0f),
                linearHeapAvailable / (1024.0f * 1024.0f),
                heapAvailable / (1024.0f * 1024.0f)
        );
        C2D_DrawRectSolid(10, 10, 0.9, 300, 65, C2D_Color32f(1, 0, 1, 0.5));
        C2D_DrawRectSolid(10, 80, 0.9, 300, 75, C2D_Color32f(0, 0, 1, 0.5));
    }
    C2D_TextParse(&dynamicText, overlayTextBuf, buffer);
    C2D_TextOptimize(&dynamicText);
    C2D_DrawText(&dynamicText, C2D_WithColor, 20.0f, 15.0f, 1.0f, 0.5f, 0.5f, C2D_Color32f(1, 1, 1, 1));
    C2D_Flush();
}
#endif

inline void _drawRect(const float texW , const float texH, const float subTexX, const float subTexY, const float subTexW, const float subTexH,
        const float posX, const float posY, const float width, const float height)
{
    const float vertZ = 0.5f;
    const float vertW = 1.f;

    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    {
        // Bottom left corner
        C3D_ImmSendAttrib(posX, posY, vertZ, vertW);                                   // v0 = position xyzw
        C3D_ImmSendAttrib(subTexX / texW, 1.f - (subTexY + subTexH) / texH, 0.f, 0.f); // v1 = texcoord uv

        // Bottom right corner
        C3D_ImmSendAttrib(width + posX, posY, vertZ, vertW);
        C3D_ImmSendAttrib((subTexX + subTexW) / texW, 1.f - (subTexY + subTexH) / texH, 0.f, 0.f);

        // Top left corner
        C3D_ImmSendAttrib(posX, height + posY, vertZ, vertW);
        C3D_ImmSendAttrib(subTexX / texW, 1.f - subTexY / texH, 0.f, 0.f);

        // Top right corner
        C3D_ImmSendAttrib(width + posX, height + posY, vertZ, vertW);
        C3D_ImmSendAttrib((subTexX + subTexW) / texW, 1.f - subTexY / texH, 0.f, 0.f);
    }
    C3D_ImmDrawEnd();
}

inline void drawRect(const float subTexX, const float subTexY, const float subTexW, const float subTexH,
        const float posX, const float posY, const float width, const float height)
{
    float newPosX = posX;
    float newWidth = width;

    const float texW = renderTextureWidth;
    const float texH = renderTextureHeight;

    if (targetTop && ctr_gfx.isWide) {
        newPosX *= 2.f;
        newWidth *= 2.f;
    }

    _drawRect(texW, texH, subTexX, subTexY, subTexW, subTexH, newPosX, posY, newWidth, height);
}

static void drawMapRect(const rectMap_t *rect, float shift_x)
{
    drawRect(rect->src_x, rect->src_y, rect->src_w, rect->src_h,
            shift_x + rect->dst_x, rect->dst_y, rect->dst_w, rect->dst_h);
}

static void drawBar(float shift_x)
{
    for (int i = 0; i < numRectsInMap[DISPLAY_GUI]; i++)
        drawMapRect(rectMaps[DISPLAY_GUI][i], shift_x);

    for (int i = 0; i < getIndicatorSlotNum(); i++)
        drawMapRect(rectMaps[DISPLAY_GUI_INDICATOR][i], shift_x);
}

// The only scaled picture, so the only one that is smoothed.
static void drawMovie(float shift_x)
{
    C3D_TexSetFilter(&render_tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexBind(0, &render_tex);
    drawMapRect(&ctr_movie_rect, shift_x);
    C3D_TexSetFilter(&render_tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexBind(0, &render_tex);
}

static uint8_t *texturePixel(int x, int y)
{
    return renderTextureData + y * renderTextureStride + x * 3;
}

void ctr_gfx_keep_top(bool from_map)
{
    keptIsMap = from_map;
    if (from_map)
        return;

    // The texture still holds the last picture, without the new window.
    for (int y = 0; y < KEPT_HEIGHT; y++) {
        for (int half = 0; half < 2; half++)
            memcpy(texturePixel(KEPT_X, y + half * KEPT_HEIGHT),
                    texturePixel(ctr_view.top_x + half * KEPT_HALF_WIDTH, ctr_view.top_y + y),
                    KEPT_HALF_WIDTH * 3);
    }
}

// The part of the map the top screen shows. In the swapped layout the view is
// narrower and can start too far right for the top screen.
static void keptMapOrigin(int *x, int *y)
{
    *x = (int)rectMaps[DISPLAY_FIELD][0]->src_x;
    *y = (int)rectMaps[DISPLAY_FIELD][0]->src_y;
    if (*x > STEREO_MAP_WIDTH - KEPT_HALF_WIDTH * 2)
        *x = STEREO_MAP_WIDTH - KEPT_HALF_WIDTH * 2;
}

// Takes the map from its own window, so without the windows in front of it.
static void updateKeptMap(const SDL_Color *palette)
{
    const unsigned char *map = win_get_buf(display_win);
    if (!ctr_popup.visible || !keptIsMap || map == NULL)
        return;

    int view_x, view_y;
    keptMapOrigin(&view_x, &view_y);

    for (int y = 0; y < KEPT_HEIGHT; y++) {
        for (int half = 0; half < 2; half++) {
            const unsigned char *src = map + (view_y + y) * STEREO_MAP_WIDTH + view_x + half * KEPT_HALF_WIDTH;
            uint8_t *dst = texturePixel(KEPT_X, y + half * KEPT_HEIGHT);
            for (int x = 0; x < KEPT_HALF_WIDTH; x++) {
                const SDL_Color *color = &palette[src[x]];
                *dst++ = color->b;
                *dst++ = color->g;
                *dst++ = color->r;
            }
        }
    }
}

// Draws the strip in game colours, once, as palette indexes.
static void drawPadPixels()
{
    const int frame = colorTable[14 << 5];
    const int dots = colorTable[7 << 5];
    const char *label = "TOUCHPAD";

    memset(padPixels, colorTable[0], sizeof(padPixels));

    for (int y = 8; y < TOUCHPAD_HEIGHT - 4; y += 8) {
        for (int x = 8; x < TOUCHPAD_WIDTH - 4; x += 8)
            padPixels[y * TOUCHPAD_WIDTH + x] = dots;
    }

    for (int x = 2; x < TOUCHPAD_WIDTH - 2; x++) {
        padPixels[2 * TOUCHPAD_WIDTH + x] = frame;
        padPixels[(TOUCHPAD_HEIGHT - 3) * TOUCHPAD_WIDTH + x] = frame;
    }
    for (int y = 2; y < TOUCHPAD_HEIGHT - 2; y++) {
        padPixels[y * TOUCHPAD_WIDTH + 2] = frame;
        padPixels[y * TOUCHPAD_WIDTH + TOUCHPAD_WIDTH - 3] = frame;
    }

    int font = text_curr();
    text_font(101);
    int width = text_width(label);
    int left = (TOUCHPAD_WIDTH - width) / 2;
    int top = (TOUCHPAD_HEIGHT - text_height()) / 2;
    for (int y = top - 2; y < top + text_height() + 2; y++)
        memset(padPixels + y * TOUCHPAD_WIDTH + left - 6, colorTable[0], width + 12);
    text_to_buf(padPixels + top * TOUCHPAD_WIDTH + left, label, width, TOUCHPAD_WIDTH, frame);
    text_font(font);

    padDrawn = true;
}

static bool padVisible()
{
    return ctr_rectMap.active == DISPLAY_GUI && !intface_is_hidden()
        && gmouse_get_cursor() != MOUSE_CURSOR_WAIT_PLANET; // loading
}

// Colours the strip with the current palette, so that it fades with the game.
static void updatePad(const SDL_Color *palette)
{
    if (!padVisible())
        return;

    if (!padDrawn)
        drawPadPixels();

    for (int y = 0; y < TOUCHPAD_HEIGHT; y++) {
        for (int half = 0; half < 2; half++) {
            uint8_t *dst = texturePixel(PAD_X, y + half * TOUCHPAD_HEIGHT);
            uint8_t *src = padPixels + y * TOUCHPAD_WIDTH + half * PAD_HALF_WIDTH;
            for (int x = 0; x < PAD_HALF_WIDTH; x++) {
                const SDL_Color *color = &palette[src[x]];
                *dst++ = color->b;
                *dst++ = color->g;
                *dst++ = color->r;
            }
        }
    }
}

static void drawPad()
{
    if (!padVisible())
        return;

    for (int half = 0; half < 2; half++)
        drawRect(PAD_X, half * TOUCHPAD_HEIGHT, PAD_HALF_WIDTH, TOUCHPAD_HEIGHT,
                half * PAD_HALF_WIDTH, KEPT_HEIGHT - TOUCHPAD_HEIGHT, PAD_HALF_WIDTH, TOUCHPAD_HEIGHT);
}

static void drawKeptTop()
{
    for (int half = 0; half < 2; half++)
        drawRect(KEPT_X, half * KEPT_HEIGHT, KEPT_HALF_WIDTH, KEPT_HEIGHT,
                half * KEPT_HALF_WIDTH, 0, KEPT_HALF_WIDTH, KEPT_HEIGHT);
}

static void drawPopup()
{
    drawRect(ctr_popup.src_x, ctr_popup.src_y, ctr_popup.width, ctr_popup.height,
            ctr_popup.dst_x, KEPT_HEIGHT - ctr_popup.dst_y - ctr_popup.height,
            ctr_popup.width, ctr_popup.height);
}

static bool isMapOnTop()
{
    return ctr_popup.visible ? keptIsMap : ctr_rectMap.active == DISPLAY_GUI;
}

static void updateView()
{
    if (ctr_rectMap.active == DISPLAY_SPLASH) {
        ctr_view_follow(ctr_view.bot_x);
    } else {
        int x, y;
        mouse_get_position(&x, &y);
        ctr_view_follow(x);
    }
}

static void drawTop(bool right)
{
    if (isMapOnTop() && ctr_gfx.isStereo) {
        C3D_TexBind(0, &eye_tex);
        _drawRect(eyeTextureSize, eyeTextureSize, 0, right ? STEREO_VIEW_HEIGHT : 0, STEREO_VIEW_WIDTH, STEREO_VIEW_HEIGHT,
                0, 0, STEREO_VIEW_WIDTH, STEREO_VIEW_HEIGHT);
        C3D_TexBind(0, &render_tex);
    } else if (ctr_popup.visible) {
        drawKeptTop();
    } else if (ctr_rectMap.active == DISPLAY_GUI) {
        drawMapRect(rectMaps[DISPLAY_FIELD][0], 0);
    } else if (ctr_rectMap.active == DISPLAY_FIELD) {
        drawBar(40);
    } else if (ctr_rectMap.active == DISPLAY_MOVIE) {
        drawMovie(ctr_gfx.isStereo ? ctr_stereo_flat_shift(right, stereoStrength) : 0);
    } else {
        drawRect(ctr_view.top_x, ctr_view.top_y, 400, 240, 0, 0, 400, 240);
    }
}

static void drawBottom()
{
    if (ctr_popup.visible) {
        drawPopup();
    } else if (ctr_rectMap.active == DISPLAY_GUI) {
        drawPad();
        drawBar(0);
    } else if (ctr_rectMap.active == DISPLAY_FIELD) {
        drawMapRect(rectMaps[DISPLAY_FIELD][0], 0);
    } else if (ctr_rectMap.active == DISPLAY_MOVIE) {
        drawRect(MOVIE_SUBTITLE_X, MOVIE_SUBTITLE_Y, MOVIE_SUBTITLE_WIDTH, MOVIE_SUBTITLE_HEIGHT,
                0, (240 - MOVIE_SUBTITLE_HEIGHT) / 2, MOVIE_SUBTITLE_WIDTH, MOVIE_SUBTITLE_HEIGHT);
    } else {
        drawRect(ctr_view.bot_x, ctr_view.bot_y, 320, 240, 0, 0, 320, 240);
    }
}

void drawRects()
{
    if (!ctr_rectmap_is_game() && !ctr_popup.visible && ctr_rectMap.active != DISPLAY_MOVIE)
        updateView();

    beginRender(false);
    drawTopRenderTarget(topRenderTarget, 0x000000);
    drawTop(false);

    if (ctr_gfx.isStereo) {
        drawTopRenderTarget(topRightRenderTarget, 0x000000);
        drawTop(true);
    }

    drawBottomRenderTarget(0x000000);

    drawBottom();

#ifdef _DEBUG_OVERLAY
    show_overlay();
#endif

    finishRender();
}

// The top screen has 800 narrow columns: one 800 column picture (wide), or 400
// for each eye. Follow the 3D slider between the two.
static void updateStereo()
{
    stereoStrength = canBeWide ? osGet3DSliderState() : 0.f;

    bool wantStereo = stereoStrength > 0.f;
    if (wantStereo == ctr_gfx.isStereo)
        return;

    C3D_FrameSync();
    ctr_gfx.isStereo = wantStereo;
    ctr_gfx.isWide = canBeWide && !wantStereo;
    if (wantStereo) {
        gfxSetWide(false);
        gfxSet3D(true);
    } else {
        gfxSet3D(false);
        gfxSetWide(ctr_gfx.isWide);
    }
    ctr_gfx_reinit();
}

// Draws the map once for each eye and uploads both pictures.
static void updateEyes(SDL_Surface* surface)
{
    const unsigned char* map = win_get_buf(display_win);
    if (map == NULL)
        return;

    int view_x, view_y;
    keptMapOrigin(&view_x, &view_y);

    // Behind a small window there is only the map, with no cursor on it.
    const unsigned char* screen = ctr_popup.visible ? map : (const unsigned char*)surface->pixels;
    int pitch = ctr_popup.visible ? STEREO_MAP_WIDTH : surface->pitch;
    const SDL_Color* palette = surface->format->palette->colors;
    int mouse_x, mouse_y;
    mouse_get_position(&mouse_x, &mouse_y);

    ctr_stereo_render_eyes(eyePixels[0], eyePixels[1], stereoStrength,
            screen, pitch, map, STEREO_MAP_WIDTH,
            view_x, view_y, mouse_x, mouse_y);

    for (int eye = 0; eye < 2; eye++) {
        const uint8_t* src = eyePixels[eye];
        for (int y = 0; y < STEREO_VIEW_HEIGHT; y++) {
            uint8_t* dst = eyeTextureData + (eye * STEREO_VIEW_HEIGHT + y) * eyeTextureSize * 3;
            for (int x = 0; x < STEREO_VIEW_WIDTH; x++) {
                const SDL_Color* color = &palette[*src++];
                *dst++ = color->b;
                *dst++ = color->g;
                *dst++ = color->r;
            }
        }
    }

    GSPGPU_FlushDataCache(eyeTextureData, eyeTextureSize * eyeTextureSize * 3);
    C3D_SyncDisplayTransfer((u32*)eyeTextureData, GX_BUFFER_DIM(eyeTextureSize, eyeTextureSize),
            (u32*)eye_tex.data, GX_BUFFER_DIM(eyeTextureSize, eyeTextureSize), TEXTURE_TRANSFER_FLAGS);
}

void ctr_gfx_draw(SDL_Surface* gSdlSurface)
{
    updateStereo();

    C3D_BindProgram(&program);

    uLoc_projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    C3D_AttrInfo* attrInfo = C3D_GetAttrInfo();
    AttrInfo_Init(attrInfo);
    AttrInfo_AddLoader(attrInfo, 0, GPU_FLOAT, 3); // v0=position
    AttrInfo_AddLoader(attrInfo, 1, GPU_FLOAT, 2); // v1=texcoord

    Mtx_OrthoTilt(&topProjection, 0, ctr_gfx.isWide ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP, 0, GSP_SCREEN_WIDTH, 0.1f, 1.f, true);
    Mtx_OrthoTilt(&bottomProjection, 0, GSP_SCREEN_HEIGHT_BOTTOM, 0, GSP_SCREEN_WIDTH, 0.1f, 1.f, true);

    Uint8* dst = (Uint8*)renderTextureData;
    Uint8* src = (Uint8*)gSdlSurface->pixels;
    SDL_Color* palette = gSdlSurface->format->palette->colors;

    int surfaceWidth = gSdlSurface->w;
    int surfaceHeight = gSdlSurface->h;

    int chunk = 16;

    ctr_popup_update();

    // In 3D the map has its own pictures, so only the interface is needed. A
    // small window can be anywhere in the picture.
    bool isStereoMap = ctr_gfx.isStereo && isMapOnTop();

    for (int y = isStereoMap && !ctr_popup.visible ? INTERFACE_TOP_Y : 0; y < surfaceHeight; y++) {
        Uint8* rowDst = dst + y * renderTextureStride;
        Uint8* rowSrc = src + y * surfaceWidth;

        int x = 0;

        // chunks of 16 pixels
        for (; x <= surfaceWidth - chunk; x += chunk) {
            for (int i = 0; i < chunk; i++) {
                Uint32 colorIndex = rowSrc[x + i];
                SDL_Color pixelColor = palette[colorIndex];

                rowDst[(x + i) * 3 + 0] = pixelColor.b;
                rowDst[(x + i) * 3 + 1] = pixelColor.g;
                rowDst[(x + i) * 3 + 2] = pixelColor.r;
            }
        }

        // remaining pixels
        for (; x < surfaceWidth; x++) {
            Uint32 colorIndex = rowSrc[x];
            SDL_Color pixelColor = palette[colorIndex];

            rowDst[x * 3 + 0] = pixelColor.b;
            rowDst[x * 3 + 1] = pixelColor.g;
            rowDst[x * 3 + 2] = pixelColor.r;
        }
    }

    updateKeptMap(palette);
    updatePad(palette);

    GSPGPU_FlushDataCache(renderTextureData, renderTextureByteCount);

    C3D_SyncDisplayTransfer((u32*)renderTextureData, GX_BUFFER_DIM(renderTextureWidth, renderTextureHeight),
            (u32*)render_tex.data, GX_BUFFER_DIM(renderTextureWidth, renderTextureHeight), TEXTURE_TRANSFER_FLAGS);

    GSPGPU_FlushDataCache(render_tex.data, renderTextureByteCount);

    if (isStereoMap)
        updateEyes(gSdlSurface);

    C3D_TexBind(0, &render_tex);

    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);

    drawRects();
}

void beginRender(bool vSync)
{
    C3D_FrameBegin(vSync ? C3D_FRAME_SYNCDRAW : 0);
}

void drawTopRenderTarget(C3D_RenderTarget* target, uint32_t clearColor)
{
    C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clearColor, 0);
    C3D_FrameDrawOn(target);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_projection, &topProjection);
    targetTop = true;
}

void drawBottomRenderTarget(uint32_t clearColor)
{
    C3D_RenderTargetClear(bottomRenderTarget, C3D_CLEAR_ALL, clearColor, 0);
    C3D_FrameDrawOn(bottomRenderTarget);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_projection, &bottomProjection);
    targetTop = false;
}

void finishRender()
{
    C3D_FrameEnd(0);
}

void initTransferTexture()
{
    renderTextureData = (uint8_t *)linearAlloc(renderTextureByteCount);

    memset(renderTextureData, 0, renderTextureByteCount);

    C3D_TexInitVRAM(&render_tex, renderTextureWidth, renderTextureHeight, GPU_RGB8);

    // Nearest sampling both ways: blending would alter pixels, notably when
    // wide mode draws each one into two columns.
    C3D_TexSetFilter(&render_tex, GPU_NEAREST, GPU_NEAREST);

    size_t eyeTextureByteCount = eyeTextureSize * eyeTextureSize * 3;
    eyeTextureData = (uint8_t *)linearAlloc(eyeTextureByteCount);
    if (eyeTextureData == NULL || !C3D_TexInit(&eye_tex, eyeTextureSize, eyeTextureSize, GPU_RGB8)) {
        GNWSystemError("eye texture failed\n");
        exit(EXIT_FAILURE);
    }
    memset(eyeTextureData, 0, eyeTextureByteCount);
    C3D_TexSetFilter(&eye_tex, GPU_NEAREST, GPU_NEAREST);
}

void ctr_gfx_reinit()
{
    C3D_RenderTargetDelete(topRenderTarget);
    if (topRightRenderTarget != NULL) {
        C3D_RenderTargetDelete(topRightRenderTarget);
        topRightRenderTarget = NULL;
    }
    if (ctr_gfx.isStereo) {
        topRightRenderTarget = C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, GSP_SCREEN_HEIGHT_TOP, GPU_RB_RGB8, GPU_RB_DEPTH16);
        C3D_RenderTargetSetOutput(topRightRenderTarget, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
    }

    topRenderTarget = C3D_RenderTargetCreate(
            GSP_SCREEN_WIDTH, ctr_gfx.isWide ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP, GPU_RB_RGB8, GPU_RB_DEPTH16);
    C3D_RenderTargetSetOutput(topRenderTarget, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);

    C3D_BindProgram(&program);

    uLoc_projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");

    C3D_AttrInfo *attrInfo = C3D_GetAttrInfo();
    AttrInfo_Init(attrInfo);
    AttrInfo_AddLoader(attrInfo, 0, GPU_FLOAT, 3); // v0=position
    AttrInfo_AddLoader(attrInfo, 1, GPU_FLOAT, 2); // v1=texcoord

    Mtx_OrthoTilt(&topProjection, 0, ctr_gfx.isWide ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP, 0, GSP_SCREEN_WIDTH, 0.1f, 1.f, true);
}

void ctr_gfx_init()
{
    if(gspHasGpuRight())
        gfxExit();

    u8 is2DS;
    cfguInit();
    CFGU_GetModelNintendo2DS(&is2DS);

    gfxInitDefault();

    // This is 1 on every console except the old 2DS, which has neither wide
    // mode nor 3D.
    canBeWide = is2DS == 1;
    if (canBeWide) {
        gfxSetWide(true);
        ctr_gfx.isWide = gfxIsWide();
    } else
        ctr_gfx.isWide = false;

    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);

    topRenderTarget = C3D_RenderTargetCreate(
            GSP_SCREEN_WIDTH, ctr_gfx.isWide ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP, GPU_RB_RGB8, GPU_RB_DEPTH16);
    C3D_RenderTargetSetOutput(topRenderTarget, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);

    bottomRenderTarget = C3D_RenderTargetCreate(GSP_SCREEN_WIDTH, GSP_SCREEN_HEIGHT_BOTTOM, GPU_RB_RGB8, GPU_RB_DEPTH16);
    C3D_RenderTargetSetOutput(bottomRenderTarget, GFX_BOTTOM, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);

    vshader_dvlb = DVLB_ParseFile((uint32_t *)vshader_shbin, vshader_shbin_size);
    shaderProgramInit(&program);
    shaderProgramSetVsh(&program, &vshader_dvlb->DVLE[0]);
    C3D_BindProgram(&program);

    uLoc_projection = shaderInstanceGetUniformLocation(program.vertexShader, "projection");

    C3D_AttrInfo *attrInfo = C3D_GetAttrInfo();
    AttrInfo_Init(attrInfo);
    AttrInfo_AddLoader(attrInfo, 0, GPU_FLOAT, 3); // v0=position
    AttrInfo_AddLoader(attrInfo, 1, GPU_FLOAT, 2); // v1=texcoord

    Mtx_OrthoTilt(&topProjection, 0, ctr_gfx.isWide ? GSP_SCREEN_HEIGHT_TOP_2X : GSP_SCREEN_HEIGHT_TOP, 0, GSP_SCREEN_WIDTH, 0.1f, 1.f, true);
    Mtx_OrthoTilt(&bottomProjection, 0, GSP_SCREEN_HEIGHT_BOTTOM, 0, GSP_SCREEN_WIDTH, 0.1f, 1.f, true);

    initTransferTexture();
    romfsInit();

	if (!loadTextureFromFile(&static_tex, NULL, "romfs:/gfx/frame_tex.t3x")) {
		GNWSystemError("loadTextureFromFile failed\n");
		exit(EXIT_FAILURE);
	}
	C3D_TexSetFilter(&static_tex, GPU_NEAREST, GPU_NEAREST);

    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    overlayTextBuf = C2D_TextBufNew(4096);
}

void ctr_gfx_exit()
{
    shaderProgramFree(&program);
    DVLB_Free(vshader_dvlb);

    linearFree(renderTextureData);
    linearFree(eyeTextureData);
    C3D_TexDelete(&eye_tex);
    C3D_TexDelete(&render_tex);
    C3D_TexDelete(&static_tex);

    C2D_TextBufDelete(overlayTextBuf);
    C2D_Fini();

    C3D_Fini();
    romfsExit();
    cfguExit();
}

} // namespace fallout

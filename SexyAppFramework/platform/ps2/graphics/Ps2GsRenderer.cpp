#ifdef PS2_PLATFORM

#include "Ps2GsRenderer.h"

#include <gsKit.h>
#include <gsCore.h>
#include <gsInline.h>

#include "Ps2GsCommandBuffer.h"
#include "Ps2GsTexture.h"
#include "Ps2RenderStats.h"
#include "Common.h"
#include "graphics/TriVertex.h"
#include "misc/LoadingLabel.h"

extern GSGLOBAL* gsGlobal;

static int sLogicalWidth = 800;
static int sLogicalHeight = 600;
static int sBlendMode = 0;

static inline float Ps2GsX(float x)
{
	if (!gsGlobal || sLogicalWidth <= 1)
		return x;
	return x * (float)gsGlobal->Width / (float)(sLogicalWidth - 1);
}

static inline float Ps2GsY(float y)
{
	if (!gsGlobal || sLogicalHeight <= 1)
		return y;
	return y * (float)gsGlobal->Height / (float)(sLogicalHeight - 1);
}

static inline uint64_t Ps2GsColor(uint32_t color)
{
	const uint8_t red = (uint8_t)((color >> 0) & 0xFF);
	const uint8_t green = (uint8_t)((color >> 8) & 0xFF);
	const uint8_t blue = (uint8_t)((color >> 16) & 0xFF);
	const uint8_t alpha = (uint8_t)((color >> 24) & 0xFF);
	return GS_SETREG_RGBAQ(red, green, blue, (uint8_t)(alpha >> 1), 0);
}

static inline uint8_t Ps2GsTextureModulateChannel(uint8_t channel)
{
	// GS MODULATE uses 0x80, not 0xFF, as the neutral vertex-color value.
	return (uint8_t)(((unsigned int)channel * 128u + 127u) / 255u);
}

static inline uint64_t Ps2GsTextureColor(uint32_t color)
{
	// Neighbouring vertices nearly always share their color.
	static uint32_t sLastColor = 0;
	static uint64_t sLastValue = 0;
	if (color == sLastColor)
		return sLastValue;

	const uint8_t red = Ps2GsTextureModulateChannel((uint8_t)((color >> 0) & 0xFF));
	const uint8_t green = Ps2GsTextureModulateChannel((uint8_t)((color >> 8) & 0xFF));
	const uint8_t blue = Ps2GsTextureModulateChannel((uint8_t)((color >> 16) & 0xFF));
	const uint8_t alpha = (uint8_t)((color >> 24) & 0xFF);
	sLastColor = color;
	sLastValue = GS_SETREG_RGBAQ(red, green, blue, (uint8_t)(alpha >> 1), 0);
	return sLastValue;
}

static inline uint64_t Ps2GsPackedXyz(float x, float y)
{
	return GS_SETREG_XYZ2(
		gsKit_float_to_int_x(gsGlobal, Ps2GsX(x)),
		gsKit_float_to_int_y(gsGlobal, Ps2GsY(y)), 0xFFFF);
}

static inline uint64_t Ps2GsPackedUv(const Ps2GsTexture* texture, float u, float v)
{
	return GS_SETREG_UV(
		gsKit_float_to_int_u(&texture->mGs, u * texture->mGs.Width),
		gsKit_float_to_int_v(&texture->mGs, v * texture->mGs.Height));
}

void Ps2GsRendererFlushBatch()
{
	Ps2GsCommandBufferSealRun();
}

void Ps2GsQueueGuardBytes(unsigned int payloadBytes)
{
	Ps2GsCommandBufferGuardQueueBytes(payloadBytes);
}

void Ps2GsRendererInvalidateTextureState(Ps2GsTexture* texture)
{
	Ps2GsCommandBufferInvalidateTextureState(texture);
}

void Ps2GsRendererSetLogicalSize(int logicalWidth, int logicalHeight)
{
	if ((logicalWidth > 0 && logicalWidth != sLogicalWidth) ||
		(logicalHeight > 0 && logicalHeight != sLogicalHeight))
		Ps2GsCommandBufferSealRun();

	if (logicalWidth > 0)
		sLogicalWidth = logicalWidth;
	if (logicalHeight > 0)
		sLogicalHeight = logicalHeight;
}

void Ps2GsRendererSetBlendAdditive(bool additive)
{
	const int mode = additive ? 1 : 0;
	if (!gsGlobal || sBlendMode == mode)
		return;

	Ps2GsCommandBufferSealRun();
	sBlendMode = mode;
	gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
	gsGlobal->PrimAlpha = additive
		? GS_SETREG_ALPHA(0, 2, 0, 1, 0)
		: GS_SETREG_ALPHA(0, 1, 0, 1, 0);
}

void Ps2GsRendererInit(int logicalWidth, int logicalHeight)
{
	Ps2GsCommandBufferInit();
	Ps2GsRendererSetLogicalSize(logicalWidth, logicalHeight);
	if (!gsGlobal)
		return;

	Ps2GsCommandBufferGuardQueueBytes(128);
	gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
	gsKit_set_primalpha(gsGlobal, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
	gsKit_set_test(gsGlobal, GS_ZTEST_OFF);
	gsKit_set_test(gsGlobal, GS_ATEST_OFF);
	gsKit_set_clamp(gsGlobal, GS_CMODE_CLAMP);
	sBlendMode = 0;
}

void Ps2GsRendererClear(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha)
{
	if (!gsGlobal)
		return;
	Ps2GsCommandBufferGuardQueueBytes(128);
	gsKit_clear(gsGlobal, GS_SETREG_RGBAQ(red, green, blue, (uint8_t)(alpha >> 1), 0));
}

void Ps2GsRendererDrawLine(float x1, float y1, float x2, float y2, uint32_t color)
{
	uint64_t* registers = Ps2GsCommandBufferReserve(PS2_GS_COMMAND_SOLID_LINE,
		NULL, GS_FILTER_NEAREST, sBlendMode);
	if (!registers)
		return;

	registers[0] = Ps2GsColor(color);
	registers[1] = Ps2GsPackedXyz(x1, y1);
	registers[2] = Ps2GsPackedXyz(x2, y2);
}

void Ps2GsRendererDrawSolidSprite(float x1, float y1, float x2, float y2, uint32_t color)
{
	uint64_t* registers = Ps2GsCommandBufferReserve(PS2_GS_COMMAND_SOLID_SPRITE,
		NULL, GS_FILTER_NEAREST, sBlendMode);
	if (!registers)
		return;

	registers[0] = Ps2GsColor(color);
	registers[1] = Ps2GsPackedXyz(x1, y1);
	registers[2] = Ps2GsPackedXyz(x2, y2);
}

void Ps2GsRendererDrawTriangle(float x1, float y1, uint32_t color1,
	float x2, float y2, uint32_t color2,
	float x3, float y3, uint32_t color3)
{
	uint64_t* registers = Ps2GsCommandBufferReserve(PS2_GS_COMMAND_SOLID_TRIANGLE,
		NULL, GS_FILTER_NEAREST, sBlendMode);
	if (!registers)
		return;

	registers[0] = Ps2GsColor(color1);
	registers[1] = Ps2GsPackedXyz(x1, y1);
	registers[2] = Ps2GsColor(color2);
	registers[3] = Ps2GsPackedXyz(x2, y2);
	registers[4] = Ps2GsColor(color3);
	registers[5] = Ps2GsPackedXyz(x3, y3);
}

void Ps2GsRendererDrawTexturedSprite(Ps2GsTexture* texture,
	float x1, float y1, float u1, float v1,
	float x2, float y2, float u2, float v2,
	uint32_t color)
{
	if (!texture)
		return;

	// A normal SexyAppFramework Blt used to reach the PS2 wrapper as a
	// triangle strip, i.e. two textured triangles. Do not replace that with a
	// single GS SPRITE here: large textured sprites need special horizontal
	// striping on the GS and otherwise can collapse to nearly uniform samples.
	// Keep the known-correct triangle semantics while the command buffer still
	// batches the two triangles with neighbouring textured geometry.
	Ps2GsRendererDrawTexturedTriangle(texture,
		x1, y1, u1, v1, color,
		x1, y2, u1, v2, color,
		x2, y1, u2, v1, color);
	Ps2GsRendererDrawTexturedTriangle(texture,
		x2, y1, u2, v1, color,
		x1, y2, u1, v2, color,
		x2, y2, u2, v2, color);
}

void Ps2GsRendererDrawTexturedTriangle(Ps2GsTexture* texture,
	float x1, float y1, float u1, float v1, uint32_t color1,
	float x2, float y2, float u2, float v2, uint32_t color2,
	float x3, float y3, float u3, float v3, uint32_t color3)
{
	if (!texture || !gsGlobal)
		return;

	uint64_t* registers = Ps2GsCommandBufferReserve(PS2_GS_COMMAND_TEXTURED_TRIANGLE,
		texture, texture->mGs.Filter, sBlendMode);
	if (!registers)
		return;

	registers[0] = Ps2GsTextureColor(color1);
	registers[1] = Ps2GsPackedUv(texture, u1, v1);
	registers[2] = Ps2GsPackedXyz(x1, y1);
	registers[3] = Ps2GsTextureColor(color2);
	registers[4] = Ps2GsPackedUv(texture, u2, v2);
	registers[5] = Ps2GsPackedXyz(x2, y2);
	registers[6] = Ps2GsTextureColor(color3);
	registers[7] = Ps2GsPackedUv(texture, u3, v3);
	registers[8] = Ps2GsPackedXyz(x3, y3);
}

void Ps2GsRendererDrawTriVertices(Ps2GsTexture* texture, const Sexy::TriVertex vertices[][3],
	int triangleCount, uint32_t color, float offsetX, float offsetY, float scaleU, float scaleV)
{
	if (!texture || !gsGlobal)
		return;

	// GS coordinates are 12.4 fixed point.
	const float toX = Ps2GsX(1.0f) * 16.0f;
	const float toY = Ps2GsY(1.0f) * 16.0f;
	const int originX = gsGlobal->OffsetX;
	const int originY = gsGlobal->OffsetY;
	const int maxU = texture->mGs.Width * 16;
	const int maxV = texture->mGs.Height * 16;
	const float toU = scaleU * maxU;
	const float toV = scaleV * maxV;
	const int limitU = maxU < 1024 * 16 ? maxU : 1024 * 16 - 1;
	const int limitV = maxV < 1024 * 16 ? maxV : 1024 * 16 - 1;

	while (triangleCount > 0)
	{
		uint64_t* registers = Ps2GsCommandBufferReserve(PS2_GS_COMMAND_TEXTURED_TRIANGLE,
			texture, texture->mGs.Filter, sBlendMode);
		if (!registers)
			return;
		const int batch = 1 + Ps2GsCommandBufferExtend(triangleCount - 1);
		const Sexy::TriVertex* vertex = vertices[0];
		const Sexy::TriVertex* const end = vertex + batch * 3;
		for (int corner = 0; vertex != end; ++vertex, registers += 3, corner = corner == 5 ? 0 : corner + 1)
		{
			// Quads arrive as two triangles, the second starting with two corners of
			// the first: 0 1 2, 2 1 3.
			if (corner == 3 || corner == 4)
			{
				const int back = corner == 3 ? 1 : 3;
				const Sexy::TriVertex& same = vertex[-back];
				if (vertex->x == same.x && vertex->y == same.y && vertex->u == same.u &&
					vertex->v == same.v && vertex->color == same.color)
				{
					registers[0] = registers[-3 * back];
					registers[1] = registers[-3 * back + 1];
					registers[2] = registers[-3 * back + 2];
					continue;
				}
			}
			int x = (int)((vertex->x + offsetX) * toX) + originX;
			int y = (int)((vertex->y + offsetY) * toY) + originY;
			int u = (int)(vertex->u * toU);
			int v = (int)(vertex->v * toV);
			x = x < 0 ? 0 : x > 0xFFFF ? 0xFFFF : x;
			y = y < 0 ? 0 : y > 0xFFFF ? 0xFFFF : y;
			u = u < 0 ? 0 : u > limitU ? limitU : u;
			v = v < 0 ? 0 : v > limitV ? limitV : v;
			registers[0] = Ps2GsTextureColor(vertex->color ? vertex->color : color);
			registers[1] = GS_SETREG_UV(u, v);
			registers[2] = GS_SETREG_XYZ2(x, y, 0xFFFF);
		}
		vertices += batch;
		triangleCount -= batch;
	}
}

void Ps2GsRendererFlushQueue()
{
	if (!gsGlobal || !gsGlobal->Os_Queue)
		return;

	Ps2GsCommandBufferExecuteQueue();
}

void Ps2GsRendererSyncQueue()
{
	if (!gsGlobal || !gsGlobal->Os_Queue)
		return;

	Ps2GsRendererFlushQueue();
	// Bounded: the texture-upload paths that call this are exactly the ones that
	// get busy under load, and a raw gsKit_finish() here is the same unbounded
	// CSR spin that froze the game on hardware.
	Ps2GsCommandSyncFinish();
}

void PlatformDrawLoadingLabel()
{
	// Straight to the GS, as points on the buffer being shown. The frame being built
	// uses the other drawing context, and every flip sets up both again.
	const int context = 1 - (gsGlobal->PrimContext & 1);
	const uint32_t shown = gsGlobal->ScreenBuffer[(gsGlobal->ActiveBuffer ^ 1) & 1];
	const int left = gsGlobal->Width * 19 / 20 - LOADING_LABEL_WIDTH;
	const int top = gsGlobal->Height / 20;

	const int kSetup = 4;		// quadwords: a tag and three registers
	const int kMaxPoints = 256;	// a quadword each, after their own tag
	static u64 packet[(kSetup + 1 + kMaxPoints) * 2] __attribute__((aligned(64)));
	packet[0] = GIF_TAG(3, 1, 0, 0, GSKIT_GIF_FLG_PACKED, 1);
	packet[1] = GIF_AD;
	packet[2] = GS_SETREG_FRAME_1(shown / 8192, gsGlobal->Width / 64, gsGlobal->PSM, 0);
	packet[3] = GS_FRAME_1 + context;
	packet[4] = GS_SETREG_ALPHA(0, 1, 0, 1, 0);
	packet[5] = GS_ALPHA_1 + context;
	packet[6] = GS_SETREG_PRIM(GS_PRIM_PRIM_POINT, 0, 0, 0, 1, 0, 0, context, 0);
	packet[7] = GS_PRIM;

	int points = 0;
	for (int i = 0; i < LOADING_LABEL_WIDTH * LOADING_LABEL_HEIGHT; ++i)
	{
		const int x = i % LOADING_LABEL_WIDTH, y = i / LOADING_LABEL_WIDTH;
		int grey, alpha;
		LoadingLabelPixel(x, y, grey, alpha);
		if (alpha > 1)
		{
			u64* point = packet + (kSetup + 1 + points++) * 2;
			point[0] = GS_SETREG_RGBAQ(grey, grey, grey, alpha >> 1, 0);
			point[1] = GS_SETREG_XYZ2(gsGlobal->OffsetX + ((left + x) << 4),
				gsGlobal->OffsetY + ((top + y) << 4), 0xFFFF);
		}
		if (points == kMaxPoints || (points > 0 && i == LOADING_LABEL_WIDTH * LOADING_LABEL_HEIGHT - 1))
		{
			packet[kSetup * 2] = GIF_TAG(points, 1, 0, 0, GSKIT_GIF_FLG_REGLIST, 2);
			packet[kSetup * 2 + 1] = GS_RGBAQ | (GS_XYZ2 << 4);
			dmaKit_wait_fast();
			SyncDCache(packet, packet + (kSetup + 1 + points) * 2);
			dmaKit_send(DMA_CHANNEL_GIF, packet, kSetup + 1 + points);
			dmaKit_wait_fast();
			points = 0;
		}
	}
}

void Ps2GsRendererPresent()
{
	if (!gsGlobal)
		return;
	Ps2GsRendererFlushQueue();

	// VSINT stays set once a vertical blank has gone by, and is cleared below after
	// each flip. If it is already set this frame is late: show it now instead of
	// idling until the next blank, which turned a 17 ms frame into a 33 ms one.
	static volatile uint64_t* const kGsCsr = (volatile uint64_t*)0x12001000;
	const uint64_t kVsyncInterrupt = 8;
	if (gsGlobal->FirstFrame == GS_SETTING_OFF && (*kGsCsr & kVsyncInterrupt) != 0)
	{
		Ps2GsCommandSyncFinish();
		gsKit_display_buffer(gsGlobal);
		gsKit_switch_context(gsGlobal);
		gsKit_setactive(gsGlobal);
	}
	else
	{
		gsKit_sync_flip(gsGlobal);
	}
	*kGsCsr = kVsyncInterrupt;
	LoadingLabelFrameShown();

	// Latch the residency counters for the frame that just finished.
	ps2_dbg_texture_frame_reset();
	ps2_dbg_queue_frame_reset();
}

#endif

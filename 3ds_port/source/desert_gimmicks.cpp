#include "desert_gimmicks.h"

#include <math.h>

#include "desert_gimmicks_internal.h"
#include "desert_stage.h"
#include "game_state.h"
#include "game_view.h"
#include "props.h"
#include "tex_loader.h"

namespace desert { namespace gimmicks {
namespace {

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(artRects) / sizeof(*artRects)];
SpriteAnim s_blockAnim, s_rackAnims[2];
SpriteAnim s_sandAnims[sizeof(sandSprites) / sizeof(*sandSprites)];
bool s_wasSandCompleted;

SpriteAnim startAnim(int clip, float progress = 0.0f)
{
	return { clip, 0, (int)(progress * steps[clips[clip].start].ticks) };
}

void drawImage(C2D_Image sprite, float left, float top, float ox, float oy,
               Point scale, const C2D_ImageTint* tint)
{
	if (!sprite.subtex)
		return;
	const float x = roundf(left + ox), y = roundf(top + oy);
	if (x < VIEW_RIGHT && x + sprite.subtex->width * scale.x > VIEW_X &&
	    y < VIEW_BOTTOM && y + sprite.subtex->height * scale.y > VIEW_Y)
		C2D_DrawImageAt(sprite, x, y, 0.0f, tint, scale.x, scale.y);
}

void drawCentered(int rect, Point pos, float ox, float oy,
                  Point scale = { 1.0f, 1.0f }, const C2D_ImageTint* tint = nullptr)
{
	const C2D_Image sprite = image(rect);
	if (sprite.subtex)
		drawImage(sprite, pos.x - sprite.subtex->width * scale.x * 0.5f,
		          pos.y - sprite.subtex->height * scale.y * 0.5f, ox, oy, scale, tint);
}

void drawPicture(const Picture& art, Point pos, float dy, float ox, float oy,
                 const C2D_ImageTint* tint = nullptr)
{
	drawCentered(art.rect, { pos.x + art.center.x, pos.y + art.center.y + dy }, ox, oy, { 1, 1 }, tint);
}

void drawAnim(const SpriteAnim& anim, Point pos, float ox, float oy,
              Point scale = { 1.0f, 1.0f }, const C2D_ImageTint* tint = nullptr)
{
	const AnimStep& frame = steps[clips[anim.id].start + anim.frame];
	drawCentered(frame.rect, { pos.x + frame.centerX2 * 0.5f * scale.x,
	                          pos.y + frame.centerY2 * 0.5f * scale.y }, ox, oy, scale, tint);
}

void drawSandStream(const SandGrainEmitter& emitter, const VfxStream& stream, u32 seed,
                    float ox, float oy, u8 brightness)
{
	if (stream.lastEmission < 0.0f || stream.time - stream.lastEmission >= emitter.lifetime)
		return;
	const C2D_Image sprite = image(emitter.rect);
	const float halfWidth = sprite.subtex->width * 0.5f, halfHeight = sprite.subtex->height * 0.5f;
	const float width = emitter.extents.x + halfWidth, height = emitter.extents.y + halfHeight;
	const float fall = 0.5f * emitter.gravity * emitter.lifetime * emitter.lifetime;
	const Point origin = emitter.origin;
	if (origin.x + ox + width <= VIEW_X || origin.x + ox - width >= VIEW_RIGHT ||
	    origin.y + oy + fall + height <= VIEW_Y || origin.y + oy - height >= VIEW_BOTTOM)
		return;
	const float rampSpeed = (emitter.rampCount - 1) / emitter.lifetime;
	for (int i = 0; i < emitter.count; ++i)
	{
		VfxStreamParticle particle;
		if (!vfxSampleStream(stream, emitter.lifetime, emitter.count, i, seed, particle))
			continue;
		const float x = origin.x + particle.offsetX * emitter.extents.x;
		const float y = origin.y + particle.offsetY * emitter.extents.y + 0.5f * emitter.gravity * particle.age * particle.age;
		const u8* rgba = emitter.ramp[(int)(particle.age * rampSpeed + 0.5f)];
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(rgba[0] * brightness / 255, rgba[1] * brightness / 255,
		                                   rgba[2] * brightness / 255, rgba[3]), 1.0f);
		drawImage(sprite, x - halfWidth, y - halfHeight, ox, oy, { 1, 1 }, &tint);
	}
}

void drawSand(bool behindTiles, float ox, float oy, u8 brightness)
{
	for (unsigned i = 0; i < sizeof(sandSprites) / sizeof(*sandSprites); ++i)
	{
		const SandSprite& sprite = sandSprites[i];
		if (sprite.behindTiles != behindTiles)
			continue;
		const u8* rgba = sprite.rgba;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(rgba[0] * brightness / 255, rgba[1] * brightness / 255,
		                                   rgba[2] * brightness / 255, rgba[3]), 1.0f);
		drawAnim(s_sandAnims[i], { sprite.pos.x, sprite.pos.y + sand.offset }, ox, oy, { 1, 1 }, &tint);
	}
}

void drawSandChunk(float ox, float oy, const C2D_ImageTint* tint)
{
	const C2D_Image sprite = image(sandChunk.rect);
	const float left = sandChunk.center.x - sprite.subtex->width * 0.5f;
	const float top = sandChunk.center.y + sand.offset - sandChunkHeight * 0.5f;
	const int period = sprite.subtex->height;
	const int first = (int)fmaxf(0.0f, floorf((VIEW_Y - oy - top) / period));
	for (int y = first * period; y < sandChunkHeight && top + y + oy < VIEW_BOTTOM; y += period)
	{
		Tex3DS_SubTexture part = *sprite.subtex;
		if (y + period > sandChunkHeight)
		{
			part.height = (u16)(sandChunkHeight - y);
			part.bottom = part.top - (part.top - part.bottom) * part.height / period;
		}
		drawImage({ sprite.tex, &part }, left, top + y, ox, oy, { 1, 1 }, tint);
	}
}

} // namespace

bool loaded()
{
	return s_texture.data != nullptr;
}

bool load()
{
	if (!texLoad("romfs:/desert_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(artRects) / sizeof(*artRects); ++i)
	{
		const ArtRect& r = artRects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	return true;
}

void exit()
{
	if (!loaded())
		return;
	worldBindStageSolids(nullptr, 0);
	worldBindStageDecks(nullptr, 0);
	C3D_TexDelete(&s_texture);
	s_texture = {};
}

C2D_Image image(int rect)
{
	if (!loaded() || rect < 0 || (unsigned)rect >= sizeof(artRects) / sizeof(*artRects))
		return {};
	return { &s_texture, &s_subtextures[rect] };
}

void reset(const Player& player, int checkpoint)
{
	resetLogic(player, checkpoint);
	resetArt();
}

void resetArt()
{
	s_blockAnim = startAnim(BLOCK_IDLE);
	s_rackAnims[0] = startAnim(RACK_IDLE, smallRackFrameProgress);
	s_rackAnims[1] = startAnim(RACK2_IDLE, largeRackFrameProgress);
	for (unsigned i = 0; i < sizeof(sandSprites) / sizeof(*sandSprites); ++i)
	{
		const SandSprite& sprite = sandSprites[i];
		s_sandAnims[i] = startAnim(sprite.clip, sand.completed && sprite.stopsWhenCompleted ? 0 : sprite.progress);
	}
	s_wasSandCompleted = sand.completed;
}

void updateArt()
{
	animAdvance(s_blockAnim, clips, steps);
	for (SpriteAnim& anim : s_rackAnims)
		animAdvance(anim, clips, steps);
	for (unsigned i = 0; i < sizeof(sandSprites) / sizeof(*sandSprites); ++i)
	{
		if (!sand.completed || !sandSprites[i].stopsWhenCompleted)
			animAdvance(s_sandAnims[i], clips, steps);
		else if (!s_wasSandCompleted)
			s_sandAnims[i] = startAnim(sandSprites[i].clip);
	}
	s_wasSandCompleted = sand.completed;
}

void drawArenaSand(float ox, float oy, u8 brightness)
{
	if (!loaded())
		return;
	const SandGrainEmitter& emitter = arenaSand[0];
	const float x = emitter.origin.x + ox;
	const float extent = emitter.extents.x + image(emitter.rect).subtex->width * 0.5f;
	if (x + extent <= VIEW_X || x - extent >= VIEW_RIGHT)
		return;
	C2D_Flush();
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_COLOR);
	C2D_SetTintMode(C2D_TintMult);
	drawSandStream(emitter, arenaSandStream, 0xDA5948B1u, ox, oy, brightness);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

void drawBack(float ox, float oy, u8 brightness)
{
	if (!loaded())
		return;
	C2D_SetTintMode(C2D_TintMult);
	for (unsigned i = 0; i < sizeof(shaftSand) / sizeof(*shaftSand); ++i)
		drawSandStream(shaftSand[i], sandStream, (i + 1) * 0xA511E9B3u, ox, oy, brightness);
	drawSand(true, ox, oy, brightness);
	if (brightness == 255)
		C2D_SetTintMode(C2D_TintSolid);
	C2D_ImageTint shade;
	C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	const C2D_ImageTint* tint = brightness == 255 ? nullptr : &shade;
	for (unsigned i = 0; i < sizeof(crushers) / sizeof(*crushers); ++i)
	{
		const Crusher& crusher = crushers[i];
		const bool active = crusher.phase != CrusherPhase::Idle;
		const Picture& art = gameState.lightsEnabled ? (active ? movingWallActiveLitArt : movingWallIdleLitArt)
		                                             : (active ? movingWallActiveArt : movingWallIdleArt);
		drawPicture(art, movingWallSpawns[i], crusher.offset, ox, oy);
	}
	for (unsigned i = 0; i < sizeof(blocks) / sizeof(*blocks); ++i)
	{
		const Falling& block = blocks[i];
		const Point spawn = fallingBlockSpawns[i];
		const SpriteAnim anim = block.phase == FallPhase::Falling || block.phase == FallPhase::Fallen
		                       ? startAnim(BLOCK_FALLING) : s_blockAnim;
		drawAnim(anim, { spawn.x, spawn.y + block.offset }, ox, oy, { 1, 1 }, tint);
	}
	if (brightness != 255)
		C2D_SetTintMode(C2D_TintSolid);
}

void drawCrusherLights(float ox, float oy)
{
	for (unsigned i = 0; i < sizeof(crushers) / sizeof(*crushers); ++i)
	{
		const Point spawn = movingWallSpawns[i];
		const Crusher& crusher = crushers[i];
		desert::drawBackWallGlow(spawn.x + movingWallLightCenter.x + ox,
		                         spawn.y + movingWallLightCenter.y + crusher.offset + oy,
		                         movingWallLightRadius.x, movingWallLightRadius.y,
		                         movingWallLightColors[crusher.phase != CrusherPhase::Idle]);
	}
}

void drawTerrain(float ox, float oy, u8 brightness)
{
	if (!loaded())
		return;
	C2D_ImageTint shade;
	C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	const C2D_ImageTint* tint = brightness == 255 ? nullptr : &shade;
	if (tint)
		C2D_SetTintMode(C2D_TintMult);
	for (unsigned i = 0; i < sizeof(platforms) / sizeof(*platforms); ++i)
		drawPicture(sandPlatformArt, sandPlatformSpawns[i], platforms[i].offset, ox, oy, tint);
	for (unsigned i = 0; i < sizeof(targets) / sizeof(*targets); ++i)
		if (targetSpawns[i].kind == Wall && targets[i].hp > 0)
			drawPicture(breakableWallArt, targetSpawns[i].pos, 0.0f, ox, oy, tint);
	if (tint)
		C2D_SetTintMode(C2D_TintSolid);
}

void drawRacks(float ox, float oy)
{
	if (!loaded())
		return;
	C2D_ImageTint flash;
	C2D_PlainImageTint(&flash, C2D_Color32(110, 155, 255, 255), 0.60f);
	for (unsigned i = 0; i < sizeof(targets) / sizeof(*targets); ++i)
	{
		const TargetSpawn& spawn = targetSpawns[i];
		if (targets[i].hp <= 0 || spawn.kind == Wall)
			continue;
		const bool large = spawn.kind == Rack2;
		const Point center = large ? largeRackCenter : smallRackCenter;
		drawAnim(s_rackAnims[large], { spawn.pos.x + center.x, spawn.pos.y + center.y }, ox, oy,
		         large ? largeRackScale : smallRackScale, targets[i].flash ? &flash : nullptr);
	}
}

void drawFront(float ox, float oy)
{
	if (!loaded())
		return;
	const u8 brightness = 255 - desert::ambientShade();
	C2D_ImageTint shade;
	C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	drawSand(false, ox, oy, brightness);
	drawSandChunk(ox, oy, brightness == 255 ? nullptr : &shade);
	C2D_SetTintMode(C2D_TintSolid);
}

} } // namespace desert::gimmicks

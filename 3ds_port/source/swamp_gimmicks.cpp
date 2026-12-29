#include "swamp_gimmicks.h"

#include <math.h>

#include "audio.h"
#include "box_hit.h"
#include "enemy_system.h"
#include "game_state.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"
#include "swamp_gimmicks_data.h"
#include "swamp_stage.h"
#include "tex_loader.h"
#include "weapons.h"

namespace swamp { namespace gimmicks {
namespace {

constexpr int PUMP_HP = 36, BOX_HP = 4;
constexpr int PUMP_DYING_TICKS = 120, PUMP_EXPLOSION_TICKS = 12;
constexpr int PUMP_FLASH_TICKS = 4;
constexpr float JET_TRAVEL = 90.0f, JET_SPEED = 74.0f;
constexpr float BOX_GRAVITY = 980.0f; // Godot's default 2D gravity.
constexpr int PUMPS = sizeof(pumps) / sizeof(pumps[0]);
constexpr int JETS = sizeof(jets) / sizeof(jets[0]);
constexpr int BOXES = sizeof(boxes) / sizeof(boxes[0]);
constexpr int JET_FIRST = PUMPS;
constexpr int BOX_FIRST = PUMPS + JETS;
static_assert(PUMPS + BOXES <= 8, "Swamp target indices fit in one byte per shot");

struct Destructible { int hp, flash, dying; };
struct Pump { Destructible health; SpriteAnim animation; };
struct Jet { float offset; bool up; SpriteAnim flame, lights; };
struct Box { Destructible health; Point pos; float vy; };

Pump s_pumps[PUMPS];
Jet s_jets[JETS];
Box s_boxes[BOXES];
collision::Rect s_solids[PUMPS + JETS + BOXES];
C3D_Tex s_texture;
bool s_loaded;
Tex3DS_SubTexture s_subtextures[sizeof(spriteRects) / sizeof(spriteRects[0])];
unsigned s_random;

float randomRange(float halfRange)
{
	s_random = s_random * 1664525u + 1013904223u;
	return ((float)(s_random >> 16) / 65535.0f * 2.0f - 1.0f) * halfRange;
}

collision::Rect pixelBody(const collision::Rect& bounds, float x, float y)
{
	const auto box = translated(bounds, x, y);
	return { floorf(box.left), floorf(box.top), floorf(box.right), floorf(box.bottom) };
}

bool blocked(const collision::Rect& rect)
{
	return worldBoxSolid(rect.left, rect.top, rect.right, rect.bottom);
}

void carry(Player& player, const collision::Rect& old, const collision::Rect& now)
{
	const auto body = collision::playerRect(player);
	if (player.hp <= 0 || player.ladder || body.right <= now.left || body.left >= now.right)
		return;

	const bool riding = player.onGround && fabsf(player.y - old.top) < 0.5f;
	const bool risingIntoFeet = old.top >= player.y && now.top < player.y;
	const bool fallingOntoHead = old.bottom <= body.top && now.bottom > body.top;
	if (riding || risingIntoFeet)
	{
		player.y = now.top;
		player.onGround = 1;
		player.vy = 0.0f;
	}
	else if (fallingOntoHead)
	{
		player.y = now.bottom + PLAYER_HITBOX_HEIGHT;
		player.vy = fmaxf(0.0f, player.vy);
	}
	else
		return;

	if (blocked(collision::playerRect(player)))
		playerKill(&player, (now.left + now.right) * 0.5f);
}

/* AnimatableBody2D carries the grounded enemies whose mask has the platform layer (256) and whose
 * feet sit at y (metall.tscn, ground_cannon.tscn). */
void carryEnemies(const collision::Rect& old, const collision::Rect& now)
{
	const float dy = now.top - old.top;
	for (Enemy& e : enemyPool)
	{
		if (!e.active || !e.grounded || e.x <= old.left || e.x >= old.right ||
		    fabsf(e.y - old.top) >= 1.0f)
			continue;
		if (e.type == ENEMY_METALL || e.type == ENEMY_GROUND_CANNON)
			e.y += dy;
	}
}

void stepJet(int i, Player& player, float dt)
{
	Jet& jet = s_jets[i];
	if (jet.up && jet.offset <= -JET_TRAVEL)
	{
		jet.offset = -JET_TRAVEL;
		jet.up = false;
		animPlay(jet.flame, JET_IDLE);
	}
	else if (!jet.up && jet.offset >= JET_TRAVEL)
	{
		jet.offset = JET_TRAVEL;
		jet.up = true;
		animPlay(jet.flame, JET_START);
	}
	jet.offset += (jet.up ? -JET_SPEED : JET_SPEED) * dt;
	animAdvance(jet.lights, clips, steps);
	animAdvance(jet.flame, clips, steps);
	if (jet.flame.id == JET_START && jet.flame.frame == 3)
		animPlay(jet.flame, JET_UP);

	auto& solid = s_solids[JET_FIRST + i];
	const auto previous = solid;
	solid = pixelBody(JET_BODY, jets[i].x, jets[i].y + jet.offset);
	if (solid.top != previous.top)
	{
		carryEnemies(previous, solid);
		carry(player, previous, solid);
	}
}

void stepBox(int i, Player& player, float dt)
{
	Box& box = s_boxes[i];
	if (box.health.hp <= 0)
		return;
	if (box.health.flash)
		--box.health.flash;

	auto& solid = s_solids[BOX_FIRST + i];
	const auto previous = solid;
	solid = {};
	box.vy = fminf(box.vy + BOX_GRAVITY * dt, PLAYER_MAX_FALL_SPEED);
	float nextY = box.pos.y + box.vy * dt;
	int floor = STAGE_NO_ROW;
	for (int x = (int)previous.left; x < previous.right; ++x)
	{
		const int row = worldColumnFloor(x, (int)previous.bottom);
		if (row < floor)
			floor = row;
	}
	if (nextY + BOX_BODY.bottom >= floor)
	{
		nextY = (float)floor - BOX_BODY.bottom;
		box.vy = 0.0f;
	}
	box.pos.y = nextY;
	solid = pixelBody(BOX_BODY, box.pos.x, nextY);
	if (solid.top != previous.top)
		carry(player, previous, solid);
}

void breakPump(Pump& pump, Point pos)
{
	if (pump.health.flash > 0)
		--pump.health.flash;
	animAdvance(pump.animation, clips, steps);
	if (pump.health.dying <= 0)
		return;
	const int remaining = --pump.health.dying;
	if (!remaining)
	{
		const Point offsets[] = { {-5, -30}, {0, -10}, {15, -10}, {-15, 30}, {0, 30}, {0, 0} };
		for (int i = 0; i < 6; ++i)
			vfxSpawnDebris(pumpDebris[i], pos.x + offsets[i].x, pos.y + offsets[i].y,
			               i == 1 || i == 3 || i == 5 ? -1 : 1, DEBRIS_SWAMP_GIMMICKS);
	}
	else if (remaining % PUMP_EXPLOSION_TICKS == 0 && enemyNearView(pos.x, pos.y, 72.0f))
	{
		vfxSpawnExplosion(pos.x + randomRange(15.0f), pos.y + randomRange(40.0f));
		audioPlaySfx(SFX_ENEMY_EXPLOSION);
	}
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/swamp_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	s_loaded = true;
	for (unsigned i = 0; i < sizeof(spriteRects) / sizeof(spriteRects[0]); ++i)
	{
		const auto& r = spriteRects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	return true;
}

void exit()
{
	if (!s_loaded)
		return;
	worldBindStageSolids(nullptr, 0);
	ladderBind(nullptr, 0);
	C3D_TexDelete(&s_texture);
	s_loaded = false;
}

void reset()
{
	s_random = 0xb2a81a7du;
	for (int i = 0; i < PUMPS; ++i)
	{
		s_pumps[i] = { { PUMP_HP, 0, 0 }, { PUMP, 0, 0 } };
		s_solids[i] = pixelBody(PUMP_BODY, pumps[i].x, pumps[i].y);
	}
	for (int i = 0; i < JETS; ++i)
	{
		s_jets[i] = { 0.0f, jets[i].up, { jets[i].up ? JET_UP : JET_IDLE, 0, 0 }, { JET_LIGHTS, 0, 0 } };
		s_solids[JET_FIRST + i] = pixelBody(JET_BODY, jets[i].x, jets[i].y);
	}
	for (int i = 0; i < BOXES; ++i)
	{
		s_boxes[i] = { { BOX_HP, 0, 0 }, boxes[i], 0.0f };
		auto& solid = s_solids[BOX_FIRST + i];
		solid = pixelBody(BOX_BODY, boxes[i].x, boxes[i].y);
		// The authored boxes initially settle a pixel into the stage floor.
		while (stageBoxSolid(solid.left, solid.bottom - 1, solid.right, solid.bottom))
		{
			--s_boxes[i].pos.y;
			solid = pixelBody(BOX_BODY, boxes[i].x, s_boxes[i].pos.y);
		}
	}
	resetEffects();
	ladderBind(ladders, sizeof(ladders) / sizeof(ladders[0]));
	worldBindStageSolids(s_solids, sizeof(s_solids) / sizeof(s_solids[0]));
}

bool active()
{
	return s_loaded;
}

void stepBodies(Player& player, float dt)
{
	for (int i = 0; i < JETS; ++i)
		stepJet(i, player, dt);
	for (int i = 0; i < BOXES; ++i)
		stepBox(i, player, dt);
	for (int i = 0; i < PUMPS; ++i)
		breakPump(s_pumps[i], pumps[i]);
	beginPlayerStep(player);
}

void trace(BusterSweep& sweep)
{
	if (!s_loaded)
		return;
	for (int i = 0; i < PUMPS + BOXES; ++i)
	{
		if (hp(i) <= 0 || (sweep.swampHits & (1u << i)))
			continue;
		const Point pos = i < PUMPS ? pumps[i] : s_boxes[i - PUMPS].pos;
		const auto box = translated(i < PUMPS ? PUMP_HURT : BOX_HURT, pos.x, pos.y);
		sweep.test(box.left, box.top, box.right, box.bottom, BUSTER_SWAMP_GIMMICK, i, false);
	}
}

int hp(int index)
{
	return index < PUMPS ? s_pumps[index].health.hp : s_boxes[index - PUMPS].health.hp;
}

void hit(int index, int damage)
{
	const bool pump = index < PUMPS;
	const int slot = pump ? index : index - PUMPS;
	auto& health = pump ? s_pumps[slot].health : s_boxes[slot].health;
	health.hp -= damage;
	if (health.hp > 0)
	{
		if (!pump)
			startBoxHitFlash(health.flash);
		else if (!health.flash)
			health.flash = PUMP_FLASH_TICKS;
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}

	s_solids[pump ? slot : BOX_FIRST + slot] = {};
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	if (pump)
	{
		const auto pos = pumps[slot];
		health.dying = PUMP_DYING_TICKS;
		vfxSpawnExplosion(pos.x - 5.0f, pos.y - 35.0f, true);
		vfxSpawnExplosion(pos.x + 5.0f, pos.y + 35.0f);
	}
	else
	{
		const auto pos = s_boxes[slot].pos;
		const Point offsets[] = { {-5, 35}, {-10, 20}, {0, 15}, {-5, 30}, {-12, 10}, {-1, 25} };
		vfxSpawnExplosion(pos.x - 15.0f, pos.y + 30.0f, true);
		for (int i = 0; i < 6; ++i)
			vfxSpawnDebris(boxDebris[i], pos.x + offsets[i].x, pos.y + offsets[i].y,
			               i % 2 ? -1 : 1, DEBRIS_SWAMP_GIMMICKS);
		pickupsTryDrop(pos.x, pos.y, true);
	}
}

collision::Rect translated(const collision::Rect& bounds, float x, float y)
{
	return { bounds.left + x, bounds.top + y, bounds.right + x, bounds.bottom + y };
}

C2D_Image image(int rect)
{
	return s_loaded && rect >= 0 ? C2D_Image{ &s_texture, &s_subtextures[rect] } : C2D_Image{};
}

void drawFrame(int rect, float x, float y, float ox, float oy, const C2D_ImageTint* tint)
{
	const C2D_Image sprite = image(rect);
	if (sprite.subtex && enemyNearView(x, y, 64.0f))
		C2D_DrawImageAt(sprite, roundf(x + ox - sprite.subtex->width * 0.5f),
		                roundf(y + oy - sprite.subtex->height * 0.5f), 0.0f, tint);
}

void drawAnim(const SpriteAnim& anim, float x, float y, float ox, float oy, const C2D_ImageTint* tint)
{
	const auto& frame = steps[clips[anim.id].start + anim.frame];
	drawFrame(frame.rect, x + frame.centerX2 * 0.5f, y + frame.centerY2 * 0.5f, ox, oy, tint);
}

void drawBack(float ox, float oy)
{
	C2D_ImageTint flash;
	C2D_PlainImageTint(&flash, C2D_Color32(120, 140, 255, 255), 0.6f);
	const bool lights = gameState.lightsEnabled;
	const u8 brightness = ambientBrightness();
	C2D_ImageTint ambient;
	C2D_PlainImageTint(&ambient, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	for (int i = 0; i < JETS; ++i)
	{
		const auto& jet = s_jets[i];
		const float y = jets[i].y + jet.offset;
		if (lights)
			C2D_SetTintMode(C2D_TintMult);
		drawFrame(PLATFORM_RECT, jets[i].x, y, ox, oy, lights ? &ambient : nullptr);
		if (lights)
			C2D_SetTintMode(C2D_TintSolid);
		drawAnim(jet.lights, jets[i].x + JET_LIGHT_SPRITE.x, y + JET_LIGHT_SPRITE.y, ox, oy);
		drawAnim(jet.flame, jets[i].x + JET_SPRITE.x, y + JET_SPRITE.y, ox, oy);
	}
	for (int i = 0; i < PUMPS; ++i)
	{
		const auto& pump = s_pumps[i];
		if (pump.health.hp <= 0 && (!pump.health.dying || (pump.health.dying / PUMP_FLASH_TICKS) % 2))
			continue;
		auto animation = pump.animation;
		const C2D_ImageTint* tint = pump.health.flash && !pump.health.dying ? &flash : nullptr;
		if (lights && !pump.health.dying)
			animation.id = PUMP_LIT;
		if (lights && pump.health.dying)
		{
			C2D_SetTintMode(C2D_TintMult);
			tint = &ambient;
		}
		drawAnim(animation, pumps[i].x + PUMP_SPRITE.x, pumps[i].y + PUMP_SPRITE.y, ox, oy, tint);
		if (tint == &ambient)
			C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawBoxes(float ox, float oy)
{
	for (const Box& box : s_boxes)
		if (box.health.hp > 0)
			drawFrame(box.health.flash ? BOX_HIT_RECT : BOX_RECT, box.pos.x, box.pos.y, ox, oy, nullptr);
}

} } // namespace swamp::gimmicks

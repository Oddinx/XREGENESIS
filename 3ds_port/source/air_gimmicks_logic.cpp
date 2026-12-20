#include "air_gimmicks.h"

#include <algorithm>
#include <cmath>

#include "air_gimmicks_internal.h"
#include "air_progression.h"
#include "audio.h"
#include "box_hit.h"
#include "camera.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"

namespace air { namespace gimmicks {

FallPlatform falls[FALL_COUNT];
JetPlatform jets[JET_COUNT];
Box boxes[BOX_COUNT];
Visuals visuals;

namespace {

using collision::Rect;

constexpr float STEP = 1.0f / 60.0f;
constexpr float COLLISION_MARGIN = 64.0f;
// air_level_platform.gd and jet_platform_{up,down}.gd.
constexpr float FALL_ACCEL = 50.0f, FAN_BRAKE = 0.004f;
constexpr float FALL_HIDE_DISTANCE = 700.0f, FALL_RESET_DISTANCE = 450.0f;
constexpr float JET_TRAVEL = 90.0f, JET_SPEED = 74.0f;
constexpr float CONVEYOR_SPEED = 183.0f * 0.5f; // player.gd _pushForce().
constexpr float BOX_GRAVITY = 980.0f, BOX_MAX_FALL = 600.0f;
constexpr int LARGE_BOX_FUSE = 12; // ExplosionTimer1, 0.2 s.
constexpr int FAN_DAMAGE = 3; // damage.gd clamps enemy contact damage to at least 3.
constexpr float STATIC_DAMAGE_SOURCE_X = 99999.0f; // damage.gd _get_damage_pos().

static_assert(BOX_COUNT <= 32 * DESERT_SHOT_HIT_WORDS, "Air boxes fit in the shot hit words");

Rect s_solids[BOX_COUNT + FALL_COUNT + JET_COUNT];
StageDeck s_decks[FALL_COUNT + JET_COUNT];
int s_boxOrder[BOX_COUNT];
int s_platformCount;
int s_deckCount;
bool s_dropPending;

Rect translated(const Rect& rect, Point pos)
{
	return { rect.left + pos.x, rect.top + pos.y, rect.right + pos.x, rect.bottom + pos.y };
}

Rect pixelRect(const Rect& rect, Point pos)
{
	const Rect world = translated(rect, pos);
	// Sample the authored shape at each pixel's center.
	return { ceilf(world.left - 0.5f), ceilf(world.top - 0.5f),
	         ceilf(world.right - 0.5f), ceilf(world.bottom - 0.5f) };
}

Rect physicsVicinity(const Rect& body)
{
	return { body.left - COLLISION_MARGIN, body.top - COLLISION_MARGIN,
	         body.right + COLLISION_MARGIN, body.bottom + COLLISION_MARGIN };
}

bool largeBox(int i)
{
	return i >= SMALL_BOX_COUNT;
}

const Rect& bodyOf(int i)
{
	return largeBox(i) ? LARGE_BOX_BODY : BOX_BODY;
}

void registerPlatform(const Rect& bounds, Point pos, float oldY, const Rect& vicinity)
{
	const Rect now = pixelRect(bounds, pos);
	if (!collision::overlap(now, vicinity))
		return;
	s_solids[BOX_COUNT + s_platformCount++] = now;
	const float oldTop = ceilf(oldY + bounds.top - 0.5f);
	if (now.top != oldTop)
		s_decks[s_deckCount++] = { now.left, now.right, oldTop, now.top };
}

void stepFall(int i, const Rect& playerBody, Point playerOrigin, const Rect& view, const Rect& vicinity, bool alive)
{
	FallPlatform& platform = falls[i];
	const Point spawn = fallSpawns[i];
	if (platform.mode == FallMode::Fallen)
	{
		const float dx = spawn.x - playerOrigin.x, dy = spawn.y - playerOrigin.y;
		if (dx * dx + dy * dy <= FALL_RESET_DISTANCE * FALL_RESET_DISTANCE)
			return;
		platform.y = spawn.y;
		platform.speed = 0.0f;
		platform.mode = FallMode::Ready;
	}

	const Point pos = { spawn.x, platform.y };
	if (platform.mode == FallMode::Ready &&
	    (s_dropPending || (alive && collision::overlap(view, translated(FALL_NOTIFIER, pos)) &&
	                      collision::overlap(playerBody, translated(FALL_DETECTOR, pos)))))
		platform.mode = FallMode::Falling;

	if (platform.mode == FallMode::Falling)
	{
		if (fabsf(platform.y - playerOrigin.y) >= FALL_HIDE_DISTANCE)
		{
			platform.mode = FallMode::Fallen;
			platform.fanSpeed = 1.0f;
			return;
		}
		platform.y += platform.speed * STEP;
		platform.speed += FALL_ACCEL * STEP;
		platform.fanSpeed = fmaxf(0.0f, platform.fanSpeed - FAN_BRAKE);
	}
	platform.fanTicks += platform.fanSpeed;
	const int ticks = (int)platform.fanTicks;
	platform.fanTicks -= ticks;
	if (ticks)
		animAdvance(platform.fan, anims, animSteps, ticks);
	registerPlatform(FALL_BODY, { spawn.x, platform.y }, pos.y, vicinity);
}

void stepJet(int i, const Rect& vicinity)
{
	JetPlatform& platform = jets[i];
	const Point spawn = jetSpawns[i].pos;
	const float oldY = platform.y;
	const float limit = spawn.y + platform.direction * JET_TRAVEL;
	if ((platform.y - limit) * platform.direction >= 0.0f)
	{
		platform.y = limit;
		platform.direction = -platform.direction;
		animPlay(platform.jet, platform.direction < 0 ? JET_START_ANIM : JET_IDLE_ANIM);
	}
	platform.y += platform.direction * JET_SPEED * STEP;
	if (platform.jet.id == JET_START_ANIM && platform.jet.frame == 3)
		animPlay(platform.jet, JET_RISE_ANIM);
	animAdvance(platform.jet, anims, animSteps);
	animAdvance(platform.lamp, anims, animSteps);
	registerPlatform(JET_BODY, { spawn.x, platform.y }, oldY, vicinity);
}

void pushOnConveyor(Player& player, const Rect& body)
{
	if (!player.onGround || player.hp <= 0 || player.ladder || player.hurtTimer)
		return;
	for (const Conveyor& belt : conveyors)
	{
		// The trigger band is just above the floor and overlaps X's legs.
		if (!collision::overlap(body, belt.area))
			continue;
		// Sweep the leading side so the belt stops X at walls and intact crates.
		const int dir = belt.direction;
		const float edge = dir > 0 ? body.right : body.left;
		const float target = edge + dir * CONVEYOR_SPEED * STEP;
		const int start = dir > 0 ? (int)ceilf(edge) : (int)floorf(edge) - 1;
		const int end = dir > 0 ? (int)ceilf(target) : (int)floorf(target) - 1;
		float stop = target;
		for (int column = start; column != end; column += dir)
			if (worldColumnSolid(column, (int)floorf(body.top), (int)ceilf(body.bottom)))
			{
				stop = (float)(dir > 0 ? column : column + 1);
				break;
			}
		player.x += stop - edge;
		return;
	}
}

void scatterBox(int i, float dx, float dy)
{
	const Point pos = boxes[i].pos;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(pos.x + dx, pos.y + dy - 30.0f, true); // EnemyExplosion shifts up 30 px.
	if (largeBox(i))
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, largeBoxParts, DEBRIS_AIR_GIMMICKS);
	else
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, boxParts, DEBRIS_AIR_GIMMICKS);
}

void finishBox(int i)
{
	scatterBox(i, -15.0f, 30.0f);
	pickupsTryDrop(boxes[i].pos.x, boxes[i].pos.y, true);
	boxes[i].gone = true;
	s_solids[i] = {};
	// box.gd and large_box.gd wake stacked boxes on box_broke.
	for (Box& box : boxes)
		box.settled = false;
}

int boxFloor(const Rect& prev, int solved)
{
	int floor = STAGE_NO_ROW;
	for (int i = 0; i < solved; ++i)
	{
		const Rect& support = s_solids[s_boxOrder[i]];
		if (support.top < support.bottom && support.top > prev.top && support.bottom > prev.bottom &&
		    support.left < prev.right && support.right > prev.left)
			floor = std::min(floor, (int)support.top);
	}
	for (int x = (int)prev.left; x < (int)prev.right; ++x)
		floor = std::min(floor, worldColumnFloor(x, (int)prev.bottom));
	return floor;
}

void stepBoxes()
{
	// Query the stage and nearby platforms while solving the boxes bottom to top.
	worldBindStageSolids(s_solids + BOX_COUNT, s_platformCount);
	for (int order = 0; order < BOX_COUNT; ++order)
	{
		const int i = s_boxOrder[order];
		Box& box = boxes[i];
		if (box.gone)
			continue;
		if (box.flash > 0)
			--box.flash;
		if (box.fuse > 0 && --box.fuse == 0)
		{
			finishBox(i);
			continue;
		}
		if (box.settled)
			continue;

		const Rect& body = bodyOf(i);
		const int floor = boxFloor(pixelRect(body, box.pos), order);
		box.speed = fminf(box.speed + BOX_GRAVITY * STEP, BOX_MAX_FALL);
		box.pos.y += box.speed * STEP;
		if (floor != STAGE_NO_ROW && box.pos.y + body.bottom >= floor)
		{
			box.pos.y = floor - body.bottom;
			box.speed = 0.0f;
			box.settled = true;
		}
		s_solids[i] = pixelRect(body, box.pos);
	}
	worldBindStageSolids(s_solids, BOX_COUNT + s_platformCount);
}

} // namespace

void unbindCollision()
{
	worldBindStageDecks(nullptr, 0);
	worldBindStageSolids(nullptr, 0);
}

void reset(const Player& player)
{
	s_platformCount = s_deckCount = 0;
	s_dropPending = false;
	worldBindStageDecks(nullptr, 0);
	const Rect vicinity = physicsVicinity(collision::playerRect(player));
	const float fallFanTicks = FALL_FAN_PROGRESS * animSteps[anims[FAN_ANIM].start].ticks;
	const int fallFanTicksWhole = (int)fallFanTicks;
	const int largeTicks = (int)(LARGE_BOX_PROGRESS * animSteps[anims[LARGE_BOX_ANIM].start].ticks);
	visuals = { { FAN_ANIM, 0, 0 }, { LARGE_BOX_ANIM, 0, largeTicks }, { WARNING_ANIM, 0, 0 }, 0.0f, 0.0f };
	for (int i = 0; i < FALL_COUNT; ++i)
	{
		const Point pos = fallSpawns[i];
		falls[i] = { pos.y, 0.0f, 1.0f, fallFanTicks - fallFanTicksWhole,
		             { FAN_ANIM, 0, fallFanTicksWhole }, FallMode::Ready };
		registerPlatform(FALL_BODY, pos, pos.y, vicinity);
	}
	for (int i = 0; i < JET_COUNT; ++i)
	{
		const JetSpawn& spawn = jetSpawns[i];
		jets[i] = { spawn.pos.y, spawn.direction, { JET_RISE_ANIM, 0, 0 }, { JET_LAMP_ANIM, 0, 0 } };
		registerPlatform(JET_BODY, spawn.pos, spawn.pos.y, vicinity);
	}
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const bool large = largeBox(i);
		const Point spawn = large ? largeBoxSpawns[i - SMALL_BOX_COUNT] : boxSpawns[i];
		boxes[i] = { spawn, 0.0f, large ? 8 : 4, 0, 0, false, false };
		s_solids[i] = pixelRect(bodyOf(i), spawn);
		s_boxOrder[i] = i;
	}
	std::sort(s_boxOrder, s_boxOrder + BOX_COUNT, [](int a, int b) {
		return boxes[a].pos.y + bodyOf(a).bottom > boxes[b].pos.y + bodyOf(b).bottom;
	});
	// As in Train, settle the authored stacks before the first gameplay frame.
	for (int i = 0; i < 90; ++i)
		stepBoxes();
}

void dropPlatforms()
{
	s_dropPending = true;
}

void update(Player& player, bool worldFrozen, bool controlsLocked)
{
	if (worldFrozen)
	{
		// A frame that locks the world must not replay last frame's lift delta.
		worldBindStageDecks(nullptr, 0);
		return;
	}
	const Rect body = collision::playerRect(player);
	const Rect vicinity = physicsVicinity(body);
	const Rect view = { (float)cameraLeft(), (float)cameraTop(), (float)cameraRight(), (float)cameraBottom() };
	const Point origin = { player.x - AIR_PLAYER_ORIGIN_X, player.y };
	s_platformCount = s_deckCount = 0;
	for (int i = 0; i < FALL_COUNT; ++i)
		stepFall(i, body, origin, view, vicinity, player.hp > 0);
	for (int i = 0; i < JET_COUNT; ++i)
		stepJet(i, vicinity);
	s_dropPending = false;
	stepBoxes();
	worldBindStageDecks(s_decks, s_deckCount);
	if (!controlsLocked)
		pushOnConveyor(player, body);

	visuals.seconds += STEP;
	animAdvance(visuals.fan, anims, animSteps);
	animAdvance(visuals.largeBox, anims, animSteps);
	animAdvance(visuals.warning, anims, animSteps);
}

void damagePlayer(Player* player)
{
	const Rect body = collision::playerRect(*player);
	constexpr float radius = FAN_DAMAGE_RADIUS;
	for (const Point& fan : spinningFans)
	{
		const Point center = { fan.x + FAN_DAMAGE_OFFSET.x, fan.y + FAN_DAMAGE_OFFSET.y };
		if (!collision::playerBodyOverlaps(*player, { center.x - radius, center.y - radius,
		                                            center.x + radius, center.y + radius }))
			continue;
		const float dx = fmaxf(0.0f, fmaxf(body.left - center.x, center.x - body.right));
		const float dy = fmaxf(0.0f, fmaxf(body.top - center.y, center.y - body.bottom));
		if (dx * dx + dy * dy < radius * radius && playerDamage(player, FAN_DAMAGE, STATIC_DAMAGE_SOURCE_X))
			return;
	}
}

void trace(BusterSweep& sweep)
{
	if (!loaded())
		return;
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		if (boxes[i].hp <= 0 || (sweep.desertHits && (sweep.desertHits[i / 32] & (1u << (i % 32)))))
			continue;
		const Rect hurt = translated(largeBox(i) ? LARGE_BOX_HURT : BOX_HURT, boxes[i].pos);
		sweep.test(hurt.left, hurt.top, hurt.right, hurt.bottom, BUSTER_AIR_GIMMICK, i, false);
	}
}

int hp(int index)
{
	return boxes[index].hp;
}

bool hit(int index, int damage, WeaponId)
{
	Box& box = boxes[index];
	if (box.hp <= 0 || damage <= 0)
		return false;
	box.hp -= damage;
	startBoxHitFlash(box.flash);
	if (box.hp > 0)
		audioPlaySfx(SFX_ENEMY_HIT);
	else if (largeBox(index))
	{
		scatterBox(index, -5.0f, 5.0f);
		box.fuse = LARGE_BOX_FUSE;
	}
	else
		finishBox(index);
	return false;
}

} } // namespace air::gimmicks

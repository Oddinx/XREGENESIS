#include <math.h>

#include "desert_enemy_internal.h"
#include "game_state.h"
#include "pickups.h"
#include "weapons.h"

namespace desert { namespace enemies {
namespace {

constexpr int ASPIS_HP = 28;
constexpr u8 SEGMENT_HP = 16;
constexpr int ASPIS_DAMAGE = 6;
constexpr int ASPIS_SPIKE_DAMAGE = 8;
constexpr float DETECT_RANGE = 200.0f;
// PlayerDetect in aspis.tscn, mirrored with the body when it turns.
constexpr float TURN_AREA_X = 163.25f, TURN_AREA_Y = -63.0f;
constexpr float TURN_AREA_HALF_W = 136.75f, TURN_AREA_HALF_H = 79.0f;
constexpr int IDLE_ATTACK_FRAME = 24, ATTACK_FIRE_FRAME = 2, ATTACK_END_FRAME = 7;
constexpr int TURN_FLIP_FRAME = 3, TURN_ATTACK_FRAME = 6;
constexpr float MUZZLE_OFFSET_X = -9.0f, MUZZLE_OFFSET_Y = 18.0f;
constexpr float SEGMENT_DROP = 28.0f;
constexpr float DEBRIS_BODY_SPACING = 25.0f;
constexpr float PART_RADIUS = 12.1655245f; // CircleShape2D_6mkw8 in aspis.tscn
constexpr float SEGMENT_Y[ASPIS_SEGMENT_COUNT] = { -16.0f, -41.0f, -66.0f, -91.0f };

enum AspisPart { HEAD_PART = 1, FIRST_SEGMENT_PART };

struct HeadOffset { s8 x, y; };

// aspis.gd _align_collision. Turn and attack frame 6 keep the last position.
constexpr HeadOffset IDLE_HEAD[] = {
	{ -14, -112 }, { -21, -109 }, { -26, -103 }, { -21, -109 }, { -14, -112 },
	{ -18, -108 }, { -21, -103 }, { -18, -108 }, { -14, -112 }, { -21, -109 },
	{ -26, -103 }, { -21, -109 }, { -14, -112 }, { -18, -108 }, { -21, -103 },
	{ -18, -108 }, { -14, -112 }, { -21, -109 }, { -26, -103 }, { -21, -109 },
	{ -14, -112 }, { -18, -108 }, { -21, -103 }, { -18, -108 }, { -21, -109 },
};
constexpr HeadOffset ATTACK_HEAD[] = {
	{ -28, -102 }, { -35, -95 }, { -36, -93 }, { -35, -95 },
	{ -36, -93 }, { -35, -95 }, { -35, -95 }, { -28, -102 },
};
static_assert(clips[ASPIS_IDLE].count == sizeof(IDLE_HEAD) / sizeof(*IDLE_HEAD), "Aspis idle hitboxes");
static_assert(clips[ASPIS_ATTACK].count == sizeof(ATTACK_HEAD) / sizeof(*ATTACK_HEAD), "Aspis attack hitboxes");

void alignHead(Enemy& e)
{
	const HeadOffset* offsets = e.anim.id == ASPIS_IDLE ? IDLE_HEAD
	                           : e.anim.id == ASPIS_ATTACK ? ATTACK_HEAD : nullptr;
	if (offsets)
	{
		e.scratch.aspis.headX = offsets[e.anim.frame].x;
		e.scratch.aspis.headY = offsets[e.anim.frame].y;
	}
}

void init(Enemy& e, const Player&)
{
	e.dir = -1;
	e.state = 0; // segments destroyed (0..3)
	e.scratch.aspis = {{ SEGMENT_HP, SEGMENT_HP, SEGMENT_HP, SEGMENT_HP }, 0, 0, false, false, false};
	animPlay(e.anim, ASPIS_IDLE);
	alignHead(e);
}

void updateAttack(Enemy& e, float bodyY)
{
	AspisState& aspis = e.scratch.aspis;
	switch (e.anim.id)
	{
	case ASPIS_IDLE:
		if (e.anim.frame == IDLE_ATTACK_FRAME && aspis.segmentHp[ASPIS_SEGMENT_COUNT - 1] > 0)
			animPlay(e.anim, ASPIS_ATTACK);
		break;
	case ASPIS_TURN:
		if (e.anim.frame == TURN_FLIP_FRAME && !aspis.actionTriggered)
		{
			aspis.actionTriggered = true;
			e.dir = -e.dir;
		}
		else if (e.anim.frame == TURN_ATTACK_FRAME)
		{
			aspis.actionTriggered = false;
			animPlay(e.anim, ASPIS_ATTACK);
		}
		break;
	case ASPIS_ATTACK:
		if (e.anim.frame == ATTACK_FIRE_FRAME && !aspis.actionTriggered)
		{
			aspis.actionTriggered = true;
			// Godot fires from the head's last aligned position before updating it for this frame.
			spawnAspisShot(e.x - e.dir * aspis.headX + MUZZLE_OFFSET_X,
			               bodyY + aspis.headY + MUZZLE_OFFSET_Y, e.dir);
		}
		else if (e.anim.frame == ATTACK_END_FRAME)
		{
			animPlay(e.anim, aspis.turnQueued ? ASPIS_TURN : ASPIS_IDLE);
			aspis.turnQueued = aspis.actionTriggered = false;
		}
		break;
	}
}

void update(Enemy& e, const Player& player, float)
{
	AspisState& aspis = e.scratch.aspis;
	const float bodyY = e.y + e.state * SEGMENT_DROP;
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x;
	const float dy = player.y - bodyY;
	const bool inTurnArea = enemyOverlapsPlayer({ e.x - e.dir * TURN_AREA_X, bodyY + TURN_AREA_Y,
	                                             TURN_AREA_HALF_W, TURN_AREA_HALF_H }, player);
	if (inTurnArea && !aspis.playerInTurnArea)
	{
		if (e.anim.id == ASPIS_ATTACK)
			aspis.turnQueued = true;
		else
			animPlay(e.anim, ASPIS_TURN);
	}
	aspis.playerInTurnArea = inTurnArea;

	if (dx * dx + dy * dy < DETECT_RANGE * DETECT_RANGE)
		updateAttack(e, bodyY);
	alignHead(e);
	advance(e.anim); // AnimatedSprite2D continues to play outside the attack range.
}

void spawnFragments(float x, float y, int dir, int largeRect, int largeDir, int smallCount)
{
	vfxSpawnDebris(largeRect, x, y, largeDir, DEBRIS_DESERT_ENEMIES);
	for (int i = 0; i < smallCount; ++i)
		vfxSpawnDebris(ASPIS_SMALL_DEBRIS_RECT, x, y, i % 2 == 0 ? -dir : dir, DEBRIS_DESERT_ENEMIES);
}

void explodePart(float x, float y, int dir)
{
	spawnFragments(x, y, dir, ASPIS_BODY_DEBRIS_RECT, -dir, 4);
	enemySpawnSceneExplosion(x, y);
}

DefeatResult onDefeat(Enemy& e)
{
	const auto& aspis = e.scratch.aspis;
	const float x = e.x - e.dir * aspis.headX;
	const float y = e.y + e.state * SEGMENT_DROP + aspis.headY;
	explodePart(x, y, e.dir);
	spawnFragments(x, y, e.dir, ASPIS_HEAD_DEBRIS_RECT, -e.dir, 4);
	for (int i = e.state; i < ASPIS_SEGMENT_COUNT; ++i)
	{
		if (aspis.segmentHp[i] > 0)
			spawnFragments(x, y + (i + 1) * DEBRIS_BODY_SPACING, e.dir,
			               ASPIS_BODY_DEBRIS_RECT, i % 2 == 0 ? -e.dir : e.dir, 2);
	}
	pickupsTryDrop(x, y);
	gameStateRecordEnemyKill();
	enemyRetire(e);
	return DEFEAT_DEFERRED;
}

void damageShotPart(Enemy& e, int part, int damage)
{
	if (part == HEAD_PART)
	{
		e.hp -= damage;
		return;
	}

	const int segment = part - FIRST_SEGMENT_PART;
	u8* hp = e.scratch.aspis.segmentHp;
	if (damage < hp[segment])
	{
		hp[segment] = (u8)(hp[segment] - damage);
		return;
	}

	explodePart(e.x, e.y + e.state * SEGMENT_DROP + SEGMENT_Y[segment], e.dir);
	// When a segment breaks, the parts below it slide up in the hitbox order
	// as the whole enemy sinks. Keep the HP of all surviving segments.
	for (int i = segment; i > e.state; --i)
		hp[i] = hp[i - 1];
	hp[e.state] = 0;
	// Godot explodes the head before applying the final 28 px sink.
	if (e.state == ASPIS_SEGMENT_COUNT - 1)
		e.hp = 0;
	else
		++e.state;
}

void tracePart(BusterSweep& sweep, int index, int part, float x, float y)
{
	const float dy = fmaxf(0.0f, fabsf(sweep.y - y) - sweep.halfH);
	if (dy >= PART_RADIUS)
		return;
	// Sweep a rectangular shot against the circle at its nearest vertical edge.
	const float halfW = sqrtf(PART_RADIUS * PART_RADIUS - dy * dy);
	sweep.test(x - halfW, y - PART_RADIUS, x + halfW, y + PART_RADIUS,
	           BUSTER_ENEMY, index, false, part);
}

void traceShotParts(const Enemy& e, BusterSweep& sweep, int index)
{
	const float originY = e.y + e.state * SEGMENT_DROP;
	const float headX = e.x - e.dir * e.scratch.aspis.headX;
	tracePart(sweep, index, HEAD_PART, headX, originY + e.scratch.aspis.headY);

	int closestSegment = e.state;
	for (int segment = e.state + 1; segment < ASPIS_SEGMENT_COUNT; ++segment)
	{
		if (fabsf(sweep.y - originY - SEGMENT_Y[segment]) <
		    fabsf(sweep.y - originY - SEGMENT_Y[closestSegment]))
			closestSegment = segment;
	}
	tracePart(sweep, index, FIRST_SEGMENT_PART + closestSegment, e.x, originY + SEGMENT_Y[closestSegment]);
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	const float sink = e.state * SEGMENT_DROP;
	const float top = e.y + sink - 115.0f;
	const float bottom = e.y - 12.0f;
	const float halfH = fmaxf(12.0f, (bottom - top) * 0.5f);
	return { e.x - 10.0f * e.dir, (top + bottom) * 0.5f, 22.0f, halfH };
}

int extraContact(const Enemy& e, const Player& player, int damage)
{
	const float sink = e.state * SEGMENT_DROP;
	if (enemyOverlapsPlayer({ e.x - 28.0f, e.y + sink - 4.5f, 10.5f, 9.0f }, player) ||
	    enemyOverlapsPlayer({ e.x + 28.0f, e.y + sink - 4.0f, 10.5f, 9.0f }, player))
		return ASPIS_SPIKE_DAMAGE;
	return damage;
}

void draw(const Enemy& e, const EnemyDrawCtx& c)
{
	const float sink = e.state * SEGMENT_DROP;
	const u8 backShade = (u8)((terrainBrightness() * 145) / 255);
	C2D_ImageTint backTint;
	C2D_PlainImageTint(&backTint, C2D_Color32(backShade, backShade, backShade, 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	drawRect(ASPIS_SAND_BACK_RECT, c.x, c.y - 3.0f, false, &backTint);
	C2D_SetTintMode(C2D_TintSolid);
	DesertEnemyStep step = steps[clips[e.anim.id].start + e.anim.frame];
	// SelfLight moves and flips with Aspis, so the same lit frame works at every depth.
	if (gameState.lightsEnabled && step.rect >= 0)
		step.rect = aspisLitRects[step.rect - ASPIS_FIRST_BODY_RECT];
	drawClipClipped(step, c.x - 2.0f * e.dir, c.y + sink - 62.0f, e.dir > 0, c.y - 1.0f, c.tint);
	drawRect(ASPIS_SAND_FRONT_RECT, c.x, c.y);
}

} // namespace

const EnemyDef ASPIS_DEF = {
	.hp = ASPIS_HP, .contactDamage = ASPIS_DAMAGE,
	.init = init, .update = update, .hurtBox = hurtBox,
	.extraContact = extraContact,
	.onDefeat = onDefeat,
	.draw = draw, .drawMargin = 64.0f,
	.ignoresDashShotBonus = true, .traceShotParts = traceShotParts, .damageShotPart = damageShotPart,
};

} }

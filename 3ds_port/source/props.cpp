/* Prop system core: texture, streaming, the broad-phase buckets, per-frame update and
 * the public lifecycle API. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_beeblader_data.h"
#include "camera.h"
#include "fire_entities.h"
#include "intro_props.h"
#include "pickups.h"
#include "props.h"
#include "props_internal.h"
#include "stage.h"
#include "tex_loader.h"
#include "vfx.h"
#include "weapons.h"

namespace propsys {

struct PropSpec
{
	Bounds solid;
	int hp;
};

// Local collision shapes from the prop scenes, with size and scale applied.
constexpr PropSpec SPECS[] = {
	{ { -21.5f, -25.0f, 11.5f, 27.0f }, 0 },  // Left bridge
	{ { -25.0f, -25.0f,  8.0f, 26.0f }, 0 },  // Right bridge
	{ { -13.0f, -21.0f, 13.0f, 29.0f }, 0 },  // Center bridge
	{ { -173.0f, -21.0f, 180.0f, -1.0f }, 0 }, // Long bridge
	{ { -32.0f, -8.0f, 32.0f, 10.0f }, 0 },   // Elevator
	{ { -35.0f, -11.0f, 35.0f, 16.0f }, 6 },  // Car polygon envelope
	{ { -15.875f, -16.0f, 15.875f, 16.0f }, 4 },
	{ { -24.0f, -24.0f, 24.0f, 22.0f }, 8 },
	{ { -12.25f, -9.875f, 10.0f, 14.0f }, 6 },
	{ { -24.0f, -24.0f, 24.0f, 24.0f }, 0 },
	{ { -7.75f, -24.0f, 7.75f, 24.0f }, 0 },
	{ { -7.75f, -32.0f, 7.75f, 32.0f }, 0 },
};

static_assert(MAX_PROPS == 32, "Prop bucket masks use 32 bits");
static_assert(sizeof(SPECS) / sizeof(SPECS[0]) == PROP_TALL_DOOR + 1,
              "Every prop kind needs a collision specification");

bool s_tallClosed, s_tallShown, s_tallSolid;
PropAnimId s_tallAnim;
int s_tallFrame, s_tallTicks;

Prop s_props[MAX_PROPS];
PlacementState s_state[PROP_PLACEMENT_COUNT];
uint32_t s_buckets[BUCKET_COUNT];
int s_introBreakTicks;
bool s_beeBridgeFalling;
uint32_t s_bridgeRandom;

namespace {

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[PROP_TEXTURE_COUNT];
int s_smokeAnim;

} // namespace

Bounds propBounds(const Prop& prop)
{
	Bounds box = SPECS[kind(prop)].solid;
	box.left += prop.placement->x;
	box.right += prop.placement->x;
	box.top += prop.y;
	box.bottom += prop.y;
	return box;
}

bool solid(const Prop& prop)
{
	if (!prop.placement || prop.saved->removed)
		return false;
	if (kind(prop) == PROP_TALL_DOOR)
		return s_tallSolid;
	// The shutter blocks X until it has risen far enough to pass under.
	return kind(prop) != PROP_DOOR || bossDoorSolid(prop.doorOpen, prop.frame);
}

int bucketAt(int x)
{
	int bucket = x >= 0 ? x / BUCKET_WIDTH : (x + 1) / BUCKET_WIDTH - 1;
	return bucket - MIN_BUCKET;
}

uint32_t slotsAt(int x)
{
	int bucket = bucketAt(x);
	return bucket >= 0 && bucket < BUCKET_COUNT ? s_buckets[bucket] : 0;
}

uint32_t slotsAcross(float left, float right)
{
	int first = bucketAt((int)floorf(left));
	int last = bucketAt((int)ceilf(right) - 1);
	if (first < 0)
		first = 0;
	if (last >= BUCKET_COUNT)
		last = BUCKET_COUNT - 1;
	uint32_t mask = 0;
	for (int bucket = first; bucket <= last; ++bucket)
		mask |= s_buckets[bucket];
	return mask;
}

void rebuildBuckets()
{
	memset(s_buckets, 0, sizeof(s_buckets));
	for (int i = 0; i < MAX_PROPS; ++i)
	{
		const Prop& prop = s_props[i];
		if (!prop.placement || !solid(prop))
			continue;
		Bounds box = propBounds(prop);
		int first = bucketAt((int)floorf(box.left));
		int last = bucketAt((int)ceilf(box.right) - 1);
		for (int bucket = first; bucket <= last; ++bucket)
			s_buckets[bucket] |= 1u << i;
	}
}

bool columnSpan(const Prop& prop, int x, int& top, int& end)
{
	Bounds box = propBounds(prop);
	float center = x + 0.5f;
	if (center < box.left || center >= box.right)
		return false;
	if (kind(prop) == PROP_CAR)
	{
		// The hood slopes up to the cab. The underside slopes one pixel.
		float localX = center - prop.placement->x;
		if (localX < -33.0f)
			box.top = prop.y + 2.0f - (localX + 35.0f) * 0.5f;
		else if (localX < -4.0f)
			box.top = prop.y + 1.0f - (localX + 33.0f) * 12.0f / 29.0f;
		box.bottom = prop.y + 15.0f + (localX + 35.0f) / 70.0f;
	}
	top = (int)ceilf(box.top);
	end = (int)ceilf(box.bottom);
	return true;
}

void play(Prop& prop, PropAnimId id)
{
	prop.anim = id;
	prop.frame = prop.frameTicks = 0;
}

void advanceAnimation(PropAnimId id, int& frame, int& frameTicks)
{
	const PropAnim& clip = propAnims[id];
	if (++frameTicks < propFrames[clip.start + frame].ticks)
		return;
	frameTicks = 0;
	if (frame + 1 < clip.count)
		++frame;
	else if (clip.loop)
		frame = 0;
}

void advance(Prop& prop)
{
	advanceAnimation(prop.anim, prop.frame, prop.frameTicks);
}

bool streamRange(const PropPlacement& placement)
{
	const Bounds& box = SPECS[placement.kind].solid;
	return placement.x + box.right >= cameraLeft() - PROP_STREAM_MARGIN &&
	       placement.x + box.left <= cameraRight() + PROP_STREAM_MARGIN;
}

void syncProps()
{
	for (Prop& prop : s_props)
	{
		if (prop.placement && !streamRange(*prop.placement) &&
		    !(kind(prop) == PROP_ELEVATOR && prop.moving) &&
		    !(kind(prop) == PROP_BRIDGE_LONG && prop.fallingTicks))
			prop.placement = nullptr;
	}
	for (int i = 0; i < PROP_PLACEMENT_COUNT; ++i)
	{
		const PropPlacement& placement = propPlacements[i];
		PlacementState& saved = s_state[i];
		if (saved.removed || !streamRange(placement))
			continue;

		Prop* slot = nullptr;
		for (Prop& prop : s_props)
		{
			if (prop.placement == &placement)
			{
				slot = nullptr;
				break;
			}
			if (!prop.placement && !slot)
				slot = &prop;
		}
		if (!slot)
			continue;
		*slot = {};
		slot->placement = &placement;
		slot->saved = &saved;
		slot->y = (float)(placement.y - (saved.upper ? placement.travel : 0));
		switch (placement.kind)
		{
			case PROP_ELEVATOR: play(*slot, PROP_LIFT_IDLE); break;
			case PROP_LARGE_BOX: play(*slot, PROP_LARGE_BOX_IDLE); break;
			case PROP_SERVER_RACK: play(*slot, PROP_RACK_IDLE); break;
			case PROP_DOOR: play(*slot, PROP_DOOR_IDLE); break;
			default: break;
		}
	}
}

void smoke(float x, float y, int flip)
{
	vfxSpawn(s_smokeAnim, x, y, 0.0f, -22.0f, flip, 0.5f);
}

void explosion(float x, float y)
{
	vfxSpawnExplosion(x, y);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
}

bool overlapsPlayer(const Player& player, const Bounds& box)
{
	return collision::overlap(collision::playerRect(player), box);
}

bool playerOnDeck(const Player& player, const Bounds& box, float tolerance)
{
	return player.hp > 0 && player.x + PLAYER_HITBOX_WIDTH * 0.5f > box.left &&
	       player.x - PLAYER_HITBOX_WIDTH * 0.5f < box.right &&
	       fabsf(player.y - ceilf(box.top)) <= tolerance;
}

} // namespace propsys

using namespace propsys;

bool propsLoad()
{
	if (!texLoad("romfs:/stage_props.t3x", s_texture, TextureMemory::Vram))
		return false;

	for (int i = 0; i < PROP_TEXTURE_COUNT; ++i)
	{
		const PropRect& rect = propRects[i];
		s_subtextures[i] = {
			(u16)rect.w, (u16)rect.h,
			rect.x / (float)PROP_ATLAS_WIDTH, 1.0f - rect.y / (float)PROP_ATLAS_HEIGHT,
			(rect.x + rect.w) / (float)PROP_ATLAS_WIDTH,
			1.0f - (rect.y + rect.h) / (float)PROP_ATLAS_HEIGHT
		};
	}
	s_smokeAnim = vfxFindAnim("dashSmoke");
	return true;
}

void propsExit()
{
	memset(s_props, 0, sizeof(s_props));
	memset(s_buckets, 0, sizeof(s_buckets));
	for (int i = 0; i < 16; ++i)
		propsSetExtraSolid(i, false, 0.0f, 0.0f, 0.0f, 0.0f);
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

C2D_Image propsImage(int index)
{
	return { &s_texture, &s_subtextures[index] };
}

void propsReset(bool startInIntroRoom, bool pastBeeBlader)
{
	memset(s_props, 0, sizeof(s_props));
	memset(s_state, 0, sizeof(s_state));
	memset(s_buckets, 0, sizeof(s_buckets));
	s_doorCrossing = {};
	s_motorLooping = false;
	s_tallClosed = s_tallShown = s_tallSolid = true;
	s_tallAnim = PROP_TALL_DOOR_CLOSE;
	s_tallFrame = propAnims[PROP_TALL_DOOR_CLOSE].count - 1;
	s_tallTicks = 0;
	s_introBreakTicks = startInIntroRoom ? INTRO_BREAK_TICKS : 0;
	s_beeBridgeFalling = false;
	s_bridgeRandom = 0x821AA365u;
	resetAmbient();
	for (int i = 0; i < PROP_PLACEMENT_COUNT; ++i)
	{
		const PropPlacement& prop = propPlacements[i];
		s_state[i].hp = SPECS[prop.kind].hp;
		s_state[i].upper = prop.upper;
		s_state[i].removed = pastBeeBlader && prop.kind == PROP_BRIDGE_LONG;
	}
}

void propsBreakBeeBridge()
{
	for (Prop& prop : s_props)
	{
		if (!prop.placement || kind(prop) != PROP_BRIDGE_LONG || prop.fallingTicks)
			continue;
		prop.fallingTicks = 1;
		s_beeBridgeFalling = true;
		prop.prevTopY = prop.currTopY = propBounds(prop).top;
		const float x = prop.placement->x;
		constexpr float heights[] = { 0.0f, 20.0f, -20.0f };
		for (int i = 0; i < 3; ++i)
		{
			const int direction = i == 1 ? 1 : -1;
			vfxSpawnDebris(BRIDGE_DEBRIS[i], x + 135.0f, prop.y + heights[i], direction, DEBRIS_PROPS);
			vfxSpawnDebris(BRIDGE_DEBRIS[i], x - 135.0f, prop.y + heights[i], -direction, DEBRIS_PROPS);
		}
		return;
	}
}

bool propsBeeBridgeFalling()
{
	return s_beeBridgeFalling;
}

static void updateTallDoor()
{
	if (!s_tallShown)
		return;
	advanceAnimation(s_tallAnim, s_tallFrame, s_tallTicks);
	if (s_tallClosed && s_tallFrame >= 4)
		s_tallSolid = true;
	else if (!s_tallClosed && s_tallFrame >= 21)
		s_tallSolid = false;
}

void propsUpdate(Player* player, bool upPressed, bool downPressed, float dt)
{
	syncProps();
	updateTallDoor();
	rebuildBuckets();
	for (int i = 0; i < MAX_PROPS; ++i)
	{
		Prop& prop = s_props[i];
		if (!prop.placement)
			continue;
		prop.age++;
		if (prop.flash > 0)
			--prop.flash;
		PropKind type = kind(prop);
		if (shortBridge(type))
			updateBridge(prop, *player, dt);
		else if (type == PROP_BRIDGE_LONG)
			updateLongBridge(prop, dt);
		else if (type == PROP_ELEVATOR)
			updateLift(prop, *player, upPressed, downPressed, dt);
		else if (type == PROP_DOOR)
			updateDoor(prop, *player);
		else if (type == PROP_INTRO_WALL)
			updateLeftIntroWall(prop, *player);
		else if (SPECS[type].hp)
			updateDestructible(prop, dt);
	}
	if (s_introBreakTicks > 0 && --s_introBreakTicks == 0)
		breakStartingProps();
	rebuildBuckets();
}

void propsSetTallDoor(bool closed)
{
	if (s_tallClosed == closed)
		return;
	s_tallClosed = closed;
	s_tallShown = true;
	s_tallAnim = closed ? PROP_TALL_DOOR_CLOSE : PROP_TALL_DOOR_OPEN;
	s_tallFrame = s_tallTicks = 0;
}

void propsCheckIntroGate(const Player& player)
{
	if (player.hp <= 0 || !overlapsPlayer(player, INTRO_GATE_APPROACH))
		return;

	bool brokeGate = false;
	uint32_t mask = slotsAt(INTRO_GATE_X);
	while (mask)
	{
		Prop& prop = s_props[popSlot(mask)];
		if (kind(prop) == PROP_INTRO_WALL && prop.placement->x == INTRO_GATE_X)
		{
			breakIntroWall(prop);
			brokeGate = true;
		}
	}
	if (brokeGate)
		rebuildBuckets();
}


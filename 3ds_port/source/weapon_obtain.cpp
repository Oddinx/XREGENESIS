/* Fire and Swamp weapon obtain scenes, sharing the bridge and reward flow. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <math.h>
#include <stdio.h>

#include "audio.h"
#include "collision_rect.h"
#include "enemy_common.h"
#include "game_view.h"
#include "tex_loader.h"
#include "weapon_obtain.h"
#include "weapon_obtain_data.h"
#include "weapon_obtain_air_data.h"
#include "weapon_obtain_water_data.h"
#include "weapon_obtain_desert_data.h"
#include "weapon_obtain_snow_data.h"
#include "weapon_obtain_swamp_data.h"
#include "weapon_obtain_train_data.h"
#include "weapon_obtain_space_data.h"
#include "weapons.h"

using namespace gameview;

namespace weaponobtain {

namespace {

/* The timeline of the "default" animation of the scene, in ticks of a sixtieth of a second. */
constexpr int BLACK_HOLD_TICK = 104;        /* 1.7333 s: the black cover starts to lift */
constexpr int BLACK_GONE_TICK = 148;        /* 2.4667 s */
constexpr int OBTAINED_IN_START = 360;      /* 6.0 s */
constexpr int OBTAINED_IN_END = 494;        /* 8.2333 s */
constexpr int WEAPON_IN_START = 502;        /* 8.3667 s */
constexpr int WEAPON_IN_END = 612;          /* 10.2 s */
constexpr int STOP_RUNNING_TICK = 600;      /* 10.0 s: _stop_running */
constexpr int SHOT_TICKS[3] = { 666, 689, 725 };  /* 11.1, 11.4872 and 12.0768 s */
constexpr int OBTAINED_OUT_START = 730;     /* 12.1667 s */
constexpr int OBTAINED_OUT_END = 770;       /* 12.8333 s */
constexpr int WEAPON_OUT_START = 752;       /* 12.5272 s */
constexpr int WEAPON_OUT_END = 794;         /* 13.2333 s */
constexpr int END_TICK = 1020;              /* 17.0 s: _transition_to_level */
constexpr int SWAMP_STOP_RUNNING_TICK = 598;
constexpr int SWAMP_SHOT_TICKS[] = { 664, 688, 723 };
constexpr int SWAMP_SPAWN_TICK = 632;
constexpr int SWAMP_END_TICK = 1022;
constexpr int TRAIN_STOP_RUNNING_TICK = 602;
constexpr int TRAIN_SPAWN_TICK = 662;
constexpr int TRAIN_SHOT_TICKS[] = { 668, 692, 727 };
constexpr int AIR_STOP_RUNNING_TICK = 606;
constexpr int AIR_SPAWN_TICK = 646;
constexpr int AIR_SHOT_TICKS[] = { 672, 695, 731 };
constexpr int WATER_STOP_RUNNING_TICK = 596;
constexpr int WATER_SHOT_TICKS[] = { 662, 685, 721 };
constexpr int WATER_END_TICK = 1022;
constexpr int WATER_TITLE_OUT_END = 790;
constexpr int SPACE_SPAWN_TICK = 630;
constexpr int SPACE_END_TICK = 1018;

/* The three volleys of the demonstration tilt straight, down and up (fire_shot_count). */
constexpr int SHOT_TYPES[3] = { 0, 1, -1 };

/* Where the scene puts X and where its demonstration shots leave. */
constexpr float X_CENTER_X = 192.0f;
constexpr float X_FEET_Y = 141.0f;          /* the row of the ground shadow of the scene */
constexpr float SHOT_X = X_CENTER_X + 13.0f;
constexpr float SHOT_Y = 115.0f + 8.0f;
constexpr float BARREL_X = X_CENTER_X + 14.0f;
constexpr float BARREL_Y = 115.0f + 7.0f;

/* weapon_obtain_base.gd: the bridge scrolls at 110 px/s until _stop_running. */
constexpr float STRIP_SPEED = WO_STRIP_SPEED / 60.0f;

/* What X does at a given tick; a frame of -1 lets the animation run on its own timing. */
struct Pose
{
	int tick;
	int anim;
	int frame;
};

const Pose POSES[] = {
	{ 0, WO_ANIM_RUN, -1 },
	{ 600, WO_ANIM_IDLE, -1 },
	{ 662, WO_ANIM_SHOOTING, 0 }, { 666, WO_ANIM_SHOOTING, 1 }, { 670, WO_ANIM_SHOOTING, 2 },
	{ 672, WO_ANIM_IDLE, -1 },
	{ 685, WO_ANIM_SHOOTING, 0 }, { 689, WO_ANIM_SHOOTING, 1 }, { 693, WO_ANIM_SHOOTING, 2 },
	{ 695, WO_ANIM_IDLE, -1 },
	{ 720, WO_ANIM_SHOOTING, 0 }, { 725, WO_ANIM_SHOOTING, 1 }, { 729, WO_ANIM_SHOOTING, 2 },
	{ 731, WO_ANIM_IDLE, -1 },
};
// AnimationPlayer animation/frame tracks in weapon_obtain_swamp.tscn.
const Pose SWAMP_POSES[] = {
	{ 0, WO_ANIM_RUN, -1 }, { SWAMP_STOP_RUNNING_TICK, WO_ANIM_IDLE, -1 },
	{ 660, WO_ANIM_SHOOTING, 0 }, { 664, WO_ANIM_SHOOTING, 1 }, { 668, WO_ANIM_SHOOTING, 2 },
	{ 670, WO_ANIM_IDLE, -1 },
	{ 683, WO_ANIM_SHOOTING, 0 }, { 687, WO_ANIM_SHOOTING, 1 }, { 691, WO_ANIM_SHOOTING, 2 },
	{ 693, WO_ANIM_IDLE, -1 },
	{ 718, WO_ANIM_SHOOTING, 0 }, { 723, WO_ANIM_SHOOTING, 1 }, { 727, WO_ANIM_SHOOTING, 2 },
	{ 729, WO_ANIM_IDLE, -1 },
};
const Pose TRAIN_POSES[] = {
	{ 0, WO_ANIM_RUN, -1 }, { TRAIN_STOP_RUNNING_TICK, WO_ANIM_IDLE, -1 },
	{ 664, WO_ANIM_SHOOTING, 0 }, { 668, WO_ANIM_SHOOTING, 1 }, { 672, WO_ANIM_SHOOTING, 2 },
	{ 674, WO_ANIM_IDLE, -1 },
	{ 688, WO_ANIM_SHOOTING, 0 }, { 692, WO_ANIM_SHOOTING, 1 }, { 696, WO_ANIM_SHOOTING, 2 },
	{ 698, WO_ANIM_IDLE, -1 },
	{ 723, WO_ANIM_SHOOTING, 0 }, { 727, WO_ANIM_SHOOTING, 1 }, { 731, WO_ANIM_SHOOTING, 2 },
	{ 733, WO_ANIM_IDLE, -1 },
};

const Pose AIR_POSES[] = {
	{ 0, WO_ANIM_RUN, -1 }, { AIR_STOP_RUNNING_TICK, WO_ANIM_IDLE, -1 },
	{ 668, WO_ANIM_SHOOTING, 0 }, { 672, WO_ANIM_SHOOTING, 1 }, { 676, WO_ANIM_SHOOTING, 2 },
	{ 678, WO_ANIM_IDLE, -1 },
	{ 691, WO_ANIM_SHOOTING, 0 }, { 695, WO_ANIM_SHOOTING, 1 }, { 699, WO_ANIM_SHOOTING, 2 },
	{ 701, WO_ANIM_IDLE, -1 },
	{ 727, WO_ANIM_SHOOTING, 0 }, { 731, WO_ANIM_SHOOTING, 1 }, { 735, WO_ANIM_SHOOTING, 2 },
	{ 737, WO_ANIM_IDLE, -1 },
};

const Pose WATER_POSES[] = {
	{ 0, WO_ANIM_RUN, -1 }, { WATER_STOP_RUNNING_TICK, WO_ANIM_IDLE, -1 },
	{ 658, WO_ANIM_SHOOTING, 0 }, { 662, WO_ANIM_SHOOTING, 1 }, { 666, WO_ANIM_SHOOTING, 2 },
	{ 668, WO_ANIM_IDLE, -1 },
	{ 681, WO_ANIM_SHOOTING, 0 }, { 685, WO_ANIM_SHOOTING, 1 }, { 689, WO_ANIM_SHOOTING, 2 },
	{ 691, WO_ANIM_IDLE, -1 },
	{ 717, WO_ANIM_SHOOTING, 0 }, { 721, WO_ANIM_SHOOTING, 1 }, { 725, WO_ANIM_SHOOTING, 2 },
	{ 727, WO_ANIM_IDLE, -1 },
};

constexpr int X_FRAME_COUNT = (int)(sizeof(woXFrames) / sizeof(woXFrames[0]));
static_assert(X_FRAME_COUNT == sizeof(swampobtain::woXFrames) / sizeof(swampobtain::woXFrames[0]));
constexpr int BAT_FRAME_COUNT = sizeof(swampobtain::woBatRects) / sizeof(swampobtain::woBatRects[0]);
constexpr struct { int start, count; bool loop; } BAT_ANIM[] = { { 0, BAT_FRAME_COUNT, true } };
constexpr collision::Rect SWAMP_PLATFORM = { 185.0f, 49.0f, 440.0f, 61.0f };
constexpr collision::Rect SWAMP_FLOOR = { 200.0f, 140.5f, 371.0f, 149.0f };
constexpr float PLATFORM_X = 311.0f, PLATFORM_Y = 54.0f;
constexpr int BAT_SPAWN_REST = 90;
constexpr float BAT_SPEED = 80.0f;
constexpr float BAT_RADIUS = 10.0f;

struct DemoBat
{
	float x, y, vx, vy;
	bool alive;
	SpriteAnim anim;
};
constexpr DemoBat BAT_SPAWNS[] = {
	{ 250.0f, 72.0f, 0, 0, true, {} },
	{ 315.0f, 117.0f, 0, 0, true, {} },
	{ 370.0f, 69.0f, 0, 0, true, {} },
};
constexpr DemoBat SNOW_BAT_SPAWNS[] = {
	{ 292.0f, 65.0f, 0, 0, true, {} },
	{ 372.0f, 115.0f, 0, 0, true, {} },
	{ 232.0f, 125.0f, 0, 0, true, {} },
};
constexpr DemoBat DESERT_BAT_SPAWNS[] = {
	{ 235.0f, 112.0f, 0, 0, true, {} },
	{ 0.0f, 0.0f, 0, 0, false, {} },
	{ 0.0f, 0.0f, 0, 0, false, {} },
};
constexpr DemoBat TRAIN_BAT_SPAWNS[] = {
	{ X_CENTER_X + 170.0f, 115.0f - 80.0f, 0, 0, true, {} },
	{ X_CENTER_X + 110.0f, 115.0f - 20.0f, 0, 0, true, {} },
	{},
};
constexpr DemoBat AIR_BAT_SPAWNS[] = {
	{ X_CENTER_X + 100.0f, 115.0f - 10.0f, 0, 0, true, {} },
	{ X_CENTER_X - 120.0f, 115.0f - 20.0f, 0, 0, true, {} },
	{},
};
constexpr DemoBat SPACE_BAT_SPAWNS[] = {
	{ X_CENTER_X + 110.0f, 115.0f, 0, 0, true, {} },
	{ X_CENTER_X + 160.0f, 115.0f + 4.0f, 0, 0, true, {} },
	{},
};
DemoBat s_bats[3];

struct RewardAtlas
{
	const char* path;
	TextureMemory memory;
	int width, height;
	const WeaponObtainXFrame* frames;
	const WeaponObtainXAnim* anims;
	WeaponObtainRect star, strip, shadow;
	const WeaponObtainRect* bats;
	const WeaponObtainRect* platform;
	const WeaponObtainRect* obtained;
	const WeaponObtainRect* title;
	int obtainedX, obtainedY, titleX, titleY;
};

const RewardAtlas FIRE_ATLAS = {
	"romfs:/weapon_obtain.t3x", TextureMemory::Vram, WO_ATLAS_WIDTH, WO_ATLAS_HEIGHT, woXFrames, woXAnims,
	woStarRect, woStripRect, woShadowRect,
};

const RewardAtlas SWAMP_ATLAS = {
	"romfs:/weapon_obtain_swamp.t3x", TextureMemory::Vram, swampobtain::WO_ATLAS_WIDTH, swampobtain::WO_ATLAS_HEIGHT,
	swampobtain::woXFrames, swampobtain::woXAnims, swampobtain::woStarRect, swampobtain::woStripRect,
	swampobtain::woShadowRect, swampobtain::woBatRects, &swampobtain::woPlatformRect,
};

const RewardAtlas SNOW_ATLAS = {
	"romfs:/weapon_obtain_snow.t3x", TextureMemory::Vram, snowobtain::WO_ATLAS_WIDTH, snowobtain::WO_ATLAS_HEIGHT,
	snowobtain::woXFrames, snowobtain::woXAnims, snowobtain::woStarRect, snowobtain::woStripRect,
	snowobtain::woShadowRect, snowobtain::woBatRects, nullptr, &snowobtain::woObtainedRect, &snowobtain::woTitleRect,
	192 - snowobtain::woObtainedRect.w / 2, 32 - snowobtain::woObtainedRect.h / 2,
	192 - snowobtain::woTitleRect.w / 2, 58 - snowobtain::woTitleRect.h / 2,
};

const RewardAtlas DESERT_ATLAS = {
	"romfs:/weapon_obtain_desert.t3x", TextureMemory::Ram, desertobtain::WO_ATLAS_WIDTH, desertobtain::WO_ATLAS_HEIGHT,
	desertobtain::woXFrames, desertobtain::woXAnims, desertobtain::woStarRect, desertobtain::woStripRect,
	desertobtain::woShadowRect, desertobtain::woBatRects, nullptr, &desertobtain::woObtainedRect, &desertobtain::woTitleRect,
	desertobtain::WO_OBTAINED_X, desertobtain::WO_OBTAINED_Y, desertobtain::WO_TITLE_X, desertobtain::WO_TITLE_Y,
};

const RewardAtlas TRAIN_ATLAS = {
	"romfs:/weapon_obtain_train.t3x", TextureMemory::Ram, trainobtain::WO_ATLAS_WIDTH, trainobtain::WO_ATLAS_HEIGHT,
	trainobtain::woXFrames, trainobtain::woXAnims, trainobtain::woStarRect, trainobtain::woStripRect,
	trainobtain::woShadowRect, trainobtain::woBatRects, nullptr, &trainobtain::woObtainedRect, &trainobtain::woTitleRect,
	trainobtain::WO_OBTAINED_X, trainobtain::WO_OBTAINED_Y, trainobtain::WO_TITLE_X, trainobtain::WO_TITLE_Y,
};

const RewardAtlas AIR_ATLAS = {
	"romfs:/weapon_obtain_air.t3x", TextureMemory::Ram, airobtain::WO_ATLAS_WIDTH, airobtain::WO_ATLAS_HEIGHT,
	airobtain::woXFrames, airobtain::woXAnims, airobtain::woStarRect, airobtain::woStripRect,
	airobtain::woShadowRect, airobtain::woBatRects, nullptr, &airobtain::woObtainedRect, &airobtain::woTitleRect,
	airobtain::WO_OBTAINED_X, airobtain::WO_OBTAINED_Y, airobtain::WO_TITLE_X, airobtain::WO_TITLE_Y,
};

static_assert(X_FRAME_COUNT == sizeof(airobtain::woXFrames) / sizeof(*airobtain::woXFrames));
static_assert(BAT_FRAME_COUNT == sizeof(airobtain::woBatRects) / sizeof(*airobtain::woBatRects));

const RewardAtlas WATER_ATLAS = {
	"romfs:/weapon_obtain_water.t3x", TextureMemory::Ram, waterobtain::WO_ATLAS_WIDTH, waterobtain::WO_ATLAS_HEIGHT,
	waterobtain::woXFrames, waterobtain::woXAnims, waterobtain::woStarRect, waterobtain::woStripRect,
	waterobtain::woShadowRect, nullptr, nullptr, &waterobtain::woObtainedRect, &waterobtain::woTitleRect,
	waterobtain::WO_OBTAINED_X, waterobtain::WO_OBTAINED_Y, waterobtain::WO_TITLE_X, waterobtain::WO_TITLE_Y,
};
static_assert(X_FRAME_COUNT == sizeof(waterobtain::woXFrames) / sizeof(*waterobtain::woXFrames));
static_assert(X_FRAME_COUNT == sizeof(trainobtain::woXFrames) / sizeof(*trainobtain::woXFrames));
static_assert(BAT_FRAME_COUNT == sizeof(trainobtain::woBatRects) / sizeof(*trainobtain::woBatRects));
const RewardAtlas SPACE_ATLAS = {
	"romfs:/weapon_obtain_space.t3x", TextureMemory::Ram, spaceobtain::WO_ATLAS_WIDTH, spaceobtain::WO_ATLAS_HEIGHT,
	spaceobtain::woXFrames, spaceobtain::woXAnims, spaceobtain::woStarRect, spaceobtain::woStripRect,
	spaceobtain::woShadowRect, spaceobtain::woBatRects, nullptr, &spaceobtain::woObtainedRect, &spaceobtain::woTitleRect,
	spaceobtain::WO_OBTAINED_X, spaceobtain::WO_OBTAINED_Y, spaceobtain::WO_TITLE_X, spaceobtain::WO_TITLE_Y,
};
static_assert(X_FRAME_COUNT == sizeof(spaceobtain::woXFrames) / sizeof(*spaceobtain::woXFrames));
static_assert(BAT_FRAME_COUNT == sizeof(spaceobtain::woBatRects) / sizeof(*spaceobtain::woBatRects));
const RewardAtlas* const REWARD_ATLASES[WEAPON_COUNT] = {
	&FIRE_ATLAS, &AIR_ATLAS, &FIRE_ATLAS, &TRAIN_ATLAS, &WATER_ATLAS, &SNOW_ATLAS, &DESERT_ATLAS, &SPACE_ATLAS, &SWAMP_ATLAS,
};

C3D_Tex s_texture;
Tex3DS_Texture s_atlas;
const RewardAtlas* s_assets;
/* The sub textures live in fixed storage, so the screen allocates nothing while it runs. */
Tex3DS_SubTexture s_starSub, s_stripSub, s_shadowSub;
Tex3DS_SubTexture s_xSubs[X_FRAME_COUNT];
C2D_Image s_star, s_strip, s_shadow;
C2D_Image s_xFrames[X_FRAME_COUNT];
Tex3DS_SubTexture s_platformSub, s_obtainedSub, s_titleSub, s_batSubs[BAT_FRAME_COUNT];
C2D_Image s_platform, s_obtainedBanner, s_titleBanner, s_batFrames[BAT_FRAME_COUNT];
const WeaponObtainXFrame* s_xData;
const WeaponObtainXAnim* s_animData;
int s_atlasWidth, s_atlasHeight;
WeaponId s_weapon = WEAPON_FIRE;
bool hasDemo() { return s_assets && s_assets->bats; }
C2D_TextBuf s_textBuf;
C2D_Text s_obtainedText, s_weaponText;
bool s_loaded;
bool s_active;
bool s_finished;
int s_ticks;
int s_shotsFired;
float s_scroll;
int s_anim, s_frame;
bool s_poseDriven;      /* the timeline of the scene names the frame of X */
float s_frameTimer;

C2D_Image makeImage(Tex3DS_SubTexture& sub, int x, int y, int w, int h)
{
	sub.width = w;
	sub.height = h;
	sub.left = (float)x / (float)s_atlasWidth;
	sub.right = (float)(x + w) / (float)s_atlasWidth;
	sub.top = 1.0f - (float)y / (float)s_atlasHeight;
	sub.bottom = 1.0f - (float)(y + h) / (float)s_atlasHeight;
	C2D_Image image = { &s_texture, &sub };
	return image;
}

C2D_Image makeImage(Tex3DS_SubTexture& sub, const WeaponObtainRect& rect)
{
	return makeImage(sub, rect.x, rect.y, rect.w, rect.h);
}

/* How far a label has faded in or out, from 0 to 1, over the two ticks it moves between. */
float fade(int tick, int inStart, int inEnd, int outStart, int outEnd)
{
	if (tick <= inStart || tick >= outEnd)
		return 0.0f;
	if (tick < inEnd)
		return (float)(tick - inStart) / (float)(inEnd - inStart);
	if (tick <= outStart)
		return 1.0f;
	return 1.0f - (float)(tick - outStart) / (float)(outEnd - outStart);
}

/* The pose the timeline of the scene asks for at this tick. */
void applyPose(int tick)
{
	int index = 0;
	const bool demo = hasDemo();
	const bool train = s_weapon == WEAPON_TRAIN;
	const bool air = s_weapon == WEAPON_AIR;
	const bool water = s_weapon == WEAPON_WATER;
	const bool space = s_weapon == WEAPON_SPACE;
	const Pose* poses = water ? WATER_POSES : air ? AIR_POSES : train ? TRAIN_POSES : space ? POSES :
	                    demo ? SWAMP_POSES : POSES;
	const unsigned poseCount = (water ? sizeof(WATER_POSES) : air ? sizeof(AIR_POSES) : train ? sizeof(TRAIN_POSES) :
	                            space ? sizeof(POSES) : demo ? sizeof(SWAMP_POSES) : sizeof(POSES)) / sizeof(Pose);
	for (unsigned i = 0; i < poseCount; ++i)
	{
		if (poses[i].tick <= tick)
			index = i;
	}
	const Pose& pose = poses[index];
	const WeaponObtainXAnim& anim = s_animData[pose.anim];
	if (pose.frame >= 0)
	{
		/* The scene drives the frames of the shooting picture itself. */
		s_anim = pose.anim;
		s_frame = anim.frameStart + pose.frame;
		s_poseDriven = true;
		return;
	}
	if (pose.anim == s_anim && !s_poseDriven)
		return;
	s_anim = pose.anim;
	s_frame = anim.frameStart;
	s_frameTimer = 0.0f;
	s_poseDriven = false;
}

/* Let the clip of X run on its own timing while the scene does not drive the frames. */
void advancePose()
{
	if (s_poseDriven)
		return;
	const WeaponObtainXAnim& anim = s_animData[s_anim];
	const int last = anim.frameStart + anim.frameCount - 1;
	s_frameTimer += 1.0f / 60.0f;
	while (s_frameTimer * 1000.0f >= (float)s_xData[s_frame].durationMs)
	{
		s_frameTimer -= (float)s_xData[s_frame].durationMs / 1000.0f;
		if (s_frame < last)
			++s_frame;
		else if (anim.loop)
			s_frame = anim.frameStart;
		else
			break;
	}
}

bool demoSolid(float x, float y, float radius)
{
	const collision::Rect body = { x - radius, y - radius, x + radius, y + radius };
	return collision::overlap(body, SWAMP_FLOOR) ||
	       (s_weapon == WEAPON_SWAMP && s_ticks >= SWAMP_SPAWN_TICK && collision::overlap(body, SWAMP_PLATFORM));
}

int batSpawnTick(int index)
{
	if (s_weapon == WEAPON_AIR)
		return AIR_SPAWN_TICK;
	if (s_weapon == WEAPON_SPACE)
		return SPACE_SPAWN_TICK;
	return s_weapon == WEAPON_TRAIN ? TRAIN_SPAWN_TICK : SWAMP_SPAWN_TICK + index * 30;
}

bool batSpawned(int index)
{
	return s_ticks >= batSpawnTick(index);
}

bool demoTarget(float x, float y, float radius)
{
	const collision::Rect shot = { x - radius, y - radius, x + radius, y + radius };
	for (int i = 0; i < 3; ++i)
	{
		DemoBat& bat = s_bats[i];
		const collision::Rect hurt = { bat.x + 1 - BAT_RADIUS, bat.y - 3 - BAT_RADIUS,
		                               bat.x + 1 + BAT_RADIUS, bat.y - 3 + BAT_RADIUS };
		if (bat.alive && batSpawned(i) && collision::overlap(shot, hurt))
		{
			bat.alive = false;
			vfxSpawnExplosion(bat.x, bat.y);
			audioPlaySfx(SFX_ENEMY_EXPLOSION);
			return true;
		}
	}
	return false;
}

bool seekDemoBat(float x, float y, float halfW, float halfH, float& targetX, float& targetY)
{
	float best = INFINITY;
	for (int i = 0; i < 3; ++i)
	{
		const DemoBat& bat = s_bats[i];
		const float dx = bat.x + 1.0f - x, dy = bat.y - 3.0f - y;
		if (!bat.alive || !batSpawned(i) || fabsf(dx) >= halfW || fabsf(dy) >= halfH)
			continue;
		const float distance = dx * dx + dy * dy;
		if (distance < best)
		{
			best = distance;
			targetX = bat.x + 1.0f;
			targetY = bat.y - 3.0f;
		}
	}
	return best < INFINITY;
}

void updateDemo()
{
	for (int i = 0; i < 3; ++i)
	{
		DemoBat& bat = s_bats[i];
		if (!bat.alive || !batSpawned(i))
			continue;
		animAdvance(bat.anim, BAT_ANIM, swampobtain::WO_BAT_STEPS);
		if (s_ticks < batSpawnTick(i) + BAT_SPAWN_REST)
			continue;
		const float dx = SHOT_X - bat.x, dy = 100.0f - bat.y;
		const float length = sqrtf(dx * dx + dy * dy);
		if (length > 3.0f && length < 200.0f)
		{
			bat.vx += (dx * BAT_SPEED / length - bat.vx) * 0.8f;
			bat.vy += (dy * BAT_SPEED / length - bat.vy) * 0.8f;
			bat.x += bat.vx / 60.0f;
			bat.y += bat.vy / 60.0f;
		}
	}
	vfxUpdate(1.0f / 60.0f);
	vfxUpdateExplosions();
}

void drawDemo()
{
	if (s_weapon == WEAPON_SWAMP && s_ticks >= SWAMP_SPAWN_TICK)
		C2D_DrawImageAt(s_platform, VIEW_X + PLATFORM_X - s_platformSub.width * 0.5f,
		                VIEW_Y + PLATFORM_Y - s_platformSub.height * 0.5f, 0.0f, nullptr);
	for (int i = 0; i < 3; ++i)
	{
		const DemoBat& bat = s_bats[i];
		if (!bat.alive || !batSpawned(i))
			continue;
		const C2D_Image image = s_batFrames[bat.anim.frame];
		C2D_DrawImageAt(image,
		                roundf(VIEW_X + bat.x - image.subtex->width * 0.5f),
		                roundf(VIEW_Y + bat.y - 3 - image.subtex->height * 0.5f), 0.0f, nullptr);
	}
	vfxDrawExplosions(gameplayImages, VIEW_X, VIEW_Y, radialLight);
	drawEffects();
}

void drawLetterbox()
{
	drawRect(0.0f, 0.0f, (float)TOP_WIDTH, (float)VIEW_Y, COLOUR_BLACK);
	drawRect(0.0f, (float)VIEW_BOTTOM, (float)TOP_WIDTH, (float)(TOP_HEIGHT - VIEW_BOTTOM),
	         COLOUR_BLACK);
	drawRect(0.0f, (float)VIEW_Y, (float)VIEW_X, (float)VIEW_HEIGHT, COLOUR_BLACK);
	drawRect((float)VIEW_RIGHT, (float)VIEW_Y, (float)(TOP_WIDTH - VIEW_RIGHT), (float)VIEW_HEIGHT,
	         COLOUR_BLACK);
}

void drawLabel(const C2D_Text& text, float y, float scale, u32 colour, u32 shadow, float alpha)
{
	if (alpha <= 0.0f)
		return;
	const u32 flags = C2D_WithColor | C2D_AtBaseline | C2D_AlignCenter;
	const u32 a = (u32)(alpha * 255.0f);
	C2D_DrawText(&text, flags, VIEW_CENTER_X + 1.0f, VIEW_Y + y + 1.0f, 0.2f, scale, scale,
	             (shadow & 0x00FFFFFF) | (a << 24));
	C2D_DrawText(&text, flags, VIEW_CENTER_X, VIEW_Y + y, 0.2f, scale, scale,
	             (colour & 0x00FFFFFF) | (a << 24));
}

} // namespace

bool load(WeaponId weapon)
{
	if (s_loaded)
		return s_weapon == weapon;
	if (weapon < WEAPON_BUSTER || weapon >= WEAPON_COUNT || !REWARD_ATLASES[weapon])
		return false;

	s_weapon = weapon;
	const RewardAtlas& assets = *REWARD_ATLASES[weapon];
	s_atlas = texLoadAtlas(assets.path, s_texture, assets.memory);
	if (!s_atlas)
		return false;

	s_assets = &assets;
	s_atlasWidth = assets.width;
	s_atlasHeight = assets.height;
	s_xData = assets.frames;
	s_animData = assets.anims;
	s_star = makeImage(s_starSub, assets.star);
	s_strip = makeImage(s_stripSub, assets.strip);
	s_shadow = makeImage(s_shadowSub, assets.shadow);
	for (int i = 0; i < X_FRAME_COUNT; ++i)
		s_xFrames[i] = makeImage(s_xSubs[i], s_xData[i].x, s_xData[i].y, s_xData[i].w, s_xData[i].h);
	if (assets.platform)
		s_platform = makeImage(s_platformSub, *assets.platform);
	if (assets.bats)
	{
		for (int i = 0; i < BAT_FRAME_COUNT; ++i)
			s_batFrames[i] = makeImage(s_batSubs[i], assets.bats[i]);
	}
	s_loaded = true;
	if (assets.title)
	{
		s_obtainedBanner = makeImage(s_obtainedSub, *assets.obtained);
		s_titleBanner = makeImage(s_titleSub, *assets.title);
		return true;
	}
	s_textBuf = C2D_TextBufNew(256);
	if (!s_textBuf)
	{
		unload();
		return false;
	}
	C2D_TextParse(&s_obtainedText, s_textBuf, "NEW SPECIAL WEAPON OBTAINED");
	C2D_TextParse(&s_weaponText, s_textBuf, weapon == WEAPON_SWAMP ? "BOULDER BOUNCER" : "Flare Burst");

	return true;
}

void unload()
{
	if (!s_loaded)
		return;
	if (s_textBuf)
		C2D_TextBufDelete(s_textBuf);
	s_textBuf = nullptr;
	Tex3DS_TextureFree(s_atlas);
	C3D_TexDelete(&s_texture);
	s_atlas = nullptr;
	s_assets = nullptr;
	s_active = false;
	s_loaded = false;
}

void start()
{
	if (!s_loaded)
		return;
	s_active = true;
	s_finished = false;
	s_ticks = 0;
	s_shotsFired = 0;
	s_scroll = 0.0f;
	s_anim = WO_ANIM_RUN;
	s_frame = s_animData[WO_ANIM_RUN].frameStart;
	s_frameTimer = 0.0f;
	s_poseDriven = false;
	/* The shots of the demonstration are drawn in the picture of the screen. */
	camPixelX = 0;
	camPixelY = 0;
	if (hasDemo())
	{
		const DemoBat* spawns = s_weapon == WEAPON_AIR ? AIR_BAT_SPAWNS :
		                        s_weapon == WEAPON_SPACE ? SPACE_BAT_SPAWNS :
		                        s_weapon == WEAPON_TRAIN ? TRAIN_BAT_SPAWNS :
		                        s_weapon == WEAPON_DESERT ? DESERT_BAT_SPAWNS :
		                        s_weapon == WEAPON_SNOW ? SNOW_BAT_SPAWNS : BAT_SPAWNS;
		for (int i = 0; i < 3; ++i)
			s_bats[i] = spawns[i];
		vfxReset();
		weaponsDemoReset(demoSolid, demoTarget, s_weapon == WEAPON_TRAIN ? seekDemoBat : nullptr);
	}
	else
		weaponsDemoReset();
	audioStopLoops();
	audioSetBgm(10);
}

bool active()
{
	return s_active;
}

bool finished()
{
	return s_finished;
}

void update(u32 down)
{
	if (!s_active)
		return;

	const bool demo = hasDemo();
	const bool train = s_weapon == WEAPON_TRAIN;
	const bool air = s_weapon == WEAPON_AIR;
	const bool water = s_weapon == WEAPON_WATER;
	const bool space = s_weapon == WEAPON_SPACE;
	++s_ticks;
	const int stopTick = water ? WATER_STOP_RUNNING_TICK : air ? AIR_STOP_RUNNING_TICK : train ? TRAIN_STOP_RUNNING_TICK :
	                     space ? STOP_RUNNING_TICK : demo ? SWAMP_STOP_RUNNING_TICK : STOP_RUNNING_TICK;
	if (s_ticks < stopTick)
	{
		s_scroll += STRIP_SPEED;
		if (s_scroll >= (float)WO_STRIP_REPEAT)
			s_scroll -= (float)WO_STRIP_REPEAT;
	}

	applyPose(s_ticks);
	advancePose();

	const int* shotTicks = water ? WATER_SHOT_TICKS : air ? AIR_SHOT_TICKS : train ? TRAIN_SHOT_TICKS :
	                       space ? SHOT_TICKS : demo ? SWAMP_SHOT_TICKS : SHOT_TICKS;
	while (s_shotsFired < 3 && s_ticks >= shotTicks[s_shotsFired])
	{
		if (water)
			weaponsDemoWaterShot(SHOT_X, SHOT_Y);
		else if (space)
			weaponsDemoSpaceShot(SHOT_X, SHOT_Y);
		else if (air)
			weaponsDemoAirShot(SHOT_X, SHOT_Y);
		else if (s_weapon == WEAPON_SWAMP)
			weaponsDemoSwampShot(SHOT_X, SHOT_Y, -SHOT_TYPES[s_shotsFired]);
		else if (s_weapon == WEAPON_SNOW)
			weaponsDemoSnowVolley(SHOT_X, SHOT_Y);
		else if (s_weapon == WEAPON_DESERT)
			weaponsDemoDesertShot(SHOT_X, SHOT_Y);
		else if (train)
			weaponsDemoTrainShot(SHOT_X, SHOT_Y);
		else
		{
			weaponsDemoFireVolley(SHOT_X, SHOT_Y, 1, SHOT_TYPES[s_shotsFired]);
			audioPlaySfx(SFX_FIRE3);
		}
		++s_shotsFired;
	}
	weaponsDemoUpdate(1.0f / 60.0f);
	if (demo)
		updateDemo();

	/* weapon_obtain_base.gd: menu_select_pressed and menu_back_pressed end the scene. */
	const bool skippable = s_ticks >= (water ? WATER_TITLE_OUT_END : air ? 800 : space ? WEAPON_OUT_END :
	                                  WEAPON_OUT_END + (train ? 2 : demo ? -2 : 0));
	const u32 skipKeys = KEY_A | KEY_START | (demo || water ? (u32)KEY_B : 0u);
	const int endTick = water ? WATER_END_TICK : space ? SPACE_END_TICK :
	                    demo && !train && !air ? SWAMP_END_TICK : END_TICK;
	if (s_ticks >= endTick || (skippable && (down & skipKeys)))
	{
		s_active = false;
		s_finished = true;
		weaponsReset();
		if (demo)
			vfxReset();
	}
}

void draw(C3D_RenderTarget* top)
{
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
	C2D_Prepare();
	C2D_SceneBegin(top);
	C2D_SetTintMode(C2D_TintSolid);

	if (s_loaded)
	{
		/* The storm behind the bridge never moves (Stars has scroll_scale 0). */
		C2D_DrawImageAt(s_star, (float)VIEW_X, (float)VIEW_Y + 18.0f, 0.0f, NULL);
		for (int copy = 0; copy < 3; ++copy)
		{
			const float x = (float)(VIEW_X + WO_STRIP_X) - s_scroll +
			                (float)(copy * WO_STRIP_REPEAT);
			if (x > (float)VIEW_RIGHT || x + (float)woStripRect.w < (float)VIEW_X)
				continue;
			C2D_DrawImageAt(s_strip, x, (float)(VIEW_Y + WO_STRIP_Y), 0.0f, NULL);
		}

		/* The shadow of X (self_modulate alpha 0.282). */
		C2D_ImageTint shadowTint;
		C2D_AlphaImageTint(&shadowTint, 0.282f);
		C2D_DrawImageAt(s_shadow, VIEW_X + X_CENTER_X - (float)woShadowRect.w * 0.5f,
		                VIEW_Y + X_FEET_Y - (float)woShadowRect.h * 0.5f, 0.0f, &shadowTint);

		const WeaponObtainXFrame& frame = s_xData[s_frame];
		C2D_DrawImageAt(s_xFrames[s_frame],
		                VIEW_X + X_CENTER_X - (float)frame.w * 0.5f,
		                VIEW_Y + X_FEET_Y + (float)frame.offsetY - (float)frame.h, 0.0f, NULL);

		/* weapon_obtain_base.gd: the barrel lights up on the middle frame of a shot. */
		if (s_anim == WO_ANIM_SHOOTING && s_frame == s_animData[WO_ANIM_SHOOTING].frameStart + 1)
		{
			C2D_ImageTint glow;
			C2D_PlainImageTint(&glow, C2D_Color32(255, 214, 150, 150), 1.0f);
			const float radius = 24.0f;
			C2D_DrawImageAt(radialLight, VIEW_X + BARREL_X - radius, VIEW_Y + BARREL_Y - radius,
			                0.0f, &glow, 2.0f * radius / radialLight.subtex->width,
			                2.0f * radius / radialLight.subtex->height);
		}

		const bool demo = hasDemo();
		if (demo)
			drawDemo();
		drawShots();
		drawEffects();

		/* The two labels and the two bars under the name of the weapon. */
		const bool air = s_weapon == WEAPON_AIR;
		const bool water = s_weapon == WEAPON_WATER;
		const bool space = s_weapon == WEAPON_SPACE;
		const int labelTick = s_ticks + (space ? 0 : s_weapon == WEAPON_TRAIN ? -2 : demo ? 2 : 0);
		const float obtained = water ? fade(s_ticks, 356, 490, 726, 766) : air ? fade(s_ticks, 366, 500, 736, 776) :
		                       fade(labelTick, OBTAINED_IN_START, OBTAINED_IN_END,
		                            OBTAINED_OUT_START, OBTAINED_OUT_END);
		const float titleAlpha = 0.78431374f + (1.0f - 0.78431374f) *
		                         fminf(1.0f, fmaxf(0.0f, (s_ticks - (water ? 608 : space ? 612 : 618)) / 140.0f));
		const float weapon = water ? fade(s_ticks, 498, 608, 748, WATER_TITLE_OUT_END) * titleAlpha :
		                     air ? fade(s_ticks, 508, 618, 758, 800) * titleAlpha :
		                     space ? fade(s_ticks, WEAPON_IN_START, WEAPON_IN_END, WEAPON_OUT_START, WEAPON_OUT_END) * titleAlpha :
		                     fade(labelTick, WEAPON_IN_START, WEAPON_IN_END, WEAPON_OUT_START, WEAPON_OUT_END);
		if (s_assets->title)
		{
			if (obtained > 0.0f)
			{
				C2D_ImageTint tint;
				C2D_AlphaImageTint(&tint, obtained);
				C2D_DrawImageAt(s_obtainedBanner, VIEW_X + s_assets->obtainedX,
				                VIEW_Y + s_assets->obtainedY, 0.2f, &tint);
			}
			if (weapon > 0.0f)
			{
				C2D_ImageTint titleTint;
				C2D_AlphaImageTint(&titleTint, weapon);
				C2D_DrawImageAt(s_titleBanner, VIEW_X + s_assets->titleX,
				                VIEW_Y + s_assets->titleY, 0.2f, &titleTint);
			}
		}
		else
		{
			drawLabel(s_obtainedText, 36.0f, 0.5f, C2D_Color32(205, 215, 217, 255),
			          C2D_Color32(79, 127, 139, 255), obtained);
			const u32 titleShadow = s_weapon == WEAPON_SWAMP ? C2D_Color32(169, 83, 142, 255) :
			                                                   C2D_Color32(251, 174, 164, 255);
			drawLabel(s_weaponText, 62.0f, 0.8f,
			          demo ? C2D_Color32(230, 235, 236, 255) : C2D_Color32(254, 240, 238, 255),
			          titleShadow, weapon);
			if (weapon > 0.0f)
			{
				const u32 a = (u32)(weapon * 255.0f);
				const u32 topBar = s_weapon == WEAPON_SWAMP ? C2D_Color32(133, 203, 211, a) :
				                                              C2D_Color32(252, 136, 125, a);
				const u32 botBar = s_weapon == WEAPON_SWAMP ? C2D_Color32(68, 119, 110, a) :
				                                              C2D_Color32(220, 65, 45, a);
				drawRect(VIEW_X + (demo ? 70.0f : 107.0f), VIEW_Y + 50.0f, demo ? 240.0f : 166.0f, 5.0f,
				         topBar, 0.2f);
				drawRect(VIEW_X + (demo ? 71.0f : 107.0f), VIEW_Y + 60.0f, demo ? 240.0f : 166.0f, 5.0f,
				         botBar, 0.2f);
			}
		}

		/* BlackCover: the screen stays black for the first moments and then lifts. */
		const int hold = water ? 108 : (air || space) ? 106 : BLACK_HOLD_TICK;
		const int gone = water ? 152 : (air || space) ? 150 : BLACK_GONE_TICK;
		if (s_ticks < gone)
		{
			const float alpha = s_ticks <= hold ? 1.0f : 1.0f - (float)(s_ticks - hold) / (float)(gone - hold);
			drawRect((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT,
			         C2D_Color32(0, 0, 0, (u32)(alpha * 255.0f)), 0.3f);
		}
	}

	drawLetterbox();
	C2D_Flush();
	C3D_FrameEnd(0);
}

} // namespace weaponobtain

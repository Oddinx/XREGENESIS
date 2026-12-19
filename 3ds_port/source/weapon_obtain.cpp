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
#include "weapon_obtain_desert_data.h"
#include "weapon_obtain_snow_data.h"
#include "weapon_obtain_swamp_data.h"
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
DemoBat s_bats[3];

C3D_Tex s_texture;
Tex3DS_Texture s_atlas;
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
bool hasDemo() { return s_weapon == WEAPON_SWAMP || s_weapon == WEAPON_SNOW || s_weapon == WEAPON_DESERT; }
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
	const Pose* poses = demo ? SWAMP_POSES : POSES;
	const unsigned poseCount = demo ? sizeof(SWAMP_POSES) / sizeof(Pose) : sizeof(POSES) / sizeof(Pose);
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

bool batSpawned(int index)
{
	return s_ticks >= SWAMP_SPAWN_TICK + index * 30;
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

void updateSwampDemo()
{
	for (int i = 0; i < 3; ++i)
	{
		DemoBat& bat = s_bats[i];
		if (!bat.alive || !batSpawned(i))
			continue;
		animAdvance(bat.anim, BAT_ANIM, swampobtain::WO_BAT_STEPS);
		if (s_ticks < SWAMP_SPAWN_TICK + i * 30 + BAT_SPAWN_REST)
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

void drawSwampDemo()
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
		return true;

	s_weapon = weapon;
	const bool desert = weapon == WEAPON_DESERT;
	const bool snow = weapon == WEAPON_SNOW;
	const bool swamp = weapon == WEAPON_SWAMP;
	const char* atlasPath = desert ? "romfs:/weapon_obtain_desert.t3x" :
	                        snow ? "romfs:/weapon_obtain_snow.t3x" :
	                        swamp ? "romfs:/weapon_obtain_swamp.t3x" :
	                                "romfs:/weapon_obtain.t3x";
	s_atlas = texLoadAtlas(atlasPath, s_texture, desert ? TextureMemory::Ram : TextureMemory::Vram);
	if (!s_atlas)
		return false;

	s_atlasWidth = desert ? desertobtain::WO_ATLAS_WIDTH : snow ? snowobtain::WO_ATLAS_WIDTH : swamp ? swampobtain::WO_ATLAS_WIDTH : WO_ATLAS_WIDTH;
	s_atlasHeight = desert ? desertobtain::WO_ATLAS_HEIGHT : snow ? snowobtain::WO_ATLAS_HEIGHT : swamp ? swampobtain::WO_ATLAS_HEIGHT : WO_ATLAS_HEIGHT;
	s_xData = desert ? desertobtain::woXFrames : snow ? snowobtain::woXFrames : swamp ? swampobtain::woXFrames : woXFrames;
	s_animData = desert ? desertobtain::woXAnims : snow ? snowobtain::woXAnims : swamp ? swampobtain::woXAnims : woXAnims;
	s_star = makeImage(s_starSub, desert ? desertobtain::woStarRect : snow ? snowobtain::woStarRect : swamp ? swampobtain::woStarRect : woStarRect);
	s_strip = makeImage(s_stripSub, desert ? desertobtain::woStripRect : snow ? snowobtain::woStripRect : swamp ? swampobtain::woStripRect : woStripRect);
	s_shadow = makeImage(s_shadowSub, desert ? desertobtain::woShadowRect : snow ? snowobtain::woShadowRect : swamp ? swampobtain::woShadowRect : woShadowRect);
	for (int i = 0; i < X_FRAME_COUNT; ++i)
		s_xFrames[i] = makeImage(s_xSubs[i], s_xData[i].x, s_xData[i].y, s_xData[i].w, s_xData[i].h);
	if (desert || snow || swamp)
	{
		s_platform = makeImage(s_platformSub, desert ? desertobtain::woPlatformRect : snow ? snowobtain::woPlatformRect : swampobtain::woPlatformRect);
		if (desert || snow)
		{
			s_obtainedBanner = makeImage(s_obtainedSub, desert ? desertobtain::woObtainedRect : snowobtain::woObtainedRect);
			s_titleBanner = makeImage(s_titleSub, desert ? desertobtain::woTitleRect : snowobtain::woTitleRect);
		}
		const WeaponObtainRect* batRects = desert ? desertobtain::woBatRects : snow ? snowobtain::woBatRects : swampobtain::woBatRects;
		for (int i = 0; i < BAT_FRAME_COUNT; ++i)
			s_batFrames[i] = makeImage(s_batSubs[i], batRects[i]);
	}

	s_loaded = true;
	s_textBuf = C2D_TextBufNew(256);
	if (!s_textBuf)
	{
		unload();
		return false;
	}
	C2D_TextParse(&s_obtainedText, s_textBuf, "NEW SPECIAL WEAPON OBTAINED");
	C2D_TextParse(&s_weaponText, s_textBuf, desert ? "SAND SPREADER" : snow ? "CRYO SHARD" : swamp ? "BOULDER BOUNCER" : "Flare Burst");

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
		const DemoBat* spawns = s_weapon == WEAPON_DESERT ? DESERT_BAT_SPAWNS :
		                        s_weapon == WEAPON_SNOW ? SNOW_BAT_SPAWNS : BAT_SPAWNS;
		for (int i = 0; i < 3; ++i)
			s_bats[i] = spawns[i];
		vfxReset();
		weaponsDemoReset(demoSolid, demoTarget);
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
	++s_ticks;
	if (s_ticks < (demo ? SWAMP_STOP_RUNNING_TICK : STOP_RUNNING_TICK))
	{
		s_scroll += STRIP_SPEED;
		if (s_scroll >= (float)WO_STRIP_REPEAT)
			s_scroll -= (float)WO_STRIP_REPEAT;
	}

	applyPose(s_ticks);
	advancePose();

	const int* shotTicks = demo ? SWAMP_SHOT_TICKS : SHOT_TICKS;
	while (s_shotsFired < 3 && s_ticks >= shotTicks[s_shotsFired])
	{
		if (s_weapon == WEAPON_SWAMP)
			weaponsDemoSwampShot(SHOT_X, SHOT_Y, -SHOT_TYPES[s_shotsFired]);
		else if (s_weapon == WEAPON_SNOW)
			weaponsDemoSnowVolley(SHOT_X, SHOT_Y);
		else if (s_weapon == WEAPON_DESERT)
			weaponsDemoDesertShot(SHOT_X, SHOT_Y);
		else
		{
			weaponsDemoFireVolley(SHOT_X, SHOT_Y, 1, SHOT_TYPES[s_shotsFired]);
			audioPlaySfx(SFX_FIRE3);
		}
		++s_shotsFired;
	}
	weaponsDemoUpdate(1.0f / 60.0f);
	if (demo)
		updateSwampDemo();

	/* weapon_obtain_base.gd: menu_select_pressed and menu_back_pressed end the scene. */
	const bool skippable = s_ticks >= WEAPON_OUT_END - (demo ? 2 : 0);
	const u32 skipKeys = KEY_A | KEY_START | (demo ? (u32)KEY_B : 0u);
	if (s_ticks >= (demo ? SWAMP_END_TICK : END_TICK) || (skippable && (down & skipKeys)))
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
			drawSwampDemo();
		drawShots();
		drawEffects();

		/* The two labels and the two bars under the name of the weapon. */
		const int labelTick = s_ticks + (demo ? 2 : 0);
		const float obtained = fade(labelTick, OBTAINED_IN_START, OBTAINED_IN_END,
		                            OBTAINED_OUT_START, OBTAINED_OUT_END);
		const float weapon = fade(labelTick, WEAPON_IN_START, WEAPON_IN_END,
		                          WEAPON_OUT_START, WEAPON_OUT_END);
		if (s_weapon == WEAPON_SNOW || s_weapon == WEAPON_DESERT)
		{
			const bool desert = s_weapon == WEAPON_DESERT;
			if (obtained > 0.0f)
			{
				C2D_ImageTint tint;
				C2D_AlphaImageTint(&tint, obtained);
				C2D_DrawImageAt(s_obtainedBanner,
				                desert ? VIEW_X + desertobtain::WO_OBTAINED_X
				                       : roundf(VIEW_CENTER_X - s_obtainedSub.width * 0.5f),
				                desert ? VIEW_Y + desertobtain::WO_OBTAINED_Y
				                       : roundf(VIEW_Y + 32.0f - s_obtainedSub.height * 0.5f),
				                0.2f, &tint);
			}
			if (weapon > 0.0f)
			{
				C2D_ImageTint titleTint;
				C2D_AlphaImageTint(&titleTint, weapon);
				C2D_DrawImageAt(s_titleBanner,
				                desert ? VIEW_X + desertobtain::WO_TITLE_X
				                       : roundf(VIEW_CENTER_X - s_titleSub.width * 0.5f),
				                desert ? VIEW_Y + desertobtain::WO_TITLE_Y
				                       : roundf(VIEW_Y + 58.0f - s_titleSub.height * 0.5f),
				                0.2f, &titleTint);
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
		if (s_ticks < BLACK_GONE_TICK)
		{
			const float alpha = s_ticks <= BLACK_HOLD_TICK ? 1.0f :
			                    1.0f - (float)(s_ticks - BLACK_HOLD_TICK) /
			                    (float)(BLACK_GONE_TICK - BLACK_HOLD_TICK);
			drawRect((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT,
			         C2D_Color32(0, 0, 0, (u32)(alpha * 255.0f)), 0.3f);
		}
	}

	drawLetterbox();
	C2D_Flush();
	C3D_FrameEnd(0);
}

} // namespace weaponobtain

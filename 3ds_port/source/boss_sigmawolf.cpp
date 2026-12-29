#include "boss_sigmawolf_internal.h"

#include <algorithm>
#include <cmath>

#include "achievements.h"
#include "audio.h"
#include "audio_manifest.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "props.h"
#include "sigma4_internal.h"
#include "sigma4_boss_shots.h"
#include "sigmawolf_boss_data.h"
#include "vfx.h"

namespace sigma4::wolf {
namespace {

enum Action { Intro, Idle, Electricity, MoveUp, SweepLeft, SweepRight, Dying };
enum class Phase { Off, Intro, Fight, Death, Dialog, Teleport, Ending };
constexpr int MAX_HP = 64;
constexpr int ACTION_BLEND_TICKS = 12;
constexpr int ARENA_SOLIDS = sizeof(wolfArenaSolids) / sizeof(*wolfArenaSolids);
constexpr BossDeathPresentation DEATH_PRESENTATION = { 224, 500, 592, nullptr };
constexpr int EXIT_TICKS = 180; // Teleport frame 6, then Sigma4Level.outtroTimer (2.5 s).
constexpr int AIMED_ORB_COUNT = 39;

Tex3DS_SubTexture s_rects[sizeof(sigmawolfRects) / sizeof(*sigmawolfRects)];
collision::Rect s_solids[ARENA_SOLIDS + 2];
StageDeck s_decks[2];
SpriteAnim s_bodyAnim, s_maskAnim;

struct Encounter
{
	Phase phase;
	Action action, pending;
	int tick, bodyClock, cue, idle, hp, shownHp, hpTick, previousAction, invuln;
	int orb, downTick, perch, perchPaw, windup, chargingPaw, deathTick, exitTick, idleBodyStart, blendTicks;
	int hudStarts[MAX_HP];
	bool weak, pawsLive, continuousBody;
	WolfCel currentPose[5], previousPose[5];
	VfxStream pawCharge;
};
Encounter s;

const WolfCel* pose() { return s.currentPose; }

void evaluatePose(bool interpolate)
{
	const WolfSequence& sequence = wolfSequences[s.action];
	const WolfCel* source = &wolfTimeline[(sequence.start + std::min(s.tick, sequence.duration)) * 5];
	std::copy_n(source, 5, s.currentPose);
	if (s.action == Idle || s.action == Electricity)
	{
		const int body = (s.idleBodyStart + s.tick) % wolfBodyIdleTicks;
		std::copy_n(&wolfTimeline[(wolfSequences[Idle].start + body) * 5], 3, s.currentPose);
	}
	if (interpolate && s.action != Intro && s.blendTicks > 0)
		for (int i = s.continuousBody ? 3 : 0; i < 5; ++i)
		{
			auto& cel = s.currentPose[i];
			const auto& previous = s.previousPose[i];
			const int age = ACTION_BLEND_TICKS - s.blendTicks;
			cel.x = short((previous.x * s.blendTicks + cel.x * age) / ACTION_BLEND_TICKS);
			cel.y = short((previous.y * s.blendTicks + cel.y * age) / ACTION_BLEND_TICKS);
		}
}

float worldX(const WolfCel& cel) { return wolfSpawnX + cel.x / 16.0f; }
float worldY(const WolfCel& cel) { return wolfSpawnY + cel.y / 16.0f; }

void begin(Action action)
{
	std::copy_n(s.currentPose, 5, s.previousPose);
	s.continuousBody = (s.action == Idle && action == Electricity) || (s.action == Electricity && action == Idle);
	s.idleBodyStart = s.continuousBody ? (s.idleBodyStart + s.tick) % wolfBodyIdleTicks : 0;
	s.blendTicks = ACTION_BLEND_TICKS;
	s.action = action;
	s.pending = Idle;
	s.tick = s.orb = s.downTick = 0;
	s.cue = wolfSequences[action].firstCue;
	if (action == Idle)
		s.idle = wolf_idleTimer;
	if (action == Intro || action == Dying)
	{
		animPlay(s_maskAnim, SW_MASK_DYING);
		animPlay(s_bodyAnim, SW_BODY_INTRO);
	}
	evaluatePose(true);
}

bool carryPawRider(Player& player, float dx, float top, float left, float right)
{
	const float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	const auto blocked = [&](float x, float y) {
		return worldBoxSolid(x - halfW, y - PLAYER_HITBOX_HEIGHT, x + halfW, y - 0.01f);
	};
	const float dy = top - player.y;
	const int steps = std::max(1, int(std::ceil(std::max(std::fabs(dx), std::fabs(dy)))));
	const float sx = dx / steps, sy = dy / steps;
	for (int i = 0; i < steps; ++i)
	{
		if (!blocked(player.x + sx, player.y))
			player.x += sx;
		if (!blocked(player.x, player.y + sy))
			player.y += sy;
	}
	const bool riding = player.x + halfW > left && player.x - halfW < right &&
	                    std::fabs(player.y - top) < 0.01f;
	if (riding)
		player.y = top;
	player.onGround = riding || worldBoxSolid(player.x - halfW, player.y, player.x + halfW, player.y + 1.0f);
	return riding;
}

void updatePlatforms(Player* player)
{
	const WolfCel* cels = pose();
	for (int i = 0; i < 2; ++i)
	{
		auto& solid = s_solids[ARENA_SOLIDS + i];
		auto& deck = s_decks[i];
		const auto& shape = wolfPawSolids[i];
		const float x = worldX(cels[3 + i]), y = worldY(cels[3 + i]);
		if (s.phase != Phase::Fight)
		{
			solid = {};
			deck = {};
			continue;
		}
		const float left = x + shape.left, right = x + shape.right, top = y + shape.top;
		const bool hadSolid = solid.top < solid.bottom;
		const float previousTop = hadSolid ? deck.top : top;
		const float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
		bool carried = false;
		if (hadSolid && player && player->hp > 0 && player->onGround &&
		    std::fabs(player->y - deck.top) < 0.75f &&
		    player->x + halfW > deck.left && player->x - halfW < deck.right)
		{
			const float dx = left - solid.left;
			solid = {}; // Sweep against the arena and the other paw, without blocking on the rider's own platform.
			carried = carryPawRider(*player, dx, top, left, right);
		}
		// The normal deck sweep still sees the previous pose unless X already rode the platform this frame.
		deck = { left, right, carried ? top : previousTop, top };
		// Horizontal collision samples whole rows. Keep the solid below the exact deck surface
		// so walking on a fractional-height paw cannot collide with the row containing X's feet.
		solid = { left, std::ceil(top), right, y + shape.bottom };
	}
}

void chooseAction(Player& player)
{
	int next = 1; // first_action = "electricity"
	if (s.previousAction >= 0)
	{
		next = bossPick(10);
		next += next >= s.previousAction;
	}
	s.previousAction = next;
	constexpr Action actions[] = { Idle, Electricity, MoveUp, SweepLeft, SweepRight, SweepLeft, SweepRight };
	if (next < int(sizeof(actions) / sizeof(*actions)))
	{
		if (actions[next] == Idle)
			s.idle = wolf_idleTimer;
		else
			s.pending = actions[next];
	}
	else
	{
		summonEnemies(player, next >= 9);
		s.idle = wolf_idleTimer;
	}
}

void runCue(const WolfCue& cue)
{
	const WolfCel* cels = pose();
	switch (cue.event)
	{
		case WolfEvent::IntroEnd:
			s.phase = Phase::Fight;
			begin(Idle);
			audioSetBgm(SIGMA_WOLF_BGM_TRACK);
			break;
		case WolfEvent::Idle: begin(Idle); break;
		case WolfEvent::Orb: spawnOrb(worldX(cels[0]), worldY(cels[0]) + 8, s.orb++ % (AIMED_ORB_COUNT + 1)); break;
		case WolfEvent::DownFire: spawnFire(worldX(cels[0]), worldY(cels[0]) + 8); break;
		case WolfEvent::Electricity:
			for (int i = 3; i <= 4; ++i)
				spawnBolt(worldX(cels[i]), worldY(cels[i]) + 69, false);
			for (int i = 3; i <= 4; ++i)
				spawnBolt(worldX(cels[i]), worldY(cels[i]) - 70, true);
			// All four bolts reach frame 8 together and share one Godot player.
			playBoltSound(cue.boltSound, worldX(cels[4]), worldY(cels[4]) - 70);
			break;
		case WolfEvent::Hold: break;
	}
}

void advance()
{
	const auto current = s.action;
	const auto& sequence = wolfSequences[current];
	if (++s.tick >= sequence.duration && current == Idle)
		s.tick = 0;
	if (s.blendTicks > 0)
		--s.blendTicks;
	evaluatePose(true);
	while (s.cue < sequence.endCue && wolfCues[s.cue].tick <= s.tick)
	{
		runCue(wolfCues[s.cue++]);
		if (s.action != current)
			break;
	}
}

void checkPaws(const Player& player)
{
	const WolfCel* cels = pose();
	if (s.windup && --s.windup == 0)
	{
		const WolfCel& paw = cels[3 + s.chargingPaw];
		spawnClaw(worldX(paw), worldY(paw));
	}
	int onPaw = -1;
	for (int i = 0; i < 2; ++i)
	{
		const WolfBox& box = wolfPawCheck[i];
		if (enemyOverlapsPlayer({ worldX(cels[3 + i]) + box.x, worldY(cels[3 + i]) + box.y,
		                          box.halfW, box.halfH }, player))
		{
			onPaw = i;
			break;
		}
	}
	if (onPaw != s.perchPaw)
	{
		s.perchPaw = onPaw;
		s.perch = 0;
	}
	if (onPaw < 0)
		s.perch = 0;
	else if (++s.perch >= wolf_playerCheckTimer)
	{
		s.perch = 0;
		if (!s.windup && s.action != MoveUp && s.pending != MoveUp)
		{
			s.windup = wolf_startPawAttack;
			s.chargingPaw = onPaw;
			s.pawCharge = {};
			audioPlaySfx(SFX_SIGMAWOLF_PAW_CHARGE);
		}
	}
}

void explode(float x, float y, float (&gains)[3])
{
	const float px = x + bossRandom(-25, 25);
	const float py = y + bossRandom(-45, 45);
	vfxSpawnLitEnemyExplosion(px, py, bossPick(2) != 0, 0.12f, gameState.lightsEnabled);
	const int variant = bossPick(3);
	gains[variant] = sigmaExplosionGain(variant, px, py - 30.0f);
	cameraShakeAt(1.2f, px, py - 30.0f, true);
}

void updateDeath()
{
	const WolfCel* cels = pose();
	++s.deathTick;
	if (s.deathTick == wolf_pawsDyingTimer)
		s.pawsLive = false;
	if (s.deathTick % wolf_dyingExplosionTimer == 0)
	{
		float gains[3] = { -1.0f, -1.0f, -1.0f };
		explode(worldX(cels[0]), worldY(cels[0]), gains);
		if (s.pawsLive)
		{
			explode(worldX(cels[3]), worldY(cels[3]), gains);
			explode(worldX(cels[4]), worldY(cels[4]), gains);
		}
		for (int variant = 0; variant < 3; ++variant)
			if (gains[variant] >= 0.0f)
				playSigmaExplosionSound(variant, gains[variant]);
	}
	if (s.phase == Phase::Death && s.deathTick == wolf_dialogTimer)
	{
		s.phase = Phase::Dialog;
		dialogStart(wolfDialog, sizeof(wolfDialog) / sizeof(*wolfDialog));
			dialogSetWolfPortrait(atlas.image(wolfPortrait[0]), atlas.image(wolfPortrait[1]));
	}
	else if (s.phase == Phase::Dialog && dialogFinished())
	{
		s.phase = Phase::Teleport;
		bossDeathStartExitTeleport(true);
	}
	else if (s.phase == Phase::Teleport && ++s.exitTick >= EXIT_TICKS)
		s.phase = Phase::Ending;
}

void drawCel(const WolfCel& cel, float x, float y, bool flip, float brightness, SpriteAnim* running = nullptr,
             bool flash = false)
{
	const int id = running ? running->id : cel.clip;
	const BossClip& clip = sigmawolfClips[id];
	const SpriteAnim anim = running ? *running : SpriteAnim{ id, std::max(0, std::min(int(cel.frame), clip.count - 1)), 0, false };
	C2D_ImageTint tint;
	const bool lit = lighting::waterLightsActive();
	const float displayGain = lit ? sigmaLighting::DISPLAY_GAIN : 1.0f;
	const float shade = cel.shade / 255.0f * brightness * displayGain;
	C2D_PlainImageTint(&tint, flash ? C2D_Color32(154, 159, 255, 255) : C2D_Color32f(shade, shade, shade, 1.0f),
	                  flash ? 0.6f : 1.0f);
	if (flash)
		C2D_SetTintMode(C2D_TintSolid);
	const BossPose& anchor = sigmawolfPoses[id];
	atlas.draw(anim, x + cel.x / 16.0f - anchor.x, y + cel.y / 16.0f - anchor.y, flip, 0, &tint,
	           lit ? sigmawolfAltRects : nullptr, 0.0f);
	if (flash)
		C2D_SetTintMode(C2D_TintMult);
}

} // namespace

BossAtlas atlas = { {}, s_rects, sigmawolfSteps, sigmawolfClips, sigmawolfPoses, true };

bool load() { return atlas.load("romfs:/boss_sigmawolf.t3x", sigmawolfRects, sizeof(sigmawolfRects) / sizeof(*sigmawolfRects)); }

void reset()
{
	if (active())
	{
		clearEnemies();
		worldBindBossSolids(nullptr, 0);
		worldBindBossDecks(nullptr, 0);
	}
	s = {};
}

void exit() { reset(); atlas.release(); }

void spawn()
{
	s = {};
	s.phase = Phase::Intro;
	s.hp = 2 * MAX_HP; // Store half pips so ChargedShot3 deals exactly 2.5.
	s.previousAction = -1;
	s.pawsLive = true;
	begin(Intro);
	std::copy_n(wolfArenaSolids, ARENA_SOLIDS, s_solids);
	updatePlatforms(nullptr);
	worldBindBossSolids(s_solids, ARENA_SOLIDS + 2);
	worldBindBossDecks(s_decks, 2);
	bindEnemies();
}

bool active() { return s.phase != Phase::Off; }
bool locksControls() { return active() && s.phase != Phase::Fight; }
bool endingReady() { return s.phase == Phase::Ending; }

void update(Player& player, float dt, bool worldFrozen)
{
	if (!active() || endingReady())
		return;
	// The Godot conversation stops X's input while the dying actors and
	// their explosion sprites keep moving behind the dialogue box.
	const bool deathDialog = s.phase == Phase::Dialog;
	if (worldFrozen && !deathDialog)
		return;
	++s.bodyClock;
	advance();
	if (s.invuln)
		--s.invuln;
	const WolfCel* cels = pose();
	SpriteAnim* const animations[] = { &s_maskAnim, &s_bodyAnim };
	for (int i = 0; i < 2; ++i)
	{
		if (cels[i].clip < 0)
			continue;
		if (animations[i]->id != cels[i].clip)
			animPlay(*animations[i], cels[i].clip);
		if (cels[i].frame < 0)
			animAdvance(*animations[i], sigmawolfClips, sigmawolfSteps,
			            i == 0 && s.action == Dying ? wolfDyingStep : BOSS_ANIM_TICK);
		else if (i == 0)
			animations[i]->frame = cels[i].frame;
	}
	updatePlatforms(&player);
	if (s.phase == Phase::Fight)
	{
		const int oldHp = s.shownHp;
		bossHud::updateBarFill(++s.hpTick, MAX_HP, s.shownHp, -1);
		for (int i = oldHp; i < s.shownHp; ++i)
			s.hudStarts[i] = s.hpTick;
		if (s.action == Idle)
		{
			if (s.pending == Idle && --s.idle <= 0)
				chooseAction(player);
			if (s.pending != Idle && s.tick % wolfPawIdleTicks < wolfActionGateTicks)
				begin(s.pending);
		}
		if (s.action == Electricity && ++s.downTick % wolf_downwardShotTimer == 0)
			spawnOrb(worldX(cels[0]), worldY(cels[0]) + 8, 19 + bossPick(2));
		checkPaws(player);
		s.pawCharge.time += dt * wolfCharge[3];
		if (s.windup > 0)
			s.pawCharge.lastEmission = s.pawCharge.time;
	}
	else if (s.phase >= Phase::Death)
	{
		s.pawCharge.time += dt * wolfCharge[3];
		updateDeath();
	}
	updateShots(player, dt);
	if (worldFrozen && deathDialog)
		vfxUpdateExplosions();
}

void damagePlayer(Player& player)
{
	if (s.phase != Phase::Fight)
		return;
	const WolfCel* cels = pose();
	const WolfBox& head = wolfHeadBox[0];
	bool bodyHit = enemyOverlapsPlayer({ worldX(cels[0]) + head.x, worldY(cels[0]) + head.y,
		                                    head.halfW, head.halfH }, player);
	if (bodyHit)
		playerDamage(&player, 8, worldX(cels[0]));
	for (int i = 0; i < 2; ++i)
	{
		const WolfBox& paw = wolfPawDamage[i];
		const float x = worldX(cels[3 + i]), y = worldY(cels[3 + i]);
		if (enemyOverlapsPlayer({ x + paw.x, y + paw.y, paw.halfW, paw.halfH }, player))
			playerDamage(&player, 10, x);
	}
	touchShots(player);
}

void drawArena(float ox, float oy)
{
	if (!active())
		return;
	for (const auto& tile : wolfArenaTiles)
	{
		const float x = ox + tile.x, y = oy + tile.y;
		if (x + 16 > VIEW_X && x < VIEW_RIGHT && y + 16 > VIEW_Y && y < VIEW_BOTTOM)
		{
			int frame = tile.first;
			if (tile.end - tile.first > 1)
			{
				const int tick = s.bodyClock % wolfTileFrames[tile.end - 1].endTick;
				while (tick >= wolfTileFrames[frame].endTick)
					++frame;
			}
			C2D_DrawImageAt(atlas.image(wolfTileFrames[frame].rect), x, y, 0.0f);
		}
	}
	if (s.deathTick > 0 && s.deathTick <= wolf_whiteTimer)
		C2D_DrawRectSolid(VIEW_X, VIEW_Y, 0.0f, VIEW_WIDTH, VIEW_HEIGHT, 0xffffffffu);
}

void drawBody(float ox, float oy)
{
	if (!active())
		return;
	const WolfCel* cels = pose();
	const float x = ox + worldX(cels[0]), y = oy + worldY(cels[0]);
	C2D_SetTintMode(C2D_TintMult);
	drawCel(cels[1], x, y, false, cels[0].shade / 255.0f, cels[1].frame < 0 ? &s_bodyAnim : nullptr);
	C2D_SetTintMode(C2D_TintSolid);
	if (!s.pawsLive || s.pawCharge.lastEmission <= 0 ||
	    s.pawCharge.time - s.pawCharge.lastEmission >= wolfCharge[2])
		return;
	const WolfCel& paw = pose()[3 + s.chargingPaw];
	for (int i = 0; i < wolfChargeCount; ++i)
	{
		VfxStreamParticle pixel;
		if (!vfxSampleStream(s.pawCharge, wolfCharge[2], wolfChargeCount, i, 0xf18du, pixel))
			continue;
		const float angle = (pixel.offsetX + 1.0f) * 3.1415927f;
		const float progress = pixel.age / wolfCharge[2];
		const float radius = wolfCharge[4] + (wolfCharge[5] - wolfCharge[4]) * (1.0f - progress);
		const float x = ox + worldX(paw) + wolfCharge[0] + std::cos(angle) * radius;
		const float y = oy + worldY(paw) + wolfCharge[1] + std::sin(angle) * radius;
		const u32 color = sigmaEffectRamp(wolfChargeRampStops, wolfChargeRampColors,
		                                  sizeof(wolfChargeRampStops) / sizeof(*wolfChargeRampStops), progress);
		C2D_DrawRectSolid(std::round(x), std::round(y), 0.0f, 1, 1, color);
	}
}

void draw(float ox, float oy)
{
	if (!active())
		return;
	const WolfCel* cels = pose();
	const float x = ox + worldX(cels[0]), y = oy + worldY(cels[0]);
	C2D_SetTintMode(C2D_TintMult);
	drawCel(cels[0], ox + wolfSpawnX, oy + wolfSpawnY, false, 1.0f, cels[0].frame < 0 ? &s_maskAnim : nullptr);
	const bool flash = s.invuln && (!s.weak ? s.invuln > wolf_damageTimer - wolf_modTimer : (s.invuln / 5) % 2);
	drawCel(cels[2], x, y, false, cels[0].shade / 255.0f, nullptr, flash);
	if (s.pawsLive)
	{
		drawCel(cels[3], ox + wolfSpawnX, oy + wolfSpawnY, true, 1.0f);
		drawCel(cels[4], ox + wolfSpawnX, oy + wolfSpawnY, false, 1.0f);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

void drawEffects(float ox, float oy)
{
	if (active())
		drawFlashes(ox, oy);
}

void drawHud(float x, float y, float width, float)
{
	if (s.phase == Phase::Fight)
	{
		const float cx = x + width + wolfHudOrigin[0], cy = y + wolfHudOrigin[1];
		const auto& black = wolfHudBlack;
		C2D_DrawRectSolid(std::round(cx + black[0]), std::round(cy + black[1]), 0.2f,
		                  black[2] - black[0], black[3] - black[1], C2D_Color32(24, 24, 24, 255));
		const int shown = std::min(s.shownHp, (s.hp + 1) / 2);
		for (int i = 0; i < shown; ++i)
		{
			const auto& clip = sigmawolfClips[i < 32 ? SW_PIP_DEFAULT : SW_PIP2_DEFAULT];
			int frame = 0, age = (s.hpTick - s.hudStarts[i]) * BOSS_ANIM_TICK;
			while (frame + 1 < clip.count && age >= sigmawolfSteps[clip.start + frame].ticks)
				age -= sigmawolfSteps[clip.start + frame++].ticks;
			const auto& step = sigmawolfSteps[clip.start + frame];
			if (step.rect < 0)
				continue;
			const auto pip = atlas.image(step.rect);
			const float px = cx + wolfHudPips[i][0] + (step.centerX2 - pip.subtex->width) * 0.5f;
			const float py = cy + wolfHudPips[i][1] + (step.centerY2 - pip.subtex->height) * 0.5f;
			C2D_DrawImageAt(pip, std::round(px), std::round(py), 0.202f);
		}
		const auto bar = atlas.image(sigmawolfBar[0]);
		C2D_DrawImageAt(bar, std::round(cx - bar.subtex->width * 0.5f), std::round(cy - bar.subtex->height * 0.5f), 0.201f);
	}
}

void submitLights()
{
	if (!active() || !gameState.lightsEnabled)
		return;
	const WolfCel* cels = pose();
	const BossPose& body = sigmawolfPoses[cels[1].clip];
	submitLight(wolfBodyLights[0], wolfSpawnX, wolfSpawnY);
	submitLight(wolfBodyLights[1], worldX(cels[0]) + cels[1].x / 16.0f - body.x,
	            worldY(cels[0]) + cels[1].y / 16.0f - body.y);
	submitShotLights();
}

void trace(BusterSweep& sweep)
{
	if (s.phase != Phase::Fight)
		return;
	const WolfCel& cel = pose()[0];
	if (!sweep.homing && sweep.shotKind != SHOT_NONE && sweep.shotKind != SHOT_SWAMP_SHIELD)
	{
		const auto& guard = wolfGuardBox[0];
		const float bx = worldX(cel) + guard.x, by = worldY(cel) + guard.y;
		sweep.test(bx - guard.halfW, by - guard.halfH, bx + guard.halfW, by + guard.halfH,
		           BUSTER_SIGMAWOLF_BOSS, 1, true);
	}
	const auto& head = wolfHeadBox[0];
	const float x = worldX(cel) + head.x, y = worldY(cel) + head.y;
	const float dy = sweep.homing ? 0.0f : std::max(0.0f, std::fabs(sweep.y - y) - sweep.halfH);
	if (dy >= head.halfH)
		return;
	const float w = head.halfW * std::sqrt(1.0f - dy * dy / (head.halfH * head.halfH));
	sweep.testBoss(x - w, y - head.halfH, x + w, y + head.halfH, BUSTER_SIGMAWOLF_BOSS, 0, false, sweep.saber && s.invuln > 0);
}

int hp(int) { return s.phase == Phase::Fight ? s.hp : 0; }

int shotDamage(int, const PlayerShot& shot)
{
	switch (shot.kind)
	{
		case SHOT_HADOUKEN: return 64;
		case SHOT_NONE: return 4; // Contact sweep from a punch or kick.
		case SHOT_CHARGE2: return 4;
		case SHOT_CHARGE_BEAM: return 5;
		case SHOT_SWAMP:
		case SHOT_SWAMP_SHIELD: return 6;
		default: return 0;
	}
}

void hit(int, int damage, WeaponId weapon)
{
	if (s.phase != Phase::Fight || (s.invuln && !weaponsSaberFollowup()) || damage <= 0)
		return;
	s.hp = std::max(0, s.hp - damage);
	for (int i = 0; i < s.shownHp; ++i)
		s.hudStarts[i] = s.hpTick;
	s.invuln = wolf_damageTimer;
	s.weak = weapon == WEAPON_SWAMP;
	cameraShakeAt(2.0f, wolfSpawnX, wolfSpawnY, true);
	if (s.hp == 0)
	{
		achievementsCheckSigmaFlawless();
		s.phase = Phase::Death;
		begin(Dying);
		s.windup = 0;
		updatePlatforms(nullptr);
		defeatEnemies();
		audioSetBgm(-1);
		bossDeathStart(wolfSpawnX, wolfSpawnY, wolf_dyingTimer, 0, true, false, false, false, &DEATH_PRESENTATION);
	}
	else
		audioPlaySfx(SFX_ENEMY_HIT);
}

} // namespace sigma4::wolf

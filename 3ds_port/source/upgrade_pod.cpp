#include <citro2d.h>
#include <math.h>

#include "achievements.h"
#include "audio.h"
#include "audio_manifest.h"
#include "camera.h"
#include "collision_rect.h"
#include "dialog.h"
#include "enemy_common.h"
#include "game_state.h"
#include "tex_loader.h"
#include "upgrade_pod.h"
#include "upgrade_pod_data.h"
#include "weapons.h"

namespace {

enum class Phase { Idle, Opening, Intro, Dialogue, HologramExit, Unavailable, Ready, Installing, Victory, Demo, Complete };

constexpr int HOLOGRAM_EXIT_TICKS = 90;  // restartLevelMusicTimer, 1.5 s
constexpr int CAPSULE_MUSIC_DELAY_TICKS = 54;  // musicTimer, 0.9 s
constexpr int MUSIC_FADE_TICKS = 270;  // SoundManager.fade_out_duration_fast, 4.5 s
constexpr float MUSIC_FADE_DB = 73.5f;  // Default Music bus level (-6.5 dB) to -80 dB.
constexpr int BEAM_HOLD_TICKS = 4 * 60;
constexpr int BEAM_END_TICKS = 5 * 60;
constexpr int BOLT_TICK = 168;
constexpr int UPGRADE_LAST_FRAME = 13;
constexpr int VICTORY_SOUND_FRAME = 2;
constexpr int VICTORY_LAST_FRAME = 6;

// Relative to the root in upgrade_pod.tscn, before the instance's horizontal flip.
constexpr float BODY_Y = -48.0f;
constexpr float TOP_Y = BODY_Y - 3.0f;
constexpr float CAIN_Y = BODY_Y + 12.0f;
constexpr float BOLT_Y = BODY_Y - 98.0f;
constexpr collision::Rect APPROACH = { -116.0f, -89.0f, -25.5f, 0.0f };
constexpr collision::Rect ENTRY = { -4.0f, -20.9063f, 4.0f, -14.9063f };
constexpr collision::Rect PEDESTAL = { -23.25f, -16.0f, 22.25f, -0.5f };
constexpr collision::Rect CANOPY = { -23.0f, -89.615238f, 23.0f, -73.330082f };
constexpr collision::Rect NOTIFIER = { -40.0f, -110.0f, 37.0f, 22.0f };

const UpgradePodDef* s_def;
C3D_Tex s_texture;
Tex3DS_SubTexture s_sub[sizeof(POD_RECTS) / sizeof(POD_RECTS[0])];
Phase s_phase;
int s_ticks;
int s_capsuleMusicDelay;
int s_previousBgm;
bool s_active, s_introSeen, s_affordable, s_cainVisible, s_lightningVisible, s_paymentPending, s_victorySound;
bool s_freeInstall;
const char* s_demoPose;
SpriteAnim s_body, s_top, s_cain, s_lightning, s_beam;

void enterPhase(Phase phase)
{
	s_phase = phase;
	s_ticks = 0;
}

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, POD_ANIMS, POD_STEPS);
}

bool isInstalled()
{
	return (gameState.upgradesUnlocked & s_def->upgrade) != 0;
}

void refundPendingPurchase()
{
	if (s_paymentPending)
	{
		gameState.chipsSpent -= s_def->cost;
		s_paymentPending = false;
	}
}

collision::Rect worldRect(const collision::Rect& rect)
{
	const float x = s_def->x, y = s_def->y;
	const float left = s_def->mirrored ? -rect.right : rect.left;
	const float right = s_def->mirrored ? -rect.left : rect.right;
	return { x + left, y + rect.top, x + right, y + rect.bottom };
}

bool podOnScreen()
{
	return collision::overlap(worldRect(NOTIFIER), {
		(float)cameraLeft(), (float)cameraTop(), (float)cameraRight(), (float)cameraBottom()
	});
}

void fadeMusic(int elapsedTicks)
{
	audioSetBgmGain(powf(10.0f, -MUSIC_FADE_DB * elapsedTicks / (20.0f * MUSIC_FADE_TICKS)));
}

void finishPodMusic(bool keepStageOpen)
{
	const int currentBgm = audioBgmTrack();
	if (currentBgm == CAPSULE_BGM_TRACK)
		audioSetBgm(keepStageOpen ? s_previousBgm : -1);
	else if (s_capsuleMusicDelay > 0 && currentBgm == s_previousBgm)
		audioSetBgmGain(1.0f);
	s_capsuleMusicDelay = 0;
}

void startInteraction()
{
	s_cainVisible = true;
	animPlay(s_body, POD_OPEN);
	animPlay(s_cain, POD_CAIN_APPEAR);
	audioStopLoops();
	weaponsCancelCharge();
	audioPlaySfx(SFX_UPGRADE_POD);
	s_previousBgm = audioBgmTrack();
	s_capsuleMusicDelay = CAPSULE_MUSIC_DELAY_TICKS;
	enterPhase(Phase::Opening);
}

void startUpgradeDialogue()
{
	s_affordable = gameStateChipsAvailable() >= s_def->cost;
	const UpgradePodDialog& text = s_affordable ? s_def->unlocked : s_def->locked;
	dialogStart(text.lines, text.count);
	enterPhase(Phase::Dialogue);
}

void updateCain()
{
	if (!s_cainVisible)
		return;
	if (s_cain.id == POD_CAIN_IDLE || s_cain.id == POD_CAIN_TALK)
		animPlay(s_cain, dialogSpeakerTalking(DLG_CAIN) ? POD_CAIN_TALK : POD_CAIN_IDLE);
	if (advance(s_cain))
	{
		if (s_cain.id == POD_CAIN_APPEAR)
			animPlay(s_cain, POD_CAIN_IDLE);
		else if (s_cain.id == POD_CAIN_DISAPPEAR)
			s_cainVisible = false;
	}
}

void startInstallation(Player& player)
{
	s_paymentPending = !gameState.debugAllChips && !s_freeInstall;
	if (s_paymentPending)
		gameState.chipsSpent += s_def->cost;
	player.x = s_def->x + s_def->installOffsetX;
	player.y = ceilf(s_def->y + PEDESTAL.top);
	player.vx = player.vy = 0.0f;
	player.dashing = player.dashJump = player.jumping = player.dashOffEdge = 0;
	player.dashTimer = player.dashAnimTimer = player.dashEndTimer = 0;
	player.shooting = player.shootTimer = player.jumpBuffer = player.landTimer = 0;
	player.state = PLAYER_IDLE;
	player.onGround = true;
	audioStopLoops();
	weaponsCancelCharge();
	animPlay(s_body, POD_UPGRADE);
	animPlay(s_beam, POD_BEAM);
	audioPlaySfx(SFX_UPGRADE_CAPSULE);
	enterPhase(Phase::Installing);
}

void updateInstallation(int playerFrame)
{
	advance(s_beam);
	if (s_ticks == BOLT_TICK)
	{
		gameState.upgradesUnlocked |= s_def->upgrade;
		achievementsCheckArmor();
		if (s_paymentPending && s_def->onPaidInstall)
			s_def->onPaidInstall();
		s_paymentPending = false;
		animPlay(s_lightning, POD_LIGHTNING);
		s_lightningVisible = true;
		audioPlaySfx(SFX_UPGRADE_BOLT);
	}
	if (s_ticks == BEAM_END_TICKS)
		animPlay(s_body, POD_COMPLETE);
	if (s_ticks > BOLT_TICK && playerFrame >= UPGRADE_LAST_FRAME)
	{
		s_victorySound = false;
		enterPhase(Phase::Victory);
	}
}

void updateVictory(int playerFrame)
{
	if (playerFrame >= VICTORY_SOUND_FRAME && !s_victorySound)
	{
		audioPlaySfx(SFX_MENU_CONFIRM);
		s_victorySound = true;
	}
	if (playerFrame >= VICTORY_LAST_FRAME)
		enterPhase(s_def->updateDemo ? Phase::Demo : Phase::Complete);
}

void drawAnim(const SpriteAnim& anim, float x, float y, UpgradePodShellDraw drawShell = nullptr)
{
	const PodStep& step = POD_STEPS[POD_ANIMS[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const Tex3DS_SubTexture& sub = s_sub[step.rect];
	const float facing = s_def->mirrored ? -1.0f : 1.0f;
	const C2D_DrawParams params = {
		{ roundf(x + step.centerX2 * 0.5f * facing), roundf(y + step.centerY2 * 0.5f),
		  facing * sub.width, (float)sub.height },
		{ sub.width * 0.5f, sub.height * 0.5f }, 0.0f, 0.0f
	};
	const C2D_Image image = { &s_texture, &sub };
	if (drawShell)
		drawShell(image, params, s_top.frame);
	else
		C2D_DrawImage(image, &params, nullptr);
}

} // namespace

bool upgradePodLoad(const UpgradePodDef& def)
{
	if (!texLoad("romfs:/upgrade_pod.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(POD_RECTS) / sizeof(POD_RECTS[0]); ++i)
	{
		const PodRect& r = POD_RECTS[i];
		s_sub[i] = {
			(u16)r.w, (u16)r.h,
			(float)r.x / POD_ATLAS_WIDTH, 1.0f - (float)r.y / POD_ATLAS_HEIGHT,
			(float)(r.x + r.w) / POD_ATLAS_WIDTH, 1.0f - (float)(r.y + r.h) / POD_ATLAS_HEIGHT
		};
	}
	s_def = &def;
	s_active = true;
	s_freeInstall = false;
	s_introSeen = false;
	upgradePodReset();
	return true;
}

void upgradePodSetActive(bool active, bool freeInstall)
{
	s_active = active;
	s_freeInstall = freeInstall;
}

bool upgradePodActive()
{
	return s_def && s_active;
}

void upgradePodExit()
{
	if (s_def)
	{
		finishPodMusic(false);
		refundPendingPurchase();
		C3D_TexDelete(&s_texture);
	}
	s_def = nullptr;
	s_active = false;
}

void upgradePodReset()
{
	if (!s_def)
		return;
	finishPodMusic(true);
	refundPendingPurchase();
	const bool complete = isInstalled();
	enterPhase(complete ? Phase::Complete : Phase::Idle);
	s_cainVisible = s_lightningVisible = false;
	s_demoPose = nullptr;
	s_body = { complete ? POD_COMPLETE : POD_IDLE, 0, 0 };
	s_top = { POD_TOP, 0, 0 };
	s_cain = s_lightning = s_beam = { -1, 0, 0 };
}

bool upgradePodUpdate(Player& player, bool canTrigger, int playerFrame)
{
	if (!s_def || !s_active)
		return false;
	if (s_capsuleMusicDelay > 0)
	{
		if (audioBgmTrack() != s_previousBgm)
			s_capsuleMusicDelay = 0;
		else if (--s_capsuleMusicDelay == 0)
			audioSetBgm(CAPSULE_BGM_TRACK);
		else
			fadeMusic(CAPSULE_MUSIC_DELAY_TICKS - s_capsuleMusicDelay);
	}
	const bool bodyDone = advance(s_body);
	advance(s_top);
	updateCain();
	if (s_lightningVisible && advance(s_lightning))
		s_lightningVisible = false;
	if (s_phase == Phase::HologramExit || s_phase == Phase::Installing)
		++s_ticks;

	switch (s_phase)
	{
		case Phase::Idle:
			if (!canTrigger || !collision::overlap(collision::playerRect(player), worldRect(APPROACH)))
				return false;
			startInteraction();
			break;
		case Phase::Opening:
			if (bodyDone)
			{
				if (!s_introSeen && !gameState.upgradesUnlocked && s_def->intro.count > 0)
				{
					dialogStart(s_def->intro.lines, s_def->intro.count);
					enterPhase(Phase::Intro);
				}
				else
					startUpgradeDialogue();
			}
			break;
		case Phase::Intro:
			if (dialogFinished())
			{
				s_introSeen = true;
				startUpgradeDialogue();
			}
			break;
		case Phase::Dialogue:
			if (dialogFinished())
			{
				if (s_capsuleMusicDelay > 0)
					finishPodMusic(true);
				animPlay(s_cain, POD_CAIN_DISAPPEAR);
				enterPhase(Phase::HologramExit);
			}
			break;
		case Phase::HologramExit:
			if (s_ticks >= HOLOGRAM_EXIT_TICKS)
			{
				finishPodMusic(true);
				enterPhase(s_affordable ? Phase::Ready : Phase::Unavailable);
			}
			else if (audioBgmTrack() == CAPSULE_BGM_TRACK)
				fadeMusic(s_ticks);
			break;
		case Phase::Unavailable:
			if (gameState.debugAllChips || !podOnScreen())
			{
				animPlay(s_body, POD_IDLE);
				enterPhase(Phase::Idle);
			}
			return false;
		case Phase::Ready:
			if (!canTrigger || !collision::overlap(collision::playerRect(player), worldRect(ENTRY)))
				return false;
			if (gameStateChipsAvailable() >= s_def->cost)
				startInstallation(player);
			else
				startInteraction();
			break;
		case Phase::Installing: updateInstallation(playerFrame); break;
		case Phase::Victory: updateVictory(playerFrame); break;
		case Phase::Demo:
			if (s_def->updateDemo(player, s_ticks++, s_demoPose))
			{
				if (s_def->upgrade == UPGRADE_HADOUKEN)
					achievementsUnlock(AchievementId::Hadouken);
				enterPhase(Phase::Complete);
			}
			break;
		case Phase::Complete: return false;
	}
	return true;
}

const char* upgradePodPlayerAnim()
{
	if (!s_def || !s_active)
		return nullptr;
	switch (s_phase)
	{
		case Phase::Installing: return isInstalled() ? s_def->installedAnim : s_def->installingAnim;
		case Phase::Victory: return "bossDefeated";
		case Phase::Demo: return s_demoPose ? s_demoPose : "idle";
		default: return nullptr;
	}
}

bool upgradePodSolids(collision::Rect (&rects)[UPGRADE_POD_SOLID_COUNT])
{
	if (!s_def || !s_active)
		return false;
	rects[0] = worldRect(PEDESTAL);
	rects[1] = worldRect(CANOPY);
	return true;
}

void upgradePodDraw(float ox, float oy, UpgradePodShellDraw drawShell)
{
	if (!s_def || !s_active)
		return;
	const float x = ox + s_def->x, y = oy + s_def->y;
	if (s_cainVisible)
		drawAnim(s_cain, x, y + CAIN_Y);
	drawAnim(s_body, x, y + BODY_Y, drawShell);
	if (s_phase != Phase::Installing && s_phase != Phase::Victory)
		drawAnim(s_top, x, y + TOP_Y, drawShell);
}

void upgradePodDrawEffects(float ox, float oy)
{
	if (!s_def || !s_active)
		return;
	const float x = ox + s_def->x, y = oy + s_def->y;
	if (s_phase == Phase::Installing && s_ticks < BEAM_END_TICKS)
	{
		// capsule_beam.gd falls 65 px from -70 at about 380 px/s.
		const int density = s_ticks < BEAM_HOLD_TICKS ? 10 : (BEAM_END_TICKS - s_ticks) / 6;
		for (int i = 0; i < density; ++i)
		{
			const int age = (s_ticks + i * 7) % 11;
			const int column = (i * 13 + ((s_ticks + i * 7) / 11) * 3) % 35 - 17;
			drawAnim(s_beam, x + column, y - 70.0f + age * (380.0f / 60.0f));
		}
	}
	if (s_lightningVisible)
		drawAnim(s_lightning, x, y + BOLT_Y);
}

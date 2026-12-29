#include "achievements.h"

#include <algorithm>
#include <cstring>

#include "audio.h"
#include "collision_rect.h"
#include "dialog.h"
#include "game_state.h"
#include "game_view.h"
#include "stage_manager.h"

namespace {

#include "achievements_data.h"

static_assert(ACHIEVEMENT_COUNT <= 32, "Achievement flags fit in the save word");
static_assert(sizeof(catalogue) / sizeof(*catalogue) == ACHIEVEMENT_COUNT, "Each achievement has catalogue text");

constexpr uint32_t bit(AchievementId id) { return 1u << unsigned(id); }
constexpr uint32_t RANK_MASK = (bit(AchievementId::RankSigma3) << 1) - bit(AchievementId::RankIntro);
constexpr AchievementId STAGE_RANKS[] = {
	AchievementId::RankIntro, AchievementId::RankFire, AchievementId::RankSwamp,
	AchievementId::RankSnow, AchievementId::RankDesert, AchievementId::RankTrain,
	AchievementId::RankAir, AchievementId::RankWater, AchievementId::RankSpace,
	AchievementId::RankSigma1, AchievementId::RankSigma2, AchievementId::RankSigma3
};
static_assert(sizeof(STAGE_RANKS) / sizeof(*STAGE_RANKS) == STAGE_SIGMA4, "Each results stage has an S-rank achievement");

struct PopupCaption { int showStart, showEnd, hideStart, hideEnd; };
struct PopupFrame { int tick, frame; };
#include "achievement_popup_data.h"

constexpr int SAVE_RETRY_TICKS = 300;
uint32_t s_unlocked;
AchievementId s_queue[ACHIEVEMENT_COUNT];
int s_next, s_end, s_popupAge, s_retry;
int s_sigmaStartDamage = -1;
int s_sigmaStartRetries;

int visibleCharacters(const char* text, const PopupCaption& caption)
{
	const int length = dialogLabelLength(text);
	if (s_popupAge >= caption.hideStart)
		return length * std::max(0, caption.hideEnd - s_popupAge) / (caption.hideEnd - caption.hideStart);
	if (s_popupAge >= caption.showEnd)
		return length;
	return length * std::max(0, s_popupAge - caption.showStart) / (caption.showEnd - caption.showStart);
}

} // namespace

void achievementsLoad()
{
	s_unlocked = gameStateLoadAchievements();
}

const AchievementInfo& achievementsInfo(AchievementId id) { return catalogue[unsigned(id)]; }

bool achievementsIsUnlocked(AchievementId id)
{
	return id < AchievementId::Count && (s_unlocked & bit(id));
}

void achievementsUnlock(AchievementId id)
{
	if (id >= AchievementId::Count || achievementsIsUnlocked(id))
		return;
	s_unlocked |= bit(id);
	// Each ID can appear in this queue once per process.
	s_queue[s_end++] = id;
	gameStateQueueAchievements(s_unlocked);
	s_retry = SAVE_RETRY_TICKS;
}

void achievementsUpdate(bool showPopup)
{
	if (s_retry > 0 && --s_retry == 0 && s_unlocked != gameStateSavedAchievements())
	{
		gameStateQueueAchievements(s_unlocked);
		s_retry = SAVE_RETRY_TICKS;
	}
	if (!showPopup || s_next == s_end)
		return;
	if (++s_popupAge == POPUP_SFX_TICK)
		audioPlaySfx(SFX_ACHIEVEMENT);
	if (s_popupAge == POPUP_TICKS)
	{
		++s_next;
		s_popupAge = 0;
	}
}

void achievementsDrawPopup()
{
	if (s_next == s_end || !s_popupAge)
		return;
	using namespace gameview;
	const int x = VIEW_X + POPUP_X;
	const int y = VIEW_Y + POPUP_Y;
	constexpr float z = 0.97f;
	int frame = 0;
	for (const auto& key : popupFrames)
	{
		if (key.tick > s_popupAge)
			break;
		frame = key.frame;
	}
	dialogDrawAchievementPanel(frame, x, y, z);
	const char* caption = locGet(LocKey::achievementUnlocked);
	dialogDrawLabel(caption, x + 56, y + 5, z, C2D_Color32(244, 251, 255, 255),
	                visibleCharacters(caption, popupTitle));
	const char* title = locGet(achievementsInfo(s_queue[s_next]).title);
	constexpr int captionWidth = 194;
	const bool wraps = dialogLabelWidth(title) > captionWidth;
	dialogDrawParagraph(title, x + 56, y + (wraps ? 17 : 19), captionWidth, 10, z,
	                    C2D_Color32(0, 177, 237, 255), false, visibleCharacters(title, popupName));
}

void achievementsCheckArmor()
{
	if (!achievementsIsUnlocked(AchievementId::FullArmor) && gameStateArmorAndTanksCollected())
		achievementsUnlock(AchievementId::FullArmor);
}

void achievementsAwardStageRank(StageId stage)
{
	if (stage < STAGE_INTRO || stage >= STAGE_SIGMA4)
		return;
	achievementsUnlock(STAGE_RANKS[stage]);
}

void achievementsCheckAllRanks()
{
	if ((s_unlocked & RANK_MASK) == RANK_MASK)
		achievementsUnlock(AchievementId::AllRanks);
}

void achievementsCheckExploration(StageId stage, const Player& player)
{
	const auto id = stage == STAGE_SNOW ? AchievementId::FrozenBike : AchievementId::HiddenTreasure;
	if ((stage != STAGE_SNOW && stage != STAGE_SIGMA2) || player.hp <= 0 || achievementsIsUnlocked(id))
		return;
	const auto& room = stage == STAGE_SNOW ? snowBikeArea : sigma2StashArea;
	constexpr float origin = PLAYER_GODOT_X_OFFSET;
	if (collision::playerBodyOverlaps(player, { room.left + origin, room.top, room.right + origin, room.bottom }))
		achievementsUnlock(id);
}

void achievementsBeginSigmaFight()
{
	const auto stats = gameStateStageStats();
	s_sigmaStartDamage = stats.damage;
	s_sigmaStartRetries = stats.retries;
}

void achievementsResetSigmaFight()
{
	s_sigmaStartDamage = -1;
}

void achievementsCheckSigmaFlawless()
{
	const auto stats = gameStateStageStats();
	if (stats.damage == s_sigmaStartDamage && stats.retries == s_sigmaStartRetries)
		achievementsUnlock(AchievementId::FlawlessVictory);
}

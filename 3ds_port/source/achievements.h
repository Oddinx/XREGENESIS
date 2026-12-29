#pragma once

#include <stdint.h>
#include "loc.h"

enum StageId : int;
struct Player;

// The index is also the on-disk bit. Append future IDs before Count.
enum class AchievementId : uint8_t
{
	IntroBoss, IntroVile, Sigma, FullArmor, Hadouken, MetallPunch, Untouchable, FrozenBike,
	Perfection, FlawlessVictory, Ricochet, Purist, Collector, HiddenTreasure,
	RankIntro, RankAir, RankFire, RankTrain, RankWater, RankSnow, RankDesert, RankSpace,
	RankSwamp, RankSigma1, RankSigma2, RankSigma3, AllRanks,
	GbdDefeated, // The optional GBD encounter beyond the Frozen Ruins portal is not ported.
	Count
};

constexpr int ACHIEVEMENT_COUNT = int(AchievementId::Count);

struct AchievementInfo { const char* id; LocKey title, description; };

void achievementsLoad();
const AchievementInfo& achievementsInfo(AchievementId id);
bool achievementsIsUnlocked(AchievementId id);
void achievementsUnlock(AchievementId id);
void achievementsUpdate(bool showPopup = true);
void achievementsDrawPopup();

void achievementsCheckArmor();
void achievementsAwardStageRank(StageId stage);
void achievementsCheckAllRanks();
void achievementsCheckExploration(StageId stage, const Player& player);
void achievementsBeginSigmaFight();
void achievementsResetSigmaFight();
void achievementsCheckSigmaFlawless();

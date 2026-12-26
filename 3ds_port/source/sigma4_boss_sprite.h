#pragma once

#include <citro2d.h>
#include "dialog.h"
#include "enemy_common.h"
#include "weapons.h"

namespace sigma4 {

struct BossRect { int x, y, w, h; };
struct BossStep { int rect, ticks, centerX2, centerY2; };
struct BossClip { int start, count, loop; };
struct BossPose { float x, y, offsetX, offsetY, scale; bool flip; };
constexpr int BOSS_ANIM_TICK = 10000;

struct BossAtlas
{
	C3D_Tex tex;
	Tex3DS_SubTexture* sub;
	const BossStep* steps;
	const BossClip* clips;
	const BossPose* poses;

	bool load(const char* path, const BossRect* rects, unsigned count);
	void release();
	C2D_Image image(int rect) const { return { const_cast<C3D_Tex*>(&tex), sub + rect }; }
	int step(const SpriteAnim& anim) const { return clips[anim.id].start + anim.frame; }
	bool advance(SpriteAnim& anim) const { return animAdvance(anim, clips, steps, BOSS_ANIM_TICK); }
	void draw(const SpriteAnim& anim, float x, float y, bool flip = false, float angle = 0.0f,
	          const C2D_ImageTint* tint = nullptr, const int* alt = nullptr, float depth = 0.1f) const;
};

struct BossBody
{
	float x, y, vx, vy;
	bool grounded;
};

bool bossMove(BossBody& body, float dt, float halfW, float top, float feet);
bool bossWall(const BossBody& body, int dir, int distance, int offsetY = 0);
bool bossAttachWall(BossBody& body, int dir, int reach, float halfW, float top, float feet);
void submitBossLight(float x, float y, float scale, float red, float green, float blue, unsigned mask);
float bossRandom(float low, float high);
float sigmaExplosionGain(int variant, float distance);
float sigmaExplosionGain(int variant, float x, float y);
void playSigmaExplosionSound(int variant, float gain);
int bossPick(int count);
bool bossHurtPlayer(Player& player, float x, float y, float halfW, float halfH, int damage);
int bossShotDamage(const PlayerShot& shot, WeaponId weakness);
void drawBossBody(const BossAtlas& atlas, const SpriteAnim& anim, const BossBody& body, float ox, float oy,
                  bool flip, float angle, float selfEnergy, int invuln, int duration, bool weak,
                  const int* alt = nullptr, float depth = 0.1f);
void drawBossPart(const BossAtlas& atlas, int rect, float x, float y, float depth = 0.1f);

} // namespace sigma4

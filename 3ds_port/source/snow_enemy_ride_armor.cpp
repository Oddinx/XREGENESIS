/* Ride Armor #37 parked in its sittingEmpty pose.  Boarding needs player.cpp hooks and is
 * not part of this phase, so it is a prop: it draws, takes no damage and gives none. */
#include "snow_enemy_internal.h"

namespace snow { namespace enemies {

const EnemyDef RIDE_ARMOR_DEF = {
	.hp = 1, .contactDamage = 0,
	.init = [](Enemy& e, const Player&) { animPlay(e.anim, RIDE_ARMOR_PARKED); },
	.update = [](Enemy& e, const Player&, float) { advance(e.anim); },
	.hurtBox = hiddenBox,
	.debris = [](const Enemy&) {},
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x + 25.0f, c.y - 32.0f, false, c.tint); },
	.drawMargin = 64.0f, .fixedFacing = true, .noDrop = true,
};

} }

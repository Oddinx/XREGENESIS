/* Armor switcher for X on the Nintendo 3DS.
 *
 * Compiled with the game core (see tools/build_flow_3ds.py) because it
 * reads and writes the engine state directly.
 *
 *   engine_obj.armor_parts  bit 0 arms, 1 legs, 2 body (Buster part), 3 head
 *   engine_obj.arm_type     0 stock Buster, 1 / 2 Fourth Armor Buster parts
 *   engine_obj.unk37        Ultimate Armor flag (Character Select code)
 *   g_Player.armor_parts / arm_type  live copies the sprites and shots read
 *
 * The player's own equipment is remembered the first time the switcher sees
 * it. A pick up of a new armor part while another look is active is noticed
 * and adopted as the new real equipment.
 */
#include "common.h"

extern void player_set_palette(struct PlayerObj* self, s32 palette);
extern void player_reset_palette(struct PlayerObj* self);
extern int x4_flow_swap_player(int ultimate);

enum { LOOK_NORMAL = 0, LOOK_PARTS = 1, LOOK_ULTIMATE = 2 };

static int tracking;
static int owned_parts, owned_arm, owned_ultimate;
static int applied, applied_parts, applied_arm, applied_ultimate;

static int available(void)
{
	return engine_obj.state == 6 && engine_obj.cur_character == 0 && g_Player.active &&
	       ((u8)g_Player.hp & 127) && !g_Player.input_locked && !g_Player.is_clone &&
	       !g_Player.ride_state && !g_Player.nova_strike_active && !engine_obj.gameplay_locked;
}

static void follow(void)
{
	int parts = (u8)engine_obj.armor_parts, arm = (u8)engine_obj.arm_type, ult = engine_obj.unk37 != 0;
	if (!tracking || !applied || parts != applied_parts || arm != applied_arm || ult != applied_ultimate)
	{
		owned_parts = parts;
		owned_arm = arm;
		owned_ultimate = ult;
		applied = 0;
		tracking = 1;
	}
}

/* -1: not available, otherwise the look that is on screen:
 * 0 normal, 1 Fourth Armor, 2 Ultimate, 3 Zero, 4 Black Zero. */
int x4_3ds_armor_state(void)
{
	if (engine_obj.state != 6 || !g_Player.active) return -1;
	if (engine_obj.cur_character != 0) return engine_obj.unk37 ? 4 : 3;
	follow();
	if (engine_obj.unk37) return LOOK_ULTIMATE;
	return (u8)engine_obj.armor_parts ? LOOK_PARTS : LOOK_NORMAL;
}

int x4_3ds_armor_parts(void) { return (u8)engine_obj.armor_parts & 15; }

int x4_3ds_armor_cycle(void)
{
	if (engine_obj.state == 6 && engine_obj.cur_character != 0 && g_Player.active &&
	    ((u8)g_Player.hp & 127) && !g_Player.input_locked && !g_Player.is_clone && !engine_obj.gameplay_locked)
	{
		/* Black Zero is the same flag as X's Ultimate Armor, which selects
		 * palette bank 0xD in player_reset_palette. */
		engine_obj.unk37 = engine_obj.unk37 ? 0 : 1;
		player_set_palette(&g_Player, engine_obj.unk37 ? 0xD : 0);
		return engine_obj.unk37 ? 4 : 3;
	}
	if (!available()) return -1;
	follow();
	const int full = (owned_parts & 15) == 15;
	int look = engine_obj.unk37 ? LOOK_ULTIMATE : ((u8)engine_obj.armor_parts ? LOOK_PARTS : LOOK_NORMAL);
	int next = look;
	for (int n = 0; n < 3; ++n)
	{
		next = (next + 1) % 3;
		if (next == LOOK_NORMAL) break;
		if (next == LOOK_PARTS && owned_parts != 0) break;
		if (next == LOOK_ULTIMATE && (owned_ultimate || full)) break;
	}
	int parts, arm, ult;
	if (next == LOOK_NORMAL) { parts = 0; arm = 0; ult = 0; }
	else if (next == LOOK_ULTIMATE) { parts = 0xF; arm = owned_arm ? owned_arm : 2; ult = 1; }
	else if (owned_parts == 0 && owned_ultimate) { parts = 0xF; arm = 2; ult = 0; }
	else { parts = owned_parts; arm = owned_arm; ult = 0; }

	if ((engine_obj.unk37 != 0) != ult) x4_flow_swap_player(ult);
	engine_obj.armor_parts = (s8)parts;
	engine_obj.arm_type = (s8)arm;
	engine_obj.unk37 = (s8)ult;
	g_Player.armor_parts = (s8)parts;
	g_Player.arm_type = (s8)arm;
	player_reset_palette(&g_Player);
	applied = 1;
	applied_parts = parts;
	applied_arm = arm;
	applied_ultimate = ult;
	return next;
}

/* Debug tab: stage, position, armor flags. out: x, y, armor_parts, arm_type, unk37 */
void x4_3ds_debug_info(int out[5])
{
	out[0] = g_Player.x_pos.i.hi;
	out[1] = g_Player.y_pos.i.hi;
	out[2] = (u8)engine_obj.armor_parts;
	out[3] = (u8)engine_obj.arm_type;
	out[4] = engine_obj.unk37 != 0;
}

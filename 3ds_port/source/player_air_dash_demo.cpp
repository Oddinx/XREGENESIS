#include "player.h"
#include "vfx.h"

bool playerAirDashPodDemo(Player& player, int ticks, const char*& pose)
{
	// upgrade_demos.gd: run left 75 px, jump 25 px and dash another 65 px.
	constexpr float STEP = 1.0f / 60.0f;
	constexpr float RUN_DISTANCE = 75.0f, JUMP_HEIGHT = 25.0f, DASH_DISTANCE = 65.0f;
	enum class Phase { Run, Jump, Dash, Land };
	static Phase phase;
	static float originX, originY;
	if (ticks == 0)
	{
		originX = player.x;
		phase = Phase::Run;
	}
	vfxUpdate(STEP);
	PlayerInput input = {};
	switch (phase)
	{
		case Phase::Run:
			if (player.x > originX - RUN_DISTANCE)
				input.left = 1;
			else
			{
				originY = player.y;
				input.jumpPressed = input.jumpHeld = 1;
				phase = Phase::Jump;
			}
			break;
		case Phase::Jump:
			if (player.y > originY - JUMP_HEIGHT && player.vy < 0.0f)
				input.jumpHeld = 1;
			else
			{
				originX = player.x;
				input.dashPressed = input.dashHeld = 1;
				phase = Phase::Dash;
			}
			break;
		case Phase::Dash:
			input.dashHeld = player.dashing && player.x > originX - DASH_DISTANCE;
			if (!input.dashHeld)
				phase = Phase::Land;
			break;
		case Phase::Land: break;
	}
	playerUpdate(&player, &input, STEP, false);
	pose = playerAnimationName(&player);
	return (phase == Phase::Land && player.onGround) || ticks >= 150;
}

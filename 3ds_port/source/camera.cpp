/* The camera of the stage: the piece of the world that is on the screen.
 *
 * See camera.h for the rules.  They come from the camera script of the
 * original game, Regenesisresources/scripts/Player/camera.gd.
 */
#include <math.h>
#include <stdint.h>

#include "camera.h"
#include "player.h"
#include "stage.h"

/* The camera of the game. */
static Camera s_camera;
static WorldRect s_stageBounds;
static const CameraZone* s_zones;
static int s_zoneCount;
static const CameraZone* s_activeZone;
static const CameraZone* s_encounterZone;
static const CameraZone* s_bridgeZone;
static const CameraZone* s_cameFromZone;
static constexpr float ZONE_FOLLOW_SLOW = 0.4f;
static float s_shake;
static bool s_verticalShake;
static int s_shakeX, s_shakeY;
static uint32_t s_shakeRandom = 0x5726EF14u;

void cameraSetZones(const CameraZone* zones, int count)
{
	s_zones = zones;
	s_zoneCount = count;
	s_activeZone = nullptr;
}

void cameraSetEncounterZone(const CameraZone* zone, int replacedZone)
{
	s_bridgeZone = replacedZone >= 0 && replacedZone < s_zoneCount ? &s_zones[replacedZone] : nullptr;
	if (s_encounterZone && s_activeZone == s_encounterZone)
		s_activeZone = s_bridgeZone;
	s_encounterZone = zone;
}

void cameraShake(float strength)
{
	if (strength > s_shake)
	{
		s_shake = strength;
		s_verticalShake = false;
	}
}

void cameraShakeAt(float strength, float worldX, float worldY, bool verticalOnly)
{
	if (strength > s_shake && worldX >= cameraLeft() && worldX < cameraRight() &&
	    worldY >= cameraTop() && worldY < cameraBottom())
	{
		s_shake = strength;
		s_verticalShake = verticalOnly;
	}
}

static int shakeOffset()
{
	s_shakeRandom = s_shakeRandom * 1664525u + 1013904223u;
	return (int)roundf(s_shake * (2.0f * (s_shakeRandom >> 16) / 65535.0f - 1.0f));
}

static void updateZone(float gx, float y)
{
	if (s_encounterZone && (s_activeZone == s_encounterZone ||
	    s_encounterZone->activation.contains(gx, y)))
	{
		s_activeZone = s_encounterZone;
		return;
	}

	/* Match Godot's scene order at overlapping entrances. */
	for (int i = 0; i < s_zoneCount; ++i)
	{
		const CameraZone* zone = &s_zones[i];
		if ((!s_encounterZone || zone != s_bridgeZone) && zone->activation.contains(gx, y))
		{
			// Overlapping entrances must not flip-flop: stay put until X leaves the current zone.
			if (zone == s_cameFromZone && s_activeZone && s_activeZone != zone &&
			    s_activeZone->activation.contains(gx, y))
				return;
			if (zone != s_activeZone)
				s_cameFromZone = s_activeZone;
			s_activeZone = zone;
			return;
		}
	}
	/* Preserve the last room limits between activation areas. */
}

/* Keep a number between the two borders. */
static float clampf(float value, float low, float high)
{
	if (value < low)
		return low;
	if (value > high)
		return high;
	return value;
}

/* Move a number towards another one, but never further than the distance
 * that is given. */
static float moveTowards(float value, float target, float distance)
{
	if (value < target)
	{
		value += distance;
		if (value > target)
			value = target;
	}
	else if (value > target)
	{
		value -= distance;
		if (value < target)
			value = target;
	}
	return value;
}

/* The place the camera may not leave, so that the picture stays inside the
 * stage. */
static void cameraLimits(float* minX, float* maxX, float* minY, float* maxY)
{
	const WorldRect& zone = s_activeZone ? s_activeZone->limits : s_stageBounds;

	*minX = zone.left + CAMERA_WIDTH * 0.5f;
	*maxX = zone.right - CAMERA_WIDTH * 0.5f;
	if (*minX > *maxX)
	{
		*minX = (zone.left + zone.right) * 0.5f;
		*maxX = *minX;
	}

	*minY = zone.top + CAMERA_HEIGHT * 0.5f;
	*maxY = zone.bottom - CAMERA_HEIGHT * 0.5f;
	if (*minY > *maxY)
	{
		// A zone shorter than the view keeps the floor at the bottom edge.
		*maxY = zone.bottom + 6.0f - CAMERA_HEIGHT * 0.5f; // floor tiles end 6 px below the limit
		*minY = *maxY;
	}
}

// Godot's _keep_player_on_screen: pull the camera just enough to keep X inside
// EDGE_MARGIN without ever overshooting past the clamped destination.
static float keepOnScreenTowardTarget(float cam, float player, float target, float margin)
{
	if (player - cam > margin)
		return fminf(player - margin, fmaxf(target, cam));
	if (cam - player > margin)
		return fmaxf(player + margin, fminf(target, cam));
	return cam;
}

Camera* cameraGet(void)
{
	return &s_camera;
}

void cameraReset(float playerX, float playerY)
{
	const Stage* stage = stageGet();
	s_stageBounds = {
		(float)(stage->originX * STAGE_TILE_SIZE),
		(float)(stage->originY * STAGE_TILE_SIZE),
		(float)((stage->originX + stage->width) * STAGE_TILE_SIZE),
		(float)((stage->originY + stage->height) * STAGE_TILE_SIZE)
	};
	const float gx = playerX - PLAYER_GODOT_X_OFFSET;
	s_activeZone = nullptr;
	s_cameFromZone = nullptr;
	updateZone(gx, playerY);

	float minX, maxX, minY, maxY;

	cameraLimits(&minX, &maxX, &minY, &maxY);

	s_camera.x = clampf(gx + 20.0f, minX, maxX);
	s_camera.y = clampf(playerY + CAMERA_VERTICAL_OFFSET, minY, maxY);
	s_camera.vSpeed = 0.0f;
	s_shake = 0.0f;
	s_verticalShake = false;
	s_shakeX = s_shakeY = 0;
}

void cameraUpdate(float playerX, float playerY, float dt)
{
	float minX, maxX, minY, maxY;
	const float gx = playerX - PLAYER_GODOT_X_OFFSET;

	// Match Godot camera.gd line-for-line: zone transitions always pan smoothly
	// while _keep_player_on_screen keeps X inside EDGE_MARGIN every frame.
	updateZone(gx, playerY);
	cameraLimits(&minX, &maxX, &minY, &maxY);
	const bool encounterLocked = s_encounterZone && s_activeZone == s_encounterZone;

	// Godot: target_x = clamp(player.global_position.x + 20, min_x, max_x).
	const float targetX = encounterLocked ? minX : clampf(gx + 20.0f, minX, maxX);
	const bool horizLimitPull = s_camera.x < minX || s_camera.x > maxX;
	const float horizSpeed = horizLimitPull ? CAMERA_FOLLOW_SPEED * ZONE_FOLLOW_SLOW : CAMERA_FOLLOW_SPEED;
	float newX = moveTowards(s_camera.x, targetX, horizSpeed * dt);
	if (!encounterLocked)
		newX = keepOnScreenTowardTarget(newX, gx, targetX, CAMERA_WIDTH * 0.5f - CAMERA_EDGE_MARGIN_X);

	/* The camera follows X up and down only when he leaves the dead zone,
	 * so that the picture does not shake while he walks. */
	const float playerYOffset = playerY + CAMERA_VERTICAL_OFFSET;
	const float deadTop = s_camera.y - CAMERA_VERTICAL_DEADZONE;
	const float deadBottom = s_camera.y + CAMERA_VERTICAL_DEADZONE;

	float targetY = s_camera.y;
	if (playerYOffset < deadTop)
		targetY = playerYOffset + CAMERA_VERTICAL_DEADZONE;
	else if (playerYOffset > deadBottom)
		targetY = playerYOffset - CAMERA_VERTICAL_DEADZONE;
	targetY = clampf(targetY, minY, maxY);

	/* When the camera is held back by the border of the stage it runs more
	 * slowly, the same way the camera of the original game does. */
	const bool atLimit = targetY <= minY || targetY >= maxY;
	const float speedY = atLimit ? CAMERA_FOLLOW_SPEED * ZONE_FOLLOW_SLOW : CAMERA_FOLLOW_SPEED;
	s_camera.vSpeed += (speedY - s_camera.vSpeed) * (1.0f - expf(-8.0f * dt));

	const float previousY = s_camera.y;
	float newY = moveTowards(previousY, targetY, s_camera.vSpeed * dt);
	newY = keepOnScreenTowardTarget(newY, playerY, targetY, CAMERA_HEIGHT * 0.5f - CAMERA_EDGE_MARGIN_Y);
	if (dt > 0.0f)
		s_camera.vSpeed = fmaxf(s_camera.vSpeed, fabsf(newY - previousY) / dt);

	s_camera.x = newX;
	s_camera.y = newY;

	if (s_shake >= 0.5f)
	{
		s_shake *= 1.0f / (1.0f + 4.0f * dt);
		s_shakeX = s_verticalShake ? 0 : shakeOffset();
		s_shakeY = shakeOffset();
	}
	else
		s_shakeX = s_shakeY = 0;
}

int cameraLeft(void)
{
	return (int)floorf(s_camera.x - CAMERA_WIDTH * 0.5f) + s_shakeX;
}

int cameraTop(void)
{
	return (int)floorf(s_camera.y - CAMERA_HEIGHT * 0.5f) + s_shakeY;
}

int cameraRight(void)
{
	return cameraLeft() + CAMERA_WIDTH;
}

int cameraBottom(void)
{
	return cameraTop() + CAMERA_HEIGHT;
}

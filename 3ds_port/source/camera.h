/* The camera of the stage: the piece of the world that is on the screen.
 *
 * The camera follows X the way the camera of the original game does, see
 * Regenesisresources/scripts/Player/camera.gd:
 *
 *   * the camera runs to the right at the speed of the game and it stops
 *     when it reaches the border of the stage,
 *   * X is kept on the screen: the camera never lets him run out of the
 *     picture,
 *   * the camera only follows X up and down when he leaves a small dead
 *     zone, so that the picture does not shake while he walks.
 *
 * The camera holds the middle of the picture.  The edges of the picture are
 * whole pixels, so the tiles do not shake while the camera runs.
 */
#pragma once

/* The size of the picture of the game. */
#define CAMERA_WIDTH   384
#define CAMERA_HEIGHT  216

/* The speed with which the camera runs to the place of X. */
#define CAMERA_FOLLOW_SPEED 400.0f

/* The zone around the camera in which X does not move the camera up and
 * down. */
#define CAMERA_VERTICAL_DEADZONE 20.0f

/* The place of X in the picture of the camera: the camera looks a little
 * above his feet. */
#define CAMERA_VERTICAL_OFFSET (-30.0f)

/* The distance between X and the border of the picture that the camera
 * allows. */
#define CAMERA_EDGE_MARGIN_X 64.0f
#define CAMERA_EDGE_MARGIN_Y 40.0f

typedef struct
{
	/* The middle of the picture in the world. */
	float x;
	float y;
	/* The speed of the vertical move, it runs on smoothly. */
	float vSpeed;
} Camera;

struct WorldRect
{
	float left, top, right, bottom;

	bool contains(float x, float y) const
	{
		return x >= left && x < right && y >= top && y < bottom;
	}
};

struct CameraZone
{
	WorldRect activation;
	WorldRect limits;
};

/* The camera of the game. */
Camera* cameraGet(void);

/* The stage owns this table for the duration of play. */
void cameraSetZones(const CameraZone* zones, int count);
/* A null encounter restores the normal zone while retaining its bridge framing rules. */
void cameraSetEncounterZone(const CameraZone* zone, int replacedZone);
void cameraShake(float strength);
void cameraShakeAt(float strength, float worldX, float worldY, bool verticalOnly = false);

/* Put the camera on X. */
void cameraReset(float playerX, float playerY);

/* Let the camera follow X by one step of the given length. */
void cameraUpdate(float playerX, float playerY, float dt);

/* The edges of the picture in the world, in whole pixels. */
int cameraLeft(void);
int cameraTop(void);
int cameraRight(void);
int cameraBottom(void);

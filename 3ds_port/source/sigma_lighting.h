#pragma once

namespace sigmaLighting {

// Old 3DS output calibration established for Sigma Fortress 1.
// Apply after the Godot ambient and local light contributions are combined.
constexpr float DISPLAY_GAIN = 0.82f;
constexpr float TERRAIN_POINT_GAIN = 0.88f;

// player_zero.tscn: PlayerSprite y = -38, SelfLight y = 12, BackLight y = 13.
constexpr float ZERO_SELF_LIGHT_Y = -38.0f + 12.0f;
constexpr float ZERO_BACK_LIGHT_Y = -38.0f + 13.0f;

}

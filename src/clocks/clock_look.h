#pragma once
// How the animated clocks move and look. These were settings of the portal, 54 of them, and stood at these values; the owner took
// them out of it on 2026-12-28. Constants: the compiler drops the branches they do not choose. The colours are still settings.
#include <stdint.h>

namespace look {
static constexpr uint8_t tronBikeStyle = 0;   // 0=Motorcycle profile, 1=Light cycle top view
static constexpr uint8_t marioBounceHeight = 35;   // Tenths (40 = 4.0)
static constexpr uint8_t marioBounceSpeed = 6;   // Tenths (6 = 0.6)
static constexpr bool marioSmoothAnimation = false;   // Enable 4-frame walk cycle (default: false = 2-frame)
static constexpr uint8_t marioWalkSpeed = 20;   // Tenths (20 = 2.0, 25 = 2.5 old/fast)
static constexpr bool marioIdleEncounters = false;   // Enable idle enemy encounters (default: false)
static constexpr uint8_t marioEncounterFreq = 1;   // 0=Rare(25-35s), 1=Normal(15-25s), 2=Frequent(8-15s)
static constexpr uint8_t marioEncounterSpeed = 1;   // 0=Slow, 1=Normal, 2=Fast (default: 1)
static constexpr uint8_t pongBallSpeed = 18;   // Fixed-point (16 = 1.0)
static constexpr uint8_t pongBounceStrength = 3;   // Tenths (3 = 0.3)
static constexpr uint8_t pongBounceDamping = 85;   // Hundredths (85 = 0.85)
static constexpr uint8_t pongPaddleWidth = 20;   // Pixels (20)
static constexpr bool pongHorizontalBounce = true;   // Enable horizontal digit bounce on side hits
static constexpr bool pongDigitShatter = true;   // Shatter/reassemble on digit change (off = blink only)
static constexpr uint8_t pacmanSpeed = 10;   // Tenths (10 = 1.0)
static constexpr uint8_t pacmanEatingSpeed = 20;   // Tenths (20 = 2.0)
static constexpr uint8_t pacmanMouthSpeed = 10;   // Mouth animation speed (10 = 100ms)
static constexpr uint8_t pacmanPelletCount = 8;   // Number of patrol pellets (0-20)
static constexpr bool pacmanPelletRandomSpacing = true;   // Random or even spacing
static constexpr bool pacmanBounceEnabled = true;   // Enable digit bounce on eat
static constexpr uint8_t spaceCharacterType = 1;   // 0=Invader, 1=Ship
static constexpr uint8_t spacePatrolSpeed = 5;   // Tenths (10 = 1.0)
static constexpr uint8_t spaceAttackSpeed = 25;   // Tenths (25 = 2.5)
static constexpr uint8_t spaceLaserSpeed = 40;   // Tenths (40 = 4.0)
static constexpr uint8_t spaceExplosionGravity = 5;   // Tenths (5 = 0.5)
static constexpr uint8_t snakeSpeed = 12;   // Step pace, tenths (higher = faster)
static constexpr uint8_t snakeLength = 8;   // Base body length in cells (4-12)
static constexpr bool snakeWallBorder = false;   // Draw Nokia-style arena frame
static constexpr bool snakeShowDate = false;   // Show date row (off = snake uses full screen)
static constexpr uint8_t tetrisFallSpeed = 12;   // Slab/dot drop accel, tenths (12 = 1.2)
static constexpr uint8_t tetrisBlockStyle = 0;   // 0=LCD grid (gaps), 1=Solid blocks
static constexpr bool tetrisIdleTumble = true;   // Show occasional tumbling piece when idle
static constexpr uint8_t tetrisAnimStyle = 1;   // 0=Drop-in slabs, 1=Falling dots build-up
static constexpr bool tetrisShowDate = true;   // Show the date row (off = cleaner screen)
static constexpr uint8_t tetrisDatePosition = 1;   // 0=Top, 1=Bottom
static constexpr uint8_t tetrisDotSpeed = 12;   // Falling-dot build speed, tenths (12 = 1.2)
static constexpr uint8_t tetrisDotOrder = 0;   // 0=Bottom-up, 1=Random
static constexpr bool tetrisDigitBounce = true;   // Bounce the new digit after it rebuilds
static constexpr bool tetrisSmoothGame = false;   // Block Game plays near-perfectly (smart piece pick, avoids holes)
static constexpr bool tetrisSmallClock = false;   // Small corner clock; frees the panel for a taller block-game well (auto-enables Block game)
static constexpr uint8_t tetrisSmallClockPos = 1;   // 0=Top-left, 1=Top-right
static constexpr uint8_t asteroidsShipSpeed = 12;   // Ship thrust/drift scale, tenths (12 = 1.2)
static constexpr uint8_t asteroidsRockCount = 2;   // Rocks kept in play (1-4)
static constexpr uint8_t asteroidsRockSpeed = 8;   // Rock drift speed, tenths (8 = 0.8)
static constexpr bool asteroidsShowDate = false;   // Show date row (off = centred clock)
static constexpr bool asteroidsTransparent = true;   // No mask behind digits, ship flies through (default: true)
static constexpr uint8_t dinoSpeed = 12;   // World scroll speed, tenths (12 = 1.2)
static constexpr uint8_t dinoCactusFreq = 1;   // 0=Rare, 1=Normal, 2=Frequent
static constexpr bool dinoShowClouds = true;   // Parallax clouds (default: true)
static constexpr bool dinoShowDate = false;   // Show date row (off = centred clock)
static constexpr uint8_t matrixRainSpeed = 12;   // Rain fall speed, tenths (12 = 1.2)
static constexpr uint8_t matrixRainDensity = 1;   // 0=Sparse, 1=Normal, 2=Dense
static constexpr bool matrixShowDate = false;   // Show date row (off = centred clock)
static constexpr bool matrixTransparent = false;   // No mask behind digits, rain falls through (default: false)
}  // namespace look

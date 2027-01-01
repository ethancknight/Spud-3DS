/* A stand-in for a fight: two players and a crowd that chases them. It only
   exists to see if two systems work out exactly the same thing. */
#ifndef WORLD_INCLUDED
#define WORLD_INCLUDED

#include "lockstep.h"

#define CROWD 300
#define WORLD_W 400
#define WORLD_H 240

typedef struct { float x, y, vx, vy; } Thing;

typedef struct {
    uint32_t seed;
    Thing players[2], crowd[CROWD];
} World;

void world_start(World *world);
/* The first press is always the host's. */
void world_step(World *world, const Press presses[2]);
uint32_t world_check(const World *world);

#endif

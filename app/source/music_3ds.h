#ifndef MUSIC_3DS_H
#define MUSIC_3DS_H

/* Plays the songs in the music folder (1.mp3, 2.mp3 ...) in a random order,
   away from the game so it can't slow it down. Does nothing without songs. */
void music_start(unsigned int seed);
void music_volume(float volume);     /* 0 pauses it */
void music_stop(void);

#endif

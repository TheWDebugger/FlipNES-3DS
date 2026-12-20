// Rewind: keeps a history of the emulator state (one snapshot per emulated frame, stored as compressed differences) so the game can be played backwards.
#pragma once

namespace rewinder {
void setLimitSeconds(int seconds);   // length of the history; 0 turns rewinding off
int  limitSeconds();
void clear();                        // forget the history (a different game was loaded)
void capture();                      // call right before every emulated frame
bool step(int frames);               // go back 'frames' frames and load that state; false when the start of the history has been reached
double seconds();                    // how much history is buffered
}

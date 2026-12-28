// The song plays on while one club makes way for another. A level takes its deck with it when it goes, so a second copy of the same sound engine, which belongs to no level, plays the song while the next club loads.
// Then the new club's deck takes over at the very same spot. Both ends make the same sound, so there is nothing to hear.
#pragma once
#include "CoreMinimal.h"

class ABoothDeck;

/** Two sound engines passing one song on. The one that has it writes down where it is, the one that gets it lines up in silence and names the moment. Times are on the engine's own sound clock, in seconds. */
struct FBoothRelay { FCriticalSection Lock; double Clock = -1, At = 0, Swap = -1; float Speed = 1; };

struct FBoothCarry
{
	static bool Take(ABoothDeck* From);          // you picked another club: about half a second before the level goes. False if nothing is playing
	static bool Give(ABoothDeck* To);            // the new club's deck is there. False if no song is waiting for it
	static bool Safe();                          // the old level may go: the second engine has the song, or there is none
	static bool Busy();                          // a song is between two decks
	static void Settle(const ABoothDeck* On);    // every frame: puts the second engine away once the deck has the song
	static void Drop();                          // at once, when the game closes
};

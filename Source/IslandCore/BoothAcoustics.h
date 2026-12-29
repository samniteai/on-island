#pragma once

// The bottle-service rail faces the PA from X=-334 cm. The decks are at X=30.
// All booth positions share that music perspective, independent of walking or yaw.
struct FBoothAcoustics
{
    float Height = 168.f, Wet = .80f, Decay = 1.55f, SkyScale = 1.f;
    bool bLoft = false;
    static constexpr float Monitor = 1.f - .88f * (364.f - 90.f) / 330.f;

    // Keep the original falloff for crowd and localized room sounds.
    float FlightWet(float Landing) const { return Wet * (1.f + .16f * (1.f - Landing)); }

    // Keep the club audible as the drum bus comes in. Only the filtered
    // music reflections use this lift, leaving direct PA and monitors alone.
    float BoothWet() const { return Wet * 1.18f; }

    float ApproachWet(float Landing) const
    {
        const float Start = FlightWet(0.f);
        return Start + Landing * (BoothWet() - Start);
    }

    // A shared room for START and the poster carousel. Approximate the
    // mean send and decay of the seven clubs, independent of the map
    // behind the menu, with the same extra send as a pass over the floor.
    static FBoothAcoustics Lobby() { return {168.f, .71f, 1.36f, 0.f}; }

    // The travelling engine starts before the destination's ABoothShow.
    // Mirror its OpenAir setting until the real show takes over.
    static float TravelSky(int Index) { return Index == 3 ? .88f : (Index == 2 || Index == 6 ? 1.f : 0.f); }

    static FBoothAcoustics Venue(int Index)
    {
        switch (Index)
        {
        case 0:
            return {198.f, .80f, 1.55f, 1.f}; // IslandCore, raised back floor
        case 1:
            return {168.f, .80f, 1.78f, 1.f}; // RoomTwo
        case 2:
            return {168.f, .80f, 1.20f, .82f}; // RoomThree, open terrace
        case 3:
            return {168.f, .48f, .82f, 1.f}; // ROOM FOUR, short and dry
        case 4:
            return {168.f, .80f, 1.95f, 1.f}; // RoomFive
        case 5:
            return {168.f, .68f, 1.04f, 0.f, true}; // ROOM SIX, enclosed Terrace with a low roof
        case 6:
            return {168.f, .63f, 1.18f, .77f}; // Stone tiers and a covered garden stage
        case 7:
            return {168.f, .55f, .97f, .92f}; // Open pool with a distant balcony return
        default:
            return {};
        }
    }
};

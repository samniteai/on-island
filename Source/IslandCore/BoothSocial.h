#pragma once
#include "BoothGroove.h"

// Silent groups on balconies and at the back tables. Each mark belongs to one
// existing anonymous guest. Nothing here registers a talker or plays sound.
namespace BoothSocial
{
    struct FMember
    {
        BoothGroove::ERoom Room;
        short X, Y, Z, Stance;
        signed char Next, Previous, Outside;
        unsigned char Role, Size, Group;
    };

    inline constexpr FMember Members[] = {
#include "BoothSocialPlaces.inl"
    };

    // Match whole groups once, after named guests, posts and stage leads have
    // been cast. A revised map can lose a table without stranding its listener.
    template <class Find, class Seat> inline int Place(BoothGroove::ERoom Room, Find Locate, Seat Assign)
    {
        int Groups = 0;
        for (int Start = 0; Start < int(sizeof(Members) / sizeof(*Members)); Start += Members[Start].Size)
        {
            const auto& A = Members[Start];
            if (A.Room != Room)
                continue;
            int Match[3];
            bool Complete = true;
            for (int I = 0; I < A.Size; ++I)
            {
                Match[I] = Locate(Members[Start + I]);
                if (Match[I] < 0)
                {
                    Complete = false;
                    break;
                }
            }
            if (!Complete)
                continue;
            for (int I = 0; I < A.Size; ++I)
                Assign(Match[I], Start + I);
            ++Groups;
        }
        return Groups;
    }

    struct FPose
    {
        int Clip;
        float Gaze;
    };

    // An exchange has an opening gesture, a quieter response, then the next
    // person takes over. Vary the duration, order and spacing between groups.
    // The conversation runs on room time. Their weight shifts still follow
    // the actual beat through the same pose texture as the rest of the room.
    inline FPose Pose(const FMember& A, const BoothGroove::FStyle& Style, float Seconds, float DropAge = -1.f,
                      int Drop = 0)
    {
        using BoothGroove::Unit;
        const unsigned Key = 73u + A.Group * 193u;
        const float Time = Seconds + 13.f * Unit(Key);
        const float Span = 3.55f + 1.85f * Unit(Key + 1);
        const int Turn = int(Time / Span);
        const float Phase = Time / Span - Turn;
        const unsigned Moment = Key + unsigned(Turn) * 811u;
        const int Lead = (Turn + int(Key % A.Size)) % A.Size;
        const bool Active = Lead == A.Role;
        const bool Pause = (Turn + int(Key)) % 5 == 4;
        const float Lag = .04f + .07f * Unit(Style.Seed + Moment);
        const bool Glance =
            DropAge >= .18f + Lag * 4.f && DropAge < 3.7f + Lag * 5.f && Unit(Key + 439u * unsigned(Drop)) < .29f;

        // At a trio the speaker looks to the next person. Both listeners
        // turn to the speaker. One checks the room before the group resumes.
        const int Next = (A.Role + 1) % A.Size;
        const int Focus = Active ? Next : Lead;
        int Angle = Focus == Next ? A.Next : A.Previous;
        int Clip = 31; // still, listening
        if (Glance || (Pause && Phase > Lag && Phase < .78f + Lag))
        {
            if (Glance || Active || (Phase > .27f + Lag && Phase < .61f + Lag))
                Angle = A.Outside;
            if (Active)
                Clip = 32;
        }
        else if (!Pause)
        {
            if (Active && Phase > .055f && Phase < .55f + .17f * Unit(Moment + 2))
                Clip = Unit(Moment + 5) < .76f ? 37 : 34; // forearms, occasional cross-body cue
            else if (!Active && Phase > .46f + Lag && Phase < .95f && Unit(Style.Seed + Moment + 3) < .79f)
                Clip = 32; // listening nod, one beat behind the gesture
        }
        // The narrow standing groups at the Garden bar leave elbows down.
        if (Clip != 31 && (A.Room == BoothGroove::Motley || BoothGroove::Overlap(Style, Clip) > 1.f))
            Clip = BoothGroove::Overlap(Style, 32) <= 1.f ? 32 : 31;
        return {Clip, Angle * .01745329252f};
    }

    // The vertex shader fades both pose and gaze over 1.5 beats. Keep the
    // same transition moving when the deck is paused. Collapse to the target
    // on completion so seeking cannot replay an old turn.
    inline bool Blend(float* D, float& Since, FPose Target, float Seconds, float Beat, bool Playing)
    {
        if (Since >= 0.f)
        {
            const float Age = Seconds - Since;
            if (Age < .76f && Beat >= D[8] && Beat - D[8] < 1.5f)
            {
                if (Playing)
                    return false;
                D[8] = Beat - Age * 2.f;
                return true;
            }
            Since = -1.f;
            D[6] = D[7];
            D[13] = D[14];
            D[8] = -100.f;
            return true;
        }
        if (D[7] == float(Target.Clip) && D[14] == Target.Gaze)
            return false;
        D[7] = float(Target.Clip);
        D[14] = Target.Gaze;
        D[8] = Beat;
        Since = Seconds;
        return true;
    }
}

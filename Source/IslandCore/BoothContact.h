// Short horizon motion checks when changing phrase. Distances in centimeters.
#pragma once
#include "BoothGroove.h"

namespace BoothGroove
{
    struct FCast
    {
        float X, Y, Z, Sin, Cos, Scale, Phase;
        int Clip;
        bool Woman;
    };

    namespace Contact
    {
        struct Point
        {
            float x, y, z;
        };

        inline Point Mid(Point a, Point b)
        {
            return {.5f * (a.x + b.x), .5f * (a.y + b.y), .5f * (a.z + b.z)};
        }

        inline float Gap(Point a, Point b)
        {
            const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
            return x * x + y * y + z * z;
        }

        struct Frame
        {
            Point Trunk[4], Arm[8];
        };

        inline void Sample(const FCast& a, int clip, float beat, Frame& dst)
        {
#include "BoothProbes.inl"
            const int phase = int(4 * (a.Phase + beat) + .5f) & 63;
            const signed char* p = Track[a.Woman ? 1 : 0][clip][phase];
            const auto Joint = [&](int i) -> Point {
                const float x = p[i * 3] * a.Scale, y = p[i * 3 + 1] * a.Scale;
                return {a.X + x * a.Sin - y * a.Cos, a.Y - x * a.Cos - y * a.Sin,
                        a.Z + (128 + p[i * 3 + 2]) * a.Scale};
            };
            dst.Trunk[0] = Joint(0);
            dst.Trunk[2] = Joint(1);
            dst.Trunk[1] = Mid(dst.Trunk[0], dst.Trunk[2]);
            dst.Trunk[3] = Joint(2);
            for (int i = 0; i < 2; ++i)
            {
                const Point s = Joint(3 + i * 3), e = Joint(4 + i * 3), w = Joint(5 + i * 3);
                dst.Arm[4 * i] = Mid(s, e);
                dst.Arm[4 * i + 1] = e;
                dst.Arm[4 * i + 2] = Mid(e, w);
                dst.Arm[4 * i + 3] = w;
            }
        }

        inline float Penalty(const Frame& a, const Frame& b)
        {
            // Independent nearest distances let the compiler compare several
            // samples in parallel. Keep the same probes, thresholds and weights.
            float limb[8], body[8], head[8];
            for (int i = 0; i < 8; ++i)
            {
                const auto& p = a.Arm[i];
                float closestArm = 100, closestBody = 441;
                for (const auto& q : b.Arm)
                    closestArm = Min(closestArm, Gap(p, q));
                for (int j = 0; j < 3; ++j)
                    closestBody = Min(closestBody, Gap(p, b.Trunk[j]));
                limb[i] = closestArm;
                body[i] = closestBody;
                head[i] = Gap(p, b.Trunk[3]);
            }
            float arms = 100, torso = 441, face = 256;
            for (int i = 0; i < 8; ++i)
            {
                arms = Min(arms, limb[i]);
                torso = Min(torso, body[i]);
                face = Min(face, head[i]);
            }
            return (100 - arms) * .013f + (441 - torso) * .0035f + (256 - face) * .009f;
        }
    }

    // Compare a few movements at the same music phase, allowing a requested
    // gesture to win if it threads past a neighbour despite a broad envelope.
    inline int Resolve(const FCast& a, const FCast* near, int n, float beat, int want, int fit, bool booth)
    {
        if (n < 1 || n > 6 || want < 0 || want >= 42 || fit < 0 || fit >= 42)
            return fit;
        const bool still = want == 31 || want == 32 || want == 12 || want == 29 || want == 30;
        const bool peak = Up(want) && !booth;
        // A compact overhead clap otherwise wins most narrow spaces.
        // Keep it local, let a different side or a low gesture carry the next accent.
        const unsigned key = Scramble(unsigned(int(37 * a.X + 31 * a.Y + 61 * a.Phase)));
        const int alt[5] = {5, 6, 19, 40, 41};
        const bool clap = peak && ((key % 5u) == 1 || (want == 22 && key % 3u == 0));
        int list[] = {fit,
                      (booth && (Up(want) || want == 12 || want == 29 || want == 30 || want == 20)) ? fit : want,
                      still  ? 31
                      : peak ? alt[key % 5u]
                             : 34,
                      still  ? 32
                      : peak ? alt[(key + 2u) % 5u]
                             : 33,
                      still ? fit : 37,
                      still ? fit : 39,
                      still ? fit : 32,
                      peak ? (clap ? 22 : alt[(key + 1u) % 5u]) : fit};
        constexpr int Times = 8;
        Contact::Frame others[6][Times];
        for (int i = 0; i < n; ++i)
        {
            const int clip = (near[i].Clip >= 0 && near[i].Clip < 42) ? near[i].Clip : 31;
            for (int k = 0; k < Times; ++k)
                Contact::Sample(near[i], clip, beat + .25f + .5f * k, others[i][k]);
        }
        int best = fit;
        float cost = 1.e10f;
        for (int idx = 0; idx < 8; ++idx)
        {
            const int clip = list[idx];
            if (clip == 22 && !clap)
                continue;
            bool tested = false;
            for (int j = 0; j < idx; ++j)
                tested |= list[j] == clip;
            if (tested)
                continue;
            float loss = idx == 0 ? 0.f : idx == 1 ? .36f : idx == 6 ? .82f : .53f;
            if (peak && !Up(clip))
                loss += .64f;
            if (!still && clip != 7)
                for (int j = 0; j < n; ++j)
                    if (near[j].Clip == clip)
                        loss += (clip == 22 ? 4.f : Up(clip) ? .87f : .24f);
            if (want == 7 && clip != 7)
                loss += 1.8f;
            for (int k = 0; k < Times && loss < cost; ++k)
            {
                Contact::Frame self;
                Contact::Sample(a, clip, beat + .25f + .5f * k, self);
                // Further neighbours can only add to the penalty.
                for (int j = 0; j < n && loss < cost; ++j)
                    loss += Contact::Penalty(self, others[j][k]);
            }
            if (loss < cost)
            {
                cost = loss;
                best = clip;
            }
            if (cost < .35f)
                break;
        }
        return best;
    }
}

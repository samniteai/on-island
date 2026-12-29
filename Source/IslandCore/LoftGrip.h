#pragma once
#include "CoreMinimal.h"
#include <cmath>

// A braced hand, in centimetres, assembled once when the indoor audience spawns.
// Coordinates are relative to the inside top edge of the parapet. Wrist size follows
// the cast while the padded edge fixes the end of the forearm in world space.
namespace LoftGrip
{
    struct FMesh
    {
        TArray<FVector> Points, Normals;
        TArray<int32> Triangles;
        TArray<FVector2D> UV, Release;
        TArray<FLinearColor> Colors;
    };

    namespace Detail
    {
        using Color = FLinearColor;

        inline Color Lit(Color C, double Amount)
        {
            return Color(C.R * Amount, C.G * Amount, C.B * Amount, 1.f);
        }

        inline Color Mix(Color A, Color B, double T)
        {
            return Color(A.R + (B.R - A.R) * T, A.G + (B.G - A.G) * T, A.B + (B.B - A.B) * T, 1.f);
        }

        struct FSlice
        {
            double X, Y, Z, W, H, Angle, Light;
        };

        struct FHand
        {
            FVector Edge;
            double Side, S;
            int32 Style;
            Color Tone, Polish;
            static constexpr double Radian = .017453292519943295;

            void Point(FMesh& M, FVector P, Color C, double U, double V) const
            {
                M.Points.Add(Edge + FVector(P.X, P.Y * Side, P.Z) * S);
                M.Normals.Add(FVector(0, 0, 0));
                M.Colors.Add(C);
                M.UV.Add(FVector2D(U, V));
                M.Release.Add(FVector2D(0, 0));
            }

            void Triangle(FMesh& M, int32 A, int32 B, int32 C) const
            {
                if (Side < 0.)
                {
                    const int32 Temp = B;
                    B = C;
                    C = Temp;
                }
                // Unreal's front face is clockwise. Equal weighting keeps the small
                // return at the end of the nail from inheriting the whole plate normal.
                const FVector N = ((M.Points[C] - M.Points[A]) ^ (M.Points[B] - M.Points[A])).GetSafeNormal(1.e-18);
                M.Triangles.Add(A);
                M.Triangles.Add(B);
                M.Triangles.Add(C);
                M.Normals[A] += N;
                M.Normals[B] += N;
                M.Normals[C] += N;
            }

            void Connect(FMesh& M, int32 Start, int32 Rows, int32 Count, bool bPlate = false) const
            {
                for (int32 I = 0; I < Rows - 1; ++I)
                    for (int32 J = 0; J < Count; ++J)
                    {
                        const int32 A = Start + I * Count + J, B = Start + I * Count + (J + 1) % Count;
                        Triangle(M, A, B, B + Count);
                        Triangle(M, A, B + Count, A + Count);
                    }
                const int32 Last = Start + (Rows - 1) * Count;
                if (bPlate)
                {
                    // Join corresponding points across the free edge. A triangle fan
                    // would cut through the underside of a curved plate.
                    for (int32 J = 0; J < Count / 2 - 1; ++J)
                    {
                        const int32 K = Count - 1 - J;
                        Triangle(M, Last + J, Last + J + 1, Last + K - 1);
                        Triangle(M, Last + J, Last + K - 1, Last + K);
                        Triangle(M, Start + J, Start + K - 1, Start + J + 1);
                        Triangle(M, Start + J, Start + K, Start + K - 1);
                    }
                }
                else
                {
                    for (int32 J = 1; J < Count - 1; ++J)
                    {
                        Triangle(M, Start, Start + J + 1, Start + J);
                        Triangle(M, Last, Last + J, Last + J + 1);
                    }
                }
                for (int32 I = Start; I < M.Points.Num(); ++I)
                    M.Normals[I] = M.Normals[I].GetSafeNormal(1.e-18);
            }

            template <int32 N>
            void Loft(FMesh& M, const FSlice (&Profile)[N], int32 Count, Color Body, bool bPalm = false,
                      bool bJewelry = false) const
            {
                const int32 Start = M.Points.Num();
                for (int32 I = 0; I < N; ++I)
                {
                    const FSlice& Q = Profile[I];
                    const double Sn = std::sin(Q.Angle * Radian), Cs = std::cos(Q.Angle * Radian);
                    for (int32 J = 0; J < Count; ++J)
                    {
                        const double A = J * (360. * Radian / Count);
                        const double U = std::cos(A), V = std::sin(A);
                        double H = Q.H * V;
                        const double Lateral = Q.W * U;
                        if (bPalm)
                        {
                            // Shallow valleys between extensor tendons converge toward
                            // the wrist. The hypothenar side rolls lower than the index.
                            const double K = Q.X < 3.7 ? 0. : Q.X < 5 ? 1. : (Q.X > 14 ? 0. : (14. - Q.X) / 9.);
                            if (V > 0.)
                                H += K * (.08 * U - .120 * std::cos(4. * U * 3.141593) + .34 * U * U);
                            if (V < 0.)
                                H -= K * .31 * U * U;
                            // Ridges along the metacarpals and short flexion lines
                            // across the wrist, with a slightly oblique fold at rest.
                            if (Q.X > 7. && Q.X < 14.8)
                                H += .022 * V * std::sin(2. * U + Q.X);
                        }
                        const FVector P(Q.X - Sn * H, Q.Y + Lateral, Q.Z + Cs * H);
                        // Knuckle creases broaden over the extensor and fade before
                        // the finger pads. A narrow warm band traces the lateral fold.
                        const double Fold = V > 0 && !bPalm && !bJewelry && Q.Light < .80 ? V * V : 0.;
                        const double Shade = Q.Light * (bJewelry ? 1. : .80 + .20 * V - .095 * Fold);
                        const double Warm = bJewelry ? 0. : (.028 + .018 * std::sin(3. * A + Q.X));
                        Color C = Lit(Body, Shade);
                        C.G *= 1. - Warm - .070 * Fold;
                        C.B *= 1. - Warm - .075 * Fold;
                        if (!bJewelry && P.Z < .25 && P.X >= 0.)
                            C = Lit(C, .67);
                        // The recessed palm normally curls around the back of the cap.
                        // Once raised it needs a continuous line into the forearm. Bake
                        // the second profile on this same surface, sharing the exact
                        // wrist pivot and the other end of the cuff at 17.5 cm.
                        if (bPalm && I < 12)
                        {
                            constexpr double Along[] = {-.131, -.108, -.068, 0,   .10, .16,
                                                        .22,   .28,   .34,   .40, .46, .56};
                            const double T = Along[I];
                            const double StartX = (116.7 - Edge.X) / S;
                            const double Length = StartX - 17.5, Rise = 1.92 + 3. / S;
                            const double RaisedAngle = -std::atan2(Rise * (1. + 2. * T - 3. * T * T), Length);
                            const double X = StartX - Length * T - std::sin(RaisedAngle) * H;
                            const double Z = -3. / S + Rise * T * (1. + T - T * T) + std::cos(RaisedAngle) * H;
                            // Only nail plates use UV0 for paint. On this cuff it
                            // carries the normal rotation and the skin blend weight.
                            Point(M, P, C, Q.Angle * Radian - RaisedAngle, P.Z < .25 ? 1. : 0.);
                            M.Release[M.Release.Num() - 1] = FVector2D((X - P.X) * S, (Z - P.Z) * S);
                            continue;
                        }
                        Point(M, P, C, double(J) / Count, double(I) / (N - 1));
                    }
                }
                Connect(M, Start, N, Count);
            }

            // Nail width and transverse curvature follow the relative digit sizes in
            // Jung et al., Arch Plast Surg 2015 (doi:10.5999/aps.2015.42.6.753).
            // Each plate has a crown, rolled sides, a recessed root and a 0.55 mm free edge.
            void Plate(FMesh& Nail, const FVector& Base, double Pitch, double W, double Length, double Radius,
                       int32 Digit) const
            {
                constexpr int32 Columns = 10;
                const bool Natural = Polish.A < .5f;
                const bool Almond = !Natural && (Style % 3 == 1);
                const Color Bed = Natural ? Mix(Tone, Color(.96f, .45f, .41f), .58) : Polish;
                const Color EdgeColor =
                    Natural ? Color(.96f, .82f, .69f) : Mix(Polish, Color(1.f, .87f, .71f), .12);
                const Color Moon = Natural ? Mix(Bed, EdgeColor, .55) : Mix(Bed, EdgeColor, .15);
                const double Sn = std::sin(Pitch * Radian), Cs = std::cos(Pitch * Radian);
                const FVector Axis(-Cs, 0, -Sn), Crown(-Sn, 0, Cs);
                const double Taper = Almond ? .13 : 0.;
                // Distance along the bed, fraction of the local width and relative light.
                const double Profile[][3] = {{0, .26, .55},
                                             {.024, .58, .88},
                                             {.075, .84, .98},
                                             {.15, .97, 1.},
                                             {.36, 1., 1.},
                                             {.62, 1. - .3 * Taper, 1.},
                                             {.82, .975 - Taper, .97},
                                             {.87, .96 - 1.3 * Taper, 1.},
                                             {.938, .86 - 2. * Taper, 1.},
                                             {.962, .65 - 2.1 * Taper, .96},
                                             {1., .40 - 1.7 * Taper, .82}};
                constexpr int32 N = sizeof(Profile) / sizeof(Profile[0]);
                const int32 Start = Nail.Points.Num();
                for (int32 I = 0; I < N; ++I)
                    for (int32 J = 0; J < 2 * (Columns + 1); ++J)
                    {
                        const bool Under = J > Columns;
                        const double T = Profile[I][0],
                                     U = Under ? (2. * (J - Columns - 1) / Columns - 1.) : (1. - 2. * J / Columns);
                        const double Y = U * W * Profile[I][1];
                        const double Arch = std::sqrt(Radius * Radius - Y * Y) - Radius;
                        const double H = Arch + .066 * std::sin(T * 3.141593) - .044 * T * T - (Under ? .055 : 0.);
                        const double Light = Profile[I][2] * (Under ? .53 : (1. - .22 * U * U));
                        const FVector P = Base + Axis * (Length * T) + Crown * H +
                                          FVector(0, Y + (Digit == 3 ? .05 : -.024) * T, 0);
                        Color C = I < 2 ? Moon : (I >= 7 ? EdgeColor : Bed);
                        // The narrow reflection follows the same side of the room on both hands.
                        const double Stripe = U * Side - .31 + .08 * T;
                        if (!Under)
                            C = Mix(C, Color(1.f, .94f, .87f),
                                    .29 * std::exp(-Stripe * Stripe * 44.) * std::sin(T * 3.141593));
                        Point(Nail, P, Lit(C, Light), .5 + .5 * U, T);
                    }
                Connect(Nail, Start, N, 2 * (Columns + 1), true);
            }

            void Finger(FMesh& Skin, FMesh& Nails, FMesh& Metal, int32 D) const
            {
                static constexpr double Bases[] = {2.82, .90, -.98, -2.65};
                static constexpr double Sizes[] = {.98, 1.0, .94, .80};
                static constexpr double Ends[] = {2.72, 3.13, 2.79, 1.93};
                static constexpr double PlateR[] = {.825, .80, .710, .56};
                static constexpr double PlateW[] = {.579, .603, .553, .445};
                const double K = Sizes[D];
                const double Jitter = .157 * std::sin(1.8 * D + .91 * Style + Side);
                const double Flex = .35 * std::sin(2.31 * Style + .8 * Side) - .205;
                const double Stop = Ends[D] + Jitter + (D == 3 ? .30 : 1.) * Flex;
                const double Spread = .075 + .076 * std::cos(1.6 * Style + Side);
                const double Fan = Bases[D] * Spread + .09 * std::cos(2.61 * Style + 1.25 * D);
                const double Base = Bases[D], Y = Base + Fan;
                const double X = -1.065 + .079 * std::cos(Style * 1.7 + D * .65);
                const double Bed = Stop - 1.55 * K;
                const double Joint = Bed - .30 * K;
                const double P = .10 * std::cos(.76 * Style + .9 * D);
                // The PIP flexes around the edge. Contact flattens the ventral pad
                // against the cap. The DIP has its own crease and taper to the pulp.
                const FSlice Slices[] = {{5.48, Base * .92, 1.47, .88 * K, .96 * K, 0, .88},
                                         {4.68, Base * .95, 1.435, 1.02 * K, 1.115 * K, 3, 1.02},
                                         {4.1, Base, 1.41, .985 * K, 1.095 * K, 5, 1.},
                                         {3.5, Base + Fan * .12, 1.32, .935 * K, 1.00 * K, 8, .96},
                                         {2.32, Base + Fan * .28, 1.20 + P, .89 * K, .92 * K, 7, .95},
                                         {1.32, Base + Fan * .43, 1.11 + P, .92 * K, .94 * K, 6, .90},
                                         {.91, Base + Fan * .52, 1.10 + P, .927 * K, .95 * K, 7, .76},
                                         {.76, Base + Fan * .56, 1.09 + P, .945 * K, .98 * K, 9, .96},
                                         {.48, Base + Fan * .60, 1.055 + P, .972 * K, 1.0 * K, 13, 1.05},
                                         {.24, Base + Fan * .65, .99 + P, .96 * K, .976 * K, 22, .86},
                                         {.09, Base + Fan * .69, .935 + P, .947 * K, .968 * K, 30, 1.},
                                         {-.08, Base + Fan * .73, .85 + P, .934 * K, .959 * K, 38, .91},
                                         {-.33, Base + Fan * .79, .723 + P, .91 * K, .923 * K, 49, 1.},
                                         {-.68, Base + Fan * .85, .465 + P, .863 * K, .87 * K, 64, .94},
                                         {-.90, Base + Fan * .91, .145, .827 * K, .832 * K, 78, .91},
                                         {X, Y, -Joint * .63, .789 * K, .745 * K, 88, .96},
                                         {X, Y, -Joint + .09 * K, .818 * K, .76 * K, 89, 1.},
                                         {X, Y, -Joint, .812 * K, .744 * K, 90, .68},
                                         {X, Y, -Joint - .08 * K, .829 * K, .757 * K, 90, .95},
                                         {X, Y, -Bed + .12 * K, .79 * K, .744 * K, 90, .86},
                                         {X, Y, -Bed + .04 * K, .778 * K, .762 * K, 90, 1.04},
                                         {X, Y, -Bed, .766 * K, .739 * K, 90, .62},
                                         {X, Y, -Bed - .12 * K, .771 * K, .741 * K, 90, .85},
                                         {X, Y, -Bed - .45 * K, .746 * K, .764 * K, 90, .90},
                                         {X, Y, -Bed - .91 * K, .708 * K, .743 * K, 90, .90},
                                         {X + .025 * K, Y, -Bed - 1.18 * K, .64 * K, .661 * K, 90, .98},
                                         {X + .042 * K, Y, -Bed - 1.38 * K, .489 * K, .514 * K, 90, .95},
                                         {X + .046 * K, Y, -Stop + .04 * K, .293 * K, .282 * K, 90, .89},
                                         {X + .05 * K, Y, -Stop, .079 * K, .076 * K, 90, .81}};
                Loft(Skin, Slices, 16, Tone);
                const double Extension = Polish.A < .5f ? .0 : .14 + .075 * (Style % 3);
                Plate(Nails, FVector(X - .754 * K, Y, -Bed), 90., PlateW[D], (1.465 + Extension) * K, PlateR[D], D);
                if (Style % 2 == 1 && D == (Style % 4 == 1 ? 2 : 1))
                {
                    const double A = 2.97;
                    const FSlice Band[] = {{A + .19, Base + Fan * .15, 1.30, .934 * K, 1.0 * K, 7, .54},
                                           {A + .175, Base + Fan * .15, 1.30, .995 * K, 1.048 * K, 7, 1.},
                                           {A + .112, Base + Fan * .16, 1.29, 1.025 * K, 1.075 * K, 7, 1.22},
                                           {A - .105, Base + Fan * .18, 1.265, 1.025 * K, 1.075 * K, 7, .87},
                                           {A - .165, Base + Fan * .18, 1.26, .99 * K, 1.05 * K, 7, 1.13},
                                           {A - .18, Base + Fan * .18, 1.25, .92 * K, .975 * K, 7, .59}};
                    Loft(Metal, Band, 20, Style % 4 == 1 ? Color(.91f, .64f, .27f) : Color(.78f, .83f, .92f), false,
                         true);
                }
            }

            void Palm(FMesh& Skin, FMesh& Nails) const
            {
                const auto Rear = [&](double X) {
                    return (X - Edge.X) / S;
                };
                const double End = Rear(113.1);
                // The brace wraps the 111 cm back edge. Equal-angle sections on
                // the bend keep its inner surface smooth. The rounded end extends
                // inside the moving forearm, centred on its pinned wrist joint.
                const FSlice PalmRows[] = {{Rear(116.94), 0, -4.28 / S, .54, .44, -80, .82},
                                           {Rear(116.85), 0, -4.05 / S, 1.36, 1.05, -84, .86},
                                           {Rear(116.78), 0, -3.66 / S, 1.95, 1.55, -86, .91},
                                           {Rear(116.7), 0, -3.0 / S, 2.41, 1.75, -88, .95},
                                           {Rear(116.7), 0, -1.6, 2.50, 1.81, -90, .97},
                                           {Rear(116.58), 0, -.67, 2.55, 1.815, -75, .985},
                                           {Rear(116.22), 0, .2, 2.60, 1.82, -60, .99},
                                           {Rear(115.65), 0, .946, 2.62, 1.82, -45, 1.},
                                           {Rear(114.90), 0, 1.518, 2.64, 1.8, -30, 1.},
                                           {Rear(114.03), 0, 1.877, 2.65, 1.79, -15, 1.},
                                           {End, 0, 2., 2.65, 1.77, 0, 1.},
                                           {End - 1.0, 0, 2., 2.655, 1.765, 0, 1.},
                                           {17.5, 0, 1.92, 2.57, 1.68, 0, 1.},
                                           {15.0, 0, 1.85, 2.46, 1.61, 0, .99},
                                           {14.84, 0, 1.84, 2.44, 1.57, 0, .82},
                                           {14.73, 0, 1.84, 2.47, 1.61, 0, .98},
                                           {14.5, 0, 1.83, 2.47, 1.59, 0, .89},
                                           {14.28, 0, 1.82, 2.48, 1.596, 0, .98},
                                           {13.77, 0, 1.84, 2.58, 1.65, 0, 1.},
                                           {12.86, .05, 1.83, 2.85, 1.66, 0, .98},
                                           {11.62, .08, 1.75, 3.09, 1.67, 2, .99},
                                           {9.89, .11, 1.65, 3.5, 1.59, 3, .99},
                                           {7.04, .09, 1.54, 3.78, 1.43, 1, 1.},
                                           {5.83, .06, 1.54, 3.945, 1.35, 0, 1.02},
                                           {5.12, .08, 1.5, 3.94, 1.31, 0, 1.},
                                           {4.55, .10, 1.41, 3.87, 1.21, 0, .96},
                                           {4.10, .11, 1.30, 3.715, 1.02, 0, .83},
                                           {3.78, .15, 1.24, 3.44, .76, 0, .66},
                                           {3.65, .23, 1.21, 3.2, .52, 0, .58}};
                Loft(Skin, PalmRows, 32, Tone, true);
                const double Lift = .19 * std::sin(1.73 * Style + Side);
                const FSlice Thumb[] = {{12.8, 1.5, 1.48, 1.16, 1.25, 0, .82},
                                        {11.0, 2.03, 1.44, 1.87, 1.38, 0, .95},
                                        {9.74, 2.39, 1.39, 1.94, 1.35, 0, .98},
                                        {8.12, 3.26, 1.30, 1.69, 1.28, 1, .98},
                                        {7.25, 4.04, 1.18, 1.27, 1.15, 4, 1.},
                                        {6.18, 4.73, 1.095, 1.09, 1.08, 4, .92},
                                        {5.42, 5.12, 1.05, 1.065, 1.02, 3, .90},
                                        {4.56, 5.45, 1.05, 1.04, 1.015, 1, 1.},
                                        {4.42, 5.48, 1.05, 1.005, .992, 0, .69},
                                        {4.29, 5.50, 1.04, 1.02, 1.01, 0, .96},
                                        {4.05, 5.55, 1.015, 1., .97, 0, .94},
                                        {3.86, 5.58, .972, .993, .932, 0, .73},
                                        {3.64, 5.61, .97, .976, .963, 0, .89},
                                        {3.12, 5.65 + Lift * .45, .95, .964, .947, 0, .94},
                                        {2.63, 5.66 + Lift * .75, .95, .941, .907, 0, .99},
                                        {2.20, 5.65 + Lift, .95, .79, .77, 0, .98},
                                        {1.94, 5.64 + Lift, .95, .55, .56, 0, .96},
                                        {1.82, 5.64 + Lift, .97, .12, .14, 0, .86}};
                Loft(Skin, Thumb, 16, Tone);
                Plate(Nails, FVector(3.86, 5.61 + .5 * Lift, 1.92), 0., .724, Polish.A < .5f ? 1.79 : 2.01, 1.055,
                      4);
            }

            // A single cloth entry band spans the join between the two animated
            // surfaces. Both profiles pivot with the cuff. The old turquoise
            // bracelet is folded into the weave, keeping the fingers and rings free.
            void EntryBand(FMesh& Skin) const
            {
                const bool Teal = Style % 5 == 1 || Style % 7 == 2;
                const Color Cloth[] = {{.42f, .35f, .33f, 1}, {.37f, .40f, .46f, 1}, {.42f, .34f, .42f, 1},
                                       {.40f, .42f, .36f, 1}, {.48f, .34f, .31f, 1}, {.29f, .34f, .37f, 1}};
                const Color Fabric = Teal ? Color(.29f, .47f, .46f, 1) : Cloth[(Style * 5 + Style / 3) % 6];
                const Color Thread = Mix(Fabric, Color(.86f, .80f, .69f, 1), .57);

                struct FSeam
                {
                    double Along, Width, Depth, Light, Yarn;
                };

                static constexpr FSeam Rows[] = {
                    {-2.16, 2.26, 1.91, .54, 0}, {-2.15, 3.08, 2.84, .73, 0},  {-2.03, 3.17, 2.98, .92, 0},
                    {-1.90, 3.18, 2.99, 1., 0},  {-1.82, 3.18, 2.99, 1., .85}, {-1.71, 3.17, 2.98, 1., .85},
                    {-1.63, 3.17, 2.98, 1., 0},  {-.60, 3.11, 2.85, .97, 0},   {.87, 3.01, 2.60, 1., 0},
                    {1.02, 3., 2.58, 1., .30},   {1.12, 2.99, 2.56, 1., 0},    {1.39, 2.96, 2.51, .97, 0},
                    {1.50, 2.90, 2.45, .76, 0},  {1.52, 2.26, 1.63, .55, 0}};
                const int32 Start = Skin.Points.Num();
                constexpr int32 Count = 28;
                constexpr double Held = -89. * Radian, Up = -32. * Radian;
                const double Span = .94 + .035 * (Style % 4);
                const double X0 = (116.7 - Edge.X) / S, Z0 = -3. / S;
                for (const FSeam& Row : Rows)
                    for (int32 J = 0; J < Count; ++J)
                    {
                        const double Arc = 2. * 3.141592653589793 * J / Count;
                        const double Along = Row.Along * Span + .048 * std::cos(2. * Arc + .72 * Style);
                        const double Width = Row.Width * std::cos(Arc);
                        const double Depth = Row.Depth * std::sin(Arc);
                        const auto At = [&](double Angle) {
                            return FVector(X0 - Along * std::cos(Angle) - Depth * std::sin(Angle), Width,
                                           Z0 - Along * std::sin(Angle) + Depth * std::cos(Angle));
                        };
                        const double Weave = .98 + .035 * std::cos(J * 2.3 + Style);
                        const Color Dye = Lit(Mix(Fabric, Thread, Row.Yarn), Row.Light * Weave);
                        const FVector A = At(Held), B = At(Up);
                        Point(Skin, A, Dye, Held - Up, 0.);
                        Skin.Release[Skin.Release.Num() - 1] = FVector2D((B.X - A.X) * S, (B.Z - A.Z) * S);
                    }
                Connect(Skin, Start, sizeof(Rows) / sizeof(*Rows), Count);
            }
        };
    } // namespace Detail

    // Right refers to the dancer. Set Polish.A to zero for bare nails.
    // Return the centre of the downward wrist beyond the outside edge.
    inline FVector Build(FMesh& Skin, FMesh& Nails, FMesh& Metal, FVector Edge, bool bRight, int32 Variant,
                         float Scale, FLinearColor Tone, FLinearColor Polish)
    {
        const Detail::FHand Hand{Edge, bRight ? 1. : -1., Scale, Variant, Tone, Polish};
        Hand.Palm(Skin, Nails);
        for (int32 I = 0; I < 4; ++I)
            Hand.Finger(Skin, Nails, Metal, I);
        Hand.EntryBand(Skin);
        return FVector(116.7, Edge.Y, Edge.Z - 3.);
    }
} // namespace LoftGrip

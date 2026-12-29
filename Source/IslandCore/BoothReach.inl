struct FArmReachBand
{
    float Left, Right, Front, Back;
};

struct FArmReach
{
    FArmReachBand Low, High;
    float Top;
};

inline const FArmReach& Reach(bool, int)
{
    static constexpr FArmReach Stand = {{35, 35, 25, 20}, {20, 20, 15, 15}, 180};
    return Stand;
}

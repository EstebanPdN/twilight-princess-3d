#pragma once
// The nine collision walks of d_bg_s.cpp twice, for repeated_work_walks_test.cpp: Now as the 3DS
// compiles them (the runner renames them in its copy of the file), Then as the original has them (the
// same text without the 3DS's part). Both walk the one world every other function of the game sees.
#include "d/d_bg_s.h"
#define THE_WALKS                      \
    bool LineCross(cBgS_LinChk*);      \
    f32 GroundCross(cBgS_GndChk*);     \
    void ShdwDraw(cBgS_ShdwDraw*);     \
    void CaptPoly(dBgS_CaptPoly&);     \
    void WallCorrect(dBgS_Acch*);      \
    void WallCorrectSort(dBgS_Acch*);  \
    f32 RoofChk(dBgS_RoofChk*);        \
    bool SplGrpChk(dBgS_SplGrpChk*);   \
    bool SphChk(dBgS_SphChk*, void*);
struct Now : dBgS {
    THE_WALKS
};
struct Then : dBgS {
    THE_WALKS
};

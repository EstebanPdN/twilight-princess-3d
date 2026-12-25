// Halfway pictures (runtime/pose_frames.hpp): what is blended with the previous
// picture, and what must not be: cuts, sizes that jump, the logo at a button.
#include "../runtime/pose_frames.hpp"
#include <cstdio>
using namespace dusk::native::presentation;
namespace {
int failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL %s\n", what); ++failures; }
}
std::array<Vector, 3> pose(float size, float x, float z) {
    return {{{size, 0, 0, x}, {0, size, 0, 0}, {0, 0, size, z}}};
}
}

int main() {
    static Poses table;
    paired = unlocked = true;
    Bone out;
    const auto picture = [&](const std::array<Vector, 3>& p) { table.begin(); return table.midpoint(0x1000, 7, 0, p.data(), out); };
    expect(!picture(pose(1, 0, -100)), "nothing before the first picture");
    expect(picture(pose(1, 10, -100)) && out.row[0][3] == 5, "a movement is halved");
    expect(!picture(pose(1, 10, -100)), "at rest nothing is sent again");
    expect(!picture(pose(1, 600, -100)), "a cut has no halfway");
    // The logo starts its animation many times larger than it ends.
    expect(!picture(pose(12, 600, -100)), "a size that jumps up");
    expect(!picture(pose(1, 600, -100)), "a size that jumps down");
    expect(picture(pose(1.2f, 600, -100)) && out.row[0][0] > 1.09f && out.row[0][0] < 1.11f, "a size that grows is halved");
    // A button takes the logo to the end of its animation: the pictures around it stay whole.
    logo = true;
    logoCut = 3;
    expect(!picture(pose(1.2f, 500, -100)) && !picture(pose(1.2f, 400, -100)), "the logo at a button");
    expect(!logoCut || logoCut == 1, "counted once a picture");
    expect(picture(pose(1.2f, 300, -100)), "and then it moves again");
    // The rest of the world is not held.
    logo = false;
    logoCut = 3;
    expect(picture(pose(1.2f, 290, -100)) && out.row[0][3] == 295, "only the logo");
    // A picture that did not draw it breaks the history.
    table.begin();
    expect(!picture(pose(1.2f, 280, -100)), "one picture missing");
    // With the 3D slider up there is no second instant.
    paired = false;
    expect(!picture(pose(1.2f, 270, -100)), "30 pictures a second in 3D");
    if (!failures) std::printf("pose frames: all checks passed\n");
    return failures != 0;
}

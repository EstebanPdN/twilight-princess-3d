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

static void shadows() {
    // Both paths submit the same actor under different render targets.
    // Reassigning the atlas tile must not change its identity.
    paired=unlocked=true;
    camera={};
    poses.begin();
    auto first=pose(1,10,-100);
    auto next=pose(1,18,-100);
    {
        ModelPose link(35,4);
        Scope body(0,1,first.data(),0x1100,0);
        expect(!draw.mask,"first pose has no predecessor");
    }
    poses.begin();
    {
        ModelPose link(35,4);
        Scope body(0,1,next.data(),0x1100,0);
        expect(draw.mask==1 && draw.mid[0].row[0][3]==14.f,"body halfway");
    }
    for(unsigned base:{0u,1u}){
        ModelPose link(35,4);
        Scope cast(base,1,next.data(),0x1100,0,true);
        expect(draw.mask==1 && draw.base==base && draw.mid[0].row[0][3]==14.f,"caster uses same pose");
    }
    expect(!draw.mask && !poses.key,"no leaked shadow override");
    {
        ModelPose other(36,4);
        Scope cast(0,1,next.data(),0x1100,0,true);
        expect(!draw.mask,"new caster cannot inherit tile history");
    }
    float view[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};
    camera.sample(view);
    // Keep the body centred in the camera while the actor moves ten units.
    view[0][3]=-10;
    expect(camera.sample(view),"camera follows the player");
    poses.begin();
    {
        ModelPose link(35,4);
        Scope cast(0,1,next.data(),0x1100,0,true);
        expect(draw.mask==1 && draw.mid[0].row[0][3]==13.f,"camera not applied twice");
    }
    {
        ModelPose newcomer(100,4);
        { Scope body(0,1,next.data(),0x1100,0); }
        Scope cast(0,1,next.data(),0x1100,0,true);
        expect(!draw.mask,"new actor follows the receiver on a moving camera");
    }
    // Every point of the halfway pose must be at its projected position
    // when the ground moves and turns with the camera.
    view[0][0]=view[2][2]=std::cos(.19f);
    view[0][2]=std::sin(.19f);view[2][0]=-view[0][2];
    expect(camera.sample(view),"small camera orbit");
    poses.begin();
    {
        ModelPose link(35,4);
        Scope cast(0,1,first.data(),0x1100,0,true);
        expect(draw.mask==1,"rotating shadow submitted");
        for(int r=0;r<3;++r)for(int c=0;c<4;++c){
            float seen=c==3?camera.halfway[r][3]:0.f;
            for(int k=0;k<3;++k)seen+=camera.halfway[r][k]*draw.mid[0].row[k][c];
            expect(std::fabs(seen-(first[r][c]+next[r][c])*.5f)<.001f,"rotation alignment");
        }
    }
    camera={};
    const auto origin=pose(1,0,0);
    Vector two[6];
    for(int i=0;i<6;++i)two[i]=origin[i%3];
    const GroundMark a[]={{77,{10,0,-50}},{88,{80,0,-65}}};
    const GroundMark b[]={{88,{72,0,-65}},{77,{24,0,-50}}};
    poses.begin();
    { GroundBatch batch(a);Scope mark(0,3,two,0xaaa0,0);expect(!draw.mask,"simple first frame"); }
    poses.begin();
    {
        GroundBatch batch(b);Scope mark(0,3,two,0xbbb0,0);
        expect(draw.mask==3 && draw.mid[0].row[0][3]==4 && draw.mid[1].row[0][3]==-7,"circles follow owners after reordering");
    }
    expect(!ground && !draw.mask,"no ground or pose on next flat draw");
    paired=false;poses.begin();
    {ModelPose link(35,4);Scope cast(1,1,next.data(),0x1100,0,true);expect(!draw.mask,"stereo has no shadow interpolation");}
    unlocked=false;paired=false;
}

int main() {
    shadows();
    Camera path;
    float view[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};
    expect(!path.request(view,1), "first frame primes the camera");
    for (unsigned lag : {2u,3u,4u}) {
        view[0][3]+=10;
        expect(!path.request(view,lag), "no extra GPU work on a catch-up tick");
        view[0][3]+=2;
        expect(path.request(view,1) && path.halfway[0][3]==-1, "recover in one frame from the last displayed pose");
    }
    view[0][3]+=800;
    expect(!path.request(view,1), "teleport does not blend across a cut");
    expect(!path.request(nullptr,1) && !path.request(view,1), "reload resets the camera");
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

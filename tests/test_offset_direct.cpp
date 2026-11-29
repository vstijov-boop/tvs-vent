// Etaz without the sloped piece (user 2026-11-29): Lmin 0, the two elbows joined directly.
#include "../geometry/OffsetOperation.h"
#include <cstdio>
using namespace tvsOffsetOperation;
static int bad=0;static void yes(bool c,const char* w){if(!c){++bad;std::printf("FAIL %s\n",w);}}
int main(){
    Snapshot s;s.first=tvsOffset::WorldPoint(0,0,0);s.last=tvsOffset::WorldPoint(2000,0,0);s.a=150;s.b=150;s.elevation=2625;s.factor=1;s.end=Last;
    Request r;r.angleDegrees=45;r.ri=75;r.minimumStraight=0;r.minimumProjection=.1;
    const double two=twoElbowRise(75,150,tvsOffset::pi()/4);yes(std::fabs(two-87.867965644)<1e-6,"two-elbow rise 87.87 (user's drawing)");
    r.elevation=2625+88;Plan p=prepare(s,r);   // 0.13 mm more than the rise: snapped, direct
    yes(p.status==Ready&&p.direct&&p.geometry.straightLength==0&&std::fabs(p.acceptedElevation-(2625+two))<1e-9,"88 mm -> direct, level = 2625 + 87.87");
    r.elevation=2625-87.6;p=prepare(s,r);yes(p.status==Ready&&p.direct&&std::fabs(p.acceptedElevation-(2625-two))<1e-9,"0.27 mm under the rise, down: snapped up to the rise");
    r.elevation=2625+150;p=prepare(s,r);yes(p.status==Ready&&!p.direct&&p.geometry.straightLength>10,"150 mm: normal etaz with a sloped piece");
    r.elevation=2625+80;p=prepare(s,r);yes(p.status!=Ready,"80 mm: below two elbows - not possible");
    r.minimumStraight=100;r.elevation=2625+88;p=prepare(s,r);yes(p.status!=Ready&&!p.direct,"Lmin 100 (DEV policy): no direct etaz");
    if(!bad)std::printf("OK\n");
    return bad;
}

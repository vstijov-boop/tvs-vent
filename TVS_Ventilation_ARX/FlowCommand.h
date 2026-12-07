#pragma once
// TVS_PROTOK: air flows from the terminal elements summed to the unit (geometry/FlowNetwork.h).
// Pick the end of the network at the unit; every element on the way gets the sum of the
// terminals behind it. Terminals keep their own flow; those without one can be entered here
// (zoom on each). An etaz / obilazak counts as one element (TVS_MOVE bodies), flex too.
// Nothing is written before the confirmation; TVS labels of changed elements are refreshed.
// Then the velocities: dionice (chains between branchings) above a maximum velocity, listed with
// the size proposals (geometry/DuctSizing.h), then the dialog "Dimenzije dionice" for each
// (SizingDialog.h: m/s, Pa/m, own size) with a zoom between them. "Zadrži ručno" marks the
// dionica (xdata TVS_RUCNO on its ducts, with the chosen size). "Primijeni": the plan of every
// edit (geometry/DionicaPlan.h), a preview with [Da/Ne], then the writes; T komad at the end of
// the dionica: inlet takes the size and a prelaz goes behind the prolaz (TK-O / TK-G: their
// dialog). Dionice are offered farthest from the unit first. Then the network is read again.
#include "TVSMoveCommand.h"
#include "CheckCommand.h"
#include "EquipmentNodes.h"
#include "../TVS_Ventilation_DBX/DuctCaption.h"
#include "../geometry/FlowNetwork.h"
#include "../geometry/DuctSizing.h"
#include "SizingDialog.h"
#include "SizeFollow.h"
#include "../geometry/DionicaPlan.h"
#include "FanCommand.h"
#include "Warnings.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <vector>
namespace tvsFlow {
struct Net {
    std::vector<tvsMove::Node> nodes;
    std::vector<tvsMoveNetwork::Body> bodies;
    std::vector<std::vector<AcDbObjectId> > members;
    std::vector<int> owner;            // node -> element (body) it belongs to
    std::vector<double> old;           // flow in the drawing, per node
    AcDbObjectIdArray labels;
    std::vector<char> linked;          // oprema (EquipmentNodes.h): a linked block, its record below
    std::vector<tvsEquipment::Record> records;
    // rešetka na dnu (splitBottom): nodes [real, size) are made by the readers, not in the drawing
    // (duct pieces, tap junctions); piece[i]: the drawing duct a piece belongs to (also that duct
    // itself), else -1; whole[i]: the drawing ports of a split duct / its grille (planning, joints)
    size_t real;
    std::vector<int> piece;
    std::vector<std::vector<tvsMoveGeometry::Point> > whole;
    Net():real(0){}
};
// Rešetka na dnu (tvsEquipment::Bottom, geometry/EquipmentFlow.h): its port is the tap point on a
// duct axis, not a duct end. For the calculations only (the drawing is not changed) the duct is
// split there: piece A (the duct itself, up to the tap), piece B (a copy, from the tap on) and a tap
// junction (kind tvsEquipmentFlow::tapKind(), id of the grille; ports A side, B side, branch with
// the neck section) between them and the grille, which becomes a zero-length branch (its section =
// the neck: neckA x neckB / round, 0 = the duct). The junction ports lie tapOffset(tol) from the tap
// point, so FlowNetwork joins each pair only. Pieces carry no flow of their own; a piece with
// nothing further on is the closed end beyond the grille (closedEnds). A grille on no duct axis
// (1 mm) stays as it is: not in the network (TVS_PROVJERA reports it).
inline int splitBottom(Net& net,double f,double tol){
    int placed=0;const double reach=1.0/f,s=tvsEquipmentFlow::tapOffset(tol);
    for(size_t g=0;g<net.real;++g){
        if(!net.linked[g]||!net.records[g].terminal()||net.records[g].mount!=tvsEquipment::Bottom||net.nodes[g].ports.size()!=1||net.bodies[g].ports.size()!=1)continue;
        std::vector<tvsEquipmentFlow::Axis> axes;std::vector<int> index;   // plain ducts and the pieces made before
        for(size_t d=0;d<net.nodes.size();++d){const tvsMove::Node& n=net.nodes[d];
            if(n.kind!=1||n.flex||net.owner[d]!=static_cast<int>(d)||!net.members[d].empty()||net.linked[d]||net.bodies[d].ports.size()!=2)continue;
            const tvsMoveGeometry::Point& a=net.bodies[d].ports[0];const tvsMoveGeometry::Point& b=net.bodies[d].ports[1];
            const tvsEquipmentFlow::Axis x={a.x,a.y,b.x,b.y,n.sections.empty()?n.elevation:n.sections[0].elevation};axes.push_back(x);index.push_back(static_cast<int>(d));}
        const tvsMoveGeometry::Point p=net.nodes[g].ports[0];double t=-1;
        const int k=tvsEquipmentFlow::pickDuct(axes,p.x,p.y,net.nodes[g].sections.empty()?p.z:net.nodes[g].sections[0].elevation,reach,t);
        if(k<0)continue;
        const int d=index[k];
        const tvsMoveGeometry::Point a=net.bodies[d].ports[0],b=net.bodies[d].ports[1];
        tvsMoveGeometry::Point u(b.x-a.x,b.y-a.y,0);const double l=u.length();if(!(l>0))continue;u=u*(1.0/l);
        const tvsMoveGeometry::Point x=a+(b-a)*t;   // the tap point on the axis (z between the ends)
        const tvsMoveGeometry::Point xa=x-u*s,xb=x+u*s,xc=x+tvsMoveGeometry::Point(0,0,-s);
        const tvsMoveNetwork::Section duct=net.nodes[d].sections.empty()?tvsMoveNetwork::Section(net.nodes[d].a,net.nodes[d].b,net.nodes[d].round,net.nodes[d].elevation):net.nodes[d].sections[0];
        const tvsEquipment::Record& rec=net.records[g];
        const tvsMoveNetwork::Section neck=rec.neckA>0?tvsMoveNetwork::Section(rec.neckA/f,rec.neckRound?0:rec.neckB/f,rec.neckRound,duct.elevation):duct;
        if(static_cast<size_t>(d)<net.real&&net.whole[d].empty())net.whole[d]=net.bodies[d].ports;
        if(net.whole[g].empty())net.whole[g]=net.bodies[g].ports;
        const int duct0=net.piece[d]>=0?net.piece[d]:d;
        // piece B: a copy of the duct (piece) from the tap on
        tvsMove::Node nb=net.nodes[d];nb.ports.clear();nb.ports.push_back(xb);nb.ports.push_back(b);
        tvsMoveNetwork::Body bb=net.bodies[d];bb.ports=nb.ports;
        // piece A: the duct (piece) up to the tap
        net.nodes[d].ports.resize(2);net.nodes[d].ports[0]=a;net.nodes[d].ports[1]=xa;net.bodies[d].ports[1]=xa;net.piece[d]=duct0;
        // the tap junction
        tvsMove::Node nj=net.nodes[g];nj.kind=tvsEquipmentFlow::tapKind();nj.middle=x;nj.elevation=duct.elevation;
        nj.a=duct.a;nj.b=duct.b;nj.round=duct.round;
        nj.ports.clear();nj.ports.push_back(xa);nj.ports.push_back(xb);nj.ports.push_back(xc);
        nj.axes.clear();nj.axes.push_back(u);nj.axes.push_back(u);nj.axes.push_back(tvsMoveGeometry::Point(0,0,-1));
        nj.sections.clear();nj.sections.push_back(duct);nj.sections.push_back(duct);nj.sections.push_back(neck);
        tvsMoveNetwork::Body bj;bj.ports=nj.ports;bj.axes=nj.axes;bj.sections=nj.sections;
        // the grille: a zero-length branch with the neck
        net.nodes[g].ports[0]=xc;net.bodies[g].ports[0]=xc;net.nodes[g].middle=xc;
        net.nodes[g].sections.assign(1,neck);net.bodies[g].sections.assign(1,neck);
        const tvsMove::Node made[2]={nb,nj};const tvsMoveNetwork::Body body[2]={bb,bj};
        for(int m=0;m<2;++m){net.nodes.push_back(made[m]);net.bodies.push_back(body[m]);net.members.push_back(std::vector<AcDbObjectId>());
            net.owner.push_back(static_cast<int>(net.nodes.size())-1);net.old.push_back(0);net.linked.push_back(0);net.records.push_back(tvsEquipment::Record());
            net.piece.push_back(m==0?duct0:-1);net.whole.push_back(std::vector<tvsMoveGeometry::Point>());}
        ++placed;
    }
    return placed;
}
// the pieces of split ducts (FlowNetwork dropDeadEnds)
inline std::vector<char> pieces(const Net& net){std::vector<char> p(net.piece.size(),0);for(size_t i=0;i<p.size();++i)p[i]=net.piece[i]>=0;return p;}
// after every solve: the closed duct end beyond a rešetka na dnu leaves the network
inline void closedEnds(const Net& net,tvsFlowNetwork::Result& r,int root){tvsFlowNetwork::dropDeadEnds(r,pieces(net),root);}
// a split duct: its reached piece with the largest flow (the flow of the drawing duct), else i
inline int pieceOf(const Net& net,const tvsFlowNetwork::Result& r,int i){
    int best=i;if(i<0||i>=static_cast<int>(net.piece.size())||net.piece[i]<0)return i;
    for(size_t j=net.real;j<net.piece.size()&&j<r.reached.size();++j)
        if(net.piece[j]==i&&r.reached[j]&&(best<0||!r.reached[best]||r.flow[j]>r.flow[best]))best=static_cast<int>(j);
    return best;
}
// the element of the picked object and its port nearest to (x, y) in plan; a split duct has
// several pieces: the one with the nearest port
inline bool rootOf(const Net& net,const AcDbObjectId& id,double x,double y,int& root,int& port){
    root=-1;port=-1;double nearest=0;
    for(size_t i=0;i<net.nodes.size();++i){if(net.nodes[i].id!=id)continue;const int o=net.owner[i];if(o<0||o>=static_cast<int>(net.bodies.size()))continue;
        for(size_t p=0;p<net.bodies[o].ports.size();++p){const double d=std::hypot(net.bodies[o].ports[p].x-x,net.bodies[o].ports[p].y-y);
            if(port<0||d<nearest){root=o;port=static_cast<int>(p);nearest=d;}}}
    return root>=0;
}
inline bool read(AcDbDatabase* db,double tol,Net& net){
    if(!tvsMove::snapshot(db,net.nodes,net.labels))return false;
    const size_t tvs=net.nodes.size();std::vector<tvsEquipment::Record> recs;
    if(!tvsEquipmentNodes::append(db,net.nodes,&recs,tol))return false;   // oprema: after the TVS elements
    tvsMove::bodiesFor(net.nodes,net.bodies,net.members,tol);
    const size_t n=net.nodes.size();
    for(size_t i=0;i<n;++i)if(net.nodes[i].flex){net.bodies[i].ports=net.nodes[i].ports;}   // flex carries the flow too
    net.owner.resize(n);for(size_t i=0;i<n;++i)net.owner[i]=static_cast<int>(i);
    for(size_t i=0;i<n;++i)for(size_t k=0;k<net.members[i].size();++k)
        for(size_t j=0;j<n;++j)if(net.nodes[j].id==net.members[i][k])net.owner[j]=static_cast<int>(i);
    net.old.assign(n,0);net.linked.assign(n,0);net.records.assign(n,tvsEquipment::Record());
    for(size_t i=tvs;i<n&&i-tvs<recs.size();++i){net.linked[i]=1;net.records[i]=recs[i-tvs];if(recs[i-tvs].terminal())net.old[i]=recs[i-tvs].qTerminal;}
    for(size_t i=0;i<tvs;++i){AcDbObjectPointer<AcDbEntity> e(net.nodes[i].id,AcDb::kForRead);
        if(e.openStatus()!=Acad::eOk)return false;
        if(TVS_Entity* t=TVS_Entity::cast(e.object()))net.old[i]=t->get_Flow();}
    net.real=n;net.piece.assign(n,-1);net.whole.assign(n,std::vector<tvsMoveGeometry::Point>());
    splitBottom(net,tvsUnits::factor(db),tol);   // rešetka na dnu: the duct split at the tap point
    return true;
}
// Ventilator u mreži (user 2026-11-27): TVS_PROTOK / TVS_PAD started on a fan compute each side on
// its own - the fan's port on the other side is "cut" (moved far away, so nothing touches it) and is
// the root port: the walk goes out through the side's port only. id: the fan block, port: the cut one.
struct FanCut {AcDbObjectId id;int port;FanCut():port(-1){}};
inline FanCut& fanCut(){static FanCut c;return c;}
struct FanScope {FanScope(const AcDbObjectId& id,int port){fanCut().id=id;fanCut().port=port;}~FanScope(){fanCut()=FanCut();}};
// the picked element is a linked fan with its suction port chosen
inline bool fanAt(const Net& net,int i,int& suction){
    suction=-1;if(i<0||i>=static_cast<int>(net.linked.size())||!net.linked[i])return false;
    const tvsEquipment::Record& r=net.records[i];if(!tvsFan::isFan(r))return false;suction=r.suction;return true;
}
// a fan somewhere in the reached part of the network (started elsewhere: its sides would mix)
inline int fanIn(const Net& net,const std::vector<char>& reached){
    for(size_t i=0;i<net.linked.size()&&i<reached.size();++i)if(net.linked[i]&&reached[i]&&tvsFan::isFan(net.records[i]))return static_cast<int>(i);
    return -1;
}
// whole: the drawing as it is (split ducts with their own ports, no pieces / tap junctions) - for
// the joint checks of "Primijeni"
inline void elements(const Net& net,std::vector<tvsFlowNetwork::Element>& out,bool whole=false){
    out.assign(net.bodies.size(),tvsFlowNetwork::Element());
    for(size_t i=0;i<net.bodies.size();++i){
        if(net.owner[i]!=static_cast<int>(i))continue;   // member of an etaz / obilazak: no ports of its own
        if(whole&&i>=net.real)continue;
        const std::vector<tvsMoveGeometry::Point>& ps=whole&&i<net.whole.size()&&!net.whole[i].empty()?net.whole[i]:net.bodies[i].ports;
        for(size_t p=0;p<ps.size();++p){const tvsMoveGeometry::Point& q=ps[p];out[i].ports.push_back(tvsFlowNetwork::P(q.x,q.y,q.z));}
        out[i].flow=!whole&&i<net.piece.size()&&net.piece[i]>=0?0:net.old[i];   // a duct piece has no flow of its own
        if(!whole&&fanCut().port>=0&&net.linked[i]&&net.nodes[i].id==fanCut().id&&fanCut().port<static_cast<int>(out[i].ports.size())){
            out[i].ports[fanCut().port].x+=1e9;out[i].ports[fanCut().port].y+=1e9;}   // the other side of the fan: left out
    }
}
// koljeno gore / dolje: its ports carry the elevation in z, the duct ends often do not; joined
// when they meet in plan (only these elbows, only for the calculation: TVS_PROTOK, TVS_PAD, TVS_DPD_IZVOZ)
inline void verticalJoints(const Net& net,std::vector<tvsFlowNetwork::Element>& el,double tol){
    for(size_t i=0;i<net.bodies.size()&&i<el.size()&&i<net.real;++i){
        int only=-1,count=0;for(size_t j=0;j<net.nodes.size();++j)if(net.owner[j]==static_cast<int>(i)){only=static_cast<int>(j);++count;}
        if(count!=1||net.linked[only])continue;
        {AcDbObjectPointer<TVS_TAP> t(net.nodes[only].id,AcDb::kForRead);if(t.openStatus()!=Acad::eOk||t->get_Form()==Form_Direct)continue;}
        for(size_t p=0;p<el[i].ports.size();++p){bool done=false;
            for(size_t k=0;k<el.size()&&!done;++k){if(k==i)continue;
                for(size_t q=0;q<el[k].ports.size();++q){if(std::hypot(el[k].ports[q].x-el[i].ports[p].x,el[k].ports[q].y-el[i].ports[p].y)<=tol&&std::fabs(el[k].ports[q].z-el[i].ports[p].z)>tol){el[i].ports[p].z=el[k].ports[q].z;done=true;break;}}}}}
}
inline const wchar_t* name(const tvsMove::Node& n,bool assembly){return assembly?L"etaž / obilazak":tvsCheck::kindName(n);}
inline const wchar_t* name(const Net& net,int i){return i>=0&&i<static_cast<int>(net.linked.size())&&net.linked[i]?tvsEquipment::kindName(net.records[i].kind):name(net.nodes[i],!net.members[i].empty());}
// Oprema: a linked terminal takes its record flow, without one the flow written on the duct it sits
// on (geometry/EquipmentFlow.h); both and different: the record wins, with a warning. Solves again
// when a flow changed. Returns the number of such conflicts.
inline int equipmentFlows(const Net& net,std::vector<tvsFlowNetwork::Element>& el,tvsFlowNetwork::Result& r,int root,int port,double tol,const wchar_t* command,bool quiet=false){
    if(r.error!=tvsFlowNetwork::Ok)return 0;
    std::vector<int> kids(el.size(),0);for(size_t i=0;i<el.size()&&i<r.parent.size();++i)if(r.reached[i]&&r.parent[i]>=0)++kids[r.parent[i]];
    bool changed=false;int conflicts=0;
    for(size_t i=0;i<net.linked.size()&&i<el.size();++i){
        if(!net.linked[i]||!net.records[i].terminal()||!r.reached[i]||static_cast<int>(i)==root)continue;
        const int p=r.parent[i];double duct=0;   // the flow on the duct before the link: a duct / flex with nothing else on it
        if(p>=0&&kids[p]==1&&net.members[p].empty()&&!net.linked[p]&&net.piece[p]<0&&(net.nodes[p].kind==1||net.nodes[p].flex))duct=net.old[p];
        bool conflict=false;const double q=tvsEquipmentFlow::terminalFlow(net.records[i].qTerminal,duct,conflict);
        if(conflict&&++conflicts&&!quiet){
            acutPrintf(L"\n%ls: %ls %ls – protok u opremi %.0f m³/h, na kanalu %.0f m³/h; uzet protok opreme.",command,tvsEquipment::kindName(net.records[i].kind),net.records[i].tag.c_str(),net.records[i].qTerminal,duct);}
        if(std::fabs(el[i].flow-q)>1e-9){el[i].flow=q;changed=true;}}
    if(changed)r=tvsFlowNetwork::solve(el,root,port,tol);
    closedEnds(net,r,root);   // rešetka na dnu: the closed duct end beyond it
    return conflicts;
}
inline tvsMoveGeometry::Point centre(const tvsFlowNetwork::Element& e){
    tvsMoveGeometry::Point c(0,0,0);if(e.ports.empty())return c;
    for(size_t p=0;p<e.ports.size();++p){c.x+=e.ports[p].x;c.y+=e.ports[p].y;}
    c.x/=e.ports.size();c.y/=e.ports.size();return c;
}
inline std::vector<AcDbObjectId> idsOf(const Net& net,int i){
    if(!net.members[i].empty())return net.members[i];
    return std::vector<AcDbObjectId>(1,net.nodes[i].id);
}
inline void problem(const Net& net,const tvsFlowNetwork::Result& r,double f){
    switch(r.error){
    case tvsFlowNetwork::RootJoined:acutPrintf(L"\nTVS_PROTOK: izabrani kraj je spojen sa drugim elementom. Izaberite slobodan kraj mreže – onaj koji ide na jedinicu.");break;
    case tvsFlowNetwork::Ambiguous:acutPrintf(L"\nTVS_PROTOK: na tački X=%.0f Y=%.0f sastaje se više od dva kraja – spoj nije jednoznačan (TVS_PROVJERA). Ništa nije upisano.",r.where.x*f,r.where.y*f);break;
    case tvsFlowNetwork::Cycle:acutPrintf(L"\nTVS_PROTOK: mreža je zatvorena u petlju kod X=%.0f Y=%.0f – protoci se ne mogu jednoznačno sabrati. Ništa nije upisano.",r.where.x*f,r.where.y*f);break;
    default:acutPrintf(L"\nTVS_PROTOK: kraj mreže nije prepoznat.");break;
    }
    if(r.problem>=0){std::vector<AcDbObjectId> ids=idsOf(net,r.problem);tvsCheck::zoom(r.where.x,r.where.y,3000.0/f);tvsCheck::select(ids);}
}
// highest velocity on a duct (m/s) of the network, for the summary
inline void fastest(const Net& net,const tvsFlowNetwork::Result& r,double f){
    double best=0;int at=-1;
    for(size_t i=0;i<net.nodes.size();++i){const int o=net.owner[i];if(!r.reached[o]||net.nodes[i].kind!=1)continue;
        const double v=tvsDuctCaption::velocity(r.flow[o],net.nodes[i].a*f,net.nodes[i].b*f,net.nodes[i].round);
        if(v>best){best=v;at=static_cast<int>(i);}}
    if(at<0)return;const tvsMove::Node& n=net.nodes[at];
    if(n.round)acutPrintf(L"\n  najveća brzina u kanalu: %.2f m/s (Ø%.0f, %.0f m³/h).",best,n.a*f,r.flow[net.owner[at]]);
    else acutPrintf(L"\n  najveća brzina u kanalu: %.2f m/s (%.0f×%.0f, %.0f m³/h).",best,n.a*f,n.b*f,r.flow[net.owner[at]]);
}
inline double& maximumVelocity(){static double v=5.0;return v;}
inline int& sizingMode(){static int m=0;return m;}   // dialog: 0 height kept, 1 width : height <= 4
const wchar_t* const lockApp=L"TVS_RUCNO";
// "ručno" on a duct: xdata TVS_RUCNO (1070 = 1, 1040 width, 1040 height, 0 = round), the size
// the user chose for the dionica (mm). No proposal for it any more; its velocity is shown.
struct Manual {bool on;double a,b;Manual():on(false),a(0),b(0){}};
inline Manual manualOf(const AcDbObjectId& id){
    Manual m;AcDbObjectPointer<AcDbEntity> e(id,AcDb::kForRead);if(e.openStatus()!=Acad::eOk)return m;
    resbuf* x=e->xData(lockApp);if(!x)return m;int reals=0;
    for(resbuf* r=x;r;r=r->rbnext){if(r->restype==1070&&r->resval.rint==1)m.on=true;
        if(r->restype==1040){if(reals==0)m.a=r->resval.rreal;else if(reals==1)m.b=r->resval.rreal;++reals;}}
    acutRelRb(x);return m;
}
inline bool setManual(const AcDbObjectId& id,const Manual& m){
    acdbRegApp(lockApp);
    AcDbObjectPointer<AcDbEntity> e(id,AcDb::kForWrite);if(e.openStatus()!=Acad::eOk)return false;
    resbuf* x=m.on?acutBuildList(1001,lockApp,1070,1,1040,m.a,1040,m.b,0):acutBuildList(1001,lockApp,0);if(!x)return false;
    const Acad::ErrorStatus es=e->setXData(x);acutRelRb(x);return es==Acad::eOk;
}
struct Dionica {std::vector<AcDbObjectId> ducts,all;int worst,depth;double flow,v;bool round;Manual manual;double a,b;tvsDuctSizing::Size width,both;};
inline void sizeText(wchar_t* out,size_t n,bool round,double a,double b){
    if(round)swprintf_s(out,n,L"Ø%.0f",a);else swprintf_s(out,n,L"%.0f×%.0f",a,b);
}
inline void describe(const Dionica& d,int k,int count,double vmax){
    wchar_t now[32],w[32],h[32];sizeText(now,32,d.round,d.a,d.b);
    acutPrintf(L"\n  %d/%d: %ls, %.0f m³/h, %.2f m/s",k,count,now,d.flow,d.v);
    if(d.manual.on){
        if(d.manual.a>0){const bool rd=!(d.manual.b>0);sizeText(w,32,rd,d.manual.a,d.manual.b);
            const double v=tvsDuctSizing::velocity(d.flow,d.manual.a,d.manual.b,rd);
            acutPrintf(L" – ručno: %ls, %.2f m/s%ls",w,v,v>vmax+1e-9?L" (i dalje iznad)":L"");}
        else acutPrintf(L" – ručno (zadržana sadašnja dimenzija)");
        return;}
    if(d.round){if(d.width.ok){sizeText(w,32,true,d.width.a,0);acutPrintf(L" → %ls (%.2f m/s)",w,d.width.v);}else acutPrintf(L" → nema standardnog prečnika");return;}
    if(d.width.ok){sizeText(w,32,false,d.width.a,d.width.b);acutPrintf(L" → širina: %ls (%.2f m/s)",w,d.width.v);}else acutPrintf(L" → širina: nema do 3000 mm");
    if(d.both.ok){sizeText(h,32,false,d.both.a,d.both.b);acutPrintf(L"; š×v: %ls (%.2f m/s)",h,d.both.v);}
}
// Dionice of the network above vmax (manual ones too, marked), farthest from the unit first.
struct ApplyRequest {std::vector<int> groups;AcDbObjectId worst;double a,b;bool round;int index;ApplyRequest():a(0),b(0),round(false),index(0){}};
// true: "Primijeni" asked (request filled); the caller applies, reads the network again and calls again.
inline bool velocities(const Net& net,const tvsFlowNetwork::Result& r,const std::vector<tvsFlowNetwork::Element>& el,double f,UINT sizingDialog,bool ask,ApplyRequest& request,int startAt=0){
    if(ask){acedInitGet(RSG_NOZERO|RSG_NONEG,L"Ne");double v=maximumVelocity();wchar_t prompt[120];
     swprintf_s(prompt,120,L"\nProvjera brzina – najveća brzina [m/s] ili [Ne] <%.1f>: ",maximumVelocity());
     const int g=acedGetReal(prompt,&v);
     if(g==RTCAN||g==RTKWORD)return false;if(g==RTNORM)maximumVelocity()=v;}
    const double vmax=maximumVelocity();
    std::vector<int> group;const int count=tvsDuctSizing::dionice(r.parent,r.reached,group);
    // rešetka na dnu: a split duct is one drawing duct, in the dionica of its piece with the largest flow
    for(size_t i=0;i<net.real&&i<group.size();++i)if(net.piece[i]==static_cast<int>(i)){const int o=pieceOf(net,r,static_cast<int>(i));if(o!=static_cast<int>(i))group[i]=group[o];}
    std::vector<Dionica> all(count);for(int g=0;g<count;++g){all[g].worst=-1;all[g].v=0;}
    for(size_t i=0;i<net.real;++i){const int o=net.owner[i];if(o>=0&&group[o]>=0)all[group[o]].all.push_back(net.nodes[i].id);}
    for(size_t i=0;i<net.real;++i){const tvsMove::Node& n=net.nodes[i];
        if(net.owner[i]!=static_cast<int>(i)||!net.members[i].empty()||n.kind!=1||n.flex||group[i]<0)continue;
        Dionica& d=all[group[i]];d.ducts.push_back(n.id);{const Manual m=manualOf(n.id);if(m.on&&!d.manual.on)d.manual=m;}
        const double q=r.flow[pieceOf(net,r,static_cast<int>(i))];
        const double v=tvsDuctSizing::velocity(q,n.a*f,n.b*f,n.round);
        if(d.worst<0||v>d.v){d.worst=static_cast<int>(i);d.v=v;d.flow=q;d.round=n.round;d.a=n.a*f;d.b=n.round?0:n.b*f;}}
    std::vector<Dionica> fast;
    for(int g=0;g<count;++g){Dionica& d=all[g];if(d.worst<0||d.v<=vmax+1e-9)continue;
        if(d.round)d.width=tvsDuctSizing::diameter(d.flow,vmax);
        else{d.width=tvsDuctSizing::widthOnly(d.flow,d.b,vmax);d.both=tvsDuctSizing::widthHeight(d.flow,d.b,vmax);}
        fast.push_back(d);}
    // farthest from the unit first (then fastest): a dionica is changed before the one feeding it
    for(size_t k=0;k<fast.size();++k){int d=0;for(int i=fast[k].worst;i>=0&&d<100000;i=r.parent[i])++d;fast[k].depth=d;}
    std::sort(fast.begin(),fast.end(),[](const Dionica& x,const Dionica& y){return x.depth!=y.depth?x.depth>y.depth:x.v>y.v;});
    if(fast.empty()){acutPrintf(L"\nTVS_PROTOK: sve dionice su do %.1f m/s.",vmax);return false;}
    int manual=0;for(size_t k=0;k<fast.size();++k)if(fast[k].manual.on)++manual;
    acutPrintf(L"\nTVS_PROTOK: brzina iznad %.1f m/s u %d dionica (ručno: %d):",vmax,static_cast<int>(fast.size()),manual);
    for(size_t k=0;k<fast.size()&&k<50;++k)describe(fast[k],static_cast<int>(k)+1,static_cast<int>(fast.size()),vmax);
    if(fast.size()>50)acutPrintf(L"\n  ... još %d",static_cast<int>(fast.size())-50);
    // dialog per dionica (SizingDialog.h); between two the drawing zooms on the next one
    int at=startAt>=0&&startAt<static_cast<int>(fast.size())?startAt:0;
    for(;;){Dionica& d=fast[at];
        const tvsFlowNetwork::Element& e=el[d.worst];tvsMoveGeometry::Point c(0,0,0);
        for(size_t p=0;p<e.ports.size();++p){c.x+=e.ports[p].x/e.ports.size();c.y+=e.ports[p].y/e.ports.size();}
        tvsCheck::zoom(c.x,c.y,3000.0/f);tvsCheck::select(d.ducts);acedUpdateDisplay();
        tvsSizingDialog::Input in;in.index=at+1;in.count=static_cast<int>(fast.size());in.flow=d.flow;in.a=d.a;in.b=d.b;in.round=d.round;
        in.manual=d.manual.on;in.manualA=d.manual.a;in.manualB=d.manual.b;in.ducts=static_cast<int>(d.ducts.size());
        tvsSizingDialog::Result def;def.vmax=maximumVelocity();def.mode=sizingMode();
        const tvsSizingDialog::Result res=tvsSizingDialog::show(in,def,sizingDialog);
        if(res.vmax>0)maximumVelocity()=res.vmax;if(!d.round)sizingMode()=res.mode;
        if(res.action==tvsSizingDialog::Close)break;
        if(res.action==tvsSizingDialog::Apply){
            request.groups=group;request.worst=net.nodes[d.worst].id;request.a=res.size.a;request.b=res.size.b;request.round=!(res.size.b>0);request.index=at;
            acedSSSetFirst(NULL,NULL);return true;}
        if(res.action==tvsSizingDialog::Keep||res.action==tvsSizingDialog::Remove){
            Manual m;m.on=res.action==tvsSizingDialog::Keep;if(m.on){m.a=res.size.a;m.b=res.size.b;}
            int done=0;for(size_t k=0;k<d.ducts.size();++k)if(setManual(d.ducts[k],m))++done;
            if(done<static_cast<int>(d.ducts.size()))acutPrintf(L"\nOznaka nije upisana u %d kanala (zaključan sloj?).",static_cast<int>(d.ducts.size())-done);
            d.manual=m;describe(d,at+1,static_cast<int>(fast.size()),maximumVelocity());
            if(res.action==tvsSizingDialog::Remove)continue;   // stays on the dionica, now with proposals
            if(fast.size()==1)break;
        }
        if(res.action==tvsSizingDialog::Previous){at=at>0?at-1:static_cast<int>(fast.size())-1;continue;}
        at=(at+1)%static_cast<int>(fast.size());
    }
    acedSSSetFirst(NULL,NULL);return false;
}
// "Primijeni" (design: Fable 5.2 review): geometry/DionicaPlan.h decides every edit from the
// snapshot; here they are shown, confirmed and executed with the proven writers (elbow / T komad
// fields as applyRun, tvsTeePort::ensure, prelazBehind, openArriving), then the joints are checked.
// v1: width / diameter only (height and shape changes are refused), the part of the fastest size.
namespace planUse {
inline AcDbDatabase*& db(){static AcDbDatabase* d=NULL;return d;}
inline double& factor(){static double f=1;return f;}
inline double prelazLength(const tvsDionicaPlan::Section& a,const tvsDionicaPlan::Section& b){
    tvsTeePort::Section x,y;x.a=a.a;x.b=a.b;x.round=a.round;y.a=b.a;y.b=b.b;y.round=b.round;
    return tvsTeePort::prelazLength(db(),x,y,factor());
}
inline tvsDionicaPlan::P pt(const AcGePoint3d& p){return tvsDionicaPlan::P(p.x,p.y,p.z);}
inline tvsDionicaPlan::P pt(const tvsMoveGeometry::Point& p){return tvsDionicaPlan::P(p.x,p.y,p.z);}
inline tvsDionicaPlan::P unit(const AcGeVector3d& v){AcGeVector3d u=v;u.z=0;if(u.length()<1e-12)return tvsDionicaPlan::P();u.normalize();return tvsDionicaPlan::P(u.x,u.y,0);}
}
inline void planItems(const Net& net,const std::vector<int>& groups,double f,std::vector<tvsDionicaPlan::Item>& items){
    using namespace tvsDionicaPlan;
    const size_t n=net.nodes.size();items.assign(n,Item());
    for(size_t i=0;i<n;++i){Item& it=items[i];const tvsMove::Node& nd=net.nodes[i];
        if(net.owner[i]!=static_cast<int>(i))continue;   // member of an etaz / obilazak: no ports of its own
        if(i>=net.real)continue;                           // rešetka na dnu: pieces / tap junctions are not in the drawing
        it.group=i<groups.size()?groups[i]:-1;
        const std::vector<tvsMoveGeometry::Point>& ps=net.whole[i].empty()?net.bodies[i].ports:net.whole[i];   // a split duct: its drawing ends
        for(size_t p=0;p<ps.size();++p)it.ports.push_back(planUse::pt(ps[p]));
        const Section own(nd.a,nd.round?0:nd.b,nd.round);
        it.s.assign(it.ports.size(),own);
        for(size_t p=0;p<nd.sections.size()&&p<it.s.size();++p)it.s[p]=Section(nd.sections[p].a,nd.sections[p].round?0:nd.sections[p].b,nd.sections[p].round);
        if(!net.members[i].empty()){it.kind=Assembly;continue;}   // etaz / obilazak: boundary in v1
        if(nd.flex)continue;
        AcDbObjectPointer<AcDbEntity> e(nd.id,AcDb::kForRead);if(e.openStatus()!=Acad::eOk)continue;
        if(nd.kind==1&&tvsSizeFollow::plainDuct(e.object())){it.kind=Duct;it.plain=it.ports.size()==2;}
        else if(const TVS_TAP* t=TVS_TAP::cast(e.object())){
            if(nd.kind!=2||nd.segmented||!tvsSizeFollow::plainElbow(e.object())||it.ports.size()!=2)continue;
            it.kind=Elbow;it.middle=planUse::pt(t->MiddlePoint);it.sweep=t->Swectangle;
            const tvsSizeFollow::ElbowRule r=tvsSizeFollow::elbowRule(t,nd.round);
            if(nd.round){if(r.typeRound==RadiusTypeRound_RadiusVariable){it.rule=Variable;it.k=r.k;it.plain=true;}
                else if(r.typeRound==RadiusTypeRound_RadiusConstant){it.rule=Constant;it.k=r.constant;it.plain=true;}}
            else{if(r.typeRect==RadiusTypeRect_RadiusVariable){it.rule=Variable;it.k=r.k;it.plain=true;}
                else if(r.typeRect==RadiusTypeRect_RadiusConstant){it.rule=Constant;it.k=r.constant;it.plain=true;}
                else if(r.typeRect!=RadiusTypeRect_RadiusSpecific){it.rule=Fixed;it.plain=true;}}}
        else if(const TVS_TRANS* t=TVS_TRANS::cast(e.object())){
            if(it.ports.size()!=2)continue;it.kind=Prelaz;
            it.s[0]=Section(t->SizeAp1,t->ThisRoundp1?0:t->SizeBp1,t->ThisRoundp1);it.s[1]=Section(t->SizeAp2,t->ThisRoundp2?0:t->SizeBp2,t->ThisRoundp2);
            it.aligned=t->TransType==2||t->TransType==3;}   // the far end moves with a new width
        else if(const TVS_WYE* w=TVS_WYE::cast(e.object())){
            const tvsTeeFit::Ports ps=tvsTeeFit::ports(w);if(!ps.ok)continue;
            it.kind=Tee;it.ports.clear();it.s.clear();
            for(int k=0;k<3;++k){it.ports.push_back(planUse::pt(ps.p[k]));tvsTeePort::Port q;
                if(tvsTeePort::port(w,k,q))it.s.push_back(Section(q.s.a,q.s.b,q.s.round));else it.s.push_back(own);}
            const int type=tvsTeePort::type(w);it.tee=type==tvsTee::Branch?Branch:type==tvsTee::Pants?Pants:type==tvsTee::Tap?Tap:Plain;
            it.base=planUse::pt(w->Basepoint);it.u=planUse::unit(w->Vectpr);it.v=planUse::unit(w->Vectotv);it.lengthPl=w->LengthPl;it.tapMin=tvsTeeData::tapMinimumMm()/f;}
    }
}
inline const wchar_t* issueText(int code){
    using namespace tvsDionicaPlan;
    switch(code){
    case Ambiguous:return L"više od dva kraja u jednoj tački (TVS_PROVJERA)";
    case NotDuct:return L"izabrani element nije običan kanal";
    case SameAlready:return L"dionica već ima tu dimenziju";
    case WorstTooShort:return L"kanal je prekratak za prelaze koji trebaju";
    case ElbowKept:return L"koljeno ostaje staro (na njemu nije kanal dionice), prelaz ide u susjedni kanal";
    case DuctKept:return L"kratak kanal ostaje star (nema mjesta za prelaz)";
    case TeeKept:return L"T komad ostaje (iza njega nije kanal koji može da prati), prelaz ispred njega";
    case AlignedPrelaz:return L"prelaz poravnat uz jednu stranu ostaje, umeće se novi prelaz";
    case UnknownNeighbour:return L"susjed nepoznate dimenzije, provjerite spoj";
    case PartLeft:return L"dio dionice druge dimenzije ostaje kakav je";
    case DialogNoRoom:return L"za TK-O / TK-G možda nema mjesta za prelaz";
    default:return L"";}
}
// Joints of the resized ducts that were joined before and are not now (plan, tol).
inline int brokenJoints(AcDbDatabase* db,double tol,const std::vector<AcDbObjectId>& ids,const std::vector<int>& joinedBefore,tvsDionicaPlan::P& where){
    Net net;if(!read(db,tol,net))return -1;std::vector<tvsFlowNetwork::Element> el;elements(net,el,true);   // the drawing (rešetka na dnu: not split)
    std::vector<std::vector<std::vector<std::pair<int,int> > > > c;tvsFlowNetwork::contacts(el,tol,c);
    int broken=0;
    for(size_t k=0;k<ids.size();++k){int i=-1;for(size_t j=0;j<net.real&&i<0;++j)if(net.nodes[j].id==ids[k])i=static_cast<int>(j);if(i<0)continue;
        int joined=0;for(size_t p=0;p<c[i].size();++p)if(!c[i][p].empty())++joined;else where=el[i].ports[p];
        if(joined<joinedBefore[k])broken+=joinedBefore[k]-joined;}
    return broken;
}
inline bool applySize(AcDbDatabase* db,const Net& net,double f,double tol,const ApplyRequest& q,std::set<AcDbObjectId>& written){
    using namespace tvsDionicaPlan;
    std::vector<Item> items;planItems(net,q.groups,f,items);
    int worst=-1;for(size_t i=0;i<net.real&&worst<0;++i)if(net.nodes[i].id==q.worst)worst=static_cast<int>(i);
    if(worst<0||items[worst].kind!=Duct){acutPrintf(L"\nPrimijeni: kanal dionice nije prepoznat.");return false;}
    const Section was=items[worst].s[0],S(q.a/f,q.round?0:q.b/f,q.round);
    if(was.round!=S.round){acutPrintf(L"\nPrimijeni: promjena oblika (pravougaoni / okrugli) još nije podržana – Zadrži ručno i promijenite ručno.");return false;}
    if(!S.round&&std::fabs(S.b-was.b)>1e-6){acutPrintf(L"\nPrimijeni: promjena visine (vrh ostaje) dolazi u sljedećoj verziji – izaberite H = const ili ručno.");return false;}
    planUse::db()=db;planUse::factor()=f;
    Request rq;rq.worst=worst;rq.size=S;rq.scope=SameSize;rq.tol=tol;rq.minDuct=50.0/f;rq.prelazLength=&planUse::prelazLength;
    const Plan pl=plan(items,rq);
    // preview
    wchar_t from[32],to[32];sizeText(from,32,was.round,was.a*f,was.b*f);sizeText(to,32,S.round,S.a*f,S.b*f);
    acutPrintf(L"\nPrimijeni %ls → %ls:",from,to);
    for(size_t k=0;k<pl.issues.size();++k){const Issue& x=pl.issues[k];
        acutPrintf(L"\n  %ls %ls (X=%.0f Y=%.0f)",x.level==Block?L"NE MOŽE:":x.level==Warning?L"pažnja:":L"–",issueText(x.code),x.at.x*f,x.at.y*f);}
    if(!pl.ok){acutPrintf(L"\nNišta nije promijenjeno.");return false;}
    acutPrintf(L"\n  kanala %d, koljena %d, T komad ulaz/ogranak %d, prelaza: novih %d, preuzima dimenziju %d, uklanja se %d; dijalog TK-O / TK-G %d.",
               pl.count(DuctSize),pl.count(ElbowSize),pl.count(TeeMain)+pl.count(TeeBranch),pl.count(PrelazInsert),pl.count(PrelazEnd),pl.count(PrelazRemove),pl.count(TeeDialog));
    {acedInitGet(0,L"Da Ne");ACHAR kw[8]=L"";const int k=acedGetKword(L"\nPrimijeniti? [Da/Ne] <Da>: ",kw,8);
     if(k==RTCAN||(k==RTNORM&&_wcsicmp(kw,L"Ne")==0)){acutPrintf(L"\nNišta nije promijenjeno.");return false;}}
    // joints of the resized ducts now, for the check afterwards
    std::vector<AcDbObjectId> resizedIds;std::vector<int> joinedBefore;
    {std::vector<tvsFlowNetwork::Element> el;elements(net,el,true);std::vector<std::vector<std::vector<std::pair<int,int> > > > c;tvsFlowNetwork::contacts(el,tol,c);
     for(size_t k=0;k<pl.resized.size();++k){const int i=pl.resized[k];if(items[i].kind!=Duct)continue;resizedIds.push_back(net.nodes[i].id);
        int j=0;for(size_t p=0;p<c[i].size();++p)if(!c[i][p].empty())++j;joinedBefore.push_back(j);}}
    const bool wasApplying=tvsSizeFollow::applying();tvsSizeFollow::applying()=true;
    tvsTeeDialog::FollowHook hook=tvsTeeDialog::followHook();tvsTeeDialog::followHook()=NULL;   // no run dialog from a T komad dialog here
    std::vector<std::pair<tvsDionicaPlan::P,tvsDionicaPlan::P> > moves;   // ports of the rigid members: before -> after
    int failed=0;
    auto id=[&](int i){return net.nodes[i].id;};
    for(size_t k=0;k<pl.edits.size();++k){const Edit& x=pl.edits[k];
        switch(x.op){
        case ElbowSize:{AcDbObjectPointer<TVS_TAP> t(id(x.item),AcDb::kForWrite);if(t.openStatus()!=Acad::eOk){++failed;break;}
            t->put_SizeA(S.a);if(!S.round)t->put_SizeB(S.b);t->recordGraphicsModified();
            tvsMove::Node after;if(tvsMove::describe(t.object(),after)&&after.ports.size()==2)
                for(int m=0;m<2;++m)moves.push_back(std::make_pair(items[x.item].ports[m],planUse::pt(after.ports[m])));
            written.insert(id(x.item));break;}
        case TeeMain:case TeeBranch:{AcDbObjectPointer<TVS_WYE> w(id(x.item),AcDb::kForWrite);if(w.openStatus()!=Acad::eOk){++failed;break;}
            tvsTeeData::Record r;const bool typed=tvsTeeData::read(w.object(),r);
            w->assertWriteEnabled();
            if(x.op==TeeMain){w->SizeApr=S.a;w->SizeBpr=S.round?0:S.b;}
            else{const bool cone=typed&&tvsTeeCommand::conicalOf(r,w->SizeAotv);
                w->SizeAotv=S.a;w->SizeBotv=S.round?0:S.b;if(typed&&r.type==tvsTee::Tap){tvsTeeCommand::tapRecord(r,S.a,S.round,cone,f);w->LengthPl=r.l;}}
            if(typed)tvsTeeData::write(w.object(),r);
            if(typed)tvsTeeFit::lateralLength(w.object(),r);   // kosa stucna
            w->recordGraphicsModified();
            const tvsTeeFit::Ports ps=tvsTeeFit::ports(w.object());
            if(ps.ok)for(int m=0;m<3;++m)moves.push_back(std::make_pair(items[x.item].ports[m],planUse::pt(ps.p[m])));
            written.insert(id(x.item));break;}
        case DuctSize:{AcDbObjectPointer<TVS_Pipe> p(id(x.item),AcDb::kForWrite);if(p.openStatus()!=Acad::eOk){++failed;break;}
            p->put_SizeA(S.a);p->put_SizeB(S.round?0:S.b);p->recordGraphicsModified();written.insert(id(x.item));break;}
        case DuctEnd:{tvsDionicaPlan::P target=x.to;const tvsDionicaPlan::P& now=items[x.item].ports[x.port];
            for(size_t m=0;m<moves.size();++m)if(dist(moves[m].first,now)<=tol){target=moves[m].second;break;}   // the real port, not the plan's
            AcDbObjectPointer<TVS_Pipe> p(id(x.item),AcDb::kForWrite);if(p.openStatus()!=Acad::eOk){++failed;break;}
            AcGePoint3d e=x.port==0?p->FirstPoint:p->LastPoint;e.x=target.x;e.y=target.y;
            if((x.port==0?p->put_FirstPoint(e):p->put_Lastpoint(e))!=Acad::eOk)++failed;p->recordGraphicsModified();written.insert(id(x.item));break;}
        case PrelazEnd:{AcDbObjectPointer<TVS_TRANS> t(id(x.item),AcDb::kForWrite);if(t.openStatus()!=Acad::eOk){++failed;break;}
            t->assertWriteEnabled();
            if(x.port==0){t->SizeAp1=S.a;t->SizeBp1=S.round?0:S.b;}else{t->SizeAp2=S.a;t->SizeBp2=S.round?0:S.b;}
            t->recordGraphicsModified();written.insert(id(x.item));break;}
        case PrelazRemove:{
            {AcDbObjectPointer<TVS_TRANS> t(id(x.item),AcDb::kForWrite);if(t.openStatus()!=Acad::eOk||t->erase()!=Acad::eOk){++failed;break;}}
            AcDbObjectPointer<TVS_Pipe> p(id(x.other),AcDb::kForWrite);if(p.openStatus()!=Acad::eOk){++failed;break;}
            AcGePoint3d e=x.otherPort==0?p->FirstPoint:p->LastPoint;e.x=x.to.x;e.y=x.to.y;
            if((x.otherPort==0?p->put_FirstPoint(e):p->put_Lastpoint(e))!=Acad::eOk)++failed;p->recordGraphicsModified();written.insert(id(x.other));break;}
        case PrelazInsert:{
            if(x.other>=0){if(!tvsTeePort::ensure(id(x.other),x.otherPort))++failed;written.insert(id(x.item));break;}
            AcGePoint3d at;{AcDbObjectPointer<TVS_Pipe> p(id(x.item),AcDb::kForRead);if(p.openStatus()!=Acad::eOk){++failed;break;}at=x.port==0?p->FirstPoint:p->LastPoint;}
            if(!tvsSizeFollow::prelazBehind(id(x.item),x.port==0,at,x.from.a,x.from.b,f,L"Primijeni",x.from.round?1:0))++failed;
            written.insert(id(x.item));break;}
        default:break;}
    }
    // TK-O / TK-G of the dionica: their own dialog with the new size on the port (cancel: prelaz there)
    for(size_t k=0;k<pl.edits.size();++k){const Edit& x=pl.edits[k];if(x.op!=TeeDialog)continue;
        tvsTeePort::Section in;in.a=S.a;in.b=S.round?0:S.b;in.round=S.round;
        if(!tvsTeeDialog::openArriving(id(x.item),tvsSizeFollow::ids().tee,x.port,in)){
            acutPrintf(L"\nT komad nije mijenjan: na priključku se umeće prelaz.");if(!tvsTeePort::ensure(id(x.item),x.port))++failed;}
        written.insert(id(x.item));}
    tvsTeeDialog::followHook()=hook;tvsSizeFollow::applying()=wasApplying;
    for(size_t k=0;k<resizedIds.size();++k)if(manualOf(resizedIds[k]).on)setManual(resizedIds[k],Manual());   // the size is in the drawing now
    tvsDionicaPlan::P where;const int broken=brokenJoints(db,tol,resizedIds,joinedBefore,where);
    if(failed||broken>0){
        acutPrintf(L"\nPrimijeni: %d izmjena nije uspjela, razdvojenih spojeva %d%ls. Provjerite (TVS_PROVJERA) ili vratite sa U.",failed,broken>0?broken:0,L"");
        if(broken>0){acutPrintf(L" Spoj kod X=%.0f Y=%.0f.",where.x*f,where.y*f);tvsCheck::zoom(where.x,where.y,3000.0/f);}}
    else acutPrintf(L"\nPrimijenjeno %ls → %ls. U vraća cijelu komandu.",from,to);
    return true;
}
// Velocities, with "Primijeni" applied and the network read again until the dialog is closed.
inline void sizes(AcDbDatabase* db,Net& net,tvsFlowNetwork::Result& r,std::vector<tvsFlowNetwork::Element>& el,double f,double tol,UINT sizingDialog,
                  const AcDbObjectId& rootId,const tvsFlowNetwork::P rootPoint){
    ApplyRequest q;bool ask=true;int startAt=0;
    while(velocities(net,r,el,f,sizingDialog,ask,q,startAt)){ask=false;startAt=q.index;
        std::set<AcDbObjectId> written;applySize(db,net,f,tol,q,written);
        if(!written.empty()){MleaderController controller;int labels=0;
            for(int k=0;k<net.labels.length();++k){AcDbObjectId linked;
                if(controller.checkIfMLead(net.labels[k])&&controller.getObjectId(net.labels[k],linked)&&written.count(linked)&&controller.recalculateMleader(net.labels[k]))++labels;}
            if(labels)acutPrintf(L"\nAžurirano oznaka: %d.",labels);}
        Net again;if(!read(db,tol,again)){acutPrintf(L"\nTVS_PROTOK: crtež se ne može ponovo pročitati.");return;}
        net=again;int root=-1,port=-1;
        if(!rootOf(net,rootId,rootPoint.x,rootPoint.y,root,port)){acutPrintf(L"\nTVS_PROTOK: početni element mreže više ne postoji.");return;}
        if(fanCut().port>=0&&net.nodes[root].id==fanCut().id)port=fanCut().port;   // ventilator: the same side again
        elements(net,el);verticalJoints(net,el,tol);r=tvsFlowNetwork::solve(el,root,port,tol);
        equipmentFlows(net,el,r,root,port,tol,L"TVS_PROTOK",true);
        if(r.error!=tvsFlowNetwork::Ok){problem(net,r,f);return;}
    }
}
inline bool fromRoot(AcDbDatabase* db,Net& net,int root,int port,UINT sizingDialog,double& total);
inline bool solveFrom(AcDbDatabase* db,Net& net,int root,int port,std::vector<tvsFlowNetwork::Element>& el,tvsFlowNetwork::Result& r,double& total);
inline void changesOf(const Net& net,const tvsFlowNetwork::Result& r,std::vector<int>& change);
inline bool writeFlows(AcDbDatabase* db,Net& net,const tvsFlowNetwork::Result& r,const std::vector<tvsFlowNetwork::Element>& el,const std::vector<int>& change,std::set<AcDbObjectId>& written);
inline int relabel(Net& net,const std::set<AcDbObjectId>& written);
inline void execute(UINT sizingDialog){
    tvsWarn::Scope warnings(L"TVS_PROTOK – upozorenja");
    AcDbDatabase* db=acdbHostApplicationServices()->workingDatabase();if(!db)return;
    const double f=tvsUnits::factor(db),tol=0.1/f;
    ads_name picked;ads_point at;
    const int rc=acedEntSel(L"\nIzaberite kraj mreže kod jedinice (kliknite blizu slobodnog kraja kanala): ",picked,at);
    if(rc!=RTNORM)return;
    AcDbObjectId pickedId;if(acdbGetObjectId(pickedId,picked)!=Acad::eOk)return;
    Net net;
    if(!read(db,tol,net)){acutPrintf(L"\nTVS_PROTOK: crtež se ne može pročitati (objekat otvoren u drugoj komandi?).");return;}
    ads_point w;if(tvsCoordinates::transformPoint(at,1,0,w)!=RTNORM)return;
    int root=-1,port=-1;   // a split duct (rešetka na dnu): the piece with the nearest end
    if(!rootOf(net,pickedId,w[0],w[1],root,port)){acutPrintf(L"\nTVS_PROTOK: izabrani objekat nije TVS kanal ili fiting mreže.");return;}
    int suction=-1;
    if(fanAt(net,root,suction)){   // ventilator u mreži: potisna strana (dovod), pa usisna (odvod)
        if(suction<0){acutPrintf(L"\nTVS_PROTOK: ventilatoru nije određen usis (TVS_VENTILATOR).");if(!tvsFan::chooseSide(net.nodes[root].id))return;
            Net again;if(!read(db,tol,again))return;net=again;if(!rootOf(net,pickedId,w[0],w[1],root,port)||!fanAt(net,root,suction)||suction<0)return;}
        tvsFan::Labels labels;labels.show(net.records[root],suction,f);
        const AcDbObjectId fanId=net.nodes[root].id;double q[2]={0,0};
        Net side[2];std::vector<tvsFlowNetwork::Element> el[2];tvsFlowNetwork::Result res[2];std::vector<int> change[2];int rootOf2[2]={-1,-1},portOf2[2]={-1,-1};
        const wchar_t* title[2]={L"\n--- TVS_PROTOK: potisna strana ventilatora (dovod) ---",L"\n--- TVS_PROTOK: usisna strana ventilatora (odvod) ---"};
        for(int k=0;k<2;++k){
            acutPrintf(L"%ls",title[k]);
            FanScope scope(fanId,k==0?suction:1-suction);
            if(!read(db,tol,side[k])){acutPrintf(L"\nTVS_PROTOK: crtež se ne može pročitati.");return;}
            for(size_t i=0;i<side[k].nodes.size();++i)if(side[k].nodes[i].id==fanId&&side[k].owner[i]==static_cast<int>(i))rootOf2[k]=static_cast<int>(i);
            if(rootOf2[k]<0)return;portOf2[k]=fanCut().port;
            if(!solveFrom(db,side[k],rootOf2[k],portOf2[k],el[k],res[k],q[k]))return;
            changesOf(side[k],res[k],change[k]);}
        if(q[0]>0&&q[1]>0&&std::fabs(q[0]-q[1])>0.01*(q[0]>q[1]?q[0]:q[1]))
            tvsWarn::add(L"TVS_PROTOK: ventilator – potis %.0f m³/h, usis %.0f m³/h. Kroz ventilator prolazi jedan protok; provjerite protoke krajnjih elemenata.",q[0],q[1]);
        else acutPrintf(L"\nTVS_PROTOK: ventilator – potis %.0f m³/h, usis %.0f m³/h.",q[0],q[1]);
        const int n=static_cast<int>(change[0].size()+change[1].size());bool write=n>0;
        if(!n)acutPrintf(L"\nTVS_PROTOK: protoci u crtežu su već tačni.");
        else{acedInitGet(0,L"Da Ne");ACHAR kw[8]=L"";wchar_t prompt[160];
            swprintf_s(prompt,160,L"\nUpisati protoke u %d elemenata (potis %d, usis %d)? [Da/Ne] <Da>: ",n,static_cast<int>(change[0].size()),static_cast<int>(change[1].size()));
            const int k=acedGetKword(prompt,kw,8);if(k==RTCAN)return;
            if(k==RTNORM&&_wcsicmp(kw,L"Ne")==0){write=false;acutPrintf(L"\nProtoci nisu upisani; brzine po izračunatim protocima.");}}
        if(write){int count=0,labels=0;
            for(int k=0;k<2;++k){if(change[k].empty())continue;std::set<AcDbObjectId> written;
                if(!writeFlows(db,side[k],res[k],el[k],change[k],written))return;count+=static_cast<int>(written.size());labels+=relabel(side[k],written);}
            acutPrintf(L"\nTVS_PROTOK: upisan protok u %d elemenata; ažurirano oznaka %d.",count,labels);}
        for(int k=0;k<2;++k){FanScope scope(fanId,portOf2[k]);acutPrintf(L"%ls",title[k]);
            sizes(db,side[k],res[k],el[k],f,tol,sizingDialog,fanId,el[k][rootOf2[k]].ports[portOf2[k]]);}
        return;}
    double total=0;fromRoot(db,net,root,port,sizingDialog,total);
}
// TVS_PROTOK from the element `root`, its free port `port` (the unit). total: the flow summed there.
// TVS_PROTOK parts (split 2026-11-27 for the fan: both sides solved first, one "Upisati" for both,
// so an Esc / Ne at the discharge side no longer leaves the suction side unwritten)
inline bool solveFrom(AcDbDatabase* db,Net& net,int root,int port,std::vector<tvsFlowNetwork::Element>& el,tvsFlowNetwork::Result& r,double& total){
    const double f=tvsUnits::factor(db),tol=0.1/f;total=0;
    el.clear();elements(net,el);verticalJoints(net,el,tol);
    r=tvsFlowNetwork::solve(el,root,port,tol);
    if(r.error!=tvsFlowNetwork::Ok){problem(net,r,f);return false;}
    equipmentFlows(net,el,r,root,port,tol,L"TVS_PROTOK");
    if(r.error!=tvsFlowNetwork::Ok){problem(net,r,f);return false;}
    total=r.total;
    if(fanCut().port<0&&fanIn(net,r.reached)>=0)tvsWarn::add(L"TVS_PROTOK: u mreži je ventilator – za usis i potis posebno pokrenite TVS_PROTOK izborom ventilatora.");
    // terminals without a flow
    std::vector<int> missing;for(size_t k=0;k<r.terminals.size();++k)if(!(el[r.terminals[k]].flow>0))missing.push_back(r.terminals[k]);
    int reached=0;for(size_t i=0;i<net.real;++i)if(r.reached[pieceOf(net,r,net.owner[i])])++reached;
    acutPrintf(L"\nTVS_PROTOK: mreža ima %d elemenata, krajnjih elemenata %d (bez protoka %d), ukupno %.0f m³/h.",
               reached,static_cast<int>(r.terminals.size()),static_cast<int>(missing.size()),r.total);
    if(!missing.empty()){
        acedInitGet(0,L"Unos Nastavi");ACHAR kw[16]=L"";
        const int k=acedGetKword(L"\nKrajnji elementi bez protoka [Unos/Nastavi] <Unos>: ",kw,16);
        if(k==RTCAN)return false;
        if(k==RTNONE||(k==RTNORM&&_wcsicmp(kw,L"Unos")==0)){
            for(size_t m=0;m<missing.size();++m){const int i=missing[m];
                const tvsMoveGeometry::Point c=centre(el[i]);tvsCheck::zoom(c.x,c.y,3000.0/f);tvsCheck::select(idsOf(net,i));
                acedInitGet(RSG_NONEG,L"Kraj");double q=0;wchar_t prompt[160];
                swprintf_s(prompt,160,L"\n%d/%d %ls – protok [m³/h] ili [Kraj] <preskoči>: ",static_cast<int>(m)+1,static_cast<int>(missing.size()),name(net,i));
                const int g=acedGetReal(prompt,&q);
                if(g==RTCAN)return false;
                if(g==RTKWORD)break;
                if(g==RTNORM)el[i].flow=q;
            }
            r=tvsFlowNetwork::solve(el,root,port,tol);closedEnds(net,r,root);
            if(r.error!=tvsFlowNetwork::Ok){problem(net,r,f);return false;}
            int still=0;for(size_t k2=0;k2<r.terminals.size();++k2)if(!(el[r.terminals[k2]].flow>0))++still;
            acutPrintf(L"\nTVS_PROTOK: ukupno %.0f m³/h; krajnjih elemenata bez protoka %d.",r.total,still);total=r.total;
        }
    }
    if(!r.open.empty()){
        acutPrintf(L"\n  slobodnih priključaka na fitinzima (ne doprinose protoku): %d",static_cast<int>(r.open.size()));
        for(size_t k=0;k<r.open.size()&&k<10;++k){const tvsFlowNetwork::P& q=el[r.open[k].first].ports[r.open[k].second];
            acutPrintf(L"\n    %ls X=%.0f Y=%.0f",name(net.nodes[r.open[k].first],!net.members[r.open[k].first].empty()),q.x*f,q.y*f);}
    }
    fastest(net,r,f);
    return true;
}
inline void changesOf(const Net& net,const tvsFlowNetwork::Result& r,std::vector<int>& change){
    change.clear();
    for(size_t i=0;i<net.real;++i){const int o=pieceOf(net,r,net.owner[i]);if(net.linked[i]&&!net.records[i].terminal())continue;   // inline oprema keeps no flow; a split duct: its upstream piece
        if(r.reached[o]&&std::fabs(r.flow[o]-net.old[i])>1e-6)change.push_back(static_cast<int>(i));}
}
inline bool writeFlows(AcDbDatabase* db,Net& net,const tvsFlowNetwork::Result& r,const std::vector<tvsFlowNetwork::Element>& el,const std::vector<int>& change,std::set<AcDbObjectId>& written){
    const double f=tvsUnits::factor(db);
    {tvsMove::Transaction tx;if(!tx.good()){acutPrintf(L"\nTVS_PROTOK: izmjena nije moguća.");return false;}
     for(size_t k=0;k<change.size();++k){const int i=change[k];
        if(net.linked[i]){   // linked terminal (oprema): the flow goes into its record (qTerminal), not into a duct
            tvsEquipment::Record rec=net.records[i];rec.qTerminal=r.flow[pieceOf(net,r,net.owner[i])];
            if(rec.half>=0){   // linijski difuzor: the record of the block, qTerminal = sum of its two connections
                if(written.count(net.nodes[i].id))continue;
                double sum=0;for(size_t j=0;j<net.real;++j)if(net.linked[j]&&net.nodes[j].id==net.nodes[i].id){const int o=pieceOf(net,r,net.owner[j]);if(r.reached[o])sum+=r.flow[o];}
                tvsEquipment::Record whole;if(!tvsEquipmentStore::read(net.nodes[i].id,whole))continue;whole.qTerminal=sum;rec=whole;}
            AcDbEntity* b=tx.write(net.nodes[i].id);
            if(!b||tvsEquipmentStore::write(b,rec)!=Acad::eOk){const tvsMoveGeometry::Point c=centre(el[net.owner[i]]);
                acutPrintf(L"\nTVS_PROTOK: oprema kod X=%.0f Y=%.0f se ne može mijenjati (zaključan sloj?). Ništa nije upisano.",c.x*f,c.y*f);return false;}
            written.insert(net.nodes[i].id);continue;}
        TVS_Entity* t=TVS_Entity::cast(tx.write(net.nodes[i].id));
        if(!t||t->put_Flow(r.flow[pieceOf(net,r,net.owner[i])])!=Acad::eOk){
            const tvsMoveGeometry::Point c=centre(el[net.owner[i]]);
            acutPrintf(L"\nTVS_PROTOK: element kod X=%.0f Y=%.0f se ne može mijenjati (zaključan sloj?). Ništa nije upisano.",c.x*f,c.y*f);return false;}
        t->recordGraphicsModified();written.insert(net.nodes[i].id);}
     if(!tx.commit()){acutPrintf(L"\nTVS_PROTOK: izmjena nije sačuvana.");return false;}}
    return true;
}
inline int relabel(Net& net,const std::set<AcDbObjectId>& written){
    MleaderController controller;int labels=0;
    for(int k=0;k<net.labels.length();++k){AcDbObjectId linked;
        if(controller.checkIfMLead(net.labels[k])&&controller.getObjectId(net.labels[k],linked)&&written.count(linked)&&controller.recalculateMleader(net.labels[k]))++labels;}
    return labels;
}
// Kraj mreže kod jedinice zapamćen pri TVS_PROTOK (bez ventilatora): TVS_RESETKA poslije priključenja
// preračuna protoke od njega (korisnik 2026-12-07). Xrecord u NOD: 90 low, 90 high (handle elementa),
// 10 tačka priključka.
namespace unitEnd {
inline const ACHAR* key(){return L"TVS_PROTOK_KORIJEN";}
inline void save(AcDbDatabase* db,const AcDbObjectId& id,const tvsFlowNetwork::P& p){
    if(!db||id.isNull())return;
    AcDbDictionary* dict=NULL;if(db->getNamedObjectsDictionary(dict,AcDb::kForWrite)!=Acad::eOk||!dict)return;
    AcDbXrecord* rec=NULL;AcDbObjectId rid;Acad::ErrorStatus es;
    if(dict->getAt(key(),rid)==Acad::eOk)es=acdbOpenObject(rec,rid,AcDb::kForWrite);
    else{rec=new AcDbXrecord;es=dict->setAt(key(),rec,rid);if(es!=Acad::eOk){delete rec;rec=NULL;}}
    dict->close();
    if(es!=Acad::eOk||!rec)return;
    const AcDbHandle h=id.handle();ads_point pt={p.x,p.y,p.z};
    resbuf* chain=acutBuildList(90,static_cast<int>(h.low()),90,static_cast<int>(h.high()),10,pt,RTNONE);
    if(chain){rec->setFromRbChain(*chain);acutRelRb(chain);}
    rec->close();
}
inline bool load(AcDbDatabase* db,AcDbObjectId& id,tvsFlowNetwork::P& p){
    id=AcDbObjectId::kNull;if(!db)return false;
    AcDbDictionary* dict=NULL;if(db->getNamedObjectsDictionary(dict,AcDb::kForRead)!=Acad::eOk||!dict)return false;
    AcDbObjectId rid;const Acad::ErrorStatus found=dict->getAt(key(),rid);dict->close();if(found!=Acad::eOk)return false;
    AcDbXrecord* rec=NULL;if(acdbOpenObject(rec,rid,AcDb::kForRead)!=Acad::eOk)return false;
    resbuf* data=NULL;Adesk::UInt32 part[2]={0,0};int ints=0;bool point=false;
    if(rec->rbChain(&data)==Acad::eOk)
        for(resbuf* b=data;b;b=b->rbnext){
            if(b->restype==90&&ints<2)part[ints++]=static_cast<Adesk::UInt32>(b->resval.rlong);
            else if(b->restype==10){p=tvsFlowNetwork::P(b->resval.rpoint[0],b->resval.rpoint[1],b->resval.rpoint[2]);point=true;}}
    if(data)acutRelRb(data);
    rec->close();
    if(ints<2||!point)return false;
    const AcDbHandle h(part[0],part[1]);
    return db->getAcDbObjectId(id,false,h)==Acad::eOk&&!id.isNull()&&!id.isErased();
}
}
// TVS_RESETKA (korisnik 2026-12-07): poslije priključenja rešetke protoci mreže se preračunaju bez pitanja,
// od ventilatora u mreži (strana na kojoj je rešetka) ili od kraja zapamćenog pri zadnjem TVS_PROTOK.
// Krajnji elementi bez protoka ostaju bez protoka (bez unosa), dimenzije se ne diraju; upis je poseban
// U korak. Vraća 1: upisano / već tačno, 0: kraj mreže nije poznat, -1: greška (poruka ispisana).
inline bool reachesBlock(const Net& net,const tvsFlowNetwork::Result& r,const AcDbObjectId& block){
    for(size_t i=0;i<net.real;++i)if(net.linked[i]&&net.nodes[i].id==block){const int o=pieceOf(net,r,net.owner[i]);
        if(o>=0&&o<static_cast<int>(r.reached.size())&&r.reached[o])return true;}
    return false;
}
inline int writeQuiet(AcDbDatabase* db,Net& net,const tvsFlowNetwork::Result& r,const std::vector<tvsFlowNetwork::Element>& el,const wchar_t* command,const wchar_t* from){
    std::vector<int> change;changesOf(net,r,change);
    if(change.empty()){acutPrintf(L"\n%ls: protoci mreže su tačni (od %ls, ukupno %.0f m³/h).",command,from,r.total);return 1;}
    std::set<AcDbObjectId> written;if(!writeFlows(db,net,r,el,change,written))return -1;
    const int labels=relabel(net,written);
    acutPrintf(L"\n%ls: protoci mreže preračunati od %ls – upisano u %d elemenata, oznaka %d, ukupno %.0f m³/h (poseban U korak).",
               command,from,static_cast<int>(written.size()),labels,r.total);
    return 1;
}
inline int afterGrille(AcDbDatabase* db,const AcDbObjectId& block,const wchar_t* command){
    if(!db)return -1;
    const double f=tvsUnits::factor(db),tol=0.1/f;
    Net net;if(!read(db,tol,net)){acutPrintf(L"\n%ls: crtež se ne može pročitati – protoci nisu preračunati.",command);return -1;}
    // 1. ventilator u mreži: strana na kojoj je rešetka
    for(size_t i=0;i<net.real;++i){int suction=-1;
        if(net.owner[i]!=static_cast<int>(i)||!fanAt(net,static_cast<int>(i),suction)||suction<0)continue;
        const AcDbObjectId fanId=net.nodes[i].id;
        for(int k=0;k<2;++k){
            FanScope scope(fanId,k==0?suction:1-suction);
            Net side;if(!read(db,tol,side))return -1;
            int fan=-1;for(size_t j=0;j<side.nodes.size();++j)if(side.nodes[j].id==fanId&&side.owner[j]==static_cast<int>(j))fan=static_cast<int>(j);
            if(fan<0)continue;const int port=fanCut().port;
            std::vector<tvsFlowNetwork::Element> el;elements(side,el);verticalJoints(side,el,tol);
            tvsFlowNetwork::Result r=tvsFlowNetwork::solve(el,fan,port,tol);
            if(r.error!=tvsFlowNetwork::Ok)continue;
            equipmentFlows(side,el,r,fan,port,tol,command,true);
            if(r.error!=tvsFlowNetwork::Ok||!reachesBlock(side,r,block))continue;
            return writeQuiet(db,side,r,el,command,k==0?L"ventilatora (potis)":L"ventilatora (usis)");
        }
    }
    // 2. kraj mreže zapamćen pri zadnjem TVS_PROTOK
    AcDbObjectId rootId;tvsFlowNetwork::P at;
    if(!unitEnd::load(db,rootId,at))return 0;
    int start=-1,port=-1;if(!rootOf(net,rootId,at.x,at.y,start,port))return 0;
    {const tvsMoveGeometry::Point& q=net.bodies[start].ports[port];if(std::hypot(q.x-at.x,q.y-at.y)>1.0/f)return 0;}   // the end moved: not trusted
    std::vector<tvsFlowNetwork::Element> el;elements(net,el);verticalJoints(net,el,tol);
    tvsFlowNetwork::Result r=tvsFlowNetwork::solve(el,start,port,tol);
    if(r.error!=tvsFlowNetwork::Ok)return 0;
    equipmentFlows(net,el,r,start,port,tol,command,true);
    if(r.error!=tvsFlowNetwork::Ok||!reachesBlock(net,r,block))return 0;
    if(fanIn(net,r.reached)>=0)return 0;   // a fan in the way: its sides would mix
    return writeQuiet(db,net,r,el,command,L"kraja mreže iz zadnjeg TVS_PROTOK");
}
inline bool fromRoot(AcDbDatabase* db,Net& net,int root,int port,UINT sizingDialog,double& total){
    const double f=tvsUnits::factor(db),tol=0.1/f;
    std::vector<tvsFlowNetwork::Element> el;tvsFlowNetwork::Result r;
    if(!solveFrom(db,net,root,port,el,r,total))return false;
    if(fanCut().port<0)unitEnd::save(db,net.nodes[root].id,el[root].ports[port]);   // TVS_RESETKA: protoci od ovog kraja
    std::vector<int> change;changesOf(net,r,change);
    if(change.empty()){acutPrintf(L"\nTVS_PROTOK: protoci u crtežu su već tačni.");sizes(db,net,r,el,f,tol,sizingDialog,net.nodes[root].id,el[root].ports[port]);return true;}
    {acedInitGet(0,L"Da Ne");ACHAR kw[8]=L"";wchar_t prompt[120];
     swprintf_s(prompt,120,L"\nUpisati protoke u %d elemenata? [Da/Ne] <Da>: ",static_cast<int>(change.size()));
     const int k=acedGetKword(prompt,kw,8);
     if(k==RTCAN)return false;
     if(k==RTNORM&&_wcsicmp(kw,L"Ne")==0){acutPrintf(L"\nProtoci nisu upisani; brzine po izračunatim protocima.");sizes(db,net,r,el,f,tol,sizingDialog,net.nodes[root].id,el[root].ports[port]);return true;}}
    std::set<AcDbObjectId> written;if(!writeFlows(db,net,r,el,change,written))return false;
    const int labels=relabel(net,written);
    acutPrintf(L"\nTVS_PROTOK: upisan protok u %d elemenata; ažurirano oznaka %d.",static_cast<int>(written.size()),labels);
    sizes(db,net,r,el,f,tol,sizingDialog,net.nodes[root].id,el[root].ports[port]);
    return true;
}
}

#pragma once
#ifdef TVS_OFFSET_INTEGRATION
#include "BuildTransaction.h"
#include "OffsetService.h"
#include "acgiTransient.h"
#include "dbpl.h"
#include "dbents.h"
namespace tvsOffsetIntegration {
using tvsOffsetService::Outcome;
using tvsOffsetService::Applied;using tvsOffsetService::NoChange;
using tvsOffsetService::Cancelled;using tvsOffsetService::Failed;
typedef tvsOffsetService::Policy IntegrationPolicy;
inline IntegrationPolicy& integrationPolicy(){return tvsOffsetService::policy();}
inline bool& failNext(){return tvsOffsetService::failNext();}
inline const ACHAR* errorText(tvsOffset::Status s){switch(s){
case tvsOffset::Unsupported90:return L"90 stepeni nije podrzano; ugao nije zamijenjen.";
case tvsOffset::TooShort:return L"Premala razlika kota za lukove i Lmin (ukljucujuci strogu numericku granicu).";
case tvsOffset::ProjectionTooSmall:return L"Premala horizontalna projekcija medjukomada.";
default:return L"Nevazeci podaci ili nepodrzana geometrija promjene kote.";}}
class Preview {
    AcGiTransientManager* manager;AcDbIntArray viewports;std::vector<AcDbEntity*> entities;
    bool add(std::unique_ptr<AcDbEntity> e){
        if(!manager)return false;
        entities.push_back(e.get());
        bool added=false;
        try {added=manager->addTransient(e.get(),kAcGiDirectShortTerm,130,viewports);}
        catch(...){entities.pop_back();throw;}
        if(!added){entities.pop_back();return false;}
        e.release();return true;
    }
public:
    Preview():manager(acgiGetTransientManager()){}
    ~Preview(){for(auto e:entities){manager->eraseTransient(e,viewports);delete e;}}
    bool show(const tvsOffsetService::Snapshot& snapshot,const tvsOffsetOperation::Plan& p){
        const double f=snapshot.physical.factor;
        std::unique_ptr<AcDbPolyline> line(new AcDbPolyline());line->setColorIndex(3);
        const tvsOffset::WorldPoint points[]={p.dto.incomingLast,p.dto.middle.first,p.dto.middle.last,p.exitFirst,p.exitLast};
        for(int j=0;j<5;++j)if(line->addVertexAt(j,AcGePoint2d(points[j].x,points[j].y))!=Acad::eOk)return false;
        line->setElevation(points[0].z);
        if(line->elevation()!=points[0].z||!add(std::unique_ptr<AcDbEntity>(line.release())))return false;
        const double elevations[]={snapshot.physical.elevation*f,p.dto.middle.firstElevationMm,p.dto.middle.lastElevationMm,p.acceptedElevation*f};
        for(int j=0;j<4;++j){
            std::unique_ptr<AcDbText> text(new AcDbText());CString label;label.Format(L"P%d Z=%.3f mm",j,elevations[j]);
            if(text->setPosition(tvsOffsetProof::pt(points[j])+AcGeVector3d(0,(80+80*(j%2))/f,0))!=Acad::eOk
                ||text->setHeight(35/f)!=Acad::eOk||text->setTextString(label)!=Acad::eOk)return false;
            text->setColorIndex(2);if(!add(std::unique_ptr<AcDbEntity>(text.release())))return false;
        }
        return true;
    }
};
// The dialog's live result: the same plan TVS_OFFSET writes for this duct, level and angle.
inline bool evaluate(const tvsOffsetService::Snapshot& snapshot,double next,double angle,tvsOffset::Result& g,CString& why){
    tvsOffsetOperation::Request q;q.elevation=next;q.angleDegrees=angle;
    q.minimumStraight=integrationPolicy().minimumStraightMm;q.minimumProjection=integrationPolicy().minimumProjectionMm;
    if(globalRadiusTypeRect==RadiusTypeRect_RadiusConstant)q.ri=globalTapRadiusConst*snapshot.physical.factor;
    else if(globalRadiusTypeRect==RadiusTypeRect_RadiusVariable)q.ri=globalTapRadiusVariableParameter*snapshot.physical.b*snapshot.physical.factor;
    else {why=L"izaberite konstantni ili k*B radijus pravougaonog koljena (TVS_SETTINGS).";return false;}
    const auto p=tvsOffsetOperation::prepare(snapshot.physical,q);
    if(p.status==tvsOffsetOperation::Ready){g=p.geometry;return true;}
    if(p.status==tvsOffsetOperation::NoChange)why=L"nova kota je ista kao postojeća.";
    else if(p.status==tvsOffsetOperation::TooShort)why=L"kanal je prekratak za koljeno ili je razlika kota premala za dva koljena.";
    else why=errorText(p.geometryStatus);
    return false;
}
// Smallest level change (mm) with only the two elbows of this angle and the shortest sloped piece:
// 2 R (1 - cos a) + Lmin sin a, R = axis radius from the same plan (user 29. 11.: dialog hint).
inline bool minimumRise(const tvsOffsetService::Snapshot& snapshot,double angle,double& rise,CString& why){
    tvsOffset::Result g;const double away=100000.0/(snapshot.physical.factor>0?snapshot.physical.factor:1);
    if(!evaluate(snapshot,snapshot.physical.elevation+away,angle,g,why))return false;
    const double a=angle*tvsOffset::pi()/180;
    rise=2*g.radius*(1-std::cos(a))+integrationPolicy().minimumStraightMm*std::sin(a);return true;
}
// Input acquisition is separate from the service. Only the drawing adapter may
// update the active drawing continuation and its globals, after Applied.
inline Outcome interact(const AcDbObjectId& source,tvsOffsetOperation::End end,double defaultAngle,tvsOffsetService::Commit& output){
    tvsOffsetService::Snapshot snapshot;if(!tvsOffsetService::capture(source,end,snapshot))return Failed;
    dgChangeZ dg;dg.startZ=snapshot.physical.elevation;dg.nextZ=dg.startZ;dg.Axis=defaultAngle;
    dg.height=snapshot.physical.b;   // vrh / dno of this duct (round: the diameter)
    // the dialog shows at once what TVS_OFFSET would write for its values (same plan)
    dg.evaluate=[&](double next,double angle,tvsOffset::Result& g,CString& why)->bool{return evaluate(snapshot,next,angle,g,why);};
    dg.minimum=[&](double a,double& rise,CString& why)->bool{return minimumRise(snapshot,a,rise,why);};
    if(dg.DoModal()!=IDOK)return Cancelled;
    if(!tvsOffset::finite(dg.startZ)||std::fabs(dg.startZ-snapshot.physical.elevation)*snapshot.physical.factor>.001){
        tvsOffsetService::reject(L"Pocetna apsolutna kota mora odgovarati izabranom kanalu.");return Failed;}
    tvsOffsetOperation::Request request;request.elevation=dg.nextZ;request.angleDegrees=dg.Axis;
    request.minimumStraight=integrationPolicy().minimumStraightMm;request.minimumProjection=integrationPolicy().minimumProjectionMm;
    if(globalRadiusTypeRect==RadiusTypeRect_RadiusConstant)request.ri=globalTapRadiusConst*snapshot.physical.factor;
    else if(globalRadiusTypeRect==RadiusTypeRect_RadiusVariable)request.ri=globalTapRadiusVariableParameter*snapshot.physical.b*snapshot.physical.factor;
    else {tvsOffsetService::reject(L"Izaberite konstantni ili k*B radijus pravougaonog koljena.");return Failed;}
    const auto plan=tvsOffsetOperation::prepare(snapshot.physical,request);
    if(plan.status==tvsOffsetOperation::NoChange)return NoChange;
    if(plan.status!=tvsOffsetOperation::Ready){
        if(plan.status==tvsOffsetOperation::TooShort)tvsOffsetService::reject(L"Ulaz je prekratak za koljeno i ostatak od 1 mm.");
        else acutPrintf(L"\nTVS OFFSET: geometrija nije moguća (najmanji ravni dio %.0f mm). %s",request.minimumStraight,errorText(plan.geometryStatus));
        return Failed;
    }
#ifdef TVS_DEV
    acutPrintf(L"\nDEV preview: zelena osa/spojevi u osnovi; zute oznake su apsolutne fizicke kote, nisu WCS Z.");
#endif
    acutPrintf(L"\nEtaz: dva koljena Ri = %.0f, ugao %.1f\u00B0, %.0f x %.0f mm; kota %.0f -> %.0f mm, kosi dio L = %.0f mm.",
        request.ri,request.angleDegrees,snapshot.physical.a*snapshot.physical.factor,snapshot.physical.b*snapshot.physical.factor,
        snapshot.physical.elevation*snapshot.physical.factor,plan.acceptedElevation*snapshot.physical.factor,plan.geometry.straightLength);   // ri, L: mm already
    if(plan.direct)acutPrintf(L"\nBez kosog dijela: koljena spojena direktno, kota je najmanja promjena za dva koljena (%.0f mm).",plan.acceptedElevation*snapshot.physical.factor);
    int answer;ACHAR value[32]=L"";
    {Preview preview;if(!preview.show(snapshot,plan))return Failed;
        acedInitGet(0,L"Primijeni Otkazi");answer=acedGetKword(L"\nPotvrda etaza [Primijeni/Otkazi] <Primijeni>: ",value);}   // N8: Enter after the dialog applies
    if(answer==RTNONE)wcscpy_s(value,L"Primijeni");
    if((answer!=RTNORM&&answer!=RTNONE)||_wcsicmp(value,L"Primijeni"))return Cancelled;
    return tvsOffsetService::write(snapshot,request,plan,output);
}
inline Outcome execute(TVS_Pipe*& current,double& acceptedElevation,double& acceptedAngle){
    if(!current)return Failed;
    tvsOffsetService::Commit output;Outcome result;
    const AcDbObjectId original=current->objectId();
    try {result=interact(original,tvsOffsetOperation::Last,globalAxis,output);}
    catch(...){acutPrintf(L"\nTVS OFFSET: izuzetak; nepotvrdjena transakcija je ponistena.");return Failed;}
    if(result==Applied){
        current=output.residentOutput;acceptedElevation=output.elevation;acceptedAngle=output.angle;
        try {tvsOffsetSession::applied(acdbHostApplicationServices()->workingDatabase(),original,output.output,output.before);}
        catch(...){acutPrintf(L"\nTVS OFFSET: geometrija je upisana; evidencija za praćenje kote nije sačuvana.");}
    }
    return result;
}
// Etaz to a given axis elevation without the Z dialog (elevation changed in the size dialog
// while drawing; the question is asked by the caller). Same request, plan and writer as interact.
inline Outcome executeTo(TVS_Pipe*& current,double elevation,double angle,double& acceptedElevation,double& acceptedAngle){
    if(!current)return Failed;
    const AcDbObjectId original=current->objectId();
    tvsOffsetService::Snapshot snapshot;if(!tvsOffsetService::capture(original,tvsOffsetOperation::Last,snapshot))return Failed;
    tvsOffsetOperation::Request request;request.elevation=elevation;request.angleDegrees=angle;
    request.minimumStraight=integrationPolicy().minimumStraightMm;request.minimumProjection=integrationPolicy().minimumProjectionMm;
    if(globalRadiusTypeRect==RadiusTypeRect_RadiusConstant)request.ri=globalTapRadiusConst*snapshot.physical.factor;
    else if(globalRadiusTypeRect==RadiusTypeRect_RadiusVariable)request.ri=globalTapRadiusVariableParameter*snapshot.physical.b*snapshot.physical.factor;
    else {tvsOffsetService::reject(L"Izaberite konstantni ili k*B radijus pravougaonog koljena.");return Failed;}
    const auto plan=tvsOffsetOperation::prepare(snapshot.physical,request);
    if(plan.status==tvsOffsetOperation::NoChange)return NoChange;
    if(plan.status!=tvsOffsetOperation::Ready){
        if(plan.status==tvsOffsetOperation::TooShort)acutPrintf(L"\nEtaz nije moguc: kanal je prekratak ili je razlika kota premala za dva koljena.");
        else acutPrintf(L"\nEtaz nije moguc: %s",errorText(plan.geometryStatus));
        return Failed;
    }
    tvsOffsetService::Commit output;Outcome result;
    try {result=tvsOffsetService::write(snapshot,request,plan,output);}
    catch(...){acutPrintf(L"\nTVS OFFSET: izuzetak; nepotvrdjena transakcija je ponistena.");return Failed;}
    if(result==Applied){
        current=output.residentOutput;acceptedElevation=output.elevation;acceptedAngle=output.angle;
        try {tvsOffsetSession::applied(acdbHostApplicationServices()->workingDatabase(),original,output.output,output.before);}
        catch(...){}
    }
    return result;
}
// Size dialog changed the level while drawing: the Z dialog opens with that level proposed;
// U redu writes the etaz for the values in the dialog, Otkazi = no etaz.
inline Outcome dialogTo(TVS_Pipe*& current,double proposed,double angle,double& acceptedElevation,double& acceptedAngle){
    if(!current)return Failed;
    tvsOffsetService::Snapshot snapshot;if(!tvsOffsetService::capture(current->objectId(),tvsOffsetOperation::Last,snapshot))return Failed;
    dgChangeZ dg;dg.startZ=snapshot.physical.elevation;dg.nextZ=proposed;dg.Axis=angle;dg.height=snapshot.physical.b;
    dg.evaluate=[&](double next,double a,tvsOffset::Result& g,CString& why)->bool{return evaluate(snapshot,next,a,g,why);};
    dg.minimum=[&](double a,double& rise,CString& why)->bool{return minimumRise(snapshot,a,rise,why);};
    if(dg.DoModal()!=IDOK)return Cancelled;
    return executeTo(current,dg.nextZ,dg.Axis,acceptedElevation,acceptedAngle);
}
inline void standalone(){
    try {
        ads_name entity;ads_point pick;
        if(tvsCoordinates::selectEntity(L"\nIzaberite obican horizontalni pravougaoni TVS kanal: ",entity,pick)!=RTNORM)return;
        AcDbObjectId id;if(acdbGetObjectId(id,entity)!=Acad::eOk)return;
        ACHAR value[32]=L"";acedInitGet(0,L"Prvi Posljednji");
        const int status=acedGetKword(L"\nSlobodan kraj [Prvi/Posljednji] <Posljednji>: ",value);
        if(status!=RTNORM&&status!=RTNONE)return;
        const auto end=status==RTNORM&&_wcsicmp(value,L"Prvi")==0?tvsOffsetOperation::First:tvsOffsetOperation::Last;
        tvsOffsetService::Commit output;const Outcome result=interact(id,end,globalAxis,output);
        if(result==NoChange)acutPrintf(L"\nTVS_OFFSET: NoChange; nema upisa.");
        else if(result==Cancelled)acutPrintf(L"\nTVS_OFFSET: otkazano; nema upisa.");
        else if(result==Failed)acutPrintf(L"\nTVS_OFFSET: operacija nije primijenjena.");
        // Standalone intentionally does not touch current pipe, globals or drawing-session history.
    }catch(...){acutPrintf(L"\nTVS_OFFSET: izuzetak; nepotvrdjena transakcija je ponistena.");}
}
}
#endif

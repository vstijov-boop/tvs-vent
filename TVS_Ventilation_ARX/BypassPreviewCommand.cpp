#include "StdAfx.h"
#ifdef TVS_BYPASS_PREVIEW
#include "BypassPreviewCommand.h"
#include "../geometry/bypass/PreviewPresentation.h"
#include "TVS_Pipe.h"
#include "TVS_TAP.h"
#include "DrawingUnits.h"
#include "acgiTransient.h"
#include "dbpl.h"
#include "dbobjptr.h"
#include <memory>
#include <sstream>
#include <cstdlib>
#ifdef TVS_OFFSET_INTEGRATION
#include "OffsetAssemblyData.h"
#endif
#include "BypassSideDetail.h"
#include "BypassSideDetailTest.h"
#include "BypassService.h"
#include "BypassDialogState.h"
static_assert(EN_CHANGE==tvsBypassUx::kEnChange&&CBN_SELCHANGE==tvsBypassUx::kCbnSelChange&&BN_CLICKED==tvsBypassUx::kBnClicked,"Win32 notification codes");
static_assert(RadiusTypeRect_RadiusConstant==tvsBypassUx::RadiusConstant&&RadiusTypeRect_RadiusVariable==tvsBypassUx::RadiusVariable
 &&RadiusTypeRect_RadiusSpecific==tvsBypassUx::RadiusSpecific,"TVS radius modes");
namespace {
using namespace tvsBypassPreview;
static std::wstring wide(const std::string& s){
 int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,NULL,0);if(!n)return L"";
 std::vector<wchar_t> out(n);MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,&out[0],n);return &out[0];
}
static std::wstring number(double x){wchar_t buf[80];swprintf_s(buf,L"%.9g",x);return buf;}
// Prostor prije / poslije in the dialog: one decimal, cut toward s = 0 (never more room than drawn).
static std::wstring windowNumber(double x){return number((x<0?std::ceil(x*10):std::floor(x*10))/10);}
static bool readSegment(const AcDbObjectId& id,Segment& out){
 AcDbObjectPointer<TVS_Pipe> p(id,AcDb::kForRead);
 if(p.openStatus()!=Acad::eOk){acutPrintf(L"\nIzaberite pravi TVS kanal, bez XREF-a/bloka.");return false;}
 AcDbDatabase* db=acdbHostApplicationServices()->workingDatabase();
 AcDbObjectPointer<AcDbBlockTableRecord> owner(p->ownerId(),AcDb::kForRead);
 if(p->database()!=db||owner.openStatus()!=Acad::eOk||!owner->isLayout()||p->ownerId()!=db->currentSpaceId()){
  acutPrintf(L"\nPotreban je direktan kanal u aktivnom Model prostoru.");return false;}
 bool marked=false;
#ifdef TVS_OFFSET_INTEGRATION
 marked=tvsOffsetData::marked(p.object());
#endif
 out.first=Point(p->FirstPoint.x,p->FirstPoint.y,p->FirstPoint.z);
 out.last=Point(p->LastPoint.x,p->LastPoint.y,p->LastPoint.z);
 out.a=p->SizeA;out.b=p->SizeB;out.elevation=p->get_Elevation();out.rectangular=!p->ThisRound;
 out.rigid=p->DuctType==DuctTypeStill;out.ordinary=!marked;
 return true;
}
static bool readPipe(const ACHAR* prompt,Segment& out,AcDbObjectId& id){
 ads_name name;ads_point pick;if(acedEntSel(prompt,name,pick)!=RTNORM)return false;
 return acdbGetObjectId(id,name)==Acad::eOk&&readSegment(id,out);
}
class Transient {
 AcGiTransientManager* manager;AcDbIntArray viewports;std::vector<AcDbPolyline*> lines;
public:
 Transient():manager(acgiGetTransientManager()){}
 ~Transient(){clear();}
 void clear(){for(auto p:lines){manager->eraseTransient(p,viewports);delete p;}lines.clear();}
 bool show(const View& v,bool allEdges,bool axes){
  if(!manager||!v.ready)return false;
  clear();lines.reserve(10000);
  try {for(const auto& l:planLines(v,allEdges,axes)){
   double dx=l.b.s-l.a.s,dy=l.b.z-l.a.z,length=std::hypot(dx,dy);if(length<=0)continue;
   const double axisPattern[]={20,4,4,4},seamPattern[]={5,4},diagnosticPattern[]={1,5};
   const double* pattern=l.kind==AxisLine?axisPattern:l.kind==JointSymbol?seamPattern:diagnosticPattern;
   int count=l.kind==AxisLine?4:2;double position=0;unsigned part=0;
   do {
    double next=l.kind==PhysicalOutline?length:(std::min)(length,position+pattern[part%count]);
    if(l.kind==PhysicalOutline||part%2==0){
     if(lines.size()>=10000){clear();return false;}
     std::unique_ptr<AcDbPolyline> p(new AcDbPolyline());
     Point a=v.frame.world(l.a.s+dx*position/length,l.a.z+dy*position/length);
     Point b=v.frame.world(l.a.s+dx*next/length,l.a.z+dy*next/length);
     if(p->addVertexAt(0,AcGePoint2d(a.x,a.y))!=Acad::eOk||p->addVertexAt(1,AcGePoint2d(b.x,b.y))!=Acad::eOk){clear();return false;}
     p->setElevation(v.frame.origin.z);p->setColorIndex(l.member==7?1:l.kind==AxisLine?2:l.kind==JointSymbol?4:l.insulation||l.kind==DiagnosticLine?8:3);
     p->setLineWeight(l.kind==PhysicalOutline?AcDb::kLnWt025:AcDb::kLnWt009);
     if(!manager->addTransient(p.get(),kAcGiDirectShortTerm,128,viewports)){clear();return false;}
     lines.push_back(p.release());
    }
    position=next;++part;
   }while(position<length);
  }}catch(...){clear();throw;}
  return true;
 }

};
static const int FieldCount=tvsBypassUx::FieldCount;
static double Options::* const fields[FieldCount]={&Options::ri,&Options::insulation,&Options::obstacleInsulation,&Options::clearance,&Options::reserve,
 &Options::minSlope,&Options::minBridge,&Options::minProjection,&Options::left,&Options::right,&Options::floor,&Options::ceiling,
 &Options::timeMs,&Options::calls,&Options::cells,&Options::depthStep,&Options::bridgeStep,&Options::maxDepth,&Options::depthLevels,
 &Options::bridgeLevels,&Options::positions,&Options::seedSolves,&Options::proposals,&Options::inset,&Options::wTolerance,&Options::dTolerance};
static const wchar_t* labels[FieldCount]={L"Unutrašnji radijus koljena Ri (mm)",L"Izolacija trase, mm *",L"Izolacija prepreke, mm *",L"Obavezan razmak, mm",L"Projektna rezerva, mm",
 L"Min. dužina kosog komada (mm)",L"Min. dužina srednjeg komada C (mm)",L"Min. projekcija, mm",L"Početak prozora s (mm)",L"Kraj prozora s (mm)",L"Donja granica Z, mm (opciono)",L"Gornja granica Z, mm (opciono)",
 L"Vrijeme, ms (max 10000)",L"Checker pozivi (max 128)",L"Ćelije (max 1000000)",L"Korak D, mm",L"Korak C, mm",L"Max. traženi D, mm",L"Nivoi D (max 128)",L"Prijedlozi C (max 16)",L"Položaji (max 16)",L"Seed solve (max 128)",L"Prijedlozi (max 2048)",L"Inset prozora, mm",L"Prag poboljšanja W, mm",L"Prag poboljšanja D, mm"};
// Dialog after the user's mockup "Obilazak kanala" (2026-11-29): Novi kanal / Prepreka / Geometrija
// prolaza, the limits row, the s-z section (filled bodies, protective envelope of the axis), a
// coloured result line, key values and the table of pieces. Recomputed on every change (short
// budget), "Pokušaj kraći prolaz" searches with the full budget. No confirmation checkbox: the
// units are shown in the header, the only confirmation is Prihvati. Base layout 1204 x 720.
struct Dialog {
 Snapshot snapshot;bool reverse,loading,unitFromRecord,unitDefault,advanced,showDimensions,showAxes,allEdges,canAccept;double scaleX,scaleY;Engine engine;View view;Options options;
 std::wstring values[FieldCount];int units,angle,side;HWND window;HFONT font,smallFont,bold;HBRUSH banner;int bannerState;
 // Per-document design settings (CDocData) and the TVS radius mode. Geometry, units,
 // window and Z limits always come from the newly selected objects.
 tvsBypassUx::Memory& memory;tvsBypassUx::RadiusSetting radiusSetting;bool riEdited,insulationProposed;std::wstring riSource;
 Dialog(const Snapshot& s,bool r,double factor,bool known,tvsBypassUx::Memory& remembered,const tvsBypassUx::RadiusSetting& radius,bool accept=false):snapshot(s),reverse(r),loading(true),unitFromRecord(known),unitDefault(false),advanced(false),showDimensions(true),showAxes(true),allEdges(false),canAccept(accept),scaleX(1),scaleY(1),units(known?(factor==1?0:factor==10?1:2):-1),angle(1),side(0),window(NULL),font(NULL),smallFont(NULL),bold(NULL),banner(NULL),bannerState(0),
  memory(remembered),radiusSetting(radius),riEdited(false),insulationProposed(false){
  for(int j=0;j<FieldCount;++j)values[j]=number(options.*fields[j]);
  values[1]=values[2]=L"";values[10]=values[11]=L"";
  insulationProposed=tvsBypassUx::apply(memory,values,angle,side);
  if(values[1].empty())values[1]=L"0";if(values[2].empty())values[2]=L"0";   // no confirmation box: 0 = none, visible in the field
  proposeRadius();
  Frame f=engine.frame(s,factor,r);if(known&&f.valid){values[8]=windowNumber(f.left);values[9]=windowNumber(f.right);}else values[8]=values[9]=L"";
 }
 // Ri from the active TVS radius mode (or Rc = 1.0 x B) for the selected duct; a value
 // the user typed in this dialog is never overwritten. Needs known units.
 void proposeRadius(){
  if(riEdited)return;const double f=factor();if(!(f>0))return;
  const Frame fr=engine.frame(snapshot,f,reverse);if(!fr.valid)return;
  const tvsBypassUx::RadiusProposal p=tvsBypassUx::radius(radiusSetting,fr.height,f);if(!p.ok)return;
  values[0]=number(p.ri);riSource=p.source;
  if(window){const bool was=loading;loading=true;SetDlgItemTextW(window,100,values[0].c_str());loading=was;}
 }
 ~Dialog(){fonts(false);if(banner)DeleteObject(banner);}
 void fonts(bool make){
  if(font){DeleteObject(font);font=NULL;}if(smallFont){DeleteObject(smallFont);smallFont=NULL;}if(bold){DeleteObject(bold);bold=NULL;}
  if(!make)return;const double k=(std::min)(scaleX,scaleY);
  font=CreateFontW(-(int)(13*k),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  smallFont=CreateFontW(-(int)(11*k),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  bold=CreateFontW(-(int)(13*k),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
 }
 double factor()const{return units==0?1:units==1?10:units==2?1000:0;}
 HWND child(const wchar_t* klass,const wchar_t* text,DWORD style,int id,int x,int y,int w,int h,HFONT f=NULL){
  HWND c=CreateWindowExW(klass==std::wstring(L"EDIT")?WS_EX_CLIENTEDGE:0,klass,text,WS_CHILD|WS_VISIBLE|style,(int)(x*scaleX),(int)(y*scaleY),(int)(w*scaleX),(int)(h*scaleY),window,(HMENU)(INT_PTR)id,AfxGetInstanceHandle(),NULL);
  SendMessage(c,WM_SETFONT,(WPARAM)(f?f:font),TRUE);return c;
 }
 std::wstring text(int id){wchar_t value[512];GetDlgItemTextW(window,id,value,512);return value;}
 static std::wstring mm(double v){return wide(displayNumber(v,0))+L" mm";}
 // Values read from the drawing (group boxes) and the header line.
 void source(){
  Frame f=engine.frame(snapshot,factor(),reverse);
  if(f.valid){
   SetDlgItemTextW(window,620,(f.routeRound?L"Ø"+wide(displayNumber(f.width,0)):wide(displayNumber(f.width,0))+L" × "+wide(displayNumber(f.height,0))).append(L" mm").c_str());
   SetDlgItemTextW(window,621,mm(f.z0).c_str());
   SetDlgItemTextW(window,623,(f.obstacleRound?L"Ø"+wide(displayNumber(f.obstacleWidth,0)):wide(displayNumber(f.obstacleWidth,0))+L" × "+wide(displayNumber(f.obstacleHeight,0))).append(L" mm").c_str());
   SetDlgItemTextW(window,624,mm(f.obstacleZ).c_str());
   std::wstring cross=f.crossingSine()<1?L"Ukrštanje "+wide(displayNumber(std::asin(f.crossingSine())*180/3.141592653589793,0))+L"° · razmak se traži kao razmak/sin u presjeku.":L"Upravno ukrštanje · razmak u presjeku je prostorni razmak.";
   SetDlgItemTextW(window,625,cross.c_str());
  }else{SetDlgItemTextW(window,620,L"—");SetDlgItemTextW(window,621,L"—");SetDlgItemTextW(window,623,L"—");SetDlgItemTextW(window,624,L"—");SetDlgItemTextW(window,625,wide(f.reason).c_str());}
  std::wstring head=L"Fizičke mjere: mm · jedinice crteža: ";
  head+=unitFromRecord?L"TVS zapis crteža":unitDefault?L"TVS podrazumijevano (mm)":L"ručni izbor";
  SetDlgItemTextW(window,600,head.c_str());
  std::wstring note;
  if(!riSource.empty())note=L"Ri: "+riSource+(riEdited?L" (ručno izmijenjen)":L"")+L".";
  if(insulationProposed)note+=L" Izolacije i podešavanja su prijedlog iz prethodnog unosa u ovom crtežu – provjerite.";
  SetDlgItemTextW(window,601,note.c_str());
 }
 // Layout pieces (base units).
 RECT scaled(int x,int y,int w,int h)const{RECT r={(LONG)(x*scaleX),(LONG)(y*scaleY),(LONG)((x+w)*scaleX),(LONG)((y+h)*scaleY)};return r;}
 RECT sectionArea()const{return scaled(12,276,1180,246);}
 RECT resultArea()const{return scaled(12,570,1180,96);}
 void redrawSection(){RECT a=sectionArea(),b=resultArea();InvalidateRect(window,&a,FALSE);InvalidateRect(window,&b,FALSE);}
 void setBanner(int state,const std::wstring& value){bannerState=state;SetDlgItemTextW(window,800,value.c_str());InvalidateRect(GetDlgItem(window,800),NULL,TRUE);}
 void buttons(){const bool ok=view.ready&&engine.ready();EnableWindow(GetDlgItem(window,701),ok);EnableWindow(GetDlgItem(window,703),ok);EnableWindow(GetDlgItem(window,704),canAccept&&ok);}
 void invalidate(){const bool wasReady=view.ready;engine.invalidate();view=View();buttons();
  setBanner(0,L"Ulazi su promijenjeni – računa se ponovo…");if(wasReady)redrawSection();
  SetTimer(window,1,450,NULL);}   // live recompute after a short pause in typing
 void capture(){for(int j=0;j<FieldCount;++j)values[j]=text(100+j);
  units=(int)SendDlgItemMessage(window,502,CB_GETCURSEL,0,0);angle=(int)SendDlgItemMessage(window,501,CB_GETCURSEL,0,0);
  side=IsDlgButtonChecked(window,511)==BST_CHECKED?1:0;}
 bool parse(){capture();options=Options();
  if(units<0||angle<0){setBanner(2,L"Izaberite jedinice crteža.");return false;}
  for(int j=0;j<FieldCount;++j){std::wstring value=values[j];
   if((j==10||j==11)&&value.empty())continue;
   for(auto& c:value)if(c==L',')c=L'.';
   wchar_t* end=NULL;double x=wcstod(value.c_str(),&end);
   if(value.empty()||end==value.c_str()||*end||!finite(x)){
    std::wstring error=L"Nedostaje / nevažeće: ";error+=labels[j];error+=L". Za nultu izolaciju unesite 0.";
    if(j==7||j>=12){advanced=true;CheckDlgButton(window,504,BST_CHECKED);fieldLayout();}
    setBanner(2,error);return false;}
   options.*fields[j]=x;
  }
  options.confirmed=true;options.useFloor=!values[10].empty();options.useCeiling=!values[11].empty();options.angle=30+15*angle;options.above=side==1;
  tvsBypassUx::store(memory,values,angle,side); // design settings of this document
  return true;
 }
 // improve = "Pokušaj kraći prolaz" (full time budget); live recompute stays short.
 void calculate(bool improve){
  KillTimer(window,1);
  if(!parse()){engine.invalidate();view=View();buttons();redrawSection();return;}
  if(!improve)options.timeMs=(std::min)(options.timeMs,1500.0);
  EnableWindow(GetDlgItem(window,702),FALSE);
  setBanner(3,improve?L"Traži se kraći prolaz…":L"Računa se…");UpdateWindow(window);
  struct WaitCursor {HCURSOR old;WaitCursor():old(SetCursor(LoadCursor(NULL,IDC_WAIT))){}~WaitCursor(){SetCursor(old);}} wait;
  try{view=engine.calculate(snapshot,factor(),reverse,options,improve);refreshResult();}
  catch(...){engine.invalidate();view=View();setBanner(2,L"Greška računanja. Crtež nije mijenjan.");}
  EnableWindow(GetDlgItem(window,702),TRUE);buttons();redrawSection();
 }
 std::wstring resultLine()const{
  std::wstring t=L"Izvodljivo · prolaz "+std::wstring(options.above?L"iznad":L"ispod")+L" prepreke · najmanji razmak ";
  t+=exactGap(view)?wide(displayNumber(view.gapLo,2))+L" mm":L"≥ "+wide(guaranteedGap(view));
  t+=L" (zahtjev "+wide(displayNumber(options.clearance,0))+L" mm) · zahvat "+wide(displayNumber(view.W,0))+L" mm · otklon ose "+wide(displayNumber(view.D,0))+L" mm.";
  return t;
 }
 void refreshResult(){
  if(view.ready)setBanner(1,advanced?wide(view.status)+L"\r\n"+wide(view.details):resultLine());
  else if(!view.status.empty())setBanner(2,L"Nema prolaza: "+wide(view.status)+(advanced?L"\r\n"+wide(view.details):L" Promijenite stranu, ugao, prostor ili minimalne dužine."));
  else setBanner(0,L"Unesite podatke – rezultat se računa pri svakoj promjeni.");
 }
 void place(int id,int x,int y,int w,int h,bool show=true){HWND c=GetDlgItem(window,id);if(!c)return;
  SetWindowPos(c,NULL,(int)(x*scaleX),(int)(y*scaleY),(int)(w*scaleX),(int)(h*scaleY),SWP_NOZORDER|(show?SWP_SHOWWINDOW:SWP_HIDEWINDOW));}
 // Advanced: the diagnostic budgets take the place of the result tables.
 void fieldLayout(){
  const int expert[]={7,12,13,14,15,16,17,18,19,20,21,22,23,24,25};
  for(int i=0;i<15;++i){const int j=expert[i],x=12+(i/5)*395,y=572+(i%5)*19;
   place(1000+j,x,y+1,250,18,advanced);place(100+j,x+252,y,90,18,advanced);}
  place(507,760,250,260,100,advanced);
  RECT r=resultArea();InvalidateRect(window,&r,TRUE);refreshResult();
 }
 // Window size the user last chose (this AutoCAD session; UI geometry only, never drawing data),
 // in 96-dpi units (100 %): the same size on a laptop at 200 % and on a monitor at 100 %.
 static SIZE& lastSize(){static SIZE size={0,0};return size;}
 // Scale of the monitor the dialog is on (1 = 96 dpi = 100 %). AutoCAD is DPI aware, so the
 // window is in physical pixels: the base size is multiplied by this (high-resolution laptops).
 static double dpiScale(HWND h){
  typedef UINT (WINAPI *DpiForWindow)(HWND);
  static DpiForWindow forWindow=(DpiForWindow)GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow");
  UINT dpi=forWindow&&h?forWindow(h):0;
  if(!dpi){HDC dc=GetDC(h);const int d=dc?GetDeviceCaps(dc,LOGPIXELSX):96;if(dc)ReleaseDC(h,dc);dpi=d>0?static_cast<UINT>(d):96;}
  const double k=dpi/96.0;return k<1?1:k>4?4:k;
 }
 void init(HWND h){window=h;const double k=dpiScale(h);
  RECT work;SystemParametersInfo(SPI_GETWORKAREA,0,&work,0);
  MONITORINFO monitor={};monitor.cbSize=sizeof(monitor);if(GetMonitorInfoW(MonitorFromWindow(GetParent(h),MONITOR_DEFAULTTONEAREST),&monitor))work=monitor.rcWork;
  // Default 1060 x 740 (96 dpi); resizable, and the chosen size is kept.
  const LONG availableW=work.right-work.left-20,availableH=work.bottom-work.top-20;
  const LONG width=(std::min)((LONG)((lastSize().cx>0?lastSize().cx:1060L)*k),availableW),height=(std::min)((LONG)((lastSize().cy>0?lastSize().cy:740L)*k),availableH);
  SetWindowPos(h,NULL,work.left+(work.right-work.left-width)/2,work.top+(work.bottom-work.top-height)/2,width,height,SWP_NOZORDER);
  build();
  if(!view.ready)SetTimer(window,1,50,NULL);   // first result as soon as the dialog is shown (back from the preview: same candidate)
 }
 // Rebuild all controls for the current client size (initial show and after a resize).
 void rebuild(){capture();while(HWND c=GetWindow(window,GW_CHILD))DestroyWindow(c);build();InvalidateRect(window,NULL,TRUE);}
 // label + edit + unit in one row of a group
 void field(int j,const wchar_t* label,int x,int y,int labelW,int editW){
  child(L"STATIC",label,0,1000+j,x,y+3,labelW,20);
  child(L"EDIT",values[j].c_str(),ES_AUTOHSCROLL|ES_RIGHT|WS_TABSTOP,100+j,x+labelW,y,editW,23);
  child(L"STATIC",L"mm",0,0,x+labelW+editW+5,y+3,30,20,smallFont);
 }
 void build(){HWND h=window;loading=true;
  RECT client;GetClientRect(h,&client);scaleX=client.right/1204.0;scaleY=client.bottom/720.0;fonts(true);
  child(L"STATIC",L"Obilazak kanala",0,0,12,8,300,22,bold);
  child(L"STATIC",L"",SS_RIGHT,600,500,10,560,20,smallFont);
  HWND c=child(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP,502,1110,6,82,100);
  for(auto s:{L"mm",L"cm",L"m"})SendMessage(c,CB_ADDSTRING,0,(LPARAM)s);if(units>=0)SendMessage(c,CB_SETCURSEL,units,0);
  // Novi kanal
  child(L"BUTTON",L"Novi kanal",BS_GROUPBOX,0,12,34,380,152,bold);
  child(L"STATIC",L"A × B",0,0,26,60,130,20);child(L"STATIC",L"",0,620,160,60,220,20,bold);
  child(L"STATIC",L"Kota ose",0,0,26,86,130,20);child(L"STATIC",L"",0,621,160,86,220,20,bold);
  field(1,L"Izolacija",26,110,134,90);
  child(L"STATIC",L"Ulaz / izlaz: ista kota, isti presjek. Obilazak se dodaje kao vertikalni otklon.",0,0,26,140,356,38,smallFont);
  // Prepreka
  child(L"BUTTON",L"Prepreka",BS_GROUPBOX,0,402,34,380,152,bold);
  child(L"STATIC",L"Širina × visina",0,0,416,60,130,20);child(L"STATIC",L"",0,623,550,60,220,20,bold);
  child(L"STATIC",L"Kota ose",0,0,416,86,130,20);child(L"STATIC",L"",0,624,550,86,220,20,bold);
  field(2,L"Izolacija",416,110,134,90);
  child(L"STATIC",L"",0,625,416,140,356,38,smallFont);
  // Geometrija prolaza
  child(L"BUTTON",L"Geometrija prolaza",BS_GROUPBOX,0,792,34,400,152,bold);
  child(L"BUTTON",L"Ispod",BS_AUTORADIOBUTTON|WS_GROUP|WS_TABSTOP,510,806,58,90,22);
  child(L"BUTTON",L"Iznad",BS_AUTORADIOBUTTON,511,900,58,90,22);
  CheckRadioButton(h,510,511,side==1?511:510);
  child(L"STATIC",L"Ugao koljena",0,0,806,88,170,20);c=child(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP|WS_GROUP,501,976,84,100,100);
  for(auto s:{L"30°",L"45°",L"60°"})SendMessage(c,CB_ADDSTRING,0,(LPARAM)s);SendMessage(c,CB_SETCURSEL,angle,0);
  field(0,L"Unutrašnji Ri",806,112,170,100);
  field(3,L"Čisti razmak ≥",806,140,170,100);
  // limits
  field(8,L"Prostor prije",12,196,110,70);field(9,L"poslije",244,196,70,70);
  field(5,L"Kosi komadi ≥",440,196,110,70);field(6,L"Srednji pravi ≥",668,196,120,70);
  field(4,L"Projektna rezerva",12,224,140,70);field(10,L"Donja granica Z",270,224,125,80);field(11,L"Gornja granica Z",520,224,125,80);
  child(L"STATIC",L"prazno = bez granice",0,0,780,227,160,20,smallFont);
  child(L"STATIC",L"",0,601,900,190,292,60,smallFont);
  // section
  child(L"STATIC",L"Uzdužni vertikalni presjek s–z · jednaka skala osa",0,602,12,254,500,20,bold);
  child(L"BUTTON",L"Kote",BS_AUTOCHECKBOX|WS_TABSTOP,505,1040,252,70,22);CheckDlgButton(h,505,showDimensions?BST_CHECKED:BST_UNCHECKED);
  child(L"BUTTON",L"Ose",BS_AUTOCHECKBOX|WS_TABSTOP,506,1120,252,70,22);CheckDlgButton(h,506,showAxes?BST_CHECKED:BST_UNCHECKED);
  c=child(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP,507,760,250,260,100);
  SendMessage(c,CB_ADDSTRING,0,(LPARAM)L"Konture (dijagnostika, bez zaklanjanja)");
  SendMessage(c,CB_ADDSTRING,0,(LPARAM)L"Sve ivice — dijagnostika (bez zaklanjanja)");SendMessage(c,CB_SETCURSEL,allEdges?1:0,0);
  // result line, then the advanced fields (hidden) over the result tables
  child(L"STATIC",L"",SS_LEFT,800,12,528,1180,38);
  for(int j:{7,12,13,14,15,16,17,18,19,20,21,22,23,24,25}){child(L"STATIC",labels[j],0,1000+j,0,0,10,10,smallFont);child(L"EDIT",values[j].c_str(),ES_AUTOHSCROLL|ES_RIGHT|WS_TABSTOP,100+j,0,0,10,10,smallFont);}
  // buttons
  child(L"BUTTON",L"Napredno / dijagnostika",BS_AUTOCHECKBOX|WS_TABSTOP,504,12,680,200,22);CheckDlgButton(h,504,advanced?BST_CHECKED:BST_UNCHECKED);
  child(L"BUTTON",L"Pokušaj kraći prolaz",BS_PUSHBUTTON|WS_TABSTOP,702,222,676,180,30);
  child(L"BUTTON",L"Pregled u crtežu",BS_PUSHBUTTON|WS_TABSTOP,701,660,676,140,30);
  child(L"BUTTON",L"Umetni detalj…",BS_PUSHBUTTON|WS_TABSTOP,703,808,676,130,30);
  child(L"BUTTON",L"Prihvati obilazak",BS_PUSHBUTTON|WS_TABSTOP,704,946,676,140,30);
  if(!canAccept)ShowWindow(GetDlgItem(h,704),SW_HIDE); // TVS_BYPASS_PREVIEW never writes
  child(L"BUTTON",L"Otkaži",BS_PUSHBUTTON|WS_TABSTOP,IDCANCEL,1094,676,98,30);
  buttons();source();fieldLayout();loading=false;
 }
 // ---- painting: section (filled bodies) and the result tables ----
 void paint(){
  PAINTSTRUCT ps;HDC screen=BeginPaint(window,&ps);
  RECT client;GetClientRect(window,&client);
  HDC dc=CreateCompatibleDC(screen);HBITMAP bitmap=dc?CreateCompatibleBitmap(screen,(std::max)(1L,client.right),(std::max)(1L,client.bottom)):NULL;
  if(!dc||!bitmap){if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);dc=screen;bitmap=NULL;}
  HGDIOBJ oldBitmap=bitmap?SelectObject(dc,bitmap):NULL;
  HGDIOBJ oldFont=SelectObject(dc,font);int oldBk=SetBkMode(dc,TRANSPARENT);COLORREF oldColor=GetTextColor(dc);
  const RECT area=sectionArea(),results=resultArea();
  paintSection(dc,area);
  if(!advanced){FillRect(dc,&results,GetSysColorBrush(COLOR_BTNFACE));paintResults(dc,results);}
  SetTextColor(dc,oldColor);SetBkMode(dc,oldBk);SelectObject(dc,oldFont);
  if(bitmap){BitBlt(screen,area.left,area.top,area.right-area.left,area.bottom-area.top,dc,area.left,area.top,SRCCOPY);
   if(!advanced)BitBlt(screen,results.left,results.top,results.right-results.left,results.bottom-results.top,dc,results.left,results.top,SRCCOPY);
   SelectObject(dc,oldBitmap);DeleteObject(bitmap);DeleteDC(dc);}
  EndPaint(window,&ps);
 }
 void text(HDC dc,int x,int y,int w,int h,const std::wstring& t,COLORREF color,UINT align=DT_LEFT,HFONT f=NULL){
  HGDIOBJ old=f?SelectObject(dc,f):NULL;RECT r={x,y,x+w,y+h};SetTextColor(dc,color);
  DrawTextW(dc,t.c_str(),(int)t.size(),&r,align|DT_SINGLELINE|DT_END_ELLIPSIS|DT_VCENTER);if(old)SelectObject(dc,old);}
 void paintSection(HDC dc,const RECT& area){
  HBRUSH white=CreateSolidBrush(RGB(255,255,255));FillRect(dc,&area,white);DeleteObject(white);
  HPEN frame=CreatePen(PS_SOLID,1,RGB(205,210,216));HGDIOBJ oldPen=SelectObject(dc,frame),oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
  Rectangle(dc,area.left,area.top,area.right,area.bottom);SelectObject(dc,oldPen);DeleteObject(frame);SelectObject(dc,oldBrush);
  if(!view.ready||view.axis.size()!=8){
   text(dc,area.left,area.top,area.right-area.left,area.bottom-area.top,view.status.empty()?L"Presjek se prikazuje kada je prolaz izračunat.":L"Nema prolaza za ove ulaze.",RGB(120,120,120),DT_CENTER);return;}
  const int padL=(int)(70*scaleX),padR=(int)(20*scaleX),padT=(int)(28*scaleY),padB=(int)((showDimensions?46:16)*scaleY);
  RECT plot={area.left+padL,area.top+padT,area.right-padR,area.bottom-padB};
  double sl=1e100,sr=-1e100,zl=1e100,zr=-1e100;
  for(const auto& c:view.profile)for(const auto& p:c.points){sl=std::fmin(sl,p.s);sr=std::fmax(sr,p.s);zl=std::fmin(zl,p.z);zr=std::fmax(zr,p.z);}
  const Frame& f=view.frame;const double envelope=options.obstacleInsulation+options.clearance+options.insulation+f.height/2;
  const bool square=f.crossingSine()==1;
  if(square){zl=std::fmin(zl,f.obstacleZ-f.obstacleHeight/2-envelope);zr=std::fmax(zr,f.obstacleZ+f.obstacleHeight/2+envelope);}
  if(options.useFloor)zl=std::fmin(zl,options.floor);if(options.useCeiling)zr=std::fmax(zr,options.ceiling);
  const double scale=std::fmin((plot.right-plot.left)/(sr-sl+1),(plot.bottom-plot.top)/(zr-zl+1));
  const double x0=plot.left+(plot.right-plot.left-(sr-sl)*scale)/2,y0=plot.top+(plot.bottom-plot.top-(zr-zl)*scale)/2;
  auto px=[&](double s){return (int)(x0+(s-sl)*scale);};auto py=[&](double z){return (int)(y0+(zr-z)*scale);};
  auto line=[&](int x1,int y1,int x2,int y2,COLORREF color,int style=PS_SOLID){HPEN p=CreatePen(style,1,color);HGDIOBJ old=SelectObject(dc,p);MoveToEx(dc,x1,y1,NULL);LineTo(dc,x2,y2);SelectObject(dc,old);DeleteObject(p);};
  auto polygon=[&](const Curve& c,COLORREF fill,COLORREF edge,int style){
   std::vector<POINT> pts;for(const auto& p:c.points){POINT q={px(p.s),py(p.z)};pts.push_back(q);}if(pts.size()<2)return;
   HPEN pen=CreatePen(style,1,edge);HBRUSH brush=fill==CLR_INVALID?NULL:CreateSolidBrush(fill);
   HGDIOBJ op=SelectObject(dc,pen),ob=SelectObject(dc,brush?(HGDIOBJ)brush:GetStockObject(HOLLOW_BRUSH));
   if(brush&&pts.size()>=3)Polygon(dc,&pts[0],(int)pts.size());else Polyline(dc,&pts[0],(int)pts.size());
   SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(pen);if(brush)DeleteObject(brush);};
  // horizontal grid / z labels
  {const double span=zr-zl;double step=50;for(double k:{50.0,100.0,200.0,250.0,500.0,1000.0}){step=k;if(span/k<=6)break;}
   for(double z=std::ceil(zl/step)*step;z<=zr;z+=step){const int y=py(z);line(plot.left,y,plot.right,y,RGB(236,239,242));
    text(dc,area.left+4,y-8,padL-8,16,L"z "+wide(displayNumber(z,0)),RGB(110,115,120),DT_RIGHT,smallFont);}}
  // bodies: insulation (dotted), metal filled; obstacle grey; the axis dash-dot
  for(const auto& c:view.profile)if(c.kind==PhysicalOutline&&c.insulation&&(c.member==7?options.obstacleInsulation>0:options.insulation>0))polygon(c,RGB(250,236,210),RGB(200,130,40),PS_DOT);
  for(const auto& c:view.profile)if(c.kind==PhysicalOutline&&!c.insulation&&c.member<7)polygon(c,RGB(214,232,242),RGB(70,120,150),PS_SOLID);
  for(const auto& c:view.profile)if(c.member==7&&!c.insulation)polygon(c,RGB(214,218,224),RGB(90,98,108),PS_SOLID);
  for(const auto& c:view.profile)if(c.kind==AxisLine&&showAxes)polygon(c,CLR_INVALID,RGB(110,120,130),PS_DASHDOT);
  // protective envelope of the axis (perpendicular crossing): the axis never enters it
  if(square){HPEN pen=CreatePen(PS_DASH,1,RGB(200,130,40));HGDIOBJ op=SelectObject(dc,pen),ob=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
   const int r=(int)(envelope*scale);
   if(f.obstacleRound){const double R=f.obstacleWidth/2+envelope;Ellipse(dc,px(-R),py(f.obstacleZ+R),px(R),py(f.obstacleZ-R));}
   else RoundRect(dc,px(-f.obstacleWidth/2-envelope),py(f.obstacleZ+f.obstacleHeight/2+envelope),px(f.obstacleWidth/2+envelope),py(f.obstacleZ-f.obstacleHeight/2-envelope),2*r,2*r);
   SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(pen);}
  if(options.useFloor)line(plot.left,py(options.floor),plot.right,py(options.floor),RGB(130,50,170),PS_DASH);
  if(options.useCeiling)line(plot.left,py(options.ceiling),plot.right,py(options.ceiling),RGB(130,50,170),PS_DASH);
  text(dc,px(-f.obstacleWidth/2),py(f.obstacleZ)-9,px(f.obstacleWidth/2)-px(-f.obstacleWidth/2),18,L"Prepreka",RGB(60,66,74),DT_CENTER,bold);
  if(!showDimensions)return;
  // witness: the smallest gap
  {HPEN pen=CreatePen(PS_SOLID,2,RGB(200,110,30));HGDIOBJ op=SelectObject(dc,pen);MoveToEx(dc,px(view.witnessBody.s),py(view.witnessBody.z),NULL);LineTo(dc,px(view.witnessObstacle.s),py(view.witnessObstacle.z));SelectObject(dc,op);DeleteObject(pen);
   const int mx=(px(view.witnessBody.s)+px(view.witnessObstacle.s))/2,my=(py(view.witnessBody.z)+py(view.witnessObstacle.z))/2;
   text(dc,mx+6,my-9,170,18,L"min "+wide(displayNumber(view.gapLo,1))+L" mm",RGB(160,80,20),DT_LEFT,smallFont);}
  // passage axis elevation, D rail
  const int yPass=py(view.zPass),xEnd=px(view.axis.back().s);line(xEnd,yPass,area.right-4,yPass,RGB(110,115,120),PS_DOT);
  text(dc,xEnd+6,yPass-16,area.right-xEnd-10,15,L"osa prolaza "+wide(displayNumber(view.zPass,0)),RGB(20,85,155),DT_LEFT,smallFont);
  // dimension rails: W (total) and C (middle) under the plot
  auto tick=[&](int a,int b){line(a-3,b+3,a+3,b-3,RGB(65,65,65));};
  const int wy=area.bottom-(int)(14*scaleY),cy=area.bottom-(int)(32*scaleY);
  int l=px(view.axis.front().s),r=px(view.axis.back().s);line(l,wy,r,wy,RGB(65,65,65));tick(l,wy);tick(r,wy);
  text(dc,l,wy-15,r-l,14,L"zahvat W "+wide(displayNumber(view.W,0))+L" mm",RGB(35,35,35),DT_CENTER,smallFont);
  l=px(view.axis[3].s);r=px(view.axis[4].s);line(l,cy,r,cy,RGB(65,65,65));tick(l,cy);tick(r,cy);
  text(dc,(std::min)(l,r)-60,cy-15,std::abs(r-l)+120,14,L"H "+wide(displayNumber(view.C,0))+L" mm",RGB(35,35,35),DT_CENTER,smallFont);
  // piece names at the slopes
  for(int j=0;j<2;++j){const Vertex& a=view.axis[j==0?1:5];const Vertex& b=view.axis[j==0?2:6];
   text(dc,(px(a.s)+px(b.s))/2-60,(py(a.z)+py(b.z))/2-22,120,16,(j==0?L"S1 ":L"S2 ")+wide(displayNumber(view.slopePhysical[j],0)),RGB(20,85,155),DT_CENTER,smallFont);}
 }
 double elbowLength()const{return (options.ri+view.frame.height/2)*options.angle*3.141592653589793/180;}
 void paintResults(HDC dc,const RECT& a){
  if(!view.ready){text(dc,a.left,a.top,a.right-a.left,24,L"Rezultat će se pojaviti ovdje.",RGB(120,120,120),DT_LEFT,smallFont);return;}
  const int row=(int)(19*scaleY),half=(a.right-a.left)/2-(int)(10*scaleX);
  const std::wstring left[][2]={{L"Kota ose prolaza",wide(displayNumber(view.zPass,1))+L" mm"},{L"Ukupni horizontalni zahvat",wide(displayNumber(view.W,1))+L" mm"},
   {L"Najmanji ostvareni razmak",exactGap(view)?wide(displayNumber(view.gapLo,2))+L" mm":L"≥ "+wide(guaranteedGap(view))},
   {L"Otklon ose D",wide(displayNumber(view.D,1))+L" mm"},{L"Kritični član",wide(memberName(view.criticalRole))}};
  for(int k=0;k<5;++k){text(dc,a.left,a.top+k*row,half-160,row,left[k][0],RGB(60,64,70),DT_LEFT,smallFont);
   text(dc,a.left+half-170,a.top+k*row,170,row,left[k][1],RGB(20,24,30),DT_RIGHT,bold);}
  const int x=a.left+half+(int)(20*scaleX),w=a.right-x,c1=(int)(w*0.46),c2=(int)(w*0.27);
  HBRUSH head=CreateSolidBrush(RGB(228,232,236));RECT hr={x,a.top,a.right,a.top+row};FillRect(dc,&hr,head);DeleteObject(head);
  text(dc,x+6,a.top,c1,row,L"Komad",RGB(40,44,50),DT_LEFT,bold);text(dc,x+c1,a.top,c2,row,L"Fizička dužina",RGB(40,44,50),DT_RIGHT,bold);text(dc,x+c1+c2,a.top,w-c1-c2-6,row,L"XY projekcija",RGB(40,44,50),DT_RIGHT,bold);
  const std::wstring rows[][3]={{L"Koljeno K1–K4 · svako",wide(displayNumber(elbowLength(),1))+L" mm",L"—"},
   {L"Kosi komad S1",wide(displayNumber(view.slopePhysical[0],1))+L" mm",wide(displayNumber(view.slopeProjected[0],1))+L" mm"},
   {L"Srednji pravi H",wide(displayNumber(view.C,1))+L" mm",wide(displayNumber(view.C,1))+L" mm"},
   {L"Kosi komad S2",wide(displayNumber(view.slopePhysical[1],1))+L" mm",wide(displayNumber(view.slopeProjected[1],1))+L" mm"}};
  for(int k=0;k<4;++k){const int y=a.top+(k+1)*row;text(dc,x+6,y,c1,row,rows[k][0],RGB(40,44,50),DT_LEFT,smallFont);
   text(dc,x+c1,y,c2,row,rows[k][1],RGB(20,24,30),DT_RIGHT,smallFont);text(dc,x+c1+c2,y,w-c1-c2-6,row,rows[k][2],RGB(20,24,30),DT_RIGHT,smallFont);}
 }
 static INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){
  Dialog* self=(Dialog*)GetWindowLongPtr(h,DWLP_USER);
  if(m==WM_INITDIALOG){self=(Dialog*)l;SetWindowLongPtr(h,DWLP_USER,l);self->init(h);return TRUE;}
  if(!self)return FALSE;
  if(m==WM_PAINT){self->paint();return TRUE;}
  if(m==WM_CLOSE){KillTimer(h,1);EndDialog(h,IDCANCEL);return TRUE;}
  if(m==WM_TIMER&&w==1){KillTimer(h,1);self->calculate(false);return TRUE;}
  if(m==WM_CTLCOLORSTATIC&&GetDlgCtrlID((HWND)l)==800){   // result line: green / red / grey / blue
   const COLORREF back[]={RGB(236,238,241),RGB(229,243,234),RGB(250,232,230),RGB(232,239,248)},fore[]={RGB(80,86,94),RGB(22,100,52),RGB(160,40,30),RGB(30,70,130)};
   const int s=self->bannerState<0||self->bannerState>3?0:self->bannerState;
   if(self->banner)DeleteObject(self->banner);self->banner=CreateSolidBrush(back[s]);
   SetBkColor((HDC)w,back[s]);SetTextColor((HDC)w,fore[s]);return (INT_PTR)self->banner;}
  if(m==WM_GETMINMAXINFO){MINMAXINFO* mm=(MINMAXINFO*)l;const double k=dpiScale(h);mm->ptMinTrackSize.x=(LONG)(900*k);mm->ptMinTrackSize.y=(LONG)(620*k);return TRUE;}
  if(m==0x02E0&&self){   // WM_DPICHANGED: moved to a monitor with another scale (laptop <-> external monitor)
   const RECT* r=(const RECT*)l;SetWindowPos(h,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
   self->rebuild();return TRUE;}
  if(m==WM_EXITSIZEMOVE){RECT r;GetWindowRect(h,&r);const double k=dpiScale(h);SIZE now={(LONG)((r.right-r.left)/k),(LONG)((r.bottom-r.top)/k)};SIZE& last=lastSize();
   RECT c;GetClientRect(h,&c);if(std::fabs(c.right/1204.0-self->scaleX)>1e-3||std::fabs(c.bottom/720.0-self->scaleY)>1e-3){last=now;self->rebuild();}return TRUE;}
  if(m==WM_COMMAND){int id=LOWORD(w),code=HIWORD(w);
   if(id==IDCANCEL){KillTimer(h,1);EndDialog(h,IDCANCEL);return TRUE;}
   if(id==IDOK)return TRUE; // No accidental Enter-based insertion.
   if(!self->loading&&tvsBypassUx::invalidatesResult(id,code)){
    if(id==100)self->riEdited=true;
    self->capture();self->invalidate();
    if(id==502){self->unitFromRecord=false;self->unitDefault=false;Frame f=self->engine.frame(self->snapshot,self->factor(),self->reverse);self->loading=true;
     if(f.valid){SetDlgItemTextW(h,108,windowNumber(f.left).c_str());SetDlgItemTextW(h,109,windowNumber(f.right).c_str());}self->loading=false;
     self->proposeRadius();self->capture();self->source();}
    else if(id==100)self->source();
    return TRUE;}
   if(id==504&&code==BN_CLICKED){self->advanced=IsDlgButtonChecked(h,504)==BST_CHECKED;self->fieldLayout();return TRUE;}
   if((id==505||id==506)&&code==BN_CLICKED){self->showDimensions=IsDlgButtonChecked(h,505)==BST_CHECKED;self->showAxes=IsDlgButtonChecked(h,506)==BST_CHECKED;self->redrawSection();return TRUE;}
   if(id==507&&code==CBN_SELCHANGE){self->allEdges=SendDlgItemMessage(h,507,CB_GETCURSEL,0,0)==1;return TRUE;}
   if(id==702){self->calculate(true);return TRUE;}
   if((id==701||id==703||(id==704&&self->canAccept))&&self->view.ready&&self->engine.ready()){KillTimer(h,1);self->capture();EndDialog(h,id);return TRUE;}
  }return FALSE;
 }
 INT_PTR show(HWND owner){
  const wchar_t title[]=L"TVS — Obilazak kanala";
  std::vector<WORD> buffer((sizeof(DLGTEMPLATE)+sizeof(title)+8)/2,0);
  DLGTEMPLATE t={};t.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|DS_MODALFRAME;t.cx=780;t.cy=500;
  memcpy(&buffer[0],&t,sizeof(t));BYTE* p=(BYTE*)&buffer[0]+sizeof(t);p+=4;memcpy(p,title,sizeof(title));
  return DialogBoxIndirectParamW(AfxGetInstanceHandle(),(DLGTEMPLATE*)&buffer[0],owner,proc,(LPARAM)this);
 }
};
}
void tvsBypassDetailTestCommand(){try{tvsSideDetail::nativeFixture();}catch(const std::exception& e){tvsSideDetail::injectedStage=0;acutPrintf(L"\nNATIVE_DETAIL_FIXTURE_FAILED: %ls",wide(e.what()).c_str());}catch(...){tvsSideDetail::injectedStage=0;acutPrintf(L"\nNATIVE_DETAIL_FIXTURE_FAILED. Disposable test drawing may contain completed fixtures.");}}
void tvsBypassDetailCheckCommand(){
 try{auto used=tvsSideDetail::inventory(acdbHostApplicationServices()->workingDatabase());
  acutPrintf(L"\nBocni detalji: %u lokalnih referenci. %ls",static_cast<unsigned>(used.labels.size()),used.duplicated?L"DUPLIKATI: COPY nije nezavisni detalj; uklonite kopije.":L"Oznake/GUID-i bez otkrivenih duplikata. XREF i ponovljene parent instance nisu globalno provjereni.");
 }catch(...){acutPrintf(L"\nProvjera detalja nije zavrsena; zapis je mozda neispravan ili nedostupan.");}
}
// TVS_BYPASS_DETALJ: static side detail of an EXISTING bypass. Rebuilds the as-built section
// from the filed parent and member geometry (same checker, recorded D/C/s0, no search), proves
// it matches the members to 0.001 mm, then uses the normal detail insertion. Never edits DWG
// objects other than inserting the unlinked detail.
void tvsBypassExistingDetailCommand(){
#ifndef TVS_OFFSET_INTEGRATION
 acutPrintf(L"\nTVS_BYPASS_DETALJ zahtijeva upareni DEV DBX/ARX sa integracijom.");
#else
 try{
  AcDbDatabase* db=acdbHostApplicationServices()->workingDatabase();
  if(!db||!db->tilemode()){acutPrintf(L"\nTVS_BYPASS_DETALJ radi u Model prostoru.");return;}
  ads_name name;ads_point pick;if(acedEntSel(L"\nIzaberite clan postojeceg obilaska: ",name,pick)!=RTNORM)return;
  AcDbObjectId picked;if(acdbGetObjectId(picked,name)!=Acad::eOk)return;
  tvsBypassData::Record r;
  {AcDbObjectPointer<AcDbObject> member(picked,AcDb::kForRead);
   if(member.openStatus()!=Acad::eOk){acutPrintf(L"\nTVS BYPASS DETALJ: objekat nije dostupan.");return;}
   const tvsOffsetData::Status st=tvsBypassData::assembly(member.object(),r);
   if(st!=tvsOffsetData::Valid){acutPrintf(L"\nTVS BYPASS DETALJ: izabrani objekat nije ispravan clan obilaska (%ls). Detalj nije umetnut.",tvsOffsetData::statusText(st));return;}}
  const double f=r.factor;
  AcDbObjectPointer<TVS_Pipe> in(r.inlet,AcDb::kForRead),out(r.outlet,AcDb::kForRead),h(r.members[3],AcDb::kForRead);
  AcDbObjectPointer<TVS_TAP> elbow(r.members[0],AcDb::kForRead);
  if(in.openStatus()!=Acad::eOk||out.openStatus()!=Acad::eOk||h.openStatus()!=Acad::eOk||elbow.openStatus()!=Acad::eOk){
   acutPrintf(L"\nTVS BYPASS DETALJ: ulaz, izlaz ili clan sklopa nije dostupan.");return;}
  // Original straight route = inlet fixed end .. outlet far end, as before the cut.
  Snapshot s;
  const AcGePoint3d first=r.reverse?out->FirstPoint:in->FirstPoint,last=r.reverse?in->LastPoint:out->LastPoint;
  s.route.first=Point(first.x,first.y,first.z);s.route.last=Point(last.x,last.y,last.z);
  s.route.a=in->SizeA;s.route.b=in->SizeB;s.route.elevation=in->get_Elevation();s.route.rigid=s.route.ordinary=true;s.route.rectangular=!in->ThisRound;
  // Obstacle at its CURRENT position (bypass and obstacle may have been moved together);
  // the snapshot recorded at acceptance is the fallback when the obstacle is gone.
  double q[8];for(int j=0;j<8;++j)q[j]=r.obstacleSnapshot[j];
  {AcDbObjectPointer<TVS_Pipe> live(r.obstacle,AcDb::kForRead);
   if(live.openStatus()==Acad::eOk){const double now[]={live->FirstPoint.x,live->FirstPoint.y,live->LastPoint.x,live->LastPoint.y,live->Elev,live->SizeA,live->SizeB,live->FirstPoint.z};
    bool moved=false;for(int j=0;j<8;++j){if(std::fabs(now[j]-q[j])*f>.001)moved=true;q[j]=now[j];}
    if(moved)acutPrintf(L"\nTVS BYPASS DETALJ: prepreka ili obilazak promijenjeni poslije upisa; detalj se racuna i provjerava prema trenutnom polozaju.");}
   else acutPrintf(L"\nTVS BYPASS DETALJ: prepreka nije dostupna; koristi se snimak iz trenutka upisa.");}
  s.obstacle.first=Point(q[0],q[1],q[7]);s.obstacle.last=Point(q[2],q[3],q[7]);s.obstacle.elevation=q[4];s.obstacle.a=q[5];s.obstacle.b=q[6];
  s.obstacle.rigid=s.obstacle.ordinary=true;s.obstacle.rectangular=q[6]>0; // TVS round duct: B = 0
  Options o;o.ri=elbow->get_radius()*f;o.clearance=r.policy[0];o.insulation=r.policy[1];o.obstacleInsulation=r.policy[2];o.reserve=r.policy[3];
  const double degrees=elbow->Swectangle*180/tvsOffset::pi();int angle=0;
  for(int a:{30,45,60})if(std::fabs(degrees-a)<1e-6)angle=a;
  if(!angle){acutPrintf(L"\nTVS BYPASS DETALJ: ugao koljena %.6f nije 30/45/60.",degrees);return;}
  o.angle=angle;o.above=h->Elev>in->Elev;o.minSlope=o.minBridge=o.minProjection=0;o.confirmed=true; // minimums were checked at acceptance
  Engine engine;const Frame fr=engine.frame(s,f,r.reverse);
  if(!fr.valid){acutPrintf(L"\nTVS BYPASS DETALJ: %ls",wide(fr.reason).c_str());return;}
  o.left=fr.left;o.right=fr.right;
  const AcGePoint3d cut=r.reverse?in->FirstPoint:in->LastPoint;
  const double D=std::fabs(h->Elev-in->Elev)*f,C=h->FirstPoint.distanceTo(h->LastPoint)*f;
  const double s0=((cut.x-fr.origin.x)*fr.ux+(cut.y-fr.origin.y)*fr.uy)*f;
  const View v=engine.rebuild(s,f,r.reverse,o,D,C,s0);
  if(!v.ready){acutPrintf(L"\nTVS BYPASS DETALJ: %ls %ls",wide(v.status).c_str(),wide(v.details).c_str());return;}
  // The rebuilt section must be the drawn one.
  auto at=[](const tvsOffset::WorldPoint& w){return AcGePoint3d(w.x,w.y,w.z);};
  const AcGePoint3d outStart=r.reverse?out->LastPoint:out->FirstPoint;
  double deviation=(std::max)((std::max)(cut.distanceTo(at(v.offsets[0].incomingLast)),outStart.distanceTo(at(v.offsets[1].outgoingFirst))),
   (std::max)(h->FirstPoint.distanceTo(at(v.offsets[0].outgoingFirst)),h->LastPoint.distanceTo(at(v.offsets[1].incomingLast))))*f;
  deviation=(std::max)(deviation,std::fabs(v.zPass-h->Elev*f));
  if(!(deviation<=.001)){acutPrintf(L"\nTVS BYPASS DETALJ: rekonstrukcija odstupa od nacrtanih clanova (%.6f mm). Detalj nije umetnut.",deviation);return;}
  acutPrintf(L"\nPostojeci obilazak: D=%.1f, C=%.1f mm, ugao %d, Ri=%.1f mm, %ls. Detalj je staticki snimak, nije vezan za sklop.",D,C,angle,o.ri,o.above?L"iznad":L"ispod");
  in.close();out.close();h.close();elbow.close();
  tvsSideDetail::insert(db,v,o,r.inlet,r.obstacle);
 }catch(...){acutPrintf(L"\nTVS BYPASS DETALJ prekinut. Nepotvrdjena transakcija/grafika je uklonjena.");}
#endif
}
static bool runBypass(const AcDbObjectId& active,bool permanent,TVSBypassOutput* output,const TVSBypassRadius& radius){
 try{
  AcDbDatabase* db=acdbHostApplicationServices()->workingDatabase();
  if(!db||!db->tilemode())return false;
#ifndef TVS_OFFSET_INTEGRATION
  if(permanent){acutPrintf(L"\nTrajni bypass zahtijeva upareni DEV DBX/ARX sa integracijom.");return false;}
#endif
  Snapshot s;AcDbObjectId route=active,obstacle;
  if(active.isNull()){if(!readPipe(L"\nIzaberite pravi horizontalni TVS kanal (pravougaoni ili kruzni): ",s.route,route))return false;}
  else if(!readSegment(active,s.route))return false;
  if(!readPipe(L"\nIzaberite horizontalnu TVS prepreku (pravougaona ili kruzna): ",s.obstacle,obstacle)||route==obstacle)return false;
  bool reverse=false;
  if(active.isNull()){
   acedInitGet(0,L"Prvi Posljednji");ACHAR answer[80]=L"";
   int status=acedGetKword(L"\nSmjer obilaska [Prvi/Posljednji] <Posljednji>: ",answer);
   if(status!=RTNORM&&status!=RTNONE)return false;reverse=_wcsicmp(answer,L"Prvi")==0;
  }
#ifdef TVS_OFFSET_INTEGRATION
  tvsBypassService::Snapshot native;
  if(permanent&&(!tvsBypassService::capture(route,obstacle,reverse,native,radius.typeRoundTap)||!readSegment(route,s.route)||!readSegment(obstacle,s.obstacle)||!tvsBypassService::current(native)))return false;
#endif
  bool known=false;AcDbDictionary* dict=NULL;
  if(db->getNamedObjectsDictionary(dict,AcDb::kForRead)==Acad::eOk){AcDbObjectId id;
   if(dict->getAt(tvsUnits::recordName(),id)==Acad::eOk){AcDbObjectPointer<AcDbXrecord> record(id,AcDb::kForRead);
    if(record.openStatus()==Acad::eOk){resbuf* data=NULL;if(record->rbChain(&data)==Acad::eOk){
     for(resbuf* p=data;p;p=p->rbnext)if(p->restype==40&&tvsUnits::validFactor(p->resval.rreal))known=true;
     if(data)acutRelRb(data);}}}dict->close();}
  tvsBypassUx::RadiusSetting radiusSetting;radiusSetting.mode=radius.mode;radiusSetting.k=radius.k;radiusSetting.constantDrawing=radius.constant;
  if(!s.route.rectangular){
   // Round route: TVS round radius mode. Only the smooth constant / k*D modes have a resolved
   // geometry; the specific mode (gored elbow + 45 mm tangent stubs) is refused, not replaced.
   if(radius.roundMode==RadiusTypeRound_RadiusSpecific){
    acutPrintf(L"\nTVS BYPASS: kruzna koljena u TVS_SETTINGS su u specificnom rezimu (segmentno koljeno sa ravnim nastavcima 45 mm). "
     L"Za kruzni obilazak jos nije podrzan; izaberite konstantni ili k*D radijus. Nema izmjena.");return false;}
   radiusSetting.mode=radius.roundMode==RadiusTypeRound_RadiusConstant?tvsBypassUx::RadiusConstant:radius.roundMode==RadiusTypeRound_RadiusVariable?tvsBypassUx::RadiusVariable:0;}
  // Units always preselected from TVS: the drawing record, or TVS's own default (no record = mm,
  // e.g. TVS_SETTINGS left on mm does not write a record). The user still confirms them.
  Dialog dialog(s,reverse,tvsUnits::factor(db),true,DocVars.docData().bypassMemory,radiusSetting,permanent);
  dialog.unitFromRecord=known;dialog.unitDefault=!known;HWND owner=acedGetAcadFrame()->GetSafeHwnd();
  for(;;){INT_PTR action=dialog.show(owner);
   if(action==701){
    // Accepting flows: [Prihvati/Dijalog/Odustani]; TVS_BYPASS_PREVIEW: [Dijalog/Odustani].
    const bool canAccept=permanent&&dialog.canAccept;tvsBypassUx::PreviewChoice choice=tvsBypassUx::Cancel;
    {Transient preview;if(!preview.show(dialog.view,dialog.allEdges,dialog.showAxes))return false;
     acutPrintf(L"\nPrivremena osnova BEZ tacne vidljivosti/zaklanjanja. Crtice su simbolika, ne dokaz skrivenih ivica. Original ostaje vidljiv.");
     acedInitGet(0,canAccept?L"Prihvati Dijalog Odustani":L"Dijalog Odustani");ACHAR answer[64]=L"";
     const int status=acedGetKword(canAccept?L"\nPregled [Prihvati/Dijalog/Odustani] <Dijalog>: ":L"\nPregled [Dijalog/Odustani] <Dijalog>: ",answer);
     preview.clear(); // no transient survives Enter, a keyword or Esc
     choice=tvsBypassUx::previewChoice(status==RTNORM,status==RTNONE,answer,canAccept);}
    if(choice==tvsBypassUx::Cancel)return false;
    if(choice==tvsBypassUx::BackToDialog)continue; // same inputs and result
    action=704; // same checked candidate -> the one writer below, with its snapshot checks; no new search
   }
   if(action==703){if(dialog.view.ready&&dialog.engine.ready())tvsSideDetail::insert(db,dialog.view,dialog.options,route,obstacle);
    // Accepting flows (TVS_BYPASS, Obilazak) return to the dialog with the same checked
    // candidate; the static detail stays unlinked. Prihvati re-validates the snapshot.
    if(permanent)continue;
    return false;}
#ifdef TVS_OFFSET_INTEGRATION
   if(action==704&&permanent&&dialog.view.ready&&dialog.engine.ready()){
    tvsBypassService::Commit result;
    if(!tvsBypassService::write(native,dialog.view,dialog.options,result)){
     acutPrintf(L"\nBYPASS nije upisan (faza i razlog su navedeni iznad). Nema djelimicnog upisa.");return false;}
    if(output){output->id=result.output;output->pipe=result.resident;output->elevation=result.elevation;output->angle=result.angle;}
    acutPrintf(L"\nBYPASS upisan: cetiri koljena, dva kosa i H; dvije V1 trojke, jedan roditelj. Pocetna/izlazna kota ista.");
    return true;
   }
#endif
   return false;
  }
 }catch(...){acutPrintf(L"\nBYPASS prekinut. Nepotvrdjena transakcija/grafika je uklonjena.");return false;}
}
// Plan 14, phase 3: the obilazak of `member` for the new size its inlet / outlet ducts already
// have. The original straight route (fixed end .. far end, as before the cut) and the obstacle
// at its current place go into the TVS_BYPASS dialog, prefilled with the obilazak's own angle,
// side, clearance, insulation and reserve. Prihvati: the old members are erased, inlet and
// outlet joined back into the straight duct and the new obilazak written exactly as TVS_BYPASS
// writes it. `outlet` = the new outlet duct. false = nothing changed (or the reason printed).
bool tvsBypassResize(const AcDbObjectId& member,const TVSBypassRadius& radius,AcDbObjectId& outlet){
#ifndef TVS_OFFSET_INTEGRATION
 (void)member;(void)radius;(void)outlet;return false;
#else
 try{
  AcDbDatabase* db=acdbHostApplicationServices()->workingDatabase();if(!db||!db->tilemode())return false;
  tvsBypassData::Record r;
  {AcDbObjectPointer<AcDbObject> m(member,AcDb::kForRead);if(m.openStatus()!=Acad::eOk)return false;
   const tvsOffsetData::Status st=tvsBypassData::assembly(m.object(),r,false);
   if(st!=tvsOffsetData::Valid){acutPrintf(L"\nObilazak: podaci sklopa nisu ispravni (%ls).",tvsOffsetData::statusText(st));return false;}}
  const double f=tvsUnits::factor(db);
  Snapshot s;tvsBypassUx::Memory memory;
  {AcDbObjectPointer<TVS_Pipe> in(r.inlet,AcDb::kForRead),out(r.outlet,AcDb::kForRead),h(r.members[3],AcDb::kForRead);
   AcDbObjectPointer<TVS_TAP> elbow(r.members[0],AcDb::kForRead);
   if(in.openStatus()!=Acad::eOk||out.openStatus()!=Acad::eOk||h.openStatus()!=Acad::eOk||elbow.openStatus()!=Acad::eOk){acutPrintf(L"\nObilazak: ulaz, izlaz ili član sklopa nije dostupan.");return false;}
   const AcGePoint3d first=r.reverse?out->FirstPoint:in->FirstPoint,last=r.reverse?in->LastPoint:out->LastPoint;
   s.route.first=Point(first.x,first.y,first.z);s.route.last=Point(last.x,last.y,last.z);
   s.route.a=in->SizeA;s.route.b=in->SizeB;s.route.elevation=in->get_Elevation();s.route.rigid=s.route.ordinary=true;s.route.rectangular=!in->ThisRound;
   AcDbObjectPointer<TVS_Pipe> obstacle(r.obstacle,AcDb::kForRead);
   if(obstacle.openStatus()!=Acad::eOk){acutPrintf(L"\nObilazak: prepreka nije dostupna; obilazak nije preračunat.");return false;}
   s.obstacle.first=Point(obstacle->FirstPoint.x,obstacle->FirstPoint.y,obstacle->FirstPoint.z);s.obstacle.last=Point(obstacle->LastPoint.x,obstacle->LastPoint.y,obstacle->FirstPoint.z);
   s.obstacle.elevation=obstacle->Elev;s.obstacle.a=obstacle->SizeA;s.obstacle.b=obstacle->SizeB;s.obstacle.rigid=s.obstacle.ordinary=true;s.obstacle.rectangular=!obstacle->ThisRound;
   // the dialog starts from this obilazak's own design settings
   Options defaults;for(int j=0;j<FieldCount;++j)memory.values[j]=number(defaults.*fields[j]);
   memory.values[3]=number(r.policy[0]);memory.values[1]=number(r.policy[1]);memory.values[2]=number(r.policy[2]);memory.values[4]=number(r.policy[3]);
   const double degrees=elbow->Swectangle*180/tvsOffset::pi();memory.angle=std::fabs(degrees-30)<1e-6?0:std::fabs(degrees-60)<1e-6?2:1;
   memory.side=h->Elev>in->Elev?1:0;memory.valid=true;}
  tvsBypassUx::RadiusSetting radiusSetting;radiusSetting.mode=radius.mode;radiusSetting.k=radius.k;radiusSetting.constantDrawing=radius.constant;
  if(!s.route.rectangular){
   if(radius.roundMode==RadiusTypeRound_RadiusSpecific){acutPrintf(L"\nObilazak: kružna koljena u TVS_SETTINGS su u specifičnom režimu; obilazak nije preračunat.");return false;}
   radiusSetting.mode=radius.roundMode==RadiusTypeRound_RadiusConstant?tvsBypassUx::RadiusConstant:radius.roundMode==RadiusTypeRound_RadiusVariable?tvsBypassUx::RadiusVariable:0;}
  acutPrintf(L"\nObilazak za novu dimenziju: provjerite prolaz u dijalogu i prihvatite (Odustani: obilazak ostaje star).");
  Dialog dialog(s,r.reverse,f,true,memory,radiusSetting,true);dialog.unitFromRecord=true;HWND owner=acedGetAcadFrame()->GetSafeHwnd();
  for(;;){INT_PTR action=dialog.show(owner);
   if(action==701){
    const bool canAccept=dialog.canAccept;tvsBypassUx::PreviewChoice choice=tvsBypassUx::Cancel;
    {Transient preview;if(!preview.show(dialog.view,dialog.allEdges,dialog.showAxes))return false;
     acedInitGet(0,canAccept?L"Prihvati Dijalog Odustani":L"Dijalog Odustani");ACHAR answer[64]=L"";
     const int status=acedGetKword(canAccept?L"\nPregled [Prihvati/Dijalog/Odustani] <Dijalog>: ":L"\nPregled [Dijalog/Odustani] <Dijalog>: ",answer);
     preview.clear();choice=tvsBypassUx::previewChoice(status==RTNORM,status==RTNONE,answer,canAccept);}
    if(choice==tvsBypassUx::Cancel)return false;
    if(choice==tvsBypassUx::BackToDialog)continue;
    action=704;
   }
   if(action==703){if(dialog.view.ready&&dialog.engine.ready())tvsSideDetail::insert(db,dialog.view,dialog.options,r.inlet,r.obstacle);continue;}
   if(action!=704||!dialog.view.ready||!dialog.engine.ready())return false;
   // Prihvati: old members out, inlet + outlet back into the straight route duct.
   {tvsOffsetData::WriteScope scope;
    // N5: every member, inlet and outlet must be writable before the first one is erased
    // (locked layer, open elsewhere): otherwise a half removed obilazak would stay.
    {std::vector<AcDbObjectId> all(r.members,r.members+7);all.push_back(r.inlet);all.push_back(r.outlet);
     for(size_t j=0;j<all.size();++j){AcDbObjectPointer<AcDbEntity> e(all[j],AcDb::kForWrite);
      if(e.openStatus()!=Acad::eOk){acutPrintf(L"\nObilazak: element sklopa se ne može mijenjati (%ls). Ništa nije promijenjeno.",acadErrorStatusText(e.openStatus()));return false;}}}
    for(int j=0;j<7;++j){AcDbObjectPointer<AcDbEntity> e(r.members[j],AcDb::kForWrite);
     if(e.openStatus()!=Acad::eOk||e->erase()!=Acad::eOk){acutPrintf(L"\nObilazak: član sklopa nije obrisan; ništa nije promijenjeno do ovog koraka.");return false;}}
    // the parent record (NOD TVS_BYPASS_<guid>) goes too: it still names the inlet, so TVS_BYPASS
    // would refuse the joined duct as the boundary of an existing obilazak
    {AcDbDictionary* nod=NULL;
     if(db->getNamedObjectsDictionary(nod,AcDb::kForWrite)==Acad::eOk){
      const CString key=L"TVS_BYPASS_"+r.guid;AcDbObjectId parent;
      if(nod->remove(key.GetString(),parent)==Acad::eOk){AcDbObjectPointer<AcDbObject> x(parent,AcDb::kForWrite);if(x.openStatus()==Acad::eOk)x->erase();}
      nod->close();}}
    AcDbObjectPointer<TVS_Pipe> in(r.inlet,AcDb::kForWrite),out(r.outlet,AcDb::kForWrite);if(in.openStatus()!=Acad::eOk||out.openStatus()!=Acad::eOk)return false;
    if(r.reverse)in->put_FirstPoint(out->FirstPoint);else in->put_Lastpoint(out->LastPoint);
    in->recordGraphicsModified();out->erase();}
   tvsBypassService::Snapshot native;tvsBypassService::Commit result;
   if(!tvsBypassService::capture(r.inlet,r.obstacle,r.reverse,native,radius.typeRoundTap)||!tvsBypassService::current(native)
      ||!tvsBypassService::write(native,dialog.view,dialog.options,result)){
    acutPrintf(L"\nObilazak: stari je uklonjen i trasa je ponovo prava, ali novi nije upisan (razlog iznad). UNDO vraća stari obilazak; ili pokrenite TVS_BYPASS na tom kanalu.");return false;}
   outlet=result.output;
   acutPrintf(L"\nObilazak preračunat za novu dimenziju.");
   return true;
  }
 }catch(...){acutPrintf(L"\nObilazak: prekinuto. Nepotvrđena transakcija/grafika je uklonjena.");return false;}
#endif
}
void tvsBypassPreviewCommand(const TVSBypassRadius& radius){runBypass(AcDbObjectId::kNull,false,NULL,radius);}
void tvsBypassCommand(const TVSBypassRadius& radius){runBypass(AcDbObjectId::kNull,true,NULL,radius);}
bool tvsBypassDuringDrawing(const AcDbObjectId& route,TVSBypassOutput& result,const TVSBypassRadius& radius){return runBypass(route,true,&result,radius);}
#endif

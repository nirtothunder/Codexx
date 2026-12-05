#include "MainWindow.h"
#include "StyleSelector.h"
#include <windowsx.h>
#include <shlobj.h>
#include <commdlg.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cwctype>
#include <cwchar>
#include <vector>
#include <cmath>
#include <map>
#include <set>
#include <functional>
#include "../Core/FileSystem.h"
#include "../Formats/Yaml.h"
#include "../Formats/Atlas.h"
#include "../Formats/Dvpl.h"
#include "../Formats/UIYaml.h"
#include "../Formats/WebPMetadata.h"
#include "../Core/ResourceResolver.h"
#pragma comment(lib,"comctl32.lib")
static constexpr int ID_TREE=1001,ID_TEXT=1002,ID_PREVIEW=1003,ID_STATUS=1004,ID_OPEN=2001,ID_ROOT=2002,ID_REFRESH=2003,ID_FIT=2004,ID_SPRITES=1005,ID_SETTINGS=2005;
static constexpr int ID_OPT_ANCHORS=11,ID_OPT_POLICIES=12,ID_OPT_LINEAR=13,ID_OPT_FLOW=14,ID_OPT_STYLES=15,ID_OPT_BOUNDS=16,ID_OPT_GUIDES=17;
enum : int { ID_SETTINGS_THEME=5001,ID_SETTINGS_ANCHORS,ID_SETTINGS_POLICIES,ID_SETTINGS_LINEAR,ID_SETTINGS_FLOW,ID_SETTINGS_STYLES,ID_SETTINGS_BOUNDS,ID_SETTINGS_GUIDES,ID_SETTINGS_MISSING,ID_SETTINGS_LAYOUT_MODE,ID_SETTINGS_SIZE_MODE,ID_SETTINGS_POS_X,ID_SETTINGS_POS_Y,ID_SETTINGS_DRAW_MODE,ID_SETTINGS_DEFAULT_W,ID_SETTINGS_DEFAULT_H,ID_SETTINGS_DPI,ID_SETTINGS_CAP_X,ID_SETTINGS_CAP_Y,ID_SETTINGS_SCALE_MODE,ID_SETTINGS_CUSTOM_ZOOM,ID_SETTINGS_PIVOT,ID_SETTINGS_OK=5090,ID_SETTINGS_CANCEL=5091 };
static float ReadIniFloat(const std::filesystem::path& cfg,const wchar_t* section,const wchar_t* key,float fallback){wchar_t value[64]{};GetPrivateProfileStringW(section,key,L"",value,64,cfg.c_str());if(!value[0])return fallback;wchar_t*end=nullptr;float v=wcstof(value,&end);return end&&end!=value&&std::isfinite(v)?v:fallback;}
static void AddSettingControl(HWND parent,const wchar_t* cls,const wchar_t* caption,DWORD style,int x,int y,int w,int h,int id){HWND c=CreateWindowExW(0,cls,caption,WS_CHILD|WS_VISIBLE|style,x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,(WPARAM)GetStockObject(DEFAULT_GUI_FONT),TRUE);}
static void AddSettingCombo(HWND parent,int id,int x,int y,int w,const std::vector<const wchar_t*>&items,int selected){AddSettingControl(parent,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP,x,y,w,220,id);HWND c=GetDlgItem(parent,id);for(auto item:items)SendMessageW(c,CB_ADDSTRING,0,(LPARAM)item);SendMessageW(c,CB_SETCURSEL,std::clamp(selected,0,(int)items.size()-1),0);}
static void AddSettingCheck(HWND parent,int id,const wchar_t*label,int x,int y,bool checked){AddSettingControl(parent,L"BUTTON",label,BS_AUTOCHECKBOX|WS_TABSTOP,x,y,390,24,id);SendMessageW(GetDlgItem(parent,id),BM_SETCHECK,checked?BST_CHECKED:BST_UNCHECKED,0);}
static void AddSettingLabel(HWND parent,const wchar_t*label,int x,int y,int w=170){AddSettingControl(parent,L"STATIC",label,0,x,y,w,22,0);}
static void AddSettingEdit(HWND parent,int id,const wchar_t*value,int x,int y,int w=100){AddSettingControl(parent,L"EDIT",value,WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,x,y,w,24,id);}
static std::wstring Lower(std::wstring s){std::transform(s.begin(),s.end(),s.begin(),[](wchar_t c){return (wchar_t)towlower(c);});return s;}
static std::wstring NormalizeAtlasTextureName(std::wstring name){
 name=Lower(std::filesystem::path(name).filename().wstring());
 if(name.size()>5&&name.substr(name.size()-5)==L".dvpl")name.resize(name.size()-5);
 if(name.size()>5&&name.substr(name.size()-5)==L".webp")name.resize(name.size()-5);
 if(name.size()>7&&name.substr(name.size()-7)==L".packed")name.resize(name.size()-7);
 if(name.size()>3&&name.substr(name.size()-3)==L"@2x")name.resize(name.size()-3);
 return name;
}
static std::filesystem::path DecodeIfNeeded(const std::filesystem::path& p){
 if(p.empty())return {}; if(Lower(p.extension().wstring())!=L".dvpl")return p;
 auto decodedName=p.filename(); decodedName.replace_extension();
 auto cacheName=std::to_wstring(std::hash<std::wstring>{}(p.wstring()))+L"_"+decodedName.wstring();
 auto out=std::filesystem::temp_directory_path()/L"DAVA_UI_Viewer"/L"DvplCache"/cacheName;
 std::error_code ec; std::filesystem::create_directories(out.parent_path(),ec);
 if(std::filesystem::exists(out,ec)){auto a=std::filesystem::last_write_time(p,ec);auto b=std::filesystem::last_write_time(out,ec);if(!ec&&b>=a)return out;}
 std::wstring err; if(!Formats::Dvpl::DecodeFile(p,out,nullptr,&err))return {}; return out;
}
static void Checker(HDC dc,const RECT&r,int cell=12){HBRUSH a=CreateSolidBrush(RGB(47,50,56)),b=CreateSolidBrush(RGB(62,65,71));for(int y=r.top;y<r.bottom;y+=cell)for(int x=r.left;x<r.right;x+=cell){RECT q{(LONG)x,(LONG)y,std::min<LONG>((LONG)(x+cell),r.right),std::min<LONG>((LONG)(y+cell),r.bottom)};FillRect(dc,&q,(((x-r.left)/cell+(y-r.top)/cell)&1)?a:b);}DeleteObject(a);DeleteObject(b);}
static void DrawSpriteMode(HDC dc,const Image& image,const RECT& dst,int sx,int sy,int sw,int sh,const std::wstring& mode,float capX,float capY){
 if(sw<=0||sh<=0||dst.right<=dst.left||dst.bottom<=dst.top)return;
 const int dw=dst.right-dst.left,dh=dst.bottom-dst.top;
 auto draw=[&](int dx,int dy,int dW,int dH,int srcX,int srcY,int srcW,int srcH){if(dW>0&&dH>0&&srcW>0&&srcH>0){RECT q{dst.left+dx,dst.top+dy,dst.left+dx+dW,dst.top+dy+dH};image.DrawRegion(dc,q,sx+srcX,sy+srcY,srcW,srcH);}};
 if(mode==L"DRAW_FILL")return;
 if(mode==L"DRAW_ALIGNED") { int x=(dw-sw)/2,y=(dh-sh)/2; draw(x,y,sw,sh,0,0,sw,sh); return; }
 if(mode==L"DRAW_SCALE_PROPORTIONAL"||mode==L"DRAW_SCALE_PROPORTIONAL_ONE") { double scale=mode==L"DRAW_SCALE_PROPORTIONAL"?std::min((double)dw/sw,(double)dh/sh):std::max((double)dw/sw,(double)dh/sh);int w=(int)(sw*scale),h=(int)(sh*scale);draw((dw-w)/2,(dh-h)/2,w,h,0,0,sw,sh);return; }
 if(mode==L"DRAW_TILED"||mode==L"DRAW_TILED_MULTILAYER") { int tileW=std::max(1,sw),tileH=std::max(1,sh);int saved=SaveDC(dc);IntersectClipRect(dc,dst.left,dst.top,dst.right,dst.bottom);for(int y=0;y<dh;y+=tileH)for(int x=0;x<dw;x+=tileW)draw(x,y,std::min(tileW,dw-x),std::min(tileH,dh-y),0,0,std::min(tileW,dw-x),std::min(tileH,dh-y));RestoreDC(dc,saved);return; }
 if(mode==L"DRAW_STRETCH_HORIZONTAL"||mode==L"DRAW_STRETCH_VERTICAL"||mode==L"DRAW_STRETCH_BOTH") {
   int scx=std::clamp((int)std::round(capX),0,sw/2),scy=std::clamp((int)std::round(capY),0,sh/2);
   int dcx=std::min(scx,dw/2),dcy=std::min(scy,dh/2);
   if(mode==L"DRAW_STRETCH_HORIZONTAL"){draw(0,0,dcx,dh,0,0,scx,sh);draw(dcx,0,std::max(0,dw-2*dcx),dh,scx,0,sw-2*scx,sh);draw(dw-dcx,0,dcx,dh,sw-scx,0,scx,sh);return;}
   if(mode==L"DRAW_STRETCH_VERTICAL"){draw(0,0,dw,dcy,0,0,sw,scy);draw(0,dcy,dw,std::max(0,dh-2*dcy),0,scy,sw,sh-2*scy);draw(0,dh-dcy,dw,dcy,0,sh-scy,sw,scy);return;}
   // DAVA stretch-both uses a nine-slice grid. Preserve cap regions and stretch the center.
   int dx[4]={0,dcx,dw-dcx,dw},dy[4]={0,dcy,dh-dcy,dh};int tx[4]={0,scx,sw-scx,sw},ty[4]={0,scy,sh-scy,sh};
   for(int row=0;row<3;++row)for(int col=0;col<3;++col)draw(dx[col],dy[row],dx[col+1]-dx[col],dy[row+1]-dy[row],tx[col],ty[row],tx[col+1]-tx[col],ty[row+1]-ty[row]);return;
 }
 // DRAW_SCALE_TO_RECT and unsupported multilayer fallback.
 draw(0,0,dw,dh,0,0,sw,sh);
}
static void FillAlpha(HDC dc,const RECT& r,const float rgba[4]){if(r.right<=r.left||r.bottom<=r.top)return;BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=1;bi.bmiHeader.biHeight=-1;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;void*bits=nullptr;HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);if(!bmp||!bits){if(bmp)DeleteObject(bmp);return;}BYTE a=(BYTE)(std::clamp(rgba[3],0.0f,1.0f)*255.0f);BYTE rr=(BYTE)(std::clamp(rgba[0],0.0f,1.0f)*a),gg=(BYTE)(std::clamp(rgba[1],0.0f,1.0f)*a),bb=(BYTE)(std::clamp(rgba[2],0.0f,1.0f)*a);((DWORD*)bits)[0]=(DWORD)a<<24|(DWORD)rr<<16|(DWORD)gg<<8|bb;HDC mem=CreateCompatibleDC(dc);auto old=SelectObject(mem,bmp);BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};AlphaBlend(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,mem,0,0,1,1,blend);SelectObject(mem,old);DeleteDC(mem);DeleteObject(bmp);}
bool MainWindow::Create(HINSTANCE h){WNDCLASSW wc{};wc.lpfnWndProc=WndProc;wc.hInstance=h;wc.lpszClassName=L"DAVAViewerMain";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&wc);WNDCLASSW pc{};pc.lpfnWndProc=PreviewProc;pc.hInstance=h;pc.lpszClassName=L"DAVAViewerPreview";pc.hCursor=LoadCursor(nullptr,IDC_SIZEALL);pc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);RegisterClassW(&pc);hwnd=CreateWindowExW(0,wc.lpszClassName,L"DAVA UI Viewer — Native C++",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1500,940,nullptr,nullptr,h,this); if(hwnd){darkBrush=CreateSolidBrush(RGB(32,34,38)); wchar_t ini[MAX_PATH]{}; GetModuleFileNameW(nullptr,ini,MAX_PATH); std::filesystem::path cfg=ini; cfg=cfg.parent_path()/L"DAVA_UI_Viewer.ini"; darkTheme=GetPrivateProfileIntW(L"Appearance",L"DarkTheme",1,cfg.c_str())!=0; layoutOptions.anchors=GetPrivateProfileIntW(L"Layout",L"Anchors",1,cfg.c_str())!=0; layoutOptions.sizePolicies=GetPrivateProfileIntW(L"Layout",L"SizePolicies",1,cfg.c_str())!=0; layoutOptions.linearLayout=GetPrivateProfileIntW(L"Layout",L"LinearLayout",1,cfg.c_str())!=0; layoutOptions.flowLayout=GetPrivateProfileIntW(L"Layout",L"FlowLayout",1,cfg.c_str())!=0; stylesEnabled=GetPrivateProfileIntW(L"Styles",L"Enabled",1,cfg.c_str())!=0; showLayoutBounds=GetPrivateProfileIntW(L"Debug",L"LayoutBounds",0,cfg.c_str())!=0; showAnchorGuides=GetPrivateProfileIntW(L"Debug",L"AnchorGuides",0,cfg.c_str())!=0;showMissingBounds=GetPrivateProfileIntW(L"Debug",L"MissingPlaceholders",1,cfg.c_str())!=0;
 layoutOptions.layoutMode=(UI::LayoutMode)std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Layout",L"Mode",0,cfg.c_str())), 0, 4);layoutOptions.sizePolicyMode=(UI::SizePolicyMode)std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Layout",L"SizePolicyMode",0,cfg.c_str())), 0, 3);
 layoutOptions.positionXMode=(UI::PositionMode)std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Layout",L"PositionXMode",0,cfg.c_str())), 0, 2);layoutOptions.positionYMode=(UI::PositionMode)std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Layout",L"PositionYMode",0,cfg.c_str())), 0, 2);
 layoutOptions.defaultWidth=ReadIniFloat(cfg,L"Layout",L"DefaultWidth",100);layoutOptions.defaultHeight=ReadIniFloat(cfg,L"Layout",L"DefaultHeight",40);layoutOptions.dpiScale=std::clamp(ReadIniFloat(cfg,L"Preview",L"DpiScale",1),0.25f,4.0f);
 drawTypeOverride=std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Rendering",L"DrawModeOverride",0,cfg.c_str())), 0, 7);previewScaleMode=std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Preview",L"ScaleMode",0,cfg.c_str())), 0, 2);customZoomPercent=std::clamp(ReadIniFloat(cfg,L"Preview",L"CustomZoomPercent",100),10.0f,800.0f);showPivotMarkers=GetPrivateProfileIntW(L"Debug",L"PivotMarkers",0,cfg.c_str())!=0;renderCapX=std::max(0.0f,ReadIniFloat(cfg,L"Rendering",L"StretchCapX",0));renderCapY=std::max(0.0f,ReadIniFloat(cfg,L"Rendering",L"StretchCapY",0));ApplyTheme();} return hwnd!=nullptr;}
void MainWindow::Show(int n){ShowWindow(hwnd,n);UpdateWindow(hwnd);}
LRESULT CALLBACK MainWindow::WndProc(HWND w,UINT m,WPARAM a,LPARAM b){MainWindow*self=(MainWindow*)GetWindowLongPtrW(w,GWLP_USERDATA);if(m==WM_NCCREATE){self=(MainWindow*)((CREATESTRUCTW*)b)->lpCreateParams;SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)self);self->hwnd=w;}return self?self->Handle(m,a,b):DefWindowProcW(w,m,a,b);}
LRESULT CALLBACK MainWindow::PreviewProc(HWND w,UINT m,WPARAM a,LPARAM b){auto self=(MainWindow*)GetWindowLongPtrW(w,GWLP_USERDATA);if(m==WM_NCCREATE){self=(MainWindow*)GetWindowLongPtrW(GetParent(w),GWLP_USERDATA);SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)self);}if(!self)return DefWindowProcW(w,m,a,b);
 if(m==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);Checker(dc,r);if(self->uiMode)self->DrawUI(dc,r);else if(self->imageMode&&self->image){if(self->spriteMode&&self->selectedSprite>=0&&self->selectedSprite<(int)self->spriteEntries.size()){auto&s=self->spriteEntries[self->selectedSprite];RECT dst{r.left+(r.right-r.left-(int)(s.w*self->zoom))/2,r.top+(r.bottom-r.top-(int)(s.h*self->zoom))/2,r.left+(r.right-r.left+(int)(s.w*self->zoom))/2,r.top+(r.bottom-r.top+(int)(s.h*self->zoom))/2};dst.left+=self->panX;dst.right+=self->panX;dst.top+=self->panY;dst.bottom+=self->panY;self->image->DrawRegion(dc,dst,s.x,s.y,s.w,s.h);}else self->image->Draw(dc,r,self->zoom,self->panX,self->panY);}else{SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(210,215,225));DrawTextW(dc,L"Select a texture, atlas descriptor or UI document",-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);}EndPaint(w,&ps);return 0;}
 if(m==WM_MOUSEWHEEL&&(self->imageMode||self->uiMode)){POINT pt{GET_X_LPARAM(b),GET_Y_LPARAM(b)};ScreenToClient(w,&pt);float old=self->zoom;float factor=GET_WHEEL_DELTA_WPARAM(a)>0?1.15f:1.0f/1.15f;self->zoom=std::clamp(self->zoom*factor,0.08f,12.0f);RECT r;GetClientRect(w,&r);float cx=(float)(pt.x-(r.right-r.left)/2-self->panX);float cy=pt.y-(r.bottom-r.top)/2-self->panY;self->panX=(int)(self->panX-cx*(self->zoom/old-1));self->panY=(int)(self->panY-cy*(self->zoom/old-1));InvalidateRect(w,nullptr,FALSE);return 0;}
 if(m==WM_LBUTTONDOWN||m==WM_MBUTTONDOWN){self->dragging=true;self->dragX=GET_X_LPARAM(b);self->dragY=GET_Y_LPARAM(b);SetCapture(w);return 0;}
 if(m==WM_MOUSEMOVE&&self->dragging){int x=GET_X_LPARAM(b),y=GET_Y_LPARAM(b);self->panX+=x-self->dragX;self->panY+=y-self->dragY;self->dragX=x;self->dragY=y;InvalidateRect(w,nullptr,FALSE);return 0;}
 if(m==WM_LBUTTONUP||m==WM_MBUTTONUP){if(self->dragging){self->dragging=false;ReleaseCapture();}return 0;}
 return DefWindowProcW(w,m,a,b);}
LRESULT MainWindow::Handle(UINT m,WPARAM a,LPARAM b){switch(m){case WM_CREATE:{INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_TREEVIEW_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&ic);toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,100,38,hwnd,nullptr,nullptr,nullptr);CreateWindowW(L"BUTTON",L"Open folder",WS_CHILD|WS_VISIBLE|BS_FLAT,10,7,105,26,hwnd,(HMENU)ID_ROOT,nullptr,nullptr);CreateWindowW(L"BUTTON",L"Open file",WS_CHILD|WS_VISIBLE|BS_FLAT,122,7,90,26,hwnd,(HMENU)ID_OPEN,nullptr,nullptr);CreateWindowW(L"BUTTON",L"Refresh",WS_CHILD|WS_VISIBLE|BS_FLAT,219,7,78,26,hwnd,(HMENU)ID_REFRESH,nullptr,nullptr);CreateWindowW(L"BUTTON",L"Fit view",WS_CHILD|WS_VISIBLE|BS_FLAT,304,7,78,26,hwnd,(HMENU)ID_FIT,nullptr,nullptr);settingsButton=CreateWindowW(L"BUTTON",L"Settings",WS_CHILD|WS_VISIBLE|BS_FLAT,390,7,86,26,hwnd,(HMENU)ID_SETTINGS,nullptr,nullptr);tree=CreateWindowExW(WS_EX_CLIENTEDGE,WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE|TVS_HASBUTTONS|TVS_HASLINES|TVS_LINESATROOT|TVS_SHOWSELALWAYS,0,0,300,600,hwnd,(HMENU)ID_TREE,nullptr,nullptr);text=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|ES_NOHIDESEL|ES_WANTRETURN,0,0,500,600,hwnd,(HMENU)ID_TEXT,nullptr,nullptr);preview=CreateWindowExW(WS_EX_CLIENTEDGE,L"DAVAViewerPreview",L"",WS_CHILD|WS_VISIBLE,0,0,500,600,hwnd,(HMENU)ID_PREVIEW,nullptr,nullptr);spriteList=CreateWindowExW(WS_EX_CLIENTEDGE,L"LISTBOX",L"",WS_CHILD|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,0,0,180,600,hwnd,(HMENU)ID_SPRITES,nullptr,nullptr);status=CreateWindowExW(0,STATUSCLASSNAMEW,L"Ready — drag with left or middle mouse button to pan; wheel zooms around cursor",WS_CHILD|WS_VISIBLE,0,0,0,0,hwnd,(HMENU)ID_STATUS,nullptr,nullptr);Layout();ApplyTheme();return 0;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:case WM_CTLCOLORBTN:{if(darkTheme){HDC dc=(HDC)a;SetTextColor(dc,RGB(225,228,233));SetBkColor(dc,RGB(38,40,45));return (LRESULT)darkBrush;}break;}
 case WM_SIZE:Layout();return 0;
 case WM_COMMAND:if(LOWORD(a)==ID_ROOT)ChooseRoot();else if(LOWORD(a)==ID_OPEN){OPENFILENAMEW of{};wchar_t file[MAX_PATH]{};of.lStructSize=sizeof(of);of.hwndOwner=hwnd;of.lpstrFile=file;of.nMaxFile=MAX_PATH;of.lpstrFilter=L"UI resources\0*.yaml;*.yml;*.style.yaml;*.webp;*.webp.dvpl;*.png;*.jpg;*.dvpl\0All files\0*.*\0";of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;if(GetOpenFileNameW(&of))OpenPath(file);}else if(LOWORD(a)==ID_REFRESH)PopulateRoot();else if(LOWORD(a)==ID_FIT)FitPreview();else if(LOWORD(a)==ID_SETTINGS)OpenSettings();else if(LOWORD(a)==ID_SPRITES&&HIWORD(a)==LBN_SELCHANGE){int n=(int)SendMessageW(spriteList,LB_GETCURSEL,0,0);if(n!=LB_ERR){selectedSprite=n-1;zoom=1.0f;panX=panY=0;InvalidateRect(preview,nullptr,FALSE);if(selectedSprite>=0&&selectedSprite<(int)spriteEntries.size()){auto&s=spriteEntries[selectedSprite];SetStatus(L"Sprite: "+s.name+L"  ["+std::to_wstring(s.x)+L", "+std::to_wstring(s.y)+L"  "+std::to_wstring(s.w)+L"x"+std::to_wstring(s.h)+L"]");}else SetStatus(L"Full atlas texture");}}return 0;
 case WM_NOTIFY:if(((NMHDR*)b)->idFrom==ID_TREE&&((NMHDR*)b)->code==NM_CUSTOMDRAW&&darkTheme){auto cd=(NMTVCUSTOMDRAW*)b;if(cd->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;if(cd->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){cd->clrText=RGB(225,228,233);cd->clrTextBk=RGB(38,40,45);return CDRF_DODEFAULT;}}if(((NMHDR*)b)->idFrom==ID_TREE){auto n=(NMTREEVIEWW*)b;if(n->hdr.code==TVN_ITEMEXPANDINGW&&n->action==TVE_EXPAND)Expand(n->itemNew.hItem);if(n->hdr.code==TVN_SELCHANGEDW)OpenSelected();if(n->hdr.code==TVN_DELETEITEMW){auto d=(NMTREEVIEWW*)b;delete (std::filesystem::path*)d->itemOld.lParam;}}return 0;
 case WM_DESTROY:if(darkBrush)DeleteObject(darkBrush);PostQuitMessage(0);return 0;}return DefWindowProcW(hwnd,m,a,b);}
void MainWindow::Layout(){if(!hwnd)return;RECT r;GetClientRect(hwnd,&r);int w=r.right,h=r.bottom;MoveWindow(toolbar,0,0,w,40,TRUE);MoveWindow(tree,8,48,300,h-82,TRUE);MoveWindow(text,316,48,(w-510)/2,h-82,TRUE);int px=324+(w-510)/2;int pw=w-px-8;MoveWindow(spriteList,px,48,190,h-82,TRUE);MoveWindow(preview,px+196,48,pw-196,h-82,TRUE);SendMessageW(status,WM_SIZE,0,0);}
void MainWindow::ApplyTheme(){
 if(!hwnd)return;
 const COLORREF bg=darkTheme?RGB(38,40,45):GetSysColor(COLOR_WINDOW);
 const COLORREF fg=darkTheme?RGB(225,228,233):GetSysColor(COLOR_WINDOWTEXT);
 if(darkBrush)DeleteObject(darkBrush);darkBrush=CreateSolidBrush(darkTheme?RGB(38,40,45):GetSysColor(COLOR_WINDOW));
 for(HWND c:{tree,text,preview,spriteList,status,toolbar,settingsButton})if(c)InvalidateRect(c,nullptr,TRUE);
 SetClassLongPtrW(hwnd,GCLP_HBRBACKGROUND,(LONG_PTR)(darkTheme?darkBrush:GetSysColorBrush(COLOR_WINDOW)));
 (void)bg;(void)fg;InvalidateRect(hwnd,nullptr,TRUE);
}
LRESULT CALLBACK MainWindow::SettingsProc(HWND w,UINT m,WPARAM a,LPARAM b){
 MainWindow*self=(MainWindow*)GetWindowLongPtrW(w,GWLP_USERDATA);
 if(m==WM_NCCREATE){auto cs=(CREATESTRUCTW*)b;self=(MainWindow*)cs->lpCreateParams;SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)self);}
 if(!self)return DefWindowProcW(w,m,a,b);
 switch(m){
 case WM_CREATE:{
  AddSettingLabel(w,L"Appearance",20,12,300);
  AddSettingLabel(w,L"Theme",24,42,120);AddSettingCombo(w,ID_SETTINGS_THEME,170,38,220,{L"Dark",L"Light"},self->darkTheme?0:1);
  AddSettingLabel(w,L"Layout calculation",20,82,300);
  AddSettingLabel(w,L"Layout mode",24,112);AddSettingCombo(w,ID_SETTINGS_LAYOUT_MODE,170,108,300,{L"From YAML components",L"Anchors only",L"Force Linear Layout",L"Force Flow Layout",L"Absolute (no anchors/layout)"},(int)self->layoutOptions.layoutMode);
  AddSettingLabel(w,L"Size policy",24,145);AddSettingCombo(w,ID_SETTINGS_SIZE_MODE,170,141,300,{L"From YAML",L"Fixed size",L"Percent of parent",L"Match parent"},(int)self->layoutOptions.sizePolicyMode);
  AddSettingLabel(w,L"X position",24,178);AddSettingCombo(w,ID_SETTINGS_POS_X,170,174,300,{L"Pixels",L"Percent of parent",L"Centered + offset"},(int)self->layoutOptions.positionXMode);
  AddSettingLabel(w,L"Y position",24,211);AddSettingCombo(w,ID_SETTINGS_POS_Y,170,207,300,{L"Pixels",L"Percent of parent",L"Centered + offset"},(int)self->layoutOptions.positionYMode);
  AddSettingLabel(w,L"Default width",24,244);AddSettingEdit(w,ID_SETTINGS_DEFAULT_W,std::to_wstring(self->layoutOptions.defaultWidth).c_str(),170,240,100);
  AddSettingLabel(w,L"Default height",24,277);AddSettingEdit(w,ID_SETTINGS_DEFAULT_H,std::to_wstring(self->layoutOptions.defaultHeight).c_str(),170,273,100);
  AddSettingLabel(w,L"Preview scale mode",24,310);AddSettingCombo(w,ID_SETTINGS_SCALE_MODE,170,306,300,{L"Fit to view",L"Actual pixels (1:1)",L"Custom percentage"},self->previewScaleMode);
  AddSettingLabel(w,L"Custom zoom (%)",24,343);AddSettingEdit(w,ID_SETTINGS_CUSTOM_ZOOM,std::to_wstring(self->customZoomPercent).c_str(),170,339,100);
  AddSettingLabel(w,L"DPI render scale",24,376);AddSettingEdit(w,ID_SETTINGS_DPI,std::to_wstring(self->layoutOptions.dpiScale).c_str(),170,372,100);
  AddSettingLabel(w,L"Layout features",510,12,300);
  AddSettingCheck(w,ID_SETTINGS_ANCHORS,L"Apply Anchor components",514,42,self->layoutOptions.anchors);
  AddSettingCheck(w,ID_SETTINGS_POLICIES,L"Apply SizePolicy components",514,70,self->layoutOptions.sizePolicies);
  AddSettingCheck(w,ID_SETTINGS_LINEAR,L"Apply LinearLayout components",514,98,self->layoutOptions.linearLayout);
  AddSettingCheck(w,ID_SETTINGS_FLOW,L"Apply FlowLayout components",514,126,self->layoutOptions.flowLayout);
  AddSettingCheck(w,ID_SETTINGS_PIVOT,L"Show YAML pivot markers",514,154,self->showPivotMarkers);
  AddSettingCheck(w,ID_SETTINGS_STYLES,L"Apply StyleSheets",514,182,self->stylesEnabled);
  AddSettingLabel(w,L"Sprite rendering",510,202,300);
  AddSettingLabel(w,L"Draw mode override",514,232,150);AddSettingCombo(w,ID_SETTINGS_DRAW_MODE,670,228,220,{L"Use YAML drawType",L"Aligned",L"Scale to rectangle",L"Proportional",L"Fill",L"Stretch horizontal",L"Stretch vertical",L"Nine-slice (stretch both)",L"Tiled",L"Tiled multilayer"},self->drawTypeOverride);
  AddSettingLabel(w,L"Stretch cap X (0 = YAML)",514,265,200);AddSettingEdit(w,ID_SETTINGS_CAP_X,std::to_wstring(self->renderCapX).c_str(),730,261,100);
  AddSettingLabel(w,L"Stretch cap Y (0 = YAML)",514,298,200);AddSettingEdit(w,ID_SETTINGS_CAP_Y,std::to_wstring(self->renderCapY).c_str(),730,294,100);
  AddSettingLabel(w,L"Diagnostics",510,344,300);
  AddSettingCheck(w,ID_SETTINGS_BOUNDS,L"Show layout bounds",514,374,self->showLayoutBounds);
  AddSettingCheck(w,ID_SETTINGS_GUIDES,L"Show anchor guides",514,402,self->showAnchorGuides);
  AddSettingCheck(w,ID_SETTINGS_MISSING,L"Show missing-resource placeholders",514,430,self->showMissingBounds);
  AddSettingControl(w,L"BUTTON",L"Apply",BS_DEFPUSHBUTTON|WS_TABSTOP,690,620,95,30,ID_SETTINGS_OK);
  AddSettingControl(w,L"BUTTON",L"Cancel",BS_PUSHBUTTON|WS_TABSTOP,795,620,95,30,ID_SETTINGS_CANCEL);
  return 0;}
 case WM_COMMAND:if(LOWORD(a)==ID_SETTINGS_OK){self->SaveSettings(w);DestroyWindow(w);return 0;}if(LOWORD(a)==ID_SETTINGS_CANCEL){DestroyWindow(w);return 0;}break;
 case WM_ERASEBKGND:{if(self->darkTheme){RECT r;GetClientRect(w,&r);HBRUSH brush=CreateSolidBrush(RGB(38,40,45));FillRect((HDC)a,&r,brush);DeleteObject(brush);return 1;}break;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:case WM_CTLCOLORBTN:{if(self->darkTheme){HDC dc=(HDC)a;SetTextColor(dc,RGB(225,228,233));SetBkColor(dc,RGB(38,40,45));static HBRUSH brush=CreateSolidBrush(RGB(38,40,45));return (LRESULT)brush;}break;}
 case WM_CLOSE:DestroyWindow(w);return 0;
 }
 return DefWindowProcW(w,m,a,b);
}
void MainWindow::SaveSettings(HWND dlg){
 auto checked=[&](int id){return SendMessageW(GetDlgItem(dlg,id),BM_GETCHECK,0,0)==BST_CHECKED;};
 auto combo=[&](int id){return (int)SendMessageW(GetDlgItem(dlg,id),CB_GETCURSEL,0,0);};
 auto number=[&](int id,float fallback){wchar_t b[80]{};GetWindowTextW(GetDlgItem(dlg,id),b,80);wchar_t*e=nullptr;float v=wcstof(b,&e);return e&&e!=b&&std::isfinite(v)?v:fallback;};
 darkTheme=combo(ID_SETTINGS_THEME)==0;layoutOptions.layoutMode=(UI::LayoutMode)std::clamp(combo(ID_SETTINGS_LAYOUT_MODE),0,4);layoutOptions.sizePolicyMode=(UI::SizePolicyMode)std::clamp(combo(ID_SETTINGS_SIZE_MODE),0,3);
 layoutOptions.positionXMode=(UI::PositionMode)std::clamp(combo(ID_SETTINGS_POS_X),0,2);layoutOptions.positionYMode=(UI::PositionMode)std::clamp(combo(ID_SETTINGS_POS_Y),0,2);
 layoutOptions.defaultWidth=std::clamp(number(ID_SETTINGS_DEFAULT_W,100),1.0f,8192.0f);layoutOptions.defaultHeight=std::clamp(number(ID_SETTINGS_DEFAULT_H,40),1.0f,8192.0f);layoutOptions.dpiScale=std::clamp(number(ID_SETTINGS_DPI,1),0.25f,4.0f);
 layoutOptions.anchors=checked(ID_SETTINGS_ANCHORS);layoutOptions.sizePolicies=checked(ID_SETTINGS_POLICIES);layoutOptions.linearLayout=checked(ID_SETTINGS_LINEAR);layoutOptions.flowLayout=checked(ID_SETTINGS_FLOW);showPivotMarkers=checked(ID_SETTINGS_PIVOT);stylesEnabled=checked(ID_SETTINGS_STYLES);
 previewScaleMode=std::clamp(combo(ID_SETTINGS_SCALE_MODE),0,2);customZoomPercent=std::clamp(number(ID_SETTINGS_CUSTOM_ZOOM,100),10.0f,800.0f);drawTypeOverride=std::clamp(combo(ID_SETTINGS_DRAW_MODE),0,9);renderCapX=std::clamp(number(ID_SETTINGS_CAP_X,0),0.0f,4096.0f);renderCapY=std::clamp(number(ID_SETTINGS_CAP_Y,0),0.0f,4096.0f);
 showLayoutBounds=checked(ID_SETTINGS_BOUNDS);showAnchorGuides=checked(ID_SETTINGS_GUIDES);showMissingBounds=checked(ID_SETTINGS_MISSING);
 wchar_t exe[MAX_PATH]{};GetModuleFileNameW(nullptr,exe,MAX_PATH);std::filesystem::path cfg=exe;cfg=cfg.parent_path()/L"DAVA_UI_Viewer.ini";
 auto wi=[&](const wchar_t*s,const wchar_t*k,int v){WritePrivateProfileStringW(s,k,std::to_wstring(v).c_str(),cfg.c_str());};auto wf=[&](const wchar_t*s,const wchar_t*k,float v){WritePrivateProfileStringW(s,k,std::to_wstring(v).c_str(),cfg.c_str());};
 wi(L"Appearance",L"DarkTheme",darkTheme?1:0);wi(L"Layout",L"Anchors",layoutOptions.anchors);wi(L"Layout",L"SizePolicies",layoutOptions.sizePolicies);wi(L"Layout",L"LinearLayout",layoutOptions.linearLayout);wi(L"Layout",L"FlowLayout",layoutOptions.flowLayout);
 wi(L"Layout",L"Mode",(int)layoutOptions.layoutMode);wi(L"Layout",L"SizePolicyMode",(int)layoutOptions.sizePolicyMode);wi(L"Layout",L"PositionXMode",(int)layoutOptions.positionXMode);wi(L"Layout",L"PositionYMode",(int)layoutOptions.positionYMode);wf(L"Layout",L"DefaultWidth",layoutOptions.defaultWidth);wf(L"Layout",L"DefaultHeight",layoutOptions.defaultHeight);wf(L"Preview",L"DpiScale",layoutOptions.dpiScale);wi(L"Preview",L"ScaleMode",previewScaleMode);wf(L"Preview",L"CustomZoomPercent",customZoomPercent);wi(L"Debug",L"PivotMarkers",showPivotMarkers);
 wi(L"Styles",L"Enabled",stylesEnabled);wi(L"Rendering",L"DrawModeOverride",drawTypeOverride);wf(L"Rendering",L"StretchCapX",renderCapX);wf(L"Rendering",L"StretchCapY",renderCapY);
 wi(L"Debug",L"LayoutBounds",showLayoutBounds);wi(L"Debug",L"AnchorGuides",showAnchorGuides);wi(L"Debug",L"MissingPlaceholders",showMissingBounds);
 ApplyTheme();if(!currentYaml.empty())BuildUI(currentYaml);FitPreview();InvalidateRect(preview,nullptr,FALSE);
}
void MainWindow::OpenSettings(){
 static bool registered=false;if(!registered){WNDCLASSW wc{};wc.lpfnWndProc=SettingsProc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"DAVAViewerSettingsDialog";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&wc);registered=true;}
 RECT owner{};GetWindowRect(hwnd,&owner);const int width=930,height=700;int x=owner.left+((owner.right-owner.left)-width)/2,y=owner.top+((owner.bottom-owner.top)-height)/2;
 HWND dlg=CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,L"DAVAViewerSettingsDialog",L"DAVA UI Viewer — Settings",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,x,y,width,height,hwnd,nullptr,GetModuleHandleW(nullptr),this);
 if(!dlg)return;EnableWindow(hwnd,FALSE);MSG msg{};while(IsWindow(dlg)&&GetMessageW(&msg,nullptr,0,0)>0){if(!IsDialogMessageW(dlg,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}EnableWindow(hwnd,TRUE);SetActiveWindow(hwnd);
}
void MainWindow::SetStatus(const std::wstring&s){SendMessageW(status,SB_SETTEXTW,0,(LPARAM)s.c_str());}
void MainWindow::ChooseRoot(){BROWSEINFOW bi{};bi.hwndOwner=hwnd;bi.lpszTitle=L"Select DAVA / Tanks Blitz resource folder";bi.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;PIDLIST_ABSOLUTE id=SHBrowseForFolderW(&bi);if(!id)return;wchar_t p[MAX_PATH]{};if(SHGetPathFromIDListW(id,p)){root=p;PopulateRoot();}CoTaskMemFree(id);}
void MainWindow::PopulateRoot(){if(root.empty())return;TreeView_DeleteAllItems(tree);auto*data=new std::filesystem::path(root);std::wstring label=root.filename().empty()?root.wstring():root.filename().wstring();TVINSERTSTRUCTW t{};t.hParent=TVI_ROOT;t.hInsertAfter=TVI_LAST;t.item.mask=TVIF_TEXT|TVIF_PARAM|TVIF_CHILDREN;t.item.pszText=label.data();t.item.lParam=(LPARAM)data;t.item.cChildren=1;auto h=TreeView_InsertItem(tree,&t);Expand(h);TreeView_Expand(tree,h,TVE_EXPAND);SetStatus(L"Resource root: "+root.wstring());}
void MainWindow::Expand(HTREEITEM h){TVITEMW it{};it.mask=TVIF_PARAM;it.hItem=h;if(!TreeView_GetItem(tree,&it)||!it.lParam)return;auto*p=(std::filesystem::path*)it.lParam;if(TreeView_GetChild(tree,h))return;for(auto&e:Core::Enumerate(*p)){auto*data=new std::filesystem::path(e.path);std::wstring label=e.path.filename().wstring();TVINSERTSTRUCTW t{};t.hParent=h;t.hInsertAfter=TVI_LAST;t.item.mask=TVIF_TEXT|TVIF_PARAM|TVIF_CHILDREN;t.item.pszText=label.data();t.item.lParam=(LPARAM)data;t.item.cChildren=e.directory?1:0;TreeView_InsertItem(tree,&t);}}
void MainWindow::OpenSelected(){HTREEITEM h=TreeView_GetSelection(tree);if(!h)return;TVITEMW it{};it.mask=TVIF_PARAM;it.hItem=h;if(TreeView_GetItem(tree,&it)&&it.lParam){auto*p=(std::filesystem::path*)it.lParam;if(std::filesystem::is_regular_file(*p))OpenPath(*p);}}
void MainWindow::FitPreview(){
 zoom=1.0f;panX=panY=0;
 if(previewScaleMode==1) zoom=1.0f;
 else if(previewScaleMode==2) zoom=customZoomPercent/100.0f;
 else if(imageMode&&image){RECT r;GetClientRect(preview,&r);float w=(float)(r.right-r.left),h=(float)(r.bottom-r.top);float iw=(float)image->Width(),ih=(float)image->Height();if(spriteMode&&selectedSprite>=0&&selectedSprite<(int)spriteEntries.size()){iw=(float)spriteEntries[selectedSprite].w;ih=(float)spriteEntries[selectedSprite].h;}if(iw>0&&ih>0)zoom=std::min(w/iw,h/ih)*0.92f;}
 else if(uiMode){RECT r;GetClientRect(preview,&r);zoom=std::min((float)(r.right-r.left)/uiDoc.width,(float)(r.bottom-r.top)/uiDoc.height)*0.92f;}
 InvalidateRect(preview,nullptr,FALSE);
}
void MainWindow::LoadSpriteBrowser(const std::filesystem::path& imagePath){
 spriteEntries.clear();selectedSprite=-1;
 const auto wantedKey=NormalizeAtlasTextureName(imagePath.filename().wstring());
 std::error_code ec;
 std::set<std::filesystem::path> visitedDescriptors;
 auto tryDescriptor=[&](const std::filesystem::path& candidate){
  if(candidate.empty())return;
  auto descriptorPath=candidate;
  const auto descriptorName=Lower(descriptorPath.filename().wstring());
  if(Lower(descriptorPath.extension().wstring())==L".dvpl"&&descriptorName.size()>=9&&descriptorName.substr(descriptorName.size()-9)==L".txt.dvpl")descriptorPath=DecodeIfNeeded(descriptorPath);
  else if(Lower(descriptorPath.extension().wstring())!=L".txt")return;
  if(descriptorPath.empty())return;
  std::error_code descriptorEc;
  if(!std::filesystem::is_regular_file(descriptorPath,descriptorEc))return;
  auto canonical=std::filesystem::weakly_canonical(descriptorPath,descriptorEc);if(descriptorEc){descriptorEc.clear();canonical=descriptorPath;}
  if(!visitedDescriptors.insert(canonical).second)return;
  auto atlas=Formats::ReadAtlas(descriptorPath);if(atlas.sprites.empty())return;
  if(NormalizeAtlasTextureName(atlas.texture.filename().wstring())!=wantedKey)return;
  for(auto sprite:atlas.sprites)spriteEntries.push_back(std::move(sprite));
 };
 // First inspect the texture's own directory (cheap common case).
 const auto folder=imagePath.parent_path();
 for(std::filesystem::directory_iterator it(folder,std::filesystem::directory_options::skip_permission_denied,ec),end;it!=end&&!ec;it.increment(ec))
  if(it->is_regular_file(ec))tryDescriptor(it->path());
 // Atlas TXT files are not guaranteed to sit beside the WEBP. Search the known
 // game resource trees only when the local lookup failed; this is the important
 // case for split Gfx/UI packages and DVPL-wrapped descriptors.
 if(spriteEntries.empty()){
  std::vector<std::filesystem::path> scanRoots;
  auto addRoot=[&](const std::filesystem::path& p){std::error_code e;if(std::filesystem::is_directory(p,e)&&std::find(scanRoots.begin(),scanRoots.end(),p)==scanRoots.end())scanRoots.push_back(p);};
  addRoot(root/L"Data"/L"Gfx");addRoot(root/L"Gfx");addRoot(root/L"Data"/L"Ui");addRoot(root/L"Data"/L"UI");addRoot(root/L"Ui");addRoot(root/L"UI");
  auto rootName=Lower(root.filename().wstring());
  if(rootName==L"gfx"||rootName==L"ui")addRoot(root);
  size_t visitedFiles=0;
  for(const auto& scanRoot:scanRoots){
   ec.clear();
   for(std::filesystem::recursive_directory_iterator it(scanRoot,std::filesystem::directory_options::skip_permission_denied,ec),end;it!=end&&!ec;it.increment(ec)){
    if(++visitedFiles>250000)break;
    if(!it->is_regular_file(ec))continue;
    auto n=Lower(it->path().filename().wstring());
    if((n.size()>=4&&n.substr(n.size()-4)==L".txt")||(n.size()>=9&&n.substr(n.size()-9)==L".txt.dvpl"))tryDescriptor(it->path());
    if(!spriteEntries.empty())break;
   }
   if(!spriteEntries.empty()||visitedFiles>250000)break;
  }
 }
 if(spriteEntries.empty()){
  std::filesystem::path extracted;auto decoded=DecodeIfNeeded(imagePath);
  if(!decoded.empty()&&Formats::ExtractEmbeddedAtlas(decoded,extracted,nullptr)){
   auto atlas=Formats::ReadAtlas(extracted);spriteEntries=std::move(atlas.sprites);
  }
 }
 std::map<std::wstring,int> nameCounts;
 for(const auto& sprite:spriteEntries)++nameCounts[Lower(sprite.name)];
 for(auto& sprite:spriteEntries){
  if(nameCounts[Lower(sprite.name)]>1){
   sprite.name+=L"  ["+std::to_wstring(sprite.x)+L","+std::to_wstring(sprite.y)+L"]";
  }
 }
 if(!spriteEntries.empty())selectedSprite=-1;
 SetSpriteList();
}
void MainWindow::SetSpriteList(){SendMessageW(spriteList,LB_RESETCONTENT,0,0);std::wstring full=L"[Full atlas]";if(image)full+=L"  "+std::to_wstring(image->Width())+L"x"+std::to_wstring(image->Height());SendMessageW(spriteList,LB_ADDSTRING,0,(LPARAM)full.c_str());for(auto&s:spriteEntries){std::wstring label=s.name+L"   "+std::to_wstring(s.w)+L"x"+std::to_wstring(s.h)+L"  @ "+std::to_wstring(s.x)+L","+std::to_wstring(s.y);SendMessageW(spriteList,LB_ADDSTRING,0,(LPARAM)label.c_str());}SendMessageW(spriteList,LB_SETCURSEL,selectedSprite+1,0);ShowWindow(spriteList,spriteEntries.empty()?SW_HIDE:SW_SHOW);ShowWindow(preview,SW_SHOW);}
void MainWindow::BuildUI(const std::wstring& yaml){
 uiDoc=Formats::ParseUIDocument(yaml);uiImages.clear();missingResources.clear();Core::ResourceResolver resolver(root);
 std::map<std::wstring, std::shared_ptr<Image>> loadedImageCache;
 // Load imported prototype packages and expand instances into ordinary controls.
 std::map<std::wstring,Formats::UIDocument> imported;std::set<std::filesystem::path> importedVisited;
 auto extractImports=[](const std::wstring& source){std::vector<std::wstring> refs;std::wistringstream in(source);std::wstring line;bool active=false;while(std::getline(in,line)){auto first=line.find_first_not_of(L" \t\r");if(first==line.npos)continue;auto t=line.substr(first);if(t==L"ImportedPackages:"){active=true;continue;}if(active&&(int)first==0&&t.find(L':')!=t.npos&&t.back()==L':')break;if(active&&t.rfind(L"-",0)==0){auto a=t.find_first_of(L"\"'");auto b=t.find_last_of(L"\"'");if(a!=t.npos&&b>a)refs.push_back(t.substr(a+1,b-a-1));}}return refs;};
 std::function<void(const std::filesystem::path&)> loadPackage;
 loadPackage=[&](const std::filesystem::path& input){auto path=DecodeIfNeeded(input);if(path.empty())return;std::error_code ec;auto key=std::filesystem::weakly_canonical(path,ec);if(ec)key=path;if(!importedVisited.insert(key).second)return;auto source=Core::ReadText(path);auto alias=path.stem().wstring();imported[alias]=Formats::ParseUIDocument(source);for(const auto&ref:extractImports(source)){auto dep=resolver.Resolve(ref);if(!dep.empty())loadPackage(dep);else missingResources.push_back(L"imported package: "+ref);}};
 for(const auto&ref:extractImports(yaml)){auto path=resolver.Resolve(ref);if(!path.empty())loadPackage(path);else missingResources.push_back(L"imported package: "+ref);}
 if(!imported.empty()){
  auto raw=uiDoc;Formats::UIDocument expanded;expanded.width=raw.width;expanded.height=raw.height;
  auto makeChildren=[](const Formats::UIDocument& doc){std::vector<std::vector<int>> children(doc.controls.size());for(int n=0;n<(int)doc.controls.size();++n){int p=doc.controls[n].parent;if(p>=0&&p<(int)children.size())children[p].push_back(n);}return children;};
  const auto rawChildren=makeChildren(raw);
  std::function<int(const Formats::UIDocument&,const std::vector<std::vector<int>>&,int,int,const Formats::UIControl*)> emitSource;
  emitSource=[&](const Formats::UIDocument&src,const std::vector<std::vector<int>>&children,int idx,int parent,const Formats::UIControl*over)->int{auto c=src.controls[idx];c.parent=parent;if(over){if(!over->name.empty())c.name=over->name;if(over->hasPosition){c.x=over->x;c.y=over->y;}if(over->hasSize){c.w=over->w;c.h=over->h;}if(over->hasVisible)c.visible=over->visible;if(!over->classes.empty())c.classes=over->classes;if(!over->styles.empty())c.styles=over->styles;if(!over->sprite.empty())c.sprite=over->sprite;if(!over->text.empty())c.text=over->text;if(over->frame)c.frame=over->frame;}int id=(int)expanded.controls.size();expanded.controls.push_back(c);for(int k:children[idx])emitSource(src,children,k,id,nullptr);return id;};
  std::function<int(int,int)> emitOriginal;emitOriginal=[&](int idx,int parent)->int{auto&c=raw.controls[idx];int id=-1;if(!c.prototype.empty()){auto slash=c.prototype.find(L'/');auto alias=c.prototype.substr(0,slash),name=slash==c.prototype.npos?std::wstring{}:c.prototype.substr(slash+1);auto it=imported.find(alias);if(it!=imported.end()){int rootIndex=-1;for(int k=0;k<(int)it->second.controls.size();++k)if(it->second.controls[k].parent<0&&(name.empty()||it->second.controls[k].name==name)){rootIndex=k;break;}if(rootIndex>=0){auto children=makeChildren(it->second);id=emitSource(it->second,children,rootIndex,parent,&c);}}}
   if(id<0){if(!c.prototype.empty())missingResources.push_back(L"prototype: "+c.prototype);auto copy=c;copy.parent=parent;id=(int)expanded.controls.size();expanded.controls.push_back(copy);}for(int k:rawChildren[idx])emitOriginal(k,id);return id;};
  for(int k=0;k<(int)raw.controls.size();++k)if(raw.controls[k].parent<0)emitOriginal(k,-1);uiDoc=std::move(expanded);
 }
 // Expand UIChildComponent prototypePath references recursively into the visual hierarchy.
 {
  auto raw=uiDoc;Formats::UIDocument expanded;expanded.width=raw.width;expanded.height=raw.height;std::set<std::filesystem::path> activePaths;{auto rootDoc=DecodeIfNeeded(this->current);if(!rootDoc.empty()){std::error_code ec;auto k=std::filesystem::weakly_canonical(rootDoc,ec);activePaths.insert(ec?rootDoc:k);}}
  auto makeChildMap=[](const Formats::UIDocument& doc){std::vector<std::vector<int>> children(doc.controls.size());for(int n=0;n<(int)doc.controls.size();++n){int p=doc.controls[n].parent;if(p>=0&&p<(int)children.size())children[p].push_back(n);}return children;};
  const auto rawChildren=makeChildMap(raw);
  std::function<void(const Formats::UIDocument&,const std::vector<std::vector<int>>&,int,int,int)> expandChildTree;
  expandChildTree=[&](const Formats::UIDocument&src,const std::vector<std::vector<int>>&children,int idx,int parent,int depth){if(depth>32)return;auto c=src.controls[idx];c.parent=parent;int id=(int)expanded.controls.size();expanded.controls.push_back(c);
   if (!c.childPrototypePath.empty()) {
    const auto prototypePath = resolver.Resolve(c.childPrototypePath);
    if (prototypePath.empty()) {
     missingResources.push_back(L"child prototype: " + c.childPrototypePath);
    } else {
     const auto decodedPath = DecodeIfNeeded(prototypePath);
     if (decodedPath.empty()) {
      missingResources.push_back(L"child prototype decode failed: " + c.childPrototypePath);
     } else {
      std::error_code pathError;
      auto canonicalPath = std::filesystem::weakly_canonical(decodedPath, pathError);
      if (pathError) canonicalPath = decodedPath;
      if (activePaths.insert(canonicalPath).second) {
       auto childDocument = Formats::ParseUIDocument(Core::ReadText(decodedPath));
       const auto childChildren = makeChildMap(childDocument);
       for (int childIndex = 0; childIndex < static_cast<int>(childDocument.controls.size()); ++childIndex) {
        if (childDocument.controls[childIndex].parent < 0)
         expandChildTree(childDocument, childChildren, childIndex, id, depth + 1);
       }
       activePaths.erase(canonicalPath);
      } else {
       missingResources.push_back(L"prototype cycle: " + c.childPrototypePath);
      }
     }
    }
   }
   for(int k:children[idx])expandChildTree(src,children,k,id,depth+1);
  };
  for(int k=0;k<(int)raw.controls.size();++k)if(raw.controls[k].parent<0)expandChildTree(raw,rawChildren,k,-1,0);uiDoc=std::move(expanded);
 }
 struct StyleRule{std::vector<std::wstring> selectors;std::map<std::wstring,std::wstring> props;};
 std::vector<StyleRule> rules; std::set<std::filesystem::path> visited;
 auto unquote=[](std::wstring v){auto a=v.find_first_not_of(L" \t\r\"'");if(a==v.npos)return std::wstring{};auto b=v.find_last_not_of(L" \t\r\"'");return v.substr(a,b-a+1);};
 std::function<void(const std::filesystem::path&)> loadStyleSheet;
 loadStyleSheet=[&](const std::filesystem::path& input){
  auto path=DecodeIfNeeded(input);if(path.empty())return;std::error_code ec;auto key=std::filesystem::weakly_canonical(path,ec);if(ec)key=path;if(!visited.insert(key).second)return;
  std::wstring src=Core::ReadText(path);std::wistringstream in(src);std::wstring ln;bool imports=false,inSheets=false;std::vector<std::wstring> importRefs;std::vector<StyleRule> localRules;StyleRule rule;bool active=false,inProps=false;
  auto flush=[&](){if(active&&!rule.selectors.empty())localRules.push_back(rule);rule=StyleRule{};active=false;inProps=false;};
  while(std::getline(in,ln)){auto first=ln.find_first_not_of(L" \t\r");if(first==ln.npos)continue;int indent=(int)first;std::wstring t=ln.substr(first);
   if(t==L"ImportedPackages:"){imports=true;inSheets=false;continue;}if(t==L"StyleSheets:"){flush();imports=false;inSheets=true;continue;}
   if(imports&&indent==0&&t.find(L':')!=t.npos&&t.back()==L':'){imports=false;}
   if(imports){if(t.rfind(L"-",0)==0){auto ref=unquote(t.substr(1));if(!ref.empty())importRefs.push_back(ref);}continue;}
   if(!inSheets)continue;
   if(t.rfind(L"-   selectors:",0)==0||t.rfind(L"- selectors:",0)==0||t==L"selectors:"||t.rfind(L"- selector:",0)==0||t.rfind(L"-   selector:",0)==0||t==L"selector:") {flush();active=true;if(t.find(L"selector:")!=t.npos&&t.find(L"selectors:")==t.npos){auto val=unquote(t.substr(t.find(L':')+1));size_t pos=0;while(pos<val.size()){size_t e=val.find(L',',pos);if(e==val.npos)e=val.size();auto item=unquote(val.substr(pos,e-pos));if(!item.empty())rule.selectors.push_back(item);pos=e+1;}}continue;}
   if(active&&t.rfind(L"- ",0)==0&&!inProps){auto sel=unquote(t.substr(2));if(!sel.empty())rule.selectors.push_back(sel);continue;}
   if(active&&t==L"properties:"){inProps=true;continue;}
   if(active&&inProps){auto colon=t.find(L':');if(colon!=t.npos){auto k=t.substr(0,colon);auto v=unquote(t.substr(colon+1));rule.props[k]=v;}continue;}
  }
  flush();
  // DAVA imports are lower priority than declarations in the importing stylesheet.
  for(auto&ref:importRefs){auto dep=resolver.Resolve(ref);if(!dep.empty())loadStyleSheet(dep);else missingResources.push_back(L"style import: "+ref);}
  rules.insert(rules.end(),localRules.begin(),localRules.end());
 };
 // A DAVA package contributes its own StyleSheets and recursively imported packages globally.
 // Loading the currently opened YAML also follows its ImportedPackages chain.
 loadStyleSheet(this->current);
 // Each StyleSheet component can contain a semicolon-separated ordered list.
 for(auto&c:uiDoc.controls){std::wstring refs=c.styles;size_t pos=0;while(pos<refs.size()){size_t e=refs.find(L';',pos);if(e==refs.npos)e=refs.size();auto ref=refs.substr(pos,e-pos);auto a=ref.find_first_not_of(L" \t\r\"'");if(a!=ref.npos){auto b=ref.find_last_not_of(L" \t\r\"'");ref=ref.substr(a,b-a+1);auto path=resolver.Resolve(ref);if(!path.empty())loadStyleSheet(path);else missingResources.push_back(L"style: "+ref);}pos=e+1;}}
 std::vector<UI::StyleSelectorNode> selectorNodes;selectorNodes.reserve(uiDoc.controls.size());for(const auto&node:uiDoc.controls)selectorNodes.push_back({node.type,node.name,node.classes,node.parent});
 auto selectorMatches=[&](int ci,const std::wstring& selector){return UI::SelectorMatches(selectorNodes,ci,selector);};

 auto parseColor=[](const std::wstring& v,float out[4]){auto n=std::vector<float>{};size_t p=0;while(p<v.size()){while(p<v.size()&&!((v[p]>=L'0'&&v[p]<=L'9')||v[p]==L'-'||v[p]==L'+'||v[p]==L'.'))++p;if(p>=v.size())break;try{size_t z=0;n.push_back(std::stof(v.substr(p),&z));p+=z;}catch(...){++p;}}if(n.size()<3)return false;for(int i=0;i<4;++i)out[i]=i<(int)n.size()?std::clamp(n[i],0.0f,1.0f):1.0f;return true;};
 // Apply rules in file/import order. Later matching declarations override earlier ones.
 if(stylesEnabled) for(int ci=0;ci<(int)uiDoc.controls.size();++ci){auto&c=uiDoc.controls[ci];for(const auto&r:rules)for(const auto&sel:r.selectors)if(selectorMatches(ci,sel))for(const auto&kv:r.props){const auto&k=kv.first;const auto&v=kv.second;
  if((k==L"bg-sprite"||k==L"sprite")&&!c.hasSprite){c.sprite=v;}else if(k==L"bg-frame"&&!c.hasFrame){try{c.frame=std::stoi(v);}catch(...){}}
  else if(k==L"bg-color"&&!c.hasBgColor){if(parseColor(v,c.bgColor)){c.hasBgColor=true;if(!c.hasDrawType)c.bgFill=true;}}
  else if(k==L"bg-drawType"&&!c.hasDrawType){c.drawType=v;if(v==L"ScaleToRect")c.drawType=L"DRAW_SCALE_TO_RECT";else if(v==L"ScaleProportional")c.drawType=L"DRAW_SCALE_PROPORTIONAL";else if(v==L"StretchBoth")c.drawType=L"DRAW_STRETCH_BOTH";else if(v==L"Tiled")c.drawType=L"DRAW_TILED";c.bgFill=(c.drawType==L"DRAW_FILL");c.hasDrawType=true;}
  else if(k==L"bg-leftRightStretchCap") {try{c.leftRightStretchCap=std::stof(v);}catch(...){}}
  else if(k==L"bg-topBottomStretchCap") {try{c.topBottomStretchCap=std::stof(v);}catch(...){}}
  else if(k==L"atlasImage-imagePath"||k==L"atlasTiledImage-imagePath"||k==L"atlasStretchedImage-imagePath"){c.sprite=v;c.hasSprite=!v.empty();if(k==L"atlasTiledImage-imagePath"&&!c.hasDrawType){c.drawType=L"DRAW_TILED";c.hasDrawType=true;}if(k==L"atlasStretchedImage-imagePath"&&!c.hasDrawType){c.drawType=L"DRAW_STRETCH_BOTH";c.hasDrawType=true;}}
  else if(k==L"atlasImage-frame"||k==L"atlasImage-frameIndex"||k==L"atlasTiledImage-frame"||k==L"atlasTiledImage-frameIndex"){try{c.frame=std::stoi(v);c.hasFrame=true;}catch(...){}}
  else if(k==L"atlasImage-drawType"||k==L"atlasTiledImage-drawType"||k==L"atlasStretchedImage-drawType"){c.drawType=v;if(v==L"ScaleToRect")c.drawType=L"DRAW_SCALE_TO_RECT";else if(v==L"ScaleProportional")c.drawType=L"DRAW_SCALE_PROPORTIONAL";else if(v==L"StretchBoth")c.drawType=L"DRAW_STRETCH_BOTH";else if(v==L"Tiled")c.drawType=L"DRAW_TILED";c.hasDrawType=true;}
  else if(k==L"atlasTiledImage-horizontalStretchCap"||k==L"atlasStretchedImage-horizontalStretchCap"){try{c.leftRightStretchCap=std::stof(v);}catch(...){}}
  else if(k==L"atlasTiledImage-verticalStretchCap"||k==L"atlasStretchedImage-verticalStretchCap"){try{c.topBottomStretchCap=std::stof(v);}catch(...){}}
  else if(k==L"atlasFill-enabled"){c.bgFill=(v!=L"false"&&v!=L"0");}
  else if(k==L"atlasFill-color"){if(parseColor(v,c.bgColor))c.hasBgColor=true;}
  else if(k==L"linearLayout-spacing"){try{c.layoutSpacing=std::stof(v);c.linearLayout=true;}catch(...){}}
  else if(k==L"flowLayout-hSpacing"){try{c.layoutSpacingX=std::stof(v);c.flowLayout=true;}catch(...){}}
  else if(k==L"flowLayout-vSpacing"){try{c.layoutSpacingY=std::stof(v);c.flowLayout=true;}catch(...){}}
  else if((k==L"text-color"||k==L"text-textColor")&&!c.hasTextColor){if(parseColor(v,c.textColor))c.hasTextColor=true;}
  else if(k==L"border-border-color"){if(parseColor(v,c.borderColor))c.hasBorderColor=true;}
  else if(k==L"text-fontSize"&&!c.hasFontSize){try{c.fontSize=std::stof(v);}catch(...){}}
  else if(k==L"visible")c.visible=(v!=L"false"&&v!=L"0");
 }}
 for(int i=0;i<(int)uiDoc.controls.size();++i){auto&c=uiDoc.controls[i];if(c.sprite.empty())continue;auto resolved=resolver.Resolve(c.sprite);if(resolved.empty()){missingResources.push_back(c.sprite);continue;}Formats::Atlas atlas;bool hasAtlas=false;std::filesystem::path meta;
  auto tryAtlas=[&](const std::filesystem::path& candidate){if(candidate.empty()||!std::filesystem::exists(candidate))return false;auto decodedMeta=DecodeIfNeeded(candidate);if(decodedMeta.empty())return false;auto parsed=Formats::ReadAtlas(decodedMeta);if(parsed.sprites.empty())return false;meta=decodedMeta;atlas=std::move(parsed);return true;};
  const auto resolvedNameLower=Lower(resolved.filename().wstring());
  if(Lower(resolved.extension().wstring())==L".txt" || (resolvedNameLower.size()>8 && resolvedNameLower.substr(resolvedNameLower.size()-8)==L".txt.dvpl")){hasAtlas=tryAtlas(resolved);}else{
   std::vector<std::filesystem::path> sidecars;auto parent=resolved.parent_path();auto filename=resolved.filename().wstring();
   auto addSidecar=[&](std::wstring n){if(!n.empty())sidecars.push_back(parent/n);};
   std::wstring stem=filename;auto lowerName=Lower(stem);
   for(const auto suffix:{std::wstring(L".packed.webp.dvpl"),std::wstring(L".packed.webp"),std::wstring(L".webp.dvpl"),std::wstring(L".webp"),std::wstring(L".dvpl")})if(lowerName.size()>=suffix.size()&&lowerName.substr(lowerName.size()-suffix.size())==suffix){stem.resize(stem.size()-suffix.size());break;}
   addSidecar(stem+L".txt.dvpl");addSidecar(stem+L".txt");addSidecar(filename+L".txt");
   auto generic=resolved;generic.replace_extension(L".txt");sidecars.push_back(generic);
   for(const auto& sidecar:sidecars)if(tryAtlas(sidecar)){hasAtlas=true;break;}
   if(!hasAtlas){auto decodedTexture=DecodeIfNeeded(resolved);std::filesystem::path embedded;
    if(!decodedTexture.empty()&&Formats::ExtractEmbeddedAtlas(decodedTexture,embedded,nullptr))hasAtlas=tryAtlas(embedded);
   }
  }
  std::filesystem::path texture=resolved;if(hasAtlas&&!atlas.texture.empty()){auto candidate=atlas.texture;if(!std::filesystem::exists(candidate)){Core::ResourceResolver local(resolved.parent_path());auto q=local.Resolve(atlas.texture.filename().wstring());if(!q.empty())candidate=q;}if(std::filesystem::exists(candidate))texture=candidate;}
  texture=DecodeIfNeeded(texture);if(texture.empty()){missingResources.push_back(c.sprite+L" (DVPL decode failed)");continue;}
  std::error_code imagePathError;auto imageKey=std::filesystem::weakly_canonical(texture,imagePathError).wstring();if(imagePathError)imageKey=texture.wstring();
  PreviewItem item;item.control=i;item.drawType=c.drawType.empty()?L"DRAW_SCALE_TO_RECT":c.drawType;item.capX=c.leftRightStretchCap;item.capY=c.topBottomStretchCap;auto cached=loadedImageCache.find(imageKey);
  if(cached!=loadedImageCache.end())item.image=cached->second;else{item.image=std::make_shared<Image>();if(!item.image->Load(texture)){missingResources.push_back(c.sprite+L" (image decode failed)");continue;}loadedImageCache.emplace(imageKey,item.image);}
  if(hasAtlas&&!atlas.sprites.empty()){if(c.frame<0||c.frame>=(int)atlas.sprites.size()){missingResources.push_back(c.sprite+L" (frameIndex "+std::to_wstring(c.frame)+L" outside atlas range 0.."+std::to_wstring(atlas.sprites.size()-1)+L")");continue;}const auto&sp=atlas.sprites[(size_t)c.frame];item.sx=sp.x;item.sy=sp.y;item.sw=sp.w;item.sh=sp.h;}else{item.sw=(int)item.image->Width();item.sh=(int)item.image->Height();}
  if(c.w<=0)c.w=(float)item.sw;if(c.h<=0)c.h=(float)item.sh;uiImages.push_back(std::move(item));
 }
}
void MainWindow::DrawUI(HDC dc,const RECT&r){if(uiDoc.controls.empty()){SetTextColor(dc,RGB(190,190,190));DrawTextW(dc,L"No UIControl nodes found in this YAML file",-1,(RECT*)&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);return;}
 float scale=zoom*layoutOptions.dpiScale;int sw=(int)(uiDoc.width*scale),sh=(int)(uiDoc.height*scale),ox=r.left+((r.right-r.left)-sw)/2+panX,oy=r.top+((r.bottom-r.top)-sh)/2+panY;RECT screen{ox,oy,ox+sw,oy+sh};HBRUSH bg=CreateSolidBrush(RGB(28,31,37));FillRect(dc,&screen,bg);DeleteObject(bg);
 auto layout=UI::ComputeLayout(uiDoc,layoutOptions);std::vector<const PreviewItem*> imageByControl(uiDoc.controls.size(),nullptr);for(const auto& item:uiImages)if(item.control>=0&&item.control<(int)imageByControl.size())imageByControl[item.control]=&item;for(int i=0;i<(int)uiDoc.controls.size();++i){auto&c=uiDoc.controls[i];if(!c.visible)continue;const auto& lr=layout.absolute[i];RECT cr{ox+(int)(lr.x*scale),oy+(int)(lr.y*scale),ox+(int)((lr.x+lr.w)*scale),oy+(int)((lr.y+lr.h)*scale)};bool drawn=false;
  if(c.hasBgColor&&c.bgFill){FillAlpha(dc,cr,c.bgColor);drawn=true;}
  if(const auto* it=imageByControl[i];it&&it->image){static const wchar_t* modes[]={L"",L"DRAW_ALIGNED",L"DRAW_SCALE_TO_RECT",L"DRAW_SCALE_PROPORTIONAL",L"DRAW_FILL",L"DRAW_STRETCH_HORIZONTAL",L"DRAW_STRETCH_VERTICAL",L"DRAW_STRETCH_BOTH",L"DRAW_TILED",L"DRAW_TILED_MULTILAYER"};const std::wstring mode=drawTypeOverride>0?modes[drawTypeOverride]:it->drawType;const float capX=renderCapX>0?renderCapX:it->capX,capY=renderCapY>0?renderCapY:it->capY;DrawSpriteMode(dc,*it->image,cr,it->sx,it->sy,it->sw,it->sh,mode,capX,capY);drawn=true;}
  if(c.hasBorderColor){HPEN pen=CreatePen(PS_SOLID,1,RGB((int)(c.borderColor[0]*255),(int)(c.borderColor[1]*255),(int)(c.borderColor[2]*255)));auto oldPen=SelectObject(dc,pen);auto oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Rectangle(dc,cr.left,cr.top,cr.right,cr.bottom);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);}
  if(!c.text.empty()){SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c.hasTextColor?RGB((int)(c.textColor[0]*255),(int)(c.textColor[1]*255),(int)(c.textColor[2]*255)):RGB(240,242,246));HFONT font=CreateFontW((int)std::max(8.0f,c.fontSize*scale),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Arial");auto old=SelectObject(dc,font);DrawTextW(dc,c.text.c_str(),(int)c.text.size(),&cr,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);SelectObject(dc,old);DeleteObject(font);}else if(!drawn&&!c.sprite.empty()&&showMissingBounds){HPEN p=CreatePen(PS_SOLID,1,RGB(220,75,75));auto old=SelectObject(dc,p);auto ob=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Rectangle(dc,cr.left,cr.top,cr.right,cr.bottom);SelectObject(dc,ob);SelectObject(dc,old);DeleteObject(p);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(245,105,105));std::wstring miss=L"MISSING: "+c.sprite.substr(c.sprite.find_last_of(L'/')==c.sprite.npos?0:c.sprite.find_last_of(L'/')+1);DrawTextW(dc,miss.c_str(),(int)miss.size(),&cr,DT_CENTER|DT_VCENTER|DT_WORDBREAK|DT_END_ELLIPSIS);}else if(!drawn&&c.type!=L"UIControl"&&c.type!=L"UIStaticText"){HPEN p=CreatePen(PS_DOT,1,RGB(90,95,105));auto old=SelectObject(dc,p);auto ob=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Rectangle(dc,cr.left,cr.top,cr.right,cr.bottom);SelectObject(dc,ob);SelectObject(dc,old);DeleteObject(p);}
  if(showLayoutBounds){HPEN p=CreatePen(PS_DOT,1,RGB(80,170,235));auto old=SelectObject(dc,p);auto ob=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Rectangle(dc,cr.left,cr.top,cr.right,cr.bottom);SelectObject(dc,ob);SelectObject(dc,old);DeleteObject(p);}
  if(showAnchorGuides&&c.parent>=0){HPEN p=CreatePen(PS_DOT,1,RGB(230,170,70));auto old=SelectObject(dc,p);MoveToEx(dc,ox+(int)(layout.absolute[c.parent].x*scale),cr.top,nullptr);LineTo(dc,cr.left,cr.top);SelectObject(dc,old);DeleteObject(p);}
  if(showPivotMarkers&&c.hasPivot){const int px=cr.left+(int)(c.pivotX*(cr.right-cr.left));const int py=cr.top+(int)(c.pivotY*(cr.bottom-cr.top));HPEN p=CreatePen(PS_SOLID,1,RGB(255,90,90));auto old=SelectObject(dc,p);MoveToEx(dc,px-6,py,nullptr);LineTo(dc,px+7,py);MoveToEx(dc,px,py-6,nullptr);LineTo(dc,px,py+7);SelectObject(dc,old);DeleteObject(p);}
 }
}
void MainWindow::OpenPath(const std::filesystem::path&p){current=p;if(root.empty()){root=p.parent_path();for(int i=0;i<5&&!root.empty();++i){std::error_code ec;if(std::filesystem::exists(root/L"Gfx",ec)||std::filesystem::exists(root/L"UI",ec)||std::filesystem::exists(root/L"Data"/L"Gfx",ec))break;root=root.parent_path();}}
 std::filesystem::path actual=p;std::wstring ext=Lower(p.extension().wstring()),dvplNote;if(ext==L".dvpl"){actual=DecodeIfNeeded(p);if(actual.empty()){SetWindowTextW(text,L"DVPL decode failed");return;}Formats::Dvpl::Info di{};Formats::Dvpl::DecodeFile(p,actual,&di,nullptr);const wchar_t*tn=di.type==0?L"None":(di.type==1?L"LZ4":(di.type==2?L"LZ4HC":L"RFC1951"));dvplNote=L"\r\nDVPL: "+std::wstring(tn)+L", "+std::to_wstring(di.compressedSize)+L" -> "+std::to_wstring(di.originalSize)+L" bytes";ext=Lower(actual.extension().wstring());}
 imageMode=uiMode=spriteMode=false;image.reset();uiImages.clear();spriteEntries.clear();ShowWindow(spriteList,SW_HIDE);selectedSprite=-1;zoom=1;panX=panY=0;
 if(ext==L".txt"){auto atlas=Formats::ReadAtlas(actual);if(!atlas.sprites.empty()&&!atlas.texture.empty()){auto texture=atlas.texture;if(!std::filesystem::exists(texture))texture=p.parent_path()/atlas.texture.filename();if(!std::filesystem::exists(texture)){Core::ResourceResolver local(p.parent_path());auto found=local.Resolve(atlas.texture.filename().wstring());if(!found.empty())texture=found;}texture=DecodeIfNeeded(texture);image=std::make_unique<Image>();if(!texture.empty()&&image->Load(texture)){imageMode=spriteMode=true;spriteEntries=atlas.sprites;selectedSprite=-1;SetSpriteList();FitPreview();std::wstring info=L"Sprite descriptor: "+p.wstring()+L"\r\nTexture: "+texture.wstring()+L"\r\nFrames: "+std::to_wstring(spriteEntries.size());SetWindowTextW(text,info.c_str());SetStatus(L"Atlas sprite descriptor loaded");InvalidateRect(preview,nullptr,FALSE);return;}}}
 if(ext==L".webp"||ext==L".png"||ext==L".jpg"||ext==L".jpeg"||ext==L".bmp"||ext==L".tif"){image=std::make_unique<Image>();if(image->Load(actual)){imageMode=true;LoadSpriteBrowser(p);spriteMode=!spriteEntries.empty();if(spriteMode)FitPreview();else FitPreview();std::wstring info=L"Texture: "+p.wstring()+L"\r\nDecoded: "+std::to_wstring(image->Width())+L" x "+std::to_wstring(image->Height())+L"\r\nAtlas sprites found: "+std::to_wstring(spriteEntries.size())+L"\r\n\r\nControls:\r\n- Mouse wheel: zoom at cursor\r\n- Drag: pan\r\n- Select a sprite in the list to crop it"+dvplNote;SetWindowTextW(text,info.c_str());}else SetWindowTextW(text,L"Image decode failed. WEBP decoding requires a Windows WIC WEBP codec.");InvalidateRect(preview,nullptr,FALSE);SetStatus(p.wstring());return;}
 std::wstring content=Core::ReadText(actual)+dvplNote;if(ext==L".yaml"||ext==L".yml"){std::wstring source=content;auto nodes=Formats::ParseOutline(content);std::wstring outline=L"[YAML outline]\r\n";for(auto&n:nodes)outline+=std::wstring(n.indent,L' ')+L"- "+n.text+L"  (line "+std::to_wstring(n.line)+L")\r\n";currentYaml=source;BuildUI(content);uiMode=!uiDoc.controls.empty();ShowWindow(spriteList,SW_HIDE);content=outline+L"\r\n[UI preview]\r\nControls parsed: "+std::to_wstring(uiDoc.controls.size())+L"\r\nTextures loaded: "+std::to_wstring(uiImages.size())+L"\r\nMissing resources/prototypes: "+std::to_wstring(missingResources.size())+L"\r\nDocument size: "+std::to_wstring((int)uiDoc.width)+L" x "+std::to_wstring((int)uiDoc.height)+L"\r\nResource root: "+root.wstring()+L"\r\n";for(size_t mi=0;mi<std::min<size_t>(missingResources.size(),80);++mi)content+=L"\r\n[MISSING] "+missingResources[mi];content+=L"\r\n\r\n[Source]\r\n"+source;FitPreview();}
 SetWindowTextW(text,content.c_str());InvalidateRect(preview,nullptr,FALSE);SetStatus(p.wstring());}

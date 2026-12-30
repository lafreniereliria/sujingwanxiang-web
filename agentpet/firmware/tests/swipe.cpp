// Reuse the UI's touch fixtures, including the actual press filter and LVGL.
#define main touchSuite
#include "touch.cpp"
#undef main

static auto tiles() { return lv_obj_get_child(lv_screen_active(),1); }
static void rest(unsigned ticks=16) {
  for(unsigned i=0;i<ticks;i++) {wait(20);}
}
static void stroke(int x,int end,int y,int pause=0,int dy=0,int steps=7) {
  for(int j=0;j<=steps;j++) down(x+(end-x)*j/steps,y+dy*j/steps);
  for(int j=0;j<pause;j++)down(end,y+dy);
  up();
}
static bool aligned(unsigned target) {
  auto* view=tiles();
  if (target==7) return ui.currentPage()==7 && !ui.scrolling() && lv_obj_get_scroll_x(view)%320==0;
  return ui.currentPage()==target && !ui.scrolling() &&
    lv_obj_get_scroll_x(view)==int(target)*320 &&
    lv_tileview_get_tile_active(view)==lv_obj_get_child(view,target);
}
int main(){
 setbuf(stdout,nullptr);
 setup();
 unsigned ok=0,total=0;
 for(int sign:{-1,1})for(int dist:{48,60,90,120,140,200})for(int pause:{0,6}){
   page(3);
   const int x=sign<0?260:55;
   stroke(x,x+dist*sign,145,pause,6);
   rest();
   bool good=aligned(3-sign);
   printf("dx=%d end_hold_ms=%d page=%d x=%d %s\n",dist*sign,pause*10,1+ui.currentPage(),int(lv_obj_get_scroll_x(tiles())),good?"ok":"returned");
   ok+=good; total++;
 }
 page(3);stroke(275,55,138);rest(3);
 stroke(55,275,138);rest();
 printf("reverse pair finished on page %d (expected 4)\n",1+ui.currentPage());
 printf("ordinary swipes %u/%u\n",ok,total);
 assert(ok==total && aligned(3));
 puts("PASS: 24 ordinary swipes, horizontal threshold, release pause, immediate reverse");

 for(unsigned gap:{0U,1U,2U,4U,6U,8U,10U})for(int steps:{1,4,14}){
   page(2);
   unsigned base=ui.pageChanges(), count=ui.swipeCount();
   stroke(235,110,153,0,3,steps);rest(gap);
   assert(aligned(3));
   stroke(110,235,156,0,-3,steps);rest(gap);
   assert(aligned(2));
   stroke(235,110,153,0,0,steps);rest(gap);
   assert(aligned(3));
   stroke(235,110,153,0,0,steps);rest();
   assert(aligned(4) && ui.pageChanges()==base+4 && ui.swipeCount()==count+4);
 }
 puts("PASS: 84 rapid forward/reverse strokes, including 2-point swipes and same-place recontacts");

 for(int y:{50,96,146,188,228,327,384,440,465}){
   const auto styles=ui.accessoryChanges(),theme=ui.themeChanges(),drops=ui.toyView().drops;
   page(6);
   unsigned base=ui.pageChanges();
   for(int i=0;i<7;i++) {
     stroke(204,124,y,0,9);
     if(!aligned(i)) printf("failed from left y=%d expected=%d got=%d x=%d\n",y,i,ui.currentPage(),int(lv_obj_get_scroll_x(tiles())));
     assert(aligned(i));
   }
   for(int i=5;i>=-1;i--) {
     stroke(124,204,y,0,-9);
     assert(aligned(i<0 ? 6 : i));
   }
   assert(ui.pageChanges()==base+14 && !ui.modal() && ui.accessoryChanges()==styles);
   assert(ui.themeChanges()==theme && ui.toyView().drops==drops);
 }
 puts("PASS: 126 adjacent swipes across pages, cards, game tabs, stage, titles and dots");
 page(6);stroke(180,132,224);rest();assert(aligned(0)); // wrap
 page(7);stroke(125,255,384);rest();assert(aligned(7)); // edge
 page(2);
 unsigned base=ui.pageChanges();
 for(int dx:{-47,-22,20,40,47}) {stroke(154,154+dx,164);rest();assert(aligned(2));}
 stroke(216,120,155,0,120);rest();assert(aligned(2));
 down(217,151);down(88,143);down(207,149);up();rest();assert(aligned(2));
 assert(base==ui.pageChanges());
 puts("PASS: game wrap, settings boundary, small and vertical gestures and deliberate return to origin");

 // Touches on the starting page must not become taps on the next page.
 page(0);auto before=ui.accessoryChanges();
 stroke(40,155,328);assert(aligned(6));down(156,328);up();rest();assert(ui.accessoryChanges()==before);
 stroke(155,75,328);assert(aligned(0) && ui.accessoryChanges()==before);
 page(5);auto d=ui.toyView().drops;
 stroke(220,145,300);assert(aligned(6));down(146,302);up();rest();assert(ui.toyView().drops==d);
 down(146,302);up();assert(ui.toyView().drops==d+1);
 page(7);stroke(272,78,271);rest();assert(ui.brightness()<40 && aligned(7));
 tap(119,170);assert(ui.volumeOpen());stroke(258,52,310);rest();
 assert(ui.volumeOpen() && aligned(7));tap(80,410);assert(!ui.modal());
 puts("PASS: split lift on a new page, no accidental accessory toggle/drop and slider/modal isolation");
 page(3);
 for(auto loss:{TouchFilter::Multi,TouchFilter::Invalid}){
   down(283,188);down(69,189);
   for(int i=0;i<12;i++)step(loss);
   up();rest();assert(aligned(3));
   stroke(152,225,156);assert(aligned(2));rest();
   stroke(225,152,156);assert(aligned(3));rest();
 }
 puts("PASS: multi-finger and sustained fault cancel mid-drag, then recover in both directions");
 for(int sign:{-1,1})for(int pause:{4,5,7}){
   page(3);const unsigned changes=ui.pageChanges();
   const int start=sign<0?260:56;
   down(start,155);down(start+sign*102,155);up(pause);
   down(start+sign*106,155);down(start+sign*204,155);up();rest();
   printf("split %d ms sign %d: %u changes\n",pause*10,sign,ui.pageChanges()-changes);
   assert(aligned(3-sign) && ui.pageChanges()==changes+1);
 }
 puts("PASS: single-direction stroke split by 40-70 ms gaps changes exactly one page");
 return 0;
}

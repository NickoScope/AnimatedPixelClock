// The strip language (src/link/light_code.h): right, wrong and random programs.
//   c++ -std=c++11 -fsanitize=address,undefined -Isrc/link tools/link/light_code_test.cpp -o /tmp/t && /tmp/t
#include "light_code.h"
#include <vector>
#include <string>
#include <stdlib.h>
using namespace lightcode;
static std::string gen(int d){ static const char*A[]={"x","t","i","n","bass","beat","m","0.3","7","-2","old(1)","band(i)","q"}; if(d<=0||rand()%4==0) return A[rand()%13]; static const char*O[]={"+","-","*","/","%","<",">","<=",">=","==","!=","&&","||"}; switch(rand()%6){case 0:return "("+gen(d-1)+O[rand()%13]+gen(d-1)+")";case 1:return gen(d-1)+" "+O[rand()%13]+" "+gen(d-1);case 2:{static const char*F[]={"sin","cos","abs","floor","fract","sqrt","exp","noise","rand","band","old"};return std::string(F[rand()%11])+"("+gen(d-1)+")";}case 3:{static const char*F[]={"pow","min","max","step","mod"};return std::string(F[rand()%5])+"("+gen(d-1)+","+gen(d-1)+")";}case 4:{static const char*F[]={"clamp","mix","smooth"};return std::string(F[rand()%3])+"("+gen(d-1)+","+gen(d-1)+","+gen(d-1)+")";}default:return "("+gen(d-1)+" ? "+gen(d-1)+" : "+gen(d-1)+")";} }
int main() {
  static Program P; static float o[144*3], b[32]; for (float &x : b) x = .5f; Music a; a.level=.5f; a.bass=.8f; a.beat=1; a.bands=b; int bad=0;
  auto rgb=[&](const char *s,float r,float g,float bl,int led=0,float t=1){ if(!P.compile(s)){printf("NO %s: %s\n",s,P.error());bad++;return;} P.run(t,.02f,15,a,o); float*q=o+led*3; if(fabsf(q[0]-r)>.01f||fabsf(q[1]-g)>.01f||fabsf(q[2]-bl)>.01f){printf("BAD %s: %.3f %.3f %.3f\n",s,q[0],q[1],q[2]);bad++;} };
  rgb("r=1+2*3-6.5; g=2-1-1; b=8/4/4",.5f,0,.5f); rgb("led: r = x; g = (i % 4) / 4; b = i == 14 ? 1 : 0",1,.5f,1,14); rgb("h=1/3; s=1; v=0.5",0,.5f,0);
  rgb("r = bass; g = band(3); b = -1 + 2*1 > 0 && !0",.8f,.5f,1); rgb("r=clamp(5,0,.3);g=mix(0,1,.25);b=smooth(0,1,.5)",.3f,.25f,.5f); rgb("r = 1/0; g = sqrt(-1); b = pow(-1,2)",0,0,0);
  rgb("frame: a = a + 0.25;\nled: r = a # note\n g = 0; b = 0",.25f,0,0); P.run(1,.02f,15,a,o); if(fabsf(o[0]-.5f)>.01f){puts("BAD persist");bad++;}
  rgb("m = i == 0 ? 1 : old(-1); r = m",1,0,0); P.run(1,.02f,15,a,o); if(o[3]<.99f||o[6]>.01f){puts("BAD old");bad++;}
  const char*no[]={"","r=","r=foo","x=1;r=1","q=1","r=sin","r=sin(1,2)","r=(1","r=1 g=2","frame: a=1","frame: r=1; led: r=1","r=1;led:r=1;led:r=1","while(1)","r=1?2","r=1e9999x","sin=1;r=1","r=\"a\"","frame: a=i; led: r=1"};
  for(auto s:no) if(P.compile(s)){printf("TOOK %s\n",s);bad++;} else printf("%-24s %s\n",s,P.error());
  std::string deep="r=";for(int i=0;i<300;i++)deep+="(";if(P.compile(deep.c_str()))bad++; deep="r=";for(int i=0;i<300;i++)deep+="-";deep+="1";if(P.compile(deep.c_str()))bad++; deep="r=1";for(int i=0;i<440;i++)deep+="+1";if(P.compile(deep.c_str()))bad++;
  deep="r="; for(int i=0;i<30;i++)deep+="1+("; deep+="1";for(int i=0;i<30;i++)deep+=")"; if(P.compile(deep.c_str()))bad++;
  srand(1); const char*w[]={"r","g","b","h","v","m","x","i","t","=","=","=","+","-","*","/","%","(",")","(",")",",","?",":","<","&&","!","1","0.5","sin","noise","old","band","mix","pow","frame:","led:",";",";","\n","a","q","bass"};
  int ok=0; for(int k=0;k<400000;k++){std::string s;int n=rand()%24;for(int j=0;j<n;j++){s+=w[rand()%43];s+=" ";} if(P.compile(s.c_str())){ok++;for(int f=0;f<3;f++){P.run(f*7.f,.02f,1+rand()%144,a,o);} for(float v:std::vector<float>(o,o+3))if(!(v>=0&&v<=1))bad++;}}
  int good=0; for(int k=0;k<60000;k++){ std::string s="q = "+gen(1).replace(0,0,"")+"\n"; s="q=0.2;m="+gen(3)+";r="+gen(3)+"\ng="+gen(2)+";b="+gen(2); if(P.compile(s.c_str())){good++; for(int f=0;f<4;f++)P.run(f*999.f,.02f,1+rand()%144,a,o); for(int j=0;j<3;j++)if(!(o[j]>=0&&o[j]<=1))bad++;} else if(!strstr(P.error(),"длин")&&!strstr(P.error(),"сложн")){printf("NO %s: %s\n",s.c_str(),P.error());bad++;} }
  printf("grammar %d of 60000\n",good); if(good<50000)bad++;
  printf("fuzz compiled %d, size %zu, bad %d\n",ok,sizeof(Program),bad); return bad; }

// Checks the orbit against the rhythm triangle of Jacoby et al. (2024): a ball placed at the point of a
// rhythm (s1, s2, s3) inside the inner triangle (every proportion >= 0.15) must play corners A, B, C
// separated by s1, s2, s3 (in that order). Returns non-zero on failure.
#include "TriEngine.h"
#include <cstdio>
#include <cmath>
using namespace tri;
int main(){
  int bad=0;
  const int R[][3]={{1,1,1},{1,1,2},{1,2,3},{1,3,2},{2,2,3},{3,3,2},{7,2,3},{2,1,1}};
  for(auto& r:R){
    double s=r[0]+r[1]+r[2]; double q[3]={r[0]/s,r[1]/s,r[2]/s};
    // Jacoby point inside inner triangle -> plugin barycentric b = (q-0.15)/0.55
    double b[3]; for(int i=0;i<3;++i) b[i]=(q[i]-0.15)/0.55;
    bool inside=b[0]>=0&&b[1]>=0&&b[2]>=0;
    V2 P{(float)(b[0]*TA.x+b[1]*TB.x+b[2]*TC.x),(float)(b[0]*TA.z+b[1]*TB.z+b[2]*TC.z)};
    auto g=TriEngine::geometryFor(P);
    // find onsets by scanning the phase
    int last=-1; double on[3]={0,0,0};
    for(int k=0;k<200000;++k){double ph=k/200000.0; int sg=TriEngine::segmentAt(g,ph,nullptr); if(sg!=last){ if(sg>=0&&sg<3) on[sg]=ph; last=sg;}}
    double ioi[3]={on[1]-on[0],on[2]-on[1],1-on[2]+on[0]};
    double err=0; for(int i=0;i<3;++i) err=std::fmax(err,std::fabs(ioi[i]-q[i]));
    printf("%d:%d:%d inner=%d played %.4f %.4f %.4f  maxerr %.5f\n",r[0],r[1],r[2],inside,ioi[0]*s,ioi[1]*s,ioi[2]*s,err);
    if(inside && err>1e-3) ++bad;
  }
  // Orbit geometry (TD construction): H, I, J lie on lines through the ball parallel to BC, CA, AB,
  // and the segments H->B, I->C, J->A end at the corners.
  const V2 pts[]={{0,40},{-50,60},{30,10},{0,-60},{60,65},{-5,30}};
  for(auto P:pts){
    auto g=TriEngine::geometryFor(keepInside(P));
    auto par=[&](V2 X,V2 s0,V2 s1){ double dx=X.x-g.P.x,dz=X.z-g.P.z,sx=s1.x-s0.x,sz=s1.z-s0.z; return std::fabs(dx*sz-dz*sx)/std::hypot(sx,sz); };
    double e=std::fmax(par(g.H,TB,TC),std::fmax(par(g.I,TC,TA),par(g.J,TA,TB)));
    double ce=std::fmax(std::hypot(g.end[0].x-TB.x,g.end[0].z-TB.z),std::fmax(std::hypot(g.end[1].x-TC.x,g.end[1].z-TC.z),std::hypot(g.end[2].x-TA.x,g.end[2].z-TA.z)));
    printf("P(%.0f,%.0f) parallel err %.5f corner err %.5f\n",g.P.x,g.P.z,e,ce);
    if(e>1e-3||ce>1e-4) ++bad;
  }
  printf("bad=%d\n",bad); return bad;
}

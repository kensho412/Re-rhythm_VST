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
  printf("bad=%d\n",bad); return bad;
}

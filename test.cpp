#include "Filter.h"
#include <cassert>
int main(){
for(double sr:{44100.,48000.,96000.})
for(int t=0;t<=6;t++)for(double q:{0.15,0.707,24.})for(double gain:{-18.,18.}){
Filter f; Memory m;
f.set(t,1000,gain,q,sr);
std::complex<double> sum{};
for(int i=0;i<sr;i++) sum+=m.tick(i==0,f)*std::polar(1.,-2*3.141592653589793*1000*i/sr);
assert(std::abs(std::abs(sum)-f.magnitude(std::tan(3.141592653589793*1000/sr)))<1e-6);
if(t==1)assert(std::abs(20*log10(abs(sum))-gain)<1e-6);
}}

#pragma once
#include <cmath>
#include <algorithm>
#include <complex>

struct Filter {
    double g=0, k=1, dry=1, bp=0, lp=0, norm=1;
    void set(int type,double hz,double db,double q,double sr){
        g=std::tan(3.141592653589793*std::min(hz/sr,0.49));
        k=1/q;
        double a=std::pow(10.,db/40.);
        dry=1; bp=lp=0;
        switch(type){
            case 1: k/=a; bp=k*(a*a-1); break;
            case 2: g/=std::sqrt(a); bp=k*(a-1); lp=a*a-1; break;
            case 3: g*=std::sqrt(a); dry=a*a; bp=k*(a-dry); lp=1-dry; break;
            case 4: bp=-k; lp=-1; break;
            case 5: dry=0; lp=1; break;
            case 6: bp=-k; break;
        }
        norm=1/(1+g*(g+k));
    }
    double magnitude(double w) const {
        std::complex<double> s(0,w/g);
        return std::abs(dry+(bp*s+lp)/(s*s+k*s+1.));
    }
};
struct Memory {
    double x=0,y=0;
    double tick(double in,const Filter& f){
        double b=(x+f.g*(in-y))*f.norm;
        double l=y+f.g*b;
        x=2*b-x; y=2*l-y;
        return f.dry*in+f.bp*b+f.lp*l;
    }
};

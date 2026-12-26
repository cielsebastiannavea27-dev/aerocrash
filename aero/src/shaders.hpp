#pragma once
namespace ac {
inline const char* FRAGMENT = R"(#version 450 core
in vec3 P,N; in vec2 T; out vec4 o; uniform sampler2D s; uniform int flat2d, dusk; uniform vec3 cam; uniform int burn; uniform int ticks; uniform int biome; uniform int liv; uniform mat4 lightM; uniform vec3 shift; uniform sampler2DShadow shadowMap; uniform sampler2D fontTex;
const vec3 L = normalize(vec3(.4,.55,.3));
vec3 haze(){ return dusk==1 ? vec3(.72,.48,.4) : vec3(.55,.66,.79); }
float hash(vec3 p){ // integer hash: no stripes at large coordinates
    uvec3 q=uvec3(ivec3(floor(p)))*uvec3(1597334673u,3812015801u,2798796415u);
    uint n=(q.x^q.y^q.z)*1597334673u; return float(n)*(1./4294967295.);
}
float noise(vec3 x){
    vec3 i=floor(x), f=fract(x); f=f*f*(3.-2.*f);
    return mix(mix(mix(hash(i),hash(i+vec3(1,0,0)),f.x), mix(hash(i+vec3(0,1,0)),hash(i+vec3(1,1,0)),f.x),f.y),
               mix(mix(hash(i+vec3(0,0,1)),hash(i+vec3(1,0,1)),f.x), mix(hash(i+vec3(0,1,1)),hash(i+vec3(1,1,1)),f.x),f.y),f.z);
}
float fbm(vec3 p){ float a=.5, r=0.; for(int i=0;i<5;i++){ r+=a*noise(p); p=p*2.03+7.1; a*=.5; } return r; }
vec3 sky(vec3 d){
    float h=max(d.y,0.), sun=max(dot(d,L),0.);
    vec3 zen=dusk==1?vec3(.12,.15,.36):vec3(.07,.23,.60), mid=dusk==1?vec3(.55,.34,.45):vec3(.27,.50,.82);
    vec3 c=mix(haze(), mid, smoothstep(0.,.22,h)); c=mix(c, zen, smoothstep(.12,.85,h));
    vec3 warm=dusk==1?vec3(1.,.48,.2):vec3(1.,.86,.62);
    c+=warm*(pow(sun,6.)*.14+pow(sun,48.)*.22+pow(sun,500.)*.6)+warm*pow(1.-h,8.)*pow(sun,3.)*.25;
    return c+vec3(1.,.96,.86)*smoothstep(.99955,.99985,sun)*3.;
}
float density(vec3 p){
    float h=(p.y-1500.)/800.;
    if(h<0.||h>1.) return 0.;
    return clamp((fbm(p*.0017)-.52)*5.,0.,1.) * smoothstep(0.,.15,h) * smoothstep(1.,.4,h);
}
vec3 clouds(vec3 c, vec3 rd){ // ray march the layer between 1500 and 2300 m
    if(abs(rd.y)<.012) return c;
    float a=(1500.-cam.y)/rd.y, b=(2300.-cam.y)/rd.y, t0=max(min(a,b),0.), t1=min(max(a,b),t0+4000.);
    if(t1<=t0||t0>30000.) return c;
    float step=(t1-t0)/56., t=t0+step*hash(vec3(gl_FragCoord.xy,1.))*.9, trans=1.; vec3 col=vec3(0);
    for(int i=0;i<56&&trans>.03;i++,t+=step){
        vec3 p=cam+rd*t; float d=density(p);
        if(d<=0.) continue;
        float light=exp(-density(p+L*90.)*1.7-density(p+L*260.)*1.6), al=1.-exp(-d*step*.012);
        vec3 lit=mix(vec3(.45,.5,.62), dusk==1?vec3(1.,.66,.45):vec3(1.,.97,.93), light);
        lit+=vec3(1.,.82,.6)*pow(max(dot(rd,L),0.),8.)*light*.55; lit*=.86+.28*clamp((p.y-1500.)/800.,0.,1.);
        col+=trans*al*lit; trans*=1.-al;
    }
    return mix(c, c*trans+col, exp(-t0*.00007));
}
vec3 air(vec3 c){ // aerial perspective: thicker low down, glowing toward the sun
    float dist=length(P), low=exp(-max(cam.y+P.y*.5,0.)/900.);
    float f=1.-exp(-max(dist-90.,0.)*.00034*(.4+low));
    vec3 h=haze()+vec3(.22,.14,.04)*pow(max(dot(P/max(dist,.001),L),0.),6.);
    return mix(c,h,max(f, smoothstep(2500.,7000.,dist)));
}
vec3 finish(vec3 c){ // exposure, ACES filmic curve, display gamma, grade, dither
    c*=1.18;
    c=clamp((c*(2.51*c+.03))/(c*(2.43*c+.59)+.14),0.,1.);
    c=pow(c,vec3(1./2.2));
    c=mix(vec3(dot(c,vec3(.299,.587,.114))),c,.93);
    c*=mix(vec3(.96,.99,1.04),vec3(1.04,1.01,.96),smoothstep(.15,.8,dot(c,vec3(.33)))); // cool shadows, warm light
    c=mix(c,c*c*(3.-2.*c),.18);
    return air(c)+(hash(vec3(gl_FragCoord.xy,9.))-.5)/255.;
}
vec3 sunlight(){ return dusk==1 ? vec3(1.7,1.0,.65) : vec3(1.55,1.42,1.22); }
float sunlit(){ // soft 5x5 shadow-map lookup
    vec4 q=lightM*vec4(P+shift,1); vec3 c=q.xyz*.5+.5;
    if(any(lessThan(c,vec3(.002)))||any(greaterThan(c,vec3(.998)))) return 1.;
    float r=0.; for(int x=-2;x<=2;x++) for(int y=-2;y<=2;y++) r+=texture(shadowMap, vec3(c.xy+vec2(x,y)/3072., c.z-.0012));
    return r/25.;
}
void main(){
    if(T.y>1.5&&flat2d==5){ o=vec4(N, texture(fontTex, vec2(T.x, T.y-2.)).r); return; }
    if(flat2d==9){ // ray march one turbulent volume
        float r=T.x, kind=floor(T.y/1000.), rest=T.y-kind*1000., dens=floor(rest)/99., heat=clamp((fract(rest)-.02)/.9,0.,1.);
        vec3 rd=normalize(P), C=N; float b=dot(C,rd), h2=r*r-(dot(C,C)-b*b);
        if(h2<0.) discard;
        float h=sqrt(h2), t0=max(b-h,.1), t1=b+h; if(t1<=t0) discard;
        float ds=(t1-t0)/26., t=t0+ds*(.35+.3*hash(vec3(gl_FragCoord.xy,3.))), A=0., clock=float(ticks)*.001;
        vec3 acc=vec3(0), rise=vec3(1.2, heat>.2?8.:2.5, .4)*clock;
        for(int i=0;i<26&&A<.97;i++,t+=ds){
            vec3 q=rd*t, flow=(q+cam-rise)*.23;
            float edge=1.-length(q-C)/r; if(edge<=0.) continue;
            float warp=noise(flow*.6+11.);
            float n=noise(flow+warp*1.7)*.55+noise(flow*2.2+warp)*.3+noise(flow*4.9)*.15;
            float d=clamp(edge*1.5+(n-.53)*3.2,0.,1.)*dens;
            if(d<=0.) continue;
            float al=1.-exp(-d*ds*.6);
            float shadow=clamp((edge-dot(q-C,L)/r*.9)*.9+(noise(flow+L*.5+warp*1.7)-.5)*2.,0.,1.);
            float lit=exp(-shadow*1.9);
            vec3 col=kind<.5 ? mix(vec3(.006,.005,.005), vec3(.2,.18,.165), lit) : kind<1.5 ? mix(vec3(.09,.065,.04), vec3(.55,.43,.28), lit) : mix(vec3(.45,.5,.58), vec3(1.), lit);
            float temp=heat*clamp(edge*1.05+(n-.52)*5.,0.,1.);
            vec3 flame=vec3(.75,.085,.004)*smoothstep(.08,.35,temp)+vec3(.55,.3,.02)*smoothstep(.4,.7,temp)+vec3(.45,.42,.2)*smoothstep(.72,.98,temp);
            col=mix(col, flame, smoothstep(.1,.36,temp));
            col+=vec3(.5,.12,.01)*heat*(1.-lit)*.5; // fire lighting the smoke from inside
            acc+=(1.-A)*al*col; A+=(1.-A)*al;
        }
        if(A<.004) discard;
        o=vec4(finish(acc/A)*A, A); return;
    }
    if(flat2d==8){ if(texture(s,T).a<.4) discard; o=vec4(0); return; }
    if(flat2d==5){o=vec4(N,T.x);return;}
    if(flat2d==1){o=vec4(texture(s,T).rgb,1);return;}
    if(flat2d==2){o=vec4(mix(N*(.55+.45*sunlit()), haze(), smoothstep(700.,7000.,length(P))),T.x);return;}
    if(flat2d==3){o=vec4(0,0,0,.4);return;}
    if(flat2d==4){vec3 d=normalize(N); o=vec4(clouds(sky(d),d),1);return;}
    if(flat2d==6){ // terrain: grass, fields, rock, runway paint and torn soil (T.x)
        vec3 w=P+cam, n=normalize(N); float big=fbm(vec3(w.xz*.006,0)), fine=fbm(vec3(w.xz*.35,3)), grit=noise(vec3(w.xz*6.,2));
        // muted, photographic ground: mottled meadow at three scales
        float mid=fbm(vec3(w.xz*.045,21));
        vec3 g=mix(vec3(.052,.078,.028), vec3(.118,.128,.052), smoothstep(.3,.72,big));
        g=mix(g, vec3(.17,.145,.075), smoothstep(.55,.8,mid)*.6); g*=.86+.28*mid;
        if(abs(w.z)>320.){ // countryside: skewed irregular fields, hedgerows, furrows and woods
            vec2 q=mat2(.92,.39,-.39,.92)*w.xz+90.*vec2(fbm(vec3(w.xz*.004,31)),fbm(vec3(w.xz*.004,37)));
            float row=floor(q.y/170.), col=floor(q.x/230.+hash(vec3(row,3,1)));
            vec2 f=vec2(fract(q.x/230.+hash(vec3(row,3,1)))*230., fract(q.y/170.)*170.);
            float k=hash(vec3(col,row,5)), edge=min(min(f.x,230.-f.x),min(f.y,170.-f.y));
            vec3 crop=k<.2?vec3(.2,.165,.075):k<.4?vec3(.055,.095,.028):k<.55?vec3(.115,.082,.048):k<.7?vec3(.1,.135,.04):k<.85?vec3(.25,.215,.115):vec3(.075,.105,.038);
            crop*=(.88+.24*mid)*(1.+.09*sin((k<.5?q.x:q.y)*1.4)*(1.-smoothstep(120.,500.,length(P))));
            g=mix(crop, vec3(.022,.04,.016), 1.-smoothstep(2.,6.,edge));
            float wood=smoothstep(.56,.62,fbm(vec3(w.xz*.0028,41)));
            float crown=noise(vec3(w.xz*.13,43))*.65+noise(vec3(w.xz*.4,44))*.35;
            g=mix(g, mix(vec3(.008,.018,.008),vec3(.05,.082,.028),crown), wood);
            float lane=abs(fbm(vec3(w.xz*.0017,51))-.5);
            g=mix(g, vec3(.2,.19,.165), (1.-smoothstep(.0022,.005,lane))*(1.-wood));
        }
        if(dusk==1) g=mix(vec3(.3,.17,.075), vec3(.46,.3,.14), big);
        g=mix(g, vec3(.16,.14,.12), smoothstep(.97,.85,n.y)); // rock on slopes
        float lum=dot(g,vec3(.33));
        if(biome==4) g=vec3(.52,.57,.66)+lum*1.3+.08*(big-.5); // snow keeps the field pattern faintly
        if(biome==5) g=mix(g, vec3(lum*2.1,lum*1.05,lum*.3), smoothstep(.35,.65,fbm(vec3(w.xz*.01,61))));
        if(biome==7) g=mix(vec3(.3,.11,.045),vec3(.5,.26,.12),big)*(.75+lum*2.5);
        if(w.x>-300.&&w.x<2700.&&abs(w.z)<22.5){
            g=vec3(.045)*(.7+.6*grit)*(.85+.3*fine);
            bool paint=abs(abs(w.z)-21.)<.45 || (abs(w.z)<.45&&mod(w.x+230.,60.)<30.) || (w.x>-290.&&w.x<-260.&&mod(w.z+18.,4.)<1.8&&abs(w.z)<18.) || (w.x>300.&&w.x<345.&&abs(abs(w.z)-9.)<3.);
            if(paint) g=vec3(.6)*(.8+.3*grit);
            float tyre=(1.-smoothstep(1.2,3.2,abs(abs(w.z)-4.5)))*smoothstep(-150.,0.,w.x)*(1.-smoothstep(250.,520.,w.x));
            g=mix(g, vec3(.012), tyre*(.45+.4*noise(vec3(w.x*.05,w.z*2.,8.))));
            g*=1.-.25*smoothstep(.72,.8,noise(vec3(w.x*.04,w.z*.5,11.))); // patched tarmac
        }
        else if(abs(w.z)<110.) g*=mod(floor(w.z/6.),2.)<1.?1.12:.9;
        float near=1.-smoothstep(40.,260.,length(P)), bx=noise(vec3(w.xz*1.7,5.)), bz=noise(vec3(w.xz*1.7,17.));
        if(!(w.x>-300.&&w.x<2700.&&abs(w.z)<22.5)) n=normalize(n+vec3(bx-.5,0,bz-.5)*.45*near);
        g=mix(g, mix(vec3(.035,.022,.012), vec3(.19,.11,.055), fbm(vec3(w.xz*.9,4))), T.x);
        float shade=1.-.25*smoothstep(.55,.75,fbm(vec3(w.xz*.0012,1)));
        shade*=sunlit();
        vec3 V0=normalize(-P), lit=g*(.65+.5*fine+.2*grit)*(vec3(.28,.36,.54)+sunlight()*max(dot(n,L),0.)*shade);
        bool road=w.x>-300.&&w.x<2700.&&abs(w.z)<22.5;
        float graze=pow(1.-max(dot(n,V0),0.),5.);
        if(road) lit+=sunlight()*pow(max(dot(n,normalize(L+V0)),0.),40.)*.05*shade+vec3(.2,.3,.45)*graze*.08;
        o=vec4(finish(lit*1.05),1); return;
    }
    vec4 tx=texture(s,T); vec3 a=pow(tx.rgb,vec3(2.2)), n=normalize(N), V=normalize(-P);
 if(liv>0){ // recolour paintwork; dark windows and tyres stay as they are
  vec3 base[5]=vec3[5](vec3(.02,.09,.35), vec3(.55,.02,.02), vec3(.01,.22,.12), vec3(.85,.55,.08), vec3(.025,.025,.03));
  vec3 trim[5]=vec3[5](vec3(.8,.62,.1), vec3(.85,.85,.85), vec3(.8,.82,.7), vec3(.05,.05,.3), vec3(.9,.3,.02));
  float hi=max(a.r,max(a.g,a.b)), lo=min(a.r,min(a.g,a.b));
  if(hi-lo>.08 && hi>.08) a=trim[liv-1]*(.5+hi);
  else if(lo>.35) a=base[liv-1]*(.55+hi*.6);
 }
 if(burn>0){float b=float(burn)*.01, k=hash(vec3(floor(T*90.),3.))*.45+hash(vec3(floor(T*14.),7.))*.55;
  if(k<(b-.55)*.8) discard;
  a=mix(a,vec3(.008,.006,.005),clamp(b*1.9-k,0.,.97));
  if(k<(b-.55)*.8+.025&&b>.55) a=vec3(1.4,.3,.02);}
    if(flat2d==7){ // foliage and bark
        float al=clamp(tx.a*1.6,0.,1.); if(al<.4) discard;
        float d=max(dot(n,L),0.)*sunlit();
        vec3 wp=P+cam; a*=mix(vec3(.55,.66,.5),vec3(1.05,1.0,.7),noise(wp*.45))*.9;
        if(biome==5&&tx.g>tx.r) a=vec3(a.g*1.9,a.g*mix(.35,1.1,noise(wp*.08)),a.g*.12);
        if(biome==4&&tx.g>tx.r) a=mix(a,vec3(.8,.85,.92),smoothstep(.35,.7,noise(wp*.7)));
        float through=pow(max(dot(normalize(P),L),0.),4.)*sunlit();
        o=vec4(finish(a*(vec3(.2,.27,.36)+sunlight()*(d*.85+.12+through*.7))),al); return;
    }
    if(dot(n,V)<0.) n=-n;
    vec3 wp=P+cam; float pane=0.;
    if(abs(n.y)<.01&&(abs(n.x)>.999||abs(n.z)>.999)&&wp.y>5.&&min(a.r,min(a.g,a.b))>.2){ // glazing on large upright walls
        vec2 cell=vec2(abs(n.x)>.5?wp.z:wp.x, wp.y)/vec2(2.6,3.2); vec2 f=fract(cell);
        pane=step(.14,f.x)*step(f.x,.86)*step(.28,f.y)*step(f.y,.82);
        a=mix(a, mix(vec3(.02,.04,.07),vec3(.09,.14,.2),hash(vec3(floor(cell),2.))), pane);
    }
    float d=max(dot(n,L),0.)*sunlit(), nv=max(dot(n,V),.001), gloss=abs(n.y)>.999?0.:1.;
    vec3 H=normalize(L+V); float nh=max(dot(n,H),0.), mx=max(a.r,max(a.g,a.b)), mn=min(a.r,min(a.g,a.b));
    float metal=(1.-smoothstep(.02,.1,mx-mn))*smoothstep(.05,.14,mx)*(1.-smoothstep(.42,.62,mx)); // bare grey alloy
    float rough=mix(.19,.3,metal), r2=rough*rough*rough*rough;
    float den=nh*nh*(r2-1.)+1., D=r2/(3.14159*den*den);
    float F=.04+.96*pow(1.-max(dot(V,H),0.),5.);
    float spec=min(D*F/(4.*max(nv,.1)),6.);
    vec3 amb=mix(vec3(.11,.09,.06), vec3(.25,.36,.60), n.y*.5+.5)*(.72+.28*smoothstep(0.,3.5,wp.y));
    float grime=.92+.16*noise((P+cam)*.9);
    vec3 c=a*grime*(amb+sunlight()*d);
    vec3 R=reflect(-V,n);
    vec3 env=R.y>0.?pow(sky(R),vec3(2.2)):mix(vec3(.06,.08,.035),pow(haze(),vec3(2.2)),exp(R.y*9.));
    float fr=.04+.6*pow(1.-nv,5.)+pane*.3;
    c=mix(c, env, fr*gloss)+sunlight()*spec*d*gloss;
    c=mix(c, env*(a*2.+.25)+sunlight()*spec*d*4., metal*.55*gloss);
    c+=vec3(.25,.35,.55)*pow(1.-nv,3.)*.08*gloss;
    o=vec4(finish(c),1);
})";
}

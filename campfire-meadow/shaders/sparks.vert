#version 430 core
uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform vec2 resolution,projection,clipRange;
uniform float clockTime;
out float life,brightness;
float rand(float k){return fract(sin(k*73.763+1.76)*43758.54);}
void main(){
    float id=float(gl_VertexID),dur=mix(.8,3.8,rand(id+.2));
    float cycle=clockTime/dur+rand(id+8.),age=fract(cycle),seed=id+19.*floor(cycle);
    float a=6.283*rand(seed+.65),r=.55*sqrt(rand(seed+10.));
    vec3 p=vec3(r*cos(a),.34,r*sin(a));
    p.y+=age*dur*(1.08+.54*rand(seed+2.));
    p.x+=.075*p.y*p.y+.13*p.y*sin(age*7.+a)+.20*age*cos(a);
    p.z+=.20*p.y*sin(age*5.+a);
    vec3 d=p-eye;float z=dot(d,frontAxis);
    gl_Position=vec4(dot(d,rightAxis)*projection.x,dot(d,upAxis)*projection.y,
        ((clipRange.y+clipRange.x)*z-2.*clipRange.y*clipRange.x)/(clipRange.y-clipRange.x),z);
    gl_PointSize=clamp(resolution.y*.012*(.45+rand(id+7.))/max(.6,z),1.,6.);
    brightness=.4+1.7*rand(seed+3.);
    life=smoothstep(0.,.1,age)*(1.-smoothstep(.60,1.,age));
}

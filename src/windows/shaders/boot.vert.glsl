#version 460
layout(location=0) out vec2 tc;
void main(){vec2 p=gl_VertexID==0?vec2(-1,-1):gl_VertexID==1?vec2(3,-1):vec2(-1,3);tc=vec2(.5*p.x+.5,.5-.5*p.y);gl_Position=vec4(p,0,1);}

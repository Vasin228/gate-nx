// Asset-free native test of the checked-in desktop presentation shaders.
// Run with the repository root as the current directory; no game installation required.
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include "../src/windows/wgl_proc.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

struct Fixture {
    HINSTANCE app=GetModuleHandleW(nullptr); HWND window=nullptr; HDC dc=nullptr; HGLRC rc=nullptr;
    ~Fixture(){ if(rc){wglMakeCurrent(nullptr,nullptr);wglDeleteContext(rc);} if(dc)ReleaseDC(window,dc);if(window)DestroyWindow(window);UnregisterClassW(L"GateNxBootBlitSmoke",app); }
    void open(){
        WNDCLASSW cls{};cls.hInstance=app;cls.lpszClassName=L"GateNxBootBlitSmoke";cls.lpfnWndProc=DefWindowProcW;cls.style=CS_OWNDC;
        if(!RegisterClassW(&cls))throw std::runtime_error("RegisterClassW");
        window=CreateWindowExW(0,cls.lpszClassName,L"",WS_POPUP,0,0,32,32,nullptr,nullptr,app,nullptr);
        if(!window||!(dc=GetDC(window)))throw std::runtime_error("CreateWindow/GetDC");
        PIXELFORMATDESCRIPTOR pf{};pf.nSize=sizeof(pf);pf.nVersion=1;pf.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;pf.iPixelType=PFD_TYPE_RGBA;pf.cColorBits=32;pf.cAlphaBits=8;pf.iLayerType=PFD_MAIN_PLANE;
        int n=ChoosePixelFormat(dc,&pf);if(!n||!SetPixelFormat(dc,n,&pf))throw std::runtime_error("pixel format");
        rc=wglCreateContext(dc);if(!rc||!wglMakeCurrent(dc,rc))throw std::runtime_error("WGL context");
    }
};
static std::string source(const char* path){std::ifstream f(path,std::ios::binary);if(!f)throw std::runtime_error(path);return {std::istreambuf_iterator<char>(f),{}};}
#define ENTRY(name,type) const auto name=gate::wgl::require<PFNGL##type##PROC>("gl"#name)
int main(){
    try{
        Fixture win;win.open();
        ENTRY(CreateShader,CREATESHADER);ENTRY(ShaderSource,SHADERSOURCE);ENTRY(CompileShader,COMPILESHADER);ENTRY(GetShaderiv,GETSHADERIV);ENTRY(GetShaderInfoLog,GETSHADERINFOLOG);
        ENTRY(CreateProgram,CREATEPROGRAM);ENTRY(AttachShader,ATTACHSHADER);ENTRY(LinkProgram,LINKPROGRAM);ENTRY(GetProgramiv,GETPROGRAMIV);ENTRY(GetProgramInfoLog,GETPROGRAMINFOLOG);ENTRY(UseProgram,USEPROGRAM);
        ENTRY(GenVertexArrays,GENVERTEXARRAYS);ENTRY(BindVertexArray,BINDVERTEXARRAY);
        auto compile=[&](GLenum type,const char* path){auto code=source(path);auto sh=CreateShader(type);auto str=code.c_str();ShaderSource(sh,1,&str,nullptr);CompileShader(sh);int ok=0;GetShaderiv(sh,GL_COMPILE_STATUS,&ok);if(!ok){char buf[2048]{};GetShaderInfoLog(sh,sizeof buf,nullptr,buf);throw std::runtime_error(std::string(path)+": "+buf);}return sh;};
        auto p=CreateProgram();AttachShader(p,compile(GL_VERTEX_SHADER,"src/windows/shaders/boot.vert.glsl"));AttachShader(p,compile(GL_FRAGMENT_SHADER,"src/windows/shaders/boot.frag.glsl"));LinkProgram(p);int ok=0;GetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){char b[2048]{};GetProgramInfoLog(p,sizeof b,nullptr,b);throw std::runtime_error(b);}UseProgram(p);
        // Input rows are top-down, as in a decoded bitmap; alpha is deliberately variable.
        const std::array<unsigned char,16> input={255,0,0,4,0,255,0,64,0,0,255,128,255,239,0,224};
        GLuint t=0,v=0;glGenTextures(1,&t);glBindTexture(GL_TEXTURE_2D,t);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,2,2,0,GL_RGBA,GL_UNSIGNED_BYTE,input.data());
        GenVertexArrays(1,&v);BindVertexArray(v);glViewport(0,0,32,32);glDisable(GL_DITHER);glReadBuffer(GL_BACK);glDrawBuffer(GL_BACK);glClearColor(.3f,.3f,.3f,1);glClear(GL_COLOR_BUFFER_BIT);glDrawArrays(GL_TRIANGLES,0,3);glFinish();
        for(int i=0;i<4;i++){ std::array<unsigned char,4> sample{};glReadPixels(i%2?24:8,i/2?8:24,1,1,GL_RGBA,GL_UNSIGNED_BYTE,sample.data());for(int c=0;c<4;c++){int want=c==3?255:input[4*i+c];if(std::abs(int(sample[c])-want)>1)throw std::runtime_error("unexpected synthetic quadrant "+std::to_string(i)+" channel "+std::to_string(c));}}
        if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GL error");
        std::cout<<"boot blit PASS: 4/4 synthetic framebuffer quadrants, opaque alpha; "<<glGetString(GL_RENDERER)<<" / "<<glGetString(GL_VERSION)<<"\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<"boot blit FAIL: "<<e.what()<<"\n";return 1;}
}

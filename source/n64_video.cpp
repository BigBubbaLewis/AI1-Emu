// SPDX-License-Identifier: MIT
#include "n64_video.h"
#include "core_status.h"
#include <algorithm>
#include <cmath>
#ifdef __ANDROID__
// OpenGL ES has no BGRA uploads: the status and menu surface is kept in RGBA byte order there.
#define STATUS_FORMAT SDL_PIXELFORMAT_ABGR8888
#define STATUS_UPLOAD GL_RGBA
#else
#define STATUS_FORMAT SDL_PIXELFORMAT_ARGB8888
#define STATUS_UPLOAD GL_BGRA
#endif
namespace {
#ifdef __ANDROID__
void bindBuffer(GLenum target,GLuint buffer){glBindBuffer(target,buffer);}
#else
#ifndef APIENTRY
#define APIENTRY
#endif
void bindBuffer(GLenum target,GLuint buffer){using Fn=void(APIENTRY*)(GLenum,GLuint);static Fn f=reinterpret_cast<Fn>(SDL_GL_GetProcAddress("glBindBuffer"));if(f)f(target,buffer);}
#endif
// The emulator's renderer may leave pixel-transfer state changed (Azahar leaves a row length set),
// which garbles AI1 Emu's menu uploads and screen grabs. This sets the defaults and puts them back.
struct PixelTransfer{
 bool pack;GLint row=0,skipPixels=0,skipRows=0,align=4,buffer=0;
 explicit PixelTransfer(bool pack_):pack(pack_){
  glGetIntegerv(pack?GL_PACK_ROW_LENGTH:GL_UNPACK_ROW_LENGTH,&row);glGetIntegerv(pack?GL_PACK_SKIP_PIXELS:GL_UNPACK_SKIP_PIXELS,&skipPixels);glGetIntegerv(pack?GL_PACK_SKIP_ROWS:GL_UNPACK_SKIP_ROWS,&skipRows);
  glGetIntegerv(pack?GL_PACK_ALIGNMENT:GL_UNPACK_ALIGNMENT,&align);glGetIntegerv(pack?GL_PIXEL_PACK_BUFFER_BINDING:GL_PIXEL_UNPACK_BUFFER_BINDING,&buffer);
  set(0,0,0,4);if(buffer)bindBuffer(pack?GL_PIXEL_PACK_BUFFER:GL_PIXEL_UNPACK_BUFFER,0);
 }
 void set(GLint r,GLint sp,GLint sr,GLint a){glPixelStorei(pack?GL_PACK_ROW_LENGTH:GL_UNPACK_ROW_LENGTH,r);glPixelStorei(pack?GL_PACK_SKIP_PIXELS:GL_UNPACK_SKIP_PIXELS,sp);glPixelStorei(pack?GL_PACK_SKIP_ROWS:GL_UNPACK_SKIP_ROWS,sr);glPixelStorei(pack?GL_PACK_ALIGNMENT:GL_UNPACK_ALIGNMENT,a);}
 ~PixelTransfer(){set(row,skipPixels,skipRows,align);if(buffer)bindBuffer(pack?GL_PIXEL_PACK_BUFFER:GL_PIXEL_UNPACK_BUFFER,GLuint(buffer));}
};
}
bool N64Video::open(bool coreProfile,std::string& error){
#ifdef __ANDROID__
 (void)coreProfile;
 SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
 SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
#else
 SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,coreProfile?SDL_GL_CONTEXT_PROFILE_CORE:SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
#ifdef AI1_3DS
 SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,4);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3); // Azahar's OpenGL renderer
#else
 SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3);
#endif
#endif
 SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE,8);
 window=SDL_CreateWindow(title.c_str(),SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,1280,720,SDL_WINDOW_OPENGL|SDL_WINDOW_SHOWN
#ifndef __SWITCH__
  |SDL_WINDOW_RESIZABLE
#endif
  );
 if(!window||(context=SDL_GL_CreateContext(window))==nullptr){error=SDL_GetError();close();return false;}
 SDL_GL_MakeCurrent(window,context);SDL_GL_SetSwapInterval(0);
#define LOAD(name) name=reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name));if(!name){error="Missing OpenGL function gl" #name;close();return false;}
 LOAD(GenFramebuffers);LOAD(BindFramebuffer);LOAD(DeleteFramebuffers);LOAD(CheckFramebufferStatus);LOAD(FramebufferTexture2D);LOAD(GenRenderbuffers);LOAD(BindRenderbuffer);LOAD(RenderbufferStorage);LOAD(FramebufferRenderbuffer);LOAD(DeleteRenderbuffers);LOAD(BlitFramebuffer);
#undef LOAD
 GenFramebuffers(1,&fbo);BindFramebuffer(GL_FRAMEBUFFER,fbo);
 glGenTextures(1,&color);glBindTexture(GL_TEXTURE_2D,color);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
 GenRenderbuffers(1,&depth);BindRenderbuffer(GL_RENDERBUFFER,depth);RenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH24_STENCIL8,width,height);FramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,depth);
 if(CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){error="Game framebuffer is incomplete";close();return false;}
 statusSurface=SDL_CreateRGBSurfaceWithFormat(0,1280,720,32,STATUS_FORMAT);if(statusSurface)statusRenderer=SDL_CreateSoftwareRenderer(statusSurface);
 if(!statusRenderer){error=SDL_GetError();close();return false;}glBindTexture(GL_TEXTURE_2D,0);BindRenderbuffer(GL_RENDERBUFFER,0);return true;
}
bool N64Video::present(unsigned w,unsigned h,bool bottomLeft,float aspect){
 if(!context||!w||!h||w>width||h>height)return false;
 GLint read=0,draw=0;GLfloat clear[4];GLboolean mask[4];glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);glGetBooleanv(GL_COLOR_WRITEMASK,mask);bool scissor=glIsEnabled(GL_SCISSOR_TEST);
 BindFramebuffer(GL_READ_FRAMEBUFFER,fbo);BindFramebuffer(GL_DRAW_FRAMEBUFFER,0);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
 int screenW=1280,screenH=720;SDL_GL_GetDrawableSize(window,&screenW,&screenH);if(!(aspect>0))aspect=float(w)/h;
 int outW=std::min(screenW,int(screenH*aspect)),outH=std::min(screenH,int(outW/aspect)),x=(screenW-outW)/2,y=(screenH-outH)/2;
 if(stretch&&!(w==1280&&h==720)){outW=screenW;outH=screenH;x=y=0;}
 {lastW=w;lastH=h;lastBottomLeft=bottomLeft;viewX=float(x)/screenW;viewY=float(screenH-y-outH)/screenH;viewW=float(outW)/screenW;viewH=float(outH)/screenH;}
 BlitFramebuffer(0,bottomLeft?0:int(h),int(w),bottomLeft?int(h):0,x,y,x+outW,y+outH,GL_COLOR_BUFFER_BIT,GL_NEAREST);
 if(cornerFbo&&cornerArea.w>0){ // speed overlay (menus and messages are shown by showMenu instead)
  float s=screenH/720.f;int left=int(cornerArea.x*s),top=screenH-int(cornerArea.y*s);
  BindFramebuffer(GL_READ_FRAMEBUFFER,cornerFbo); // the texture's first row is the box's top row
  BlitFramebuffer(0,0,cornerArea.w,cornerArea.h,left,top,left+int(cornerArea.w*s),top-int(cornerArea.h*s),GL_COLOR_BUFFER_BIT,GL_LINEAR);
 }
#ifdef __ANDROID__
 if(touchShown)drawTouch(screenW,screenH); // menus draw their own
#endif
 BindFramebuffer(GL_READ_FRAMEBUFFER,read);BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);glClearColor(clear[0],clear[1],clear[2],clear[3]);glColorMask(mask[0],mask[1],mask[2],mask[3]);if(scissor)glEnable(GL_SCISSOR_TEST);
 SDL_GL_SwapWindow(window);return true;
}
// Menus and messages get their own texture. Writing them into the game's framebuffer left the
// menu in the game picture (grabbed again, upside down, as the next menu's background), and
// leaving the texture binding changed broke the emulator's state cache (Azahar drew nothing once
// the menu closed). Every binding touched here is put back.
bool N64Video::uploadMenu(){
 if(!context||!statusSurface)return false;
 GLint read=0,draw=0,texture=0;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
 if(!menuTexture){
  glGenTextures(1,&menuTexture);glBindTexture(GL_TEXTURE_2D,menuTexture);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1280,720,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  GenFramebuffers(1,&menuFbo);BindFramebuffer(GL_FRAMEBUFFER,menuFbo);FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,menuTexture,0);
  bool ok=CheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
  BindFramebuffer(GL_READ_FRAMEBUFFER,read);BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
  if(!ok){DeleteFramebuffers(1,&menuFbo);glDeleteTextures(1,&menuTexture);menuFbo=menuTexture=0;glBindTexture(GL_TEXTURE_2D,texture);return false;}
 }
 {PixelTransfer unpack(false);glBindTexture(GL_TEXTURE_2D,menuTexture);glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1280,720,STATUS_UPLOAD,GL_UNSIGNED_BYTE,statusSurface->pixels);}
 glBindTexture(GL_TEXTURE_2D,texture);return true;
}
void N64Video::showMenu(){
 if(!uploadMenu())return;
 GLint read=0,draw=0;GLfloat clear[4];GLboolean mask[4];glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);glGetBooleanv(GL_COLOR_WRITEMASK,mask);bool scissor=glIsEnabled(GL_SCISSOR_TEST);
 BindFramebuffer(GL_READ_FRAMEBUFFER,menuFbo);BindFramebuffer(GL_DRAW_FRAMEBUFFER,0);glDisable(GL_SCISSOR_TEST);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
 int screenW=1280,screenH=720;SDL_GL_GetDrawableSize(window,&screenW,&screenH);
 int outW=std::min(screenW,screenH*16/9),outH=std::min(screenH,outW*9/16),x=(screenW-outW)/2,y=(screenH-outH)/2;
 // Whole-number sizes stay sharp; any other size is smoothed rather than given uneven pixels.
 bool exact=outW%1280==0&&outH%720==0;
 BlitFramebuffer(0,720,1280,0,x,y,x+outW,y+outH,GL_COLOR_BUFFER_BIT,exact?GL_NEAREST:GL_LINEAR); // the texture's first row is the top
 BindFramebuffer(GL_READ_FRAMEBUFFER,read);BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);glClearColor(clear[0],clear[1],clear[2],clear[3]);glColorMask(mask[0],mask[1],mask[2],mask[3]);if(scissor)glEnable(GL_SCISSOR_TEST);
 SDL_GL_SwapWindow(window);
}
void N64Video::status(const char* message){if(!statusRenderer)return;coreStatus(statusRenderer,message);showMenu();}
void N64Video::showOverlay(){if(!statusRenderer)return;showMenu();}
void N64Video::corner(const SDL_Rect& area){
 if(!context||!statusSurface)return;
 cornerArea=SDL_Rect{0,0,0,0};
 if(area.w<=0||area.h<=0||area.x<0||area.y<0||area.x+area.w>1280||area.y+area.h>720)return;
 SDL_Rect a{area.x,area.y,std::min(area.w,512),std::min(area.h,256)};
 GLint read=0,draw=0,texture=0;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
 if(!cornerTexture){
  glGenTextures(1,&cornerTexture);glBindTexture(GL_TEXTURE_2D,cornerTexture);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,512,256,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  GenFramebuffers(1,&cornerFbo);BindFramebuffer(GL_FRAMEBUFFER,cornerFbo);FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,cornerTexture,0);
  bool ok=CheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
  BindFramebuffer(GL_READ_FRAMEBUFFER,read);BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
  if(!ok){DeleteFramebuffers(1,&cornerFbo);glDeleteTextures(1,&cornerTexture);cornerFbo=cornerTexture=0;glBindTexture(GL_TEXTURE_2D,texture);return;}
 }
 PixelTransfer unpack(false);
 glBindTexture(GL_TEXTURE_2D,cornerTexture);glPixelStorei(GL_UNPACK_ALIGNMENT,4);glPixelStorei(GL_UNPACK_ROW_LENGTH,statusSurface->pitch/4);
 const Uint8* first=static_cast<const Uint8*>(statusSurface->pixels)+a.y*statusSurface->pitch+a.x*4;
 glTexSubImage2D(GL_TEXTURE_2D,0,0,0,a.w,a.h,STATUS_UPLOAD,GL_UNSIGNED_BYTE,first);
 glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glBindTexture(GL_TEXTURE_2D,texture);
 cornerArea=a;
}
#ifdef __ANDROID__
// A full-screen triangle that blends the touch layer (premultiplied alpha, as SDL's software
// renderer leaves it on a transparent surface) over the game. Every piece of GL state it
// touches is put back, because the emulator's renderer keeps its own state cache.
static GLuint compile(GLenum type,const char* source){GLuint s=glCreateShader(type);glShaderSource(s,1,&source,nullptr);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){glDeleteShader(s);return 0;}return s;}
void N64Video::touchLayer(bool show){
 if(!context||!statusSurface)return;
 touchShown=false;
 if(!show)return;
 GLint texture=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
 if(!touchProgram){
  GLuint vs=compile(GL_VERTEX_SHADER,"#version 300 es\nout vec2 uv;\nvoid main(){vec2 p=vec2(gl_VertexID==1?3.0:-1.0,gl_VertexID==2?3.0:-1.0);uv=vec2((p.x+1.0)*0.5,1.0-(p.y+1.0)*0.5);gl_Position=vec4(p,0.0,1.0);}\n");
  GLuint fs=compile(GL_FRAGMENT_SHADER,"#version 300 es\nprecision mediump float;\nin vec2 uv;\nuniform sampler2D layer;\nout vec4 color;\nvoid main(){color=texture(layer,uv);}\n");
  if(!vs||!fs){if(vs)glDeleteShader(vs);if(fs)glDeleteShader(fs);return;}
  GLuint program=glCreateProgram();glAttachShader(program,vs);glAttachShader(program,fs);glLinkProgram(program);glDeleteShader(vs);glDeleteShader(fs);
  GLint ok=0;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok){glDeleteProgram(program);return;}
  touchProgram=program;glGenVertexArrays(1,&touchVao);
  glGenTextures(1,&touchTexture);glBindTexture(GL_TEXTURE_2D,touchTexture);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1280,720,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 }
 PixelTransfer unpack(false);
 glBindTexture(GL_TEXTURE_2D,touchTexture);glPixelStorei(GL_UNPACK_ALIGNMENT,4);glPixelStorei(GL_UNPACK_ROW_LENGTH,statusSurface->pitch/4);
 glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1280,720,GL_RGBA,GL_UNSIGNED_BYTE,statusSurface->pixels);
 glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glBindTexture(GL_TEXTURE_2D,texture);
 touchShown=true;
}
void N64Video::drawTouch(int screenW,int screenH){
 GLint program=0,vao=0,active=0,texture=0,sampler=0,viewport[4]={0,0,0,0},srcRgb=0,dstRgb=0,srcA=0,dstA=0,eqRgb=0,eqA=0;
 GLboolean blend=glIsEnabled(GL_BLEND),depthTest=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),stencil=glIsEnabled(GL_STENCIL_TEST);
 glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ACTIVE_TEXTURE,&active);glGetIntegerv(GL_VIEWPORT,viewport);
 glGetIntegerv(GL_BLEND_SRC_RGB,&srcRgb);glGetIntegerv(GL_BLEND_DST_RGB,&dstRgb);glGetIntegerv(GL_BLEND_SRC_ALPHA,&srcA);glGetIntegerv(GL_BLEND_DST_ALPHA,&dstA);glGetIntegerv(GL_BLEND_EQUATION_RGB,&eqRgb);glGetIntegerv(GL_BLEND_EQUATION_ALPHA,&eqA);
 glActiveTexture(GL_TEXTURE0);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(GL_SAMPLER_BINDING,&sampler);
 glUseProgram(touchProgram);glBindVertexArray(touchVao);glBindTexture(GL_TEXTURE_2D,touchTexture);glBindSampler(0,0);
 glViewport(0,0,screenW,screenH);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_STENCIL_TEST);
 glEnable(GL_BLEND);glBlendEquation(GL_FUNC_ADD);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
 glDrawArrays(GL_TRIANGLES,0,3);
 glBlendEquationSeparate(GLenum(eqRgb),GLenum(eqA));glBlendFuncSeparate(GLenum(srcRgb),GLenum(dstRgb),GLenum(srcA),GLenum(dstA));if(!blend)glDisable(GL_BLEND);
 if(depthTest)glEnable(GL_DEPTH_TEST);if(cull)glEnable(GL_CULL_FACE);if(stencil)glEnable(GL_STENCIL_TEST);
 glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glBindSampler(0,GLuint(sampler));glBindTexture(GL_TEXTURE_2D,GLuint(texture));glActiveTexture(GLenum(active));
 glBindVertexArray(GLuint(vao));glUseProgram(GLuint(program));
}
#endif
bool N64Video::grab(std::vector<Uint32>& argb,int& w,int& h){
 if(!context||!lastW||!lastH)return false;w=int(lastW);h=int(lastH);std::vector<Uint32> rgba(size_t(w)*h);
 GLint read=0;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);BindFramebuffer(GL_READ_FRAMEBUFFER,fbo);{PixelTransfer pack(true);glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());}BindFramebuffer(GL_READ_FRAMEBUFFER,read);
 argb.resize(rgba.size());
 for(int y=0;y<h;++y){int src=lastBottomLeft?h-1-y:y;for(int x=0;x<w;++x){Uint32 p=rgba[size_t(src)*w+x];Uint32 r=p&0xff,g=(p>>8)&0xff,b=(p>>16)&0xff;argb[size_t(y)*w+x]=0xff000000u|(r<<16)|(g<<8)|b;}}
 return true;
}
void N64Video::close(){
 if(context){if(depth&&DeleteRenderbuffers)DeleteRenderbuffers(1,&depth);if(color)glDeleteTextures(1,&color);if(fbo&&DeleteFramebuffers)DeleteFramebuffers(1,&fbo);if(cornerTexture)glDeleteTextures(1,&cornerTexture);if(cornerFbo&&DeleteFramebuffers)DeleteFramebuffers(1,&cornerFbo);if(menuTexture)glDeleteTextures(1,&menuTexture);if(menuFbo&&DeleteFramebuffers)DeleteFramebuffers(1,&menuFbo);
#ifdef __ANDROID__
  if(touchTexture)glDeleteTextures(1,&touchTexture);if(touchVao)glDeleteVertexArrays(1,&touchVao);if(touchProgram)glDeleteProgram(touchProgram);touchTexture=touchVao=touchProgram=0;touchShown=false;
#endif
 }
 fbo=color=depth=cornerFbo=cornerTexture=menuFbo=menuTexture=0;cornerArea=SDL_Rect{0,0,0,0};if(statusRenderer)SDL_DestroyRenderer(statusRenderer);if(statusSurface)SDL_FreeSurface(statusSurface);statusRenderer=nullptr;statusSurface=nullptr;
 if(context)SDL_GL_DeleteContext(context);context=nullptr;if(window)SDL_DestroyWindow(window);window=nullptr;
}

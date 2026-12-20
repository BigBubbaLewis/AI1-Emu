// SPDX-License-Identifier: MIT
#pragma once
#include <SDL.h>
#ifdef __ANDROID__
#include <GLES3/gl3.h> // Android has OpenGL ES 3; the same calls and function pointer types
#else
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>
#endif
#include <string>
#include <vector>
class N64Video {
public:
 bool open(bool coreProfile,std::string& error);
 void close();
 bool present(unsigned width,unsigned height,bool bottomLeft=true,float aspect=4.f/3.f);
 void status(const char* message);
 // In-game menu support: draw with overlayRenderer(), then showOverlay() puts it on screen.
 SDL_Renderer* overlayRenderer()const{return statusRenderer;}
 SDL_Surface* overlaySurface()const{return statusSurface;}
 void showOverlay();
 // Speed overlay: copies this part of the overlay surface (at most 512x256) onto the top-left
 // of every game frame from now on; an empty rectangle stops it.
 void corner(const SDL_Rect& area);
#ifdef __ANDROID__
 // On-screen buttons (touch_pad.h): the caller clears the overlay surface to transparent and
 // draws them; touchLayer(true) then keeps that picture over every game frame, false hides it.
 void touchLayer(bool show);
#endif
 // Copies the last presented game picture (for save-state pictures and the menu background).
 bool grab(std::vector<Uint32>& argb,int& w,int& h);
 bool stretch=false;
 // Where the last game picture was drawn, as 0..1 of the window from its top-left corner
 // (for touch screens inside the picture: the 3DS bottom screen).
 float viewX=0,viewY=0,viewW=1,viewH=1;
 std::string title="AI1 Emu - Nintendo 64";
 uintptr_t framebuffer()const{return fbo;}
 static void (*procedure(const char* name))(){return reinterpret_cast<void(*)()>(SDL_GL_GetProcAddress(name));}
 const char* version()const{return reinterpret_cast<const char*>(glGetString(GL_VERSION));}
private:
#ifdef AI1_3DS
 // The 3DS core's large-screen layout (big top screen, small touch screen) is 1920 x 960 at 1x.
 static constexpr int width=1920,height=960;
#else
 static constexpr int width=1280,height=960;
#endif
 SDL_Window* window=nullptr;SDL_GLContext context=nullptr;
 SDL_Surface* statusSurface=nullptr;SDL_Renderer* statusRenderer=nullptr;
 GLuint fbo=0,color=0,depth=0,cornerFbo=0,cornerTexture=0,menuFbo=0,menuTexture=0;
 bool uploadMenu();void showMenu();SDL_Rect cornerArea{0,0,0,0};
 unsigned lastW=0,lastH=0;bool lastBottomLeft=true;
 PFNGLGENFRAMEBUFFERSPROC GenFramebuffers=nullptr;PFNGLBINDFRAMEBUFFERPROC BindFramebuffer=nullptr;
 PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers=nullptr;PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus=nullptr;
 PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D=nullptr;PFNGLGENRENDERBUFFERSPROC GenRenderbuffers=nullptr;
 PFNGLBINDRENDERBUFFERPROC BindRenderbuffer=nullptr;PFNGLRENDERBUFFERSTORAGEPROC RenderbufferStorage=nullptr;
 PFNGLFRAMEBUFFERRENDERBUFFERPROC FramebufferRenderbuffer=nullptr;PFNGLDELETERENDERBUFFERSPROC DeleteRenderbuffers=nullptr;
 PFNGLBLITFRAMEBUFFERPROC BlitFramebuffer=nullptr;
#ifdef __ANDROID__
 GLuint touchTexture=0,touchProgram=0,touchVao=0;bool touchShown=false;
 void drawTouch(int screenW,int screenH);
#endif
};

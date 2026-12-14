#include "platform_library.h"
#include "dual_screen.h"
#include <filesystem>
#include <fstream>
#include <cassert>
#include <iostream>
#include <iterator>
namespace fs=std::filesystem;
int main(){assert(detectPlatform("test.GBA")==Platform::GBA);assert(detectPlatform("x.gb")==Platform::GB);assert(detectPlatform("x.gbc")==Platform::GBC);assert(detectPlatform("x.nes")==Platform::NES);assert(detectPlatform("x.sfc")==Platform::SNES);assert(detectPlatform("x.smd")==Platform::Genesis);assert(detectPlatform("x.sms")==Platform::MasterSystem);assert(detectPlatform("x.gg")==Platform::GameGear);assert(detectPlatform("x.nds")==Platform::DS);assert(detectPlatform("roms/dsi/x.nds")==Platform::DSi);assert(detectPlatform("Mario.Z64")==Platform::N64);assert(detectPlatform("Zelda.v64")==Platform::N64);assert(detectPlatform("Mario.n64")==Platform::N64);
#ifdef __SWITCH__
 assert(platforms().size()==14);
#else
 assert(platforms().size()==19); // PC adds PSP, GameCube, Wii, PS2 and Wii U
#endif
 assert(int(Platform::DSi)==9);assert(int(Platform::N64)==10);assert(int(Platform::N3DS)==11);assert(detectPlatform("Pokemon Y.3ds")==Platform::N3DS);assert(detectPlatform("Game.CCI")==Platform::N3DS);assert(detectPlatform("Game.cxi")==Platform::N3DS);assert(detectPlatform("Game.zcci")==Platform::N3DS);assert(detectPlatform("Game.ZCXI")==Platform::N3DS);assert(detectPlatform("Game.cia")==Platform::Unknown);assert(needsFullMemory(Platform::N3DS)&&!needsFullMemory(Platform::GBA));assert(gameSavePrefix("build/platform-fixture/","build/platform-fixture/roms/n64/same.z64").find("saves/n64/")!=std::string::npos);assert(detectPlatform("x.3ds")==Platform::N3DS);assert(detectPlatform("x.zip")==Platform::Unknown);assert(detectPlatform("x.bin")==Platform::Unknown);
 fs::create_directories("build/platform-fixture/roms/nes");fs::create_directories("build/platform-fixture/roms/snes");std::ofstream("build/platform-fixture/roms/nes/same.nes");std::ofstream("build/platform-fixture/roms/snes/same.sfc");auto all=scanLibrary("build/platform-fixture/");assert(all.size()==2);assert(filterLibrary(all,4).size()==1);assert(filterLibrary(all,5).size()==1);assert(gameSavePrefix("build/platform-fixture/",all[0])!=gameSavePrefix("build/platform-fixture/",all[1]));
 for(int layout=0;layout<3;++layout){auto screen=dualScreenLayout(layout);float x=0,y=0;assert(bottomScreenPoint(screen.bottom,screen.bottom.x+screen.bottom.w/2,screen.bottom.y+screen.bottom.h/2,x,y));assert(std::abs(x-128)<1&&std::abs(y-96)<1);assert(!bottomScreenPoint(screen.bottom,-1,-1,x,y));}
 fs::create_directories("build/platform-fixture/saves");std::ofstream("build/platform-fixture/saves/legacy.gba.sav");assert(gameSavePrefix("build/platform-fixture/","build/platform-fixture/roms/legacy.gba")=="build/platform-fixture/saves/legacy.gba");assert(gameSavePrefix("build/platform-fixture/","build/platform-fixture/roms/nested/legacy.gba")!="build/platform-fixture/saves/legacy.gba");
 {std::filesystem::create_directories("build/dekopon-fixture/config");std::ofstream("build/dekopon-fixture/config/config.ini")<<"[Switch]\r\nroms_dir = sdmc:/games/3ds/\r\nroms_dir_2 =\r\n";auto folders=dekoponRomFolders("build/dekopon-fixture/");assert(folders.size()==2&&folders[0]=="build/dekopon-fixture/roms/"&&folders[1]=="sdmc:/games/3ds/");assert(dekoponRomFolders("build/no-dekopon/").size()==1);}
#ifndef __SWITCH__
 // PC consoles: disc headers decide where they can, folders otherwise.
 {auto disc=[](const std::string& path,long at,const std::string& bytes,long size=0x9000){fs::create_directories(fs::path(path).parent_path());std::ofstream f(path,std::ios::binary);std::string data(size_t(size),'\0');data.replace(size_t(at),bytes.size(),bytes);f<<data;};
  const std::string d="build/platform-fixture/pc/";
  disc(d+"umd/Game.iso",0x8008,"PSP GAME");assert(detectPlatform(d+"umd/Game.iso")==Platform::PSP);
  disc(d+"any/Cube.iso",0x1C,"\xC2\x33\x9F\x3D");assert(detectPlatform(d+"any/Cube.iso")==Platform::GameCube);
  disc(d+"any/Wii.iso",0x18,"\x5D\x1C\x9E\xA3");assert(detectPlatform(d+"any/Wii.iso")==Platform::Wii);
  disc(d+"any/Cube.rvz",0x48,std::string("\0\0\0\x01",4),0x100);assert(detectPlatform(d+"any/Cube.rvz")==Platform::GameCube);
  disc(d+"any/Wii.rvz",0x48,std::string("\0\0\0\x02",4),0x100);assert(detectPlatform(d+"any/Wii.rvz")==Platform::Wii);
  disc(d+"ps2/Game.iso",0x8008,"PLAYSTATION");disc(d+"ps1/Game.iso",0x8008,"PLAYSTATION");assert(detectPlatform(d+"ps1/Game.iso")==Platform::PS1);assert(detectPlatform(d+"ps2/Game.iso")==Platform::PS2);
  assert(detectPlatform("x.gcz")==Platform::GameCube&&detectPlatform("x.wbfs")==Platform::Wii);
  assert(detectPlatform("roms/psp/EBOOT.PBP")==Platform::PSP&&detectPlatform("roms/ps1/EBOOT.PBP")==Platform::PS1);
  assert(detectPlatform("roms/ps2/x.cso")==Platform::PS2&&detectPlatform("roms/psp/x.cso")==Platform::PSP);
  assert(detectPlatform("roms/wii/x.ciso")==Platform::Wii&&detectPlatform("roms/gc/x.ciso")==Platform::GameCube);
  assert(detectPlatform("x.wua")==Platform::WiiU&&detectPlatform("x.WUD")==Platform::WiiU&&detectPlatform("x.wux")==Platform::WiiU);
  assert(detectPlatform("roms/wiiu/Game/code/U-King.rpx")==Platform::WiiU);}
#endif
 std::cout<<"PASS: platform detection, filters, save isolation, Dekopon 3DS folders and all DS touch layouts\n";
}

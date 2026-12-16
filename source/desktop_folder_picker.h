#pragma once
// Desktop only: the system's folder picker, for "Add a game folder" in Settings > Library.
// Windows uses the standard folder dialog (modal to the AI1 Emu window). Linux asks zenity
// or kdialog on a background thread so the window keeps drawing; poll() collects the answer.
// Android uses the system folder picker (MainActivity.pickFolder), also from a background thread.
#include <SDL.h>
#include <atomic>
#include <string>
#include <thread>

#ifdef _WIN32
#include <SDL_syswm.h>
#include <windows.h>
#include <shobjidl.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
extern char** environ;
#endif
#ifdef __ANDROID__
#include "android_glue.h"
#endif

namespace desktop {

class FolderPicker {
public:
 enum class Result { None, Picked, Cancelled, Unavailable };

 // Closing AI1 Emu closes a picker that is still open.
 ~FolderPicker() {
#if defined(__ANDROID__)
  child = -1; // ends the wait for the system picker
#elif !defined(_WIN32)
  pid_t open = child.load();
  if (open > 0) kill(open, SIGTERM);
#endif
  if (worker.joinable()) worker.join();
 }

 bool busy() const { return running; }

 // Opens the picker. On Windows this returns after the dialog closes; call poll() either way.
 void open(SDL_Window* window, const char* title) {
  if (running) return;
#ifdef _WIN32
  finished = pickWindows(window, title, picked);
#else
  (void)window;
  if (worker.joinable()) worker.join();
  running = true;
  std::string heading = title;
  worker = std::thread([this, heading] { std::string path; Result r = pickLinux(heading, path, child); picked = path; finished = r; running = false; });
#endif
 }

 // The answer once the picker has closed, then None until it is opened again.
 Result poll(std::string& folder) {
  if (running) return Result::None;
  Result r = finished; finished = Result::None;
  if (r == Result::Picked) folder = picked;
  return r;
 }

private:
 std::atomic<bool> running{false};
 std::atomic<Result> finished{Result::None};
 std::string picked;
 std::thread worker;
#ifndef _WIN32
 std::atomic<pid_t> child{0};
#endif

#ifdef _WIN32
 static Result pickWindows(SDL_Window* window, const char* title, std::string& out) {
  HWND owner = nullptr;
  SDL_SysWMinfo info; SDL_VERSION(&info.version);
  if (window && SDL_GetWindowWMInfo(window, &info)) owner = info.info.win.window;
  HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  Result result = Result::Unavailable;
  IFileOpenDialog* dialog = nullptr;
  if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
   DWORD flags = 0;
   dialog->GetOptions(&flags);
   dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
   int n = MultiByteToWideChar(CP_UTF8, 0, title, -1, nullptr, 0);
   std::wstring wide(size_t(n > 0 ? n : 1), L'\0');
   MultiByteToWideChar(CP_UTF8, 0, title, -1, &wide[0], n);
   dialog->SetTitle(wide.c_str());
   result = Result::Cancelled;
   IShellItem* item = nullptr;
   if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))) {
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
     int bytes = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
     if (bytes > 1) { out.assign(size_t(bytes - 1), '\0'); WideCharToMultiByte(CP_UTF8, 0, path, -1, &out[0], bytes, nullptr, nullptr); result = Result::Picked; }
     CoTaskMemFree(path);
    }
    item->Release();
   }
   dialog->Release();
  }
  if (SUCCEEDED(init)) CoUninitialize();
  return result;
 }
#else
 // zenity (GNOME and most desktops) or kdialog (KDE), found on PATH and run without a shell.
 // A non-zero exit means the user cancelled.
 static bool onPath(const char* tool) {
  const char* path = std::getenv("PATH");
  std::string dirs = path ? path : "/usr/bin:/bin";
  size_t start = 0;
  while (start <= dirs.size()) {
   size_t end = dirs.find(':', start); if (end == std::string::npos) end = dirs.size();
   std::string file = dirs.substr(start, end - start) + "/" + tool;
   if (end > start && access(file.c_str(), X_OK) == 0) return true;
   start = end + 1;
  }
  return false;
 }

#ifdef __ANDROID__
 // Android: the system folder picker. MainActivity turns the chosen folder into a file path,
 // which needs "All files access" ("!" without it: Unavailable); "-" means cancelled.
 static Result pickLinux(const std::string&, std::string& out, std::atomic<pid_t>& child) {
  android::callVoid("pickFolder");
  for (;;) {
   if (child.load() < 0) return Result::Cancelled;
   std::string answer = android::callString("takePickedFolder");
   if (answer == "-") return Result::Cancelled;
   if (answer == "!") return Result::Unavailable;
   if (!answer.empty()) { out = answer; return Result::Picked; }
   SDL_Delay(100);
  }
 }
#else
 static Result pickLinux(const std::string& title, std::string& out, std::atomic<pid_t>& child) {
  std::string home = std::getenv("HOME") ? std::getenv("HOME") : "/";
  std::vector<std::string> args;
  if (onPath("zenity")) args = {"zenity", "--file-selection", "--directory", "--title=" + title};
  else if (onPath("kdialog")) args = {"kdialog", "--getexistingdirectory", home, "--title", title};
  else return Result::Unavailable;
  int fds[2];
  if (pipe(fds) != 0) return Result::Unavailable;
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
  posix_spawn_file_actions_addclose(&actions, fds[0]);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  pid_t pid = 0;
  int spawned = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  close(fds[1]);
  if (spawned != 0) { close(fds[0]); return Result::Unavailable; }
  child = pid;
  std::string text; char buffer[1024]; ssize_t got;
  while ((got = read(fds[0], buffer, sizeof buffer)) > 0 || (got < 0 && errno == EINTR)) if (got > 0) text.append(buffer, size_t(got));
  close(fds[0]);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  child = 0;
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
  if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && !text.empty()) { out = text; return Result::Picked; }
  return Result::Cancelled;
 }
#endif
#endif
};

} // namespace desktop

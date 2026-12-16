// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Android: calls into the Java side (android/java/.../MainActivity.java) through JNI.
// The library process asks it where the data folder is, starts games in GameActivity
// (a separate process, like a runner program on PC) and downloads box art over HTTPS.
#pragma once
#ifdef __ANDROID__
#include <SDL.h>
#include <SDL_system.h>
#include <jni.h>
#include <string>
#include <vector>
#include <unistd.h>
#include <cstdlib>

namespace android {
inline JNIEnv* env() { return static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv()); }

// The current activity's class (MainActivity or GameActivity). GetObjectClass works on any
// thread, unlike FindClass, which only sees app classes on Java-created threads.
inline jclass activityClass(JNIEnv* e) {
 jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
 if (!activity) return nullptr;
 jclass c = e->GetObjectClass(activity);
 e->DeleteLocalRef(activity);
 return c;
}

inline std::string toString(JNIEnv* e, jstring s) {
 if (!s) return {};
 const char* chars = e->GetStringUTFChars(s, nullptr);
 std::string out = chars ? chars : "";
 if (chars) e->ReleaseStringUTFChars(s, chars);
 return out;
}

inline void clearException(JNIEnv* e) { if (e->ExceptionCheck()) { e->ExceptionDescribe(); e->ExceptionClear(); } }

// Fonts and game databases (romfs/) are unpacked into the app's files folder, which becomes
// the working folder; the Back button reaches the app instead of closing it.
inline void prepareProcess() {
 if (const char* files = SDL_AndroidGetInternalStoragePath()) chdir(files);
 SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
 SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
 // The motion sensor is not a controller; listing it as one would hide the touch buttons.
 SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
}

// Static String method with no arguments on the activity class.
inline std::string callString(const char* method) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return {};
 jmethodID m = e->GetStaticMethodID(c, method, "()Ljava/lang/String;");
 std::string out;
 if (m) out = toString(e, static_cast<jstring>(e->CallStaticObjectMethod(c, m)));
 clearException(e);
 e->DeleteLocalRef(c);
 return out;
}

// AI1Emu/ on the phone's storage when "All files access" is allowed, else the app's own folder.
inline std::string dataRoot() { return callString("dataRoot"); }

inline bool hasRunner(const std::string& name) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return false;
 jmethodID m = e->GetStaticMethodID(c, "hasRunner", "(Ljava/lang/String;)Z");
 bool ok = false;
 if (m) { jstring s = e->NewStringUTF(name.c_str()); ok = e->CallStaticBooleanMethod(c, m, s); e->DeleteLocalRef(s); }
 clearException(e);
 e->DeleteLocalRef(c);
 return ok;
}

// Starts GameActivity with lib<runner>.so and the runner's usual arguments.
inline bool startGame(const std::string& runner, const std::vector<std::string>& args) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return false;
 jmethodID m = e->GetStaticMethodID(c, "startGame", "(Ljava/lang/String;[Ljava/lang/String;)V");
 if (m) {
  jclass stringClass = e->FindClass("java/lang/String");
  jobjectArray array = e->NewObjectArray(jsize(args.size()), stringClass, nullptr);
  for (size_t i = 0; i < args.size(); ++i) { jstring s = e->NewStringUTF(args[i].c_str()); e->SetObjectArrayElement(array, jsize(i), s); e->DeleteLocalRef(s); }
  jstring r = e->NewStringUTF(runner.c_str());
  e->CallStaticVoidMethod(c, m, r, array);
  e->DeleteLocalRef(r); e->DeleteLocalRef(array); e->DeleteLocalRef(stringClass);
 }
 bool ok = m && !e->ExceptionCheck();
 clearException(e);
 e->DeleteLocalRef(c);
 return ok;
}

inline bool gameRunning() {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return false;
 jmethodID m = e->GetStaticMethodID(c, "isGameRunning", "()Z");
 bool running = m && e->CallStaticBooleanMethod(c, m);
 clearException(e);
 e->DeleteLocalRef(c);
 return running;
}

// Static void method with one String argument (or none when arg is null).
inline void callVoid(const char* method, const char* arg = nullptr) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return;
 jmethodID m = e->GetStaticMethodID(c, method, arg ? "(Ljava/lang/String;)V" : "()V");
 if (m) {
  if (arg) { jstring s = e->NewStringUTF(arg); e->CallStaticVoidMethod(c, m, s); e->DeleteLocalRef(s); }
  else e->CallStaticVoidMethod(c, m);
 }
 clearException(e);
 e->DeleteLocalRef(c);
}

// Opens a 3DS (kind 0) or GameCube / Wii (kind 1) game in the installed Azahar or Dolphin app.
// Returns "" when it opened, else a message for the player.
inline std::string openInApp(int kind, const std::string& path) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return "Could not open the emulator app";
 jmethodID m = e->GetStaticMethodID(c, "openInApp", "(ILjava/lang/String;)Ljava/lang/String;");
 std::string out = "Could not open the emulator app";
 if (m) { jstring s = e->NewStringUTF(path.c_str()); out = toString(e, static_cast<jstring>(e->CallStaticObjectMethod(c, m, jint(kind), s))); e->DeleteLocalRef(s); }
 clearException(e);
 e->DeleteLocalRef(c);
 return out;
}

// Import save file (game process): opens the system file picker; pickedFile() then returns the
// copy it made ("" until the player has chosen, "-" when they cancelled), once.
inline void pickFile() { callVoid("pickFile"); }
inline std::string pickedFile() { return callString("takePickedFile"); }

// HTTPS GET (no redirects, size-limited): 200 with the body, 404 when not found, 0 on failure.
inline long httpsGet(const std::string& url, std::string& body, size_t limit) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return 0;
 jmethodID m = e->GetStaticMethodID(c, "httpsGet", "(Ljava/lang/String;I)[B");
 long status = 0;
 if (m) {
  jstring u = e->NewStringUTF(url.c_str());
  auto bytes = static_cast<jbyteArray>(e->CallStaticObjectMethod(c, m, u, jint(limit)));
  if (bytes && !e->ExceptionCheck()) {
   jsize n = e->GetArrayLength(bytes);
   body.resize(size_t(n));
   if (n) e->GetByteArrayRegion(bytes, 0, n, reinterpret_cast<jbyte*>(&body[0]));
   status = n ? 200 : 404;
  }
  if (bytes) e->DeleteLocalRef(bytes);
  e->DeleteLocalRef(u);
 }
 clearException(e);
 e->DeleteLocalRef(c);
 return status;
}
// Game shortcut (game process, GameActivity.pinShortcut): asks the launcher to pin one.
// "" when asked, otherwise why it could not.
inline std::string pinShortcut(const std::string& name, const std::string& game, const std::string& icon) {
 JNIEnv* e = env();
 jclass c = activityClass(e);
 if (!c) return "Shortcuts are not available right now";
 jmethodID m = e->GetStaticMethodID(c, "pinShortcut", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
 std::string out = "Shortcuts are not available here";
 if (m) {
  jstring a = e->NewStringUTF(name.c_str()), b = e->NewStringUTF(game.c_str()), d = e->NewStringUTF(icon.c_str());
  out = toString(e, static_cast<jstring>(e->CallStaticObjectMethod(c, m, a, b, d)));
  e->DeleteLocalRef(a); e->DeleteLocalRef(b); e->DeleteLocalRef(d);
 }
 clearException(e);
 e->DeleteLocalRef(c);
 return out;
}
// A game shortcut tapped while the library is already open (MainActivity.onNewIntent).
inline std::string takePendingPlay() { return callString("takePendingPlay"); }

// Settings > Updates (android/java/.../AppUpdate.java). updateAction: "check" when the page
// opens, "press" for the button. updateState: phase (0 idle, 1 checking, 2 newest, 3 available,
// 4 downloading, 5 ready to install, 6 failed), download percent and the message to show.
inline void updateAction(const std::string& what) { callVoid("updateAction", what.c_str()); }
struct UpdateState { int phase = 0, percent = 0; std::string message; };
inline UpdateState updateState() {
 UpdateState s;
 std::string t = callString("updateState");
 size_t a = t.find('\n'), b = a == std::string::npos ? a : t.find('\n', a + 1);
 if (b == std::string::npos) return s;
 s.phase = std::atoi(t.substr(0, a).c_str());
 s.percent = std::atoi(t.substr(a + 1, b - a - 1).c_str());
 s.message = t.substr(b + 1);
 return s;
}
} // namespace android
#endif

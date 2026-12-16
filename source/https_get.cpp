// SPDX-License-Identifier: MIT
#include "https_get.h"
#include "app_version.h"
#if defined(__ANDROID__)
#include "android_glue.h"
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#endif

#if defined(__ANDROID__)
// Android: HttpURLConnection on the Java side (MainActivity.httpsGet, also reachable from the
// game process through GameActivity), HTTPS only, no redirects.
void cancelHttps() {}
bool httpsGet(const std::string& url, std::string& body, long& status, std::string& error, const std::atomic<bool>& stop, size_t limit) {
 if (stop) return false;
 status = android::httpsGet(url, body, long(limit));
 if (!status) { error = "download failed"; return false; }
 return true;
}
#elif defined(_WIN32)
// Windows: WinHTTP (part of Windows, uses the system's certificates and proxy settings).
// HTTPS only, no redirects, 8 s to connect and 30 s per transfer, like the curl version.
namespace {
struct Handle { HINTERNET h = nullptr; ~Handle() { if (h) WinHttpCloseHandle(h); } };
// The request being downloaded. Closing it from another thread makes the blocking
// WinHTTP call return at once, so closing the library never waits for a slow server.
std::atomic<HINTERNET> activeRequest{nullptr};
struct ActiveRequest { ~ActiveRequest() { if (HINTERNET h = activeRequest.exchange(nullptr)) WinHttpCloseHandle(h); } };
}
void cancelHttps() { if (HINTERNET h = activeRequest.exchange(nullptr)) WinHttpCloseHandle(h); }
bool httpsGet(const std::string& url, std::string& body, long& status, std::string& error, const std::atomic<bool>& stop, size_t limit) {
 std::wstring wurl(url.begin(), url.end()); // URLs here are percent-encoded ASCII
 wchar_t host[256] = {}, path[4096] = {};
 URL_COMPONENTS parts{};
 parts.dwStructSize = sizeof parts;
 parts.lpszHostName = host; parts.dwHostNameLength = 255;
 parts.lpszUrlPath = path; parts.dwUrlPathLength = 4095;
 if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) { error = "unsupported URL"; return false; }
 std::string agent = "AI1Emu/" AI1EMU_VERSION;
 Handle session{WinHttpOpen(std::wstring(agent.begin(), agent.end()).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
 if (!session.h) { error = "WinHttpOpen " + std::to_string(GetLastError()); return false; }
 WinHttpSetTimeouts(session.h, 8000, 8000, 30000, 30000);
 Handle connection{WinHttpConnect(session.h, host, parts.nPort, 0)};
 if (!connection.h) { error = "WinHttpConnect " + std::to_string(GetLastError()); return false; }
 HINTERNET req = WinHttpOpenRequest(connection.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
 if (!req) { error = "WinHttpOpenRequest " + std::to_string(GetLastError()); return false; }
 activeRequest = req;
 ActiveRequest closeRequest; // closed here, or earlier by cancelHttps()
 struct { HINTERNET h; } request{req};
 if (stop) return true;
 DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
 WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
 if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) {
  error = "request failed " + std::to_string(GetLastError());
  return false;
 }
 DWORD code = 0, size = sizeof code;
 WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
 status = long(code);
 char buffer[16384];
 for (;;) {
  if (stop) return true;
  DWORD got = 0;
  if (!WinHttpReadData(request.h, buffer, sizeof buffer, &got)) { error = "read failed " + std::to_string(GetLastError()); return false; }
  if (!got) break;
  if (body.size() + got > limit) { error = "response too large"; return false; }
  body.append(buffer, got);
 }
 return true;
}
#else
void cancelHttps() {} // curl's progress callback sees stop and ends the transfer
bool httpsGet(const std::string& url, std::string& body, long& status, std::string& error, const std::atomic<bool>& stop, size_t limit) {
 struct Sink { std::string* data; size_t limit; } sink{&body, limit};
 CURL* curl = curl_easy_init();
 if (!curl) { error = "could not create request"; return false; }
 curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
 curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
 curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
 curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
 curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
 curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
 curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
 curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
 curl_easy_setopt(curl, CURLOPT_USERAGENT, "AI1Emu/" AI1EMU_VERSION);
 curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](char* data, size_t a, size_t b, void* p) -> size_t {
  auto& s = *static_cast<Sink*>(p);
  size_t n = a * b;
  if (s.data->size() + n > s.limit) return 0;
  s.data->append(data, n);
  return n;
 });
 curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
 curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
 curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, +[](void* p, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int { return static_cast<const std::atomic<bool>*>(p)->load() ? 1 : 0; });
 curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &stop);
 CURLcode result = curl_easy_perform(curl);
 curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
 curl_easy_cleanup(curl);
 if (result != CURLE_OK && !stop) { error = std::to_string(int(result)) + " (" + curl_easy_strerror(result) + ")"; return false; }
 return true;
}
#endif

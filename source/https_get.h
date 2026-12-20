// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstddef>
#include <string>
// HTTPS downloads on the PC and Android builds (box art, online cheats): WinHTTP on Windows,
// libcurl on Linux, HttpURLConnection (Java) on Android. HTTPS only, no redirects.
// Returns false on a network failure (error says why); true with the HTTP status otherwise.
// stop ends a transfer early; a body larger than limit fails.
bool httpsGet(const std::string& url, std::string& body, long& status, std::string& error, const std::atomic<bool>& stop, size_t limit);
// For large downloads (PC app updates): followRedirects follows up to 5 redirects to other
// https:// addresses (GitHub serves release files that way), longTransfer drops the 30 s limit
// for the whole transfer (each read still times out), and received counts the bytes so far.
// resumeFrom: asks for the file from this byte on (HTTP Range); a server that honours it answers
// 206 with only the rest, one that ignores it answers 200 with the whole file. received then
// counts from resumeFrom. minBytesPerSec: gives up (error "too slow") when a 10 s stretch
// brings less than this, so the caller can reconnect, often to a faster server; 0 never does.
struct HttpsOptions { bool followRedirects = false; bool longTransfer = false; std::atomic<size_t>* received = nullptr; size_t resumeFrom = 0; size_t minBytesPerSec = 0; };
bool httpsGet(const std::string& url, std::string& body, long& status, std::string& error, const std::atomic<bool>& stop, size_t limit, const HttpsOptions& options);
// Makes a blocking httpsGet on another thread return now (Windows; elsewhere stop is enough).
void cancelHttps();

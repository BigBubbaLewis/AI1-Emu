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
// Makes a blocking httpsGet on another thread return now (Windows; elsewhere stop is enough).
void cancelHttps();

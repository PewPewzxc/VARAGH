#pragma once
#include <string>

namespace UrlUtils {

/**
 * Check if URL uses HTTPS protocol
 */
bool isHttpsUrl(const std::string& url);

/**
 * Prepend http:// if no protocol specified (server will redirect to https if needed)
 */
std::string ensureProtocol(const std::string& url);

/**
 * Extract host with protocol from URL (e.g., "http://example.com" from "http://example.com/path")
 */
std::string extractHost(const std::string& url);

/**
 * Percent-encode raw characters that esp_http_client rejects in a URL.
 */
std::string encodeUnsafeUrlChars(const std::string& url);

/**
 * Build full URL from server URL and path.
 * If path starts with /, it's an absolute path from the host root.
 * Otherwise, it's relative to the server URL.
 */
std::string buildUrl(const std::string& serverUrl, const std::string& path);

/**
 * True when an HTTP Host ("name[:port]") names another site. An IP address, a
 * .local name or a name without dots can only mean the reader. Missing: false.
 */
bool isForeignHost(const char* host);

/**
 * True when an Origin header names a website other than the one at `host`; with
 * a null `host`, other than any local address. Apps and browser extensions send
 * no web origin and are not foreign.
 */
bool isForeignOrigin(const char* origin, const char* host);

}  // namespace UrlUtils

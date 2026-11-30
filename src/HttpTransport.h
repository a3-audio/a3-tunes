// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// One HTTP request, nothing about the separation protocol: the seam the separation client is tested
// through (Plan 13.6 D).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

struct HttpRequest
{
    enum class Method { get, head, post, put, del };

    // A stretch of a local file sent as the body without loading it, so a 32 MiB chunk of a track is
    // read as it goes out.
    struct FileSlice
    {
        std::string path;
        std::int64_t offset = 0;
        std::int64_t length = 0;
    };

    // Inclusive byte positions, as in `Range: bytes=first-last`.
    struct ByteRange
    {
        std::int64_t first = 0;
        std::int64_t last = 0;
    };

    // Where a successful (2xx) body goes instead of memory: written at `offset`, so ranged pieces of
    // one file land in place. Bodies of failed requests (the error JSON) always stay in memory.
    struct FileSink
    {
        std::string path;
        std::int64_t offset = 0;
    };

    Method method = Method::get;
    std::string url;
    HttpHeaders headers;
    std::string body;
    std::optional<FileSlice> bodyFromFile;
    std::optional<ByteRange> range;
    std::optional<FileSink> responseTo;
    // Called while the transfer runs with the bytes moved so far; false stops it at once.
    std::function<bool(std::int64_t sent, std::int64_t received)> keepGoing;
};

enum class TransportError
{
    none,
    connectFailed,   // refused, unreachable, name not resolved: transient
    timedOut,        // connect or whole-request timeout: transient
    connectionLost,  // the connection broke mid-transfer: transient
    tlsFailed,       // certificate not trusted, name mismatch, handshake: permanent
    refusedUrl,      // scheme outside http/https, malformed URL, bad header text: permanent
    redirectRefused, // a redirect the policy does not allow (scheme or count): permanent
    rangeIgnored,    // a Range request answered with anything but 206: permanent
    localFile,       // the body file or the sink could not be read or written: permanent
    aborted,         // keepGoing said stop: neither, the caller asked for it
    internal         // anything else libcurl reports: permanent
};

struct HttpResponse
{
    TransportError error = TransportError::none;
    std::string errorText;      // never contains header values (the token)
    int status = 0;             // 0 when no response arrived
    HttpHeaders headers;        // names in lower case
    std::string body;           // empty when the body went to a FileSink
    std::int64_t bodyBytes = 0; // bytes received, also for a FileSink

    std::optional<std::string> header(const std::string& lowerCaseName) const;
};

enum class HttpOutcome { ok, transient, permanent, aborted };

// The retry decision for a response: 2xx ok; 408, 425, 429 and 5xx transient; other statuses
// (redirects included, they are never followed silently) permanent; transport errors by kind.
HttpOutcome outcomeOf(const HttpResponse& response);
bool isTransient(TransportError error);

class HttpTransport
{
public:
    virtual ~HttpTransport() = default;
    virtual HttpResponse send(const HttpRequest& request) = 0;
};

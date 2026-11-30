// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// HttpTransport on a raw libcurl easy handle. Raw rather than juce::URL because JUCE's curl backend
// gives no access to the handle: no protocol whitelist, no way to pin certificate checks, no
// streamed upload from a file, no abort from inside the transfer (Plan 13.6 D, decision: raw libcurl).
#pragma once

#include "HttpTransport.h"

#include <string>

struct CurlTransportSettings
{
    // Redirects are off by default: the separation API never redirects, and a followed redirect is
    // where a token can travel to a host or a scheme nobody chose.
    enum class Redirects
    {
        never,
        httpsOnly,  // follow up to maxRedirects, only to https:// targets
        httpOrHttps // also plain http targets; for LAN servers and tests
    };

    long connectTimeoutMs = 30000;
    long requestTimeoutMs = 120000; // the whole request, upload and download included
    Redirects redirects = Redirects::never;
    long maxRedirects = 3;
    // Empty: the system's CA store. Set: trust exactly this PEM bundle (a self-hosted server with
    // its own CA). Verification itself can never be turned off.
    std::string caBundlePath;
};

class CurlHttpTransport : public HttpTransport
{
public:
    explicit CurlHttpTransport(CurlTransportSettings settings = {});
    HttpResponse send(const HttpRequest& request) override;

    // The TLS library libcurl was built with, e.g. "OpenSSL/3.6.5"; the package depends on the
    // OpenSSL flavour.
    static std::string tlsBackend();

private:
    CurlTransportSettings settings;
};

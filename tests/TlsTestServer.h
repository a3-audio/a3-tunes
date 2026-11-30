// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A local HTTPS endpoint with a self-signed certificate, for the certificate-check tests: `openssl
// s_server -HTTP` serving raw response files. openssl is a test-time tool here, not a dependency;
// without it the TLS tests skip and say so.
#pragma once

#include <juce_core/juce_core.h>

#include <memory>
#include <string>

class TlsTestServer
{
public:
    // The certificate names exactly `subjectAltName` (e.g. "IP:127.0.0.1,DNS:localhost").
    explicit TlsTestServer(const std::string& subjectAltName);
    ~TlsTestServer();

    static bool opensslAvailable();
    bool running() const { return ready; }
    std::string problem() const { return failure; }

    // Serves `rawResponse` (status line, headers, body, CRLF line ends) at https://127.0.0.1:port/<name>.
    void addResponse(const std::string& name, const std::string& rawResponse);
    std::string url(const std::string& name) const;
    std::string certificatePath() const;

private:
    bool runToEnd(const juce::StringArray& command);
    bool waitUntilListening();

    juce::File folder;
    std::unique_ptr<juce::ChildProcess> server;
    int port = 0;
    bool ready = false;
    std::string failure;
};

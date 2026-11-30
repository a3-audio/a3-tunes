// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A tiny HTTP/1.1 server on 127.0.0.1 (ephemeral port) for the transport tests: answers from a
// script, records every request. One connection at a time, closed after each answer.
#pragma once

#include "HttpTransport.h"

#include <juce_core/juce_core.h>

#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct RecordedRequest
{
    std::string method;
    std::string target;
    HttpHeaders headers; // names in lower case
    std::string body;

    std::optional<std::string> header(const std::string& lowerCaseName) const;
};

struct ScriptedResponse
{
    int status = 200;
    HttpHeaders headers;
    std::string body;
    // Serve `body` as the whole resource: a `Range: bytes=a-b` request gets 206 and that slice.
    bool honourRange = false;
    int stallBeforeHeadersMs = 0;
    // Send this many body bytes, then wait stallMs before the rest (or before closing).
    std::size_t stallAfterBodyBytes = std::string::npos;
    int stallMs = 0;
};

class FakeSeparationServer : private juce::Thread
{
public:
    FakeSeparationServer();
    ~FakeSeparationServer() override;

    int port() const { return listenerPort; }
    std::string url(const std::string& path, const std::string& host = "127.0.0.1") const;

    // Answers in order; once the queue is empty every request gets 404.
    void enqueue(ScriptedResponse response);
    std::vector<RecordedRequest> requests() const;

private:
    void run() override;
    void serve(juce::StreamingSocket& connection);
    bool readRequest(juce::StreamingSocket& connection, RecordedRequest& request);
    void answer(juce::StreamingSocket& connection, const RecordedRequest& request, ScriptedResponse response);
    bool pause(int ms);

    juce::StreamingSocket listener;
    int listenerPort = 0;
    mutable std::mutex lock;
    std::deque<ScriptedResponse> script;
    std::vector<RecordedRequest> recorded;
};

// A port nothing listens on: bound once to find it, then closed again.
int unusedLocalPort();

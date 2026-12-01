// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FakeSeparationServer.h"

#include <algorithm>
#include <cctype>

namespace
{
constexpr int readWaitMs = 5000;

std::string lowerCase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char) std::tolower(c); });
    return text;
}

std::string trimmed(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::optional<std::string> findHeader(const HttpHeaders& headers, const std::string& lowerCaseName)
{
    for (const auto& [name, value] : headers)
        if (name == lowerCaseName)
            return value;
    return std::nullopt;
}

bool sendAll(juce::StreamingSocket& connection, const std::string& data)
{
    std::size_t sent = 0;
    while (sent < data.size())
    {
        const int written = connection.write(data.data() + sent, (int) (data.size() - sent));
        if (written <= 0)
            return false;
        sent += (std::size_t) written;
    }
    return true;
}

std::string reasonFor(int status)
{
    switch (status)
    {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 202: return "Accepted";
        case 206: return "Partial Content";
        case 302: return "Found";
        case 404: return "Not Found";
        default: return "Status";
    }
}

// Applies `Range: bytes=a-b` to a full body; false when the header is absent or unusable.
bool sliceForRange(const std::optional<std::string>& range, std::string& body, std::string& contentRange)
{
    if (!range || range->rfind("bytes=", 0) != 0)
        return false;
    const auto spec = range->substr(6);
    const auto dash = spec.find('-');
    if (dash == std::string::npos)
        return false;
    const auto first = std::stoull(spec.substr(0, dash));
    const auto last = std::min<unsigned long long>(std::stoull(spec.substr(dash + 1)), body.size() - 1);
    if (first > last)
        return false;
    contentRange = "bytes " + std::to_string(first) + "-" + std::to_string(last) + "/" + std::to_string(body.size());
    body = body.substr(first, last - first + 1);
    return true;
}
} // namespace

std::optional<std::string> RecordedRequest::header(const std::string& lowerCaseName) const
{
    return findHeader(headers, lowerCaseName);
}

FakeSeparationServer::FakeSeparationServer() : juce::Thread("FakeSeparationServer")
{
    if (!listener.createListener(0, "127.0.0.1"))
        throw std::runtime_error("FakeSeparationServer: cannot listen on 127.0.0.1");
    listenerPort = listener.getBoundPort();
    startThread();
}

FakeSeparationServer::~FakeSeparationServer()
{
    signalThreadShouldExit();
    listener.close();
    stopThread(10000);
}

std::string FakeSeparationServer::url(const std::string& path, const std::string& host) const
{
    return "http://" + host + ":" + std::to_string(listenerPort) + path;
}

void FakeSeparationServer::enqueue(ScriptedResponse response)
{
    std::lock_guard<std::mutex> guard(lock);
    script.push_back(std::move(response));
}

void FakeSeparationServer::setHandler(std::function<ScriptedResponse(const RecordedRequest&)> newHandler)
{
    std::lock_guard<std::mutex> guard(lock);
    handler = std::move(newHandler);
}

std::vector<RecordedRequest> FakeSeparationServer::requests() const
{
    std::lock_guard<std::mutex> guard(lock);
    return recorded;
}

void FakeSeparationServer::run()
{
    while (!threadShouldExit())
    {
        std::unique_ptr<juce::StreamingSocket> connection(listener.waitForNextConnection());
        if (connection == nullptr)
            continue;
        serve(*connection);
        connection->close();
    }
}

void FakeSeparationServer::serve(juce::StreamingSocket& connection)
{
    RecordedRequest request;
    if (!readRequest(connection, request))
        return;

    ScriptedResponse response;
    response.status = 404;
    std::function<ScriptedResponse(const RecordedRequest&)> answerWith;
    {
        std::lock_guard<std::mutex> guard(lock);
        recorded.push_back(request);
        answerWith = handler;
        if (!answerWith && !script.empty())
        {
            response = std::move(script.front());
            script.pop_front();
        }
    }
    if (answerWith)
        response = answerWith(request);
    answer(connection, request, std::move(response));
}

bool FakeSeparationServer::readRequest(juce::StreamingSocket& connection, RecordedRequest& request)
{
    std::string head;
    while (head.size() < 4 || head.compare(head.size() - 4, 4, "\r\n\r\n") != 0)
    {
        char c = 0;
        if (connection.waitUntilReady(true, readWaitMs) != 1 || connection.read(&c, 1, true) != 1)
            return false;
        head += c;
    }

    std::size_t lineStart = 0;
    bool firstLine = true;
    while (true)
    {
        const auto lineEnd = head.find("\r\n", lineStart);
        const auto line = head.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 2;
        if (line.empty())
            break;
        if (firstLine)
        {
            const auto space = line.find(' ');
            request.method = line.substr(0, space);
            request.target = line.substr(space + 1, line.find(' ', space + 1) - space - 1);
            firstLine = false;
            continue;
        }
        const auto colon = line.find(':');
        request.headers.emplace_back(lowerCase(line.substr(0, colon)), trimmed(line.substr(colon + 1)));
    }

    if (lowerCase(request.header("expect").value_or("")) == "100-continue")
        sendAll(connection, "HTTP/1.1 100 Continue\r\n\r\n");

    const auto length = std::stoull(request.header("content-length").value_or("0"));
    request.body.resize(length);
    std::size_t got = 0;
    while (got < length)
    {
        if (connection.waitUntilReady(true, readWaitMs) != 1)
            return false;
        const int n = connection.read(request.body.data() + got, (int) (length - got), false);
        if (n <= 0)
            return false;
        got += (std::size_t) n;
    }
    return true;
}

void FakeSeparationServer::answer(juce::StreamingSocket& connection, const RecordedRequest& request,
                                  ScriptedResponse response)
{
    if (response.dropWithoutAnswer || !pause(response.stallBeforeHeadersMs))
        return;

    std::string contentRange;
    if (response.honourRange && sliceForRange(request.header("range"), response.body, contentRange))
    {
        response.status = 206;
        response.headers.emplace_back("Content-Range", contentRange);
    }

    std::string head = "HTTP/1.1 " + std::to_string(response.status) + " " + reasonFor(response.status) + "\r\n";
    for (const auto& [name, value] : response.headers)
        head += name + ": " + value + "\r\n";
    head += "Content-Length: " + std::to_string(response.body.size()) + "\r\n";
    head += "Connection: close\r\n\r\n";
    if (!sendAll(connection, head) || request.method == "HEAD")
        return;
    if (response.closeAfterBodyBytes != std::string::npos)
    {
        sendAll(connection, response.body.substr(0, std::min(response.closeAfterBodyBytes, response.body.size())));
        return;
    }

    const auto firstPart = std::min(response.stallAfterBodyBytes, response.body.size());
    if (!sendAll(connection, response.body.substr(0, firstPart)))
        return;
    if (firstPart < response.body.size() || response.stallAfterBodyBytes != std::string::npos)
        if (!pause(response.stallMs))
            return;
    sendAll(connection, response.body.substr(firstPart));
}

bool FakeSeparationServer::pause(int ms)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) std::max(0, ms);
    while (juce::Time::getMillisecondCounter() < until)
    {
        if (threadShouldExit())
            return false;
        juce::Thread::sleep(10);
    }
    return true;
}

int unusedLocalPort()
{
    juce::StreamingSocket probe;
    if (!probe.createListener(0, "127.0.0.1"))
        return 0;
    const int port = probe.getBoundPort();
    probe.close();
    return port;
}

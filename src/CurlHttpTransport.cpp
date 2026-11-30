// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CurlHttpTransport.h"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <mutex>

namespace
{
void initialiseCurlOnce()
{
    // curl_global_init is not thread-safe and must run before any handle; it is never undone, as
    // the process may use curl until it exits.
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

std::string lowerCase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char) std::tolower(c); });
    return text;
}

std::string trimmed(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

bool isSafeHeader(const std::string& name, const std::string& value)
{
    const auto breaksLine = [](char c) { return c == '\r' || c == '\n' || c == '\0'; };
    return !name.empty() && name.find(':') == std::string::npos
           && std::none_of(name.begin(), name.end(), breaksLine) && std::none_of(value.begin(), value.end(), breaksLine);
}

// The request body, read in the pieces libcurl asks for: from memory or from a slice of a file.
class BodySource
{
public:
    bool open(const HttpRequest& request)
    {
        if (!request.bodyFromFile)
        {
            memory = &request.body;
            total = (std::int64_t) request.body.size();
            return true;
        }
        const auto& slice = *request.bodyFromFile;
        file.open(slice.path, std::ios::binary);
        if (!file || slice.offset < 0 || slice.length < 0)
            return false;
        file.seekg(0, std::ios::end);
        if ((std::int64_t) file.tellg() < slice.offset + slice.length)
            return false;
        start = slice.offset;
        total = slice.length;
        return seek(0);
    }

    std::int64_t size() const { return total; }

    std::size_t read(char* buffer, std::size_t capacity)
    {
        const auto wanted = (std::size_t) std::min<std::int64_t>((std::int64_t) capacity, total - position);
        if (wanted == 0)
            return 0;
        if (memory != nullptr)
            std::copy_n(memory->data() + position, wanted, buffer);
        else if (!file.read(buffer, (std::streamsize) wanted))
            return CURL_READFUNC_ABORT;
        position += (std::int64_t) wanted;
        return wanted;
    }

    // libcurl rewinds when it has to send the body again (a redirect, an auth retry).
    bool seek(std::int64_t to)
    {
        if (to < 0 || to > total)
            return false;
        position = to;
        if (memory == nullptr)
        {
            file.clear();
            file.seekg(start + to);
        }
        return memory != nullptr || (bool) file;
    }

private:
    const std::string* memory = nullptr;
    std::ifstream file;
    std::int64_t start = 0;
    std::int64_t total = 0;
    std::int64_t position = 0;
};

struct Transfer
{
    const HttpRequest& request;
    HttpResponse& response;
    CURL* handle = nullptr;
    BodySource body;
    std::fstream sink;
    bool sinkDecided = false;
    bool writingToSink = false;
    bool sawRedirect = false;
    bool rangeWasIgnored = false;
    bool sinkFailed = false;
};

long currentStatus(CURL* handle)
{
    long status = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    return status;
}

bool openSink(Transfer& transfer)
{
    const auto& target = *transfer.request.responseTo;
    // in|out keeps what earlier ranges wrote; plain out creates the file the first time.
    transfer.sink.open(target.path, std::ios::binary | std::ios::in | std::ios::out);
    if (!transfer.sink.is_open())
        transfer.sink.open(target.path, std::ios::binary | std::ios::out);
    if (!transfer.sink.is_open())
        return false;
    transfer.sink.seekp(target.offset);
    return (bool) transfer.sink;
}

// Decided at the first body byte, when the status is known: only a successful body goes to the
// sink, and a Range answered with anything but 206 would put the wrong bytes at the offset.
bool decideSink(Transfer& transfer)
{
    transfer.sinkDecided = true;
    const auto status = currentStatus(transfer.handle);
    if (!transfer.request.responseTo || status < 200 || status >= 300)
        return true;
    if (transfer.request.range && status != 206)
    {
        transfer.rangeWasIgnored = true;
        return false;
    }
    transfer.writingToSink = true;
    if (!openSink(transfer))
    {
        transfer.sinkFailed = true;
        return false;
    }
    return true;
}

size_t onBody(char* data, size_t size, size_t count, void* user)
{
    auto& transfer = *static_cast<Transfer*>(user);
    const auto bytes = size * count;
    if (!transfer.sinkDecided && !decideSink(transfer))
        return 0;
    if (transfer.writingToSink)
    {
        if (!transfer.sink.write(data, (std::streamsize) bytes))
        {
            transfer.sinkFailed = true;
            return 0;
        }
    }
    else
    {
        transfer.response.body.append(data, bytes);
    }
    transfer.response.bodyBytes += (std::int64_t) bytes;
    return bytes;
}

size_t onHeader(char* data, size_t size, size_t count, void* user)
{
    auto& transfer = *static_cast<Transfer*>(user);
    const auto bytes = size * count;
    const std::string line(data, bytes);
    // Every response (100 Continue, a redirect, the final one) starts with its status line; only
    // the final response's headers are kept.
    if (line.rfind("HTTP/", 0) == 0)
    {
        transfer.response.headers.clear();
        const auto space = line.find(' ');
        const int status = space == std::string::npos ? 0 : std::atoi(line.c_str() + space + 1);
        transfer.sawRedirect = transfer.sawRedirect || (status >= 300 && status < 400);
        return bytes;
    }
    const auto colon = line.find(':');
    if (colon != std::string::npos)
        transfer.response.headers.emplace_back(lowerCase(trimmed(line.substr(0, colon))), trimmed(line.substr(colon + 1)));
    return bytes;
}

size_t onRead(char* buffer, size_t size, size_t count, void* user)
{
    return static_cast<Transfer*>(user)->body.read(buffer, size * count);
}

int onSeek(void* user, curl_off_t offset, int origin)
{
    if (origin != SEEK_SET)
        return CURL_SEEKFUNC_CANTSEEK;
    return static_cast<Transfer*>(user)->body.seek((std::int64_t) offset) ? CURL_SEEKFUNC_OK : CURL_SEEKFUNC_FAIL;
}

int onProgress(void* user, curl_off_t, curl_off_t received, curl_off_t, curl_off_t sent)
{
    const auto& keepGoing = static_cast<Transfer*>(user)->request.keepGoing;
    return keepGoing && !keepGoing((std::int64_t) sent, (std::int64_t) received) ? 1 : 0;
}

TransportError errorFor(CURLcode code, const Transfer& transfer)
{
    switch (code)
    {
        case CURLE_OK:
            return TransportError::none;
        case CURLE_COULDNT_CONNECT:
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_RESOLVE_PROXY:
            return TransportError::connectFailed;
        case CURLE_OPERATION_TIMEDOUT:
            return TransportError::timedOut;
        case CURLE_SEND_ERROR:
        case CURLE_RECV_ERROR:
        case CURLE_PARTIAL_FILE:
        case CURLE_GOT_NOTHING:
        case CURLE_HTTP2:
        case CURLE_HTTP2_STREAM:
            return TransportError::connectionLost;
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_SSL_CERTPROBLEM:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_SSL_CIPHER:
        case CURLE_SSL_ISSUER_ERROR:
        case CURLE_SSL_CRL_BADFILE:
        case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
            return TransportError::tlsFailed;
        case CURLE_UNSUPPORTED_PROTOCOL:
        case CURLE_URL_MALFORMAT:
            return transfer.sawRedirect ? TransportError::redirectRefused : TransportError::refusedUrl;
        case CURLE_TOO_MANY_REDIRECTS:
            return TransportError::redirectRefused;
        case CURLE_ABORTED_BY_CALLBACK:
            return TransportError::aborted;
        case CURLE_WRITE_ERROR:
            return transfer.rangeWasIgnored ? TransportError::rangeIgnored : TransportError::localFile;
        case CURLE_READ_ERROR:
            return TransportError::localFile;
        default:
            return TransportError::internal;
    }
}

const char* redirectProtocols(CurlTransportSettings::Redirects redirects)
{
    return redirects == CurlTransportSettings::Redirects::httpOrHttps ? "http,https" : "https";
}

struct HandleDeleter
{
    void operator()(CURL* handle) const { curl_easy_cleanup(handle); }
};
struct HeaderListDeleter
{
    void operator()(curl_slist* list) const { curl_slist_free_all(list); }
};

HttpResponse failed(TransportError error, std::string text)
{
    HttpResponse response;
    response.error = error;
    response.errorText = std::move(text);
    return response;
}
} // namespace

CurlHttpTransport::CurlHttpTransport(CurlTransportSettings s) : settings(std::move(s))
{
    initialiseCurlOnce();
}

std::string CurlHttpTransport::tlsBackend()
{
    initialiseCurlOnce();
    const auto* info = curl_version_info(CURLVERSION_NOW);
    return info != nullptr && info->ssl_version != nullptr ? info->ssl_version : "";
}

HttpResponse CurlHttpTransport::send(const HttpRequest& request)
{
    std::unique_ptr<curl_slist, HeaderListDeleter> headerList;
    for (const auto& [name, value] : request.headers)
    {
        // The value may be the token: the message names the header, never its value.
        if (!isSafeHeader(name, value))
            return failed(TransportError::refusedUrl, "header '" + name + "' is not a single line");
        auto* extended = curl_slist_append(headerList.get(), (name + ": " + value).c_str());
        if (extended == nullptr)
            return failed(TransportError::internal, "out of memory for headers");
        headerList.release();
        headerList.reset(extended);
    }

    std::unique_ptr<CURL, HandleDeleter> handle(curl_easy_init());
    if (handle == nullptr)
        return failed(TransportError::internal, "curl_easy_init failed");

    HttpResponse response;
    Transfer transfer{request, response, handle.get()};
    const bool sendsBody = request.method == HttpRequest::Method::post || request.method == HttpRequest::Method::put;
    if (sendsBody && !transfer.body.open(request))
        return failed(TransportError::localFile, "cannot read the body file " + request.bodyFromFile->path);

    char errorBuffer[CURL_ERROR_SIZE] = {};
    CURL* h = handle.get();
    curl_easy_setopt(h, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(h, CURLOPT_ERRORBUFFER, errorBuffer);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_USERAGENT, "a3tunes");
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
    if (!settings.caBundlePath.empty())
        curl_easy_setopt(h, CURLOPT_CAINFO, settings.caBundlePath.c_str());
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, settings.connectTimeoutMs);
    curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, settings.requestTimeoutMs);

    const bool follow = settings.redirects != CurlTransportSettings::Redirects::never;
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, follow ? 1L : 0L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, settings.maxRedirects);
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, redirectProtocols(settings.redirects));
    curl_easy_setopt(h, CURLOPT_UNRESTRICTED_AUTH, 0L);

    curl_easy_setopt(h, CURLOPT_HTTPHEADER, headerList.get());
    curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, onHeader);
    curl_easy_setopt(h, CURLOPT_HEADERDATA, &transfer);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, onBody);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &transfer);
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, &transfer);

    std::string range;
    if (request.range)
    {
        range = std::to_string(request.range->first) + "-" + std::to_string(request.range->last);
        curl_easy_setopt(h, CURLOPT_RANGE, range.c_str());
    }

    switch (request.method)
    {
        case HttpRequest::Method::get:
            break;
        case HttpRequest::Method::head:
            curl_easy_setopt(h, CURLOPT_NOBODY, 1L);
            break;
        case HttpRequest::Method::del:
            curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "DELETE");
            break;
        case HttpRequest::Method::post:
            curl_easy_setopt(h, CURLOPT_POST, 1L);
            curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t) transfer.body.size());
            break;
        case HttpRequest::Method::put:
            curl_easy_setopt(h, CURLOPT_UPLOAD, 1L);
            curl_easy_setopt(h, CURLOPT_INFILESIZE_LARGE, (curl_off_t) transfer.body.size());
            break;
    }
    if (sendsBody)
    {
        curl_easy_setopt(h, CURLOPT_READFUNCTION, onRead);
        curl_easy_setopt(h, CURLOPT_READDATA, &transfer);
        curl_easy_setopt(h, CURLOPT_SEEKFUNCTION, onSeek);
        curl_easy_setopt(h, CURLOPT_SEEKDATA, &transfer);
    }

    const auto code = curl_easy_perform(h);
    response.status = (int) currentStatus(h);
    response.error = errorFor(code, transfer);
    if (response.error != TransportError::none)
    {
        response.errorText = errorBuffer[0] != '\0' ? errorBuffer : curl_easy_strerror(code);
        if (transfer.rangeWasIgnored)
            response.errorText = "the server ignored the Range request (status " + std::to_string(response.status) + ")";
        response.body.clear();
    }
    return response;
}

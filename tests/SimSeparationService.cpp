// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SimSeparationService.h"

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <cctype>
#include <fstream>

#ifndef A3TUNES_FIXTURES_DIR
#error "A3TUNES_FIXTURES_DIR must point at tests/fixtures"
#endif

namespace
{
const std::string jsonType = "application/json; charset=utf-8";

std::string lowerCase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char) std::tolower(c); });
    return text;
}

SimResponse json(int status, const juce::var& body, HttpHeaders headers = {})
{
    headers.emplace_back("Content-Type", jsonType);
    return {status, std::move(headers), juce::JSON::toString(body, true).toStdString()};
}

SimResponse empty(int status, HttpHeaders headers = {}) { return {status, std::move(headers), {}}; }

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [name, value] : fields)
        o->setProperty(name, value);
    return juce::var(o);
}

std::vector<std::string> split(const std::string& path)
{
    std::vector<std::string> parts;
    std::size_t start = 1;
    while (start <= path.size())
    {
        const auto end = path.find('/', start);
        parts.push_back(path.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return parts;
}

bool allDigits(const std::string& text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c); });
}

// "bytes a-b/total"
bool parseContentRange(const std::string& value, std::int64_t& first, std::int64_t& last, std::int64_t& total)
{
    if (value.rfind("bytes ", 0) != 0)
        return false;
    const auto dash = value.find('-', 6), slash = value.find('/', 6);
    if (dash == std::string::npos || slash == std::string::npos || slash < dash)
        return false;
    const auto a = value.substr(6, dash - 6), b = value.substr(dash + 1, slash - dash - 1), t = value.substr(slash + 1);
    if (!allDigits(a) || !allDigits(b) || !allDigits(t))
        return false;
    first = std::stoll(a);
    last = std::stoll(b);
    total = std::stoll(t);
    return true;
}

juce::var transcriptPrepareBody(int exchange)
{
    const auto file = juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1/transcript-prepare.json");
    return juce::JSON::parse(file.loadFileAsString())["exchanges"][exchange]["response"]["json"];
}

juce::var fixtureInfo()
{
    const auto file = juce::File(A3TUNES_FIXTURES_DIR).getChildFile("separation-api-v1/info.json");
    return juce::JSON::parse(file.loadFileAsString())["response"]["json"];
}
} // namespace

std::optional<std::string> SimRequest::header(const std::string& lowerCaseName) const
{
    for (const auto& [name, value] : headers)
        if (name == lowerCaseName)
            return value;
    return std::nullopt;
}

SimResponse simError(int status, const std::string& code, bool transient, HttpHeaders headers)
{
    return json(status,
                object({{"error", object({{"code", juce::String(code)},
                                          {"message", juce::String(code + " (simulated)")},
                                          {"transient", transient}})}}),
                std::move(headers));
}

std::string sha256Hex(const std::string& data)
{
    return juce::SHA256(data.data(), data.size()).toHexString().toStdString();
}

std::string sha256Hex(const juce::File& file) { return juce::SHA256(file).toHexString().toStdString(); }

SimSeparationService::SimSeparationService(std::string t, std::array<SimStem, 4> s, std::int64_t chunk)
    : stems(std::move(s)), token(std::move(t)), chunkBytes(chunk)
{
    gridJson = juce::JSON::toString(transcriptPrepareBody(6), true).toStdString();
    analysisJson = juce::JSON::toString(transcriptPrepareBody(8), true).toStdString();
}

std::vector<SimRequest> SimSeparationService::requests() const
{
    std::lock_guard<std::mutex> guard(lock);
    return recorded;
}

void SimSeparationService::forgetAllJobs()
{
    std::lock_guard<std::mutex> guard(lock);
    jobs.clear();
}

int SimSeparationService::jobsCreated() const
{
    std::lock_guard<std::mutex> guard(lock);
    return created;
}

std::set<std::string> SimSeparationService::deletedJobs() const
{
    std::lock_guard<std::mutex> guard(lock);
    return deleted;
}

std::map<std::string, std::string> SimSeparationService::uploads() const
{
    std::lock_guard<std::mutex> guard(lock);
    auto result = received;
    for (const auto& [id, job] : jobs)
        result[id] = job.data;
    return result;
}

SimResponse SimSeparationService::handle(const SimRequest& request)
{
    int index = 0;
    {
        std::lock_guard<std::mutex> guard(lock);
        index = (int) recorded.size();
        recorded.push_back(request);
    }
    if (before)
        if (auto replaced = before(request, index))
            return *replaced;
    SimResponse response;
    {
        std::lock_guard<std::mutex> guard(lock);
        response = route(request);
    }
    if (after)
        after(request, index, response);
    return response;
}

SimResponse SimSeparationService::route(const SimRequest& request)
{
    const auto parts = split(request.path);
    if (parts.empty() || parts[0] != "v1")
        return simError(404, "not_found", false);
    if (request.path == "/v1/health")
        return json(200, object({{"ok", true}}));
    if (request.header("authorization").value_or("") != "Bearer " + token)
        return simError(401, "unauthorized", false, {{"WWW-Authenticate", "Bearer realm=\"a3sep\""}});

    if (request.path == "/v1/info" && request.method == "GET")
    {
        auto info = fixtureInfo();
        info["api"].getDynamicObject()->setProperty("major", apiMajor);
        info["api"].getDynamicObject()->setProperty("minor", apiMinor);
        info["limits"].getDynamicObject()->setProperty("chunk_bytes", (juce::int64) chunkBytes);
        return json(200, info);
    }
    if (request.path == "/v1/jobs" && request.method == "POST")
        return create(request);
    if (parts.size() < 3 || parts[1] != "jobs")
        return simError(404, "not_found", false);

    if (request.method == "DELETE" && parts.size() == 3)
    {
        if (const auto gone = jobs.find(parts[2]); gone != jobs.end())
            received[parts[2]] = gone->second.data;
        jobs.erase(parts[2]);
        deleted.insert(parts[2]);
        return empty(204);
    }
    const auto found = jobs.find(parts[2]);
    if (found == jobs.end())
    {
        if (request.method == "HEAD")
            return empty(404);
        return simError(404, "unknown_job", true);
    }
    auto& job = found->second;
    if (parts.size() == 3 && request.method == "GET")
        return status(job, true);
    if (parts.size() == 4 && parts[3] == "upload" && request.method == "PUT")
        return upload(job, request);
    if (parts.size() == 4 && parts[3] == "upload" && request.method == "HEAD")
        return empty(204, {{"Upload-Offset", std::to_string(job.data.size())}});
    if (parts.size() == 4 && parts[3] == "start" && request.method == "POST")
        return start(job);
    if (parts.size() == 5 && parts[3] == "stems" && request.method == "GET" && allDigits(parts[4]) && job.kind != "analyze")
        return stem(job, std::stoi(parts[4]), request);
    if (parts.size() == 4 && parts[3] == "analysis" && request.method == "GET" && job.kind != "separate")
        return analysis(job);
    return simError(404, "not_found", false);
}

// api-v1.md 3.10: `stems` is absent or null, or (analyze only) four names, one for each role.
static bool stemNamesFit(const juce::var& stems, const std::string& kind)
{
    if (stems.isVoid() || stems.isUndefined())
        return true;
    if (kind != "analyze" || !stems.isArray() || stems.size() != 4)
        return false;
    const std::map<juce::String, juce::String> roleOf{{"low", "bass"},  {"bass", "bass"},   {"tops", "drums"},
                                                      {"drums", "drums"}, {"music", "music"}, {"other", "music"},
                                                      {"vocals", "vocals"}};
    juce::StringArray roles;
    for (const auto& name : *stems.getArray())
    {
        const auto role = roleOf.find(name.toString());
        if (!name.isString() || role == roleOf.end())
            return false;
        roles.addIfNotAlreadyThere(role->second);
    }
    return roles.size() == 4;
}

SimResponse SimSeparationService::create(const SimRequest& request)
{
    const auto body = juce::JSON::parse(juce::String(request.body));
    const auto sha = body["sha256"].toString().toStdString();
    const auto kind = body.hasProperty("kind") ? body["kind"].toString().toStdString() : std::string("separate");
    const auto set = body["model_set"].toString().toStdString();
    const auto bytes = (std::int64_t) (juce::int64) body["bytes"];
    const auto format = body["format"].toString().toStdString();
    if (lowerCase(request.header("content-type").value_or("")) != "application/json" || sha.size() != 64 || bytes <= 0
        || (kind != "separate" && kind != "analyze" && kind != "prepare") || (kind == "analyze" && apiMinor < 1)
        || (kind == "prepare" && apiMinor < 2) || (kind == "analyze") == !set.empty() || !stemNamesFit(body["stems"], kind))
        return simError(400, "bad_request", false);
    const auto key = sha + ":" + (kind == "analyze" ? std::string("analyze") : kind == "prepare" ? "prepare:" + set : set);
    if (request.header("idempotency-key").value_or("") != key)
        return simError(400, "bad_request", false);
    if (format != "flac" && format != "wav" && format != "aiff")
        return simError(415, "unsupported_format", false);

    for (auto& [id, job] : jobs)
        if (job.key == key && job.state != "failed" && job.state != "cancelled")
        {
            if (job.bytes != bytes || job.format != format)
                return simError(409, "wrong_state", false);
            return json(200, object({{"job", juce::String(id)}, {"state", juce::String(job.state)},
                                     {"chunk_bytes", (juce::int64) chunkBytes},
                                     {"upload_offset", (juce::int64) job.data.size()}, {"expires_at", juce::var()}}),
                        {{"Location", "/v1/jobs/" + id}});
        }

    Job job;
    job.id = "j_" + juce::String::toHexString(++created).paddedLeft('0', 32).toStdString();
    job.key = key;
    job.sha256 = sha;
    job.format = format;
    job.modelSet = set;
    job.kind = kind;
    job.bytes = bytes;
    jobs[job.id] = job;
    return json(201, object({{"job", juce::String(job.id)}, {"state", "uploading"}, {"chunk_bytes", (juce::int64) chunkBytes},
                             {"upload_offset", 0}, {"expires_at", "2026-11-30T20:10:00Z"}}),
                {{"Location", "/v1/jobs/" + job.id}});
}

SimResponse SimSeparationService::upload(Job& job, const SimRequest& request)
{
    if (job.state != "uploading")
        return simError(409, "wrong_state", false);
    std::int64_t first = 0, last = 0, total = 0;
    if (!parseContentRange(request.header("content-range").value_or(""), first, last, total) || total != job.bytes
        || last < first || last >= total || (std::int64_t) request.body.size() != last - first + 1)
        return simError(400, "bad_request", false);
    if (last - first + 1 > chunkBytes)
        return simError(413, "too_large", false);
    const auto offset = (std::int64_t) job.data.size();
    if (last < offset)
        return empty(204, {{"Upload-Offset", std::to_string(offset)}});
    if (first != offset)
        return simError(409, "offset_mismatch", true, {{"Upload-Offset", std::to_string(offset)}});
    job.data += request.body;
    if (first == 0 && corruptUploads > 0 && !job.data.empty())
    {
        --corruptUploads;
        job.data[0] ^= 0x01;
    }
    return empty(204, {{"Upload-Offset", std::to_string(job.data.size())}});
}

SimResponse SimSeparationService::start(Job& job)
{
    if (job.state == "uploading" && (std::int64_t) job.data.size() < job.bytes)
        return simError(409, "wrong_state", false);
    if (job.state != "uploading")
        return status(job, false);
    if (sha256Hex(job.data) != job.sha256)
    {
        jobs.erase(job.id);
        return simError(409, "checksum_mismatch", true);
    }
    job.state = "queued";
    if (!jobFailures.empty())
    {
        job.failure = jobFailures.front();
        jobFailures.erase(jobFailures.begin());
    }
    auto answer = status(job, false);
    answer.status = 202;
    return answer;
}

SimResponse SimSeparationService::status(Job& job, bool advance)
{
    if (advance && (job.state == "queued" || job.state == "running"))
    {
        ++job.polls;
        if (job.polls > pollsQueued && job.failure && job.failure->first.rfind("grid:", 0) == 0)
            job.state = "failed";
        else if (job.polls > pollsQueued + pollsRunning)
            job.state = job.failure ? "failed" : "done";
        else if (job.polls > pollsQueued)
            job.state = "running";
    }
    return json(200, juce::JSON::parse(juce::String(statusJson(job))));
}

std::string SimSeparationService::statusJson(const Job& job) const
{
    juce::var result, error, partial;
    if (gridIn(job))
        partial = object({{"bytes", (juce::int64) gridJson.size()}, {"sha256", juce::String(sha256Hex(gridJson))}});
    if (job.state == "done" && job.kind == "analyze")
        result = object({{"gpu_seconds", 3.5}, {"gpu", "Simulated GPU"}});
    else if (job.state == "done")
    {
        juce::Array<juce::var> files, names;
        for (std::size_t i = 0; i < stems.size(); ++i)
        {
            files.add(object({{"n", (int) i + 1}, {"name", juce::String(stems[i].name)},
                              {"bytes", (juce::int64) stems[i].content.size()}, {"sha256", juce::String(stems[i].sha256)}}));
            names.add(juce::String(stems[i].name));
        }
        result = object({{"stem_names", names}, {"files", files}, {"sample_rate", 44100}, {"gain", 1.0},
                         {"gpu_seconds", 12.5}, {"gpu", "Simulated GPU"}, {"residual_db", juce::var()}});
        if (job.kind == "prepare")
            result.getDynamicObject()->setProperty(
                "analysis", object({{"bytes", (juce::int64) analysisJson.size()},
                                    {"sha256", juce::String(sha256Hex(analysisJson))},
                                    {"events", juce::JSON::parse(juce::String(analysisJson))["events"].size()}}));
    }
    if (job.state == "failed")
    {
        auto code = job.failure->first;
        if (code.rfind("grid:", 0) == 0)
            code = code.substr(5);
        error = object({{"code", juce::String(code)}, {"message", "the job failed (simulated)"},
                        {"transient", job.failure->second}});
    }
    const bool waiting = job.state == "queued" || job.state == "running";
    return juce::JSON::toString(
               object({{"job", juce::String(job.id)}, {"kind", juce::String(job.kind)}, {"state", juce::String(job.state)},
                       {"stage", job.state == "running" ? juce::String("model 1/3 (simulated)") : juce::String(job.state)},
                       {"progress", job.state == "done" ? 1.0 : job.state == "running" ? 0.5 : 0.0},
                       {"queue_position", waiting ? juce::var(0) : juce::var()},
                       {"upload_offset", (juce::int64) job.data.size()}, {"audio_seconds", 10.0},
                       {"model_set", juce::String(job.modelSet)}, {"partial_analysis", partial}, {"result", result},
                       {"error", error},
                       {"expires_at", juce::var()}}),
               true)
        .toStdString();
}

SimResponse SimSeparationService::stem(Job& job, int n, const SimRequest& request)
{
    if (n < 1 || n > 4)
        return simError(404, "not_found", false);
    if (job.state != "done")
        return simError(409, "wrong_state", false);
    const auto& file = stems[(std::size_t) n - 1];
    const auto size = (std::int64_t) file.content.size();
    HttpHeaders headers{{"Content-Type", "audio/flac"}, {"Accept-Ranges", "bytes"}, {"ETag", "\"" + file.sha256 + "\""},
                        {"Content-Disposition", "attachment; filename=\"" + std::to_string(n) + " - " + file.name + ".flac\""}};
    const auto range = request.header("range");
    if (!range || range->rfind("bytes=", 0) != 0)
        return {200, headers, file.content};
    const auto spec = range->substr(6);
    const auto dash = spec.find('-');
    if (dash == std::string::npos || !allDigits(spec.substr(0, dash)) || !allDigits(spec.substr(dash + 1)))
        return {200, headers, file.content};
    const auto first = (std::int64_t) std::stoll(spec.substr(0, dash));
    const auto last = std::min<std::int64_t>(std::stoll(spec.substr(dash + 1)), size - 1);
    if (first >= size)
        return simError(416, "range_not_satisfiable", false, {{"Content-Range", "bytes */" + std::to_string(size)}});
    headers.emplace_back("Content-Range", "bytes " + std::to_string(first) + "-" + std::to_string(last) + "/" + std::to_string(size));
    return {206, headers, file.content.substr((std::size_t) first, (std::size_t) (last - first + 1))};
}

bool SimSeparationService::gridIn(const Job& job) const
{
    return job.kind == "prepare" && job.state == "running" && job.polls >= pollsQueued + gridAtRunningPoll;
}

SimResponse SimSeparationService::analysis(const Job& job) const
{
    if (gridIn(job))
        return {200, {{"Content-Type", jsonType}, {"ETag", "\"" + sha256Hex(gridJson) + "\""}}, gridJson};
    if (job.state != "done")
        return simError(409, "wrong_state", false);
    return {200, {{"Content-Type", jsonType}, {"ETag", "\"" + sha256Hex(analysisJson) + "\""}}, analysisJson};
}

// ---- transports ---------------------------------------------------------------------------------

namespace
{
const char* methodText(HttpRequest::Method method)
{
    switch (method)
    {
        case HttpRequest::Method::get: return "GET";
        case HttpRequest::Method::head: return "HEAD";
        case HttpRequest::Method::post: return "POST";
        case HttpRequest::Method::put: return "PUT";
        case HttpRequest::Method::del: return "DELETE";
    }
    return "?";
}

std::string readSlice(const HttpRequest::FileSlice& slice)
{
    std::ifstream in(slice.path, std::ios::binary);
    in.seekg(slice.offset);
    std::string data((std::size_t) slice.length, '\0');
    in.read(data.data(), slice.length);
    data.resize((std::size_t) in.gcount());
    return data;
}

bool writeAt(const std::string& path, std::int64_t offset, const std::string& data)
{
    std::fstream out(path, std::ios::binary | std::ios::in | std::ios::out);
    if (!out.is_open())
        out.open(path, std::ios::binary | std::ios::out);
    out.seekp(offset);
    out.write(data.data(), (std::streamsize) data.size());
    return (bool) out;
}
} // namespace

SimTransport::SimTransport(SimSeparationService& s, std::string b) : service(s), base(std::move(b)) {}

HttpResponse SimTransport::send(const HttpRequest& request)
{
    HttpResponse response;
    if (request.keepGoing && !request.keepGoing(0, 0))
    {
        response.error = TransportError::aborted;
        return response;
    }

    SimRequest simRequest;
    simRequest.method = methodText(request.method);
    simRequest.path = request.url.rfind(base, 0) == 0 ? request.url.substr(base.size()) : request.url;
    for (const auto& [name, value] : request.headers)
        simRequest.headers.emplace_back(lowerCase(name), value);
    if (request.range)
        simRequest.headers.emplace_back("range", "bytes=" + std::to_string(request.range->first) + "-"
                                                     + std::to_string(request.range->last));
    simRequest.body = request.bodyFromFile ? readSlice(*request.bodyFromFile) : request.body;

    auto answer = service.handle(simRequest);
    if (answer.dropBeforeAnswer)
    {
        response.error = TransportError::connectionLost;
        response.errorText = "connection lost (simulated)";
        return response;
    }
    response.status = answer.status;
    for (const auto& [name, value] : answer.headers)
        response.headers.emplace_back(lowerCase(name), value);
    auto body = answer.dropAfter ? answer.body.substr(0, *answer.dropAfter) : answer.body;

    const bool success = answer.status >= 200 && answer.status < 300;
    if (success && request.responseTo)
    {
        if (request.range && answer.status != 206)
        {
            response.error = TransportError::rangeIgnored;
            return response;
        }
        writeAt(request.responseTo->path, request.responseTo->offset, body);
    }
    else
    {
        response.body = body;
    }
    response.bodyBytes = (std::int64_t) body.size();
    if (answer.dropAfter)
    {
        response.error = TransportError::connectionLost;
        response.errorText = "connection lost mid-body (simulated)";
        response.body.clear();
    }
    return response;
}

std::function<ScriptedResponse(const RecordedRequest&)> socketHandlerFor(SimSeparationService& service)
{
    return [&service](const RecordedRequest& recorded) {
        SimRequest request{recorded.method, recorded.target, recorded.headers, recorded.body};
        const auto answer = service.handle(request);
        ScriptedResponse response;
        response.status = answer.status;
        response.headers = answer.headers;
        response.body = answer.body;
        response.dropWithoutAnswer = answer.dropBeforeAnswer;
        if (answer.dropAfter)
            response.closeAfterBodyBytes = *answer.dropAfter;
        return response;
    };
}

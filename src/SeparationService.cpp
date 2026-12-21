// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationService.h"

#include <juce_cryptography/juce_cryptography.h>

#include <thread>

// The first release after v03.6, the image the prepare job (API 1.2) ships in.
const char* const minimumSeparationImage = "03.7";

namespace
{
using juce::int64;

constexpr int attemptsPerRequest = 3; // pipeline.separate_with_retries: three attempts in all
constexpr int stemCount = 4;
constexpr int longestSeparatorVersion = 64; // as a3t.json's stemSource takes it

const juce::String codeUnknownJob = "unknown_job";
const juce::String codeChecksumMismatch = "checksum_mismatch";
const juce::String codeOffsetMismatch = "offset_mismatch";
const juce::String codeRangeNotSatisfiable = "range_not_satisfiable";
const juce::String codeUnauthorized = "unauthorized";

ServiceError makeError(const juce::String& code, const juce::String& message, bool transient = false, int status = 0)
{
    return ServiceError{code, message, transient, status};
}

// ---- JSON fields --------------------------------------------------------------------------------

juce::var parseJson(const juce::String& text)
{
    juce::var parsed;
    if (juce::JSON::parse(text, parsed).failed())
        return {};
    return parsed;
}

bool isObject(const juce::var& value) { return value.getDynamicObject() != nullptr; }

juce::var field(const juce::var& object, const char* name)
{
    if (auto* dynamic = object.getDynamicObject())
        return dynamic->getProperty(name);
    return {};
}

std::optional<int64> intField(const juce::var& object, const char* name)
{
    const auto value = field(object, name);
    if (value.isInt() || value.isInt64())
        return (int64) value;
    if (value.isDouble() && std::floor((double) value) == (double) value && std::abs((double) value) < 9.0e15)
        return (int64) (double) value;
    return std::nullopt;
}

std::optional<double> numberField(const juce::var& object, const char* name)
{
    const auto value = field(object, name);
    if (value.isInt() || value.isInt64() || value.isDouble())
        return (double) value;
    return std::nullopt;
}

std::optional<juce::String> stringField(const juce::var& object, const char* name)
{
    const auto value = field(object, name);
    if (value.isString())
        return value.toString();
    return std::nullopt;
}

std::optional<bool> boolField(const juce::var& object, const char* name)
{
    const auto value = field(object, name);
    if (value.isBool())
        return (bool) value;
    return std::nullopt;
}

bool isLowerHexSha256(const juce::String& text)
{
    return text.length() == 64 && text.containsOnly("0123456789abcdef");
}

bool isValidJobId(const juce::String& id)
{
    return id.isNotEmpty() && id.length() <= 64
           && id.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
}

// One printable line of at most `longest` characters: server text shown to the user or recorded.
juce::String printableLine(const juce::String& text, int longest)
{
    juce::String line;
    for (const auto c : text)
        if (c >= 0x20 && c != 0x7f)
            line += juce::String::charToString(c);
    return line.substring(0, longest);
}

ServiceError badResponse(const juce::String& what)
{
    return makeError(serviceerror::badResponse, "the separation server's answer breaks API v1: " + what);
}

// ---- /v1/info -----------------------------------------------------------------------------------

std::optional<ModelSetInfo> parseModelSet(const juce::var& value)
{
    ModelSetInfo set;
    const auto name = stringField(value, "name");
    const auto runs = intField(value, "checkpoint_runs");
    const auto stems = field(value, "stems");
    if (!name || !runs || !stems.isArray() || stems.size() != stemCount)
        return std::nullopt;
    set.name = *name;
    set.checkpointRuns = (int) *runs;
    set.isDefault = boolField(value, "default").value_or(false);
    set.weightsReady = boolField(value, "weights_ready").value_or(false);
    for (const auto& stem : *stems.getArray())
    {
        if (!stem.isString() || !isValidStemName(stem.toString()))
            return std::nullopt;
        set.stems.add(stem.toString());
    }
    if (const auto* models = field(value, "models").getArray())
        for (const auto& model : *models)
            set.models.push_back({stringField(model, "name").value_or(juce::String()), stringField(model, "licence").value_or(juce::String())});
    return set;
}

ServiceLimits parseLimits(const juce::var& limits)
{
    ServiceLimits parsed;
    parsed.maxSeconds = numberField(limits, "max_seconds").value_or(0);
    parsed.maxUploadBytes = intField(limits, "max_upload_bytes").value_or(0);
    parsed.chunkBytes = intField(limits, "chunk_bytes").value_or(0);
    if (const auto* formats = field(limits, "formats").getArray())
        for (const auto& format : *formats)
            parsed.formats.add(format.toString());
    if (const auto* channels = field(limits, "channels").getArray())
        for (const auto& count : *channels)
            parsed.channels.push_back((int) count);
    parsed.outputSampleRate = (int) intField(limits, "output_sample_rate").value_or(0);
    parsed.uploadIdleSeconds = (int) intField(limits, "upload_idle_seconds").value_or(0);
    parsed.jobTimeoutSeconds = (int) intField(limits, "job_timeout_seconds").value_or(0);
    parsed.resultTtlSeconds = (int) intField(limits, "result_ttl_seconds").value_or(0);
    parsed.maxQueuedJobs = (int) intField(limits, "max_queued_jobs").value_or(0);
    return parsed;
}

// ---- job status ---------------------------------------------------------------------------------

const juce::StringArray& jobStates()
{
    static const juce::StringArray states{"uploading", "queued", "running", "done", "failed", "cancelled"};
    return states;
}

bool isTerminal(const juce::String& state) { return state == "done" || state == "failed" || state == "cancelled"; }

std::optional<ServiceError> parseErrorObject(const juce::var& error, int status)
{
    const auto code = stringField(error, "code");
    const auto message = stringField(error, "message");
    const auto transient = boolField(error, "transient");
    if (!code || !message || !transient)
        return std::nullopt;
    return makeError(printableLine(*code, 64), printableLine(*message, 500), *transient, status);
}

std::optional<juce::String> parseResult(const juce::var& result, JobStatus& status)
{
    const auto* files = field(result, "files").getArray();
    const auto* names = field(result, "stem_names").getArray();
    if (files == nullptr || files->size() != stemCount || names == nullptr || names->size() != stemCount)
        return "result.files and result.stem_names must list four stems";
    for (int i = 0; i < stemCount; ++i)
    {
        const auto& entry = files->getReference(i);
        StemFile file;
        file.number = (int) intField(entry, "n").value_or(0);
        file.name = stringField(entry, "name").value_or(juce::String());
        file.bytes = intField(entry, "bytes").value_or(-1);
        file.sha256 = stringField(entry, "sha256").value_or(juce::String());
        if (file.number != i + 1)
            return "result.files must be numbered 1 to 4 in bus order";
        if (!isValidStemName(file.name) || file.name != names->getReference(i).toString())
            return "stem " + juce::String(i + 1) + " has no valid name";
        if (file.bytes < 0 || !isLowerHexSha256(file.sha256))
            return "stem " + juce::String(i + 1) + " has no valid size or sha256";
        status.files.push_back(file);
    }
    status.gpuSeconds = numberField(result, "gpu_seconds");
    status.gpu = printableLine(stringField(result, "gpu").value_or(juce::String()), 64);
    return std::nullopt;
}

// partial_analysis or result.analysis where it is an object; nullopt where it is null or absent.
std::optional<AnalysisDocument> parseAnalysisDocument(const juce::var& value, bool& broken)
{
    if (!isObject(value))
        return std::nullopt;
    AnalysisDocument document;
    document.bytes = intField(value, "bytes").value_or(-1);
    document.sha256 = stringField(value, "sha256").value_or(juce::String());
    document.events = (int) intField(value, "events").value_or(0);
    broken = document.bytes <= 0 || !isLowerHexSha256(document.sha256);
    return document;
}
} // namespace

// ---- public pure functions --------------------------------------------------------------------------

namespace
{
// The URL without "user:password@": what may be shown and logged.
juce::String withoutUserInfo(const juce::String& url)
{
    const auto schemeEnd = url.indexOf("://");
    if (schemeEnd < 0)
        return url;
    const auto authorityStart = schemeEnd + 3;
    auto authorityEnd = url.indexOfChar(authorityStart, '/');
    if (authorityEnd < 0)
        authorityEnd = url.length();
    const auto at = url.substring(authorityStart, authorityEnd).lastIndexOfChar('@');
    if (at < 0)
        return url;
    return url.substring(0, authorityStart) + url.substring(authorityStart + at + 1);
}
} // namespace

juce::String ServiceEndpoint::toString() const
{
    return withoutUserInfo(baseUrl) + (token.isEmpty() ? " (no token)" : " (token set, hidden)");
}

const ModelSetInfo* ServiceInfo::findModelSet(const juce::String& name) const
{
    for (const auto& set : modelSets)
        if (set.name == name)
            return &set;
    return nullptr;
}

juce::String ServiceInfo::separatorVersion() const
{
    auto version = imageVersion;
    if (imageRevision.isNotEmpty())
        version << " (" << imageRevision << ")";
    return printableLine(version, longestSeparatorVersion);
}

std::variant<ServiceInfo, ServiceError> parseServiceInfo(const juce::String& json)
{
    const auto root = parseJson(json);
    const auto api = field(root, "api");
    const auto major = intField(api, "major");
    const auto minor = intField(api, "minor");
    if (!isObject(root) || !major || !minor)
        return badResponse("/v1/info has no api.major and api.minor");

    ServiceInfo info;
    info.apiMajor = (int) *major;
    info.apiMinor = (int) *minor;
    // Under another major nothing else is known to mean the same; checkCompatible refuses it.
    if (info.apiMajor != separationApiMajor)
        return info;

    const auto image = field(root, "image");
    const auto version = stringField(image, "version");
    const auto revision = stringField(image, "revision");
    if (!version || !revision)
        return badResponse("/v1/info has no image.version and image.revision");
    info.imageVersion = *version;
    info.imageRevision = *revision;
    info.msstCommit = stringField(image, "msst_commit").value_or(juce::String());

    const auto device = field(root, "device");
    info.deviceKind = stringField(device, "kind").value_or(juce::String());
    info.deviceName = stringField(device, "name").value_or(juce::String());
    info.deviceMemoryGb = numberField(device, "memory_gb");

    const auto* sets = field(root, "model_sets").getArray();
    if (sets == nullptr)
        return badResponse("/v1/info has no model_sets");
    for (const auto& value : *sets)
    {
        auto set = parseModelSet(value);
        if (!set)
            return badResponse("/v1/info lists a model set without a name, four valid stem names or checkpoint runs");
        info.modelSets.push_back(std::move(*set));
    }

    info.limits = parseLimits(field(root, "limits"));
    if (info.limits.chunkBytes <= 0 || info.limits.maxUploadBytes <= 0)
        return badResponse("/v1/info has no positive limits.chunk_bytes and limits.max_upload_bytes");

    const auto hint = field(root, "cost_hint");
    info.costHint.gpuSecondsPerAudioSecondPerRun = numberField(hint, "gpu_seconds_per_audio_second_per_run").value_or(0);
    info.costHint.measured = boolField(hint, "measured").value_or(false);
    return info;
}

ServiceError serviceErrorFrom(int httpStatus, const juce::String& body)
{
    if (auto parsed = parseErrorObject(field(parseJson(body), "error"), httpStatus))
        return *parsed;

    switch (httpStatus)
    {
        case 401: return makeError(codeUnauthorized, "missing or wrong token", false, httpStatus);
        case 404: return makeError("not_found", "not found", false, httpStatus);
        case 429: return makeError("busy", "the server is busy", true, httpStatus);
        case 500: return makeError("internal", "internal server error", true, httpStatus);
        case 503: return makeError("warming_up", "the server is not ready", true, httpStatus);
        case 507: return makeError("no_space", "the server is out of disk space", true, httpStatus);
        default: break;
    }
    const bool transient = httpStatus == 408 || httpStatus == 425 || httpStatus >= 500;
    return makeError("http_" + juce::String(httpStatus), "HTTP status " + juce::String(httpStatus), transient,
                     httpStatus);
}

std::optional<ServiceError> checkCompatible(const ServiceInfo& info, int builtForMinor)
{
    if (info.apiMajor == separationApiMajor && info.apiMinor >= builtForMinor)
        return std::nullopt;

    const auto needed = juce::String(separationApiMajor) + "." + juce::String(builtForMinor);
    const auto offered = juce::String(info.apiMajor) + "." + juce::String(info.apiMinor);
    const bool tooOld = info.apiMajor < separationApiMajor
                        || (info.apiMajor == separationApiMajor && info.apiMinor < builtForMinor);
    return makeError(serviceerror::incompatible,
                     juce::String("the separation server is too ") + (tooOld ? "old" : "new") + " for this Tunes: it speaks API "
                         + offered + ", this Tunes needs API " + needed + " or a later " + juce::String(separationApiMajor)
                         + ".x; run image " + minimumSeparationImage + " or newer of the same major"
                         + (tooOld ? "" : ", or update Tunes"));
}

bool isValidStemName(const juce::String& name)
{
    return name.isNotEmpty() && name.length() <= 16 && name.containsOnly("abcdefghijklmnopqrstuvwxyz");
}

juce::String stemFileNameFor(int number, const juce::String& name)
{
    return juce::String(number) + " - " + name + ".flac";
}

std::variant<JobStatus, ServiceError> parseJobStatus(const juce::String& json, JobKind kind)
{
    const auto root = parseJson(json);
    JobStatus status;
    status.job = stringField(root, "job").value_or(juce::String());
    status.state = stringField(root, "state").value_or(juce::String());
    if (!isValidJobId(status.job) || !jobStates().contains(status.state))
        return badResponse("the job status has no valid job id and state");

    status.stage = printableLine(stringField(root, "stage").value_or(juce::String()), 200);
    status.progress = juce::jlimit(0.0, 1.0, numberField(root, "progress").value_or(0));
    if (const auto position = intField(root, "queue_position"))
        status.queuePosition = (int) *position;
    status.uploadOffset = intField(root, "upload_offset").value_or(0);
    status.audioSeconds = numberField(root, "audio_seconds");
    status.modelSet = stringField(root, "model_set").value_or(juce::String());

    if (status.state == "done" && kind == JobKind::analyze)
        status.gpuSeconds = numberField(field(root, "result"), "gpu_seconds");
    else if (status.state == "done")
        if (const auto problem = parseResult(field(root, "result"), status))
            return badResponse(*problem);
    bool broken = false;
    if (status.state == "done")
        status.finalAnalysis = parseAnalysisDocument(field(field(root, "result"), "analysis"), broken);
    if (status.state == "running")
        status.partialAnalysis = parseAnalysisDocument(field(root, "partial_analysis"), broken);
    if (broken)
        return badResponse("an analysis in the job status has no valid size or sha256");
    if (status.state == "failed" || status.state == "cancelled")
    {
        status.error = parseErrorObject(field(root, "error"), 0);
        if (!status.error)
            return badResponse("a " + status.state + " job has no error object");
    }
    return status;
}

ClientTiming ClientTiming::realTime()
{
    ClientTiming timing;
    timing.wait = [](int ms, const StopFn& stop) {
        const auto until = juce::Time::getMillisecondCounterHiRes() + ms;
        while (juce::Time::getMillisecondCounterHiRes() < until)
        {
            if (stop && stop())
                return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return !(stop && stop());
    };
    timing.nowMs = [] { return juce::Time::currentTimeMillis(); };
    return timing;
}

// ---- the protocol -----------------------------------------------------------------------------------

namespace
{
// Thrown inside one call and caught at its top: the error that ends it.
struct Failure
{
    ServiceError error;
};

// unknown_job or checksum_mismatch: this job is gone, a fresh one may succeed.
struct JobGone
{
    ServiceError error;
};

const char* methodName(HttpRequest::Method method)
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

const char* transportErrorName(TransportError error)
{
    switch (error)
    {
        case TransportError::none: return "none";
        case TransportError::connectFailed: return "connect failed";
        case TransportError::timedOut: return "timed out";
        case TransportError::connectionLost: return "connection lost";
        case TransportError::tlsFailed: return "TLS failed";
        case TransportError::refusedUrl: return "URL refused";
        case TransportError::redirectRefused: return "redirect refused";
        case TransportError::rangeIgnored: return "Range ignored";
        case TransportError::localFile: return "local file";
        case TransportError::aborted: return "aborted";
        case TransportError::internal: return "internal";
    }
    return "?";
}

std::optional<int64> headerInt(const HttpResponse& response, const std::string& name)
{
    const auto value = response.header(name);
    if (!value || value->empty() || value->size() > 18
        || value->find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    return std::stoll(*value);
}

// HTTP and the transport below one service conversation: the token on every request but health,
// the stop flag on every transfer, retries, waits, and the log.
class Session
{
public:
    Session(HttpTransport& t, const ServiceEndpoint& e, const ClientTiming& ti, const LogFn& l, StopFn s)
        : transport(t), endpoint(e), timing(ti), log(l), stop(std::move(s))
    {
    }

    Session withoutStop() const { return Session(transport, endpoint, timing, log, {}); }

    juce::String redact(juce::String text) const
    {
        if (endpoint.token.isNotEmpty())
            text = text.replace(endpoint.token, "[token]");
        const auto shown = withoutUserInfo(endpoint.baseUrl);
        if (shown != endpoint.baseUrl)
            text = text.replace(endpoint.baseUrl, shown);
        return text;
    }

    juce::String shownBase() const { return withoutUserInfo(endpoint.baseUrl); }

    bool stopRequested() const { return stop && stop(); }

    void checkStop() const
    {
        if (stopRequested())
            throw Failure{makeError(serviceerror::cancelled, "cancelled")};
    }

    HttpRequest request(HttpRequest::Method method, const juce::String& path) const
    {
        HttpRequest r;
        r.method = method;
        auto base = endpoint.baseUrl;
        while (base.endsWithChar('/'))
            base = base.dropLastCharacters(1);
        r.url = (base + path).toStdString();
        return r;
    }

    HttpResponse once(HttpRequest r, bool withToken = true)
    {
        checkStop();
        if (withToken && endpoint.token.isNotEmpty())
            r.headers.emplace_back("Authorization", ("Bearer " + endpoint.token).toStdString());
        r.keepGoing = [this](int64, int64) { return !stopRequested(); };
        auto response = transport.send(r);
        logExchange(r, response);
        if (response.error == TransportError::aborted)
        {
            checkStop();
            throw Failure{makeError(serviceerror::transport, "the transfer was aborted")};
        }
        return response;
    }

    // One request, again after transient errors: the ok answer, or a throw.
    HttpResponse retried(const std::function<HttpRequest()>& make, bool withToken = true)
    {
        for (int attempt = 1;; ++attempt)
        {
            const auto r = make();
            auto response = once(r, withToken);
            if (outcomeOf(response) == HttpOutcome::ok)
                return response;
            const auto error = errorOf(response, r.method);
            if (error.code == codeUnknownJob || error.code == codeChecksumMismatch)
                throw JobGone{error};
            if (!error.transient || attempt == attemptsPerRequest)
                throw Failure{error};
            waitBeforeRetry(attempt, response);
        }
    }

    ServiceError errorOf(const HttpResponse& response, HttpRequest::Method method) const
    {
        if (response.error != TransportError::none)
            return transportError(response);
        auto error = serviceErrorFrom(response.status, juce::String::fromUTF8(response.body.data(), (int) response.body.size()));
        // HEAD answers carry no body: on a job path, 404 can only mean the job (api-v1.md 3.5).
        if (method == HttpRequest::Method::head && response.body.empty() && response.status == 404)
            error = makeError(codeUnknownJob, "the job is gone", true, 404);
        if (error.code == codeUnauthorized)
            error.message = "the separation server rejected the token: set it with 'a3tunes token set' or in Settings";
        error.message = redact(error.message);
        return error;
    }

    // After failure number `failures` (1, 2): 1 s, 2 s, or a longer Retry-After, never above the cap.
    void waitBeforeRetry(int failures, const HttpResponse& response)
    {
        int64 ms = (int64) timing.firstRetryWaitMs << (failures - 1);
        if (const auto retryAfter = headerInt(response, "retry-after"))
            ms = std::max<int64>(ms, *retryAfter * 1000);
        pause((int) std::min<int64>(ms, timing.longestWaitMs));
    }

    void pause(int ms)
    {
        if (!timing.wait(ms, stop))
            checkStop();
        checkStop();
    }

    int64 now() const { return timing.nowMs(); }

private:
    ServiceError transportError(const HttpResponse& response) const
    {
        const auto said = redact(juce::String(response.errorText));
        switch (response.error)
        {
            case TransportError::connectFailed:
            case TransportError::timedOut:
            case TransportError::connectionLost:
                return makeError(serviceerror::unreachable,
                                 "the separation server at " + shownBase() + " cannot be reached ("
                                     + transportErrorName(response.error) + "): " + said,
                                 true, response.status);
            case TransportError::tlsFailed:
                return makeError(serviceerror::tls, "the TLS check of " + shownBase() + " failed: " + said);
            case TransportError::localFile:
                return makeError(serviceerror::localFile, said);
            case TransportError::rangeIgnored:
                return badResponse("a stem piece came back without 206");
            default:
                return makeError(serviceerror::transport, "the request to " + shownBase() + " failed ("
                                                              + transportErrorName(response.error) + "): " + said);
        }
    }

    void logExchange(const HttpRequest& r, const HttpResponse& response) const
    {
        if (!log)
            return;
        auto line = juce::String(methodName(r.method)) + " " + juce::String(r.url).fromFirstOccurrenceOf("/v1/", true, false);
        if (r.bodyFromFile)
            line << " bytes " << r.bodyFromFile->offset << "+" << r.bodyFromFile->length;
        if (r.range)
            line << " range " << r.range->first << "-" << r.range->last;
        line << " -> ";
        if (response.error != TransportError::none)
            line << transportErrorName(response.error);
        else
            line << response.status;
        log(redact(line));
    }

    HttpTransport& transport;
    const ServiceEndpoint& endpoint;
    const ClientTiming& timing;
    const LogFn& log;
    StopFn stop;
};

std::variant<ServiceInfo, ServiceError> fetchInfo(Session& session)
{
    const auto response = session.retried([&] { return session.request(HttpRequest::Method::get, "/v1/info"); });
    auto parsed = parseServiceInfo(juce::String::fromUTF8(response.body.data(), (int) response.body.size()));
    if (auto* info = std::get_if<ServiceInfo>(&parsed))
        if (auto refused = checkCompatible(*info))
            return *refused;
    return parsed;
}

// What the client believes the file is, from its first bytes (audio_io.ACCEPTED_HEADER_FORMATS).
juce::String uploadFormatOf(const juce::File& input)
{
    juce::FileInputStream stream(input);
    char head[12] = {};
    if (!stream.openedOk() || stream.read(head, sizeof head) != (int) sizeof head)
        return {};
    const std::string magic(head, 4), kind(head + 8, 4);
    if (magic == "fLaC")
        return "flac";
    if ((magic == "RIFF" && kind == "WAVE") || magic == "RF64")
        return "wav";
    if (magic == "FORM" && (kind == "AIFF" || kind == "AIFC"))
        return "aiff";
    return {};
}

juce::String sha256Of(const juce::File& file) { return juce::SHA256(file).toHexString(); }


struct CreatedJob
{
    juce::String id, state;
    int64 chunkBytes = 0;
    int64 uploadOffset = 0;
};

const juce::String codeWrongState = "wrong_state";

// One prepareTrack() or analyze() call: the same job protocol, two kinds of result.
class Run
{
public:
    Run(Session& s, const PrepareJob& j, const ClientTiming& t, const ProgressFn& p, JobKind k, GridFn grid = {},
        juce::StringArray stems = {})
        : session(s), job(j), timing(t), progress(p), kind(k), onGrid(std::move(grid)), analyzeStems(std::move(stems))
    {
    }

    PrepareOutcome go()
    {
        try
        {
            runToTheEnd();
            return outcome;
        }
        catch (const Failure& failure)
        {
            return failed(failure.error);
        }
        catch (const JobGone& gone)
        {
            return failed(gone.error);
        }
    }

    juce::String serverVersion() const { return info.separatorVersion(); }

private:
    void runToTheEnd()
    {
        prepareLocally();
        bool freshJobUsed = false;
        for (int jobAttempt = 1;; )
        {
            try
            {
                const auto status = runJob();
                if (status.state == "done")
                {
                    finishDone(status);
                    deleteJob();
                    finish();
                    return;
                }
                const auto error = status.error.value_or(makeError("failed", "the job failed"));
                if (!error.transient || jobAttempt == attemptsPerRequest)
                    throw Failure{error};
                deleteJob();
                session.pause(timing.firstRetryWaitMs << (jobAttempt - 1));
                ++jobAttempt;
            }
            catch (const JobGone& gone)
            {
                if (freshJobUsed)
                    throw;
                freshJobUsed = true;
                removeWritten();
                jobId.clear();
            }
        }
    }

    void finishDone(const JobStatus& status)
    {
        if (kind == JobKind::analyze)
        {
            report("download", 0.0, {});
            outcome.analysis = fetchAnalysis();
            outcome.gpuSeconds = status.gpuSeconds;
            report("download", 1.0, {});
            return;
        }
        if (!status.finalAnalysis)
            throw Failure{badResponse("a finished prepare job names no result.analysis")};
        // The job finished before a poll saw its grid: the final document is the grid too.
        if (!outcome.gridTaken)
            handOverGrid(fetchAnalysis());
        outcome.analysis = fetchAnalysis();
        if (!outcome.analysis.complete)
            throw Failure{badResponse("the final analysis of a finished prepare job says complete false")};
        download(status);
    }

    void prepareLocally()
    {
        session.checkStop();
        if (!job.input.existsAsFile())
            throw Failure{makeError(serviceerror::localFile, "no input file " + job.input.getFullPathName())};
        size = job.input.getSize();
        format = uploadFormatOf(job.input);
        if (size <= 0 || format.isEmpty())
            throw Failure{makeError("unsupported_format", job.input.getFullPathName() + " is no FLAC, WAV or AIFF file")};
        if (kind == JobKind::prepare && !job.workDir.createDirectory())
            throw Failure{makeError(serviceerror::localFile, "cannot create " + job.workDir.getFullPathName())};

        const auto health = session.retried([&] { return session.request(HttpRequest::Method::get, "/v1/health"); }, false);
        if (!(bool) field(parseJson(juce::String::fromUTF8(health.body.data(), (int) health.body.size())), "ok"))
            throw Failure{badResponse("no A3 separation server answers /v1/health at " + session.shownBase())};

        auto fetched = fetchInfo(session);
        if (auto* error = std::get_if<ServiceError>(&fetched))
            throw Failure{*error};
        info = std::get<ServiceInfo>(fetched);
        if (kind == JobKind::prepare && info.findModelSet(job.models) == nullptr)
            throw Failure{makeError("unknown_model_set", "the separation server has no model set '" + job.models + "'")};
        if (size > info.limits.maxUploadBytes)
            throw Failure{makeError("too_large", job.input.getFileName() + " is larger than the server takes ("
                                                     + juce::String(info.limits.maxUploadBytes / (1024 * 1024)) + " MiB)")};
        sha256 = sha256Of(job.input);
        session.checkStop();
    }

    // Creates (or finds) the job, uploads and starts it, and polls it to a terminal state.
    JobStatus runJob()
    {
        const auto created = createJob();
        jobId = created.id;
        chunkBytes = std::min(created.chunkBytes, info.limits.chunkBytes);
        if (timing.chunkBytesCap > 0)
            chunkBytes = std::min(chunkBytes, timing.chunkBytesCap);

        if (created.state == "uploading")
        {
            upload(created.uploadOffset);
            return poll(startJob());
        }
        return poll(fetchStatus());
    }

    CreatedJob createJob()
    {
        auto body = std::make_unique<juce::DynamicObject>();
        if (kind == JobKind::analyze)
        {
            body->setProperty("kind", "analyze");
            if (!analyzeStems.isEmpty())
            {
                juce::Array<juce::var> names;
                for (const auto& name : analyzeStems)
                    names.add(name);
                body->setProperty("stems", names);
            }
        }
        else
        {
            body->setProperty("kind", "prepare");
            body->setProperty("model_set", job.models);
            body->setProperty("stems", juce::var());
        }
        body->setProperty("bytes", size);
        body->setProperty("sha256", sha256);
        body->setProperty("format", format);
        const auto json = juce::JSON::toString(juce::var(body.release()), true).toStdString();

        const auto response = session.retried([&] {
            auto r = session.request(HttpRequest::Method::post, "/v1/jobs");
            r.headers = {{"Content-Type", "application/json"},
                         {"Idempotency-Key", (sha256 + ":" + idempotencySuffix()).toStdString()}};
            r.body = json;
            return r;
        });
        const auto root = parseJson(juce::String::fromUTF8(response.body.data(), (int) response.body.size()));
        CreatedJob created;
        created.id = stringField(root, "job").value_or(juce::String());
        created.state = stringField(root, "state").value_or(juce::String());
        created.chunkBytes = intField(root, "chunk_bytes").value_or(0);
        created.uploadOffset = intField(root, "upload_offset").value_or(-1);
        if (!isValidJobId(created.id) || !jobStates().contains(created.state) || created.chunkBytes <= 0
            || created.uploadOffset < 0 || created.uploadOffset > size)
            throw Failure{badResponse("POST /v1/jobs answered without a valid job")};
        return created;
    }

    juce::String jobPath(const juce::String& rest = {}) const { return "/v1/jobs/" + jobId + rest; }

    // api-v1.md section 6: "<sha256>:prepare:<model_set>" and "<sha256>:analyze", so the two jobs of one
    // upload are never taken for each other.
    juce::String idempotencySuffix() const
    {
        return kind == JobKind::analyze ? juce::String("analyze") : "prepare:" + job.models;
    }

    // GET .../analysis, read strictly. Its `complete` says whether it is the grid or the final document; the
    // ETag is not compared, the strict reading is the check.
    analyze::Result fetchAnalysis()
    {
        const auto response = session.retried([&] { return session.request(HttpRequest::Method::get, jobPath("/analysis")); });
        return analysisFrom(response);
    }

    static analyze::Result analysisFrom(const HttpResponse& response)
    {
        auto parsed = analyze::parse(juce::String::fromUTF8(response.body.data(), (int) response.body.size()));
        if (const auto* refused = std::get_if<juce::String>(&parsed))
            throw Failure{badResponse("GET .../analysis: " + *refused)};
        return std::get<analyze::Result>(std::move(parsed));
    }

    // The grid of a running prepare job, once its status names one. A 409 (the job moved on between the two
    // requests) waits for the next poll.
    void takePartialGrid(const JobStatus& status)
    {
        if (kind != JobKind::prepare || outcome.gridTaken || !status.partialAnalysis)
            return;
        auto r = session.request(HttpRequest::Method::get, jobPath("/analysis"));
        const auto response = session.once(r);
        if (outcomeOf(response) != HttpOutcome::ok)
        {
            const auto error = session.errorOf(response, r.method);
            if (error.code == codeWrongState || error.transient)
                return;
            throw Failure{error};
        }
        // Another ETag than the status named: the job reached done in between, and this is the final document.
        handOverGrid(analysisFrom(response));
    }

    void handOverGrid(const analyze::Result& grid)
    {
        report("grid", 1.0, {});
        if (onGrid)
            if (const auto refused = onGrid(grid); refused.isNotEmpty())
                throw Failure{makeError(serviceerror::localFile, refused)};
        outcome.gridTaken = true;
        session.checkStop();
    }

    void upload(int64 from)
    {
        int64 offset = from;
        int failures = 0;
        while (offset < size)
        {
            report("upload", (double) offset / (double) size, {});
            const auto length = std::min(chunkBytes, size - offset);
            auto r = session.request(HttpRequest::Method::put, jobPath("/upload"));
            r.headers = {{"Content-Type", "application/octet-stream"},
                         {"Content-Range", "bytes " + std::to_string(offset) + "-" + std::to_string(offset + length - 1)
                                               + "/" + std::to_string(size)}};
            r.bodyFromFile = HttpRequest::FileSlice{job.input.getFullPathName().toStdString(), offset, length};
            const auto response = session.once(r);
            if (outcomeOf(response) == HttpOutcome::ok)
            {
                const auto next = headerInt(response, "upload-offset");
                if (!next || *next <= offset || *next > size)
                    throw Failure{badResponse("an upload answer has no valid Upload-Offset")};
                offset = *next;
                failures = 0;
                continue;
            }

            const auto error = session.errorOf(response, r.method);
            if (error.code == codeUnknownJob)
                throw JobGone{error};
            if (!error.transient || ++failures == attemptsPerRequest)
                throw Failure{error};
            if (error.code == codeOffsetMismatch)
            {
                const auto told = headerInt(response, "upload-offset");
                if (!told || *told > size)
                    throw Failure{badResponse("offset_mismatch without a valid Upload-Offset")};
                offset = *told;
                continue;
            }
            session.waitBeforeRetry(failures, response);
            offset = uploadedSoFar();
        }
        report("upload", 1.0, {});
    }

    int64 uploadedSoFar()
    {
        const auto response = session.retried([&] { return session.request(HttpRequest::Method::head, jobPath("/upload")); });
        const auto offset = headerInt(response, "upload-offset");
        if (!offset || *offset > size)
            throw Failure{badResponse("HEAD .../upload has no valid Upload-Offset")};
        return *offset;
    }

    JobStatus statusFrom(const HttpResponse& response) const
    {
        auto parsed = parseJobStatus(juce::String::fromUTF8(response.body.data(), (int) response.body.size()), kind);
        if (auto* error = std::get_if<ServiceError>(&parsed))
            throw Failure{*error};
        auto status = std::get<JobStatus>(parsed);
        if (status.job != jobId)
            throw Failure{badResponse("the status names another job")};
        return status;
    }

    JobStatus startJob()
    {
        return statusFrom(session.retried([&] { return session.request(HttpRequest::Method::post, jobPath("/start")); }));
    }

    JobStatus fetchStatus()
    {
        return statusFrom(session.retried([&] { return session.request(HttpRequest::Method::get, jobPath()); }));
    }

    JobStatus poll(JobStatus status)
    {
        const auto giveUpAt = session.now() + timing.giveUpMs;
        lastState = status.state;
        while (true)
        {
            reportStatus(status);
            if (isTerminal(status.state))
                return status;
            takePartialGrid(status);
            if (session.now() >= giveUpAt)
                throw Failure{makeError(serviceerror::timedOut, juce::String(kind == JobKind::analyze ? "the analysis" : "the job")
                                                                    + " did not finish within "
                                                                    + juce::String(timing.giveUpMs / 60000) + " min")};
            session.pause(status.state == "queued" ? timing.pollQueuedMs : timing.pollRunningMs);
            status = fetchStatus();
            lastState = status.state;
        }
    }

    void reportStatus(const JobStatus& status)
    {
        if (status.state == "queued")
            report("queued", 0, status.queuePosition ? "queued, " + juce::String(*status.queuePosition) + " ahead"
                                                     : juce::String("queued"));
        else if (status.state == "running" || status.state == "done")
            report("running", status.progress, status.stage);
    }

    void download(const JobStatus& status)
    {
        int64 total = 0;
        for (const auto& file : status.files)
            total += file.bytes;
        downloadTotal = std::max<int64>(total, 1);
        downloaded = 0;

        for (const auto& file : status.files)
        {
            const auto target = job.workDir.getChildFile(stemFileNameFor(file.number, file.name));
            const auto part = job.workDir.getChildFile(target.getFileName() + ".part");
            if (target.exists() || part.exists())
                throw Failure{makeError(serviceerror::localFile, target.getFullPathName() + " already exists")};
            remember(part);
            fetchVerified(part, file);
            if (!part.moveFileTo(target))
                throw Failure{makeError(serviceerror::localFile, "cannot rename " + part.getFullPathName())};
            remember(target);
            outcome.stems[(size_t) file.number - 1] = target;
        }
        outcome.gpuSeconds = status.gpuSeconds;
        report("download", 1.0, {});
    }

    // A stem that does not match its sha256 is fetched once more from the start: the separation
    // is paid already, a transfer error is not a reason to pay again.
    void fetchVerified(const juce::File& part, const StemFile& file)
    {
        const auto before = downloaded;
        for (int attempt = 1;; ++attempt)
        {
            fetch(part, file);
            if (part.getSize() == file.bytes && sha256Of(part) == file.sha256)
                return;
            part.deleteFile();
            downloaded = before;
            if (attempt == 2)
                throw Failure{makeError(serviceerror::stemChecksum, "stem " + juce::String(file.number) + " ("
                                                                        + file.name
                                                                        + ") does not match the server's sha256, twice")};
        }
    }

    void fetch(const juce::File& part, const StemFile& file)
    {
        if (!part.create())
            throw Failure{makeError(serviceerror::localFile, "cannot create " + part.getFullPathName())};
        int64 got = 0;
        int failures = 0;
        while (got < file.bytes)
        {
            auto r = session.request(HttpRequest::Method::get, jobPath("/stems/" + juce::String(file.number)));
            r.range = HttpRequest::ByteRange{got, got + chunkBytes - 1};
            r.responseTo = HttpRequest::FileSink{part.getFullPathName().toStdString(), got};
            const auto response = session.once(r);
            if (outcomeOf(response) == HttpOutcome::ok)
            {
                checkPiece(response, got, file.bytes);
                got += response.bodyBytes;
                downloaded += response.bodyBytes;
                failures = 0;
                report("download", (double) downloaded / (double) downloadTotal, {});
                continue;
            }

            if (response.status == 206 && response.bodyBytes > 0)
            {
                got += response.bodyBytes; // what landed before the connection broke stays
                downloaded += response.bodyBytes;
            }
            const auto error = session.errorOf(response, r.method);
            if (error.code == codeUnknownJob)
                throw JobGone{error};
            const bool restart = error.code == codeRangeNotSatisfiable;
            if ((!error.transient && !restart) || ++failures == attemptsPerRequest)
                throw Failure{error};
            if (restart)
            {
                downloaded -= got;
                got = 0;
                part.replaceWithData(nullptr, 0);
            }
            session.waitBeforeRetry(failures, response);
        }
        if (got != file.bytes)
            throw Failure{badResponse("stem " + juce::String(file.number) + " is longer than announced")};
    }

    static void checkPiece(const HttpResponse& response, int64 first, int64 size)
    {
        const auto range = juce::String(response.header("content-range").value_or(""));
        const auto expected = "bytes " + juce::String(first) + "-" + juce::String(first + response.bodyBytes - 1) + "/"
                              + juce::String(size);
        if (response.status != 206 || response.bodyBytes <= 0 || range != expected)
            throw Failure{badResponse("a stem piece came back with Content-Range '" + range + "', expected '" + expected + "'")};
    }

    void finish()
    {
        outcome.ok = true;
        outcome.source.method = "a3-stem-separator";
        outcome.source.modelSet = job.models;
        outcome.source.separatorVersion = info.separatorVersion();
        outcome.source.createdAt = utcTimestamp(juce::Time::getCurrentTime());
        written.clear(); // the stems are the caller's now
    }

    PrepareOutcome failed(const ServiceError& error)
    {
        removeWritten();
        // A finished job whose download broke stays on the server until its TTL: a new run finds it
        // by its idempotency key and downloads the stems without paying for them again.
        const bool keepForRetry = error.transient && lastState == "done" && jobId.isNotEmpty();
        if (!keepForRetry)
            deleteJob();

        PrepareOutcome result;
        result.gridTaken = outcome.gridTaken;
        result.errorCode = error.code;
        result.error = session.redact(error.message);
        if (keepForRetry && info.limits.resultTtlSeconds > 0)
            result.error << " (the server keeps the separated stems for up to " << info.limits.resultTtlSeconds / 60
                         << " min: running again in that time downloads them without a new separation)";
        return result;
    }

    // Best effort and never stopped: the job is freed even after a stop, and a failure to free
    // it changes nothing for the caller.
    void deleteJob()
    {
        if (jobId.isEmpty())
            return;
        auto r = session.request(HttpRequest::Method::del, jobPath());
        jobId.clear();
        try
        {
            session.withoutStop().once(r);
        }
        catch (const Failure&)
        {
        }
    }

    void remember(const juce::File& file) { written.push_back(file); }

    void removeWritten()
    {
        for (const auto& file : written)
            file.deleteFile();
        written.clear();
    }

    void report(const juce::String& stage, double fraction, const juce::String& detail)
    {
        if (progress)
            progress({stage, juce::jlimit(0.0, 1.0, fraction), session.redact(detail)});
    }

    Session& session;
    const PrepareJob& job;
    const ClientTiming& timing;
    const ProgressFn& progress;
    JobKind kind;
    GridFn onGrid;
    juce::StringArray analyzeStems; // analyze only: the upload's channel pairs by name; empty for the mix

    ServiceInfo info;
    int64 size = 0;
    juce::String format, sha256;
    juce::String jobId, lastState;
    int64 chunkBytes = 0;
    int64 downloadTotal = 1, downloaded = 0;
    std::vector<juce::File> written;
    PrepareOutcome outcome;
};
} // namespace

HttpSeparationClient::HttpSeparationClient(HttpTransport& t, ServiceEndpoint e, ClientTiming ti, LogFn l)
    : transport(t), endpoint(std::move(e)), timing(std::move(ti)), log(std::move(l))
{
}

std::variant<ServiceInfo, ServiceError> HttpSeparationClient::info()
{
    Session session(transport, endpoint, timing, log, {});
    try
    {
        return fetchInfo(session);
    }
    catch (const Failure& failure)
    {
        return failure.error;
    }
    catch (const JobGone& gone)
    {
        return gone.error;
    }
}

PrepareOutcome HttpSeparationClient::prepareTrack(const PrepareJob& job, const GridFn& onGrid,
                                                  const ProgressFn& progress, const StopFn& stop)
{
    Session session(transport, endpoint, timing, log, stop);
    return Run(session, job, timing, progress, JobKind::prepare, onGrid).go();
}

AnalyzeOutcome SeparationClient::analyze(const juce::File&, const juce::StringArray&, const ProgressFn&, const StopFn&)
{
    AnalyzeOutcome outcome;
    outcome.errorCode = serviceerror::incompatible;
    outcome.error = "this separation client does not speak the analyze job";
    return outcome;
}

AnalyzeOutcome HttpSeparationClient::analyze(const juce::File& input, const juce::StringArray& stems,
                                             const ProgressFn& progress, const StopFn& stop)
{
    Session session(transport, endpoint, timing, log, stop);
    PrepareJob job;
    job.input = input;
    Run run(session, job, timing, progress, JobKind::analyze, {}, stems);
    const auto ended = run.go();

    AnalyzeOutcome outcome;
    outcome.ok = ended.ok;
    outcome.error = ended.error;
    outcome.errorCode = ended.errorCode;
    if (ended.ok)
    {
        outcome.result = ended.analysis;
        outcome.gpuSeconds = ended.gpuSeconds;
        outcome.analyzerVersion = run.serverVersion();
    }
    return outcome;
}

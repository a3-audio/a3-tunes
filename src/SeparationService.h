// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The client of the A3 stem separation service, HTTP API v1 (a3-stem-separator's
// service/api-v1.md is the contract; Plan 13.6 D). prepare and the GUI job see only
// SeparationClient; HttpSeparationClient speaks the protocol over an HttpTransport.
#pragma once

#include "AnalyzeResult.h"
#include "HttpTransport.h"
#include "Separator.h" // SeparationJob, SeparationResult, StemSourceInfo: what prepare consumes today

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>
#include <variant>
#include <vector>

// The API version this Tunes was built against (api-v1.md section 9): a server must speak the same
// major and at least this minor.
constexpr int separationApiMajor = 1;
constexpr int separationApiMinor = 0;
// The first image that serves API 1.0, named when a server is refused.
extern const char* const minimumSeparationImage;

// The analyze job (its JSON: AnalyzeResult.h) is additive: API 1.1. A 1.0 server still
// separates; only `analyze` asks for the minor. The contract is api-v1.md section 3.10: job kind
// "analyze" on POST /v1/jobs (with `stems` for an upload of four stems), the same upload, the JSON at
// GET /v1/jobs/{job}/analysis.
constexpr int analyzeApiMinor = 1;

struct ServiceEndpoint
{
    juce::String baseUrl; // e.g. https://sep.example.org, without the /v1/ part
    juce::String token;   // the bearer token; empty only for a no-token server on 127.0.0.1

    // The URL without any user:password part, and whether a token is set; never the token.
    juce::String toString() const;
};

struct ModelInfo
{
    juce::String name, licence;
};

struct ModelSetInfo
{
    juce::String name;
    bool isDefault = false;
    juce::StringArray stems; // the four stem names in bus order
    int checkpointRuns = 0;
    bool weightsReady = false;
    std::vector<ModelInfo> models;
};

struct ServiceLimits
{
    double maxSeconds = 0;
    juce::int64 maxUploadBytes = 0;
    juce::int64 chunkBytes = 0;
    juce::StringArray formats;
    std::vector<int> channels;
    int outputSampleRate = 0;
    int uploadIdleSeconds = 0;
    int jobTimeoutSeconds = 0;
    int resultTtlSeconds = 0;
    int maxQueuedJobs = 0;
};

struct CostHint
{
    double gpuSecondsPerAudioSecondPerRun = 0;
    bool measured = false;
};

struct ServiceInfo
{
    int apiMajor = 0, apiMinor = 0;
    juce::String imageVersion, imageRevision, msstCommit;
    juce::String deviceKind, deviceName;
    std::optional<double> deviceMemoryGb;
    std::vector<ModelSetInfo> modelSets;
    ServiceLimits limits;
    CostHint costHint;

    const ModelSetInfo* findModelSet(const juce::String& name) const;
    // What stemSource.separatorVersion records: "03.4 (v03.4-0-g0000000)", one short printable line.
    juce::String separatorVersion() const;
};

struct ServiceError
{
    juce::String code;    // the contract's code, or one of the client's own (below)
    juce::String message; // English, for display; never the token
    bool transient = false;
    int httpStatus = 0; // 0 when no HTTP answer was involved
};

// The client's own error codes, beside the contract's (api-v1.md section 7).
namespace serviceerror
{
inline const juce::String cancelled = "cancelled";
inline const juce::String unreachable = "unreachable";     // connect failed, timed out, connection lost
inline const juce::String tls = "tls_failed";              // certificate or handshake
inline const juce::String transport = "transport_failed";  // any other transport refusal
inline const juce::String badResponse = "bad_response";    // the server's answer breaks the contract
inline const juce::String incompatible = "incompatible_server";
inline const juce::String localFile = "local_file";        // the input or the work dir
inline const juce::String stemChecksum = "stem_checksum_mismatch";
inline const juce::String timedOut = "separation_gave_up"; // no terminal state within the client's limit
} // namespace serviceerror

std::variant<ServiceInfo, ServiceError> parseServiceInfo(const juce::String& json);

// The error of a failed answer: the JSON body when it carries one, else what the status says
// (HEAD answers have no body).
ServiceError serviceErrorFrom(int httpStatus, const juce::String& body);

// The contract's client rule: same major, a minor at least `builtForMinor`. nullopt when compatible.
std::optional<ServiceError> checkCompatible(const ServiceInfo& info, int builtForMinor = separationApiMinor);

// transport._STEM_NAME: ^[a-z]{1,16}$, checked before a name becomes part of a file name.
bool isValidStemName(const juce::String& name);
// "1 - low.flac": the name the Python separator gave the stems, which prepare's labels read back.
juce::String stemFileNameFor(int number, const juce::String& name);

struct StemFile
{
    int number = 0;
    juce::String name;
    juce::int64 bytes = 0;
    juce::String sha256;
};

struct JobStatus
{
    juce::String job, state, stage;
    double progress = 0;
    std::optional<int> queuePosition;
    juce::int64 uploadOffset = 0;
    std::optional<double> audioSeconds;
    juce::String modelSet;
    std::vector<StemFile> files;            // done only: four, numbered 1..4, names checked
    std::optional<double> gpuSeconds;       // done only
    juce::String gpu;                       // done only
    std::optional<ServiceError> error;      // failed and cancelled only
};

enum class JobKind { separate, analyze };

// An analyze job's done status carries no stems: its result is fetched as JSON from .../analysis.
std::variant<JobStatus, ServiceError> parseJobStatus(const juce::String& json, JobKind kind = JobKind::separate);

struct SeparationProgress
{
    juce::String stage;  // upload | queued | running | download
    double fraction = 0; // 0..1 within the stage; coarse while running (per checkpoint run)
    juce::String detail; // for display: the server's stage text, the queue position; never the token
};

using ProgressFn = std::function<void(const SeparationProgress&)>;
using StopFn = std::function<bool()>;
using LogFn = std::function<void(const juce::String&)>;

struct AnalyzeOutcome
{
    bool ok = false;
    juce::String error;     // never contains the token
    juce::String errorCode; // the service's code or the client's own (serviceerror)
    analyze::Result result; // ok only: read strictly (analyze::parse)
    std::optional<double> gpuSeconds;
    juce::String analyzerVersion; // the server image's version, for the record
};

class SeparationClient
{
public:
    virtual ~SeparationClient() = default;
    virtual std::variant<ServiceInfo, ServiceError> info() = 0;
    // Separates job.input with the model set job.models into job.workDir/"<n> - <name>.flac".
    // On failure (and on stop) the work dir holds nothing this call wrote; result.error is the
    // message and result.errorCode the code ("cancelled" after a stop). job.separator is unused.
    virtual SeparationResult separate(const SeparationJob& job, const ProgressFn& progress, const StopFn& stop) = 0;
    // Analyses `input` (FLAC, WAV or AIFF) on a server of API 1.1 or later. `stems` empty: the input is
    // the mix (1 or 2 channels). Otherwise the input holds the four stems as 8 channels, one stereo pair
    // each, and `stems` names them in that pair order (api-v1.md 3.10). Writes nothing locally. The
    // default refuses: a client that does not speak the analyze job.
    virtual AnalyzeOutcome analyze(const juce::File& input, const juce::StringArray& stems, const ProgressFn& progress,
                                   const StopFn& stop);
};

// Time, as the client sees it; tests replace both so retries and polls cost no real seconds.
struct ClientTiming
{
    // Waits `ms`, ending early with false when `stop` says so.
    std::function<bool(int ms, const StopFn& stop)> wait;
    std::function<juce::int64()> nowMs;

    int pollRunningMs = 2000;
    int pollQueuedMs = 5000;
    int firstRetryWaitMs = 1000; // then doubled: 1 s, 2 s (pipeline.separate_with_retries)
    int longestWaitMs = 60000;   // a Retry-After above this is cut to it
    juce::int64 giveUpMs = 45 * 60 * 1000;
    // Upload and download pieces of at most this many bytes; 0 = the server's chunk_bytes.
    juce::int64 chunkBytesCap = 0;

    static ClientTiming realTime();
};

class HttpSeparationClient : public SeparationClient
{
public:
    HttpSeparationClient(HttpTransport& transport, ServiceEndpoint endpoint,
                         ClientTiming timing = ClientTiming::realTime(), LogFn log = {});

    std::variant<ServiceInfo, ServiceError> info() override;
    SeparationResult separate(const SeparationJob& job, const ProgressFn& progress, const StopFn& stop) override;
    AnalyzeOutcome analyze(const juce::File& input, const juce::StringArray& stems, const ProgressFn& progress,
                           const StopFn& stop) override;

private:
    HttpTransport& transport;
    ServiceEndpoint endpoint;
    ClientTiming timing;
    LogFn log;
};

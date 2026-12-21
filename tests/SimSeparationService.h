// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A separation server in memory that keeps API v1's rules (a3-stem-separator's service/api-v1.md):
// jobs, idempotency, chunked upload with resume, start checks, polling, ranged stems, delete. Tests
// reach it in-process (SimTransport) or over a real socket (FakeSeparationServer's handler), and
// bend it with fault hooks.
#pragma once

#include "FakeSeparationServer.h"
#include "HttpTransport.h"

#include <juce_core/juce_core.h>

#include <array>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct SimRequest
{
    std::string method; // GET, HEAD, POST, PUT, DELETE
    std::string path;
    HttpHeaders headers; // names in lower case
    std::string body;

    std::optional<std::string> header(const std::string& lowerCaseName) const;
};

struct SimResponse
{
    int status = 200;
    HttpHeaders headers;
    std::string body;
    bool dropBeforeAnswer = false;       // the connection breaks before any answer
    std::optional<std::size_t> dropAfter; // a 2xx body breaks off after this many bytes
};

struct SimStem
{
    std::string name;
    std::string content;
    std::string sha256;
};

class SimSeparationService
{
public:
    SimSeparationService(std::string token, std::array<SimStem, 4> stems, std::int64_t chunkBytes);

    SimResponse handle(const SimRequest& request);

    // Called before the rules with the request and its 0-based number: an answer here replaces them.
    std::function<std::optional<SimResponse>(const SimRequest&, int index)> before;
    // Called after the rules: may change the answer (break the connection, corrupt a body).
    std::function<void(const SimRequest&, int index, SimResponse&)> after;

    int apiMajor = 1, apiMinor = 2;
    int pollsQueued = 1;  // status polls a started job stays queued
    int pollsRunning = 2; // then running, then done
    // Job errors for the next jobs that run, in order: {code, transient}. A code "grid:<code>" fails a prepare job
    // at its first running poll, before its grid (a failing beat tracker).
    std::vector<std::pair<std::string, bool>> jobFailures;
    // The first chunk of this many new jobs is stored with a flipped bit: start then answers
    // checksum_mismatch and deletes the job, as the contract says.
    int corruptUploads = 0;
    // The stems as the next finished job lists them; tests may change names or hashes.
    std::array<SimStem, 4> stems;
    // What GET .../analysis answers for a finished analyze job (API 1.1), and for a finished prepare job (1.2);
    // the prepare default is transcript-prepare.json's final document.
    std::string analysisJson;
    // A prepare job's grid (complete false), served while it runs from its gridAtRunningPoll-th running poll on;
    // the default is transcript-prepare.json's.
    std::string gridJson;
    int gridAtRunningPoll = 2;

    // A server restart: every job is gone.
    void forgetAllJobs();

    std::vector<SimRequest> requests() const;
    int jobsCreated() const;
    std::set<std::string> deletedJobs() const;
    std::map<std::string, std::string> uploads() const; // job id -> bytes received, deleted jobs included

private:
    struct Job
    {
        std::string id, key, sha256, format, modelSet, kind = "separate", state = "uploading";
        std::int64_t bytes = 0;
        std::string data;
        int polls = 0;
        std::optional<std::pair<std::string, bool>> failure;
    };

    SimResponse route(const SimRequest& request);
    SimResponse create(const SimRequest& request);
    SimResponse upload(Job& job, const SimRequest& request);
    SimResponse start(Job& job);
    SimResponse status(Job& job, bool advance);
    SimResponse stem(Job& job, int n, const SimRequest& request);
    SimResponse analysis(const Job& job) const;
    bool gridIn(const Job& job) const;
    std::string statusJson(const Job& job) const;

    std::string token;
    std::int64_t chunkBytes;
    mutable std::mutex lock;
    std::vector<SimRequest> recorded;
    std::map<std::string, Job> jobs;
    std::set<std::string> deleted;
    std::map<std::string, std::string> received; // uploads of deleted jobs
    int created = 0;
};

// The JSON of an error answer, as the contract's error shape.
SimResponse simError(int status, const std::string& code, bool transient, HttpHeaders headers = {});

// The service reached without a socket: FileSlice bodies are read, FileSink bodies written in place.
class SimTransport : public HttpTransport
{
public:
    SimTransport(SimSeparationService& service, std::string base);
    HttpResponse send(const HttpRequest& request) override;

private:
    SimSeparationService& service;
    std::string base;
};

// FakeSeparationServer's handler serving `service` on a real socket.
std::function<ScriptedResponse(const RecordedRequest&)> socketHandlerFor(SimSeparationService& service);

std::string sha256Hex(const std::string& data);
std::string sha256Hex(const juce::File& file);

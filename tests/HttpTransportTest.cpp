// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CurlHttpTransport.h"
#include "FakeSeparationServer.h"
#include "TlsTestServer.h"

#include <gtest/gtest.h>

#include <chrono>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;

std::string pattern(std::size_t size)
{
    std::string bytes(size, '\0');
    for (std::size_t i = 0; i < size; ++i)
        bytes[i] = (char) ((i * 131 + i / 251) & 0xff);
    return bytes;
}

std::string readFile(const juce::File& file)
{
    std::ifstream in(file.getFullPathName().toStdString(), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeFile(const juce::File& file, const std::string& bytes)
{
    file.replaceWithData(bytes.data(), bytes.size());
}

long msSince(Clock::time_point start)
{
    return (long) std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

ScriptedResponse answer(int status, std::string body = {}, HttpHeaders headers = {})
{
    ScriptedResponse response;
    response.status = status;
    response.body = std::move(body);
    response.headers = std::move(headers);
    return response;
}

ScriptedResponse redirectTo(const std::string& location)
{
    return answer(302, {}, {{"Location", location}});
}

HttpRequest get(const std::string& url)
{
    HttpRequest request;
    request.url = url;
    return request;
}

CurlTransportSettings following(CurlTransportSettings::Redirects redirects)
{
    CurlTransportSettings settings;
    settings.redirects = redirects;
    return settings;
}

class HttpTransportTest : public ::testing::Test
{
protected:
    juce::File scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getNonexistentChildFile("a3tunes-http", "", false);

    void SetUp() override { scratch.createDirectory(); }
    void TearDown() override { scratch.deleteRecursively(); }
};
} // namespace

TEST_F(HttpTransportTest, GetReturnsStatusHeadersAndBody)
{
    FakeSeparationServer server;
    server.enqueue(answer(200, R"({"api":"1.0"})", {{"Content-Type", "application/json"}}));

    const auto response = CurlHttpTransport().send(get(server.url("/v1/info")));

    EXPECT_EQ(response.error, TransportError::none) << response.errorText;
    EXPECT_EQ(response.status, 200);
    EXPECT_EQ(response.body, R"({"api":"1.0"})");
    EXPECT_EQ(response.header("content-type").value_or(""), "application/json");
    EXPECT_EQ(outcomeOf(response), HttpOutcome::ok);
    ASSERT_EQ(server.requests().size(), 1u);
    EXPECT_EQ(server.requests()[0].method, "GET");
    EXPECT_EQ(server.requests()[0].target, "/v1/info");
}

TEST_F(HttpTransportTest, PostSendsTheBodyAndTheBearerHeader)
{
    FakeSeparationServer server;
    server.enqueue(answer(201, R"({"job":"j1"})"));
    auto request = get(server.url("/v1/jobs"));
    request.method = HttpRequest::Method::post;
    request.headers = {{"Authorization", "Bearer s3cret"}, {"Content-Type", "application/json"}};
    request.body = R"({"model_set":"space4"})";

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.status, 201) << response.errorText;
    ASSERT_EQ(server.requests().size(), 1u);
    const auto seen = server.requests()[0];
    EXPECT_EQ(seen.method, "POST");
    EXPECT_EQ(seen.body, R"({"model_set":"space4"})");
    EXPECT_EQ(seen.header("authorization").value_or(""), "Bearer s3cret");
    EXPECT_EQ(seen.header("content-type").value_or(""), "application/json");
}

TEST_F(HttpTransportTest, PutStreamsExactlyTheFileSlice)
{
    const auto source = scratch.getChildFile("track.flac");
    const auto bytes = pattern(3 * 1024 * 1024 + 17);
    writeFile(source, bytes);
    FakeSeparationServer server;
    server.enqueue(answer(204));
    auto request = get(server.url("/v1/jobs/j1/upload"));
    request.method = HttpRequest::Method::put;
    request.bodyFromFile = HttpRequest::FileSlice{source.getFullPathName().toStdString(), 1001, 2 * 1024 * 1024 + 5};

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.status, 204) << response.errorText;
    ASSERT_EQ(server.requests().size(), 1u);
    const auto seen = server.requests()[0];
    EXPECT_EQ(seen.method, "PUT");
    EXPECT_EQ(seen.header("content-length").value_or(""), std::to_string(2 * 1024 * 1024 + 5));
    EXPECT_TRUE(seen.body == bytes.substr(1001, 2 * 1024 * 1024 + 5)) << "body differs, " << seen.body.size() << " bytes";
}

TEST_F(HttpTransportTest, PutOfAMissingFileIsALocalFileError)
{
    FakeSeparationServer server;
    auto request = get(server.url("/v1/jobs/j1/upload"));
    request.method = HttpRequest::Method::put;
    request.bodyFromFile = HttpRequest::FileSlice{scratch.getChildFile("gone").getFullPathName().toStdString(), 0, 10};

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.error, TransportError::localFile);
    EXPECT_EQ(outcomeOf(response), HttpOutcome::permanent);
    EXPECT_TRUE(server.requests().empty());
}

TEST_F(HttpTransportTest, HeadAndDeleteUseTheirMethods)
{
    FakeSeparationServer server;
    server.enqueue(answer(200, "ignored", {{"Upload-Offset", "33554432"}}));
    server.enqueue(answer(204));
    auto head = get(server.url("/v1/jobs/j1/upload"));
    head.method = HttpRequest::Method::head;
    auto del = get(server.url("/v1/jobs/j1"));
    del.method = HttpRequest::Method::del;

    CurlHttpTransport transport;
    const auto headResponse = transport.send(head);
    const auto deleteResponse = transport.send(del);

    EXPECT_EQ(headResponse.status, 200) << headResponse.errorText;
    EXPECT_EQ(headResponse.header("upload-offset").value_or(""), "33554432");
    EXPECT_TRUE(headResponse.body.empty());
    EXPECT_EQ(deleteResponse.status, 204) << deleteResponse.errorText;
    ASSERT_EQ(server.requests().size(), 2u);
    EXPECT_EQ(server.requests()[0].method, "HEAD");
    EXPECT_EQ(server.requests()[1].method, "DELETE");
}

TEST_F(HttpTransportTest, RangeDownloadLandsAtTheSinkOffset)
{
    const auto stem = pattern(64);
    const auto target = scratch.getChildFile("1 - low.flac");
    writeFile(target, std::string(10, 'x'));
    FakeSeparationServer server;
    auto full = answer(200, stem);
    full.honourRange = true;
    server.enqueue(full);
    auto request = get(server.url("/v1/jobs/j1/stems/1"));
    request.range = HttpRequest::ByteRange{10, 19};
    request.responseTo = HttpRequest::FileSink{target.getFullPathName().toStdString(), 10};

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.status, 206) << response.errorText;
    EXPECT_EQ(response.error, TransportError::none);
    EXPECT_EQ(response.bodyBytes, 10);
    EXPECT_TRUE(response.body.empty());
    ASSERT_EQ(server.requests().size(), 1u);
    EXPECT_EQ(server.requests()[0].header("range").value_or(""), "bytes=10-19");
    EXPECT_EQ(readFile(target), std::string(10, 'x') + stem.substr(10, 10));
}

TEST_F(HttpTransportTest, ARangeAnsweredInFullIsRefusedAndWritesNothing)
{
    const auto target = scratch.getChildFile("1 - low.flac");
    FakeSeparationServer server;
    server.enqueue(answer(200, pattern(64)));
    auto request = get(server.url("/v1/jobs/j1/stems/1"));
    request.range = HttpRequest::ByteRange{10, 19};
    request.responseTo = HttpRequest::FileSink{target.getFullPathName().toStdString(), 10};

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.error, TransportError::rangeIgnored);
    EXPECT_EQ(outcomeOf(response), HttpOutcome::permanent);
    EXPECT_FALSE(target.exists());
}

TEST_F(HttpTransportTest, AnErrorBodyStaysInMemoryAndTheSinkIsNotCreated)
{
    const auto target = scratch.getChildFile("1 - low.flac");
    FakeSeparationServer server;
    server.enqueue(answer(404, R"({"error":{"code":"unknown_job"}})"));
    auto request = get(server.url("/v1/jobs/j1/stems/1"));
    request.responseTo = HttpRequest::FileSink{target.getFullPathName().toStdString(), 0};

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.status, 404);
    EXPECT_EQ(response.body, R"({"error":{"code":"unknown_job"}})");
    EXPECT_FALSE(target.exists());
}

TEST_F(HttpTransportTest, KeepGoingFalseStopsATransferMidway)
{
    FakeSeparationServer server;
    auto slow = answer(200, pattern(100000));
    slow.stallAfterBodyBytes = 1000;
    slow.stallMs = 10000;
    server.enqueue(slow);
    auto request = get(server.url("/v1/jobs/j1/stems/1"));
    request.keepGoing = [](std::int64_t, std::int64_t received) { return received == 0; };

    const auto start = Clock::now();
    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.error, TransportError::aborted);
    EXPECT_EQ(outcomeOf(response), HttpOutcome::aborted);
    EXPECT_LT(msSince(start), 4000);
}

TEST_F(HttpTransportTest, TheRequestTimeoutEndsAStalledRequestAsTransient)
{
    FakeSeparationServer server;
    auto stalled = answer(200, "late");
    stalled.stallBeforeHeadersMs = 10000;
    server.enqueue(stalled);
    CurlTransportSettings settings;
    settings.requestTimeoutMs = 500;

    const auto start = Clock::now();
    const auto response = CurlHttpTransport(settings).send(get(server.url("/v1/info")));

    EXPECT_EQ(response.error, TransportError::timedOut);
    EXPECT_EQ(outcomeOf(response), HttpOutcome::transient);
    EXPECT_LT(msSince(start), 4000);
}

TEST_F(HttpTransportTest, ARefusedConnectionIsTransient)
{
    const auto port = unusedLocalPort();

    const auto response = CurlHttpTransport().send(get("http://127.0.0.1:" + std::to_string(port) + "/v1/info"));

    EXPECT_EQ(response.error, TransportError::connectFailed);
    EXPECT_EQ(response.status, 0);
    EXPECT_EQ(outcomeOf(response), HttpOutcome::transient);
}

TEST_F(HttpTransportTest, StatusesMapToTransientOrPermanent)
{
    const auto outcomeFor = [](int status) {
        HttpResponse response;
        response.status = status;
        return outcomeOf(response);
    };
    for (int status : {200, 201, 204, 206})
        EXPECT_EQ(outcomeFor(status), HttpOutcome::ok) << status;
    for (int status : {408, 425, 429, 500, 502, 503, 504, 507})
        EXPECT_EQ(outcomeFor(status), HttpOutcome::transient) << status;
    for (int status : {301, 302, 400, 401, 403, 404, 409, 413, 415, 422})
        EXPECT_EQ(outcomeFor(status), HttpOutcome::permanent) << status;
}

TEST_F(HttpTransportTest, TransportErrorsMapToTransientOrPermanent)
{
    for (auto error : {TransportError::connectFailed, TransportError::timedOut, TransportError::connectionLost})
        EXPECT_TRUE(isTransient(error)) << (int) error;
    for (auto error : {TransportError::tlsFailed, TransportError::refusedUrl, TransportError::redirectRefused,
                       TransportError::rangeIgnored, TransportError::localFile, TransportError::aborted,
                       TransportError::internal})
        EXPECT_FALSE(isTransient(error)) << (int) error;
}

TEST_F(HttpTransportTest, ServerErrorsArriveWithTheirBody)
{
    FakeSeparationServer server;
    server.enqueue(answer(503, R"({"error":{"code":"warming_up","transient":true}})", {{"Retry-After", "5"}}));
    server.enqueue(answer(401, R"({"error":{"code":"unauthorized"}})"));
    CurlHttpTransport transport;

    const auto busy = transport.send(get(server.url("/v1/jobs")));
    const auto rejected = transport.send(get(server.url("/v1/jobs")));

    EXPECT_EQ(busy.error, TransportError::none);
    EXPECT_EQ(busy.status, 503);
    EXPECT_EQ(busy.header("retry-after").value_or(""), "5");
    EXPECT_EQ(outcomeOf(busy), HttpOutcome::transient);
    EXPECT_EQ(rejected.status, 401);
    EXPECT_EQ(rejected.body, R"({"error":{"code":"unauthorized"}})");
    EXPECT_EQ(outcomeOf(rejected), HttpOutcome::permanent);
}

TEST_F(HttpTransportTest, RedirectsAreNotFollowedByDefault)
{
    FakeSeparationServer elsewhere;
    FakeSeparationServer server;
    server.enqueue(redirectTo(elsewhere.url("/v1/info")));

    const auto response = CurlHttpTransport().send(get(server.url("/v1/info")));

    EXPECT_EQ(response.error, TransportError::none) << response.errorText;
    EXPECT_EQ(response.status, 302);
    EXPECT_EQ(response.header("location").value_or(""), elsewhere.url("/v1/info"));
    EXPECT_EQ(outcomeOf(response), HttpOutcome::permanent);
    EXPECT_TRUE(elsewhere.requests().empty());
}

TEST_F(HttpTransportTest, HttpsOnlyRedirectsRefuseAPlainHttpTarget)
{
    FakeSeparationServer elsewhere;
    FakeSeparationServer server;
    server.enqueue(redirectTo(elsewhere.url("/v1/info")));

    const auto response = CurlHttpTransport(following(CurlTransportSettings::Redirects::httpsOnly))
                              .send(get(server.url("/v1/info")));

    EXPECT_EQ(response.error, TransportError::redirectRefused);
    EXPECT_EQ(outcomeOf(response), HttpOutcome::permanent);
    EXPECT_TRUE(elsewhere.requests().empty());
}

TEST_F(HttpTransportTest, RedirectsToOtherSchemesAreRefusedEvenWhenFollowing)
{
    FakeSeparationServer elsewhere;
    const auto port = std::to_string(elsewhere.port());
    const std::vector<std::string> targets{"ftp://127.0.0.1:" + port + "/x", "file:///etc/hostname",
                                           "gopher://127.0.0.1:" + port + "/x", "dict://127.0.0.1:" + port + "/x"};
    for (const auto& target : targets)
    {
        FakeSeparationServer server;
        server.enqueue(redirectTo(target));

        const auto response = CurlHttpTransport(following(CurlTransportSettings::Redirects::httpOrHttps))
                                  .send(get(server.url("/v1/info")));

        EXPECT_EQ(response.error, TransportError::redirectRefused) << target << ": " << response.errorText;
        EXPECT_TRUE(response.body.empty()) << target;
    }
    EXPECT_TRUE(elsewhere.requests().empty());
}

TEST_F(HttpTransportTest, ARequestUrlOutsideHttpIsRefused)
{
    for (const std::string url : std::vector<std::string>{"ftp://127.0.0.1:1/x", "file:///etc/hostname", "not a url"})
    {
        const auto response = CurlHttpTransport().send(get(url));
        EXPECT_EQ(response.error, TransportError::refusedUrl) << url << ": " << response.errorText;
        EXPECT_TRUE(response.body.empty()) << url;
    }
}

TEST_F(HttpTransportTest, AFollowedRedirectToAnotherHostDropsTheAuthorizationHeader)
{
    FakeSeparationServer elsewhere;
    elsewhere.enqueue(answer(200, "moved"));
    FakeSeparationServer server;
    server.enqueue(redirectTo(elsewhere.url("/v1/info", "localhost")));
    auto request = get(server.url("/v1/info"));
    request.headers = {{"Authorization", "Bearer s3cret"}};

    const auto response = CurlHttpTransport(following(CurlTransportSettings::Redirects::httpOrHttps)).send(request);

    EXPECT_EQ(response.status, 200) << response.errorText;
    EXPECT_EQ(response.body, "moved");
    ASSERT_EQ(server.requests().size(), 1u);
    EXPECT_EQ(server.requests()[0].header("authorization").value_or(""), "Bearer s3cret");
    ASSERT_EQ(elsewhere.requests().size(), 1u);
    EXPECT_FALSE(elsewhere.requests()[0].header("authorization").has_value());
}

TEST_F(HttpTransportTest, AHeaderWithALineBreakIsRefusedBeforeSending)
{
    FakeSeparationServer server;
    auto request = get(server.url("/v1/info"));
    request.headers = {{"Authorization", "Bearer s3cret\r\nX-Injected: 1"}};

    const auto response = CurlHttpTransport().send(request);

    EXPECT_EQ(response.error, TransportError::refusedUrl);
    EXPECT_EQ(response.errorText.find("s3cret"), std::string::npos);
    EXPECT_TRUE(server.requests().empty());
}

TEST_F(HttpTransportTest, LibcurlIsTheOpenSslFlavour)
{
    EXPECT_NE(CurlHttpTransport::tlsBackend().find("OpenSSL"), std::string::npos) << CurlHttpTransport::tlsBackend();
}

namespace
{
const std::string helloResponse = "HTTP/1.0 200 OK\r\nContent-Length: 5\r\n\r\nhello";

#define SKIP_WITHOUT_OPENSSL(server)                                                                   \
    if (!TlsTestServer::opensslAvailable())                                                            \
        GTEST_SKIP() << "openssl is not installed: the certificate checks are NOT verified by this run"; \
    ASSERT_TRUE((server).running()) << (server).problem()
} // namespace

TEST_F(HttpTransportTest, ASelfSignedCertificateIsRejected)
{
    TlsTestServer tls("IP:127.0.0.1,DNS:localhost");
    SKIP_WITHOUT_OPENSSL(tls);
    tls.addResponse("ok", helloResponse);

    const auto response = CurlHttpTransport().send(get(tls.url("ok")));

    EXPECT_EQ(response.error, TransportError::tlsFailed) << response.errorText;
    EXPECT_EQ(outcomeOf(response), HttpOutcome::permanent);
    EXPECT_TRUE(response.body.empty());
}

TEST_F(HttpTransportTest, ACaBundleTrustsItsOwnServer)
{
    TlsTestServer tls("IP:127.0.0.1,DNS:localhost");
    SKIP_WITHOUT_OPENSSL(tls);
    tls.addResponse("ok", helloResponse);
    CurlTransportSettings settings;
    settings.caBundlePath = tls.certificatePath();

    const auto response = CurlHttpTransport(settings).send(get(tls.url("ok")));

    EXPECT_EQ(response.error, TransportError::none) << response.errorText;
    EXPECT_EQ(response.status, 200);
    EXPECT_EQ(response.body, "hello");
}

TEST_F(HttpTransportTest, ATrustedCertificateForAnotherNameIsRejected)
{
    TlsTestServer tls("DNS:elsewhere.invalid");
    SKIP_WITHOUT_OPENSSL(tls);
    tls.addResponse("ok", helloResponse);
    CurlTransportSettings settings;
    settings.caBundlePath = tls.certificatePath();

    const auto response = CurlHttpTransport(settings).send(get(tls.url("ok")));

    EXPECT_EQ(response.error, TransportError::tlsFailed) << response.errorText;
    EXPECT_TRUE(response.body.empty());
}

TEST_F(HttpTransportTest, AnHttpsRedirectToPlainHttpIsRefused)
{
    FakeSeparationServer plain;
    plain.enqueue(answer(200, "downgraded"));
    TlsTestServer tls("IP:127.0.0.1,DNS:localhost");
    SKIP_WITHOUT_OPENSSL(tls);
    tls.addResponse("redirect", "HTTP/1.0 302 Found\r\nLocation: " + plain.url("/v1/info") + "\r\nContent-Length: 0\r\n\r\n");
    auto settings = following(CurlTransportSettings::Redirects::httpsOnly);
    settings.caBundlePath = tls.certificatePath();

    const auto response = CurlHttpTransport(settings).send(get(tls.url("redirect")));

    EXPECT_EQ(response.error, TransportError::redirectRefused) << response.errorText;
    EXPECT_TRUE(plain.requests().empty());
}

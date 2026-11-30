// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TlsTestServer.h"
#include "FakeSeparationServer.h"

TlsTestServer::TlsTestServer(const std::string& subjectAltName)
{
    folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("a3tunes-tls", "", false);
    folder.createDirectory();

    const auto cert = folder.getChildFile("cert.pem").getFullPathName();
    const auto key = folder.getChildFile("key.pem").getFullPathName();
    if (!runToEnd({"openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes",
                   "-keyout", key, "-out", cert, "-subj", "/CN=a3tunes-test", "-days", "1", "-addext",
                   juce::String("subjectAltName=") + subjectAltName}))
    {
        failure = "openssl req could not make a certificate";
        return;
    }

    port = unusedLocalPort();
    // s_server -HTTP reads files relative to its working directory, which ChildProcess cannot set.
    const auto command = "cd " + folder.getFullPathName().quoted('\'') + " && exec openssl s_server -accept 127.0.0.1:"
                         + juce::String(port) + " -cert cert.pem -key key.pem -HTTP -quiet";
    server = std::make_unique<juce::ChildProcess>();
    if (!server->start(juce::StringArray{"sh", "-c", command}, 0) || !waitUntilListening())
    {
        failure = "openssl s_server did not start";
        return;
    }
    ready = true;
}

TlsTestServer::~TlsTestServer()
{
    if (server != nullptr)
        server->kill();
    folder.deleteRecursively();
}

bool TlsTestServer::opensslAvailable()
{
    const auto path = juce::SystemStats::getEnvironmentVariable("PATH", "/usr/bin:/bin");
    for (const auto& dir : juce::StringArray::fromTokens(path, ":", ""))
        if (juce::File(dir).getChildFile("openssl").existsAsFile())
            return true;
    return false;
}

void TlsTestServer::addResponse(const std::string& name, const std::string& rawResponse)
{
    folder.getChildFile(name).replaceWithData(rawResponse.data(), rawResponse.size());
}

std::string TlsTestServer::url(const std::string& name) const
{
    return "https://127.0.0.1:" + std::to_string(port) + "/" + name;
}

std::string TlsTestServer::certificatePath() const
{
    return folder.getChildFile("cert.pem").getFullPathName().toStdString();
}

bool TlsTestServer::runToEnd(const juce::StringArray& command)
{
    juce::ChildProcess process;
    return process.start(command, 0) && process.waitForProcessToFinish(20000) && process.getExitCode() == 0;
}

bool TlsTestServer::waitUntilListening()
{
    for (int attempt = 0; attempt < 100; ++attempt)
    {
        juce::StreamingSocket probe;
        if (probe.connect("127.0.0.1", port, 100))
            return true;
        juce::Thread::sleep(50);
    }
    return false;
}

// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ModalToken.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
const char* envIdKey = "MODAL_TOKEN_ID";
const char* envSecretKey = "MODAL_TOKEN_SECRET";

juce::String quoted(const juce::File& f) { return "'" + f.getFullPathName() + "'"; }

juce::String systemError() { return juce::String(std::strerror(errno)); }

juce::String notFoundHelp()
{
    return "no Modal token: run 'a3tunes token set', or set MODAL_TOKEN_ID and MODAL_TOKEN_SECRET";
}

struct KeyValue
{
    juce::String key, value;
};

// A "key = value" line; nullopt for anything else. The value is cleaned, the line never reported.
std::optional<KeyValue> splitAssignment(const juce::String& line)
{
    const auto equals = line.indexOfChar('=');
    if (equals <= 0)
        return std::nullopt;
    return KeyValue { line.substring(0, equals).trim(), cleanTokenValue(line.substring(equals + 1)) };
}

std::optional<ModalToken> fromEnvironment(const juce::StringPairArray& environment, juce::String& problem)
{
    const auto id = cleanTokenValue(environment[envIdKey]);
    const auto secret = cleanTokenValue(environment[envSecretKey]);
    if (id.isEmpty() && secret.isEmpty())
        return std::nullopt;
    if (id.isEmpty() || secret.isEmpty())
    {
        problem = juce::String(id.isEmpty() ? envIdKey : envSecretKey) + " is not set but "
                  + (id.isEmpty() ? envSecretKey : envIdKey) + " is; set both or neither";
        return std::nullopt;
    }
    return ModalToken { id, secret };
}

// Reads through one descriptor so the mode checked is the mode of the file read.
std::optional<juce::String> readOwnerOnlyFile(const juce::File& file, juce::String& problem)
{
    const int fd = ::open(file.getFullPathName().toRawUTF8(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
    {
        problem = "cannot open " + quoted(file) + ": " + systemError();
        return std::nullopt;
    }

    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
    {
        ::close(fd);
        problem = quoted(file) + " is not a regular file";
        return std::nullopt;
    }
    if ((st.st_mode & 077) != 0 || st.st_uid != ::getuid())
    {
        ::close(fd);
        problem = "refusing " + quoted(file) + ": it must belong to you and be readable by you only"
                  " (chmod 600 " + quoted(file) + ")";
        return std::nullopt;
    }

    juce::MemoryBlock content;
    char buffer[1024];
    ssize_t n;
    while ((n = ::read(fd, buffer, sizeof buffer)) > 0)
        content.append(buffer, static_cast<size_t>(n));
    ::close(fd);
    if (n < 0)
    {
        problem = "cannot read " + quoted(file) + ": " + systemError();
        return std::nullopt;
    }
    return content.toString();
}

std::optional<ModalToken> fromTokenFile(const juce::File& file, juce::String& problem)
{
    const auto content = readOwnerOnlyFile(file, problem);
    if (!content)
        return std::nullopt;

    ModalToken token;
    for (const auto& line : juce::StringArray::fromLines(*content))
    {
        const auto pair = splitAssignment(line);
        if (!pair)
            continue;
        if (pair->key == "id")
            token.id = pair->value;
        else if (pair->key == "secret")
            token.secret = pair->value;
    }
    if (token.id.isEmpty() || token.secret.isEmpty())
    {
        problem = quoted(file) + " needs two lines, 'id = ...' and 'secret = ...' (run 'a3tunes token set')";
        return std::nullopt;
    }
    return token;
}

// Minimal reader: the [default] table's token_id and token_secret, nothing else of TOML.
std::optional<ModalToken> fromModalToml(const juce::File& file, juce::String& problem)
{
    ModalToken token;
    bool inDefault = false;
    for (const auto& raw : juce::StringArray::fromLines(file.loadFileAsString()))
    {
        const auto line = raw.trim();
        if (line.startsWithChar('['))
        {
            inDefault = line == "[default]";
            continue;
        }
        if (!inDefault)
            continue;
        const auto pair = splitAssignment(line);
        if (!pair)
            continue;
        if (pair->key == "token_id")
            token.id = pair->value;
        else if (pair->key == "token_secret")
            token.secret = pair->value;
    }
    if (token.id.isEmpty() || token.secret.isEmpty())
    {
        problem = quoted(file) + " has no [default] table with token_id and token_secret; " + notFoundHelp();
        return std::nullopt;
    }
    return token;
}

bool ensureOwnerOnlyDirectory(const juce::File& dir, juce::String& problem)
{
    const auto parent = dir.getParentDirectory().createDirectory();
    if (parent.failed())
    {
        problem = "cannot create " + quoted(dir.getParentDirectory()) + ": " + parent.getErrorMessage();
        return false;
    }
    const auto path = dir.getFullPathName().toRawUTF8();
    if (::mkdir(path, 0700) != 0 && errno != EEXIST)
    {
        problem = "cannot create " + quoted(dir) + ": " + systemError();
        return false;
    }
    if (::chmod(path, 0700) != 0)
    {
        problem = "cannot set mode 0700 on " + quoted(dir) + ": " + systemError();
        return false;
    }
    return true;
}

bool writeAll(int fd, const std::string& text)
{
    size_t done = 0;
    while (done < text.size())
    {
        const auto n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        done += static_cast<size_t>(n);
    }
    return true;
}
}

juce::String cleanTokenValue(const juce::String& raw)
{
    auto value = raw.trim();
    if (value.length() >= 2)
    {
        const auto first = value[0];
        if ((first == '"' || first == '\'') && value.getLastCharacter() == first)
            value = value.substring(1, value.length() - 1).trim();
    }
    return value;
}

juce::String ModalToken::toString() const
{
    return "Modal token (" + juce::String(id.isEmpty() ? "empty" : "set") + ", values hidden)";
}

juce::File tokenFile(const juce::File& home) { return home.getChildFile(".config/a3-tunes/modal.token"); }

std::optional<ModalToken> readToken(const juce::StringPairArray& environment,
                                    const juce::File& home,
                                    juce::String& problem)
{
    problem.clear();
    if (auto token = fromEnvironment(environment, problem))
        return token;
    if (problem.isNotEmpty())
        return std::nullopt;

    const auto ours = tokenFile(home);
    if (ours.exists())
        return fromTokenFile(ours, problem);

    const auto modalToml = home.getChildFile(".modal.toml");
    if (modalToml.existsAsFile())
        return fromModalToml(modalToml, problem);

    problem = notFoundHelp();
    return std::nullopt;
}

// Written to a fresh 0600 temporary beside the target, then renamed over it, so the token is
// never readable by others, not even for a moment, and a crash never leaves half a file.
bool saveToken(const juce::File& home, const ModalToken& token, juce::String& problem)
{
    const auto file = tokenFile(home);
    if (!ensureOwnerOnlyDirectory(file.getParentDirectory(), problem))
        return false;

    std::string tempPath = (file.getParentDirectory().getFullPathName() + "/.modal.token.XXXXXX").toStdString();
    const int fd = ::mkstemp(tempPath.data());
    if (fd < 0)
    {
        problem = "cannot create a file in " + quoted(file.getParentDirectory()) + ": " + systemError();
        return false;
    }

    const auto content = ("id = " + token.id + "\nsecret = " + token.secret + "\n").toStdString();
    const bool written = ::fchmod(fd, 0600) == 0 && writeAll(fd, content) && ::fsync(fd) == 0;
    const auto writeError = systemError();
    ::close(fd);
    if (!written || ::rename(tempPath.c_str(), file.getFullPathName().toRawUTF8()) != 0)
    {
        problem = "cannot write " + quoted(file) + ": " + (written ? systemError() : writeError);
        ::unlink(tempPath.c_str());
        return false;
    }
    return true;
}

juce::StringPairArray environmentFor(const ModalToken& token)
{
    juce::StringPairArray env;
    env.set(envIdKey, token.id);
    env.set(envSecretKey, token.secret);
    return env;
}

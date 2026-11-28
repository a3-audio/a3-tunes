// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ModalToken.h"

#include <cerrno>
#include <cstring>
#include <map>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
const char* envIdKey = "MODAL_TOKEN_ID";
const char* envSecretKey = "MODAL_TOKEN_SECRET";
const char* profileKey = "MODAL_PROFILE";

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

struct ModalProfile
{
    juce::String id, secret;
    bool active = false;
};

// Minimal reader: every table's token_id, token_secret and active, nothing else of TOML.
std::map<juce::String, ModalProfile> readProfiles(const juce::File& file, juce::StringArray& order)
{
    std::map<juce::String, ModalProfile> profiles;
    juce::String table;
    for (const auto& raw : juce::StringArray::fromLines(file.loadFileAsString()))
    {
        const auto line = raw.trim();
        if (line.startsWithChar('[') && line.endsWithChar(']'))
        {
            table = cleanTokenValue(line.substring(1, line.length() - 1));
            order.addIfNotAlreadyThere(table);
            profiles[table];
            continue;
        }
        const auto pair = splitAssignment(line);
        if (table.isEmpty() || !pair)
            continue;
        auto& profile = profiles[table];
        if (pair->key == "token_id")
            profile.id = pair->value;
        else if (pair->key == "token_secret")
            profile.secret = pair->value;
        else if (pair->key == "active")
            profile.active = pair->value == "true";
    }
    return profiles;
}

// Modal's own rule: MODAL_PROFILE, else the first table marked active, else "default".
juce::String chooseProfile(const juce::StringPairArray& environment,
                           const std::map<juce::String, ModalProfile>& profiles,
                           const juce::StringArray& order)
{
    const auto requested = cleanTokenValue(environment[profileKey]);
    if (requested.isNotEmpty())
        return requested;
    for (const auto& name : order)
        if (profiles.at(name).active)
            return name;
    return "default";
}

std::optional<ModalToken> fromModalToml(const juce::File& file,
                                        const juce::StringPairArray& environment,
                                        juce::String& problem)
{
    juce::StringArray order;
    const auto profiles = readProfiles(file, order);
    const auto name = chooseProfile(environment, profiles, order);
    const auto found = profiles.find(name);
    if (found == profiles.end() || found->second.id.isEmpty() || found->second.secret.isEmpty())
    {
        problem = quoted(file) + " has no profile [" + name + "] with token_id and token_secret; "
                  + notFoundHelp();
        return std::nullopt;
    }
    return ModalToken { found->second.id, found->second.secret };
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
    struct stat st {};
    if (::lstat(path, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid())
    {
        problem = "refusing " + quoted(dir) + ": it must be a real directory that belongs to you";
        return false;
    }
    if (::chmod(path, 0700) != 0)
    {
        problem = "cannot set mode 0700 on " + quoted(dir) + ": " + systemError();
        return false;
    }
    return true;
}

// A value with a line break or '=' would not read back as the same token.
bool isStorable(const juce::String& value) { return !value.containsAnyOf("\r\n="); }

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
    // No usable home (HOME unset or relative): no file is the user's, only the environment counts.
    if (!home.getFullPathName().startsWithChar('/') || home.getFullPathName() == "/")
    {
        problem = notFoundHelp();
        return std::nullopt;
    }

    const auto ours = tokenFile(home);
    struct stat st {};
    if (::lstat(ours.getFullPathName().toRawUTF8(), &st) == 0)
    {
        if (S_ISLNK(st.st_mode))
        {
            problem = "refusing " + quoted(ours) + ": it is a symbolic link (run 'a3tunes token set')";
            return std::nullopt;
        }
        return fromTokenFile(ours, problem);
    }

    const auto modalToml = home.getChildFile(".modal.toml");
    if (modalToml.existsAsFile())
        return fromModalToml(modalToml, environment, problem);

    problem = notFoundHelp();
    return std::nullopt;
}

// Written to a fresh 0600 temporary beside the target, then renamed over it, so the token is
// never readable by others, not even for a moment, and a crash never leaves half a file.
bool saveToken(const juce::File& home, const ModalToken& token, juce::String& problem)
{
    if (!isStorable(token.id) || !isStorable(token.secret))
    {
        problem = juce::String("the ") + (isStorable(token.id) ? "secret" : "id")
                  + " contains a line break or '='; nothing saved";
        return false;
    }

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

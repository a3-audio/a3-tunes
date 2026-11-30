// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "OwnerOnlyFile.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
juce::String quoted(const juce::File& f) { return "'" + f.getFullPathName() + "'"; }

juce::String systemError() { return juce::String(std::strerror(errno)); }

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
} // namespace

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

bool writeOwnerOnlyFile(const juce::File& file, const std::string& content, juce::String& problem)
{
    const auto folder = file.getParentDirectory();
    std::string tempPath = (folder.getFullPathName() + "/." + file.getFileName() + ".XXXXXX").toStdString();
    const int fd = ::mkstemp(tempPath.data());
    if (fd < 0)
    {
        problem = "cannot create a file in " + quoted(folder) + ": " + systemError();
        return false;
    }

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

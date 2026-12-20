// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryIndex.h"

#include "AnalyzeStore.h"

#include <a3t/Reader.h>

#include <algorithm>
#include <map>
#include <set>

#include <sys/stat.h>

namespace
{
constexpr int maxPlaylistNameLength = 128;

const char* statusKey(a3t::Status status)
{
    switch (status)
    {
        case a3t::Status::ok: return "ok";
        case a3t::Status::damaged: return "damaged";
        case a3t::Status::newer: return "newer";
        case a3t::Status::none: break;
    }
    return "none";
}

a3t::Status statusFromKey(const juce::String& key)
{
    if (key == "ok")
        return a3t::Status::ok;
    if (key == "damaged")
        return a3t::Status::damaged;
    if (key == "newer")
        return a3t::Status::newer;
    return a3t::Status::none;
}

juce::var stringArray(const juce::StringArray& strings)
{
    juce::Array<juce::var> out;
    for (const auto& s : strings)
        out.add(s);
    return out;
}

juce::StringArray stringsOf(const juce::var& value)
{
    juce::StringArray out;
    if (const auto* array = value.getArray())
        for (const auto& item : *array)
            if (item.isString())
                out.add(item.toString());
    return out;
}

juce::var detailsJson(const TrackDetails& d)
{
    auto* object = new juce::DynamicObject();
    object->setProperty("album", d.album);
    object->setProperty("albumArtist", d.albumArtist);
    object->setProperty("genre", d.genre);
    object->setProperty("label", d.label);
    object->setProperty("remixer", d.remixer);
    object->setProperty("composer", d.composer);
    object->setProperty("comment", d.comment);
    object->setProperty("dateAdded", d.dateAdded);
    object->setProperty("key", d.key);
    object->setProperty("codec", d.codec);
    object->setProperty("stemSource", d.stemSource);
    object->setProperty("year", d.year);
    object->setProperty("trackNo", d.trackNo);
    object->setProperty("rating", d.rating);
    object->setProperty("playCount", d.playCount);
    object->setProperty("sampleRate", d.sampleRate);
    object->setProperty("hotCues", d.hotCues);
    object->setProperty("events", d.events);
    object->setProperty("bpm", d.bpm);
    object->setProperty("lufs", d.lufs);
    object->setProperty("bitrate", d.bitrate);
    return juce::var(object);
}

double doubleOf(const juce::var& value)
{
    return value.isDouble() || value.isInt() || value.isInt64() ? (double)value : 0.0;
}

TrackDetails detailsFrom(const juce::var& value)
{
    TrackDetails d;
    d.album = value["album"].toString();
    d.albumArtist = value["albumArtist"].toString();
    d.genre = value["genre"].toString();
    d.label = value["label"].toString();
    d.remixer = value["remixer"].toString();
    d.composer = value["composer"].toString();
    d.comment = value["comment"].toString();
    d.dateAdded = value["dateAdded"].toString();
    d.key = value["key"].toString();
    d.codec = value["codec"].toString();
    d.stemSource = value["stemSource"].toString();
    d.year = (int)doubleOf(value["year"]);
    d.trackNo = (int)doubleOf(value["trackNo"]);
    d.rating = (int)doubleOf(value["rating"]);
    d.playCount = (int)doubleOf(value["playCount"]);
    d.sampleRate = (int)doubleOf(value["sampleRate"]);
    d.hotCues = (int)doubleOf(value["hotCues"]);
    d.events = (int)doubleOf(value["events"]);
    d.bpm = doubleOf(value["bpm"]);
    d.lufs = doubleOf(value["lufs"]);
    d.bitrate = (juce::int64)doubleOf(value["bitrate"]);
    return d;
}

juce::var toJson(const IndexedTrack& track)
{
    auto* object = new juce::DynamicObject();
    object->setProperty("uuid", track.uuid);
    object->setProperty("path", track.file.getFullPathName());
    object->setProperty("size", track.size);
    object->setProperty("mtimeMs", track.mtimeMs);
    object->setProperty("title", track.info.title);
    object->setProperty("artist", track.info.artist);
    object->setProperty("seconds", track.info.lengthSeconds);
    object->setProperty("status", statusKey(track.info.status));
    object->setProperty("fiveTrack", track.info.fiveTrack);
    juce::StringArray stems;
    for (const auto& name : track.info.stemNames)
        stems.add(name);
    object->setProperty("stems", stringArray(stems));
    object->setProperty("tags", stringArray(track.tags));
    object->setProperty("myTags", stringArray(track.myTags));
    object->setProperty("missing", track.missing);
    object->setProperty("analyzed", track.analyzed);
    object->setProperty("details", detailsJson(track.details));
    return juce::var(object);
}

juce::int64 int64Of(const juce::var& value)
{
    return value.isInt() || value.isInt64() || value.isDouble() ? (juce::int64)value : 0;
}

std::optional<IndexedTrack> trackFromJson(const juce::var& value, juce::String& error)
{
    if (!value.isObject())
    {
        error = "a track entry is not an object";
        return std::nullopt;
    }
    const auto path = value["path"];
    if (!path.isString() || !juce::File::isAbsolutePath(path.toString()))
    {
        error = "a track entry has no absolute path";
        return std::nullopt;
    }
    IndexedTrack track;
    track.file = juce::File(path.toString());
    track.uuid = value["uuid"].toString();
    track.size = int64Of(value["size"]);
    track.mtimeMs = int64Of(value["mtimeMs"]);
    track.info.title = value["title"].toString();
    track.info.artist = value["artist"].toString();
    track.info.lengthSeconds = value["seconds"].isDouble() || value["seconds"].isInt() ? (double)value["seconds"] : 0.0;
    track.info.status = statusFromKey(value["status"].toString());
    track.info.fiveTrack = (bool)value["fiveTrack"];
    const auto stems = stringsOf(value["stems"]);
    for (size_t slot = 0; slot < track.info.stemNames.size(); ++slot)
        track.info.stemNames[slot] = stems[(int)slot].isNotEmpty() ? stems[(int)slot] : juce::String((int)slot + 1);
    track.tags = stringsOf(value["tags"]);
    track.myTags = stringsOf(value["myTags"]);
    // Written before the index kept myTags: never equal to the file's time, so the next scan reads it again.
    if (!value.hasProperty("myTags"))
        track.mtimeMs = -1;
    track.missing = (bool)value["missing"];
    track.analyzed = (bool)value["analyzed"];
    // Written before the index kept the analysis mark: read again by the next scan, as above.
    if (!value.hasProperty("analyzed"))
        track.mtimeMs = -1;
    // Written before the index kept the columns' details (2026-12-20): the same.
    if (value["details"].isObject())
        track.details = detailsFrom(value["details"]);
    else
        track.mtimeMs = -1;
    return track;
}

bool writeAtomically(const juce::File& target, const juce::String& text, juce::String& error)
{
    if (!target.getParentDirectory().createDirectory())
    {
        error = "cannot create " + target.getParentDirectory().getFullPathName();
        return false;
    }
    juce::TemporaryFile temp(target);
    if (!temp.getFile().replaceWithText(text, false, false, "\n") || !temp.overwriteTargetFileWithTemporary())
    {
        error = "cannot write " + target.getFullPathName();
        return false;
    }
    return true;
}

// The key as DJs read it: Camelot when the analysis has it, else the musical name.
juce::String keyOf(const a3t::Analysis& analysis)
{
    if (!analysis.key)
        return {};
    return analysis.key->camelot.isNotEmpty() ? analysis.key->camelot : analysis.key->musical;
}

double bpmOf(const a3t::Analysis& analysis)
{
    if (analysis.bpm && *analysis.bpm > 0.0)
        return *analysis.bpm;
    return analysis.grid ? analysis.grid->bpm : 0.0;
}

TrackDetails detailsOf(const a3t::A3tData& data)
{
    const auto& info = data.track;
    TrackDetails d;
    d.album = info.album;
    d.albumArtist = info.albumArtist;
    d.genre = info.genre;
    d.label = info.label;
    d.remixer = info.remixer;
    d.composer = info.composer;
    d.comment = info.comment;
    d.dateAdded = info.dateAdded;
    d.codec = info.audio.codec;
    d.year = info.year;
    d.trackNo = info.trackNo;
    d.rating = info.rating;
    d.playCount = info.playCount;
    d.sampleRate = info.audio.sampleRate;
    d.bitrate = info.audio.bitrate;
    d.key = keyOf(data.analysis);
    d.bpm = bpmOf(data.analysis);
    d.lufs = data.analysis.loudness ? data.analysis.loudness->lufs : 0.0;
    d.stemSource = data.stemSource ? data.stemSource->method : juce::String();
    for (const auto& cue : data.cues)
        d.hotCues += cue.kind == a3t::Cue::Kind::hot ? 1 : 0;
    d.events = (int)data.events.size();
    return d;
}

bool containsWord(const IndexedTrack& track, const juce::String& word)
{
    if (track.info.title.containsIgnoreCase(word) || track.info.artist.containsIgnoreCase(word))
        return true;
    for (const auto& tag : track.tags)
        if (tag.containsIgnoreCase(word))
            return true;
    return false;
}
} // namespace

bool TrackDetails::operator==(const TrackDetails& o) const
{
    return album == o.album && albumArtist == o.albumArtist && genre == o.genre && label == o.label && remixer == o.remixer
           && composer == o.composer && comment == o.comment && dateAdded == o.dateAdded && key == o.key && codec == o.codec
           && stemSource == o.stemSource && year == o.year && trackNo == o.trackNo && rating == o.rating
           && playCount == o.playCount && sampleRate == o.sampleRate && hotCues == o.hotCues && events == o.events
           && bpm == o.bpm && lufs == o.lufs && bitrate == o.bitrate;
}

juce::String statusText(const IndexedTrack& track)
{
    if (track.missing)
        return "missing";
    switch (track.info.status)
    {
        case a3t::Status::ok: return "ok";
        case a3t::Status::damaged: return "damaged";
        case a3t::Status::newer: return "newer format";
        case a3t::Status::none: break;
    }
    return "unreadable";
}

juce::String statusColumnText(const IndexedTrack& track)
{
    const auto text = statusText(track);
    return text == "ok" && track.analyzed ? text + " ANALYZED" : text;
}

IndexedTrack readIndexedTrack(const juce::File& file)
{
    // One open for everything the list needs; the fields as readA3mkvInfo fills them.
    const auto opened = a3t::openTrack(file);
    const auto& data = opened.data;

    IndexedTrack track;
    track.file = file;
    track.uuid = data.uuid;
    track.info.status = opened.status;
    track.info.fiveTrack = opened.layout.audioTracks == 1 + a3t::numStems;
    track.info.title = data.track.title.isNotEmpty() ? data.track.title : file.getFileNameWithoutExtension();
    track.info.artist = data.track.artist;
    if (opened.layout.sampleRate > 0)
        track.info.lengthSeconds = (double)opened.layout.lengthFrames / opened.layout.sampleRate;
    for (size_t slot = 0; slot < track.info.stemNames.size(); ++slot)
    {
        const auto& label = data.stems[slot].label;
        track.info.stemNames[slot] = label.isNotEmpty() ? label : juce::String((int)slot + 1);
    }
    track.tags = data.track.myTags;
    track.myTags = data.track.myTags;
    track.analyzed = analyzestore::read(data).has_value();
    if (data.track.genre.isNotEmpty())
        track.tags.add(data.track.genre);
    track.details = detailsOf(data);
    return track;
}

bool LibraryIndex::refreshFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;
    for (auto& entry : entries)
        if (entry.file == file)
        {
            auto track = read(file);
            track.file = file;
            track.size = file.getSize();
            track.mtimeMs = file.getLastModificationTime().toMilliseconds();
            track.missing = false;
            entry = std::move(track);
            return true;
        }
    return false;
}

bool matchesSearch(const IndexedTrack& track, const juce::String& text)
{
    auto words = juce::StringArray::fromTokens(text, " \t", "\"");
    words.removeEmptyStrings();
    for (const auto& word : words)
        if (!containsWord(track, word))
            return false;
    return true;
}

int resolveEntry(const std::vector<IndexedTrack>& tracks, const PlaylistEntry& entry)
{
    if (entry.uuid.isNotEmpty())
    {
        int missingMatch = -1;
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].uuid == entry.uuid)
            {
                if (!tracks[i].missing)
                    return (int)i;
                missingMatch = (int)i;
            }
        if (missingMatch >= 0)
            return missingMatch;
    }
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].file.getFullPathName() == entry.path)
            return (int)i;
    return -1;
}

juce::File defaultIndexFile()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".local/share/a3-tunes/library.json");
}

bool isValidPlaylistName(const juce::String& name)
{
    if (name.isEmpty() || name.length() > maxPlaylistNameLength || name.startsWithChar('.'))
        return false;
    for (auto c : name)
        if (c < 0x20 || c == 0x7f || c == '/' || c == '\\')
            return false;
    return true;
}

LibraryIndex::LibraryIndex(Reader reader) : read(std::move(reader)) {}

void LibraryIndex::addRoot(const juce::File& folder)
{
    if (rootFolders.size() < maxLibraryRoots)
        rootFolders.addIfNotAlreadyThere(folder);
}

bool LibraryIndex::removeRoot(const juce::File& folder)
{
    if (!rootFolders.contains(folder))
        return false;
    rootFolders.removeAllInstancesOf(folder);
    const auto underARoot = [this](const juce::File& file) {
        for (const auto& root : rootFolders)
            if (file.isAChildOf(root))
                return true;
        return false;
    };
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const IndexedTrack& track) {
                                     return track.file.isAChildOf(folder) && !underARoot(track.file);
                                 }),
                  entries.end());
    return true;
}

void LibraryIndex::setRoots(const juce::Array<juce::File>& folders)
{
    rootFolders.clear();
    for (const auto& folder : folders)
        addRoot(folder);
}

std::vector<juce::File> LibraryIndex::walk(const std::atomic<bool>& cancel, bool& cancelled)
{
    std::vector<juce::File> found;
    std::set<juce::String> seen;
    hitTheCap = false;
    for (const auto& root : rootFolders)
    {
        if (!root.isDirectory())
            continue;
        for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*.a3mkv", juce::File::findFiles,
                                                               juce::File::FollowSymlinks::no))
        {
            if (cancel.load())
            {
                cancelled = true;
                return {};
            }
            const auto file = entry.getFile();
            if (file.isSymbolicLink() || !seen.insert(file.getFullPathName()).second)
                continue;
            if ((int)found.size() >= maxFiles)
            {
                hitTheCap = true;
                return found;
            }
            found.push_back(file);
        }
    }
    return found;
}

bool LibraryIndex::underAReachableRoot(const juce::File& file) const
{
    for (const auto& root : rootFolders)
        if (file.isAChildOf(root) && root.isDirectory())
            return true;
    return false;
}

bool LibraryIndex::rescan(const std::atomic<bool>& cancel)
{
    // Before the walk: a file added while it runs changes a folder's time after this, so the next check sees it.
    auto nextStamps = folderStampsOf(rootFolders, cancel);
    bool cancelled = false;
    auto files = walk(cancel, cancelled);
    if (cancelled)
        return false;
    std::sort(files.begin(), files.end()); // read in path order, whatever order the folders list

    std::map<juce::String, size_t> oldByPath;
    for (size_t i = 0; i < entries.size(); ++i)
        oldByPath[entries[i].file.getFullPathName()] = i;
    std::vector<bool> carried(entries.size(), false);

    std::vector<IndexedTrack> next;
    next.reserve(files.size());
    for (const auto& file : files)
    {
        if (cancel.load())
            return false;
        if (!file.existsAsFile())
            continue; // gone since the walk: an entry it had is marked missing below
        const auto size = file.getSize();
        const auto mtime = file.getLastModificationTime().toMilliseconds();
        const auto old = oldByPath.find(file.getFullPathName());
        if (old != oldByPath.end())
        {
            carried[old->second] = true;
            const auto& known = entries[old->second];
            if (!known.missing && known.size == size && known.mtimeMs == mtime)
            {
                next.push_back(known);
                continue;
            }
        }
        auto track = read(file);
        track.file = file;
        track.size = size;
        track.mtimeMs = mtime;
        track.missing = false;
        next.push_back(std::move(track));
    }

    // An entry not found at its path either moved (its uuid is now elsewhere) or is missing.
    std::set<juce::String> uuidsFound;
    for (const auto& track : next)
        if (track.uuid.isNotEmpty())
            uuidsFound.insert(track.uuid);
    for (size_t i = 0; i < entries.size(); ++i)
    {
        if (carried[i] || (entries[i].uuid.isNotEmpty() && uuidsFound.count(entries[i].uuid) > 0))
            continue;
        if (underAReachableRoot(entries[i].file))
            continue; // deleted from a folder that is there: it leaves the library
        auto gone = entries[i];
        gone.missing = true;
        next.push_back(std::move(gone));
    }

    std::sort(next.begin(), next.end(), [](const IndexedTrack& a, const IndexedTrack& b) {
        return a.file.getFullPathName() < b.file.getFullPathName();
    });
    if (cancel.load())
        return false;
    entries = std::move(next);
    stamps = std::move(nextStamps);
    return true;
}

LibraryIndex::Check LibraryIndex::rescanIfChanged(const std::atomic<bool>& cancel, const std::function<void()>& beforeRescan)
{
    const auto now = folderStampsOf(rootFolders, cancel);
    if (cancel.load())
        return Check::cancelled;
    if (now == stamps)
        return Check::unchanged;
    if (beforeRescan)
        beforeRescan();
    return rescan(cancel) ? Check::rescanned : Check::cancelled;
}

// A folder's modification time in nanoseconds: juce::File's has whole seconds on Linux, and a file copied in within
// the second of the last look would go unseen.
juce::int64 folderTimeNs(const juce::File& folder)
{
    struct stat info {};
    if (::stat(folder.getFullPathName().toRawUTF8(), &info) != 0)
        return 0;
    return (juce::int64)info.st_mtim.tv_sec * 1000000000 + (juce::int64)info.st_mtim.tv_nsec;
}

FolderStamps folderStampsOf(const juce::Array<juce::File>& roots, const std::atomic<bool>& cancel)
{
    FolderStamps stamps;
    const auto stamp = [&stamps](const juce::File& folder) { stamps[folder.getFullPathName()] = folderTimeNs(folder); };
    for (const auto& root : roots)
    {
        if (!root.isDirectory())
            continue;
        stamp(root);
        for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", juce::File::findDirectories,
                                                               juce::File::FollowSymlinks::no))
        {
            if (cancel.load() || (int)stamps.size() >= maxLibraryFiles)
                return stamps;
            if (!entry.getFile().isSymbolicLink())
                stamp(entry.getFile());
        }
    }
    return stamps;
}

juce::String playlistNameProblem(const std::vector<Playlist>& playlists, int index, const juce::String& name)
{
    if (name.trim().isEmpty())
        return "A playlist needs a name";
    if (!isValidPlaylistName(name))
        return "\"" + name + "\" cannot be a playlist's name: no slash, no leading dot, at most "
               + juce::String(maxPlaylistNameLength) + " characters";
    for (size_t i = 0; i < playlists.size(); ++i)
        if ((int)i != index && playlists[i].name.equalsIgnoreCase(name))
            return "There is a playlist \"" + playlists[i].name + "\" already";
    return {};
}

bool LibraryIndex::renamePlaylist(const juce::File& indexJson, int index, const juce::String& name, juce::String& error)
{
    if (index < 0 || index >= (int)playlists.size())
    {
        error = "no such playlist";
        return false;
    }
    if (const auto problem = playlistNameProblem(playlists, index, name); problem.isNotEmpty())
    {
        error = problem;
        return false;
    }
    auto& playlist = playlists[(size_t)index];
    if (playlist.name == name)
        return true;
    const auto folder = playlistFolder(indexJson);
    const auto from = folder.getChildFile(playlist.name + ".m3u8");
    const auto to = folder.getChildFile(name + ".m3u8");
    if (to.exists())
    {
        error = to.getFileName() + " is in " + folder.getFullPathName() + " already: not written over";
        return false;
    }
    if (!folder.createDirectory())
    {
        error = "cannot create " + folder.getFullPathName();
        return false;
    }
    if (from.existsAsFile() && !from.moveFileTo(to))
    {
        error = "cannot rename " + from.getFullPathName();
        return false;
    }
    auto renamed = playlist;
    renamed.name = name;
    // The entries as this run has them, also for a playlist that had no file yet.
    if (!writePlaylist(renamed, to, error))
    {
        if (!from.exists())
            to.moveFileTo(from);
        return false;
    }
    playlist = std::move(renamed);
    return true;
}

juce::File LibraryIndex::playlistFolder(const juce::File& indexJson)
{
    return indexJson.getSiblingFile("playlists");
}

bool LibraryIndex::load(const juce::File& indexJson, juce::String& error)
{
    std::vector<IndexedTrack> loaded;
    juce::Array<juce::File> loadedRoots;
    if (indexJson.existsAsFile())
    {
        if (indexJson.getSize() > maxIndexBytes)
        {
            error = indexJson.getFullPathName() + " is too large for a library index";
            return false;
        }
        juce::var root;
        const auto parsed = juce::JSON::parse(indexJson.loadFileAsString(), root);
        if (parsed.failed() || !root.isObject())
        {
            error = indexJson.getFullPathName() + " is not a library index: "
                    + (parsed.failed() ? parsed.getErrorMessage() : juce::String("not a JSON object"));
            return false;
        }
        if ((int)root["version"] != libraryIndexVersion)
        {
            error = indexJson.getFullPathName() + " has index version " + root["version"].toString() + ", not "
                    + juce::String(libraryIndexVersion);
            return false;
        }
        const auto* tracks = root["tracks"].getArray();
        if (tracks == nullptr || tracks->size() > maxLibraryFiles)
        {
            error = indexJson.getFullPathName() + ": \"tracks\" is not a list of at most " + juce::String(maxLibraryFiles);
            return false;
        }
        for (const auto& value : *tracks)
        {
            auto track = trackFromJson(value, error);
            if (!track)
            {
                error = indexJson.getFullPathName() + ": " + error;
                return false;
            }
            loaded.push_back(std::move(*track));
        }
        for (const auto& path : stringsOf(root["roots"]))
            if (juce::File::isAbsolutePath(path) && loadedRoots.size() < maxLibraryRoots)
                loadedRoots.addIfNotAlreadyThere(juce::File(path));
    }

    std::vector<Playlist> loadedPlaylists;
    juce::StringArray loadProblems;
    auto files = playlistFolder(indexJson).findChildFiles(juce::File::findFiles, false, "*.m3u8",
                                                          juce::File::FollowSymlinks::no);
    files.sort();
    for (const auto& file : files)
    {
        if ((int)loadedPlaylists.size() >= maxPlaylists)
        {
            loadProblems.add("more than " + juce::String(maxPlaylists) + " playlists; the rest are not shown");
            break;
        }
        juce::String why;
        if (auto playlist = readPlaylist(file, why))
            loadedPlaylists.push_back(std::move(*playlist));
        else
            loadProblems.add(file.getFileName() + ": " + why);
    }

    entries = std::move(loaded);
    for (const auto& root : loadedRoots)
        addRoot(root);
    playlists = std::move(loadedPlaylists);
    problems = loadProblems;
    return true;
}

bool LibraryIndex::save(const juce::File& indexJson, juce::String& error) const
{
    for (const auto& playlist : playlists)
        if (!isValidPlaylistName(playlist.name))
        {
            error = "\"" + playlist.name + "\" cannot be a playlist's file name";
            return false;
        }

    auto* root = new juce::DynamicObject();
    root->setProperty("version", libraryIndexVersion);
    juce::StringArray rootPaths;
    for (const auto& folder : rootFolders)
        rootPaths.add(folder.getFullPathName());
    root->setProperty("roots", stringArray(rootPaths));
    juce::Array<juce::var> tracks;
    for (const auto& track : entries)
        tracks.add(toJson(track));
    root->setProperty("tracks", tracks);
    if (!writeAtomically(indexJson, juce::JSON::toString(juce::var(root)), error))
        return false;

    const auto folder = playlistFolder(indexJson);
    if (!playlists.empty() && !folder.createDirectory())
    {
        error = "cannot create " + folder.getFullPathName();
        return false;
    }
    for (const auto& playlist : playlists)
        if (!writePlaylist(playlist, folder.getChildFile(playlist.name + ".m3u8"), error))
            return false;
    return true;
}

std::vector<int> LibraryIndex::find(const juce::String& text) const
{
    std::vector<int> found;
    for (size_t i = 0; i < entries.size(); ++i)
        if (matchesSearch(entries[i], text))
            found.push_back((int)i);
    return found;
}

PlaylistEntry LibraryIndex::entryFor(int index) const
{
    PlaylistEntry entry;
    if (index < 0 || index >= (int)entries.size())
        return entry;
    const auto& track = entries[(size_t)index];
    entry.uuid = track.uuid;
    entry.path = track.file.getFullPathName();
    entry.title = track.info.title;
    entry.artist = track.info.artist;
    entry.seconds = track.info.lengthSeconds > 0.0 ? track.info.lengthSeconds : -1.0;
    return entry;
}

